// Deliberately broken variants, to prove that a test notices:
//   if (COOP_MUT("no_dedupe")) { broken } else { right }
// In the mod COOP_MUT is the constant false. In a test build (COOP_RUNTIME_MUT defined) the
// environment variable COOP_MUT names the one variant that is active in that run.
#pragma once

#if defined(COOP_RUNTIME_MUT)
#include <cstdlib>
#include <cstring>

namespace coop {
inline bool mutation_active(const char* name) {
    static const char* const chosen = std::getenv("COOP_MUT");
    return chosen && std::strcmp(chosen, name) == 0;
}
}  // namespace coop
#define COOP_MUT(name) (::coop::mutation_active(name))
#else
#define COOP_MUT(name) false
#endif
