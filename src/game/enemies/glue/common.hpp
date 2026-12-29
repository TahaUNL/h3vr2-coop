// Small things that all files of this folder need.
#pragma once

#include <exception>

#include "base/log.hpp"
#include "gen/Footlong/BoolTimer.layout.hpp"
#include "gen/Footlong/Singleton_1.hpp"
#include "il2/fast.hpp"
#include "il2/guard.hpp"
#include "il2/il2.hpp"

namespace coop::enemies::glue {

/// StatusEffect.Magnitude of Muscle Meat: so much more weighs what one holds with it, and one throws with the root of that.
constexpr float kMuscleMeat = 3;

/// A manager of the game, if it is there. Its own property searches the scene when it is not, and then remembers for
/// good that there is none.
template <class T>
T* standing() {
    T* one = ::game::Singleton_1<T*>::_instance();
    return il2::alive(one) ? one : nullptr;
}

/// BoolTimer.op_Implicit
inline bool runs(const ::game::BoolTimer& timer) { return (timer.unscaledtime ? il2::fast::unscaled_time() : il2::fast::time()) < timer.resetTime; }

/// What an item is besides (a firearm, clothes for a sosig). Null: it is not. ItemDef.GetProperty throws then.
template <class Property, class Definition>
Property* property_of(Definition* item) {
    Property* found = nullptr;
    return il2::alive(item) && item->TryGetProperty(found) && il2::alive(found) ? found : nullptr;
}

/// The guard around one of many things: one enemy, one turret. It is never switched off; whoever fails is left alone for a
/// while by those who use it, longer every time.
struct Patient : Feature {
    Patient() : Feature{"enemies"} { trip_seconds = 0; }  // the same name: after a crash the mod looks for the feature by it
};

/// For destructors, which must not throw: what fails is noted, and that is all.
template <class F>
void try_to(const char* what, F&& f) noexcept {
    try {
        f();
    } catch (const std::exception& e) {
        COOP_WARN("enemies: %s: %s", what, e.what());
    }
}

}  // namespace coop::enemies::glue
