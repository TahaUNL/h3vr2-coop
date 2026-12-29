// The host decides when a level is over: who stands at an exit, how long the others have, and whether anybody
// is left alive; and when the dead get up, because nobody is left who could lose the run (docs/SCENES.md, 4 and 5).
#pragma once

#include <array>
#include <span>

#include "game/run/run.hpp"
#include "rep/types.hpp"

namespace coop::run {

inline constexpr double kCountdown = 30;     // seconds for the others to come to the exit
inline constexpr double kOnTheWay = 60;      // so long a player who is loading keeps the run alive, and one who gets up again
inline constexpr double kNoNumber = 0.5;     // so long it takes at most until somebody who has died says which death of the level it was

/// A player as the host sees him in this frame.
struct Contender {
    rep::PeerId peer = rep::kNoPeer;
    bool in_world = false;  // false: connected, and still loading
    double loading = 0;     // seconds that he has not been in the world
    double silent = 0;      // seconds that nothing has been heard of him
    bool dead = false;      // by what was heard last
    bool at_exit = false;   // in the room with the exits
    double no_number = 1e9;  // dead: so long he has not said yet which death it was. What follows from it is not known before
    // By the book:
    bool out = false;        // until the next level, wherever he is now
    double spared = -1;      // for so long he is on his way to get up again. Below 0: he is not
};

enum class Standing : u8 {
    Up,    // alive, also when nothing is heard of him, or will be there in a moment
    Down,  // dead, or he comes back and is out
    Gone,  // he does not come: nobody waits for him
};
Standing standing(const Contender&);

class Referee {
public:
    enum class Verdict : u8 {
        GoesOn,
        Ended,
        Lost,    // the last one who was up has died
        Relief,  // the last one who was up has gone: whoever is dead gets up
    };

    void reset() { *this = {}; }
    /// This player has pulled the lever of an exit. False: somebody has already chosen another one.
    bool pulled(rep::PeerId, const Exit&, double now);
    /// Once per frame while the level is played. `now` is host time, `dt` real seconds since the last call.
    Verdict update(std::span<const Contender>, double now, double dt);

    bool counting() const { return counting_; }
    /// Where everybody goes, while counting and when it has ended.
    const Exit& exit() const { return exit_; }
    /// Who is waiting at the exit; the first of them if there are several.
    rep::PeerId who() const;
    double ends() const { return ends_; }

private:
    static constexpr double kStepAway = 1;  // seconds out of the room until he has changed his mind

    void leave_queue(size_t at);
    bool nobody_up(std::span<const Contender>, Verdict& verdict);

    bool counting_ = false;
    Exit exit_;
    double ends_ = 0;
    struct Waiting {
        rep::PeerId peer = rep::kNoPeer;
        double away = 0;
    };
    std::array<Waiting, size_t(rep::kMaxPeers)> queue_{};
    size_t waiting_ = 0;
    u8 up_ = 0;  // who was, one bit each, when somebody was up last
};

}  // namespace coop::run
