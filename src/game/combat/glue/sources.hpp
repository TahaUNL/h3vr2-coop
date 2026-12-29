// Who did it, in the words of the game: every damage and every projectile carries an entity of the game's AI world, the
// name of who did it and the name of his weapon. The entity is what the game compares, the names are what a killed player
// reads. Both are made on the machine that needs them.
#pragma once

#include <string>
#include <string_view>

#include "game/combat/port.hpp"
#include "gen/Footlong.Damage/DamageSource.layout.hpp"

namespace game {
struct Collider;
struct Component;
struct Sosig;
}  // namespace game

namespace il2 {
struct Object;
}

namespace coop::combat::glue {

::game::DamageSource source_of(const Culprit&);
/// Nobody, for the game: whoever strikes with his bare hand is not named (bare_hand() in combat.hpp).
bool is_nobody(const ::game::DamageSource&);

/// What the game writes as the weapon. Empty: none.
std::string weapon_name(Item);

/// Of what strikes: told_weapon() of the item that this belongs to. kNoItem: none.
Item weapon_of(const il2::Object* part);
/// The definition of the item that this belongs to, also when it has no number. Null: none.
::game::ItemDef* definition_of(const il2::Object* part);
/// The number of the item that this component or object belongs to. kNoItem: none.
Item item_of(const il2::Object* part);

/// The sosig that this is a part of, or who wears it. Null: none.
::game::Sosig* body_of(const il2::Object* part);
/// The enemy whose body this is. kNoEntity: not known to the others (people of the hub), or no session.
rep::EntityId enemy_of(::game::Sosig*);
/// It belongs to somebody whom only this machine has: people of the hub, and people one can talk to.
bool is_person(::game::Component* part);
/// The same for a drone, by any component of it.
rep::EntityId drone_of(const il2::Object* part);

/// Another player who is behind this source; kNoPeer: me, an enemy, nobody.
rep::PeerId culprit_of(const ::game::DamageSource&);

}  // namespace coop::combat::glue
