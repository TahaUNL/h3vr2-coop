#include "game/bodies/shapes.hpp"

#include "base/mutation.hpp"
#include "game/bodies/bodies.hpp"

namespace coop::bodies {

float euler_yaw(Quat q) {
    q = normalized(q);
    const float up_down = 2 * (q.y * q.z - q.w * q.x);  // minus the sine of the angle downwards
    if (up_down < -0.999f || up_down > 0.999f) {
        const float side = 2 * (q.x * q.y - q.w * q.z), across = 1 - 2 * (q.y * q.y + q.z * q.z);
        return std::atan2(up_down < 0 ? side : -side, across);
    }
    return std::atan2(2 * (q.x * q.z + q.w * q.y), 1 - 2 * (q.x * q.x + q.y * q.y));
}

bool pose_of_shape(const HitShapes& shapes, int part, Pose& out) {
    static_assert(int(kHitLinks) + int(puppet::kLinks) == int(kHitLeftHand));
    if (part >= kHitLinks && part < kHitLeftHand) out = shapes.links[size_t(part - kHitLinks)];
    else if (part == kHitLeftHand || part == kHitRightHand) out = {shapes.hand[part - kHitLeftHand], {}};
    else return false;
    return true;
}

GameBoxes game_boxes(const Pose& eyes, float room_floor, const Pose (&wrists)[local::kHands]) {
    GameBoxes b;
    b.head = eyes;
    b.torso = {{eyes.p.x, room_floor, eyes.p.z}, axis_angle({0, 1, 0}, euler_yaw(eyes.q))};
    b.height = std::max(eyes.p.y - room_floor - kHeadBox, 0.0f);
    for (int h = 0; h < local::kHands; h++) b.hand[h] = wrists[h].point(kPalm[h]);
    return b;
}

Blocker blocker(Vec3 me, Vec3 his_feet, float his_eyes, bool solid) {
    constexpr float kRadius = 0.2f, kThinnest = 0.05f;
    // Less than what the mover keeps off by itself, so that I cannot press myself into him bit by bit.
    constexpr float kAir = 0.003f;
    Blocker b;
    const float apart = std::hypot(me.x - his_feet.x, me.z - his_feet.z);
    b.radius = COOP_MUT("blocker_is_rigid") ? kRadius : std::min(kRadius, apart - kMoverRadius - kAir);
    // Above him or below him there is nothing: his head is not a floor, and his feet are not a ceiling.
    const bool beside = (me.y < his_eyes - 0.2f && me.y > his_feet.y - 2) || COOP_MUT("his_head_is_a_floor");
    b.on = solid && beside && b.radius > kThinnest;
    if (!b.on) b.radius = 0;
    b.foot = his_feet + Vec3{0, 0.1f, 0};
    b.height = std::max(his_eyes + 0.25f, his_feet.y + 1.9f) - b.foot.y;
    return b;
}

Pose slot_place(const puppet::Links& links, const Pose& eyes, int slot) {
    // The game hangs them on Player.Torso: at the eyes, turned like the torso. The middle of the torso link of a
    // figure that stands is half a metre below and a tenth behind that point.
    constexpr Vec3 kFromTorso{0, 0.5f, 0.1f};
    const auto on_torso = [&](Vec3 in_the_game) { return Pose{links[puppet::kTorso].point(in_the_game + kFromTorso), links[puppet::kTorso].q}; };
    switch (slot) {
        case local::kShoulder: return on_torso({0.303f, -0.052f, -0.268f});
        case local::kBackpack: return on_torso({-0.303f, -0.052f, -0.268f});
        case local::kChest: return on_torso({0, -0.25f, 0});
        case local::kBelt: return on_torso({0, -0.5f, 0});
        case local::kHat:
        case local::kFace:
        case local::kEars: return eyes;
        default: return links[puppet::kTorso];
    }
}

Pose tag_place(Vec3 his_eyes, Vec3 viewer) {
    constexpr float kAbove = 0.23f;  // from the eyes to its lower edge
    const Vec3 middle = his_eyes + Vec3{0, kAbove + kTagHeight / 2, 0};
    Vec3 away = middle - viewer;
    away.y = 0;
    return {middle, length_sq(away) > 1e-6f ? yaw_towards(away) : Quat{}};
}

float bar_fill(float health, float empty, float full) {
    const float v = clamp01(health);
    return v > 0.0001f && v < 0.9999f ? empty + v * (full - empty) : v;
}

bool too_close(const puppet::Links& links, Vec3 my_eyes) { return puppet::nearest_link(links, my_eyes).distance < 0.04f; }

bool Box::contains(Vec3 point, float margin) const {
    const Vec3 off = relative(at, {point, {}}).p - middle;
    return std::fabs(off.x) <= half.x + margin && std::fabs(off.y) <= half.y + margin && std::fabs(off.z) <= half.z + margin;
}

}  // namespace coop::bodies
