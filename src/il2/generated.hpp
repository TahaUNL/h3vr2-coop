// Included by every generated header: the types that generated code mentions, and shorthands for its
// descriptors.
#pragma once

#include <cstring>
#include <limits>

#include "base/math.hpp"
#include "il2/collections.hpp"
#include "il2/delegate.hpp"

/// True where compiled code never meets the game: with MSVC.
#if defined(_MSC_VER) && !defined(__clang__)
#define IL2_NOT_THE_GAME true
#else
#define IL2_NOT_THE_GAME false
#endif

/// One method: `game::Player::M::Die`. After the name of the class slot: C# name, parameter types,
/// return type, structs passed by value, flags, whether it can be hooked, and the C signature.
#define IL2_DESCRIBE(Name, Owner, CsName, Params, Returns, Values, Flags, Hooking, ...)       \
    Name {                                                                                    \
        using Signature = __VA_ARGS__;                                                        \
        IL2_METHOD slot = {Owner, CsName, Params, Returns, Values, Flags};                    \
        static constexpr ::il2::Hookable hookable = ::il2::Hookable::Hooking;                 \
    }

/// The same for a generic method, with its type arguments behind the flags.
#define IL2_DESCRIBE_GENERIC(Name, Owner, CsName, Params, Returns, Values, Flags, Generics, Hooking, ...) \
    Name {                                                                                                \
        using Signature = __VA_ARGS__;                                                                    \
        IL2_METHOD slot = {Owner, CsName, Params, Returns, Values, Flags, Generics};                      \
        static constexpr ::il2::Hookable hookable = ::il2::Hookable::Hooking;                             \
    }

namespace game {
/// Flag enums can be combined as in C#.
template <class E>
    requires std::is_enum_v<E>
constexpr E operator|(E a, E b) {
    return static_cast<E>(static_cast<std::underlying_type_t<E>>(a) | static_cast<std::underlying_type_t<E>>(b));
}
template <class E>
    requires std::is_enum_v<E>
constexpr E operator&(E a, E b) {
    return static_cast<E>(static_cast<std::underlying_type_t<E>>(a) & static_cast<std::underlying_type_t<E>>(b));
}
template <class E>
    requires std::is_enum_v<E>
constexpr E operator~(E a) {
    return static_cast<E>(~static_cast<std::underlying_type_t<E>>(a));
}
/// Is any of these flags set?
template <class E>
    requires std::is_enum_v<E>
constexpr bool has(E value, E flags) {
    return (value & flags) != E{};
}
}  // namespace game
