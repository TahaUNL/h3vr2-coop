#include "game/combat/place.hpp"

#include <cmath>

#include "base/mutation.hpp"

namespace coop::combat {

namespace {

/// So far the joint above a link is open: always by the same because he is as tall as he is, and a bit more when he looks at his feet.
float gap_above(const puppet::Links& links, int link, float open) {
    const Pose& below = links[size_t(link)];
    return open + std::max((puppet::lower_joint(links[size_t(link + 1)]) - below.point({0, puppet::kHalfLink + open, 0})).y, 0.0f);
}

float below_the_eyes(Vec3 at, const puppet::Links& links) { return links[puppet::kHead].point(puppet::kEyes).y - at.y; }

/// His chest goes a quarter of the way with his head (puppet::body_links), and the game's box does not. So much higher than its middle a place
/// of it is when he stands upright and looks as he does.
float above_the_middle(Vec3 on, Quat chest, Quat head) {
    constexpr float kGoesWith = 0.25f;
    const Vec3 across = slerp(chest, head, -kGoesWith / (1 - kGoesWith)) * Vec3{1, 0, 0};  // he bends around this
    const Quat upright = axis_angle({0, 1, 0}, std::atan2(-across.z, across.x));
    return (slerp(upright, head, kGoesWith) * on).y;
}

/// Does the game make the same of two places in the space of a box? It asks for the side, and at the torso for the height.
bool counts_the_same(Box box, Vec3 a, Vec3 b) {
    if ((a.z >= 0) != (b.z >= 0)) return false;
    return box == Box::Head ? (a.y > 0) == (b.y > 0) : std::fabs(a.y - b.y) < 0.001f;
}

}  // namespace

float height_upright(const puppet::Links& links, float tall, int link, float y) {
    const auto open = puppet::open_joints(tall);
    float height = puppet::kLowestLink + y;
    for (int i = 0; i < link; i++) height += 2 * puppet::kHalfLink + gap_above(links, i, COOP_MUT("all_have_the_same_legs") ? 0.0f : open[size_t(i)]);
    return height;
}

Box box_for(Part part, Vec3 at, const puppet::Links& links) {
    switch (part) {
        case Part::LeftHand: return Box::LeftHand;
        case Part::RightHand: return Box::RightHand;
        case Part::Head: return below_the_eyes(at, links) > kHeadBox && !COOP_MUT("his_throat_is_a_head") ? Box::Torso : Box::Head;
        default: return Box::Torso;
    }
}

Told tell(Part part, Vec3 at, const puppet::Links& links, float tall, const Shape& box) {
    const Box which = box_for(part, at, links);
    if (is_hand(part)) return {which, at};
    const Pose& link = links[size_t(part)];
    const Quat head = links[puppet::kHead].q;
    const Vec3 on = inverse(link).point(at);
    Vec3 to = on - puppet::kEyes;  // the game's ball is around the eyes
    if (which == Box::Torso) {
        // So high his eyes are when he stands upright and holds his head as he does, and so high is the place then.
        const float eyes = height_upright(links, tall, puppet::kHead, -puppet::kHalfLink) + (head * (puppet::kEyes + Vec3{0, puppet::kHalfLink, 0})).y;
        const float height = part == Part::Head    ? eyes - below_the_eyes(at, links)
                             : part == Part::Torso ? height_upright(links, tall, puppet::kTorso, above_the_middle(on, link.q, head))
                                                   : height_upright(links, tall, int(part), on.y);
        // The damage grows from the middle of the lower round end of the box to the middle of the upper one (Player.ProjectileHit). Who
        // crouches has a shorter box, and each place of him its share of it. Whose eyes are higher than he is tall floats.
        const float upright = eyes - kHeadBox - kTorsoBox, now = std::max(box.height - kTorsoBox, 2 * kTorsoBox);
        to = {on.x, now < upright ? kTorsoBox + (height - kTorsoBox) * (now - kTorsoBox) / (upright - kTorsoBox) : height + now - upright, on.z};
    }
    if (COOP_MUT("counts_by_the_height_above_the_floor")) return {which, at};
    // Who stands as the game has him is hit where the game has him, to the bit.
    return {which, counts_the_same(which, to, inverse(box.frame).point(at)) ? at : box.frame.point(to)};
}

Stick stick_of(Part part, const Pose& frame) {
    if (is_hand(part)) return {frame.p, frame.p, kHandBox};
    return {frame.point({0, -puppet::kLinkCore, 0}), frame.point({0, puppet::kLinkCore, 0}), puppet::kLinkRadius};
}

Stick stick_of(Box box, const Shape& shape) {
    if (box != Box::Torso) return {shape.frame.p, shape.frame.p, box == Box::Head ? kHeadBox : kHandBox};
    return {shape.frame.point({0, kTorsoBox, 0}), shape.frame.point({0, std::max(shape.height - kTorsoBox, kTorsoBox), 0}), kTorsoBox};
}

}  // namespace coop::combat
