// Is there room? Asked by the host, of the game's physics, in the scene that stands.
#pragma once

#include <optional>

#include "base/math.hpp"

namespace coop::scene::glue {

/// See Port::room_for_tube and Port::room_to_stand. `me`: where my own player stands, whom the game's physics do not see here.
bool room_for_tube(const Pose& exit, const Pose& from, const std::optional<Vec3>& me);
std::optional<Vec3> room_to_stand(Vec3 near_here, const Pose& from, const std::optional<Vec3>& me);


/// See Port::room_beside and Port::sees.
std::optional<Pose> room_beside(Vec3 feet, Vec3 eyes, float yaw);
bool sees(Vec3 from, Vec3 to);

}  // namespace coop::scene::glue
