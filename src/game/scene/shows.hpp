// What is to be seen here of another player's coming and going: a grinder that rises under him and takes him, a
// tube that lets him out. His own machine does the real thing; these are the pictures of it (docs/SCENES.md, 2).
#pragma once

#include <array>
#include <optional>
#include <utility>

#include "game/run/deaths.hpp"
#include "game/scene/port.hpp"
#include "game/scene/scene.hpp"

namespace coop::scene {

class Show {
public:
    // Seconds of the game's own time.
    static constexpr double kRise = 0.15;   // of the grinder, out of the ground
    static constexpr double kGrind = 1.0;   // until nothing is left of him
    static constexpr double kGone = 2.0;    // the grinder has sunk again
    static constexpr float kDepth = 0.5f;   // metres that it comes from
    static constexpr double kInTube = 0.8;  // the game keeps a player in a tube (SosigExtruder.playerExtrudeDuration)
    static constexpr double kBirth = 2.0;   // it takes that long to let out an enemy (sosigExtrudeDuration)
    static constexpr double kDrops = 0.15;  // he has let himself fall, and the picture of him is not later than this
    static constexpr double kStuck = 3;     // he does not come after all, or he hangs in his tube and nothing is heard of him
    // Of real time.
    static constexpr double kWakes = 0.05;  // some frames, from the end of his time until he is in his tube

    /// Once per frame. The first call sets what he is without showing how he came to it. `played`: time since the last, as the game counts it;
    /// `real`: as a clock on the wall does, also when this machine has not been running. `wait`: seconds that he is dead for, this time;
    /// run::kNever: he does not come, or nobody knows when.
    void update(Life life, double played, double real, double wait = run::kRespawn);
    void update(Life life, double played) { update(life, played, played); }
    void forget() { *this = {}; }

    /// His body is not to be drawn.
    bool hides_body() const;
    /// A grinder stands under him, that much (0 or less) above its place.
    bool grinder() const { return life_ == Life::Leaving && since_ < kGone && seen_; }
    float grinder_height() const;
    /// It turns, sprays and howls.
    bool grinds() const { return grinder() && since_ < kGrind; }

    /// He is dead, and in his tube in a moment. The others see it begin to work now: it takes as long as for an enemy, and is done when he
    /// falls. `speed`: of the world.
    bool back_soon(double speed) const { return seen_ && !birth_ && !in_vain_ && back_within(kBirth - kInTube, speed); }
    /// He is dead, and in his tube when no more than so many seconds of the game's own time have gone, or he is seen to come out of it already. (When
    /// the world gets faster again there is more of its time left than there was.)
    bool back_within(double played, double speed) const;
    /// He is in a tube, and it is not certain yet of which one he comes.
    bool in_a_tube() const { return life_ == Life::Arriving && seen_ && !certain_; }
    /// The answer to either: it is this one.
    void comes_out_of(const Pose& exit);
    const std::optional<Birth>& birth() const { return birth_; }
    /// True once: the tube begins to work, with its sound and its spray. It does until birth() is over.
    bool take_tube() { return std::exchange(tube_, false); }

private:
    /// All that is seen of him before he is in the tube himself.
    static constexpr double kMostBefore = 1 - kInTube / kBirth;
    /// He is dead: seconds of real time until he is in his tube.
    double left() const;

    Life life_ = Life::None;
    bool known_ = false;
    bool seen_ = false;  // the change to this life was seen here
    double since_ = 0, really_since_ = 0, wait_ = run::kRespawn;
    std::optional<Birth> birth_;
    bool tube_ = false, certain_ = false;
    double pace_ = 0;    // of the birth: shares of him per second
    double waits_ = 0;   // seconds that he does not get on although all is ready
    bool in_vain_ = false;
};

}  // namespace coop::scene
