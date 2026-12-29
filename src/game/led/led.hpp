// The hand of a guest in the host's game (docs/COMBAT.md, 14): what he strikes an enemy with stands at the host as a body of the physics, and his hand pulls at
// it over the wire. The game finds by itself what comes of it. This is what the other features see of that. Everything answers "nobody" on a guest's machine, without a session,
// and while this feature is off: then a guest's strokes count as his pictures have felt them.
#pragma once

#include <memory>
#include <optional>

#include "game/led/lead.hpp"
#include "game/local_player.hpp"
#include "rep/types.hpp"

namespace game {
struct Collider;
struct HandCollider;
struct MeleeWeapon;
}  // namespace game

namespace coop::mod {
class Module;
}

namespace coop::led {

/// The guest whose hand has this weapon here. kNoPeer: nobody's has.
rep::PeerId whose_hand(::game::MeleeWeapon*);
/// Whether a weapon that is led does anything to what it touches: only to enemies, and not to one who has just felt it as a picture.
bool may_strike(::game::MeleeWeapon*, ::game::Collider* touched);
/// How fast the hand that leads it moves by itself, m/s. Nothing: nobody leads it, or it was thrown.
std::optional<float> speed_of_the_hand(::game::MeleeWeapon*);

// The same of his bare hand: for each of his hands that is near an enemy a copy of the game's own hand stands here.

/// kNoPeer: it is the hand of my own player.
rep::PeerId whose_hand(::game::HandCollider*);
/// Nothing: it is the hand of my own player, and the game knows how fast that is.
std::optional<float> speed_of_the_hand(::game::HandCollider*);

/// A guest has told that his picture of an enemy has felt this thing of his. `said`: the moment of the host's clock at which he has said it, `waited`: seconds since it was heard.
Stroke stroke(rep::EntityId thing, rep::EntityId enemy, rep::PeerId from, double said, double waited);
/// … or his bare hand.
Stroke stroke(local::Hand fist, rep::EntityId enemy, rep::PeerId from, double said, double waited);

std::unique_ptr<mod::Module> make_module();

}  // namespace coop::led
