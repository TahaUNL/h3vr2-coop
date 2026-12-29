// The registry over a running session: what lives exactly as long as a game.
#pragma once

#include <memory>
#include <span>

#include "mod/mod.hpp"

namespace coop::mod {

/// `listener` and `rules` must live longer than the game.
std::unique_ptr<Game> make_game(net::Session& session, rep::Listener& listener, std::span<const rep::KindRules> rules);

}  // namespace coop::mod
