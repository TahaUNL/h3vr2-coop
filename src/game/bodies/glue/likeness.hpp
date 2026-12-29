// One of the figures that the game draws of my player itself, as something to be painted.
#pragma once

#include <memory>

#include "game/bodies/port.hpp"

namespace game {
struct PlayerMirrorBody;
}

namespace coop::bodies::glue {

std::unique_ptr<Likeness> likeness_of(::game::PlayerMirrorBody*);

}  // namespace coop::bodies::glue
