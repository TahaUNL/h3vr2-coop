// How large an item is, and how it hangs in a pocket: read once from its prefab, for the handles of what others have and for
// the places of what hangs on them.
#pragma once

#include "game/content.hpp"
#include "game/items/hanging.hpp"
#include "game/items/port.hpp"

namespace coop::items {

struct Size : Measures {
    bool both_hands = false;  // the game lets my player hold it with two
    Port::Strikes strikes = Port::Strikes::No;
};

/// Null: its prefab has to be loaded first. That begins now; ask again. The answer stays valid for ever. Of an item that has no prefab, or
/// one in which nothing is to be seen, it is a small box.
const Size* size_of(content::Index);
/// Nobody asks any more about those that were still being loaded: their prefabs go.
void forget_unread_sizes();

}  // namespace coop::items
