// How the links of a figure moved that is put from place to place: what strikes it, and what it strikes, goes by that.
#pragma once

#include <utility>

#include "game/puppet/puppet.hpp"

namespace coop::puppet {

/// Radians per second from one turn to the other.
inline Vec3 spin_between(Quat from, Quat to, float seconds) {
    Quat q = to * inverse(from);
    if (q.w < 0) q = {-q.x, -q.y, -q.z, -q.w};
    const Vec3 axis{q.x, q.y, q.z};
    const float s = length(axis);
    return s < 1e-6f ? Vec3{} : axis * (2 * std::atan2(s, q.w) / (s * seconds));
}

class Moved {
public:
    /// `now`: seconds. Where it was before.
    Links to(const Links& links, double now) {
        const float dt = at_ < 0 ? 0.0f : float(now - at_);
        if (dt > 0)
            for (size_t i = 0; i < kLinks; i++)
                motions_[i] = dt > 0.25f ? Motion{} : Motion{(links[i].p - links_[i].p) / dt, spin_between(links_[i].q, links[i].q, dt)};
        at_ = now;
        return std::exchange(links_, links);
    }
    /// It has not come from there.
    void forget() { at_ = -1, motions_ = {}; }
    const Links& links() const { return links_; }
    const Motions& motions() const { return motions_; }

private:
    Links links_{};
    double at_ = -1;
    Motions motions_{};
};

}  // namespace coop::puppet
