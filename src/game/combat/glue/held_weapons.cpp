// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/SurfaceMaterialDef.hpp"
#include "gen/Footlong.Content.System/ExternalReference_1.hpp"
#include "gen/Footlong/SurfaceMaterial.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/BoxCollider.hpp"
#include "gen/UnityEngine.PhysicsModule/CapsuleCollider.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "il2/fast.hpp"
#include "il2/il2.hpp"

#include "game/combat/glue/held_weapons.hpp"

#include "game/bodies/bodies.hpp"
#include "game/combat/glue/gear.hpp"
#include "game/ghost/ghost.hpp"
#include "game/items/fields.hpp"
#include "game/items/items.hpp"
#include "game/schema.hpp"
#include "rep/replicator.hpp"

namespace coop::combat::glue {

namespace fast = il2::fast;

namespace {

/// Switched on in the prefab, with everything that it hangs on.
bool is_on(::game::Transform* t, ::game::Transform* root) {
    for (; t; t = fast::parent(t)) {
        if (!fast::active_self(t->get_gameObject())) return false;
        if (t == root) break;
    }
    return true;
}

}  // namespace

::game::GameObject* solid_shape(::game::GameObject* prefab, ::game::Transform* on, std::vector<i32>& ids) {
    ids.clear();
    ::game::Transform* root = prefab->get_transform();
    const Pose origin = fast::pose(root);
    ::game::GameObject* shape = nullptr;
    // All weapons of enemies are made of boxes, and a few of capsules.
    for (::game::Collider* part : *il2::get_components<::game::Collider>(prefab, il2::kChildren | il2::kInactiveToo)) {
        auto* box = il2::try_cast<::game::BoxCollider>(part);
        auto* capsule = box ? nullptr : il2::try_cast<::game::CapsuleCollider>(part);
        ::game::Transform* place = part->get_transform();
        if ((!box && !capsule) || part->get_isTrigger() || !part->get_enabled() || !is_on(place, root)) continue;
        if (!shape) {
            // Asleep until it is complete.
            shape = ::game::GameObject::New("coop: solid for bullets");
            fast::set_active(shape, false);
            fast::set_parent(shape->get_transform(), on, false);
            auto* body = il2::add_component<::game::Rigidbody>(shape);
            fast::set_kinematic(body, true);
            body->set_useGravity(false);
        }
        ::game::GameObject* piece = ::game::GameObject::New("coop: solid for bullets");
        piece->set_layer(bodies::kLayerOfShapes);
        ::game::Transform* t = piece->get_transform();
        fast::set_parent(t, shape->get_transform(), false);
        fast::set_local_pose(t, relative(origin, fast::pose(place)));
        fast::set_local_scale(t, fast::lossy_scale(place));
        ::game::Collider* made = nullptr;
        if (box) {
            auto* b = il2::add_component<::game::BoxCollider>(piece);
            b->set_center(box->get_center());
            b->set_size(box->get_size());
            made = b;
        } else {
            auto* c = il2::add_component<::game::CapsuleCollider>(piece);
            c->set_center(capsule->get_center());
            c->set_radius(capsule->get_radius());
            c->set_height(capsule->get_height());
            c->set_direction(capsule->get_direction());
            made = c;
        }
        // Guns have none, and then bullets take the usual material for them. It tells the bullets of its collider at once.
        ::game::SurfaceMaterialDef* material = nullptr;
        if (auto* surface = il2::get_component<::game::SurfaceMaterial>(part); surface && surface->_def().TryGetAsset(material) && il2::alive(material))
            il2::add_component<::game::SurfaceMaterial>(piece)->set_Def(material);
        ids.push_back(made->GetInstanceID());
    }
    if (shape) fast::set_active(shape, true);
    return shape;
}

void HeldWeapons::look_at(const rep::Entity& e) {
    items::Place place;
    items::Info info;
    const bool held = items::read(e.state(game::item_state::kPlace), place) && place.kind == items::Place::Kind::EnemyHand && place.at < 2 && items::read(e.info(), info);
    const auto known = all_.find(e.id);
    if (!held) {
        if (known != all_.end()) known->second.holder = {};
        return;
    }
    Weapon& w = known != all_.end() ? known->second : all_[e.id];
    w.holder = {place.of, place.at};
    w.item = info.def;
}

void HeldWeapons::ended(rep::EntityId item) {
    if (const auto known = all_.find(item); known != all_.end()) known->second.holder = {};
}

void HeldWeapons::take_away(Weapon& w) {
    for (i32 id : w.colliders) by_collider_.erase(id);
    w.colliders.clear();
    if (::game::GameObject* shape = w.shape.live()) il2::destroy(shape);
    w.picture = {};
    w.shape = {};
    w.body = {};
}

void HeldWeapons::update(Gear& gear) {
    bool made = false;
    for (auto it = all_.begin(); it != all_.end();) {
        Weapon& w = it->second;
        if (w.holder.enemy == rep::kNoEntity) {
            take_away(w);
            it = all_.erase(it);
            continue;
        }
        ghost::Ghost* picture = items::ghost_of(it->first);
        ::game::Transform* on = picture && picture->shown() ? picture->transform() : nullptr;
        // While the picture is switched off, so is what hangs on it.
        if (on && w.picture.live() != on) {
            Kind* kind = made ? nullptr : gear.of(w.item);
            if (kind) {
                made = true;  // one in a frame: when a level begins there are dozens
                take_away(w);
                w.picture = on;
                w.at = picture->pose();
                if (::game::GameObject* shape = solid_shape(kind->prefab(), on, w.colliders)) {
                    w.shape = shape;
                    w.body = il2::get_component<::game::Rigidbody>(shape);
                    for (i32 id : w.colliders) by_collider_[id] = it->first;
                }
            }
        } else if (on && picture->pose() != w.at) {
            // It hangs on its picture, but bullets would find it where that was at the last physics step.
            w.at = picture->pose();
            if (::game::Rigidbody* body = w.body.live()) fast::set_position(body, w.at.p), fast::set_rotation(body, w.at.q);
        }
        ++it;
    }
}

void HeldWeapons::clear() {
    for (auto& [item, w] : all_) take_away(w);
    all_.clear();
    by_collider_.clear();
}

const HeldWeapons::Holder* HeldWeapons::who_holds(i32 collider, Pose* at) const {
    const auto item = by_collider_.find(collider);
    if (item == by_collider_.end()) return nullptr;
    const auto weapon = all_.find(item->second);
    if (weapon == all_.end() || weapon->second.holder.enemy == rep::kNoEntity) return nullptr;
    if (at) *at = weapon->second.at;
    return &weapon->second.holder;
}

}  // namespace coop::combat::glue
