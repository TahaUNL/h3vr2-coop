// What the tests of the bodies share.
#pragma once

#include <cmath>
#include <string>
#include <vector>

#include "base/log.hpp"
#include "base/math.hpp"
#include "base/mutation.hpp"
#include "game/puppet/figure.hpp"
#include "net/random.hpp"
#include "testing.hpp"

namespace coop {

using net::Random;

inline constexpr Vec3 kX{1, 0, 0}, kY{0, 1, 0}, kZ{0, 0, 1};

inline float degrees_between(Quat a, Quat b) { return angle_between(a, b) * kRadToDeg; }
/// More exact than angle_between() for tiny angles.
inline float small_degrees(Quat a, Quat b) { return length(rotation_vector(normalized(inverse(a) * b))) * kRadToDeg; }
inline bool near(Vec3 a, Vec3 b, float eps = 1e-4f) { return distance(a, b) <= eps; }
inline bool near(Quat a, Quat b, float degrees = 0.05f) { return small_degrees(a, b) <= degrees; }

inline Quat turn(Vec3 axis, float degrees) { return axis_angle(normalized(axis), degrees * kDegToRad); }
/// Looking around: to the right, down, tilted to the left.
inline Quat look(float right, float down = 0, float tilt = 0) { return turn(kY, right) * turn(kX, down) * turn(kZ, tilt); }

inline float between(Random& r, float lo, float hi) { return float(r.between(lo, hi)); }
inline Vec3 any_point(Random& r, float reach) { return {between(r, -reach, reach), between(r, -reach, reach), between(r, -reach, reach)}; }
inline Quat any_rotation(Random& r) {
    for (;;) {
        const Quat q{between(r, -1, 1), between(r, -1, 1), between(r, -1, 1), between(r, -1, 1)};
        if (const float n = dot(q, q); n > 0.05f && n < 1) return normalized(q);
    }
}

/// Of a whole evening nobody reads each hole.
struct OnlyTrouble {
    OnlyTrouble() { log::set_min_level(log::Level::Warn); }
    ~OnlyTrouble() { log::set_min_level(log::Level::Debug); }
};

/// Lines of the log, instead of printing them.
struct QuietLog {
    static inline int lines = 0;
    static inline std::string text;
    QuietLog() {
        lines = 0, text.clear();
        log::set_sink([](log::Level, const char* line) { lines++, text += line, text += "\n"; });
    }
    ~QuietLog() { log::set_sink(nullptr); }
    static bool says(const char* what) { return text.find(what) != std::string::npos; }
};

}  // namespace coop
