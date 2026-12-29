// The guest's half: when his machine tells of his hand, and what else goes with it. One of these for each thing that he has in his hand or has just thrown.
#pragma once

#include <limits>
#include <optional>

#include "game/led/law.hpp"
#include "game/led/wish.hpp"

namespace coop::led {

class Teller {
public:
    /// So near to somebody the thing is told of: this, and the way that it makes in kAhead. It ends when it has been kFurther away than that for kGoesOn.
    static constexpr float kNearBy = 0.3f, kAhead = 0.06f, kFurther = 0.2f;
    static constexpr double kGoesOn = 0.25;
    /// What has left his hand is told of while it is quicker than that, m/s. For the game it is thrown until something else becomes of it; but what lies there strikes nobody, and it
    /// lies where it lies for him.
    static constexpr float kFlies = 1;
    static bool flies(bool thrown, float speed);
    /// What changes seldom is said for so long: a stream may lose what is said once.
    static constexpr double kSaidFor = 1;

    struct Now {
        float gap = std::numeric_limits<float>::infinity();  // to the nearest picture of an enemy, metres
        float speed = 0;  // m/s
        bool in = false;  // a blade of it is in one of them
        Powers powers;
    };
    struct Says {
        bool wish = false;
        bool last = false;  // the last one for now: nobody is near any more, and the host's copy goes out of the way
        std::optional<Powers> powers;
        std::optional<Wish::Leap> leap;
    };
    /// With every network tick.
    Says tick(const Now&, double now);
    /// His hand has opened, and this is the speed that the game has given to what was in it.
    void opens(const Moves& m) { let_go_ = m; }
    void holds() { let_go_.reset(); }
    /// How it goes on out of his hand, when it moves like this now. In the picture of somebody it has come to a stop meanwhile, for that is a wall; in the host's game it was still
    /// going into him when the hand opened, and goes on.
    Moves goes_on(bool in, const Moves& now) const;
    /// The game has put him somewhere else at once, with the thing in his hand. Several of them between two ticks are one.
    void leapt(const Pose& from, const Pose& to, double now);
    u8 leaps() const { return leaps_; }
    bool near() const { return near_; }
    /// It is not his any more. True: that has to be said.
    bool ends() { return std::exchange(near_, false); }

private:
    bool near_ = false;
    double far_since_ = -1;
    Powers powers_;
    double changed_ = 0;
    u8 leaps_ = 0;
    std::optional<Wish::Leap> leap_;
    double leapt_ = 0;
    bool untold_ = false;
    std::optional<Moves> let_go_;
};

}  // namespace coop::led
