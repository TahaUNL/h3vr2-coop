// My player's death in a session: he lies there for as long as this death takes, then he comes out of his tube again; or he is out until the next level.
// The game's own answer (the run is lost, the scene is loaded again) is kept for whoever plays alone (docs/SCENES.md, 4).
#pragma once

#include <utility>

#include "game/run/deaths.hpp"
#include "game/scene/clock.hpp"
#include "game/scene/port.hpp"

namespace coop::run {

class Dying {
public:
    /// Another scene has another player.
    void new_scene() { *this = {}; }

    struct Situation {
        bool dead = false, resetting = false;
        bool with_others = false;  // then the mod takes care of it
        bool stays_here = false;   // he is not on his way to another scene, and the level is not over
        bool counts = false;       // he is in a level
        bool waits = false;        // it is only the place where he waits for the host: nobody lies there for more than ten seconds, whatever he had to wait for before
        Respawns respawns = Respawns::Relaxed;
        int before = 0;            // so often he has died in it already, as far as anybody knows
        int spared = 0;            // Fate::spared
    };
    void update(const scene::Clock&, const Situation&, scene::Port&);
    /// The game was about to do what it does to a player who is alone, and has been stopped.
    void take_over() { ours_ = true; }
    /// He comes back into a level in which he is out: he lies there in the next look, and has not died once more.
    void lie_down(const scene::Clock&, int number);

    bool dead() const { return dead_; }
    /// His time is over, and the game is putting him on his feet: he counts as alive again.
    bool waking(const scene::Clock& clock) const { return dead_ && tries_ > 0 && clock.awake - revived_at_ < kWakeUp; }
    /// He sees nothing of that. (When it does not work he is as before, until it does.)
    bool in_the_dark(const scene::Clock& clock) const { return tries_ == 1 && waking(clock); }
    /// The last death was or is the mod's business. The game comes to it half a second of its own time after it, and by
    /// then he can be up again.
    bool ours() const { return ours_; }
    /// Seconds. kNever: he is out.
    double back_in(const scene::Clock&) const;
    /// Until the next level.
    bool out() const { return dead_ && ours_ && !spared_ && wait_ == kNever; }
    /// He need not wait: the last one who was up has gone.
    bool spared() const { return dead_ && spared_; }
    /// Which one it was of this level. 0: none, or nobody counts here.
    int number() const { return number_; }
    double since(const scene::Clock& clock) const { return dead_ ? clock.now - died_at_ : 0; }
    /// True once: he is alive again and wants to come out of his tube.
    bool take_back_again() { return std::exchange(back_again_, false); }

private:
    static constexpr double kWakeUp = 2;  // seconds; a few frames are enough. Then it is tried again

    bool dead_ = false, ours_ = false, back_again_ = false, spared_ = false;
    double died_at_ = 0, revived_at_ = 0, wait_ = kRespawn;
    int number_ = 0, tries_ = 0;
};

}  // namespace coop::run
