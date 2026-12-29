// The stores of the hub, for the other features: which of them sell the host's goods to everybody (docs/WORLD.md, 7).
//
// A store has a number that is the same on every machine. The goods themselves are items (game/items), and say of which store
// they are for as long as nobody has paid for them.
#pragma once

#include <memory>

#include "base/math.hpp"
#include "rep/types.hpp"

namespace game {
struct GameObject;
struct Store;
}
namespace coop::mod {
class Module;
}

namespace coop::stores {

/// The highest number that a store can have.
inline constexpr int kMost = 8;

/// 1 to kMost: its place among the stores of this scene, also those that are switched off. 0: it is none of them.
int number(::game::Store*);
/// Null: there is none with this number.
::game::Store* store(int number);

/// It sells the goods of the host to everybody, and stands open here. False without a session, and for the store of a merchant whom my player
/// has not found.
bool common(int number);

/// The game has switched this one off here, because my player has not found its merchant. Others can stand in it, and what is heard from there is none of his business. Also when
/// this feature is switched off.
bool shut(int number);
/// Inside of such a one.
bool shut_at(Vec3);

/// Host: so near to this place stands the merchant of one of them whom this guest has not found (scene::has_not_found): he sees neither him nor his store.
bool unknown_merchant_near(rep::PeerId guest, Vec3 at, float within);

/// What my player would pay there for something that costs so much without his discount.
int price_here(int number, int price);

/// From the items: this box of a common store, for which nobody has paid, is my player's from now on. `by_itself`: he has done nothing for that, and it can still be falling out of the hand
/// of a friend who is gone. The counter does not read it before he has brought it.
void comes_to_me(::game::GameObject* box, bool by_itself);

std::unique_ptr<mod::Module> make_module();

}  // namespace coop::stores
