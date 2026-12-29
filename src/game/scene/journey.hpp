// The way of this machine's player to where he has to be: a client into the scene of the host, the host out of a
// level that has ended, everybody else back to the hub when the session is over. One look per frame at what is, and
// the smallest step from there: whatever comes in between (a newer world, a death, a load of the game's own, a
// transition that the game drops), the next look starts from what is then (docs/SCENES.md, 1).
#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "game/scene/arrival.hpp"
#include "game/scene/clock.hpp"
#include "game/scene/port.hpp"
#include "game/scene/world_info.hpp"
#include "rep/replicator.hpp"

namespace coop::scene {

/// A level of a host in which my player stands. Run 0: he does not.
struct HostsLevel {
    u32 visit = 0;  // Seen::visit
    run::LevelId level;
    RunInfo run;  // Journey::run()
};

class Journey {
public:
    // Seconds of the game's own time, which slow motion stretches: when to stop waiting for something it does.
    static constexpr double kShow = 3;        // a grinder takes one
    static constexpr double kTube = 3;        // a tube takes 0.8
    static constexpr double kLoot = 8;        // the container at the exit takes a few to leave
    static constexpr double kFalseAlarm = 4;  // ground, and the host has not left after all
    static constexpr double kNoEnd = 20;      // the same at the end of a level: the host may have to wait for his loot
    // Seconds.
    static constexpr double kStuck = 60;    // a generator that has not moved for so long will not end
    static constexpr double kOverdue = 60;  // the scene stands, and the other features do not get done with it
    static constexpr double kSettle = 1;    // in a scene, before what he has can be saved again
    static constexpr double kReviveAgain = 2;
    static constexpr double kNoRevival = 8;  // he does not get up; then he goes as he is
    static constexpr double kTryAgain = 1;
    static constexpr double kDropped = 2;  // the game has begun a transition, and neither loads nor arrives
    static constexpr int kTries = 5;
    static constexpr double kNotRead = 30;  // he has not been able to read what it costs him, also when he has died over it; then he comes along without
    static constexpr double kNoNews = 8;    // the same for what costs him nothing

    enum class Step : u8 {
        Rest,    // nowhere to go
        Read,    // what it costs him to come along, or that it brings him nothing. He sees, and can still leave
        Finish,  // something runs that must not be cut off: generator, tube
        Revive,
        Show,    // the grinder
        Call,    // the game is asked for the transition
        Load,
        Build,   // the scene stands and is not finished
        Enter,   // the world does not let us in yet
        There,
        Wait,    // the host is where we cannot go; to the next place we can
    };

    enum class Trouble : u8 {
        None,
        Missing,     // this game does not have what the host's has: what()
        OnlyStock,   // the level is one for several players, and this generator makes only those for one
        Generator,   // the level could not be built
        OtherLevel,  // it was built, and it is not the host's
        Unready,     // the scene stands, but the world cannot open in it
        End,         // the game has not taken us out of a level that is over
        Travel,      // the game has not taken us to the scene
    };

    /// `stands`: of the one before this one, when the feature was switched off in the middle of it.
    explicit Journey(Port& port, HostsLevel stands = {}) : port_(port), stood_(std::move(stands)) {}
    HostsLevel stands() const { return in_a_hosts_level() ? HostsLevel{visit_.number, level_here(), built_} : HostsLevel{}; }

    // ---- orders
    /// What stands here belongs to no world of this session. A level whose end he is just going through still ends.
    void session_started(rep::Replicator& registry, bool host);
    void session_ended();
    /// Before he comes along.
    enum class Reads : u8 { Nothing, WhatItCosts, ThatItBringsNothing };
    /// Client: the host is there now. `was_with_him`: we were in this session when he went.
    void go(rep::WorldId world, const WorldInfo& to, bool was_with_him, Reads reads = Reads::Nothing);
    enum class Notice : u8 {
        Stays,      // also: he has thought better of it
        Leaves,     // he will be somewhere else in a moment
        EndsLevel,  // through an exit; the scoreboard comes next
    };
    /// Client: what the host is about to do. We get ready for it together with him, and go when the next world opens.
    /// `exit`: the one through which the level ends, as soon as it is known. `reads_first`: there is something to read before we go there, so no grinder comes yet.
    void host_announces(Notice notice, std::optional<run::Exit> exit = {}, bool reads_first = false) {
        notice_ = notice;
        notice_exit_ = exit;
        notice_reads_ = reads_first;
    }
    /// Host: the scene that stands here is the one of this world.
    void stay_here(rep::WorldId world, const WorldInfo& here);
    /// Client: the same, and he has been in this world for long: it is only we who begin anew.
    void go_on_here(rep::WorldId world, const WorldInfo& here);
    /// Host: the game is about to begin a transition that leads to this world.
    void depart(rep::WorldId world, const WorldInfo& to);
    /// Host: leave for the hub, with everything.
    void to_the_hub();
    /// Not a guest: from where he stands into the level of this run, which is made anew and is his own. Through his hub when his things are there.
    void set_out(const WorldInfo& to);
    /// After all.
    void stay_where_he_is();
    /// Host: the level that stands here is over. A client finds that out from the description of the next world.
    /// `ground`: the grinder of the exit has already had him.
    void end_level(const LevelResult& end, bool ground = false);

