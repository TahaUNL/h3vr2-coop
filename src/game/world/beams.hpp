// Beams that slide along a wall and back. The game moves them by chance, on every machine others; while others are connected each of
// them belongs to a place that the clock of the host says. Nothing is sent for that, and who comes later finds them where they are.
#pragma once

#include "base/types.hpp"

namespace coop::world {

/// The place of a beam at this moment, from 0 to 1 along its way: there and back at an even speed (ways per second). `row`: the
/// emitter's number, the same on every machine; `beam`: which one of its row.
float beam_at(u64 row, int beam, float speed, double host_time);

/// Its place after this frame, in which the game moves it by `way`. In slow motion that is less than the clock says: then it falls
/// behind, on all machines alike, and makes for its place again. It is never much faster than the game has it, and does not jump.
float slide(float from, float to, float way);

}  // namespace coop::world
