// The engine's own shaper (HarfBuzz): which signs of a font a word is made of, in any script, and where each of them stands. The engine has it for another kind
// of texts, which this game never uses; the game's texts put one letter behind the other. Only its answer is taken, and nothing is drawn with it.
#pragma once

#include <optional>
#include <string_view>
#include <vector>

#include "base/types.hpp"

namespace game {
struct TMP_FontAsset;
}

namespace coop::letters {

struct FontFile;

/// A word from left to right as it is seen, whatever its script. In points of the size in which its font is drawn.
struct Shaped {
    struct Sign {
        u32 number;        // of its picture in the font
        float left, high;  // where what is painted of it begins, and how far above the line it ends
    };
    std::vector<Sign> signs;
    float width = 0;
};

/// A font as the shaper wants it, for good: the one that is drawn as `drawn`, of this file if it is none of the game's own.
void* open_for_shaping(::game::TMP_FontAsset* drawn, const FontFile& file);

/// `word`: letters of one script that this font has all. None: the shaper cannot do it.
std::optional<Shaped> shape(void* font, float size, std::u32string_view word);

}  // namespace coop::letters
