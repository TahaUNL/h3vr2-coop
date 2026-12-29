// The text of the game's saved states without the game's converter. That one asks for every class by reflection and makes a
// tree of objects on the way: 16 million instructions for a rifle with everything on it, so a dropped frame each time that
// somebody who shoots is written down. This one needs a fiftieth, and its text is the same, letter for letter.
#pragma once

#include <string>
#include <string_view>

namespace game {
struct CompoundObjectState;
}

namespace coop::items {

/// Asks the runtime once how all the states of items look. Else that is done for each of them when it is needed first.
void learn_texts();

/// Both throw when there is something in it that has no place in here; then the game's own converter has to do it.
void write_text(::game::CompoundObjectState*, std::string& out);
/// Ready for ObjectSerialization::RestoreObjects(). The prefabs of everything in it have to be loaded.
::game::CompoundObjectState* read_text(std::string_view);

}  // namespace coop::items
