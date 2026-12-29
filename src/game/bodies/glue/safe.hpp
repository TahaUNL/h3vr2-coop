// Small things that everything here needs: what may go wrong, and does not take the rest along.
#pragma once

#include <algorithm>
#include <exception>

#include "base/log.hpp"
#include "gen/Footlong/Singleton_1.hpp"
#include "il2/runtime.hpp"

namespace coop::bodies::glue {

/// For destructors and for the ends of things: what fails is noted, and that is all.
template <class F>
void try_to(const char* what, F&& f) noexcept {
    try {
        f();
    } catch (const std::exception& e) {
        COOP_WARN("bodies: %s: %s", what, e.what());
    } catch (...) {
        COOP_WARN("bodies: %s: an exception of the game", what);
    }
}

/// Something that has failed is tried again after 2, 4, 8 … 64 seconds and not in every frame. When it has worked for a
/// minute it starts anew.
class Pause {
public:
    bool over(double now) const { return now >= again_at_; }
    void failed(double now) {
        tries_ = now > again_at_ + 60 ? 1 : std::min(tries_ + 1, 6);
        again_at_ = now + double(1 << tries_);
    }

private:
    int tries_ = 0;
    double again_at_ = 0;
};

/// A singleton of the game, if it is there. Its own property searches the scene when it is not, and then remembers for
/// good that there is none.
template <class T>
T* standing() {
    T* one = ::game::Singleton_1<T*>::_instance();
    return il2::alive(one) ? one : nullptr;
}

}  // namespace coop::bodies::glue
