// What a common run needs in order to go on another day (docs/SCENES.md, 9): on every machine the note that says how it
// stands, what a guest carries in his own save as long as he is at the results, and the run itself, when it goes on after a
// start of the game. The core asks and tells; nothing here looks at the game by itself.
#pragma once

#include "base/mutation.hpp"
#include "game/run/been.hpp"
#include "game/run/run_state.hpp"
#include "game/scene/port.hpp"
#include "game/scene/world_info.hpp"

namespace coop::scene {

class AnotherDay {
public:
    /// `set_of`, `at_home`: of the one before this one.
    explicit AnotherDay(Port& port, u64 set_of = 0, const run::Been::Sets& at_home = {}) : port_(port), set_of_(set_of), at_home_(at_home) {}
    /// run_key() of the run of which he has what everybody is given in its first level. 0: of none.
    u64 set_of() const { return set_of_; }
    /// The runs of which he has it at home, with the things that wait for him in his hub: run::Been::sets_at_home, which has to outlive his game.
    const run::Been::Sets& sets_at_home() const { return at_home_; }
    void recall_sets(const run::Been::Sets& at_home) { at_home_ = at_home; }

    // ---- how the run stands
    struct Standing {
        RunInfo run;
        bool over = false;      // the results have ended it
        run::Stage next;        // else it goes on with this level …
        int players = 1;        // … which is for so many
        bool hosted = false;    // by my player, and the run is his. Whoever hosts on in a level of a host who is lost is still a guest of that one
        run::Difficulty difficulty;
    };
    /// It stands like this now. Everything that is written down about a run comes through here, whatever the moment is that made
    /// somebody ask for it.
    void stands(const Standing& now);
    /// There is a note about this run.
    bool noted(u64 run) const;
    void forget(u64 run);
    /// A run of his own that has a note, and he is in it. Not any more when it was saved with the others: then he is on his way out, and it waits for all of them.
    bool plays_the_noted_run() const { return playing_ != 0 && (!saved_ || COOP_MUT("a_saved_run_is_his_alone")) && noted(playing_); }

    // ---- a guest
    void session_started();
    /// He hears of a world. False: he was taken along into a run (Port::joined_for), and this is another one. `first`: of this session.
    bool hears(const WorldInfo& world, bool first);

    // ---- what a guest carries. It has to be safe from the moment on in which he sees the results: a headset that lies on the table hears no order
    struct Here {
        Kind kind = Kind::None;
        u32 visit = 0;
        bool loading = false;
        bool hosts_run = false;  // the run that the game has is not his
        bool own = false;        // what one carries here is his own
    };
    /// Every frame.
    void look_after_his_things(const Here& here);
    /// A transition begins. `taken`: it is the mod that takes him out of a level, with what is his own; `home`: because the session is over.
    void before_he_goes(Kind to, bool taken, bool home);
    /// The feature goes, and his game does what it always does with the run and what he carries; or he has lost that.
    void let_go();
    /// What he carries is in his own save of the hub, and he has it here as well.
    bool held() const { return held_; }

    /// Another scene stands here, and he goes again before new_scene() was called for it.
    void nothing_given_here() { given_ = 0; }
    /// Another scene stands here; `his_run`: whatever run the game has is his.
    void new_scene(Kind kind, bool his_run);

    // ---- the host, and whoever plays alone
    /// He leaves the scene for this one. A run that he does not go on with is over.
    void strike_what_is_over(Kind to);
    /// His game has saved it, with everything he carries. `together`: others are, or could be, in it now.
    void was_saved(bool together);
    bool saved() const { return saved_; }

    // ---- it goes on
    /// The game is about to go into a level with the run that it has. Is it one with others, about which my player has a note as its host? Then for so many
    /// players; else 0.
    int goes_on_with();
    /// Out of the panel, in a game that is open already.
    void goes_on_here() { goes_on_ = true; }
    /// Until my player is in the level. Its session is to be opened, the level is no new run, and whoever is coming is waited for.
    bool goes_on() const { return goes_on_; }
    void is_on() { goes_on_ = false; }

    /// He is about to get what everybody is given in the first level of the run that the game has. False: he has it already, he has only come back.
    bool gives_the_set();

private:
    bool keep();
    void take_the_set_home();

    Port& port_;
    u64 heard_ = 0;    // the run that goes on in this session, as a guest has heard of it
    u64 playing_ = 0;  // a run of his own that has a note
    bool held_ = false, saved_ = false, goes_on_ = false;
    u32 visit_ = 0, refused_at_ = 0;  // of the scene that stands; the one in which there was nothing to keep
    u64 set_of_ = 0;
    run::Been::Sets at_home_;
    u64 given_ = 0;    // the run of which he was given it in the scene that stands
};

/// The results that this world begins with end the run: home, or lost.
bool ends_run(const WorldInfo& world);

}  // namespace coop::scene
