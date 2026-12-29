// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/UnityEngine.PhysicsModule/Physics.hpp"
#include "gen/UnityEngine.PhysicsModule/QueryTriggerInteraction.hpp"
#include "gen/UnityEngine.PhysicsModule/RaycastHit.hpp"
#include "il2/il2.hpp"

#include "game/scene/glue/rooms.hpp"

#include <algorithm>
#include <cmath>

#include "base/mutation.hpp"

namespace coop::scene::glue {

using ::game::Physics;
constexpr auto kNoTriggers = ::game::QueryTriggerInteraction::Ignore;

namespace {

// Layers of the game: walls and floors, invisible walls for players, invisible floors for players. The bodies of friends
// stand on the second one, my own player on none of them.
constexpr i32 kWalls = 1 << 3, kPlayerWalls = 1 << 12, kPlayerFloors = 1 << 17;
constexpr i32 kFloor = kWalls | kPlayerFloors, kSolid = kFloor | kPlayerWalls;

constexpr float kExitHeight = 2.5f;  // of a tube above its floor
constexpr float kStep = 0.4f;        // the floor may be that much higher or lower
constexpr float kFront = 0.9f;       // before a tube: where one walks away from it
constexpr float kMe = 0.8f;          // from my own player
constexpr float kBelow = 3;          // so far below somebody who is not on the ground a place is looked for
constexpr float kEyes = 1.6f;
constexpr Vec3 kUp{0, 1, 0};

Vec3 ahead(const Pose& tube) {
    const Vec3 forward = tube.q * Vec3{0, 0, 1};
    return normalized(Vec3{forward.x, 0, forward.z});
}
Vec3 foot(const Pose& tube) { return tube.p - kUp * kExitHeight; }

/// `deep`: so far below it at most.
std::optional<Vec3> ground_below(Vec3 at, float deep) {
    ::game::RaycastHit hit{};
    if (!Physics::Raycast(at + kUp * 0.3f, -kUp, hit, 0.3f + deep, kFloor, kNoTriggers)) return std::nullopt;
    return hit.get_point();
}

std::optional<Vec3> floor_at(Vec3 about) {
    ::game::RaycastHit hit{};
    if (!Physics::Raycast(about + kUp * 0.6f, -kUp, hit, 0.6f + kStep, kFloor, kNoTriggers)) return std::nullopt;
    const Vec3 at = hit.get_point();
    if (std::fabs(at.y - about.y) > kStep) return std::nullopt;
    return at;
}

/// A column with round ends.
bool empty(Vec3 foot, float from, float to, float radius) {
    return !Physics::CheckCapsule(foot + kUp * (from + radius), foot + kUp * (to - radius), radius, kSolid, kNoTriggers);
}

bool is_there(const std::optional<Vec3>& me, Vec3 foot) {
    return me && std::fabs(me->y - foot.y) < kExitHeight && length(Vec3{me->x - foot.x, 0, me->z - foot.z}) < kMe && !COOP_MUT("the_host_is_air");
}

/// Nobody has to go round something, or through a wall, to be with the others.
bool in_sight(Vec3 foot, const Pose& from) {
    const Vec3 theirs = coop::scene::glue::foot(from) + ahead(from) * kFront;
    return !Physics::Linecast(theirs + kUp * 1.2f, foot + kUp * 1.2f, kSolid, kNoTriggers);
}

}  // namespace

bool room_for_tube(const Pose& exit, const Pose& from, const std::optional<Vec3>& me) {
    const Vec3 at = foot(exit), front = at + ahead(exit) * kFront;
    if (is_there(me, at)) return false;
    // In the start rooms of the levels a piece of wall begins just beside the place, and the tubes stand closer.
    const float radius = distance(exit.p, from.p) < 1.5f ? 0.55f : 0.6f;
    return floor_at(at) && floor_at(front) && empty(at, 0.35f, 2.6f, radius) && empty(front, 0.35f, 1.9f, 0.3f) && in_sight(front, from);
}

std::optional<Vec3> room_to_stand(Vec3 near_here, const Pose& from, const std::optional<Vec3>& me) {
    const auto floor = floor_at(near_here);
    if (!floor || std::fabs(floor->y - foot(from).y) > kStep || is_there(me, *floor)) return std::nullopt;
    if (!empty(*floor, 0.35f, 1.9f, 0.25f) || !in_sight(*floor, from)) return std::nullopt;
    return floor;
}

bool sees(Vec3 from, Vec3 to) { return !Physics::Linecast(from, to, kWalls, kNoTriggers); }

/// Behind his back first, so that he is not looked in the face by somebody who comes out of the dark. He himself is no obstacle for who is not there.
std::optional<Pose> room_beside(Vec3 feet, Vec3 eyes, float yaw) {
    const auto ground = ground_below(feet, kBelow);  // he may jump, or hang on a ladder
    if (!ground) return std::nullopt;
    const auto facing = [&](Vec3 from) { return yaw_towards(Vec3{eyes.x - from.x, 0, eyes.z - from.z}); };
    for (const float far : {1.5f, 2.2f, 3.0f})
        for (const float turn : {180.0f, 135.0f, 225.0f, 90.0f, 270.0f, 45.0f, 315.0f, 0.0f}) {
            const Vec3 there = *ground + axis_angle(kUp, yaw + turn * kDegToRad) * Vec3{0, 0, far};
            const auto at = floor_at(there);
            if (!at) continue;
            if ((!empty(*at, 0.35f, 1.9f, 0.25f) || !sees(*at + kUp * kEyes, {eyes.x, std::max(eyes.y, ground->y + 0.3f), eyes.z})) && !COOP_MUT("put_into_a_wall")) continue;
            return Pose{*at, facing(*at)};
        }
    if (!empty(*ground, 0.35f, 1.9f, 0.25f)) return std::nullopt;
    return Pose{*ground, axis_angle(kUp, yaw)};
}

}  // namespace coop::scene::glue
