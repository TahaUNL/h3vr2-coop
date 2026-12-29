// Scenes, runs and time of one machine in one piece: what the glue tells and asks. It has the same code for the
// host and for the others; without a session it lets the game do what it always does (docs/SCENES.md).
#pragma once

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/mutation.hpp"
#include "game/run/been.hpp"
#include "game/run/deaths.hpp"
#include "game/run/dying.hpp"
#include "game/run/referee.hpp"
#include "game/run/run_state.hpp"
#include "game/run/slow_motion.hpp"
#include "game/scene/another_day.hpp"
#include "game/scene/arrival.hpp"
#include "game/scene/clock.hpp"
#include "game/scene/journey.hpp"
#include "game/scene/places.hpp"
#include "game/scene/port.hpp"
#include "game/scene/shows.hpp"
#include "game/scene/watching.hpp"
#include "rep/replicator.hpp"

namespace coop::scene {

/// The last level that was made on this machine, for how many players, and with whom.
struct MadeFor {
    u32 visit = 0;  // the scene in which it stands. 0: it is still to be made
    u64 run = 0;    // 0: nobody else was there
    run::Stage stage;
    int players = 1;
    std::vector<FlagInfo> flags;  // what its generator was told. One that is missing: it went by the own save
};

/// Whom the runs of my player have freed, and what is still to be done about it. It outlives the level, the session and the feature.
struct People {
    run::Been been;
    u8 owed = 0;             // my player has not got them into his save yet. One bit for each of run::kPeople
    run::Been noted;         // as the file has it
    std::vector<u8> kept;    // the same, in its bytes: those of another profile are others
    struct Run {
        u64 id = 0;      // RunInfo::id
        u32 number = 0;  // run::Been::Run::number
    } theirs, mine;  // the last run of a host whose guest my player was, and the last one of his own
};

/// Host: how one comes back in the level of this scene. It is settled as soon as others can be there, and what he chooses meanwhile
/// counts for the next one: nobody who waits to get up again is out because of it.
struct Settled {
    u32 visit = 0;
    run::Respawns respawns = run::Respawns::Relaxed;
};

/// How often my player has died in the level that stands, by his own count. So the sign before his eyes is right at once, whatever the network does, and a
/// death of which the host has never heard is not forgotten. It belongs to a level and goes on when he comes back into it.
struct Tally {
    // Which level it is: the run, and the scene in it as the host counts his (Fates::visit; -1: not told yet).
    u64 run = 0;
    run::Stage stage;
    int visit = -1;
    u32 seen_in = 0;  // my own scene of which it is certain that it is this level
    int deaths = 0, spared = 0;  // run::Fate
    int before = 0;              // run::Bill of the score that he has here
    run::Bill given;             // … and with which one he has got it back, in the scene `given_in`
    u32 given_in = 0;
    int given_of = -1;           // Earned::visit
    bool last = false;           // no level comes after it
    run::Respawns respawns = run::Respawns::Relaxed;  // that counts there
};

/// What my player has earned in a level of a host out of which he was taken before its end. It is on its way with him, to wherever he comes.
struct Earned {
    std::shared_ptr<Earnings> what;
    run::LevelId level;  // where he has earned it
    run::Bill bill;      // and what it has to pay for
    int visit = -1;      // Tally::visit: the host can have loaded that level anew since
};

/// Which scene my player stood in when the session was over for this feature, and the world that it belonged to.
struct Stood {
    u32 visit = 0;
    rep::WorldId world = 0;
    MadeFor made;
    u64 set_of = 0;  // AnotherDay::set_of()
    Settled settled;
    People people;
    Tally tally;
    run::Book book;
    u32 let_in = 0;  // the visit in which it was settled whether he is out in this level when he comes in
    Earned earned, waits;
    HostsLevel level;
};

class Core {
public:
    // Seconds.
    static constexpr double kGather = 20;     // how long the first start of a run waits for the others
    static constexpr double kLeaveAtLast = 4;  // of game time: a grinder has the host, and he is still here
    static constexpr double kLookAtDifficulty = 1;
    static constexpr double kCardsAgain = 1;  // seconds between two looks for cards on somebody who is out
    static constexpr double kNobodyThere = 5;  // who comes back to watch sees after that, also when there is no place beside anybody

