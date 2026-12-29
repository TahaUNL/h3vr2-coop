// The engine's own functions, called without the game's C# in between: for poses and switches that
// are read or written many times per frame. No garbage, no exceptions, about ten nanoseconds.
//
// Each has a slow equivalent in the generated headers (Transform::get_position, ...); the lab
// compares them. Only the layers of a Collider have none: the game never needs them, so its C# has
// lost that property. `this` must not be null or destroyed: that throws, as everywhere.
#pragma once

#include "il2/runtime.hpp"

namespace game {
struct Collider;
struct GameObject;
struct Rigidbody;
struct Transform;
}  // namespace game

namespace il2::fast {

/// Looks up all engine functions of this file, so that a missing one is known at start-up; returns
/// the names of the missing ones, separated by newlines. Using a missing one throws MissingSymbol.
std::string resolve_all();

// ---- Transform
Vec3 position(game::Transform* t);
Quat rotation(game::Transform* t);
Pose pose(game::Transform* t);
Vec3 local_position(game::Transform* t);
Quat local_rotation(game::Transform* t);
Pose local_pose(game::Transform* t);
Vec3 local_scale(game::Transform* t);
Vec3 lossy_scale(game::Transform* t);
void set_position(game::Transform* t, Vec3 p);
void set_rotation(game::Transform* t, Quat q);
void set_pose(game::Transform* t, const Pose& p);
void set_local_position(game::Transform* t, Vec3 p);
void set_local_rotation(game::Transform* t, Quat q);
void set_local_pose(game::Transform* t, const Pose& p);
void set_local_scale(game::Transform* t, Vec3 s);

int child_count(game::Transform* t);
game::Transform* child(game::Transform* t, int index);
game::Transform* parent(game::Transform* t);
/// `parent` may be null (top level of the scene).
void set_parent(game::Transform* t, game::Transform* parent, bool world_position_stays);

// ---- GameObject
bool active_self(game::GameObject* o);
bool active_in_hierarchy(game::GameObject* o);
void set_active(game::GameObject* o, bool active);

// ---- Rigidbody
Pose pose(game::Rigidbody* b);
Vec3 velocity(game::Rigidbody* b);
Vec3 angular_velocity(game::Rigidbody* b);
bool kinematic(game::Rigidbody* b);
void set_position(game::Rigidbody* b, Vec3 p);
void set_rotation(game::Rigidbody* b, Quat q);
/// Where a kinematic body should be after the next physics step.
void move_to(game::Rigidbody* b, const Pose& p);
void set_velocity(game::Rigidbody* b, Vec3 v);
void set_angular_velocity(game::Rigidbody* b, Vec3 v);
void set_kinematic(game::Rigidbody* b, bool kinematic);

// ---- Collider
/// Bits of the layers that go through it whatever the table of the project says. It is still found on its own layer.
i32 excluded_layers(game::Collider* c);
void set_excluded_layers(game::Collider* c, i32 layers);

// ---- Time
float time();
float delta_time();
float unscaled_time();
float unscaled_delta_time();
float fixed_delta_time();
/// Seconds since the start of the game, not stopped by loading or by the time scale.
double realtime();
int frame_count();

}  // namespace il2::fast
