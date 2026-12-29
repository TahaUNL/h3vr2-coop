// The engine has a shaper for texts in every script (HarfBuzz), and beside it ICU, which asks for its data file before it lets anybody in: where a line may be
// broken. The game has no such file, because it never asks the shaper. This is one, as small as it can be: it says that nothing is ever broken. That is all
// that a name needs; what the shaper has to know about letters, scripts and directions is in the engine itself.
#pragma once

#include <vector>

#include "base/types.hpp"

namespace coop::letters {

/// A file of "common data" in ICU's format.
std::vector<u8> text_data();

}  // namespace coop::letters
