// Calling a method's machine code directly, with its C signature: `il2::direct<Sosig::M::get_Dead>(sosig)`.
//
// Three to five times faster than a normal call and without garbage for values. Only for code that is
// hot and cannot throw: none of the checks are made, a virtual method is not dispatched, and an
// exception of the game would run through our frames up to the guard of the feature. Find out
// first what the method does.
#pragma once

#include "il2/bind.hpp"

namespace il2 {

namespace detail {
template <class Signature>
struct NativeFn;
template <class R, class... P>
struct NativeFn<R(P...)> {
    using Fn = R (*)(P..., const MethodInfo*);
    static R call(const MethodInfo* method, P... p) { return reinterpret_cast<Fn>(method->code)(static_cast<P>(p)..., method); }
};
/// First direct call of a method: resolves it and runs the static constructor of its class, which
/// otherwise the caller's compiled code or runtime_invoke would do.
void prepare_direct(const MethodSlot& slot);
}  // namespace detail

/// The C function type of a method: `il2::FnOf<Sosig::M::get_Dead>`.
template <class M>
using FnOf = typename detail::NativeFn<typename M::Signature>::Fn;

template <class M, class... A>
decltype(auto) direct(A&&... args) {
    static_assert(M::hookable != Hookable::NoCode, "an abstract or interface method has no code");
    if (!M::slot.direct_ready) [[unlikely]] detail::prepare_direct(M::slot);
    return detail::NativeFn<typename M::Signature>::call(M::slot.method, static_cast<A&&>(args)...);
}

}  // namespace il2
