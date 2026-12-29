#include "game/scene/another_day.hpp"

#include <algorithm>
#include <utility>

#include "base/log.hpp"
#include "base/mutation.hpp"

namespace coop::scene {

bool ends_run(const WorldInfo& world) { return world.kind() == Kind::Scoreboard && (world.reason == Reason::RunLost || world.exit.to_hub); }

// ---- the note

void AnotherDay::stands(const Standing& now) {
    const u64 key = run_key(now.run);
    if (now.hosted) playing_ = key;
    if (now.over) return forget(key);
    WorldInfo world{.scene = std::string(kFacilityRef), .reason = Reason::RunGoesOn, .things = true, .health = true, .difficulty = now.difficulty, .run = now.run};
    world.run->stage = now.next;
    world.run->players = u8(now.players);
    world.run->flags.clear();  // of the level that stands; whoever hosts reads them anew
    if (!world.run->level()) return;
    mod::Note note;
    note.run = key;
    note.hosted = now.hosted;
    note.players = u8(now.players);
    note.biome = now.next.biome;
    note.stage = now.next.stage;
    note.place = port_.place_of(*world.run);
    encode(world, note.world);
    port_.note(std::move(note));
}

bool AnotherDay::noted(u64 run) const {
    const mod::Note* n = port_.noted();
    return n && n->run == run;
}

void AnotherDay::forget(u64 run) {
    if (playing_ == run) playing_ = 0;
    if (noted(run)) port_.forget_run(run);
}

// ---- a guest

void AnotherDay::session_started() {
    heard_ = 0;
    saved_ = false;
}

bool AnotherDay::hears(const WorldInfo& world, bool first) {
    const bool goes_on = world.run && port_.can_be_saved(*world.run) && !ends_run(world);
    const u64 key = goes_on ? run_key(*world.run) : 0;
    if (first) {
        if (const u64 only = port_.joined_for(); only != 0 && only != key && !COOP_MUT("goes_along_into_anything")) return false;
        // He has given up his own for it.
        if (playing_ != 0 && playing_ != key && !COOP_MUT("what_he_gives_up_waits_for_him")) forget(playing_);
        playing_ = 0;
        // (That the host of the noted run plays something else now, or stands in his hub, says nothing: when his game has crashed he can still go on with it.)
    }
    if (heard_ != 0 && heard_ != key) forget(heard_);
    heard_ = key;
    return true;
}

// ---- what a guest carries

bool AnotherDay::keep() {
    held_ = port_.keep_in_the_hub();
    if (!held_) return false;
    port_.settle_saves();
    take_the_set_home();
    return true;
}

void AnotherDay::take_the_set_home() {
    if (set_of_ == 0 || std::find(at_home_.begin(), at_home_.end(), set_of_) != at_home_.end()) return;
    if (at_home_.count == run::kMostRuns) at_home_.remove(0);
    at_home_.add(set_of_);
}

void AnotherDay::look_after_his_things(const Here& here) {
    visit_ = here.visit;
    if (here.kind == Kind::Hub) held_ = false;  // from here on it writes that save by itself
    if (here.kind != Kind::Scoreboard || here.loading) return;
    // Without the feature "run" his game would save the run of somebody else, and what he carries with it.
    const bool ours = here.hosts_run && here.own && port_.levels_grow();
    if (held_ && !ours) return let_go();
    if (held_ || !ours || refused_at_ == here.visit || COOP_MUT("things_wait_for_the_hosts_order")) return;
    if (!keep()) refused_at_ = here.visit;
}

void AnotherDay::before_he_goes(Kind to, bool taken, bool home) {
    // What still lies there stays behind, and he gets it again when the level begins anew. (Asked every time: he can be stopped, and take it then.)
    if (port_.set_untouched() && !COOP_MUT("what_lies_there_is_his")) set_of_ = 0;
    else if (given_ != 0) set_of_ = given_;
    if (to == Kind::Facility && held_ && !COOP_MUT("the_hub_keeps_his_things")) {
        let_go();
        if (COOP_MUT("a_dropped_transition_costs_the_copy")) refused_at_ = visit_;
    }
    if (to == Kind::Hub && home) keep();
    else if (to == Kind::Hub && taken && !COOP_MUT("in_the_hosts_hub_he_has_no_set")) take_the_set_home();
}

void AnotherDay::let_go() {
    if (std::exchange(held_, false)) port_.take_out_of_the_hub();
}

void AnotherDay::new_scene(Kind kind, bool his_run) {
    given_ = 0;
    if (kind == Kind::Scoreboard) return;  // still the same one
    playing_ = 0;
    const bool noted = port_.noted() != nullptr;
    if (kind != Kind::Facility || (!noted && at_home_.count == 0)) return;
    const auto run = port_.read_run();
    if (!run) return;
    const u64 key = run_key(*run);
    if (noted && his_run) playing_ = key;
    u64* const here = std::find(at_home_.begin(), at_home_.end(), key);
    if (here == at_home_.end()) return;
    set_of_ = key;  // it is on him again
    if (!COOP_MUT("it_is_at_home_for_ever")) at_home_.remove(size_t(here - at_home_.begin()));
}

// ---- the host, and whoever plays alone

void AnotherDay::strike_what_is_over(Kind to) {
    if (playing_ == 0) return;
    bool on = false;
    if (to == Kind::Facility) {
        const auto run = port_.read_run();
        on = run && run_key(*run) == playing_;
    } else if (to == Kind::Scoreboard) {
        const auto result = port_.read_result();
        on = !result || (!result->lost && !result->exit.to_hub);
    } else if (to == Kind::Start) {
        on = saved_;
    }
    if (!on) forget(playing_);
}

void AnotherDay::was_saved(bool together) {
    const auto run = port_.read_run();
    const u64 key = run ? run_key(*run) : 0;
    if (!together) forget(key);  // from here on it is his alone
    saved_ = together && noted(key);
    port_.settle_saves();
}

// ---- it goes on

int AnotherDay::goes_on_with() {
    const mod::Note* n = port_.noted();
    if (!n || !n->hosted) return 0;
    const auto run = port_.read_run();
    if (!run || (run_key(*run) != n->run && !COOP_MUT("any_run_goes_on"))) return 0;
    if (run->stage != run::Stage{n->biome, n->stage} && !COOP_MUT("any_run_goes_on")) {
        COOP_INFO("scene: the run has gone on without its note, at %d/%d", run->stage.biome, run->stage.stage);
        forget(n->run);
        return 0;
    }
    goes_on_ = true;
    return n->players;
}

/// By its key: the run can be another object than the one that he had it from. Begun anew it is another run, with other seeds.
bool AnotherDay::gives_the_set() {
    const auto run = port_.read_run();
    if (!run) return true;
    const u64 key = run_key(*run), before = std::exchange(set_of_, key);
    if (before == key && !COOP_MUT("the_set_comes_twice")) return false;
    given_ = key;
    return true;
}

}  // namespace coop::scene
