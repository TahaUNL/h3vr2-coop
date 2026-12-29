// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/CapsuleCollider.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "il2/il2.hpp"

#include "game/bodies/glue/barrier.hpp"

#include <cmath>


namespace coop::bodies::glue {

namespace {
constexpr i32 kPlayerBarrier = 12;  // the layer. It collides with that of the mover and with nothing else
}

Barrier::Barrier() {
    object_ = new_object("coop barrier");
    object_->set_layer(kPlayerBarrier);
    body_ = il2::add_component<::game::Rigidbody>(object_);
    il2::fast::set_kinematic(body_, true);
    capsule_ = il2::add_component<::game::CapsuleCollider>(object_);
    capsule_->set_enabled(false);
}

void Barrier::place(const Blocker& b) {
    if (b.on) {
        // In this order. The mover looks before the next physics step: a new place that is only in the Transform would be
        // unknown to it, the new radius would not, and he would be pushed.
        il2::fast::set_position(body_, b.foot);
        const bool higher = std::fabs(b.height - height_) > 0.01f;
        if (higher) {
            height_ = b.height;
            capsule_->set_center({0, height_ / 2, 0});
        }
        if (b.radius < radius_ || b.radius > radius_ + 0.0005f) {
            radius_ = b.radius;
            capsule_->set_radius(radius_);
        }
        if (higher) capsule_->set_height(height_);
    }
    if (b.on == on_) return;
    on_ = b.on;
    capsule_->set_enabled(on_);
}

bool Barrier::is(const ::game::Collider* collider) const { return collider && static_cast<const ::game::Collider*>(capsule_.get()) == collider; }

}  // namespace coop::bodies::glue
