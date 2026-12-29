// Keeps my player from walking through another one: an upright capsule on the layer that only the game's mover feels.
#pragma once

#include "game/bodies/glue/workshop.hpp"
#include "game/bodies/shapes.hpp"
#include "il2/runtime.hpp"

namespace game {
struct CapsuleCollider;
struct Collider;
struct GameObject;
struct Rigidbody;
}  // namespace game

namespace coop::bodies::glue {

class Barrier {
public:
    Barrier();
    Barrier(const Barrier&) = delete;
    Barrier& operator=(const Barrier&) = delete;

    void place(const Blocker&);
    bool is(const ::game::Collider*) const;

private:
    Own object_;
    il2::Handle<::game::Rigidbody> body_;
    il2::Handle<::game::CapsuleCollider> capsule_;
    float radius_ = 0, height_ = 0;
    bool on_ = false;
};

}  // namespace coop::bodies::glue
