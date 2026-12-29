// How often each enemy and drone is sent. Near ones and those who fight often, far ones seldom, and all
// together never more than a fixed number per tick: when many are near, the farthest of them get less.
#pragma once

#include <span>

#include "game/enemies/posture.hpp"

namespace coop::enemies {

/// Samples per network tick for everybody together: about 26 KB per second and client for enemies (36 bytes
/// each with the entry around it) and 6 KB for drones.
inline constexpr float kEnemyBudget = 20, kDroneBudget = 8;

/// Something that moves.
struct Mover {
    float distance = 0;  // metres to the nearest player who gets it
    bool busy = false;   // fights, falls, is thrown about
    Pace pace = Pace::Slow;  // out
};

/// By distance alone: up to 15 m fast, up to 40 m medium, then slow; one step better for who is busy.
Pace wanted(float distance, bool busy);
/// Gives everybody the wanted pace, or less for the least important when it is too much together. Changes the
/// order of the list.
void share_out(std::span<Mover*>, float budget);

/// Weight in the stream budget of the network for one receiver: what is near him first.
float priority(float distance, bool busy);

}  // namespace coop::enemies
