// Finding what stands in a scene: once, when everything that makes itself has made itself.
#pragma once

#include "game/world/glue/things.hpp"
#include "game/world/survey.hpp"

namespace game {
struct ItemDef;
}

namespace coop::world::glue {

/// Fuses and coils come by themselves, a few frames after the level is done. All of them are there.
bool everything_has_come();

/// Fills `things` in the same order. `generated`: by the level generator; `hub`: without what the quests of each player
/// bring along.
Survey look_around(Things& things, bool generated, bool hub);

/// The items that sit in the level from the start get their names: fuses, coils, chips. Again when a name has changed.
/// How many got one now.
int name_items(Things& things, const std::vector<Key>& keys);

/// Of an object that the game's item functions have made. Null: they have not.
::game::ItemDef* definition_of(::game::GameObject* root);

/// A door, a level prop, a vending machine or a loot container: made with the game's item functions, but no item.
bool furniture(::game::GameObject* root);

}  // namespace coop::world::glue
