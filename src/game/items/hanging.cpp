#include "game/items/hanging.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "base/mutation.hpp"
#include "game/local_player.hpp"

namespace coop::items {

namespace {

// From the axis of his body to the outside of his clothes. His skin is at 0.15; the shirt that everybody wears and the rigs over it are
// nearly the same, and only the top of the shirt is wider.
constexpr float kHips = 0.178f, kChest = 0.182f, kShoulders = 0.2f;
constexpr float kAir = 0.003f;
constexpr float kInTheMiddle = 0.03f;  // nearer to the axis than this nobody can say on which side of him it is
// The game has the shoulder 5 cm below the eyes, where one reaches for it over one's own. On the figure that is beside the head; its shoulder
// is lower. But a long rifle must not reach the floor when he crouches.
constexpr float kLower = 0.2f, kLowest = -0.5f;
// The middle of an empty pocket stands no further off his clothes than with a usual thing in it: a pistol, a grenade, a rifle on his back. The
// large shapes would hang before him by their own thickness; what is inside of him is not seen.
constexpr float kMostBefore = 0.055f;

float clothes(int slot) { return slot == local::kShoulder ? kShoulders : slot == local::kChest ? kChest : kHips; }

/// Straight away from his axis, through the middle of the pocket. That axis is the one of a body that stands: what hangs on him does not swing to
/// and fro when he bends his legs.
Vec3 outwards(Vec3 pocket, int slot) {
    const float side = std::hypot(pocket.x, pocket.z);
    return side > kInTheMiddle ? Vec3{pocket.x / side, 0, pocket.z / side} : Vec3{0, 0, slot == local::kShoulder ? -1.0f : 1.0f};
}

/// Calls f(corner, corner) for the twelve edges of its box.
template <class F>
void each_edge(const Hung& h, F&& f) {
    const Measures& m = *h.measures;
    Vec3 corner[8];
    for (int i = 0; i < 8; i++)
        corner[i] = h.at.point((m.middle + Vec3{i & 1 ? m.half.x : -m.half.x, i & 2 ? m.half.y : -m.half.y, i & 4 ? m.half.z : -m.half.z}) * h.scale);
    for (int i = 0; i < 8; i++)
        for (int bit = 1; bit < 8; bit <<= 1)
            if (!(i & bit)) f(corner[i], corner[i | bit]);
}

/// How far the boxes have to go along `way`, a horizontal unit vector, until the nearest point of them is `radius` away from the axis. Each
/// point beside the axis by less than that has to be at least so far in front of it as the circle is there; between two corners that
/// is worst where the edge has the direction of the circle.
float until_they_touch(std::span<const Hung> things, Vec3 way, float radius) {
    const Vec3 beside{-way.z, 0, way.x};
    float most = -std::numeric_limits<float>::max();
    for (const Hung& h : things) {
        if (!h.measures) continue;
        each_edge(h, [&](Vec3 a, Vec3 b) {
            float u0 = dot(a, beside), u1 = dot(b, beside), away0 = dot(a, way), away1 = dot(b, way);
            if (u0 > u1) std::swap(u0, u1), std::swap(away0, away1);
            const float from = std::max(u0, -radius), to = std::min(u1, radius);
            if (from > to) return;
            const bool edge_on = u1 - u0 < 1e-5f;
            const float slope = edge_on ? 0 : (away1 - away0) / (u1 - u0);
            for (const float u : {from, to, clamp(-slope * radius / std::sqrt(1 + slope * slope), from, to)}) {
                const float away = edge_on ? std::min(away0, away1) : away0 + slope * (u - u0);
                most = std::max(most, std::sqrt(std::max(radius * radius - u * u, 0.0f)) - away);
            }
        });
    }
    return most > -1e9f ? most : 0;
}

}  // namespace

Vec3 to_his_clothes(std::span<const Hung> things, int slot) {
    if (things.empty() || !things[0].measures || COOP_MUT("things_hang_where_the_game_has_them")) return {};
    const Vec3 way = outwards(things[0].at.point(things[0].measures->hook * things[0].scale), slot);
    Vec3 move = way * until_they_touch(things, way, clothes(slot) + kAir);
    if (slot == local::kShoulder && !COOP_MUT("rifles_hang_beside_his_head")) {
        float lowest = 1e9f;
        for (const Hung& h : things)
            if (h.measures) each_edge(h, [&](Vec3 a, Vec3 b) { lowest = std::min({lowest, a.y, b.y}); });
        move.y = -clamp(lowest - kLowest, 0.0f, kLower);
    }
    return finite(move) ? move : Vec3{};
}

Vec3 to_his_clothes(const Measures& drawn, const Pose& at, int slot) {
    // What is as long as wide and high is a ball: no corner of it sticks into him, whichever way it is turned.
    const Vec3 h = drawn.half, middle = at.point(drawn.middle);
    const bool ball = std::fabs(h.x - h.y) < 1e-4f && std::fabs(h.x - h.z) < 1e-4f && !COOP_MUT("balls_have_corners");
    const Vec3 way = outwards(ball ? middle : at.point(drawn.hook), slot);
    const Measures round{{}, h, {}};
    const Hung hung = ball ? Hung{&round, {middle, yaw_towards(way)}, 1} : Hung{&drawn, at, 1};
    Vec3 move = to_his_clothes({&hung, 1}, slot);
    if (const float before = dot(middle + move, way) - clothes(slot); before > kMostBefore && !COOP_MUT("large_circles_stand_off")) move = move - way * (before - kMostBefore);
    return move;
}

// As Pocket.UpdateMaterial has it.
Paint paint(bool copies, bool locked) { return copies ? Paint::Copies : locked && !COOP_MUT("locked_pockets_look_like_others") ? Paint::Locked : Paint::Plain; }

float Gliding::grown(float share) {
    // Pocket.OvershootEase, and the 20 percent of Pocket.hoverScale.
    constexpr float kOver = 2.5949095f;
    const float x = share * 2, y = x - 2;
    return 1 + 0.1f * (share < 0.5f ? x * x * ((kOver + 1) * x - kOver) : y * y * ((kOver + 1) * y + kOver) + 2);
}

bool Gliding::step(float dt, Vec3 to, bool near) {
    constexpr float kTakes = 0.2f;   // seconds: Pocket.AlignLerpDuration, Pocket.hoverScaleDuration
    constexpr float kSame = 0.001f;  // metres. The place of the same thing is worked out anew in every frame, far away from the middle of the world
    const bool first = !std::exchange(there_, true);
    if (first || distance(to, to_) > kSame) from_ = first || COOP_MUT("circles_jump") ? to : at_, to_ = to, way_ = first ? 1.0f : 0.0f;
    const Vec3 was = at_;
    way_ = std::min(way_ + dt / kTakes, 1.0f);
    at_ = way_ < 1 ? from_ + (to_ - from_) * way_ : to_;
    const float grew = share_;
    share_ = clamp(near ? 1.0f : 0.0f, share_ - dt / kTakes, share_ + dt / kTakes);
    return first || was != at_ || grew != share_;
}

}  // namespace coop::items
