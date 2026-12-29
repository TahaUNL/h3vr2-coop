// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/PlayerHitbox.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/CapsuleCollider.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "il2/il2.hpp"

#include "game/bodies/glue/hit_boxes.hpp"

#include <cmath>

#include "base/mutation.hpp"
#include "game/bodies/bodies.hpp"

namespace coop::bodies::glue {

namespace fast = il2::fast;

namespace {

::game::Player* my_rig() {
    ::game::Player* me = local::rig();
    if (!me) il2::fail("the shapes of a player were asked for without a player");
    return me;
}

}  // namespace

// ---- a copy

void BoxCopy::make(Workshop& workshop, ::game::PlayerHitbox* mine, const char* name) {
    if (!il2::alive(mine)) il2::fail("my own player lacks a shape");
    object = workshop.copy(mine->get_gameObject());
    transform = object->get_transform();
    // Whoever finds a PlayerHitbox takes it for my player. Under the one that was hit last hangs the source of his moans.
    if (!COOP_MUT("he_counts_as_me")) il2::destroy_now(il2::get_component<::game::PlayerHitbox>(object));
    for (int k = fast::child_count(transform); k-- > 0;) il2::destroy_now(fast::child(transform, k)->get_gameObject());
    body = il2::get_component<::game::Rigidbody>(object);
    collider = il2::get_component<::game::Collider>(object);
    if (!body || !collider) il2::fail("a shape without a body or a collider");
    object->set_name(name);
}

void BoxCopy::finish() {
    // SurfaceMaterial.Awake makes the bullets know what it is made of. That is why it wakes up here and not when it is needed: they
    // learn it with their next step.
    Workshop::let_out(object);
    fast::set_active(object, false);
}

void BoxCopy::put(const Pose& pose, bool on) {
    fast::set_pose(transform, pose);
    if (!on) return;
    // A moved Transform counts from the next physics step on, and there is none in some frames. A body that is switched on
    // takes its place from it at once.
    fast::set_position(body, pose.p);
    fast::set_rotation(body, pose.q);
}

// ---- his body

HitBoxes::HitBoxes(Workshop& workshop, bool mine) {
    ::game::Player* me = my_rig();
    constexpr const char* kNames[2][puppet::kLinks + 2] = {
        {"coop hit lower legs", "coop hit upper legs", "coop hit torso", "coop hit head", "coop hit hand L", "coop hit hand R"},
        {"coop me lower legs", "coop me upper legs", "coop me torso", "coop me head", "coop me hand L", "coop me hand R"}};
    const auto& names = kNames[mine];
    for (size_t i = 0; i < links_.size(); i++) {
        links_[i].make(workshop, me->_hitboxTorso(), names[i]);
        auto* capsule = il2::cast<::game::CapsuleCollider>(links_[i].collider.get());
        capsule->set_center({});
        capsule->set_radius(puppet::kLinkRadius);
        capsule->set_height(2 * (puppet::kLinkCore + puppet::kLinkRadius));
    }
    hands_[local::kLeft].make(workshop, me->_hitboxHandLeft(), names[puppet::kLinks]);
    hands_[local::kRight].make(workshop, me->_hitboxHandRight(), names[puppet::kLinks + 1]);
    each([](BoxCopy& shape) {
        if (!COOP_MUT("shapes_lie_among_the_boxes")) shape.object->set_layer(kLayerOfShapes);
        shape.finish();
    });
}

void HitBoxes::place(const HitShapes* shapes) {
    if (shapes) {
        for (size_t i = 0; i < links_.size(); i++) links_[i].put(shapes->links[i], on_);
        for (size_t h = 0; h < hands_.size(); h++) hands_[h].put({shapes->hand[h], {}}, on_);
    }
    if (on_ == (shapes != nullptr)) return;
    on_ = shapes != nullptr;
    each([this](BoxCopy& shape) { fast::set_active(shape.object, on_); });
}

int HitBoxes::part_of(const ::game::Collider* collider) const {
    if (!collider) return -1;
    for (size_t i = 0; i < links_.size(); i++)
        if (links_[i].collider.get() == collider) return kHitLinks + int(i);
    for (size_t h = 0; h < hands_.size(); h++)
        if (hands_[h].collider.get() == collider) return kHitLeftHand + int(h);
    return -1;
}

// ---- for beams

BeamBoxes::BeamBoxes(Workshop& workshop) {
    ::game::Player* me = my_rig();
    ::game::PlayerHitbox* const mine[kAll] = {me->_hitboxHead(), me->_hitboxTorso(), me->_hitboxHandLeft(), me->_hitboxHandRight()};
    constexpr const char* kNames[kAll] = {"coop box head", "coop box torso", "coop box hand L", "coop box hand R"};
    for (size_t i = 0; i < boxes_.size(); i++) {
        boxes_[i].make(workshop, mine[i], kNames[i]);
        boxes_[i].finish();
    }
    torso_ = il2::cast<::game::CapsuleCollider>(boxes_[kTorso].collider.get());
}

void BeamBoxes::place(const GameBoxes* boxes) {
    if (boxes) {
        boxes_[kHead].put(boxes->head, on_);
        boxes_[kTorso].put(boxes->torso, on_);
        boxes_[kLeftHand].put({boxes->hand[local::kLeft], {}}, on_);
        boxes_[kRightHand].put({boxes->hand[local::kRight], {}}, on_);
        if (std::fabs(boxes->height - height_) > 0.003f) {
            height_ = boxes->height;
            torso_->set_center({0, height_ / 2, 0});
            torso_->set_height(height_);
        }
    }
    if (on_ == (boxes != nullptr)) return;
    on_ = boxes != nullptr;
    for (BoxCopy& box : boxes_) fast::set_active(box.object, on_);
}

bool BeamBoxes::is(const ::game::Collider* collider) const {
    for (const BoxCopy& box : boxes_)
        if (collider && box.collider.get() == collider) return true;
    return false;
}

}  // namespace coop::bodies::glue
