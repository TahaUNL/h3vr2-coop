// A hand that does not move does no harm: who walks past somebody with his hands at his sides, or runs into the club that somebody only holds, is
// not struck. The newest build of the game has this rule; ours asks its hands the same question (docs/COMBAT.md, 7).
#pragma once

namespace game {
struct BluntHitSummary;
struct MeleeWeapon;
}  // namespace game

namespace coop::combat::glue {

/// Metres per second, in the room of the player: neither the stick nor a turn by stick moves a hand.
inline constexpr float kStill = 0.6f;

/// My player holds it, and the hand that has gripped it first does not move by itself. What was thrown is in no hand.
bool in_a_still_hand(::game::MeleeWeapon*);
/// The same of what has struck: his bare hand, or what he holds. No: it was thrown, or an enemy's, or nobody's.
bool by_a_still_hand(const ::game::BluntHitSummary&);

}  // namespace coop::combat::glue
