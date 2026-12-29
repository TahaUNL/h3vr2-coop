// The speed of the world. It is one for all players: slow motion starts and ends everywhere, whoever caused it,
// and a menu or a headset that is taken off does not stop it (docs/SCENES.md, 6).
#pragma once

namespace coop::timing {

/// 1: normal. What the game multiplies its time with at the moment. Never 0 while others are connected.
float speed();

/// A slow motion runs, for everybody.
bool slowed();

}  // namespace coop::timing
