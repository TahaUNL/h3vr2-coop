// The two halves of this feature, each with a guard of its own: a mistake that comes again and again in one of them switches off this one, and the
// other goes on.
#pragma once

#include "il2/guard.hpp"

namespace coop::map::glue {

struct Part {
    const char* title;
    Feature feature{"map"};  // the same name for both: after a crash the mod looks for the feature by it
    bool told = false;
};

struct Parts {
    Part places{"what the others have explored"};
    Part marks{"the others on the map"};
};

/// Runs `f` in the guard of a part. False: it has failed, or the part is off.
template <class F>
bool run(Part& part, const char* what, F&& f) {
    return guard(part.feature, what, f);
}

}  // namespace coop::map::glue
