// Where everything on the panel stands. Made from a View, in plain numbers, so that a test can measure every
// page and the view only has to put its objects there. The game's layout groups are not needed for it.
#pragma once

#include <string>
#include <vector>

#include "game/panel/view_model.hpp"

namespace coop::panel {

/// From the upper left corner of the panel, y goes down.
struct Box {
    float x = 0, y = 0, width = 0, height = 0;
    friend bool operator==(const Box&, const Box&) = default;
};

struct Piece {
    enum class Kind : u8 {
        Shade,        // the dark ground behind a list
        Line,         // between two rows
        Text,         // from the left edge of its box, in the middle of its height
        Button,       // the label is in the middle
        SmallButton,  // the same, in a row
    };
    static constexpr int kKinds = 5;

    Kind kind = Kind::Text;
    Box box;
    std::string text;  // as TextMeshPro takes it: what is weaker stands behind a command
    float font = 0;
    Command command;   // of a button
    friend bool operator==(const Piece&, const Piece&) = default;
};

struct Layout {
    float height = 0;  // of the whole panel
    std::vector<Piece> pieces;
};
/// No piece covers another one, except for the ground of a list, which comes first.
Layout lay_out(const View& view);

}  // namespace coop::panel
