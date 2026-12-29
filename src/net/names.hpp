// Text that comes from other people.
#pragma once

#include <string>
#include <string_view>

#include "base/letters.hpp"

namespace coop::net {

inline constexpr int kMaxNameCharacters = 32;

/// A name that can be shown: valid UTF-8 without control characters, orders for the direction of writing, and characters that
/// nobody sees, but for joiners between letters that look different with them and for what makes a black flag that of England; a slash for a backslash, which is a command to the
/// game's texts; blanks in one piece and none at the ends; at most four marks above or below one letter; at most kMaxNameCharacters,
/// and the last sign is whole. `otherwise` if nothing is left.
std::string clean_name(std::string_view name, std::string_view otherwise = "Player");

/// Two names that differ only in capitals, in any script (letters::small).
bool same_letters(std::string_view a, std::string_view b);

/// Printable ASCII without a backslash, at most `max` characters.
std::string clean_version(std::string_view version, size_t max);

/// A name for a sentence that has to be read as a whole: at most as wide as 16 letters, and "…" for the rest. For people only (letters::alone).
std::string short_name(std::string_view name, letters::Shapes shapes = letters::Shapes::Unsaid);
inline std::string short_name(const letters::Name& name) { return short_name(name.text, name.shapes); }

}  // namespace coop::net
