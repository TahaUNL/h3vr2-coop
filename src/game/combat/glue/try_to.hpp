#pragma once

#include <exception>

#include "base/log.hpp"

namespace coop::combat::glue {

/// For destructors, which must not throw, and for what is not worth an error: what fails is noted, and that is all.
template <class F>
void try_to(const char* what, F&& f) noexcept {
    try {
        f();
    } catch (const std::exception& e) {
        COOP_WARN("combat: %s: %s", what, e.what());
    }
}

}  // namespace coop::combat::glue
