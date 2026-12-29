// The version of the mod for people, and the number that decides whether two players fit together.
#pragma once

#include "base/types.hpp"

namespace coop::mod {

inline constexpr const char* kVersion = "0.3.0";

/// The version of the game that the mod is made for, as the game calls itself. In another one there is no game with others, and alone the mod
/// sleeps.
inline constexpr const char* kGameVersion = "20261115D";
/// The game does not say it.
inline constexpr const char* kNoVersion = "unknown";

/// The messages of the network and of the registry (src/net, src/rep). To be raised with every change after
/// which an older mod would misread them. What the features write is counted in game/schema.hpp.
inline constexpr u32 kWire = 5;

/// Only machines with the same number play together. `content`: of the table of all item definitions; another
/// version of the game has another one.
u64 compat(u64 content);

}  // namespace coop::mod
