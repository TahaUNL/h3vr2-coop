// What I send about my body: from what the game has drawn in this frame to the stream fields.
#pragma once

#include "game/bodies/fields.hpp"

namespace coop::bodies {

class Sampler {
public:
    /// What a hand holds, as far as the others know it: an item that is mine for certain. As long as my claim
    /// is on its way they see it where it was, and a hand that is drawn on it would fly there.
    struct Grip {
        rep::EntityId item = rep::kNoEntity;
        Pose wrist;  // relative to the item
    };

    struct Sample {
        BodySample body;
        HandSample hand[local::kHands];
        local::Fingers fingers[local::kHands]{};
        /// They have moved, and it is time: write them.
        bool fingers_changed[local::kHands] = {};
    };

    /// Every frame, also between two samples: looks for jumps. `dt`: seconds since the last call.
    void watch(const local::Player&, float dt);
    /// He is somewhere else and did not move there: teleport, new life.
    void jumped() { cut_++; }
    /// Another number after every jump.
    u8 jumps() const { return cut_; }

    /// In the frames of a network tick, after watch(). `life`: number of my present life. What makes no sense
    /// (not a number) is left out: the part stays as it was.
    const Sample& take(const local::Player&, const Grip (&grips)[local::kHands], u8 life, double time);

private:
    Sample sample_;
    bool fingers_known_[local::kHands] = {};
    double fingers_at_[local::kHands] = {};
    u8 cut_ = 0;
    u32 rig_ = 0;
    bool seen_ = false;
    Vec3 eyes_;
};

/// The largest turn of a joint between the two, in degrees.
float most_turned(const local::Fingers& a, const local::Fingers& b);

}  // namespace coop::bodies
