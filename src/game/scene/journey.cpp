#include "game/scene/journey.hpp"

#include <algorithm>

#include "base/log.hpp"
#include "base/mutation.hpp"

namespace coop::scene {

namespace {

struct Calling {
    explicit Calling(bool& flag) : flag_(flag) { flag_ = true; }
    ~Calling() { flag_ = false; }
    bool& flag_;
};

bool of_a_run(Kind kind) { return kind == Kind::Facility || kind == Kind::Scoreboard; }

WorldInfo hub_with_everything() {
    WorldInfo to;
    to.scene = kHubRef;
    to.reason = Reason::Travel;
    to.things = !COOP_MUT("home_with_empty_hands");
    return to;
}

}  // namespace

const char* name(Journey::Step step) {
    switch (step) {
        case Journey::Step::Rest: return "rest";
        case Journey::Step::Read: return "read";
        case Journey::Step::Finish: return "finish";
        case Journey::Step::Revive: return "revive";
        case Journey::Step::Show: return "show";
        case Journey::Step::Call: return "call";
        case Journey::Step::Load: return "load";
        case Journey::Step::Build: return "build";
        case Journey::Step::Enter: return "enter";
        case Journey::Step::There: return "there";
        case Journey::Step::Wait: return "wait";
    }
    return "?";
}

void Journey::set(Step step) {
    if (step == step_) return;
    COOP_INFO("scene: %s -> %s (world %u, %s)", name(step_), name(step), unsigned(world()), seen_scene_.c_str());
    step_ = step;
}

// ---- orders

void Journey::session_started(rep::Replicator& registry, bool host) {
    registry_ = &registry;
    host_ = host;
    goal_.reset();
    if (COOP_MUT("results_forgotten")) owed_.reset();  // else: a level that has ended for him has ended, whoever the host is
    visit_.world = 0;
    visit_.fresh = false;
    ready_for_ = 0;
    there_ = false;
    notice_ = Notice::Stays;
}

void Journey::session_ended() {
    const bool client = registry_ && !host_;
    registry_ = nullptr;
    ready_for_ = 0;
    there_ = false;
    notice_ = Notice::Stays;
    visit_.world = 0;
    visit_.fresh = false;
    if (!client) {
        // A host who was on his way out of a level or to the hub goes on: what he had begun has no way back.
        if (goal_ && goal_->world == 0)
            goal_->home = !goal_->own;
        else
            goal_.reset();
        return;
    }
    // The run that the game has now is the host's. It ends here. (When he had broken it off before he went it costs what it has cost those who were faster.)
    WorldInfo to = hub_with_everything();
    to.exit.to_hub = !(goal_ && goal_info_.broken_off() && !(goal_info_.run && goal_info_.run->id == built_.id)) || COOP_MUT("keeps_it_when_the_host_is_gone_as_well");
    if (built_.id && (of_a_run(visit_.kind) || (underway_ && of_a_run(underway_->kind()))))
        set_goal({.home = true}, to);
    else
        goal_.reset();
}

void Journey::go(rep::WorldId world, const WorldInfo& to, bool was_with_him, Reads reads) {
    if (to.ends_level() && to.run && !COOP_MUT("goes_past_the_results")) {
        // We are in that level, or about to be: we go through its end ourselves, for what we have earned.
        const bool soon = underway_ && underway_->kind() == Kind::Facility && underway_->run && underway_->run->id == to.run->id &&
                          underway_->run->stage == to.run->stage;
        if (level_here(to.run->id, to.run->stage) || soon)
            owed_ = End{to.run->id, to.run->stage, {to.reason == Reason::RunLost, to.exit, to.time, to.alarm}};
    }
    if (to.reason == Reason::RunStart && to.run && (was_with_him || COOP_MUT("joiners_pay")) &&
        std::none_of(fees_.begin(), fees_.end(), [&](const Fee& f) { return f.run == to.run->id; }))
        fees_.push_back({to.run->id});
    set_goal({.world = world}, to);
    // That it brings him nothing he reads once for a run, however often he comes back into it.
    reads_ = reads == Reads::ThatItBringsNothing && read_ == reads && to.run->id == read_for_ && !COOP_MUT("he_reads_it_with_every_lost_connection") ? Reads::Nothing : reads;
    reads_since_ = -1;
}

void Journey::stay_here(rep::WorldId world, const WorldInfo& here) {
    set_goal({.world = world, .checked = true}, here);
    visit_.world = world;
    visit_.run = here.run ? here.run->id : 0;
    visit_.stage = here.run ? here.run->stage : run::Stage{};
    visit_.players = here.run ? here.run->players : 1;
    visit_.flags = here.run ? here.run->flags : std::vector<FlagInfo>{};
}

void Journey::go_on_here(rep::WorldId world, const WorldInfo& here) {
    stay_here(world, here);
    visit_.ours = true;
    ready_for_ = world;
    if (here.run) built_ = *here.run;
}

void Journey::depart(rep::WorldId world, const WorldInfo& to) {
    // Through his hub to a level of his own: there he does not stay. And one that the game has dropped is no new one: its tries count on.
    const bool passes = sets_out() && to.kind() != Kind::Facility && !COOP_MUT("stays_in_his_hub"), once_more = goal_ && goal_->world == world;
    if (!passes && (!once_more || COOP_MUT("tries_a_dropped_one_for_ever"))) set_goal({.world = world, .checked = true}, to);
    underway_ = to;
    underway_own_ = true;
    underway_world_ = world;
    underway_at_ = clock_.awake;
}

void Journey::to_the_hub() {
    owed_.reset();
    set_goal({.home = registry_ == nullptr, .checked = true}, hub_with_everything());
}

void Journey::set_out(const WorldInfo& to) { set_goal({.own = true, .checked = true}, to); }

void Journey::stay_where_he_is() {
    goal_.reset();
    visit_.world = 0;  // the others can be on their way already: this scene gets a world anew
    if (show_ != Show::None) come_back();
}

void Journey::end_level(const LevelResult& end, bool ground) {
    owed_ = End{visit_.run, visit_.stage, end};
    if (ground) set_show(Show::Done);
}

void Journey::set_goal(Goal goal, const WorldInfo& to) {
    goal_ = goal;
    goal_info_ = to;
    told_ = false;
    reads_ = Reads::Nothing;
    notice_ = Notice::Stays;
    tries_ = 0;
    try_at_ = 0;
    if (!COOP_MUT("old_scenes_are_overdue")) built_at_ = clock_.awake;  // the other features begin with a scene when its world is there
    // A scene that has just been loaded for the last goal and that nobody has used yet will do for this one too.
    const bool unused = COOP_MUT("takes_a_used_scene") ? visit_.ours : visit_.fresh && !underway_ && !seen_.loading;
    if (unused && fits(to)) visit_.world = goal.world;
}

// ---- looking

bool Journey::here() const { return goal_ && goal_->world != 0 && visit_.world == goal_->world; }

bool Journey::level_here(u64 run, run::Stage stage) const {
    return visit_.kind == Kind::Facility && visit_.run == run && visit_.stage == stage;
}

bool Journey::fits(const WorldInfo& to) const {
    if (visit_.scene != to.scene) return false;
    if (!of_a_run(visit_.kind)) return true;
    if (!to.run || to.run->id != visit_.run || to.run->stage != visit_.stage) return false;
    return visit_.kind == Kind::Scoreboard || same_level(*to.run, visit_.players, visit_.flags);
}

bool Journey::look(const Clock& clock) {
    clock_ = clock;
    seen_ = port_.look();
    if (seen_.scene != seen_scene_) seen_scene_ = seen_.scene;
    seen_.scene = seen_scene_;
    // He has begun a run of his own since, alone or as the next host: nothing here is borrowed any more.
    if (built_.id && port_.run_id() != built_.id && !COOP_MUT("borrowed_for_ever")) built_ = {};

    const bool another = seen_.visit != visit_.number;
    if (another) {
        Visit visit;
        visit.number = seen_.visit;
        visit.scene = seen_scene_;
        visit.kind = kind_of(seen_scene_);
        visit.since = clock_.awake;
        visit.own = port_.things_are_his();
        const bool by_us = underway_ && underway_->scene == seen_scene_, his_own_way = goal_ && goal_->own;
        if (by_us) {
            visit.ours = visit.fresh = !host_ && !(his_own_way || (underway_own_ && !COOP_MUT("the_host_has_led_him_everywhere"))) && (registry_ || underway_->run);
            if (underway_->run) {
                visit.run = underway_->run->id;
                visit.stage = underway_->run->stage;
                visit.players = underway_->run->players;
                visit.flags = underway_->run->flags;
            }
            if (goal_ && same_place(goal_info_, *underway_)) visit.world = goal_->world;
            else if (his_own_way && host_) visit.world = underway_world_;
        } else if (visit.number == stood_.visit && stood_.level.run != 0 && !COOP_MUT("switched_off_it_is_nobodys_level")) {
            visit.ours = true;
            visit.run = stood_.level.run;
            visit.stage = stood_.level.stage;
            built_ = stood_.run;
        }
        COOP_INFO("scene: %s stands (visit %u, for world %u)", seen_scene_.c_str(), visit.number, unsigned(visit.world));
        visit_ = std::move(visit);
        underway_.reset();
        if (std::exchange(loses_on_the_way_, false)) lost_ = true, lost_at_ = clock_.awake;
        show_ = Show::None;
        there_ = false;
        let_in_ = generator_dead_ = sent_off_ = through_gate_ = false;
        reviving_since_ = -1;
        revive_at_ = 0;
        try_at_ = 0;
        tries_ = 0;
        progress_at_ = built_at_ = clock_.awake;
        no_tube_at_ = clock_.played;
        if (owed_ && !level_here(owed_->run, owed_->stage)) owed_.reset();
        if (his_own_way && visit_.kind == Kind::Facility) goal_.reset();
        // The next level of a run whose host is gone: he has gone on with it himself, or others are his guests in it now. But when the session has ended while
        // the mod was taking him there he goes home.
        const bool goes_home = goal_ && goal_->home && !port_.may_come_back();
        const bool by_himself = !registry_ && !goes_home && (!by_us || COOP_MUT("the_hosts_next_level_is_his"));
        if (visit_.kind == Kind::Facility && built_.id && ((registry_ && host_) || by_himself) && !COOP_MUT("his_own_run_is_still_the_hosts")) {
            COOP_INFO("scene: from here on the run is his own");
            built_ = {};
        }
        // All that matters is that he is out of the host's run. He can have gone somewhere by himself.
        const bool in_hosts_run = of_a_run(visit_.kind) && built_.id;
        if (goal_ && goal_->home && !in_hosts_run && (by_us || !COOP_MUT("comes_home_twice"))) goal_.reset();
    } else if (underway_ && !seen_.loading && clock_.awake - underway_at_ >= kDropped) {
        COOP_WARN("scene: the game has dropped the transition to %s", underway_->scene.c_str());
        underway_.reset();
        loses_on_the_way_ = false;
    }
    if (seen_.loading) underway_at_ = clock_.awake;

    const bool in_level = seen_.level == LevelState::Playing || seen_.level == LevelState::Finished;
    if (in_level && !visit_.entered) {
        visit_.entered = true;
        visit_.since = clock_.awake;
    }
    const bool generating = visit_.kind == Kind::Facility && (seen_.level == LevelState::Building || seen_.level == LevelState::None);
    if (!generating || seen_.progress != progress_) {
        progress_at_ = clock_.awake;
        generator_dead_ = false;
    }
    progress_ = seen_.progress;
    if (generating) built_at_ = clock_.awake;
    if (!seen_.in_tube) no_tube_at_ = clock_.played;
    if (!seen_.dead && !seen_.resetting) reviving_since_ = -1;
    return another;
}

Arrival::Stay Journey::stay() const {
    using Stay = Arrival::Stay;
    if (!goal_ || let_in_ || step_ == Step::Wait || (step_ == Step::Read && !COOP_MUT("he_is_to_read_it_in_the_dark"))) return Stay::Alone;
    if (goal_->home && port_.may_come_back()) return Stay::Alone;
    return here() ? Stay::World : Stay::Passing;
}

bool Journey::in_hosts_level() const {
    if (!registry_ || host_) return false;
    return (underway_ && underway_->kind() == Kind::Facility) || (visit_.kind == Kind::Facility && visit_.ours);
}

/// He stands in the scene, and others could see him: a grinder makes sense.
bool Journey::visible() const {
    if (in_the_dark_ || seen_.in_tube) return false;
    if (visit_.kind == Kind::Facility) return visit_.entered;
    return visit_.kind == Kind::Hub || visit_.kind == Kind::Sandbox || visit_.kind == Kind::Range;
}

// ---- one step

void Journey::update() {
    there_ = false;
    say_what_is_lost();
    if (owed_ && level_here(owed_->run, owed_->stage))
        leave_level();
    else if (!goal_ || (goal_->home && port_.may_come_back()))
        idle();
    else if (here())
        enter();
    else
        leave();
}

void Journey::idle() {
    set(Step::Rest);
    visit_.fresh = false;
    if (show_ == Show::Running && !still_showing()) set_show(Show::Done);
    if (show_ == Show::Done && (!registry_ || clock_.played - show_at_ >= kFalseAlarm)) come_back();
    // The host's run is of no use to anybody here. In its own scenes the game still reads it.
    if (!registry_ && !goal_ && built_.id && !COOP_MUT("keeps_the_hosts_run") && !seen_.loading && visit_.kind != Kind::None && !of_a_run(visit_.kind)) {
        built_ = {};
        port_.clear_run();
    }
}

void Journey::enter() {
    if (seen_.loading) return set(Step::Load);  // on his way to the main menu
    const bool overdue = clock_.awake - built_at_ >= kOverdue;
    // Asked until the world is open in it, and never again: whatever is born later has no entity for a frame.
    const bool open = ready_for_ == goal_->world && !COOP_MUT("is_never_built");
    if (!open && !seen_.built && !(overdue && COOP_MUT("opens_unready"))) {
        set(Step::Build);
        if (stuck()) {
            generator_dead_ = true;
            trouble(Trouble::Generator);
        } else if (overdue) {
            trouble(Trouble::Unready);
        }
        return;
    }
    if (ready_for_ != goal_->world) {
        // He can be in it already: this feature was switched off for a while, and he has been somewhere else meanwhile.
        const bool in_it = registry_->world() == goal_->world && registry_->phase(registry_->self()) == rep::PeerPhase::InWorld;
        if ((!in_it || COOP_MUT("enters_twice")) && !registry_->world_ready(goal_->world)) return;  // a newer world is on its way to us
        ready_for_ = goal_->world;
        visit_.fresh = false;
    }
    if (registry_->phase(registry_->self()) != rep::PeerPhase::InWorld) {
        set(Step::Enter);
        return;
    }
    there_ = true;
    if (!get_ready()) set(Step::There);
    if (seen_.other_level) trouble(Trouble::OtherLevel);
}

/// We are where the host is. If he is about to leave we are ground together with him, and wait in the dark for the
/// next world. False: nothing of the kind.
bool Journey::get_ready() {
    if (show_ == Show::None) {
        const bool concerns_him = seen_.dead ? notice_ == Notice::EndsLevel : visible();
        if (notice_ == Notice::Stays || !concerns_him || (notice_reads_ && !COOP_MUT("ground_before_he_has_read_it"))) return false;
    }
    if (notice_ == Notice::EndsLevel ? !ready_for_the_end(notice_exit_ ? &*notice_exit_ : nullptr) : !shown()) return true;
    const double patience = notice_ == Notice::EndsLevel ? kNoEnd : kFalseAlarm;
    if (notice_ != Notice::Stays && (clock_.played - show_at_ < patience || COOP_MUT("ground_for_ever"))) return true;
    COOP_WARN("scene: the host has not left after all");
    notice_ = Notice::Stays;
    come_back();
    return false;
}

/// What has to be done before the stock end of a level: nobody is left dead, what is in his tube is sent off, the
/// gate takes what it would have taken, and the grinder comes. `exit`: null as long as nobody has said which one it is.
bool Journey::ready_for_the_end(const run::Exit* exit) {
    if (!out_of_tube() || !revived() || !tube_is_sent_off()) return false;
    // (Who was let in only to be taken away again has had no chance to go through it.)
    const bool past_the_gate = exit && (exit->to_hub || COOP_MUT("gate_at_every_exit"));
    if (past_the_gate && seen_.gate_ahead && !through_gate_ && !let_in_ && !COOP_MUT("gate_forgotten")) {
        through_gate_ = true;
        port_.drop_everything();
        port_.pass_gate();
    }
    return shown() && tube_is_away();
}

bool Journey::tube_is_sent_off() {
    if (seen_.loot_tube == LootTube::None || sent_off_) return true;
    sent_off_ = true;
    sent_at_ = clock_.played;
    if (seen_.loot_tube == LootTube::Leaving) return true;  // he has pulled that lever himself
    port_.send_off_loot();
    set(Step::Finish);
    return false;  // the next look says whether it is on its way
}

/// What is in it counts when it has arrived.
bool Journey::tube_is_away() {
    if (seen_.loot_tube != LootTube::Leaving || clock_.played - sent_at_ >= kLoot || COOP_MUT("loot_left_behind")) return true;
    set(Step::Finish);
    return false;
}

void Journey::leave_level() {
    if (seen_.loading) return set(Step::Load);
    if (seen_.level == LevelState::Building || seen_.level == LevelState::None) {
        set(Step::Finish);
        if (stuck()) {
            generator_dead_ = true;
            owed_.reset();
        }
        return;
    }
    if (seen_.level == LevelState::Built) {
        // He has not been in it, so its end brings him nothing, unless the scoreboard is where the host is.
        if (goal_ && goal_info_.kind() != Kind::Scoreboard) {
            owed_.reset();
            return;
        }
        let_in_ = true;
        return set(Step::Finish);
    }
    const End end = *owed_;
    if (!end.result.lost && !ready_for_the_end(&end.result.exit)) return;
    if (!may_try(Trouble::End)) return;
    set(Step::Call);
    COOP_INFO("scene: level %d/%d ends (%s)", end.stage.biome, end.stage.stage, end.result.lost ? "lost" : end.result.exit.to_hub ? "to the hub" : "next level");
    {
        Calling scope(calling_);
        if (end.result.time >= 0 && !COOP_MUT("everybody_has_a_clock_of_his_own")) port_.set_time(end.result.time);
        if (end.result.alarm && !COOP_MUT("who_comes_late_has_had_no_alarm")) port_.set_alarm();
        if (end.result.lost)
            port_.lose_level();
        else
            port_.finish_level(end.result.exit);
    }
    const bool loading = port_.look().loading;
    // Whatever else happens in this frame has to know that he is on his way.
    seen_.loading = loading && !COOP_MUT("two_things_at_once");
    if (!underway_ && loading) {
        WorldInfo to;
        to.scene = kScoreboardRef;
        to.run = built_;
        to.run->id = end.run;
        to.run->stage = end.stage;
        underway_ = std::move(to);
        underway_own_ = false;
        underway_at_ = clock_.awake;
    }
}

void Journey::leave() {
    if (seen_.loading || (tries_ > 0 && COOP_MUT("believes_the_call"))) return set(Step::Load);
    // He has gone to the main menu, and the session ends in a moment. Nobody is fetched from there.
    if (visit_.kind == Kind::Start && !COOP_MUT("fetched_from_the_menu")) return set(Step::Rest);
    if (seen_.level == LevelState::Building && !generator_dead_ && !COOP_MUT("leaves_the_generator")) {
        set(Step::Finish);
        if (stuck()) generator_dead_ = true;  // to go away in the middle of it is all that is left
        return;
    }
    if (!goal_->checked) {
        goal_->checked = true;
        if (std::string what = port_.missing(goal_info_); !what.empty()) {
            goal_->refused = true;
            trouble(Trouble::Missing, std::move(what));
        } else if (goal_info_.kind() == Kind::Facility && goal_info_.run->players > 1 && !port_.levels_grow() && !COOP_MUT("builds_another_level")) {
            goal_->refused = true;
            trouble(Trouble::OnlyStock);
        }
    }
    if (goal_->refused) return wait_here();
    if (goal_info_.kind() == Kind::Scoreboard && !COOP_MUT("scoreboard_without_results")) {
        // The way there is the end of the level, and we have none.
        if (host_) trouble(Trouble::End);
        return wait_here();
    }
    if (!has_read()) return;
    // Nobody has asked him whether he wants to go: what is in his tube goes before him.
    const bool his_tube = in_a_hosts_level() && visit_.entered && !COOP_MUT("his_tube_stays_behind");
    if (!out_of_tube() || !revived() || (his_tube && !tube_is_sent_off()) || !shown() || (his_tube && !tube_is_away())) return;
    const bool has_things = visit_.kind != Kind::Facility || visit_.entered;
    if (has_things && clock_.awake - visit_.since < kSettle) return set(Step::Finish);
    if (!may_try(Trouble::Travel)) return;
    const bool through_the_hub = visit_.kind != Kind::Hub && goal_info_.kind() != Kind::Hub && visit_.own != his_own(goal_info_) &&
                                 !COOP_MUT("goes_past_his_hub");
    call(through_the_hub ? hub_with_everything() : WorldInfo(goal_info_));  // a copy: the hook of the transition can change it
}

/// Until the host goes somewhere else this scene is as good as any, but for a level that will never be finished.
void Journey::wait_here() {
    if (generator_dead_) trouble(Trouble::Generator);
    set(Step::Wait);
    visit_.fresh = false;
    if (show_ == Show::Running && still_showing()) return;
    if (show_ != Show::None) come_back();
}

/// What a player owns lives in the hub and comes along into a run that lets him bring it. Everywhere else he has what
/// that place gives him, and the game keeps his own for him until he is in the hub again. It has one memory for each of
/// the two and forgets the one when it uses the other. So nothing is carried from one to the other, and whoever has to
/// change goes through the hub.
bool Journey::his_own(const WorldInfo& to) const {
    return to.kind() == Kind::Hub || (of_a_run(to.kind()) && to.run && port_.lets_bring_things(*to.run));
}

/// The host has broken off the run in which my player still is, wherever he has gone since. Or he stands in his hub because of that, and my player gives up a level of his own
/// to come there. (In the hub what he has on him is not carried anywhere, and in a place that gives him his things nothing of it is his.)
bool Journey::costs_him_all() const {
    if (host_ || !goal_ || goal_->own || !visit_.own || COOP_MUT("keeps_it_when_the_host_goes_home")) return false;
    if (!visit_.ours) return visit_.kind == Kind::Facility && goal_info_.home_by_the_menu();
    const bool goes_on = goal_info_.run && goal_info_.run->id == visit_.run && !COOP_MUT("another_run_was_broken_off");
    if (!goal_info_.broken_off() || goes_on || (goal_info_.kind() != Kind::Hub && COOP_MUT("only_in_the_hub_it_is_lost"))) return false;
    if (visit_.kind != Kind::Scoreboard) return visit_.kind == Kind::Facility;
    // A run that has come to its end was not the one.
    const auto result = port_.read_result();
    return (result && !result->lost && !result->exit.to_hub) || COOP_MUT("what_was_brought_home_is_lost");
}

/// He reads it when he sees again. There is nothing that he can do about it, but he has to find out why he stands there without his things, and it comes up beside his left hand
/// in the moment in which he looks round himself: so it stays for as long as something that he has to read.
void Journey::say_what_is_lost() {
    if (!lost_) return;
    if (seen_.loading) lost_at_ = clock_.awake;
    const bool can = clock_.awake - lost_at_ < kNotRead;
    if (!can || port_.has_read("Co-op", "The host went back to the hub. What you carried is lost.", COOP_MUT("it_is_gone_before_he_looks"))) {
        lost_ = false;
        COOP_INFO(can ? "scene: he has read that what he carried is lost" : "scene: what he carried is lost, and he could not read it");
    }
}

Keep Journey::keep_for(const WorldInfo& to) const {
    if (visit_.own != his_own(to) && !COOP_MUT("mixes_his_things")) return Keep::Nothing;
    if (visit_.kind == Kind::Hub && to.kind() == Kind::Hub) return Keep::Nothing;  // it keeps them by itself for the next hub
    if (costs_him_all()) return Keep::Nothing;
    // The host can throw his own away when he begins the run anew. Nobody has asked the others.
    const bool guests_own = visit_.own && !host_ && !COOP_MUT("throws_away_like_the_host");
    if (!to.things && !guests_own) return Keep::Nothing;
    // On the player, or still on their way from the last scene, because this one has not given them back to anybody.
    const bool on_player = visit_.kind == Kind::Facility ? visit_.entered : visit_.kind != Kind::Scoreboard;
    return on_player || COOP_MUT("keeps_like_the_host") ? Keep::Player : Keep::Last;
}

void Journey::call(const WorldInfo& to) {
    set(Step::Call);
    const Keep keep = keep_for(to);  // before the run is another one …
    const bool lost = costs_him_all();  // … and its results too
    const bool his_own = goal_ && goal_->own;
    const bool level = (!host_ || his_own) && to.kind() == Kind::Facility && to.run;
    if (level && his_own) {
        if (port_.run_id() != to.run->id) port_.build_run(*to.run);  // else the game has dropped the first try
        built_ = {};
    } else if (level) {
        const bool goes_on = built_.id == to.run->id;
        if (goes_on) port_.set_stage(to.run->stage);
        else port_.build_run(*to.run);
        if (!goes_on || !COOP_MUT("merchants_of_the_first_level")) built_ = *to.run;
    }
    bool taken = false;
    {
        Calling scope(calling_);
        loses_all_ = lost;
        taken = port_.travel(to.scene, keep, to.health);
        loses_all_ = false;
    }
    if (!taken) return;
    loses_on_the_way_ = lost;
    seen_.loading = true;
    if (!underway_) underway_ = to, underway_own_ = his_own;
    underway_at_ = clock_.awake;

    if (level && !his_own && to.run->stage == run::Stage{}) pay(*to.run);
}

void Journey::pay(const RunInfo& run) {
    const auto fee = std::find_if(fees_.begin(), fees_.end(), [&](const Fee& f) { return f.run == run.id; });
    if (fee == fees_.end() || (fee->asked && !COOP_MUT("pays_every_time"))) return;
    fee->asked = true;
    const i32 price = port_.loadout_price(run);
    if (price > 0 && port_.money() >= price) port_.pay(price);
}

/// Only the daily run costs anything: whoever is let out into it cannot play it alone for the leaderboard any more. The makers' server does not hear of that, so
/// nobody else will tell him. And whoever has had that day gets no experience for it, which he shall not find out at the results. Whoever cannot come along has
/// nothing to read, and is not here.
bool Journey::has_read() {
    if (reads_ == Reads::Nothing) return true;
    const bool costs = reads_ == Reads::WhatItCosts;
    // He waits in the dark in the level of a run for which he has read it: the connection has gone on the way there, or the host has begun the same day anew. He
    // must not be let out into that level only to read the same once more. (But another day costs him another one. And he can be in a level of his own that is being built: that is of no run
    // that is known here, and as long as he has read nothing there is no day either.)
    const bool of_that_run = visit_.run == read_for_ && (goal_info_.run->day == read_day_ || COOP_MUT("one_day_is_like_another"));
    const bool knows = visit_.kind == Kind::Facility && !visit_.entered && of_that_run && !COOP_MUT("he_reads_it_once_more_on_the_way");
    // A grinder has had him for the place where the host was a moment ago.
    if (show_ != Show::None && !still_showing() && !COOP_MUT("ground_he_reads_nothing")) come_back();
    const bool other_first = lost_ && !COOP_MUT("two_things_to_read_at_once");  // what the last run has cost him
    if (reads_since_ < 0 || other_first) reads_since_ = clock_.awake;
    const bool can = clock_.awake - reads_since_ < (costs ? kNotRead : kNoNews);
    const char* const text = costs ? "Coming along uses up this daily run for you, and nothing is sent. Leave now to keep it." : "You have had this one already. It brings you no experience.";
    if (can && !knows && (other_first || !port_.has_read("The daily run", text, !costs))) {
        set(Step::Read);
        return false;
    }
    const char* const what = costs ? "what it costs him" : "that it brings him no experience";
    COOP_INFO(can ? "scene: he has read %s, and comes along" : "scene: he comes along, and could not read %s", what);
    read_ = std::exchange(reads_, Reads::Nothing);
    read_for_ = goal_info_.run->id, read_day_ = goal_info_.run->day;
    return true;
}

bool Journey::out_of_tube() {
    if (!seen_.in_tube || clock_.played - no_tube_at_ >= kTube) return true;
    set(Step::Finish);
    return false;
}

/// The game takes a dead player along without his things. He sees nothing as it is, so no grinder comes for him.
bool Journey::revived() {
    if ((!seen_.dead && !seen_.resetting) || COOP_MUT("goes_dead")) return true;
    if (reviving_since_ < 0) reviving_since_ = clock_.awake;
    if (clock_.awake - reviving_since_ >= kNoRevival) return true;
    set(Step::Revive);
    set_show(Show::Done);
    if (seen_.dead && !seen_.resetting && clock_.awake >= revive_at_) {
        revive_at_ = clock_.awake + kReviveAgain;
        port_.revive();
    }
    return false;
}

bool Journey::shown() {
    if (show_ == Show::None) {
        if (!visible() || let_in_) return true;
        set_show(Show::Running);
        set(Step::Show);
        if (!seen_.grinding || COOP_MUT("ground_twice")) port_.grind();  // one of the game's can have him already
        return false;
    }
    if (show_ == Show::Running) {
        if (still_showing()) {
            set(Step::Show);
            return false;
        }
        set_show(Show::Done);
    }
    return true;
}

bool Journey::may_try(Trouble if_never) {
    if (clock_.awake < try_at_) return false;
    try_at_ = clock_.awake + kTryAgain;
    if (tries_ < kTries) {
        tries_++;
        return true;
    }
    trouble(if_never);
    return false;
}

void Journey::set_show(Show show) {
    show_ = show;
    show_at_ = clock_.played;
}

void Journey::come_back() {
    show_ = Show::None;
    come_back_ = true;
}

void Journey::trouble(Trouble trouble, std::string what) {
    if (told_) return;
    told_ = true;
    trouble_ = trouble;
    what_ = std::move(what);
    COOP_ERROR("scene: trouble %d %s (world %u, %s)", int(trouble), what_.c_str(), unsigned(world()), seen_scene_.c_str());
}

}  // namespace coop::scene
