#include "game/scene/core.hpp"

#include <algorithm>
#include <bit>
#include <utility>

#include "base/hash.hpp"
#include "base/letters.hpp"
#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/run/size.hpp"
#include "game/schema.hpp"
#include "net/names.hpp"

namespace coop::scene {

using game::kExitAsk;
using game::kRun;
using game::kSlowAsk;
namespace field = game::run_state;
using rep::PeerPhase;
using run::Phase;

namespace {

static_assert(run::kMostPlayers == rep::kMaxPeers);
constexpr float kTubeExit = 2.5f;  // metres above the floor
constexpr std::string_view kTitle = "Co-op", kHostLeads = "The host leads the way.", kMainMenu = "You have gone to the main menu.";
constexpr std::string_view kSaved = "Saved. The others come along when you go on.", kElse = "The host has begun something else.";
constexpr std::string_view kLacks = "Your game lacks something. You both need the same version. (", kOfAPack = "This comes from a pack that you do not have. (";

/// By the name of what is missing: another version of the game has other things, and what is not the game's own no version has.
std::string_view lacks(std::string_view what) {
    const bool of_a_pack = what.starts_with("extref://") && !what.starts_with("extref://footlong.base/") && !COOP_MUT("a_pack_is_another_version");
    return of_a_pack ? kOfAPack : kLacks;
}

bool equal(Bytes a, Bytes b) { return std::equal(a.begin(), a.end(), b.begin(), b.end()); }

}  // namespace

// ---- session

void Core::session_started(bool host, rep::Replicator& registry) {
    registry_ = &registry;
    host_ = host;
    run_entity_ = rep::kNoEntity;
    phase_ = {};
    countdown_.reset();
    slowdowns_ = {};
    places_ = {};
    left_ = difficulty_known_ = heard_a_world_ = unreadable_ = opened_one_ = another_run_ = false;
    most_here_ = 1;
    company_noted_ = 0;
    another_day_.session_started();
    rules_ = told_rules_ = host ? my_rules() : run::Rules{};
    notice_ = Journey::Notice::Stays;
    notice_exit_.reset();
    loading_ = silent_ = no_number_ = {};
    spared_.fill(-1);
    fates_.reset();
    told_respawns_.reset();
    said_ = {};
    life_told_ = false;
    recall();
    journey_.session_started(registry, host);
}

void Core::session_ended() {
    // What has arrived counts, although nobody has looked at it yet.
    if (registry_ && !COOP_MUT("the_word_ends_with_the_session")) {
        if (host_) hear_the_guests();
        else if (const auto freed = run::freed_of(*registry_)) hear(*freed);
        remember();
    }
    stood_ = {.visit = seen().visit, .world = world_here(), .level = journey_.stands()};
    journey_.session_ended();
    registry_ = nullptr;
    run_entity_ = rep::kNoEntity;
    phase_ = {};
    countdown_.reset();
    slowdowns_ = {};
    places_ = {};
    fates_.reset();
    for (rep::PeerId p = 0; p < rep::kMaxPeers; p++) book_.left(p);
    left_ = difficulty_known_ = false;
}

/// A client counts from the start: the host is there. A host alone plays the stock game.
bool Core::with_others() const {
    if (!registry_) return false;
    if (!host_) return true;
    for (rep::PeerId p = 1; p < rep::kMaxPeers; p++)
        if (registry_->phase(p) != PeerPhase::Absent) return true;
    return false;
}

/// My player and everybody who is in his game now, also who is still loading.
int Core::company() const {
    int players = 1 + COOP_MUT("counts_one_too_many") + 2 * COOP_MUT("counts_two_too_many");
    for (rep::PeerId p = 1; p < rep::kMaxPeers; p++) players += registry_->phase(p) != PeerPhase::Absent || COOP_MUT("counts_empty_seats");
    return std::min(players, run::kMostPlayers);
}

void Core::world_opened() {
    if (!guest() || another_run_) return;  // the host has made it himself, open() does the rest
    run_entity_ = rep::kNoEntity;
    phase_ = {};
    countdown_.reset();
    slowdowns_ = {};
    places_ = {};
    fates_.reset();
    slow_motion_.new_world();
    notice_ = Journey::Notice::Stays;
    notice_exit_.reset();
    life_told_ = false;

    const std::optional<WorldInfo> info = decode_world(registry_->world_description());
    if (!info) {
        unreadable_ = true;
        return;
    }
    COOP_INFO("scene: the host is in %s now (world %u, reason %d)", info->scene.c_str(), unsigned(registry_->world()), int(info->reason));
    if (!another_day_.hears(*info, !heard_a_world_)) {
        another_run_ = true;
        return leave(kElse, false, Leave::Waits);
    }
    if (info->run && info->run->campaign_run && info->freed.count > 0) {
        const u32 number = info->freed.items[0].run;
        if (freed().run != number && COOP_MUT("who_sleeps_gets_nobody")) people_.owed = 0;
        people_.theirs = {info->run->id, number};
        if (people_.mine.id == info->run->id) people_.mine = {};  // he had gone on with it by himself
        people_.been.enter({.number = number, .key = run_key(*info->run)});
    }
    if (!COOP_MUT("the_word_ends_with_the_level")) hear(info->freed);
    if (info->ends_level() && info->run) last_end_ = {{info->run->id, info->run->stage}, info->explored};
    difficulty_ = info->difficulty;
    difficulty_known_ = true;
    if (still_here())
        journey_.go_on_here(registry_->world(), *info);
    else
        journey_.go(registry_->world(), *info, heard_a_world_, info->run && info->kind() == Kind::Facility ? reads_for(info->run->day) : Journey::Reads::Nothing);
    heard_a_world_ = true;
    note_run();
}

/// A daily run that he could still play alone for the leaderboard: whoever is let out into it cannot any more. Or one that he has had already, which brings him no experience.
/// Whoever comes back into his first one, or into the next one because that was broken off, has read what there is to read.
Journey::Reads Core::reads_for(i32 day) {
    if (day == run::kNoDay) return Journey::Reads::Nothing;
    if (port_.day_counts(day) || COOP_MUT("he_reads_it_whenever_he_comes")) return Journey::Reads::WhatItCosts;
    return port_.had_day(day) && !COOP_MUT("nobody_tells_him_that_it_brings_nothing") ? Journey::Reads::ThatItBringsNothing : Journey::Reads::Nothing;
}

/// This feature was switched off for a while, and he has not gone anywhere meanwhile. Then nothing may be loaded again: the
/// other features would lose everything in the scene that is not new.
bool Core::still_here() {
    if (registry_->phase(registry_->self()) != PeerPhase::InWorld || stood_.world != registry_->world() || COOP_MUT("loads_where_he_is")) return false;
    look();
    return seen().visit == stood_.visit && !seen().loading;
}

void Core::event(rep::EventKind kind, Bytes bytes, rep::PeerId from) {
    if (!registry_ || !host_) return;
    if (kind == kExitAsk) {
        if (const auto exit = run::decode_exit(bytes)) ask_exit(from, *exit);
    } else if (kind == kSlowAsk) {
        if (const auto slow = run::decode_slow_ask(bytes)) slow_motion_.add(*slow, registry_->host_time());
    }
}

// ---- hooks

bool Core::look() {
    if (!journey_.look(clock_)) return false;
    recall();
    arrival_.new_scene();
    dying_.new_scene();
    watching_.stop();
    laid_down_ = owes_cards_ = false;
    cards_again_ = 0;
    skipped_at_ = 0;
    came_with_ = tally_.deaths;
    take_up_what_has_waited();
    keeps_dead_.reset();
    life_told_ = false;
    another_day_.new_scene(journey_.here_kind(), !guest() && saves_run());
    // The way back to a lost host would take him out of it again, and nobody would ask him.
    if (in_own_run() && port_.may_come_back() && !COOP_MUT("fetched_out_of_his_own_run")) leave("You have begun a run of your own.", true, Leave::Waits);
    if (host_ && registry_) note_run();  // from here on it can be his own
    return true;
}

void Core::judge_arrival() {
    Arrival::Situation s;
    s.stay = registry_ || journey_.going_home() ? journey_.stay() : Arrival::Stay::Alone;
    s.host = host_;
    if (registry_) {
        s.in_world = registry_->phase(registry_->self()) == PeerPhase::InWorld && (host_ || journey_.there()) && (host_ || seen().settled);
        s.level = journey_.here_kind() == Kind::Facility;
        s.started = phase_.phase == Phase::Playing || phase_.phase == Phase::Over;
        s.place = host_ ? nullptr : find_place(places_, registry_->self());
        s.host_time = registry_->host_time();
        const Life his = host_ ? Life::Alive : port_.life_of(rep::kHost);
        s.host_comes = his == Life::Waiting || his == Life::Arriving;
        s.wakes = dying_.waking(clock_);
        s.out = is_out_here();
        if (!arrival_.again() && !s.wakes) my_turn_.reset();
        else if (host_ && !my_turn_) my_turn_ = plan_.take_turn(s.host_time);
        s.turn = my_turn_.value_or(0);
        // (Whoever has no turn, because he has waited for one in vain, lets everybody go first who has one.)
        s.tube_taken = tube_taken(s.place ? s.place->from : host_ ? s.turn : 1e300, host_ || s.host_comes);
    }
    arrival_.judge(clock_, s);
}

/// Somebody else is in the scene's own tube: the host, somebody without one of his own, or an enemy. Or somebody whose turn was before mine still waits:
/// the world can be so slow that all our turns have come before the first of us is out. But not for somebody who has just come into the scene when the
/// host is about to come out himself: that one waits until the host can see him.
bool Core::tube_taken(double my_turn, bool host_comes) {
    if (port_.tube_busy()) return true;
    for (rep::PeerId p = 0; p < rep::kMaxPeers; p++) {
        if (p == registry_->self() || registry_->phase(p) != PeerPhase::InWorld) continue;
        const run::Place* place = find_place(places_, p);
        if (place && !place->shared) continue;
        const Life life = port_.life_of(p);
        if (life == Life::Arriving) return true;
        if (life != Life::Waiting || !place || place->from >= my_turn || COOP_MUT("all_go_when_the_tube_is_free")) continue;
        if (came_[p] || !host_comes || COOP_MUT("two_wait_for_each_other")) return true;
    }
    return false;
}

bool Core::tube_is_promised() const {
    if (!registry_ || !host_) return false;
    if (plan_.somebody_comes(registry_->host_time()) || arrival_.again()) return true;
    // The others see it begin to let him out before he is in it, and an enemy takes as long.
    return back_within(2 * Show::kBirth - Show::kInTube) && !COOP_MUT("enemies_come_in_the_last_moment");
}

/// The host is dead, or somebody who shares his tube, and in it when no more than so many seconds of the game's own time have gone. Or he is seen to come
/// out of it already.
bool Core::back_within(double played) const {
    const double speed = double(seen().speed);
    if (dying_.dead() && dying_.ours() && (comes_already_ || (dying_.back_in(clock_) + Show::kWakes) * speed <= played)) return true;
    return std::any_of(places_.begin(), places_.end(), [&](const run::Place& p) { return p.shared && !registry_->silent(p.peer) && shows_[p.peer].back_within(played, speed); });
}

bool Core::holds_spawn() {
    if (look()) judge_arrival();
    return arrival_.holds_spawn();
}

Arrival::Tube Core::on_tube() {
    if (look()) judge_arrival();
    return arrival_.asked();
}

bool Core::refuse(std::string_view text) {
    if (clock_.now - refused_at_ >= 1) {
        refused_at_ = clock_.now;
        port_.say(kTitle, text);
    }
    return false;
}

/// Where a guest wants to go by himself.
bool Core::refuse_a_guest() {
    if (!registry_->silent(rep::kHost)) return refuse(kHostLeads);
    return refuse(port_.offline() ? "You have no network. In the co-op panel you can stop waiting." : "The host is away. In the co-op panel you can stop waiting.");
}

/// Once: it takes a moment until the session is over.
void Core::leave(std::string_view why, bool his_doing, Leave how) {
    if (std::exchange(left_, true)) return;
    port_.leave_session(why, his_doing, how);
}

bool Core::on_travel(std::string_view scene, Keep keep, bool health) {
    const Kind kind = kind_of(scene);
    const Seen now = port_.look();
    if (now.loading) return true;  // the game will drop it
    // (He can press before anybody has looked at the scene in which he stands. Then what is known here is that of the one before.)
    if (now.visit == seen().visit) take_along_what_he_has_earned(kind);
    else if (!COOP_MUT("the_last_level_gives_him_its_set_again")) another_day_.nothing_given_here();
    // At the results a copy lies in his own save of the hub.
    if (journey_.loses_all() && !COOP_MUT("he_finds_it_again_at_home")) another_day_.let_go();
    const bool taken = journey_.calling() && journey_.here_kind() == Kind::Facility && journey_.things_are_his() && !journey_.loses_all();
    another_day_.before_he_goes(kind, taken, taken && journey_.going_home());
    remember();
    if (!guest()) another_day_.strike_what_is_over(kind);
    // "Return to hub" in his menu: the game has asked him whether he wants to lose it. How his last level has ended holds until the next one does.
    if (!guest() && ((now.visit == seen().visit && journey_.here_kind() == Kind::Facility) || kind == Kind::Scoreboard))
        broke_off_ = kind == Kind::Hub && keep == Keep::Nothing && journey_.things_are_his();
    if (!registry_ && !port_.may_come_back()) {
        if (kind == Kind::Facility) go_on_if_noted();
        return true;
    }
    if (kind == Kind::Start) {
        // Host or not, and also when the mod is just trying to get back in.
        if (another_day_.saved()) leave(kSaved, true, Leave::Saved);
        else leave(kMainMenu, true);
        return true;
    }
    if (!registry_) return true;
    if (!host_) {
        if (journey_.calling() || COOP_MUT("clients_go_where_they_like")) return true;
        // He stood on a grinder of the scene when we fetched him, and it knows a way of its own.
        if (journey_.leaving() && !COOP_MUT("scolds_whom_it_fetches")) return false;
        if (seen().grinding) arrival_.once_more();  // by a grinder that nobody has stopped
        return refuse_a_guest();
    }
    if (journey_.calling() && journey_.world() != 0 && journey_.destination() && journey_.destination()->scene == scene) {
        const WorldInfo again = *journey_.destination();  // the game had dropped it; the others are on their way already
        journey_.depart(journey_.world(), again);
        return true;
    }
    Reason reason = Reason::Travel;
    if (kind == Kind::Scoreboard) {
        const auto result = port_.read_result();
        reason = result && result->lost ? Reason::RunLost : Reason::LevelEnd;
    } else if (kind == Kind::Facility) {
        reason = Reason::RunGoesOn;
        if (journey_.sets_out()) {
            // Out of the panel. For so many as were in it, or are here now.
            const int before = another_day_.goes_on_with();
            another_day_.goes_on_here();
            const auto run = port_.read_run();
            if (run) made_ = {.run = run->id, .stage = run->stage, .players = std::max(before, company())};
        }
    }
    const auto info = describe(scene, reason, keep != Keep::Nothing, health);
    if (!info || !open(*info)) {
        leave("The others cannot come along to this place.");
        return true;
    }
    journey_.depart(registry_->world(), *info);
    return true;
}

bool Core::on_raw_load() { return !seen().dead || on_player_died(); }  // the scene again, because he is dead

bool Core::on_terminal() {
    if (!registry_ || journey_.calling()) return true;
    if (!host_) return refuse_a_guest();
    if (!phase_.leaving) {
        phase_.leaving = true;
        phase_.day = std::exchange(chosen_day_, run::kNoDay);
        leaving_since_ = clock_.played;
        publish_value(field::kPhase, phase_);
    }
    return true;
}

bool Core::on_exit_lever(const run::Exit& exit) {
    if (!with_others() || journey_.calling()) return true;
    if (host_) {
        ask_exit(registry_->self(), exit);
    } else if (registry_->silent(rep::kHost)) {
        return refuse(port_.offline() ? "You have no network. Wait until it is back." : "The host is away. Wait until the host is back.");
    } else {
        buffer_.clear();
        encode(exit, buffer_);
        registry_->send_event(rep::kNoEntity, kExitAsk, buffer_, rep::Audience::host(), rep::Delivery::Ordered);
    }
    return false;
}

bool Core::on_exit_entered(const run::Exit& exit) {
    if (!with_others() || journey_.calling()) return true;
    // He was alone when he pulled the lever, and somebody has come while the grinder had him.
    if (!host_) {
        if (!journey_.leaving()) arrival_.once_more();
    } else if (phase_.phase == Phase::Playing || (phase_.phase != Phase::Over && !COOP_MUT("stays_in_the_grinder"))) {
        phase_.phase = Phase::Over;
        countdown_ = {exit, registry_->self(), registry_->host_time()};
        journey_.end_level({false, exit}, true);
    }
    return false;
}

bool Core::on_panel(i32 day) {
    chosen_day_ = day;
    return !guest() || refuse_a_guest();
}

bool Core::on_scoreboard_button(bool quits) {
    if (guest() && !quits) return refuse("The host decides how it goes on.");
    if (!quits || saves_run() || COOP_MUT("quits_like_alone")) return true;
    // What he carries lies between two scenes now, and the way to the main menu would forget it. Also when the host is
    // lost already, or when it was he who has hosted on in that run.
    const auto result = port_.read_result();
    const bool goes_on = another_day_.held() && result && !result->lost && !result->exit.to_hub;
    leave(goes_on ? "Saved. You can come back when the host goes on." : "You have left the game.", true);
    if (!guest()) journey_.to_the_hub();
    return false;
}

/// The connection is lost for good for the host or for my player's machine, and he is just being let in again: the run is the common one all the while, and goes on for him.
bool Core::between_two_sessions() const {
    return !registry_ && journey_.here_kind() == Kind::Facility && port_.may_come_back() && !COOP_MUT("who_dies_between_two_sessions_is_alone");
}

/// Once a death is ours it stays ours, also when the others have left before the game comes to this.
bool Core::on_player_died() {
    if (journey_.calling() || (!with_others() && !between_two_sessions() && (!dying_.ours() || COOP_MUT("forgets_whose_death")))) return true;
    dying_.take_over();
    return false;
}

bool Core::on_slow_motion(float speed, float duration, float ease_in, float ease_out) {
    if (!registry_) return true;
    const run::Slowdown slow = run::trimmed({.speed = speed, .duration = duration, .ease_in = ease_in, .ease_out = ease_out});
    if (host_) {
        slow_motion_.add(slow, registry_->host_time());
    } else if (run::sensible(slow)) {
        buffer_.clear();
        encode(slow, buffer_);
        registry_->send_event(rep::kNoEntity, kSlowAsk, buffer_, rep::Audience::host(), rep::Delivery::Ordered);
    }
    return false;
}

/// The generator asks in the first moment of the scene, and what we have seen last can be another level.
std::optional<i32> Core::flag(std::string_view ref) {
    if (!COOP_MUT("asks_in_the_last_scene") && look()) judge_arrival();
    if (seen().level != LevelState::Building) return std::nullopt;
    if (made_.visit != seen().visit) generator_asks();
    for (const FlagInfo& f : made_.flags)
        if (f.flag == ref && !COOP_MUT("flags_of_his_own")) return f.value;
    return std::nullopt;
}

int Core::generator_asks() {
    if (!COOP_MUT("asks_in_the_last_scene") && look()) judge_arrival();
    made_ = {.visit = seen().visit};
    if (!registry_ || journey_.here_kind() != Kind::Facility) return 1;
    std::optional<RunInfo> run;
    if (blocks_spawns()) {
        run = journey_.run();
    } else if (host_ && opened_one_ && (run = port_.read_run())) {
        // As he has told the others when he set out. When the game has loaded a level once more by itself that word still holds.
        const RunInfo* told = world_info_.run ? &*world_info_.run : nullptr;
        if (told && (told->id != run->id || told->stage != run->stage)) told = nullptr;
        run->players = told ? told->players : u8(1);
        run->flags = told && !COOP_MUT("the_hosts_generator_asks_his_save") ? told->flags : std::vector<FlagInfo>{};
    }
    if (run) made_ = {seen().visit, run->id, run->stage, run->players, std::move(run->flags)};
    return made_.players;
}

// ---- frame

void Core::update(double now) {
    clock_.advance(now, seen().speed);
    look();
    look_after_what_he_has_earned();
    see_whether_it_goes_on();
    another_day_.look_after_his_things(
        {.kind = journey_.here_kind(), .visit = seen().visit, .loading = seen().loading, .hosts_run = !saves_run(), .own = journey_.things_are_his()});
    // However he has got there: he was on his way when the session began, for example.
    if (registry_ && journey_.here_kind() == Kind::Start && !seen().loading && !COOP_MUT("plays_from_the_menu")) leave(kMainMenu, true);
    if (!guest() || COOP_MUT("rules_of_his_own")) rules_ = my_rules();
    if (registry_ && host_) host_update();
    if (registry_ && !host_) guest_update();
    write_down_the_freed();
    remember();
    tell_rules();

    journey_.in_the_dark(arrival_.dark());
    journey_.update();
    handle_trouble();
    if (journey_.take_come_back()) arrival_.once_more();

    const bool facility = journey_.here_kind() == Kind::Facility;
    const bool others = with_others();
    if (keeps_dead_ != others && journey_.here_kind() != Kind::None && !seen().loading) {
        keeps_dead_ = others;
        port_.keep_dead(others);
    }
    which_level();
    // The host is at the results of another level than the one that stands here, or in a daily run of which my player is still to read what it costs him, or has not said yet where he
    // is, and this level is my player's own. It is a place to wait in: nobody counts there, and nobody is there to be watched.
    const bool reads = journey_.step() == Journey::Step::Read && !COOP_MUT("he_lies_there_while_he_is_to_read");
    const bool waits = guest() && (journey_.step() == Journey::Step::Wait || reads || (!journey_.in_a_hosts_level() && !COOP_MUT("the_first_moment_counts"))) && !COOP_MUT("counts_where_he_waits");
    run::Dying::Situation dying;
    dying.dead = seen().dead;
    dying.resetting = seen().resetting;
    dying.with_others = others || between_two_sessions();
    dying.stays_here = !seen().loading && !journey_.leaving() && phase_.phase != Phase::Over && journey_.stay() != Arrival::Stay::Passing &&
                       (!facility || seen().level == LevelState::Playing);
    dying.counts = facility && !waits;
    dying.waits = waits;
    dying.respawns = tally_.respawns;
    // (The host of a level into which he has just come can be gone before he has said which one it is: then what is known is of another one.)
    dying.before = knows_the_level() || is_of_here() ? tally_.deaths : 0;
    // The session is over, and nobody is left whom he could watch. (While the mod tries to get back into it he waits.)
    if (!registry_ && dying_.out() && !port_.may_come_back() && !COOP_MUT("out_for_ever")) tally_.spared = tally_.deaths;
    dying.spared = tally_.spared;
    const bool waited = !dying_.spared();
    const bool was_out = dying_.out();
    dying_.update(clock_, dying, port_);
    if (dying_.out() != was_out) owes_cards_ = dying_.out(), cards_again_ = 0;
    tally_.deaths = std::max(tally_.deaths, dying_.number());
    if (waited && dying_.spared() && registry_) port_.say(kTitle, "The last living player is gone. You are up again.");
    if (waits && was_out && !dying_.out() && journey_.in_a_hosts_level()) port_.say(kTitle, "The level is over. You are up again.");
    if (dying_.take_back_again() && !journey_.leaving()) arrival_.once_more();
    if (dying.stays_here) lay_him_down();
    leave_cards();
    // (He falls and lies there for a moment first. Without a session, too: he waits for his host, and may walk about. But not away from where his cards are to lie.)
    const bool haunts = dying_.out() && dying.stays_here && facility && (laid_down_ || dying_.since(clock_) >= Watching::kBegins) && !(registry_ && owes_cards_);
    watching_.update(clock_, {.haunts = haunts, .unseen = comes_to_watch(), .speed = double(seen().speed)}, port_);

    // Only now: whose time is over is not dead any more when the level is judged.
    if (registry_ && host_) host_phase();

    judge_arrival();
    arrival_.act(seen(), port_);

    if (registry_) slow_motion_.play(host_ ? slow_motion_.list() : slowdowns_, registry_->host_time(), port_);
    update_life();
    tell_that_his_loot_is_home();
    update_shows();
    update_views();
    tell_respawns();
}

void Core::handle_trouble() {
    const Journey::Trouble trouble = journey_.take_trouble();
    if (trouble == Journey::Trouble::None) return;
    if (journey_.sets_out()) {
        port_.say(kTitle, "The game did not go to that level.");
        return journey_.stay_where_he_is();
    }
    std::string text;
    switch (trouble) {
        case Journey::Trouble::Missing:
            // What it is stands last: a message has room for some fifteen words, and the panel for twelve. The log has it too.
            text = std::string(lacks(journey_.what())) + journey_.what().substr(journey_.what().rfind('/') + 1) + ")";
            break;
        case Journey::Trouble::OnlyStock: text = "Without \"run\" you cannot come along into a level. More in the options."; break;
        case Journey::Trouble::Generator: text = "The level could not be built here."; break;
        case Journey::Trouble::OtherLevel: text = "Your level differs from the host's. You both need the same version."; break;
        case Journey::Trouble::Unready: return leave("This scene could not be made ready for playing together.");  // the host plays on alone
        case Journey::Trouble::End: text = "The game did not find the way out of the level."; break;
        default: text = "The game did not go to the next scene."; break;
    }
    if (guest()) return leave(text);
    if (registry_) port_.say(kTitle, text + " Everybody goes back to the hub.");
    journey_.to_the_hub();
}

run::Rules Core::my_rules() {
    run::Rules rules = port_.own_rules();
    const bool level = journey_.here_kind() == Kind::Facility;
    if (level && registry_ && settled_.visit != seen().visit) settled_ = {seen().visit, rules.respawns};
    rules.respawns_here = level && settled_.visit == seen().visit && !COOP_MUT("respawns_change_in_the_middle") ? settled_.respawns : rules.respawns;
    return rules;
}

/// Everybody reads it when the host turns the switch, and also who comes to a game in which friendly fire is off. How one comes back is
/// told when a level begins.
void Core::tell_rules() {
    const bool changed = std::exchange(told_rules_, rules_).friendly_fire != rules_.friendly_fire;
    if (changed && with_others() && !COOP_MUT("rules_change_in_silence")) port_.say(kTitle, rules_.friendly_fire ? "Friendly fire is on." : "Friendly fire is off.");
}

void Core::update_life() {
    // As it is now, when he has just been put into his tube: whoever hears that it is free has to hear at once that it is not.
    const Seen s = arrival_.begun() && !COOP_MUT("seen_before_he_comes") ? port_.look() : seen();
    Life life = Life::Alive;
    if ((s.dead || (laid_down_ && dying_.dead())) && !dying_.waking(clock_))
        life = Life::Dead;
    else if (s.grinding || journey_.leaving() || s.level == LevelState::Finished)
        life = Life::Leaving;
    else if (s.in_tube)
        life = Life::Arriving;
    else if (arrival_.busy() || arrival_.skipped() || s.dead || s.resetting || s.level == LevelState::Building || s.level == LevelState::Built)
        life = Life::Waiting;
    const int deaths = here_in_a_level() && knows_the_level() ? tally_.deaths : 0;
    if (life == life_ && deaths == deaths_told_ && life_told_) return;
    life_ = life;
    deaths_told_ = deaths;
    life_told_ = true;
    port_.set_life(life, deaths);
}

void Core::update_shows() {
    const bool goes_on = phase_.phase != Phase::Over && !phase_.leaving;
    // Not clock_.step: his time goes on while a frame hangs here.
    const double passed = clock_.now - std::exchange(shown_at_, clock_.now), real = COOP_MUT("his_seconds_hang_with_mine") ? clock_.step : passed;
    const bool soon = (dying_.back_in(clock_) + Show::kWakes) * double(seen().speed) <= Show::kBirth - Show::kInTube;
    comes_already_ = dying_.dead() && dying_.ours() && (comes_already_ || soon) && !COOP_MUT("not_expected_any_more");
    for (rep::PeerId p = 0; p < rep::kMaxPeers; p++) {
        Show& show = shows_[p];
        const bool here = journey_.there() && p != registry_->self();
        const Life life = here ? port_.life_of(p) : Life::None;
        const bool out = here && watching(p);
        if (out && !out_[p] && came_[p]) port_.say("Out " + std::string(run::until(tally_.last)), letters::alone(port_.name_of(p)));
        out_[p] = out;
        came_[p] = here && registry_->phase(p) == PeerPhase::InWorld && (came_[p] || (life != Life::None && life != Life::Waiting));
        // Whoever is not here yet I see come, also when his first word is that he is in his tube. When it is I who has just come I do not.
        if (!here || (life == Life::None && COOP_MUT("sees_nobody_who_is_quick"))) {
            show.forget();
            continue;
        }
        show.update(life, clock_.step * double(seen().speed), real, wait_of(p));
        std::optional<Pose> exit;
        if (show.in_a_tube()) exit = port_.tube_over(p);
        else if (goes_on && show.back_soon(double(seen().speed)) && !registry_->silent(p)) exit = tube_of(p);
        if (exit) show.comes_out_of(*exit);
    }
}

/// Out of which one he will come when he is back from the dead. Nothing: nobody knows, or somebody else is in it, or can be by then.
std::optional<Pose> Core::tube_of(rep::PeerId peer) {
    const auto uses_the_hosts = [&](rep::PeerId p) {
        const run::Place* place = find_place(places_, p);
        return place ? place->shared : p == rep::kHost;
    };
    if (uses_the_hosts(peer)) {
        if (port_.tube_busy() && !COOP_MUT("comes_while_an_enemy_does")) return std::nullopt;
        for (rep::PeerId p = 0; p < rep::kMaxPeers; p++) {
            const Life life = p == registry_->self() ? life_ : port_.life_of(p);
            if (watching(p) && !COOP_MUT("a_watcher_blocks_the_tube")) continue;
            if (p != peer && uses_the_hosts(p) && (life == Life::Dead || life == Life::Waiting || life == Life::Arriving) && !COOP_MUT("comes_while_another_one_does")) return std::nullopt;
        }
    }
    if (const run::Place* his = find_place(places_, peer)) return port_.tube_at(his->exit, false);
    // The host has no place on the list. Those of his guests are his own tube, or stand beside it.
    return peer == rep::kHost && places_.count > 0 ? port_.tube_at(places_.items[0].exit, true) : std::nullopt;
}

run::Death Core::death() const {
    return {.dead = dying_.dead(), .back_in = dying_.back_in(clock_), .stock = dying_.dead() && !dying_.ours(), .number = dying_.number(), .of = run::lives(tally_.respawns), .out = dying_.out(), .last = tally_.last};
}

void Core::update_views() {
    run_.phase = phase_.phase;
    if (!registry_ && seen().level == LevelState::Playing) run_.phase = Phase::Playing;
    const WorldInfo* info = registry_ ? journey_.destination() : nullptr;
    if (info && info->run) {
        const RunInfo& r = *info->run;
        run_.id = r.id;
        run_.campaign = r.campaign_run;
        run_.stage = r.stage;
        if (const LevelInfo* level = r.level(); level && level->level != run_.level) run_.level = level->level;
    } else if (run_.id) {
        run_ = {.phase = run_.phase};
    }
    run_.countdown = {};
    if (countdown_ && registry_ && phase_.phase == Phase::Playing) run_.countdown = {true, countdown_->exit, countdown_->who, std::max(countdown_->ends - registry_->host_time(), 0.0)};

    using Step = Journey::Step;
    std::string_view status;
    switch (step()) {
        case Step::Rest:
        case Step::There: status = dying_.out() ? (tally_.last ? "You are out until the run ends" : "You are out until the next level") : phase_.phase == Phase::Gathering ? "Waiting for the others" : ""; break;
        case Step::Read:
        case Step::Finish:
        case Step::Revive:
        case Step::Show:
        case Step::Call: status = journey_.going_home() ? "Back to the hub" : guest() ? "Following the host" : "Leaving"; break;
        case Step::Load: status = "Loading"; break;
        case Step::Build: status = "The scene is being built"; break;
        case Step::Enter: status = host_ ? "" : "Waiting for the host"; break;
        case Step::Wait: status = "The host is at the results. You join at the next level."; break;
    }
    if (guest() && registry_->silent(rep::kHost)) status = port_.offline() ? "You have no network" : "The host is away";
    // Before he hosts there. (On the way to his hub he can still do it.)
    if (!registry_) status = seen().level == LevelState::Playing && hosts_level().run != 0 ? "This level is empty now: what was in it was the host's." : "";
    if (status_ != status) status_ = status;
}

// ---- client

void Core::guest_update() {
    if (unreadable_) {
        unreadable_ = false;
        leave("The host says something that this version of the mod does not understand.");
        return;
    }
    read_run_entity();
    using Notice = Journey::Notice;
    const Notice notice = phase_.phase == Phase::Over && !phase_.lost ? Notice::EndsLevel : phase_.leaving || phase_.lost ? Notice::Leaves : Notice::Stays;
    std::optional<run::Exit> exit;
    if (notice == Notice::EndsLevel && countdown_) exit = countdown_->exit;
    if (notice != notice_ || exit != notice_exit_) {
        notice_ = notice;
        notice_exit_ = exit;
        journey_.host_announces(notice, exit, phase_.leaving && reads_for(phase_.day) != Journey::Reads::Nothing);
    }
}

void Core::read_run_entity() {
    if (!registry_->in_world()) return;
    const rep::Entity* e = run_entity_ ? registry_->find(run_entity_) : nullptr;
    if (!e) {
        run_entity_ = rep::kNoEntity;
        registry_->each(kRun, [&](rep::Entity& found) { e = &found; });
        if (!e) return;
        run_entity_ = e->id;
    }
    if (const auto phase = run::decode_phase(e->state(field::kPhase))) phase_ = *phase;
    countdown_ = run::decode_countdown(e->state(field::kExit));
    if (const auto difficulty = run::decode_difficulty(e->state(field::kDifficulty)); difficulty && !COOP_MUT("difficulty_of_the_start")) difficulty_ = *difficulty;
    if (const auto rules = run::decode_rules(e->state(field::kRules)); rules && !COOP_MUT("rules_of_his_own")) rules_ = *rules;
    if (const auto freed = run::decode_freed(e->state(field::kFreed))) hear(*freed);
    fates_ = run::decode_fates(e->state(field::kDeaths));
    places_ = run::decode_places(e->state(field::kPlaces)).value_or(run::Places{});
    slowdowns_ = run::decode_slowdowns(e->state(field::kSlowdown)).value_or(run::Slowdowns{});
}

// ---- host

std::optional<WorldInfo> Core::describe(std::string_view scene, Reason reason, bool things, bool health) {
    WorldInfo info;
    info.scene = scene;
    info.reason = reason;
    info.things = things;
    info.health = health;
    info.difficulty = port_.own_difficulty();
    info.exit.to_hub = !broke_off_;
    const Kind kind = info.kind();
    const bool of_a_run = kind == Kind::Facility || kind == Kind::Scoreboard;
    if (of_a_run) {
        info.run = port_.read_run();
        if (!info.run || !info.run->level()) {
            COOP_ERROR("scene: there is no run to go to %s with", info.scene.c_str());
            return std::nullopt;
        }
        in_this_run();
    }
    info.freed = people_.been.told();
    if (!of_a_run) return info;
    // (A run that goes on after a start of the game has begun long ago, also when it is still in its first level.)
    if (reason == Reason::RunGoesOn && info.run->id != last_run_ && (!another_day_.goes_on() || COOP_MUT("pays_for_a_run_that_goes_on"))) {
        bool played = info.run->single.played;
        for (const BiomeInfo& biome : info.run->biomes)
            for (const LevelInfo& level : biome.levels) played |= level.played;
        if (!played) info.reason = Reason::RunStart;
    }
    people_for(*info.run, reason == Reason::RunGoesOn);
    info.run->players = u8(players_for(*info.run, reason == Reason::RunGoesOn));
    if (const auto result = kind == Kind::Scoreboard ? port_.read_result() : std::nullopt) info.exit = result->exit, info.time = result->time, info.alarm = result->alarm;
    if (info.ends_level() && !COOP_MUT("nobody_says_what_was_explored")) info.explored = port_.explored();
    last_run_ = info.run->id;
    return info;
}

/// Decided once for every level, when he sets out for it: who comes or goes while it stands changes only the next one.
int Core::players_for(const RunInfo& run, bool sets_out) const {
    if (!sets_out && journey_.here_kind() == Kind::Facility) return level_is_for();
    if (sets_out && !port_.levels_grow() && !COOP_MUT("for_two_without_the_feature")) return 1;
    if (made_.run == run.id && made_.stage == run.stage && !COOP_MUT("counts_again_for_the_same_level")) return made_.players;
    return sets_out ? company() : 1;
}

/// Decided together with the number of players, and for the same people: each of those who can be locked up in this level is there, with the chance of the
/// game, as long as somebody lacks him. The host's own generator is told the same.
void Core::people_for(RunInfo& run, bool sets_out) {
    // Without "run" his generator goes by his save, and that is what the others have to hear.
    if (sets_out && !port_.levels_grow() && !COOP_MUT("without_run_he_promises_cells")) return;
    if (made_.visit != 0 && made_.run == run.id && made_.stage == run.stage && !COOP_MUT("asked_again_for_the_same_level")) {
        for (FlagInfo& f : run.flags)
            for (const FlagInfo& then : made_.flags)
                if (then.flag == f.flag) f.value = then.value;
        return;
    }
    if (!sets_out || !run.campaign_run || run.flags.empty()) return;  // nobody is locked up anywhere else, and no generator asks
    std::array<run::About, size_t(rep::kMaxPeers) + mod::Notes::kMostNames> guests;
    size_t count = 0;
    std::string names = "\n";
    for (rep::PeerId p = 1; p < rep::kMaxPeers; p++) {
        if (registry_->phase(p) == PeerPhase::Absent || (registry_->phase(p) != PeerPhase::InWorld && COOP_MUT("only_who_plays_is_asked"))) continue;
        guests[count++] = said_by(p);
        names += port_.name_of(p).text + "\n";
    }
    // Whoever was in the last level, and comes when this one is made already: as many as it is for (go_on_if_noted), and they stand first in the note.
    if (const mod::Note* n = another_day_.goes_on() ? port_.noted() : nullptr)
        for (size_t i = 0; i < n->names.size() && i < n->about.size() && count < guests.size() && (i + 1 < n->players || COOP_MUT("whoever_was_ever_in_it_is_asked")); i++)
            if (names.find("\n" + n->names[i] + "\n") == std::string::npos) guests[count++] = run::decode_about({reinterpret_cast<const u8*>(n->about[i].data()), n->about[i].size()});
    const run::Values* own = own_people();
    for (FlagInfo& f : run.flags) {
        const int who = run::person_of(f.flag);
        if (who < 0) {
            COOP_WARN("run: %s says who is locked up in this level, and nobody knows him: the host's save counts", f.flag.c_str());
            continue;
        }
        const i32 hosts = own ? (*own)[size_t(who)] : f.value;
        f.value = run::for_all(who, hosts, {guests.data(), count});
        COOP_INFO("run: %s %s in this level (the host has %d, of the others %d have not found him)", std::string(run::kPeople[size_t(who)].name).c_str(), f.value == run::kLockedUp ? "can be locked up" : "is not", hosts,
                  int(std::count_if(guests.begin(), guests.begin() + std::ptrdiff_t(count), [&](const run::About& g) { return g.said && g.values[size_t(who)] < run::kFound; })));
    }
}

bool Core::open(const WorldInfo& info) {
    std::vector<u8> description;
    encode(info, description);
    if (registry_->open_world(description) == 0) return false;
    COOP_INFO("scene: world %u is %s (reason %d, for %d)", unsigned(registry_->world()), info.scene.c_str(), int(info.reason), info.run ? int(info.run->players) : 0);
    world_info_ = info;
    opened_one_ = true;
    referee_.reset();
    plan_.new_world(info.scene);
    places_ = {};
    slow_motion_.new_world();
    loading_ = {};
    countdown_.reset();
    phase_ = {.phase = info.kind() == Kind::Facility ? Phase::Building : Phase::None};
    difficulty_ = info.difficulty;
    life_told_ = false;

    std::vector<u8> phase, difficulty, rules, freed;
    encode(phase_, phase);
    encode(difficulty_, difficulty);
    encode(rules_, rules);
    encode(people_.been.told(), freed);
    const rep::FieldValue state[] = {{field::kPhase, phase}, {field::kDifficulty, difficulty}, {field::kRules, rules}, {field::kFreed, freed}};
    run_entity_ = registry_->spawn(kRun, {}, state);

    if (info.kind() == Kind::Facility && !COOP_MUT("whoever_was_ever_there_counts")) most_here_ = company();
    port_.plays(info.run && port_.can_be_saved(*info.run) && !ends_run(info) ? run_key(*info.run) : 0);
    note_run();
    return true;
}

/// Before the journey takes its step: every scene of the host has a world.
void Core::host_update() {
    hear_the_guests();
    if (another_day_.goes_on() && !opened_one_ && seen().loading) {
        // Out of the start screen, or alone out of the panel: he was on his way before the session was there.
        const auto info = describe(kFacilityRef, Reason::RunGoesOn, true, true);
        if (!info || !open(*info)) return leave("The others cannot come along to this place.");
        journey_.depart(registry_->world(), *info);
        return;
    }
    look_at_the_company();
    if (!journey_.astray() || journey_.here_kind() == Kind::Start || (opened_one_ && COOP_MUT("reload_unnoticed"))) return;
    const std::string scene(seen().scene);
    const auto info = describe(scene, opened_one_ ? Reason::Again : Reason::Here, port_.things_are_his(), false);
    if (!info || !open(*info)) return leave("The others cannot come to this place.");
    journey_.stay_here(registry_->world(), *info);
}

void Core::publish(rep::FieldId id, Bytes bytes) {
    const rep::Entity* e = registry_->find(run_entity_);
    if (e && !equal(e->state(id), bytes)) registry_->set_state(run_entity_, id, bytes);
}

template <class T>
void Core::publish_value(rep::FieldId id, const T& value) {
    buffer_.clear();
    encode(value, buffer_);
    publish(id, buffer_);
}

void Core::ask_exit(rep::PeerId who, const run::Exit& exit) {
    if (phase_.phase != Phase::Playing || !world_info_.run) return;
    if (!exit.to_hub) {
        RunInfo there = *world_info_.run;
        there.stage = exit.stage;
        if (!there.campaign_run || !there.level()) return;  // the game would throw
    }
    if (referee_.pulled(who, exit, registry_->host_time())) {
        COOP_INFO("run: player %d has pulled the lever of the exit %s", int(who), exit.to_hub ? "to the hub" : "to another level");
        return;
    }
    if (who == registry_->self()) refuse(letters::alone(port_.name_of(referee_.who())) + " is already at another exit.");
}

bool Core::all_have_come() const {
    if (COOP_MUT("the_host_starts_alone")) return true;
    for (rep::PeerId p = 1; p < rep::kMaxPeers; p++) {
        const PeerPhase phase = registry_->phase(p);
        if (phase != PeerPhase::Absent && phase != PeerPhase::InWorld && !registry_->silent(p)) return false;
    }
    return true;
}

/// After the journey has taken its step.
void Core::host_phase() {
    if (phase_.leaving && !seen().loading && clock_.played - leaving_since_ >= kLeaveAtLast) phase_.leaving = false;
    if (phase_.phase == Phase::Building && journey_.there()) {
        phase_.phase = world_info_.reason == Reason::RunStart || another_day_.goes_on() ? Phase::Gathering : Phase::Playing;
        gathering_since_ = clock_.awake;
    }
    if (phase_.phase == Phase::Gathering && (all_have_come() || clock_.awake - gathering_since_ >= kGather)) phase_.phase = Phase::Playing;
    keep_the_book();
    judge_level();
    host_shares();
}

void Core::judge_level() {
    for (rep::PeerId p = 1; p < rep::kMaxPeers; p++) {
        const PeerPhase phase = registry_->phase(p);
        loading_[p] = phase == PeerPhase::InWorld || phase == PeerPhase::Absent ? 0 : loading_[p] + clock_.step;
        silent_[p] = registry_->silent(p) ? silent_[p] + clock_.step : 0;
        no_number_[p] = port_.life_of(p) == Life::Dead && port_.deaths_of(p) == 0 ? no_number_[p] + clock_.step : 0;
    }
    if (phase_.phase != Phase::Playing) return;

    run::Few<run::Contender, size_t(rep::kMaxPeers)> all;
    const auto spared = [&](rep::PeerId p, bool dead) {
        return spared_[p] = dead && book_.of(p).is_spared() ? std::max(spared_[p], 0.0) + clock_.step : -1;
    };
    const bool dead = seen().dead && !dying_.waking(clock_);
    all.add({.peer = registry_->self(), .in_world = true, .dead = dead, .at_exit = port_.at_exit(registry_->self()), .spared = spared(registry_->self(), dead)});
    for (rep::PeerId p = 1; p < rep::kMaxPeers; p++) {
        if (registry_->phase(p) == PeerPhase::Absent) continue;
        const bool in_world = registry_->phase(p) == PeerPhase::InWorld;
        const Life life = port_.life_of(p);
        // (Who was put on his feet because "scene" was switched off there is out by the book, and plays.)
        all.add({.peer = p,
                 .in_world = in_world,
                 .loading = loading_[p],
                 .silent = silent_[p],
                 .dead = life == Life::Dead,
                 .at_exit = in_world && port_.at_exit(p),
                 .no_number = life == Life::Dead && port_.deaths_of(p) == 0 ? no_number_[p] : 1e9,
                 .out = life != Life::Alive && life != Life::Leaving && book_.of(p).out(rules_.respawns_here),
                 .spared = spared(p, life == Life::Dead)});
    }
    // Alone and dead: the game's own end is on its way.
    if (seen().dead && !dying_.ours() && !COOP_MUT("alone_is_not_stock")) return;
    const bool waited = referee_.counting();
    const run::Referee::Verdict verdict = referee_.update({all.items.data(), all.count}, registry_->host_time(), clock_.step);
    if (waited && !referee_.counting()) {
        std::string there;
        for (const run::Contender& c : all) there += " " + std::to_string(c.peer) + (!c.in_world ? " is loading," : c.dead ? " is dead," : c.at_exit ? " is there," : " is not,");
        COOP_INFO("run: nobody waits at the exit any more (%s):%s", verdict == run::Referee::Verdict::Ended ? "the level ends" : "it goes on", there.c_str());
    }
    if (verdict == run::Referee::Verdict::GoesOn) return;
    if (verdict == run::Referee::Verdict::Relief) {
        COOP_INFO("run: the last one who was up has gone, and whoever is dead gets up");
        return book_.spare_all();
    }
    phase_.phase = Phase::Over;
    phase_.lost = verdict == run::Referee::Verdict::Lost;
    countdown_.reset();
    // The others read there which way it goes: on the way to the hub the gate comes first.
    if (!phase_.lost) countdown_ = {referee_.exit(), referee_.who() == rep::kNoPeer ? registry_->self() : referee_.who(), registry_->host_time()};
    journey_.end_level({phase_.lost, referee_.exit()});
}

/// Everything that the others read.
void Core::host_shares() {
    if (run_entity_ == rep::kNoEntity) return;
    publish_value(field::kPhase, phase_);

    if (phase_.phase != Phase::Over) countdown_.reset();
    if (phase_.phase == Phase::Playing && referee_.counting()) countdown_ = {referee_.exit(), referee_.who(), referee_.ends()};
    if (countdown_)
        publish_value(field::kExit, *countdown_);
    else
        publish(field::kExit, {});

    if (clock_.awake - difficulty_at_ >= kLookAtDifficulty) {
        difficulty_at_ = clock_.awake;
        difficulty_ = port_.own_difficulty();
        publish_value(field::kDifficulty, difficulty_);
    }
    publish_value(field::kRules, rules_);
    publish_value(field::kFreed, people_.been.told());
    if (journey_.there() && here_in_a_level() && knows_the_level()) publish_value(field::kDeaths, book_.fates());

    slow_motion_.prune(registry_->host_time());
    publish_value(field::kSlowdown, slow_motion_.list());

    // From the moment on that the host himself comes out: the turns of those who share his tube begin after him. (He can be dead already.)
    if (!journey_.there()) return;
    if (!plan_.anchored() && (seen().in_tube || life_ == Life::Alive || (life_ == Life::Dead && !COOP_MUT("a_dead_host_gives_no_places"))))
        if (const auto tube = port_.own_tube()) plan_.anchor(*tube, registry_->host_time());
    run::Few<PlacePlan::Guest, size_t(rep::kMaxPeers)> guests;
    for (rep::PeerId p = 1; p < rep::kMaxPeers; p++)
        if (registry_->phase(p) != PeerPhase::Absent) guests.add({p, registry_->phase(p) == PeerPhase::InWorld, registry_->silent(p) ? Life::None : port_.life_of(p)});
    // Who has just come takes as long as anybody in a tube, and the others see it begin to let out somebody who is dead before that one is in it.
    if (plan_.assign({guests.items.data(), guests.count}, registry_->host_time(), port_, back_within(Show::kBirth))) {
        places_ = plan_.places();
        publish_value(field::kPlaces, places_);
    }
}

// ---- deaths

/// In every frame. A guest is certain only when the host has said how he calls the level: until then nobody is told how often he has died in it.
void Core::which_level() {
    if (!here_in_a_level() || seen().loading) return;
    Tally now = tally_;
    bool same = true;
    const bool known = knows_the_level();
    const WorldInfo* const there = guest() && world_here() != 0 ? journey_.destination() : nullptr;
    if (there && there->run) {
        same = there->run->id == now.run && there->run->stage == now.stage && (!fates_ || now.visit < 0 || now.visit == fates_->visit);
        if (same && !fates_) return;
        now.run = there->run->id;
        now.stage = there->run->stage;
        now.visit = fates_ ? fates_->visit : -1;
        now.last = there->run->in_the_last_level();
    } else if (host_ && registry_) {
        same = knows_the_level();
        now.run = port_.run_id();
        now.stage = {};
        now.visit = u8(seen().visit);
        now.last = world_info_.run && world_info_.run->in_the_last_level();
        book_.level(now.run, seen().visit);
    } else if (!guest() && saves_run()) {
        same = knows_the_level();
        now.run = 0;  // nobody comes back into a level of somebody who is alone
    } else {
        // Of a host who is gone, or somewhere else: he may come back into it, also when nobody has told him yet which one it is.
        if (known || is_of_here()) return;
        same = false;
        now.run = level_here().run;
        now.stage = level_here().stage;
        now.visit = -1;
    }
    if (!same && !known && !COOP_MUT("counts_go_on_in_the_next_level")) now.deaths = now.spared = now.before = came_with_ = 0;
    if (there ? fates_.has_value() : !guest() && (registry_ || saves_run())) now.seen_in = seen().visit;
    tally_ = now;
    if (!knows_the_level() || !registry_) return;
    tally_.respawns = rules_.respawns_here;
    const run::Fate fate = fate_of(registry_->self());
    const int here = tally_.deaths - came_with_;
    if (!COOP_MUT("coming_back_forgives")) tally_.deaths = std::max<int>(tally_.deaths, fate.deaths);
    tally_.spared = fate.spared;
    if (known) return;
    // He has just come. His score pays for as many as it knows of, when it is the one that he had here, and for those since he has come. All others were before it.
    const run::Bill* const old = tally_.given_in == seen().visit ? &tally_.given : earned_.what && earned_.level == level_here() ? &earned_.bill : nullptr;
    // It can know of one of which nobody else does: he has died while the host was away, and has been in another level since. (When the host has loaded this one anew nobody has died in it yet.)
    // When nobody had told him by then how the host counts it, it is that one, as for his own count.
    const int its = old == &tally_.given ? tally_.given_of : earned_.visit;
    const bool the_same = old && fates_ && (its < 0 || its == fates_->visit);
    if (the_same && !COOP_MUT("a_death_that_nobody_heard_of_is_free")) tally_.deaths = std::max(tally_.deaths, old->deaths + here);
    tally_.before = COOP_MUT("pays_for_old_deaths_again") ? 0 : std::max(tally_.deaths - here - (old ? old->often() : 0), 0);
}

/// Nobody has said yet which level it is: then with what he had to pay for when he has got his old score back, and by his own count.
run::Bill Core::bill() const {
    if (knows_the_level()) return {tally_.before, tally_.deaths};
    const bool given = tally_.given_in == seen().visit, his = is_of_here();
    if (!given && !his) return {};
    const run::Bill old = given ? tally_.given : run::Bill{came_with_, came_with_};
    return {old.before, old.deaths + (his ? tally_.deaths - came_with_ : 0)};
}

/// By what the host has written down, and by what he has said himself since.
run::Fate Core::fate_of(rep::PeerId peer) {
    run::Fate fate = host_ ? book_.of(peer) : fates_ ? fates_->of(peer) : run::Fate{.peer = peer};
    if (peer != registry_->self()) fate.deaths = std::max(fate.deaths, u8(port_.deaths_of(peer)));
    return fate;
}

/// He is out in the level that he comes into, and it is not settled yet. By his own count too: of a death in a gap of the network the host hears only now.
bool Core::is_out_here() {
    if (!guest() || !here_in_a_level() || let_in_ == seen().visit) return false;
    which_level();
    run::Fate fate = fate_of(registry_->self());
    if (!COOP_MUT("only_the_host_knows_who_is_out")) fate.deaths = std::max(fate.deaths, u8(tally_.deaths));
    return knows_the_level() && fate.out(rules_.respawns_here);
}

/// Once for every time that he comes into a level: is he out in it? Then he has stood nowhere before a tube would have had him, and that place would be where he wakes
/// up. (He can also have come out of one before the world was open for him: then he lies where he stands.)
void Core::lay_him_down() {
    // The connection is gone again before that: nobody says any more where he would lie, and he waits for it on his feet.
    if (!guest() && arrival_.skipped() && !COOP_MUT("left_in_the_dark")) return arrival_.once_more();
    if (!guest() || !here_in_a_level() || let_in_ == seen().visit || !knows_the_level() || seen().in_tube || seen().resetting) return;
    const bool nowhere = arrival_.skipped();
    if (seen().dead || !is_out_here()) {
        // Everybody has got up meanwhile.
        if (nowhere) arrival_.once_more();
        else let_in_ = seen().visit;
        return;
    }
    if (nowhere) {
        if (skipped_at_ == 0) skipped_at_ = clock_.awake;
        const run::Place* const place = find_place(places_, registry_->self());
        std::optional<Pose> exit = place ? std::optional(place->exit) : clock_.awake - skipped_at_ >= Arrival::kNoPlace ? port_.own_tube() : std::nullopt;
        if (!exit && clock_.awake - skipped_at_ < 2 * Arrival::kNoPlace) return;
        const Pose feet = place && place->shared ? place->back : exit ? Pose{exit->p - Vec3{0, kTubeExit, 0}, exit->q} : Pose{};
        if (!COOP_MUT("laid_down_in_the_void")) {
            port_.put_down(feet);
            port_.set_return_point(feet);
        }
    }
    COOP_INFO("run: my player is out in this level, and watches (%d deaths)", tally_.deaths);
    let_in_ = seen().visit;
    laid_down_ = true;
    arrival_.laid_down();
    dying_.lie_down(clock_, tally_.deaths);
    port_.lay_down(tally_.deaths);
    owes_cards_ = true;
}

/// They fall where he has died, once the host has written down that he is out. What falls in a gap of the network lies on this machine alone, and when the
/// connection is lost before the gap ends it is gone for everybody. Then he keeps them, and they fall when he is back.
/// What a friend has put into his open bag in the moment in which he died arrives after that: so it is done again every second, for as long as he is out.
void Core::leave_cards() {
    const bool again = dying_.out() && cards_again_ > 0 && clock_.awake >= cards_again_ && !COOP_MUT("a_card_that_comes_later_stays");
    if ((!owes_cards_ && !again) || !registry_ || (!host_ && fate_of(registry_->self()).deaths < tally_.deaths && !COOP_MUT("his_cards_fall_in_a_gap"))) return;
    owes_cards_ = false;
    cards_again_ = clock_.awake + kCardsAgain;
    port_.leave_cards();
}

/// Host.
void Core::keep_the_book() {
    if (!here_in_a_level() || !knows_the_level()) return;
    for (rep::PeerId p = 0; p < rep::kMaxPeers; p++) {
        if (registry_->phase(p) == PeerPhase::Absent) {
            book_.left(p);
            continue;
        }
        book_.here(p, port_.lasting_id(p));
        const int deaths = p == registry_->self() ? tally_.deaths : registry_->phase(p) == PeerPhase::InWorld ? port_.deaths_of(p) : 0;
        book_.died(p, deaths);
    }
}

/// Seconds from his death until he is in his tube, as far as it is known here.
double Core::wait_of(rep::PeerId peer) {
    if (!here_in_a_level()) return run::kRespawn;
    const run::Fate fate = fate_of(peer);
    return fate.deaths == 0 || fate.is_spared() ? run::kNever : run::wait_after(rules_.respawns_here, fate.deaths);
}

bool Core::watching(rep::PeerId peer) {
    if (!registry_ || peer == registry_->self()) return dying_.out();
    return here_in_a_level() && port_.life_of(peer) == Life::Dead && fate_of(peer).out(rules_.respawns_here);
}

/// When a level begins in which it is another one than in the last, and to everybody once in a session.
void Core::tell_respawns() {
    if (!with_others() || !here_in_a_level() || !knows_the_level() || phase_.phase != Phase::Playing || life_ != Life::Alive || dark()) return;
    if (std::exchange(told_respawns_, tally_.respawns) == tally_.respawns) return;
    switch (tally_.respawns) {
        case run::Respawns::None: return port_.say("Respawns: none", "Whoever dies is out " + std::string(run::until(tally_.last)) + ".");
        case run::Respawns::Strict: return port_.say("Respawns: strict", "You come back once, after 10 seconds.");
        case run::Respawns::Relaxed: return port_.say("Respawns: relaxed", "You come back three times, after 10, 20 and 30 seconds.");
    }
}

// ---- who is found

/// The runs that my player has been in belong to his save: the game has been started again, or he plays another profile than before.
void Core::recall() {
    const std::vector<u8>* const kept = port_.kept();
    if (kept == nullptr || *kept == people_.kept || COOP_MUT("a_crash_makes_him_a_stranger")) return;
    const run::Been been = run::decode_been(*kept);
    people_ = {.been = been, .noted = been, .kept = *kept};
    another_day_.recall_sets(been.sets_at_home);
}

/// Every frame. Whoever is not in his save yet is not known in the file either: if the game ends now, he hears of him again.
void Core::remember() {
    run::Been now = COOP_MUT("written_down_before_he_has_him") ? people_.been : people_.been.without(people_.owed);
    now.sets_at_home = another_day_.sets_at_home();
    if (now == people_.noted || port_.kept() == nullptr) return;
    people_.noted = now;
    people_.kept.clear();
    encode(now, people_.kept);
    port_.keep(people_.kept);
}

/// The run that the game has is the one in which my player is now. Whoever goes on by himself with the run of a host, from out of his level or another
/// day, goes a way of his own from there: it has freed whom it had freed until then, and has a number of its own. False: nobody can be locked up in it.
bool Core::in_this_run() {
    recall();
    const u64 id = port_.run_id();
    const bool his = people_.theirs.id == id && (guest() || (!registry_ && !saves_run()) || COOP_MUT("hosts_on_in_the_hosts_run"));
    if (const People::Run& known = his ? people_.theirs : people_.mine; known.number != 0 && known.id == id) {
        people_.been.enter({.number = known.number});
        return true;
    }
    const auto run = port_.read_run();
    if (!run || !run->campaign_run) return false;
    run::Been::Run now{.number = u32(id), .own = true, .key = run_key(*run)};
    if (const run::Been::Run* before = COOP_MUT("nobody_was_freed_another_day") ? nullptr : people_.been.with(now.key)) {
        now.freed = before->freed;
        now.number = before->own || COOP_MUT("all_ways_on_are_one") ? before->number : u32(mix64(before->number ^ std::bit_cast<u64>(clock_.now))) | 1;
    }
    people_.mine = {id, now.number};
    people_.been.enter(now);
    return true;
}

/// The word about whom a run has freed belongs to that run, and to everybody who has been in it. No number of a player stands in it: that one can be
/// somebody else's by the time. Each of them is owed once for a run, and not whenever he is missing: he can have been killed in the hub since.
void Core::hear(const run::FreedRuns& told) {
    if (COOP_MUT("freed_only_by_the_door") || (journey_.here_kind() != Kind::Facility && COOP_MUT("freed_for_who_stands_in_the_level"))) return;
    for (const run::Freed& one : told) people_.owed |= people_.been.hears(one);
}

run::About Core::said_by(rep::PeerId p) const { return registry_->phase(p) == PeerPhase::Absent ? run::About{} : run::decode_about(port_.told_by(p)); }

bool Core::has_not_found(rep::PeerId p, std::string_view flag) const {
    const int who = run::person_of(flag);
    if (who < 0 || !registry_) return false;
    const run::About his = said_by(p);
    return his.said && his.values[size_t(who)] < run::kFound;
}

/// Host. A guest can be heard from the moment on in which he is a player, also as long as he has no entity: he is loading, or waits for the next level.
void Core::hear_the_guests() {
    bool news = false;
    for (rep::PeerId p = 1; p < rep::kMaxPeers; p++) {
        const run::About now = said_by(p);
        news |= std::exchange(said_[p], now) != now && now.said;
        hear(now.freed);
    }
    if (news && !COOP_MUT("the_note_keeps_his_old_word")) note_run();
}

void Core::is_free(std::string_view flag) {
    const int who = run::person_of(flag);
    if (who < 0 || !in_this_run()) return;
    people_.been.frees(who);
    remember();
    if (const run::Values* own = own_people(); own && (*own)[size_t(who)] < run::kFound) tell_that_he_is_free(who);
}

/// "run" is switched off here, and the level that is to come is not there yet: his generator goes by this very save, and would make another one.
bool Core::goes_by_his_save() const {
    if (!registry_ || port_.levels_grow()) return false;
    const WorldInfo* to = journey_.destination();
    return seen().level == LevelState::Building || (to && to->kind() == Kind::Facility && journey_.world_here() != journey_.world());
}

void Core::write_down_the_freed() {
    if (people_.owed == 0 || (goes_by_his_save() && !COOP_MUT("written_before_he_has_built"))) return;
    for (int who = 0; who < int(run::kPeople.size()); who++) {
        if (!(people_.owed & run::bit_of(who))) continue;
        const Port::Found found = port_.found(who);
        if (found == Port::Found::NotNow && !COOP_MUT("written_between_two_scenes")) continue;
        people_.owed &= u8(~run::bit_of(who));
        COOP_INFO("run: %s was freed; my player %s", std::string(run::kPeople[size_t(who)].name).c_str(), found == Port::Found::New ? "has found him too" : "had him already");
        if (found == Port::Found::New) tell_that_he_is_free(who);
    }
}

void Core::tell_that_he_is_free(int who) {
    if (!with_others() || port_.stands_by(who)) return;
    // A hub asks the save once, when it is loaded: in the one where he stands the store stays shut.
    const bool in_a_hub = journey_.here_kind() == Kind::Hub && !COOP_MUT("he_is_in_the_hub_where_he_stands");
    port_.say(kTitle, std::string(run::kPeople[size_t(who)].name) + (in_a_hub ? " is free, and in your hub when you come back." : " is free, and in your hub from now on."));
}

const run::Values* Core::own_people() {
    if (const auto now = port_.own_people()) own_ = now;
    return own_ ? &*own_ : nullptr;
}

std::vector<u8> Core::about() {
    run::About me;
    for (const run::Freed& one : people_.been.told())
        if (one.who != 0) me.freed.add(one);
    if (const run::Values* own = own_people()) me.said = true, me.values = *own;
    std::vector<u8> bytes;
    if (me != run::About{}) encode(me, bytes);
    return bytes;
}

// ---- what he has earned

/// The one in which he stands because of a host. Run 0: none.
run::LevelId Core::hosts_level() const { return journey_.in_a_hosts_level() ? journey_.level_here() : run::LevelId{}; }

/// He is about to go out of a level of a host that has not ended for him: the connection was lost, the host has gone or has gone somewhere else. When he goes
/// by himself because its host is lost it is the same.
void Core::take_along_what_he_has_earned(Kind to) {
    if (to == Kind::Scoreboard || to == Kind::Start || !(journey_.calling() || journey_.going_home()) || hosts_level().run == 0) return;
    if (!earned_.what && !COOP_MUT("what_he_has_earned_stays_there")) earned_ = {port_.earnings(hosts_level()), hosts_level(), bill(), knows_the_level() ? tally_.visit : -1};
}

/// He is back in the level of a daily run out of which he had gone home. Nothing has been given for his points there, so he goes on with them.
void Core::take_up_what_has_waited() {
    if (!earned_.what && waits_.what && journey_.level_here() == waits_.level && !COOP_MUT("his_points_of_the_day_are_gone")) earned_ = std::exchange(waits_, {});
}

/// Where he comes to decides what becomes of it: in the same level he goes on with it, everywhere else it is his.
void Core::look_after_what_he_has_earned() {
    if (!earned_.what || seen().loading || journey_.here_kind() == Kind::None) return;
    if (journey_.level_here() == earned_.level && !COOP_MUT("the_same_level_is_a_new_one")) {
        if (!port_.give_back(*earned_.what)) return;
        if (!COOP_MUT("deaths_get_lost_on_the_way")) tally_.given = earned_.bill, tally_.given_in = seen().visit, tally_.given_of = earned_.visit;
        came_with_ = tally_.deaths;
        COOP_INFO("run: what he had earned in level %d/%d is there again", earned_.level.stage.biome, earned_.level.stage.stage);
    } else {
        const Port::Paid paid = port_.pay_out(*earned_.what);
        if (paid == Port::Paid::NotNow) return;
        COOP_INFO("run: what he had earned in level %d/%d is his", earned_.level.stage.biome, earned_.level.stage.stage);
        loot_is_home_ |= paid == Port::Paid::Loot;
        if (earned_.what->only_for_results) waits_ = earned_;
    }
    if (!COOP_MUT("gets_it_again_and_again")) earned_ = {};
}

void Core::tell_that_his_loot_is_home() {
    if (!loot_is_home_ || seen().loading || life_ != Life::Alive) return;
    loot_is_home_ = false;
    port_.say(kTitle, "What you have sent off by tube is in your stash.");
}

// ---- a run that goes on another day

std::optional<AnotherDay::Standing> Core::standing() const {
    const WorldInfo* const here = !registry_ ? nullptr : host_ ? (opened_one_ ? &world_info_ : nullptr) : journey_.destination();
    if (!here || !here->run || !port_.can_be_saved(*here->run)) return std::nullopt;
    AnotherDay::Standing now{.run = *here->run, .next = here->run->stage, .players = here->run->players, .hosted = host_ && (saves_run() || COOP_MUT("who_hosts_on_is_the_host")), .difficulty = here->difficulty};
    if (here->kind() == Kind::Scoreboard) {
        now.over = ends_run(*here);
        now.next = here->exit.stage;
        // Whoever has gone a second before the host has saved was in it all the same.
        if (host_) now.players = COOP_MUT("who_quits_first_does_not_count") ? company() : most_here_;
    } else if (host_) {
        now.players = std::max(now.players, most_here_);
    }
    return now;
}

void Core::note_run() {
    const auto now = standing();
    if (!now) return;
    // A host with whom nobody has ever been has a run like any other. Without the feature "run" its next level would be one for a single player.
    const bool common = !now->hosted || company() > 1 || another_day_.noted(run_key(now->run));
    if (now->over || (common && (!now->hosted || port_.levels_grow()))) another_day_.stands(*now);
}

void Core::look_at_the_company() {
    const int now = company();
    most_here_ = std::max(most_here_, now);
    if (std::exchange(company_noted_, now) < now) note_run();
}

void Core::run_was_saved() {
    const bool together = registry_ && host_;
    if (together) note_run();
    another_day_.was_saved(together);
}

bool Core::takes_out_a_common_run() const {
    const mod::Note* n = port_.noted();
    if (!n || !n->hosted) return false;
    const auto run = port_.read_run();
    return run && run_key(*run) == n->run;
}

bool Core::gets_the_set() {
    // What is lent in free play does not go home with him.
    return !journey_.things_are_his() || another_day_.gives_the_set();
}

/// The game goes into a level, and nobody is with him.
void Core::go_on_if_noted() {
    if (journey_.here_kind() != Kind::Start && !journey_.sets_out()) return;
    const int players = another_day_.goes_on_with();
    if (players == 0) return;
    const auto run = port_.read_run();
    made_ = {.run = run->id, .stage = run->stage, .players = players};
    if (COOP_MUT("a_level_for_one_after_a_start")) made_.players = 1;
    COOP_INFO("scene: a run with others goes on at %d/%d, for %d", run->stage.biome, run->stage.stage, players_for(*run, true));
    port_.open_session();
}

/// Until he is in the level, or has not got there.
void Core::see_whether_it_goes_on() {
    if (!another_day_.goes_on() || seen().loading) return;
    const Kind here = journey_.here_kind();
    if (here != Kind::Facility) {
        if (here == Kind::Start || !journey_.sets_out()) another_day_.is_on();
        return;
    }
    if (registry_ && (seen().level != LevelState::Playing || phase_.phase != Phase::Playing || seen().in_tube || arrival_.busy() || dark())) return;
    another_day_.is_on();
    const mod::Note* n = port_.noted();
    if (!registry_ || !host_ || company() > 1 || !n || n->names.empty()) return;
    port_.say(kTitle, "Your game is open. " + (n->names.size() > 1 ? "The others" : net::short_name(n->called(0))) + " can come back into your run.");
}

std::string Core::set_out(Bytes world) {
    std::optional<WorldInfo> to = decode_world(world);
    if (!to || to->kind() != Kind::Facility) return "This version of the mod cannot go on with that run.";
    if (guest()) return std::string(kHostLeads);
    if (look()) judge_arrival();  // the mod can have woken up for this
    if (seen().loading || journey_.going_home() || journey_.leaving() || journey_.sets_out()) return "Wait until the scene is loaded.";
    if (const std::string what = port_.missing(*to); !what.empty()) return std::string(lacks(what)) + what.substr(what.rfind('/') + 1) + ")";
    // The same run, and another object than the one with which anybody else has gone on, or he himself before: the levels of one of them are not those of the other.
    to->run->id = mix64(to->run->id ^ std::bit_cast<u64>(clock_.now)) | 1;
    to->run->players = 1;  // it is not one that has to fit another machine
    journey_.set_out(*to);
    return {};
}

const char* why_no_session(Kind scene, bool loading, bool introduced) {
    if (scene == Kind::None || loading) return "Wait until the scene is loaded.";
    if (scene == Kind::Start) return "Continue your game first.";
    if (!introduced) return "Finish the introduction of the game first: follow your new friend.";
    return nullptr;
}

}  // namespace coop::scene
