// The one clock of the mod: seconds that never run backwards, and not Unity's. It is the clock of the
// guard, so a test that replaces g_guard_clock moves everything.
#pragma once

#include "il2/guard.hpp"

namespace coop::mod {

inline double seconds() { return g_guard_clock(); }

}  // namespace coop::mod
