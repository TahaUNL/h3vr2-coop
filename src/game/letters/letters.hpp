// What people have written, in the texts of the game: names above all. A name can hold every letter of every language, and the font of a text has only
// those of Europe. This gives the game's texts more fonts to look into, each at the moment in which something needs it: those that lie in the game's own
// files, and those that the headset has for its own menus. And it puts what is written from right to left into the order in which it is seen.
//
// Every text of the mod that can hold a name goes through one of these. Names stand in it as letters::alone() or panel::plain() have made them.
#pragma once

#include <string>
#include <string_view>

namespace game {
struct TMP_Text;
}

namespace coop::letters {

/// The highest line of all fonts that are added, with what stands above and below its letters, in parts of the font size.
constexpr float kHighestLine = 3;

/// Draws the letters of it that nobody has seen yet, a few in each frame: until it says that all are there nothing is written. A long name in Chinese takes two
/// or three frames of the headset at once otherwise, and he would feel that. Whoever cannot wait writes at once.
/// `only_ask`: draws none, for whoever has another text that is being drawn in this frame.
bool get_ready(std::string_view words, bool only_ask = false);

/// Writes it. The text looks for each letter in its own font first, so one of the game's own looks as always.
void write(::game::TMP_Text* text, std::string_view words);

/// As much of a name (alone()) as has room in one line, and "…" for the rest: at its own end, which is on the left in Arabic, and between two whole signs. The
/// text itself is asked how wide it is, so it has to be awake.
void write_into(::game::TMP_Text* text, std::string_view name, float room);

/// As write(), for a text that the game itself sets a moment later: these words are to be handed over.
std::string ready(::game::TMP_Text* text, std::string_view words);
/// And where nobody knows which text it will be: one that writes in capitals leaves Armenian as it is.
std::string ready(std::string_view words);
/// The same for a name that is to have room in so many bytes: what is too much of it goes at its own end, with "…" for it.
std::string ready(std::string_view name, size_t bytes);

}  // namespace coop::letters
