// Vectors, rotations and poses. Same memory layout and conventions as Unity (left-handed, y up,
// quaternion x y z w), so these types are used directly in calls into the game.
#pragma once

#include <algorithm>
#include <cmath>

namespace coop {

struct Vec2 {
    float x = 0, y = 0;
    friend bool operator==(const Vec2&, const Vec2&) = default;
};

struct Vec3 {
    float x = 0, y = 0, z = 0;

    friend Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
    friend Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
    friend Vec3 operator-(Vec3 a) { return {-a.x, -a.y, -a.z}; }
    friend Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
    friend Vec3 operator*(float s, Vec3 a) { return a * s; }
    friend Vec3 operator/(Vec3 a, float s) { return a * (1.0f / s); }
    Vec3& operator+=(Vec3 b) { return *this = *this + b; }
    Vec3& operator-=(Vec3 b) { return *this = *this - b; }
    Vec3& operator*=(float s) { return *this = *this * s; }
    friend bool operator==(const Vec3&, const Vec3&) = default;
};

struct Vec4 {
    float x = 0, y = 0, z = 0, w = 0;
    friend bool operator==(const Vec4&, const Vec4&) = default;
};

struct Color {
    float r = 0, g = 0, b = 0, a = 1;
    friend bool operator==(const Color&, const Color&) = default;
};

inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline Vec3 scale(Vec3 a, Vec3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
inline float length_sq(Vec3 a) { return dot(a, a); }
inline float length(Vec3 a) { return std::sqrt(length_sq(a)); }
inline float distance(Vec3 a, Vec3 b) { return length(a - b); }
inline float distance_sq(Vec3 a, Vec3 b) { return length_sq(a - b); }
inline float clamp(float v, float lo, float hi) { return std::min(std::max(v, lo), hi); }
inline float clamp01(float v) { return clamp(v, 0.0f, 1.0f); }
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
inline Vec3 lerp(Vec3 a, Vec3 b, float t) { return a + (b - a) * t; }
inline bool finite(Vec3 a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }

/// Unit vector, or `fallback` when `a` is too short to have a direction.
inline Vec3 normalized(Vec3 a, Vec3 fallback = {0, 0, 1}) {
    float n = length(a);
    return n > 1e-6f ? a / n : fallback;
}

struct Quat {
    float x = 0, y = 0, z = 0, w = 1;

    /// Applies `b` first, then `a` (same as Unity).
    friend Quat operator*(Quat a, Quat b) {
        return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y + a.y * b.w + a.z * b.x - a.x * b.z,
                a.w * b.z + a.z * b.w + a.x * b.y - a.y * b.x, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
    }
    friend Vec3 operator*(Quat q, Vec3 v) {
        Vec3 u{q.x, q.y, q.z};
        Vec3 t = 2.0f * cross(u, v);
        return v + q.w * t + cross(u, t);
    }
    friend bool operator==(const Quat&, const Quat&) = default;
};

inline float dot(Quat a, Quat b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }
inline Quat conjugate(Quat q) { return {-q.x, -q.y, -q.z, q.w}; }
inline bool finite(Quat q) {
    return std::isfinite(q.x) && std::isfinite(q.y) && std::isfinite(q.z) && std::isfinite(q.w);
}
inline Quat normalized(Quat q) {
    float n = std::sqrt(dot(q, q));
    if (!(n > 1e-6f)) return {};
    float s = 1.0f / n;
    return {q.x * s, q.y * s, q.z * s, q.w * s};
}
/// Inverse of a unit quaternion.
inline Quat inverse(Quat q) { return conjugate(q); }

/// Angle between two rotations, in radians, 0 to pi.
inline float angle_between(Quat a, Quat b) {
    float d = std::min(std::fabs(dot(a, b)), 1.0f);
    return 2.0f * std::acos(d);
}

inline Quat slerp(Quat a, Quat b, float t) {
    float d = dot(a, b);
    if (d < 0) {
        b = {-b.x, -b.y, -b.z, -b.w};
        d = -d;
    }
    float wa = 1 - t, wb = t;
    if (d < 0.9995f) {
        float th = std::acos(d), s = std::sin(th);
        wa = std::sin((1 - t) * th) / s;
        wb = std::sin(t * th) / s;
    }
    return normalized(Quat{a.x * wa + b.x * wb, a.y * wa + b.y * wb, a.z * wa + b.z * wb, a.w * wa + b.w * wb});
}

/// Rotation by `radians` around `axis` (unit vector).
inline Quat axis_angle(Vec3 axis, float radians) {
    float s = std::sin(radians * 0.5f), c = std::cos(radians * 0.5f);
    return {axis.x * s, axis.y * s, axis.z * s, c};
}

/// Rotation about the world up axis that makes +z point along the horizontal part of `dir`.
inline Quat yaw_towards(Vec3 dir) { return axis_angle({0, 1, 0}, std::atan2(dir.x, dir.z)); }

/// Like Unity's Quaternion.LookRotation: +z along `forward`, +y as close to `up` as possible.
inline Quat look_rotation(Vec3 forward, Vec3 up = {0, 1, 0}) {
    Vec3 f = normalized(forward);
    Vec3 r = cross(up, f);
    if (length_sq(r) < 1e-10f) r = cross(std::fabs(f.y) < 0.99f ? Vec3{0, 1, 0} : Vec3{1, 0, 0}, f);
    r = normalized(r);
    Vec3 u = cross(f, r);
    float m00 = r.x, m01 = u.x, m02 = f.x, m10 = r.y, m11 = u.y, m12 = f.y, m20 = r.z, m21 = u.z, m22 = f.z;
    float tr = m00 + m11 + m22;
    Quat q;
    if (tr > 0) {
        float s = std::sqrt(tr + 1.0f) * 2;
        q = {(m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s, 0.25f * s};
    } else if (m00 > m11 && m00 > m22) {
        float s = std::sqrt(1.0f + m00 - m11 - m22) * 2;
        q = {0.25f * s, (m01 + m10) / s, (m02 + m20) / s, (m21 - m12) / s};
    } else if (m11 > m22) {
        float s = std::sqrt(1.0f + m11 - m00 - m22) * 2;
        q = {(m01 + m10) / s, 0.25f * s, (m12 + m21) / s, (m02 - m20) / s};
    } else {
        float s = std::sqrt(1.0f + m22 - m00 - m11) * 2;
        q = {(m02 + m20) / s, (m12 + m21) / s, 0.25f * s, (m10 - m01) / s};
    }
    return normalized(q);
}

/// Rotation vector (axis * radians) of a unit quaternion, shortest way round.
inline Vec3 rotation_vector(Quat q) {
    if (q.w < 0) q = {-q.x, -q.y, -q.z, -q.w};
    Vec3 v{q.x, q.y, q.z};
    float s = length(v);
    if (s < 1e-7f) return 2.0f * v;
    return v * (2.0f * std::atan2(s, q.w) / s);
}

/// A position and a rotation; no scale.
struct Pose {
    Vec3 p;
    Quat q;

    /// Child pose given in this pose's space, expressed in the outer space.
    friend Pose operator*(const Pose& a, const Pose& b) { return {a.p + a.q * b.p, normalized(a.q * b.q)}; }
    Vec3 point(Vec3 local) const { return p + q * local; }
    friend bool operator==(const Pose&, const Pose&) = default;
};

inline Pose inverse(const Pose& a) {
    Quat i = inverse(a.q);
    return {i * (-a.p), i};
}
/// `world` expressed relative to `parent`.
inline Pose relative(const Pose& parent, const Pose& world) { return inverse(parent) * world; }
inline Pose lerp(const Pose& a, const Pose& b, float t) { return {lerp(a.p, b.p, t), slerp(a.q, b.q, t)}; }
inline bool finite(const Pose& a) { return finite(a.p) && finite(a.q); }

inline constexpr float kPi = 3.14159265358979f;
inline constexpr float kDegToRad = kPi / 180.0f;
inline constexpr float kRadToDeg = 180.0f / kPi;

static_assert(sizeof(Vec3) == 12 && sizeof(Quat) == 16 && sizeof(Pose) == 28);

}  // namespace coop
