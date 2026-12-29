// How this machine's player gets into a scene: out of a tube, at his turn, and not before the world is open for
// him. Until then he waits in the dark. Also his way back after death (docs/SCENES.md, 2).
#pragma once

#include <utility>

#include "base/mutation.hpp"
#include "game/run/run_state.hpp"
#include "game/scene/clock.hpp"
#include "game/scene/port.hpp"

namespace coop::scene {

class Arrival {
public:
    static constexpr double kNoWorld = 30;  // seconds in the dark at most: for the host, who is not there yet,
    static constexpr double kNoStart = 60;  // for the others, before the first level of a run,
    // In the game's own time: in slow motion a tube takes longer too.
    static constexpr double kNoPlace = 5;   // for a place,
    static constexpr double kNoRoom = 3;    // and for the tube, when somebody else is in it or has his turn, or for the host to see
    static constexpr double kOpens = 0.25;  // seconds after a tube has let somebody go, until he sees (ViewFade)

    /// What this scene is to him.
    enum class Stay : u8 {
        Alone,    // nobody else counts: no session, or he cannot go where the host is
        World,    // the host is here too
        Passing,  // he has to go on at once
    };
    struct Situation {
        Stay stay = Stay::Alone;
        bool host = false;
        bool in_world = false;              // and the things of the scene look as the host says
        bool level = false;                 // the scene is a facility level
        bool started = false;               // the run entity says that the level is played
        const run::Place* place = nullptr;  // a client's; null: not known (yet)
        double turn = 0;                    // the host's, when he comes out once more: his tube is his from then on
        bool wakes = false;                 // the game is putting him on his feet after a death. The others know it already
        double host_time = 0;
        bool tube_taken = false;  // somebody else is in the scene's own tube, or comes before him
        bool host_comes = false;  // he is on his way out of his tube himself, and sees nothing
        bool out = false;         // he comes back into a level in which he is out until the next one: no tube lets him out
    };

    void new_scene() { *this = {}; }
    /// Takes the situation in. Before every answer below.
    void judge(const Clock&, const Situation&);
    /// Once per frame, after judge(): puts him into the tube when it is time.
    void act(const Seen&, Port&);

    /// The coroutine that puts the player into a level asks: not yet?
    bool holds_spawn();
    enum class Tube : u8 {
        Stock,  // let the game do it
        Mine,   // the same, in a tube at place()
        Wait,   // do nothing, and keep him in the dark: enter_tube() comes later
        None,   // do nothing, and keep him in the dark: he is laid down as soon as the level is played (skipped())
    };
    /// The game wants to put him into one of the tubes of the scene.
    Tube asked();
    const run::Place& place() const { return place_; }

    /// He was dead and is on his feet, or a grinder has taken him for nothing: he comes out of his tube once more.
    void once_more() {
        again_ = true;
        skipped_ = false;
    }
    bool again() const { return again_; }

    /// He is in the level, and no tube has let him out: he stands nowhere.
    bool skipped() const { return skipped_; }
    void laid_down() { skipped_ = false; }

    /// He is not among the others yet.
    bool busy() const { return waiting_ || again_; }
    /// act() has just put him into a tube, or on his feet. What was seen of him before that is over.
    bool begun() const { return begun_; }
    /// He must not see or move. (Who waits for a level sees its loading screen.)
    bool dark() const { return (waiting_ && !in_level_) || skipped_ || (again_ && !COOP_MUT("sees_the_place_before_the_tube")); }

private:
    bool time_to_go(const Clock&, const Situation&) const;
    bool time_to_come_back(const Clock&, const Situation&) const;

    bool waiting_ = false;    // the game has asked and was told to wait
    bool in_level_ = false;   // in a level the coroutine waits, and the tube comes when it has been let through
    bool came_out_ = false;   // of a tube of this scene
    bool was_in_tube_ = false;
    bool way_back_set_ = false;
    bool begun_ = false;
    bool again_ = false;
    bool skipped_ = false;
    // of the last judge()
    bool judged_ = false;
    bool go_ = true, passing_ = false, has_place_ = false, tube_free_ = true, out_ = false;
    run::Place place_;
    double used_turn_ = 0;    // Place::from as it was when he last needed none
    // when each of these last was not so
    double waiting_since_ = 0, in_world_since_ = 0, started_since_ = 0, taken_since_ = 0, again_since_ = 0, ready_since_ = 0, host_sees_since_ = 0;
};

}  // namespace coop::scene