    // ---- every frame
    /// Before everything else, and in hooks. True: another scene stands here than at the last look.
    bool look(const Clock& clock);
    /// One step from what the last look has seen.
    void update();
    /// He waits for his tube and sees nothing.
    void in_the_dark(bool dark) { in_the_dark_ = dark; }

    // ---- answers
    const Seen& seen() const { return seen_; }
    Step step() const { return step_; }
    /// The host's scene stands here, and the registry is open.
    bool there() const { return there_; }
    /// What the scene that stands here is to this player.
    Arrival::Stay stay() const;
    /// A call of ours runs: the hooks let it through.
    bool calling() const { return calling_; }
    /// A grinder has him, or has had him and nobody has taken him anywhere yet.
    bool leaving() const { return show_ != Show::None; }
    /// The second of these: he must not see or move.
    bool dark() const { return show_ == Show::Done; }
    /// The level that stands here was over before he was in it: he is let in only to be taken along to the results.
    bool only_passes() const { return let_in_; }
    /// A guest in a level of the host, or on the way into one.
    bool in_hosts_level() const;
    /// Host: a scene stands here that no world leads to; the game has loaded it by itself.
    bool astray() const { return host_ && visit_.kind != Kind::None && visit_.world == 0 && !underway_ && !seen_.loading; }
    /// The world that leads him, 0: none. Host: also the one that he is in.
    rep::WorldId world() const { return goal_ ? goal_->world : rep::WorldId(0); }
    const WorldInfo* destination() const { return goal_ ? &goal_info_ : nullptr; }
    bool going_home() const { return goal_ && goal_->home; }
    /// On his way with set_out().
    bool sets_out() const { return goal_ && goal_->own; }
    /// What he carries in the scene that stands is his own.
    bool things_are_his() const { return visit_.own; }
    Kind here_kind() const { return visit_.kind; }
    /// The world that the scene which stands here belongs to. 0: none, or he is on his way.
    rep::WorldId world_here() const { return underway_ || seen_.loading ? rep::WorldId(0) : visit_.world; }
    /// The level that stands here, whatever world it belongs to. Run 0: none, or he has begun it alone.
    run::LevelId level_here() const { return visit_.kind == Kind::Facility ? run::LevelId{visit_.run, visit_.stage} : run::LevelId{}; }
    /// He has come into it because of a host.
    bool in_a_hosts_level() const { return visit_.kind == Kind::Facility && visit_.ours; }
    /// While the game is asked for a transition: it costs him what he carries, wherever that is by now.
    bool loses_all() const { return loses_all_; }
    /// It has, or will have in a moment, and he has not read that yet.
    bool owes_him_a_word() const { return lost_ || loses_on_the_way_; }
    /// The host's run as it was built here. Id 0: none.
    const RunInfo& run() const { return built_; }

