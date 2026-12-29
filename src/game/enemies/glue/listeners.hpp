// Who hears of what in the game: the objects behind its events. Some of its rules hang on nothing else.
#pragma once

#include "il2/il2.hpp"

namespace game {
struct SosigBody;
struct SosigWearable;
}  // namespace game

namespace coop::enemies::glue {

/// Whether this object is among those who hear of an event of the game. Null: nobody does.
bool hears(const void* listener, const il2::MulticastDelegate* event);

/// A player can take this off him, now: the game lets players have it, and the body that his hand closes around tells it to the piece. When one piece has come off
/// a head the rest of it is another body, and nobody has told that one (SosigWearable.HardAttach.Attach): of a helmet and glasses one gets one of the two.
bool comes_off(::game::SosigWearable*);

/// The store whose merchant he is hears of his death from the body that stood there first (Store.Start). Now this one stands there.
void same_store_for(::game::SosigBody* now, ::game::SosigBody* before);

}  // namespace coop::enemies::glue
