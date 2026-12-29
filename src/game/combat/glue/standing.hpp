#pragma once

#include "gen/Footlong/Singleton_1.hpp"
#include "il2/runtime.hpp"

namespace coop::combat::glue {

/// A singleton of the game, if it is there. Its own property searches the scene when it is not, and then remembers for good
/// that there is none.
template <class T>
T* standing() {
    T* one = ::game::Singleton_1<T*>::_instance();
    return il2::alive(one) ? one : nullptr;
}

}  // namespace coop::combat::glue
