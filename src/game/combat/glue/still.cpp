// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/BluntHitSummary.hpp"
#include "gen/Footlong/HandCollider.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/InteractionHand.hpp"
#include "gen/Footlong/MeleeWeapon.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/VelocityEstimator.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "il2/il2.hpp"

#include "game/combat/glue/still.hpp"

#include "base/math.hpp"
#include "base/mutation.hpp"
#include "game/led/led.hpp"
#include "game/local_player.hpp"
#include "game/time.hpp"

namespace coop::combat::glue {

namespace {

/// `moves`: what is in the world of this hand.
bool still(::game::InteractionHand* hand, ::game::Rigidbody* moves) {
    if (!il2::alive(hand) || COOP_MUT("a_still_hand_strikes")) return false;
    if (COOP_MUT("the_stick_counts_as_a_blow")) return il2::alive(moves) && length(moves->get_linearVelocity()) < kStill;
    ::game::VelocityEstimator* measured = hand->velocityEstimator();
    // It counts in the time of the game, and in slow motion the hands are as quick as ever.
    return il2::alive(measured) && length(measured->GetVelocityEstimate()) * timing::speed() < kStill;
}

}  // namespace

bool in_a_still_hand(::game::MeleeWeapon* weapon) {
    // The hand of a guest is on his machine, and he says how fast it moves.
    if (const auto speed = led::speed_of_the_hand(weapon)) return *speed * timing::speed() < kStill && !COOP_MUT("a_still_hand_strikes");
    ::game::Interactable* held = il2::alive(weapon) ? weapon->get_Interactable() : nullptr;
    return il2::alive(held) && still(held->get_MainHoldingHand(), weapon->get_Rigidbody());
}

bool by_a_still_hand(const ::game::BluntHitSummary& blow) {
    ::game::Rigidbody* body = blow.rigidbody.get();
    ::game::MeleeWeapon* weapon = il2::alive(body) ? il2::get_component<::game::MeleeWeapon>(body) : nullptr;
    // Of something that is joined together the part that has struck.
    if (!weapon && il2::alive(blow.collider.get())) weapon = il2::get_component_in_parent<::game::MeleeWeapon>(blow.collider);
    if (weapon) return in_a_still_hand(weapon);
    auto* fist = il2::alive(body) ? il2::get_component<::game::HandCollider>(body) : nullptr;
    if (const auto speed = fist ? led::speed_of_the_hand(fist) : std::nullopt) return *speed * timing::speed() < kStill && !COOP_MUT("a_still_hand_strikes");
    ::game::Player* me = fist ? local::rig() : nullptr;
    return il2::alive(me) && still(me->GetInteractionHand(fist->hand()), body);
}

}  // namespace coop::combat::glue
