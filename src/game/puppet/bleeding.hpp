// How mustard runs out of a wound: the law of SosigBody.OnUpdate and AddBleeding, for figures that the game does
// not update. One body bleeds in one place, that of its newest wound.
#pragma once

#include "base/math.hpp"

namespace coop::puppet {

class Bleeding {
public:
    static constexpr float kStops = 0.1f;

    /// A new wound: that much mustard per second more.
    void add(float amount) {
        if (!(amount > 0) || !std::isfinite(amount)) return;
        rate_ = std::max(rate_, 0.0f) + amount;
        since_ = 0;
    }
    void stop() { rate_ = 0; }

    void advance(float dt) {
        if (!runs() || !(dt > 0)) return;
        // MoveTowards zero, quicker the more it is and the longer the last wound is ago.
        rate_ = std::max(rate_ - dt * (0.5f * rate_ + 0.2f + 0.1f * clamp01(since_ / 5)), 0.0f);
        since_ += dt;
    }

    bool runs() const { return rate_ > kStops; }
    float rate() const { return rate_; }

    // What the particle effect of the body is set to.
    float emission() const { return runs() ? 12 * strength() : 0.0f; }  // emission.rateOverTimeMultiplier
    float speed() const { return runs() ? 2 * strength() : 0.0f; }      // main.startSpeedMultiplier

private:
    float strength() const { return 0.25f + 0.75f * clamp01(rate_ / 20); }

    float rate_ = 0;
    float since_ = 0;  // seconds since the newest wound
};

}  // namespace coop::puppet
