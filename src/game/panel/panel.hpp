// The co-op panel in the wrist menu, and the messages in front of the player's hand (docs/MOD.md, 5).
#pragma once

#include <memory>

namespace coop::mod {
class Mod;
class Module;
}  // namespace coop::mod

namespace coop::panel {

/// `mod`: what the panel shows and changes. The last feature in the list, so that it sees what the others have done.
std::unique_ptr<mod::Module> make_module(mod::Mod& mod);

}  // namespace coop::panel
