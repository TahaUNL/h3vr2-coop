// Does the weapon of an enemy touch my player? The game asks its physics; here the weapon is a picture without a body,
// so it is computed.
#pragma once

#include "base/math.hpp"

namespace coop::combat {

/// A stick with round ends: from `a` to `b`, `radius` thick. A ball when both are the same.
struct Stick {
    Vec3 a, b;
    float radius = 0;

    Vec3 middle() const { return (a + b) * 0.5f; }
};

/// Between the axes of two sticks.
struct Closest {
    Vec3 on_first, on_second;
    float distance = 0;
};
Closest closest(const Stick&, const Stick&);
inline bool touch(const Stick& a, const Stick& b) { return closest(a, b).distance <= a.radius + b.radius; }

/// The point of a stick, inside or on its skin, that is nearest to `p` (Collider.ClosestPoint).
Vec3 nearest_in(const Stick&, Vec3 p);

}  // namespace coop::combat
