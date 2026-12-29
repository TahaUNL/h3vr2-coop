// The mirror of the hub shows what the game leaves out there: what a player has in his hands and what hangs on him, of my own player and of every
// friend whose image is seen in it (docs/BODIES.md, section 4). It needs nothing of the other features but where things are, and goes alone when it fails.
#pragma once

#include <memory>

namespace coop::mod {
class Module;
}

namespace coop::mirror {

/// Comes after the items and the bodies: it shows where they have put everything in this frame.
std::unique_ptr<mod::Module> make_module();

}  // namespace coop::mirror
