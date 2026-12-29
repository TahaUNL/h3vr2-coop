// What the others have explored of a level is open on my map too, and they are seen on it, each in his colour (docs/MAP.md). The colours of the players are in
// colours.hpp.
#pragma once

#include <memory>
#include <vector>

#include "base/types.hpp"

namespace coop::mod {
class Module;
}

namespace coop::map {

/// Comes after the bodies, whose places the marks need.
std::unique_ptr<mod::Module> make_module();

/// Host, when a level ends and before the next world opens: what is open in it for all. It goes into the description of that world (scene/world_info.hpp),
/// for whoever comes to the end of the level later than he. Also from hooks. Empty: nobody keeps it.
std::vector<u8> explored();

}  // namespace coop::map
