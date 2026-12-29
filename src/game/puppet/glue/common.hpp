// Small things that all of this folder needs. To be included before anything that brings in the namespace coop::game: the
// game's classes do not get along with it.
#pragma once

#include "gen/Footlong/Singleton_1.hpp"
#include "il2/il2.hpp"

#include <exception>

#include "base/log.hpp"
#include "game/puppet/crowd.hpp"

namespace coop::puppet::glue {

/// Splashes, sounds and blood, and clothes: when they fail again and again they stop, and the figures go on.
extern Feature g_effects, g_clothes;

/// Every puppet of this machine.
extern Crowd g_crowd;

/// A singleton of the game, if it is there. Its own property searches the scene when it is not, and then remembers for good
/// that there is none.
template <class T>
T* standing() {
    T* one = ::game::Singleton_1<T*>::_instance();
    return il2::alive(one) ? one : nullptr;
}

/// For destructors, which must not throw: what fails is written down, and that is all.
template <class F>
void try_to(const char* what, F&& f) noexcept {
    try {
        f();
    } catch (const std::exception& e) {
        COOP_WARN("puppet: %s: %s", what, e.what());
    } catch (...) {
        COOP_WARN("puppet: %s: failed", what);
    }
}

/// While it lives the puppets' own calls into the game pass the guards.
class Allowed {
public:
    Allowed() { depth_++; }
    ~Allowed() { depth_--; }
    Allowed(const Allowed&) = delete;
    Allowed& operator=(const Allowed&) = delete;
    static bool now() { return depth_ > 0; }

private:
    inline static int depth_ = 0;
};

}  // namespace coop::puppet::glue