    /// `stood`: of the core before this one, when the feature was switched off in the middle of a session.
    explicit Core(Port& port, Stood stood = {})
        : port_(port), journey_(port, stood.level), another_day_(port, stood.set_of, stood.people.been.sets_at_home), stood_(stood), made_(stood.made), settled_(stood.settled),
          tally_(stood.tally), book_(stood.book), let_in_(stood.let_in), people_(stood.people), earned_(stood.earned), waits_(stood.waits) {}
    Stood stood() const {
        Stood now{stood_.visit, stood_.world, made_, another_day_.set_of(), settled_, people_, tally_, book_, let_in_, earned_, waits_, stood_.level};
        now.people.been.sets_at_home = another_day_.sets_at_home();
        return now;
    }
    /// See AnotherDay.
    const run::Been::Sets& sets_at_home() const { return another_day_.sets_at_home(); }
    /// The feature is about to be switched off.
    void let_go() { another_day_.let_go(); }

    // ---- the session, and what the registry tells
    void session_started(bool host, rep::Replicator& registry);
    void session_ended();
    void world_opened();
    void event(rep::EventKind kind, Bytes bytes, rep::PeerId from);

    /// Once per frame, before the game's scripts. `now`: monotonic seconds.
    void update(double now);

    // ---- what the game is about to do, asked from hooks. True: it may.
    // Whoever is stopped is told why. Stop him where he presses, before anything has been paid or changed; the first
    // one here is the last net.
    /// FLSceneManager.SceneTransitionAsync. If not: give the game null, which it takes for "nothing is loading". If so:
    /// ranges::before_leaving_scene() comes before the original, also without a session.
    bool on_travel(std::string_view scene, Keep keep, bool health);
    /// SceneManager.LoadScene, called by the game directly.
    bool on_raw_load();
    /// SosigGrinder.GrindPlayer of a terminal that leads to another scene. Not for exits of levels.
    bool on_terminal();
    /// SosigGrinder.TryGrindPlayer of an exit.
    bool on_exit_lever(const run::Exit& exit);
    /// FacilityLevelExit.PlayerEntered: the net behind it.
    bool on_exit_entered(const run::Exit& exit);
    /// GoToDestination and GoToFacility of the panels in the hub, "return to hub" of the wrist menu. `day`: of the daily run that he has chosen. A grinder
    /// comes next, if nobody else refuses.
    bool on_panel(i32 day = run::kNoDay);
    /// Continue, exit to hub, restart; or `quits`: to the main menu, and before that the game saves the run if it goes on.
    bool on_scoreboard_button(bool quits);
    /// Facility.PlayerDied.
    bool on_player_died();
    /// TimeManager.StartSlowdown.
    bool on_slow_motion(float speed, float duration, float ease_in, float ease_out);
    /// Facility.SaveInProgressRun: never the run of somebody else, also when the session is over.
    bool saves_run() const { return journey_.run().id == 0 || COOP_MUT("saves_the_hosts_run"); }
    /// It was: his game has written the run into its save, at the level that comes, and what he carries.
    void run_was_saved();
    /// Facility.ClearInProgressRun: the game takes the run that it goes on with out of the save. True: others were in it.
    bool takes_out_a_common_run() const;
    /// Facility.GetStartingEquipment, in the first level of a run. No: he has it already.
    bool gets_the_set();
    /// He is in a level or at its results, alone or as the host, and the run is his.
    bool in_own_run() const { return !guest() && (journey_.here_kind() == Kind::Facility || journey_.here_kind() == Kind::Scoreboard) && saves_run(); }
    /// TimeManager.Pause and Audio.PauseAllSounds.
    bool stops_time() const { return !with_others(); }

    /// The coroutine that puts the player into a level: not yet.
    bool holds_spawn();
    /// SosigExtruder.ExtrudePlayer, called by the game for one of its own tubes. For Tube::Mine: tube_place().
    Arrival::Tube on_tube();
    const run::Place& tube_place() const { return arrival_.place(); }
    /// Host: somebody waits for the scene's own tube, is in it, or will be in it so soon that an enemy who comes now would be in his way. No enemy
    /// comes out of it before all of them are out.
    bool tube_is_promised() const;
    /// FlagManager.GetFlagValue while a level is generated. Nothing: the own save counts.
    std::optional<i32> flag(std::string_view ref);
    /// CreateLevelLayout: for how many players is this level? 1: it is to be the one of the game. Once for every level.
    int generator_asks();
    /// TrappedNPC.SetFree, and he was not free yet: the game writes it into the save of my player now.
    void is_free(std::string_view flag);
    /// See scene::about().
    std::vector<u8> about();
    /// See scene::has_not_found().
    bool has_not_found(rep::PeerId, std::string_view flag) const;

