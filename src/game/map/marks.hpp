// The others on the map that my player holds: the same figure as the game's mark for himself, each in a colour of his own. Who is seen and how, and
// where his figure stands, without the game: docs/MAP.md.
#pragma once

#include <array>
#include <span>

#include "base/math.hpp"
#include "game/bodies/bodies.hpp"
#include "rep/types.hpp"

namespace coop::map {

/// How a player is to be seen on every map.
struct Mark {
    bool there = false;
    bool lies = false;  // he is dead
    Color light;
    Vec3 feet;          // world
    float yaw = 0;      // radians
};
/// By their numbers in the session; that of my own player is never there.
using Marks = std::array<Mark, size_t(rep::kMaxPeers)>;
Marks marks_of(std::span<const bodies::RemotePlayer> others);

/// A map as the game has just drawn it. Its axes are those of the world, however it is held.
struct Drawn {
    Vec3 origin;     // world: where the point 0, 0, 0 of the level is seen
    Vec3 shifted;    // so far from the middle of the window
    float zoom = 0;  // metres for one cell
    Vec3 half;       // of the window
    float fade = 0;  // so far outside of it the light ends
    float cell = 1;  // metres of the level in one cell
    float size = 0;  // of my own mark: cells for each of its metres

    Vec3 middle() const { return origin - shifted; }
};

/// The figure of a mark in its own space: the box around it. It stands on its origin.
struct Figure {
    Vec3 middle, half;
};

struct Stand {
    Pose at;            // in cells, from the origin of the map
    float size = 0;
    bool seen = false;  // something of it is where there is still light
};
Stand stand_of(const Mark&, const Drawn&, const Figure&);

}  // namespace coop::map
