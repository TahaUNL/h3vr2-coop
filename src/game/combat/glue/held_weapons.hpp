// What an enemy has in his hands is a picture on a guest's machine, and a picture has nothing that a bullet could meet. Here it gets
// the shape that the weapon has in the game, for bullets alone: it lies on the layer of the players' bodies, where nothing but bullets
// looks and which touches nothing in the world, no hand, no thing and not the enemy himself.
#pragma once

#include <unordered_map>
#include <vector>

#include "game/combat/messages.hpp"
#include "il2/runtime.hpp"

namespace coop::rep {
struct Entity;
}

namespace game {
struct GameObject;
struct Rigidbody;
struct Transform;
}  // namespace game

namespace coop::combat::glue {

class Gear;

/// The solid parts of a weapon, hanging on `on` as on the weapon itself. `ids`: of its colliders. Null: it has none.
::game::GameObject* solid_shape(::game::GameObject* prefab, ::game::Transform* on, std::vector<i32>& ids);

class HeldWeapons {
public:
    /// Something has been said about this item. Only takes a note.
    void look_at(const rep::Entity&);
    void ended(rep::EntityId item);
    /// Once per frame, after the pictures have been placed.
    void update(Gear&);
    /// The scene goes, or the session.
    void clear();
    size_t size() const { return by_collider_.size(); }

    struct Holder {
        rep::EntityId enemy = rep::kNoEntity;  // none: nobody any more
        int hand = 0;                          // 0 left, 1 right
    };
    /// Null: this is no such weapon. `at`: where the weapon is.
    const Holder* who_holds(i32 collider, Pose* at = nullptr) const;

private:
    struct Weapon {
        Holder holder;
        Item item = kNoItem;
        il2::Handle<::game::Transform> picture;  // on which the shape hangs
        il2::Handle<::game::GameObject> shape;   // none: ammunition has no simple one
        il2::Handle<::game::Rigidbody> body;
        std::vector<i32> colliders;
        Pose at;
    };
    void take_away(Weapon&);

    std::unordered_map<rep::EntityId, Weapon> all_;
    std::unordered_map<i32, rep::EntityId> by_collider_;
};

}  // namespace coop::combat::glue