    // Each is true once.
    /// Put him through his tube again: a grinder has taken him for nothing.
    bool take_come_back() { return std::exchange(come_back_, false); }
    /// Something has gone wrong, and somebody has to decide how it goes on.
    Trouble take_trouble() { return std::exchange(trouble_, Trouble::None); }
    const std::string& what() const { return what_; }

private:
    enum class Show : u8 { None, Running, Done };
    struct Goal {
        rep::WorldId world = 0;  // 0: no world leads there (yet)
        bool home = false;       // the session is over: anywhere outside the host's run, the hub if it is up to us
        bool own = false;        // a run of his own, out of a note
        bool checked = false, refused = false;
    };
    struct Visit {
        u32 number = 0;
        Kind kind = Kind::None;
        std::string scene;
        u64 run = 0;  // of a level and of its scoreboard
        run::Stage stage;
        int players = 1;  // the level was made for so many …
        std::vector<FlagInfo> flags;  // … and with these answers about who is locked up in it
        rep::WorldId world = 0;
        bool ours = false;     // this machine came here because of the host
        bool fresh = false;    // … and nobody has used it yet, for no world
        bool entered = false;  // a level: the player has been put into it
        bool own = false;      // see Port::things_are_his
        double since = 0;      // when it started, or when he was put into it
    };
    struct End {
        u64 run = 0;
        run::Stage stage;
        LevelResult result;
    };

    void set(Step step);
    void set_goal(Goal goal, const WorldInfo& to);
    bool here() const;
    bool level_here(u64 run, run::Stage stage) const;
    bool fits(const WorldInfo& to) const;
    bool visible() const;
    bool stuck() const { return clock_.awake - progress_at_ >= kStuck; }
    bool still_showing() const { return seen_.grinding && clock_.played - show_at_ < kShow; }
    // Each: done with it? If not, the step is set.
    bool has_read();
    bool out_of_tube();
    bool revived();
    bool shown();
    bool ready_for_the_end(const run::Exit* exit);
    bool tube_is_sent_off();
    bool tube_is_away();
    bool may_try(Trouble if_never);

    void idle();
    void enter();
    bool get_ready();
    void leave_level();
    void leave();
    void wait_here();
    bool his_own(const WorldInfo& to) const;
    bool costs_him_all() const;
    void say_what_is_lost();
    Keep keep_for(const WorldInfo& to) const;
    void call(const WorldInfo& to);
    void pay(const RunInfo& run);
    void set_show(Show show);
    void come_back();
    void trouble(Trouble trouble, std::string what = {});

    Port& port_;
    HostsLevel stood_;
    rep::Replicator* registry_ = nullptr;
    bool host_ = false;
    Clock clock_;
    Seen seen_;
    std::string seen_scene_;

    std::optional<Goal> goal_;
    WorldInfo goal_info_;
    std::optional<WorldInfo> underway_;  // the transition that the game has begun
    rep::WorldId underway_world_ = 0;    // host: that leads there
    bool underway_own_ = false;          // into a run of his own, whoever leads him by the time he is there
    double underway_at_ = 0;
    std::optional<End> owed_;  // how the level that we are in has ended, as long as we have not gone through it
    Visit visit_;
    Step step_ = Step::Rest;

    Show show_ = Show::None;
    double show_at_ = 0;  // when it began, or when it was over; played
    Notice notice_ = Notice::Stays;
    std::optional<run::Exit> notice_exit_;
    bool notice_reads_ = false;
    Reads reads_ = Reads::Nothing;  // on the way to this goal, and he has not yet
    double reads_since_ = -1;       // … since he could have begun; -1: not yet
    u64 read_for_ = 0;              // the last run for which he has, or never could …
    i32 read_day_ = run::kNoDay;    // … and its day
    Reads read_ = Reads::Nothing;   // … and what
    bool in_the_dark_ = false, let_in_ = false, there_ = false, calling_ = false;
    rep::WorldId ready_for_ = 0;  // this machine has said that it is ready for this world
    bool generator_dead_ = false;
    bool sent_off_ = false, through_gate_ = false;
    double sent_at_ = 0;  // played
    u64 progress_ = 0;
    double progress_at_ = 0, built_at_ = 0;
    double no_tube_at_ = 0;  // played
    double reviving_since_ = -1, revive_at_ = 0, try_at_ = 0;
    int tries_ = 0;

    bool come_back_ = false, told_ = false;
    bool loses_all_ = false;
    bool loses_on_the_way_ = false;  // the game has begun such a transition
    bool lost_ = false;              // he stands there now, and has not read it yet
    double lost_at_ = 0;             // since then
    Trouble trouble_ = Trouble::None;
    std::string what_;
    RunInfo built_;
    /// Runs that began while we were with the host. We pay for the loadout when we go into the first level, whether or
    /// not the connection was lost in between.
    struct Fee {
        u64 run;
        bool asked = false;
    };
    std::vector<Fee> fees_;
};

const char* name(Journey::Step step);

}  // namespace coop::scene
