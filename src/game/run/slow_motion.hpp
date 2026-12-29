// Slow motion for everybody: whoever causes it asks the host, the host keeps the list, every machine runs what is
// on the list with the game's own means (docs/SCENES.md, 6).
#pragma once

#include "game/run/run_state.hpp"
#include "game/scene/port.hpp"

namespace coop::run {

class SlowMotion {
public:
    void new_world() { *this = {}; }

    /// Host: one starts now. False: nonsense, or too many at once.
    bool add(Slowdown slow, double host_time);
    /// Host: forgets those that are over. True: there was one.
    bool prune(double host_time);
    const Slowdowns& list() const { return list_; }

    /// Every machine, for the host's list: starts here what has not been started here, from the place where it is now.
    void play(const Slowdowns&, double host_time, scene::Port&);

private:
    Slowdowns list_;
    u32 last_ = 0;
    u32 played_ = 0;
};

/// As the game itself does it: the easing fits into the duration.
Slowdown trimmed(Slowdown slow);

}  // namespace coop::run
