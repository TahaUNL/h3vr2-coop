#include "game/map/marks.hpp"

#include <cmath>

#include "base/mutation.hpp"
#include "game/map/colours.hpp"

namespace coop::map {

namespace {

/// Of whoever is away: his headset is off, or his network is gone. With less than this nothing is left of a figure of three millimetres.
constexpr float kAway = 0.4f;

/// The half of a box that has been turned, along the axes of the world.
Vec3 turned(Quat q, Vec3 half) {
    const Vec3 x = q * Vec3{half.x, 0, 0}, y = q * Vec3{0, half.y, 0}, z = q * Vec3{0, 0, half.z};
    return {std::fabs(x.x) + std::fabs(y.x) + std::fabs(z.x), std::fabs(x.y) + std::fabs(y.y) + std::fabs(z.y), std::fabs(x.z) + std::fabs(y.z) + std::fabs(z.z)};
}

}  // namespace

Marks marks_of(std::span<const bodies::RemotePlayer> others) {
    using bodies::Life;
    Marks marks;
    size_t came = 0;
    for (const bodies::RemotePlayer& p : others) {
        if (p.peer >= rep::kMaxPeers) continue;
        const size_t order = came++;
        // Who loads, is in a tube or in a grinder is nowhere. Of who has not said yet where he is in this life nobody knows it.
        if (!p.here || (p.life != Life::Alive && p.life != Life::Dead)) continue;
        Mark& m = marks[p.peer];
        m.there = true;
        m.lies = p.life == Life::Dead && !COOP_MUT("the_dead_stand");
        m.light = tone_of(COOP_MUT("colours_by_order_of_coming") ? rep::PeerId(order + 1) : p.peer).light;
        if (p.silent && !COOP_MUT("the_silent_shine")) m.light = {m.light.r * kAway, m.light.g * kAway, m.light.b * kAway, m.light.a};
        m.feet = COOP_MUT("marks_at_the_head") ? p.eyes.p : p.feet;
        m.yaw = p.yaw;
    }
    return marks;
}

Stand stand_of(const Mark& mark, const Drawn& map, const Figure& figure) {
    Stand s;
    s.size = COOP_MUT("marks_keep_their_size") ? 1 / map.cell : map.size;
    s.at.p = mark.feet / map.cell;
    if (COOP_MUT("marks_on_one_floor")) s.at.p.y = 0;
    if (mark.lies) {
        // Flat on the floor, with his middle where he stood. An upright one is round, so nobody could see it turned: it is not, like mine.
        s.at.q = axis_angle({0, 1, 0}, mark.yaw) * axis_angle({1, 0, 0}, kPi / 2);
        s.at.p += Vec3{0, figure.half.z * s.size, 0} - s.at.q * figure.middle * s.size;
    }
    const Vec3 half = turned(s.at.q, figure.half) * (s.size * map.zoom), middle = map.origin + s.at.point(figure.middle * s.size) * map.zoom - map.middle();
    const float reach = COOP_MUT("marks_go_out_at_half_light") ? (map.fade + map.zoom / 2) / 2 : map.fade;
    const auto meets = [&](float at, float mine, float window) { return std::fabs(at) <= window + reach + mine; };
    s.seen = (meets(middle.x, half.x, map.half.x) && meets(middle.y, half.y, map.half.y) && meets(middle.z, half.z, map.half.z)) || COOP_MUT("marks_outside_of_the_window");
    return s;
}

}  // namespace coop::map
