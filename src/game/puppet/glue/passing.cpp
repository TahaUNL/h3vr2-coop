#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "il2/fast.hpp"

#include "game/puppet/puppet.hpp"

namespace coop::puppet {

namespace {

constexpr i32 kPlayers = 1 << kLayerOfPlayers;
/// Who has a reason is written down at the shape itself, in the bits of the two layers that meet no other layer anyway (11 and 14: bodies/bodies.hpp). So it goes with the shape, and nobody has
/// to remember it.
constexpr i32 kReasons[] = {1 << 11, 1 << 14};
constexpr i32 kAnyReason = kReasons[0] | kReasons[1];

}  // namespace

void let_players_pass(::game::Collider* shape, Passes why, bool pass) {
    const i32 was = il2::fast::excluded_layers(shape), mine = COOP_MUT("one_reason_for_all") ? kAnyReason : kReasons[size_t(why)];
    i32 now = pass ? was | mine : was & ~mine;
    now = now & kAnyReason ? now | kPlayers : now & ~kPlayers;
    // The engine looks for everything that touches it once more, also when nothing is different.
    if (now != was) il2::fast::set_excluded_layers(shape, now);
}

}  // namespace coop::puppet
