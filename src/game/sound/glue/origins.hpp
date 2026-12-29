// What the objects of the scene are that sounds come from: found by walking up from them to the first thing that somebody
// knows. No memory of its own, so nothing here can be out of date.
#pragma once

#include "game/sound/port.hpp"

namespace game {
struct Sosig;
struct SosigBrain;
struct Transform;
}  // namespace game

namespace coop::sound::glue::origins {

Source of(::game::Transform*);
/// Whoever speaks with this one: his voice comes from his head.
Source of_mouth(::game::SosigBrain*);
/// For the game's functions that give their sounds only a place: whose they are.
Source of_tube();
Source of_grinder(::game::Sosig* victim);

Nearby around(Vec3 at, float reach);

}  // namespace coop::sound::glue::origins
