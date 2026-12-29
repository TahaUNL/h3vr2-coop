// What a player reads about the leaderboards: before he goes in that a score will not count, and afterwards that it was not sent
// (docs/MOD.md, 9). Whether it is sent is not decided here, but in mod/score_gate.hpp: without this feature the words are missing, and
// nothing else.
#pragma once

#include <memory>

namespace coop::mod {
class Mod;
class Module;
}  // namespace coop::mod

namespace coop::scores {

/// `mod`: who knows what counts.
std::unique_ptr<mod::Module> make_module(mod::Mod& mod);

}  // namespace coop::scores
