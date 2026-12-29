// The clocks of the scene core.
#pragma once

#include <algorithm>

namespace coop::scene {

struct Clock {
    /// Monotonic seconds of this machine. Runs on while the headset is off.
    double now = 0;
    /// Seconds in which this machine has been working. For everything that is given up when it takes too long:
    /// a headset that was off for a minute has not waited for a minute.
    double awake = 0;
    /// The same in the game's own time, which slow motion stretches: for what the game does.
    double played = 0;
    /// What `awake` has grown by in this frame.
    double step = 0;

    void advance(double time, float speed) {
        step = now > 0 && time > now ? std::min(time - now, 0.25) : 0;
        awake += step;
        played += step * double(speed);
        now = time;
    }
};

}  // namespace coop::scene
