// The game's side of the mod: its runtime, the places in a frame from which it calls the mod, and the object
// that tells one scene from the next. Everything here belongs on the game's main thread.
#pragma once

#include <string>

#include "base/types.hpp"

namespace coop::mod {

class Mod;

namespace game_side {

/// The linker's number for a library in this process, another one for every change of its code: "libil2cpp.so",
/// or null for the mod's own. Calls nothing in it, so it works before anything of the game has been touched.
std::string build_id(const char* library);

/// Finds the game's runtime and looks up everything that the mod uses. The log says what this game lacks; a
/// feature that needs it fails by itself. False: the mod can do nothing at all here.
bool connect();

/// "20261115D"; "unknown" when the game does not say it.
std::string version();

/// For SceneWatch::look(): another number for every Player.I that lives, 0 for none. Reads two fields.
u64 player();

/// Which of the game's three profiles is played, or was the last time; the start screen lets him choose. Reads one field.
int profile();

/// From now on the mod gets its frames. For good: it lives as long as the process.
void begin_frames(Mod& mod);

}  // namespace game_side
}  // namespace coop::mod
