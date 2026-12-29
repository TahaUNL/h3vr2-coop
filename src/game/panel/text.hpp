// Texts that fit: how wide something is in the font of the wrist menu, and what to do when it is too wide.
#pragma once

#include <string>
#include <string_view>

#include "base/letters.hpp"

namespace coop::panel {

/// In the units of `size`. A little more than it really is, never less.
float width(std::string_view text, float size);
/// Words of many scripts are as wide as the shaper makes them (letters::each_part). Who knows that says so: in parts of the font size, or negative when he does not
/// know it either. Without him they are taken for as wide as their widest letters.
void ask_how_wide_words_are(float (*knows)(std::u32string_view word));

// What is cut is cut between two signs of the eye, never between a letter and its mark (letters::first_sign).
/// The text, or its beginning with "…" when it is wider than `room`.
std::string fit(std::string_view text, float room, float size);
/// The text, or "…" and its end.
std::string fit_end(std::string_view text, float room, float size);

/// Breaks at blanks into at most `lines` lines; what does not fit into the last one is cut.
std::string wrap(std::string_view text, float room, float size, int lines);

int lines_of(std::string_view text);

int characters_of(std::string_view text);
/// Takes the last sign away, as a whole, whatever it is (letters::last_sign): an accent goes with its letter, and a flag is one.
void drop_last(std::string& text);

/// The game's texts take "<…>" for commands, and a name from right to left would draw what stands around it along (letters::alone). For everything that comes
/// from other people. It can stand in it already as letters::alone() has made it: then it stays as it is said there.
std::string plain(std::string_view text, letters::Shapes shapes = letters::Shapes::Unsaid);

}  // namespace coop::panel
