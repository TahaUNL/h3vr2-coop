// The hooks of a run: panel, exits, results, what the generator asks, score and saves. Without a session every answer
// is yes.
#pragma once

namespace coop {
struct Feature;
}

namespace coop::run::glue {

void install_hooks(Feature& feature);

}  // namespace coop::run::glue