    // ---- a run that goes on another day
    /// How the common run of this game stands right now goes into the note. Whatever makes it stand otherwise calls this; it can be called at any time,
    /// also from hooks, and does nothing when there is no such run.
    void note_run();
    /// My player goes on with a run from here, out of the `world` of a note: he alone, or with everybody who is his guest. If he was its host his session
    /// opens for it. A sentence when it is not possible; empty: he is on his way.
    std::string set_out(Bytes world);
    /// A noted run is on its way out of the start screen, or from the panel: a session may begin although a scene loads.
    bool goes_on() const { return another_day_.goes_on(); }
    /// The run in whose level or at whose results he is has a note, and is his: what becomes of it decides what becomes of the note.
    bool plays_the_noted_run() const { return another_day_.plays_the_noted_run(); }
    /// The level that stands here was over before he was in it: his game goes through it only to come to the results.
    bool only_passes() const { return journey_.only_passes(); }
    /// He is on his way into the level of such a run, and is not there yet. The mod has to stay awake for that.
    bool sets_out() const { return journey_.sets_out() || another_day_.goes_on(); }
    /// What he has earned in a level is on its way with him, and nobody has given it to him yet. Or he has lost what he carried, and has not read why. The mod stays awake
    /// for that too.
    bool owes_him() const { return earned_.what != nullptr || (journey_.owes_him_a_word() && !COOP_MUT("asleep_before_he_has_read_it")); }

    // ---- what is, for the public headers and for the glue
    const Clock& clock() const { return clock_; }
    const Seen& seen() const { return journey_.seen(); }
    Journey::Step step() const { return journey_.step(); }
    /// The mod is taking the player somewhere right now, or ends his level: a call of the game from inside this is not his.
    bool calling() const { return journey_.calling(); }
    /// The world of the registry that the scene which stands here belongs to. 0: none, or a transition is on its way.
    rep::WorldId world_here() const {
        const rep::WorldId world = journey_.world_here();
        return registry_ && (world == registry_->world() || COOP_MUT("writes_into_the_next_world")) ? world : rep::WorldId(0);
    }
    /// Where the host is or goes; without a session where this machine goes. Null: nowhere.
    const WorldInfo* destination() const { return journey_.destination(); }
    /// The session is over, and he is on his way out of the host's run.
    bool going_home() const { return journey_.going_home(); }
    /// The player must not see or move, although the game would let him.
    bool dark() const { return journey_.dark() || arrival_.dark() || (dying_.in_the_dark(clock_) && !COOP_MUT("sees_how_he_is_put_on_his_feet")) || comes_to_watch(); }
    bool arriving() const { return arrival_.busy() || arrival_.begun() || seen().in_tube; }
    bool blocks_spawns() const { return journey_.in_hosts_level(); }
    /// For how many players the level that stands here was made; 1 also when there is none. Who comes or goes changes only the next one.
    int level_is_for() const { return made_.visit == seen().visit ? made_.players : 1; }
    const run::Run& run_view() const { return run_; }
    run::LevelId level_here() const { return journey_.level_here(); }
    const run::Ended& last_end() const { return last_end_; }
    /// The runs that my player has been in, and whom each of them has freed.
    const run::Been& been() const { return people_.been; }
    /// The last one of them.
    run::Freed freed() const { return been().last() ? run::Freed{been().last()->number, been().last()->freed} : run::Freed{}; }
    run::Death death() const;
    /// He is out, and walks about.
    bool haunts() const { return watching_.haunts(); }
    /// Something was in his hand all the same, and lies there now: his cards are looked for once more.
    void look_for_cards() { owes_cards_ = dying_.out(); }
    /// Beside whom he is then. kNoPeer: nobody.
    rep::PeerId watched() const { return watching_.whom(); }
    /// Of this level.
    int deaths() const { return knows_the_level() ? tally_.deaths : 0; }
    /// For the score that he has in it.
    run::Bill bill() const;
    /// See run::watching().
    bool watching(rep::PeerId);
    rep::EntityId run_entity() const { return run_entity_; }
    /// Somebody else is in this game, or was let in and is still loading. A guest always has his host.
    bool with_others() const;
    bool between_two_sessions() const;
    /// The host's, while we are his guest.
    const run::Difficulty* difficulty() const { return guest() && difficulty_known_ ? &difficulty_ : nullptr; }
    /// The host's while we are his guest, else the own.
    const run::Rules& rules() const { return rules_; }
    const run::Places& places() const { return places_; }
    Life life() const { return life_; }
    /// Another player's coming and going, as it is to be seen here.
    Show& show_of(rep::PeerId peer) { return shows_[peer]; }
    /// Of another player. On the scoreboard everybody stands in the same spot.
    bool hides_body(rep::PeerId peer) const {
        if (!registry_ || peer >= rep::kMaxPeers || peer == registry_->self()) return false;
        return journey_.here_kind() == Kind::Scoreboard || shows_[peer].hides_body();
    }
    std::optional<Birth> birth(rep::PeerId peer) const { return registry_ && peer < rep::kMaxPeers ? shows_[peer].birth() : std::nullopt; }
    std::string_view status() const { return status_; }

private:
    bool guest() const { return registry_ && !host_; }
    int company() const;
    bool look();
    void judge_arrival();
    bool tube_taken(double my_turn, bool host_comes);
    bool back_within(double played) const;
    bool refuse(std::string_view text);  // always false
    bool refuse_a_guest();
    using Leave = mod::session::Leave;
    void leave(std::string_view why, bool his_doing = false, Leave how = Leave::Own);

