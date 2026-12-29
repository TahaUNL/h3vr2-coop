#include "game/combat/touch.hpp"

namespace coop::combat {

Closest closest(const Stick& first, const Stick& second) {
    const Vec3 u = first.b - first.a, v = second.b - second.a, w = first.a - second.a;
    const float uu = dot(u, u), vv = dot(v, v), uv = dot(u, v), uw = dot(u, w), vw = dot(v, w);
    float s = 0, t = 0;
    if (uu > 1e-10f && vv > 1e-10f) {
        const float d = uu * vv - uv * uv;
        s = d > 1e-10f ? clamp01((uv * vw - vv * uw) / d) : 0;
        t = clamp01((uv * s + vw) / vv);
        s = clamp01((uv * t - uw) / uu);
    } else if (uu > 1e-10f) {
        s = clamp01(-uw / uu);
    } else if (vv > 1e-10f) {
        t = clamp01(vw / vv);
    }
    const Vec3 p = first.a + u * s, q = second.a + v * t;
    return {p, q, distance(p, q)};
}

Vec3 nearest_in(const Stick& c, Vec3 p) {
    const Vec3 on = closest(c, {p, p, 0}).on_first;
    const float far = distance(on, p);
    return far <= c.radius ? p : on + (p - on) * (c.radius / far);
}

}  // namespace coop::combat
