// Where the game asks the core whether it may, and tells it what happens. Without a session every answer is yes.
#pragma once

namespace coop {
struct Feature;
}

namespace coop::scene::glue {

/// Going, arriving and the time, once. Those of a run are in run/glue/hooks.hpp.
void install_hooks(Feature& feature);

}  // namespace coop::scene::glue