    // client
    bool still_here();
    /// What he has to read before anybody takes him along into the run of this day.
    Journey::Reads reads_for(i32 day);
    void read_run_entity();
    void guest_update();

    // host
    std::optional<WorldInfo> describe(std::string_view scene, Reason reason, bool things, bool health);
    int players_for(const RunInfo& run, bool sets_out) const;
    void people_for(RunInfo& run, bool sets_out);
    run::About said_by(rep::PeerId) const;
    void hear_the_guests();
    bool open(const WorldInfo& info);
    void host_update();
    void host_phase();
    bool all_have_come() const;
    void judge_level();
    void host_shares();
    void publish(rep::FieldId field, Bytes bytes);
    template <class T>
    void publish_value(rep::FieldId field, const T& value);
    void ask_exit(rep::PeerId who, const run::Exit& exit);
    std::optional<AnotherDay::Standing> standing() const;
    void go_on_if_noted();
    void look_at_the_company();
    void see_whether_it_goes_on();

    // whom a run has freed
    void recall();
    void remember();
    bool in_this_run();
    void hear(const run::FreedRuns&);
    void write_down_the_freed();
    bool goes_by_his_save() const;
    void tell_that_he_is_free(int who);
    const run::Values* own_people();

    // deaths
    bool here_in_a_level() const { return journey_.here_kind() == Kind::Facility; }
    bool knows_the_level() const { return tally_.seen_in != 0 && tally_.seen_in == seen().visit; }
    /// The tally is that of the level in which he stands, by run and stage.
    bool is_of_here() const { return tally_.run != 0 && run::LevelId{tally_.run, tally_.stage} == level_here(); }
    void which_level();
    bool is_out_here();
    void lay_him_down();
    void leave_cards();
    /// He has come back into a level in which he is out, and stands beside nobody yet.
    bool comes_to_watch() const { return arrival_.skipped() || (laid_down_ && dying_.out() && !watching_.settled() && dying_.since(clock_) < kNobodyThere); }
    void keep_the_book();
    run::Fate fate_of(rep::PeerId);
    double wait_of(rep::PeerId);
    void tell_respawns();
    // what he has earned in a level that has not ended for him
    run::LevelId hosts_level() const;
    void take_along_what_he_has_earned(Kind to);
    void take_up_what_has_waited();
    void look_after_what_he_has_earned();
    void tell_that_his_loot_is_home();

