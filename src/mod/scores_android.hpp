// The game's side of the leaderboards (score_gate.hpp): the one place through which every score leaves the game, and what
// has to be known about a scene and a day. It asks the game itself, for every feature can be switched off.
#pragma once

namespace coop::mod {

struct Outside;

void link_scores(Outside& outside);

}  // namespace coop::mod
