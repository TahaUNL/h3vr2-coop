// The features of the mod.
#pragma once

namespace coop::mod {

class Mod;
struct Outside;

/// What the mod asks its features.
void link_features(Outside& outside);
/// In the order in which everything is told to them (docs/MOD.md, 3); "network" is there already.
void add_features(Mod& mod);

}  // namespace coop::mod