    void handle_trouble();
    run::Rules my_rules();
    void tell_rules();
    void update_life();
    void update_shows();
    std::optional<Pose> tube_of(rep::PeerId);
    void update_views();

    Port& port_;
    Journey journey_;
    AnotherDay another_day_;
    Stood stood_;
    MadeFor made_;
    Settled settled_;
    Tally tally_;
    run::Book book_;  // host
    std::optional<run::Fates> fates_;  // guest: what the host says of it in this world
    u32 let_in_ = 0;                   // Stood::let_in
    int came_with_ = 0;                // so many deaths he had by his own count when this scene began, or when he got his old score back in it
    bool laid_down_ = false;           // in this scene
    bool owes_cards_ = false;          // he is out, and has them on him still
    double cards_again_ = 0;           // in `awake`: then they are looked for once more. 0: they have not fallen in this scene
    double skipped_at_ = 0;            // in `awake`: when he has stood in it without a tube first
    Watching watching_;
    Arrival arrival_;
    run::Dying dying_;
    Clock clock_;
    rep::Replicator* registry_ = nullptr;
    bool host_ = false;
    bool left_ = false;  // this session, or the attempt to get back into it, is about to end because of us

    // the run entity, as it was read (client) or written (host)
    rep::EntityId run_entity_ = rep::kNoEntity;
    run::PhaseState phase_;
    std::optional<run::CountdownState> countdown_;  // when the level is over: the exit that it ends with
    run::Slowdowns slowdowns_;
    run::Places places_;
    run::Difficulty difficulty_;
    bool difficulty_known_ = false;
    run::Rules rules_, told_rules_;  // as they are, and as my player knows them
    People people_;
    std::optional<run::Values> own_;  // his save, when it could be asked last
    Earned earned_;
    Earned waits_;               // out of a daily run: he is at home, and can come back into that level (Earnings::only_for_results)
    bool loot_is_home_ = false;  // and he has not read it yet
    run::SlowMotion slow_motion_;

    // client
    run::Ended last_end_;
    bool heard_a_world_ = false;  // in this session
    Journey::Notice notice_ = Journey::Notice::Stays;
    std::optional<run::Exit> notice_exit_;
    bool unreadable_ = false;
    bool another_run_ = false;  // than the one for which he was taken along

    // host
    run::Referee referee_;
    PlacePlan plan_;
    std::optional<double> my_turn_;  // in his own tube, when he comes out of it once more
    WorldInfo world_info_;
    bool opened_one_ = false;  // in this session
    u64 last_run_ = 0;
    bool broke_off_ = false;  // host: his last level has ended with "Return to hub" in his menu
    i32 chosen_day_ = run::kNoDay;  // at the panel, since he has pressed there last
    double gathering_since_ = 0;
    double leaving_since_ = 0;
    int most_here_ = 1;      // at the same time, since he has set out for the last level
    int company_noted_ = 0;  // when the run was noted last
    double difficulty_at_ = -1e9;
    // Of everybody, in seconds; and for how long he has been dead without saying which time it is, or is spared and still dead (below 0: he is not).
    std::array<double, size_t(rep::kMaxPeers)> loading_{}, silent_{}, no_number_{}, spared_{};
    std::array<run::About, size_t(rep::kMaxPeers)> said_{};
    std::vector<u8> buffer_;

    // views
    run::Run run_;
    std::array<Show, size_t(rep::kMaxPeers)> shows_;
    std::array<bool, size_t(rep::kMaxPeers)> came_{};  // he has come out of his tube in this scene, or was there when I came
    std::array<bool, size_t(rep::kMaxPeers)> out_{};   // … and is out until the next level
    std::optional<run::Respawns> told_respawns_;       // in this session
    double shown_at_ = 0;
    bool comes_already_ = false;  // I am dead, and the others see a tube begin to let me out
    Life life_ = Life::None;
    bool life_told_ = false;
    int deaths_told_ = 0;
    std::optional<bool> keeps_dead_;
    std::string status_;
    double refused_at_ = -1e9;
};

/// Why nobody can host or join at this moment, as a sentence for the panel. Null: it is possible.
/// `introduced`: the player has finished the introduction of the game.
const char* why_no_session(Kind scene, bool loading, bool introduced);

}  // namespace coop::scene
