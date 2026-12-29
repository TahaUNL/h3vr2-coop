// The game's own short messages at the player's left hand ("+200xp"). It shows them one after the other from a
// queue of its own, which takes a text without anything else; so ours and those of the game never cover each
// other.
#pragma once

#include "game/panel/toasts.hpp"

namespace coop::panel {

/// Nothing is shown and nothing waits in this scene: a message that is given now is seen at once.
bool messages_are_free();
void give_message(const Toasts::Toast& toast);

}  // namespace coop::panel
