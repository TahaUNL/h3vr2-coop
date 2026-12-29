// The frames that glow in an open bag: around each of its cells and each of its pockets, at its grips, and the shade behind them. No
// prefab has them: the game makes an object with a mesh and a material of its own for every single one when the bag is opened
// (BoxGridRenderer), sixty and more for a large backpack. A ghost has one mesh for all that have the same paint.
#pragma once

#include <span>
#include <string>
#include <vector>

#include "base/math.hpp"
#include "base/types.hpp"
#include "game/ghost/template.hpp"

namespace coop::ghost {

/// A mesh, as numbers.
struct Sheet {
    std::vector<Vec3> corners, normals;
    std::vector<Vec2> picture, gleam;  // where its picture is on it, and the light that runs over it
    std::vector<i32> triangles;
};

/// One or several boxes side by side, with the numbers of the BoxGridRenderer that makes them.
struct Frame {
    Placed at;                // of its object, relative to the item
    int across = 1, up = 1;   // how many
    Vec3 box, middle;         // of one with the gap to the next, and of all of them
    float gap = 0;
    float edge = 0;           // so wide is its rim, however large it is
    float turn = 0, gleam = 1;  // of the light: degrees, and how much of it fits on one box
    int pocket = -1;          // the cells of this pocket: smaller where something lies in them. -1: no cells
};

/// Where the cells of a pocket are, for what lies in it.
struct Grid {
    std::string name;         // by which the game writes down what is in it
    Placed at;
    int across = 1, up = 1;
    float cell = 0, gap = 0;
};

/// Something lies there: the first cell, counted from the lower left one, and how many it takes.
struct Lies {
    std::string pocket;
    int x = 0, y = 0, across = 1, up = 1;
    friend bool operator==(const Lies&, const Lies&) = default;
};
/// The number of its pocket. -1: there is none of that name, or it does not fit into it.
int pocket_of(const Lies&, std::span<const Grid> pockets);

/// Adds all boxes of a frame to a mesh. `pattern`: that of a box of size 1. `from`: the object that has the mesh, relative to the item.
void draw(Sheet& to, const Sheet& pattern, const Frame&, std::span<const Grid> pockets, std::span<const Lies>, const Pose& from);

/// What the game draws around something that lies in this pocket, `like` that one.
Frame around(const Lies&, const Grid& pocket, const Frame& like);

}  // namespace coop::ghost
