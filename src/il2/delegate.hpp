// Delegates made from C++ callables, and subscriptions to C# events and UnityEvents.
//
//     damage_ = il2::listen(pvp, "player hurt", player, &Player::add_OnTakeDamage, &Player::remove_OnTakeDamage,
//                           [this](const DamageSummary& s) { on_hurt(s); });
//
// The callable runs inside the guard of its feature: an error is booked there and the game gets a
// default value.
#pragma once

#include <type_traits>
#include <utility>

#include "il2/collections.hpp"
#include "il2/guard.hpp"

namespace il2 {

/// The game's delegates. Every delegate type T has T::Signature, T::M::ctor and T::M::Invoke.
struct Delegate : Object {
    IL2_CLASS il2_class = class_slot("mscorlib.dll", "System", "Delegate");
    struct F {
        IL2_FIELD invoke_impl = {&Delegate::il2_class, "invoke_impl", "System.IntPtr", 0x18, false};
        IL2_FIELD method_code = {&Delegate::il2_class, "method_code", "System.IntPtr", 0x40, false};
    };
};
struct MulticastDelegate : Delegate {
    IL2_CLASS il2_class = class_slot("mscorlib.dll", "System", "MulticastDelegate");
};

namespace detail {

/// The C++ side of a delegate; its address is the first argument of the native call.
struct Callback {
    Feature* feature = nullptr;
    const char* what = "";
    bool active = true;
    int running = 0;              // calls that have not come back
    GcHandle delegate = nullptr;  // weak: the callback goes when the delegate is collected and no call is running
    virtual ~Callback() = default;
};

/// One call. The game keeps no hold of a delegate while it runs, so it can be collected in the middle of it: when it
/// takes itself out of the event, for example.
struct RunningCall {
    explicit RunningCall(Callback& c) : callback(c) { callback.running++; }
    ~RunningCall() { callback.running--; }
    RunningCall(const RunningCall&) = delete;
    RunningCall& operator=(const RunningCall&) = delete;
    Callback& callback;
};

template <class Signature>
struct Bound;
template <class R, class... A>
struct Bound<R(A...)> : Callback {
    virtual R call(A... args) = 0;

    /// What the game calls. Same shape as a compiled delegate target.
    static R entry(Bound* self, A... args, const MethodInfo*) {
        const RunningCall call(*self);
        if constexpr (std::is_void_v<R>) {
            if (self->active) guard(*self->feature, self->what, [&] { self->call(static_cast<A>(args)...); });
        } else {
            R result{};
            if (self->active) guard(*self->feature, self->what, [&] { result = self->call(static_cast<A>(args)...); });
            return result;
        }
    }
};
template <class Signature, class F>
struct BoundTo;
template <class R, class... A, class F>
struct BoundTo<R(A...), F> final : Bound<R(A...)> {
    explicit BoundTo(F f) : fn(std::move(f)) {}
    R call(A... args) override { return fn(static_cast<A>(args)...); }
    F fn;
};

template <class Signature, class F>
struct Fits : std::false_type {};
template <class R, class... A, class F>
struct Fits<R(A...), F> : std::is_invocable_r<R, F&, A...> {};

/// Creates the delegate object and ties `callback` to it.
Object* create_delegate(const ClassSlot& type, const MethodSlot& ctor, const MethodSlot& invoke, void* entry, Callback* callback);
/// The callback behind one of our delegates; null for others.
Callback* callback_of(Object* delegate);
/// Drops all callbacks of an earlier runtime (init() does this).
void forget_callbacks();

}  // namespace detail

/// A new delegate of type D that calls `fn`. `what` names the work in errors and crash reports; it
/// must stay valid (a literal). The callable lives as long as the delegate object does, and to the end
/// of a call that is running.
template <class D, class F>
D* make_delegate(Feature& feature, const char* what, F&& fn) {
    using Fn = std::decay_t<F>;
    using Signature = typename D::Signature;
    static_assert(detail::Fits<Signature, Fn>::value, "the callable does not fit the parameters of this delegate type (see D::Signature)");
    auto* callback = new detail::BoundTo<Signature, Fn>(std::forward<F>(fn));
    callback->feature = &feature;
    callback->what = what;
    return reinterpret_cast<D*>(detail::create_delegate(*slot_of<D>(), D::M::ctor::slot, D::M::Invoke::slot,
                                                        reinterpret_cast<void*>(&detail::Bound<Signature>::entry), callback));
}

/// Keeps a subscription; its end (or `stop()`) takes the delegate out of the event again.
class [[nodiscard]] Subscription {
public:
    Subscription() = default;
    Subscription(Object* source, Object* delegate, void (*remove)(Object* source, Object* delegate, const void* how), const void* how, size_t how_size);
    Subscription(Subscription&& other) noexcept { *this = std::move(other); }
    Subscription& operator=(Subscription&& other) noexcept;
    ~Subscription() { stop(); }
    void stop();
    /// Holds a delegate that is still wanted; false after stop().
    explicit operator bool() const { return delegate_.get() != nullptr; }

private:
    Handle<Object> source_, delegate_;
    void (*remove_)(Object*, Object*, const void*) = nullptr;
    alignas(void*) unsigned char how_[2 * sizeof(void*)] = {};  // the remove function (a member pointer)
};

/// Subscribes `fn` to an event of `source`: `listen(feature, "what", object, &T::add_X, &T::remove_X, fn)`.
/// Works for a UnityEvent too: `listen(feature, "what", event, &UnityEvent::AddListener, &UnityEvent::RemoveListener, fn)`.
template <class T, class Owner, class D, class F>
Subscription listen(Feature& feature, const char* what, T* source, void (Owner::*add)(D*), void (Owner::*remove)(D*), F&& fn) {
    static_assert(sizeof remove <= 2 * sizeof(void*));
    D* delegate = make_delegate<D>(feature, what, std::forward<F>(fn));
    Owner* owner = source;
    (owner->*add)(delegate);
    return Subscription(
        reinterpret_cast<Object*>(owner), reinterpret_cast<Object*>(delegate),
        [](Object* from, Object* d, const void* how) {
            void (Owner::*fn_)(D*);
            std::memcpy(&fn_, how, sizeof fn_);
            (reinterpret_cast<Owner*>(from)->*fn_)(reinterpret_cast<D*>(d));
        },
        &remove, sizeof remove);
}
/// The same for a static event.
template <class D, class F>
Subscription listen(Feature& feature, const char* what, void (*add)(D*), void (*remove)(D*), F&& fn) {
    D* delegate = make_delegate<D>(feature, what, std::forward<F>(fn));
    add(delegate);
    return Subscription(
        nullptr, reinterpret_cast<Object*>(delegate),
        [](Object*, Object* d, const void* how) {
            void (*fn_)(D*);
            std::memcpy(&fn_, how, sizeof fn_);
            fn_(reinterpret_cast<D*>(d));
        },
        &remove, sizeof remove);
}

// ---- the generic delegate types of the C# library and of Unity

namespace detail {

/// "Action" and 2 become "Action`2".
template <size_t L>
struct ArityName {
    char text[L + 2] = {};
    constexpr ArityName(const char (&base)[L], int arity) {
        for (size_t i = 0; i + 1 < L; i++) text[i] = base[i];
        text[L - 1] = '`';
        text[L] = char('0' + arity);
    }
};
/// The parameters of Invoke as the generic definitions spell them.
inline constexpr const char* kParamsT[] = {"", "T", "T1,T2", "T1,T2,T3", "T1,T2,T3,T4", "T1,T2,T3,T4,T5", "T1,T2,T3,T4,T5,T6",
                                           "T1,T2,T3,T4,T5,T6,T7", "T1,T2,T3,T4,T5,T6,T7,T8"};
inline constexpr const char* kParamsT0[] = {"", "T0", "T0,T1", "T0,T1,T2", "T0,T1,T2,T3"};

template <int N>
struct GenericDelegates {
    static constexpr ArityName action_name{"Action", N};
    static constexpr ArityName func_name{"Func", N};
    static constexpr ArityName unity_name{"UnityAction", N};
    IL2_CLASS action = class_slot("mscorlib.dll", "System", action_name.text);
    IL2_CLASS func = class_slot("mscorlib.dll", "System", func_name.text);
    IL2_CLASS unity_action = class_slot("UnityEngine.CoreModule.dll", "UnityEngine.Events", unity_name.text);
};

/// Splits the last type off: Func<A, B, R> has the signature R(A, B).
template <class Args, class... T>
struct SplitLast;
template <class... A, class R>
struct SplitLast<void(A...), R> {
    using Signature = R(A...);
};
template <class... A, class T, class U, class... Rest>
struct SplitLast<void(A...), T, U, Rest...> : SplitLast<void(A..., T), U, Rest...> {};

inline constexpr const char* kDelegateCtor = "System.Object,System.IntPtr";

/// Raises a delegate: Invoke with the parameters of its signature.
template <class Signature>
struct Raise;
template <class R, class... A>
struct Raise<R(A...)> {
    static R call(const MethodSlot& invoke_slot, const void* self, A... a) {
        void* args[] = {arg(a)..., nullptr};
        if constexpr (std::is_void_v<R>) invoke(invoke_slot, self, args);
        else return invoke_as<R>(invoke_slot, self, args);
    }
};
}  // namespace detail

#define IL2_DELEGATE_MEMBERS(Self, Params, Returns)                                                        \
    struct M {                                                                                             \
        struct ctor {                                                                                      \
            IL2_METHOD slot = {slot_of<Self>(), ".ctor", detail::kDelegateCtor, "System.Void", nullptr, 0}; \
        };                                                                                                 \
        struct Invoke {                                                                                    \
            IL2_METHOD slot = {slot_of<Self>(), "Invoke", Params, Returns, nullptr, kVirtual};             \
        };                                                                                                 \
    }

/// System.Action and System.Action<...>.
template <class... A>
struct Action : MulticastDelegate {
    static_assert(sizeof...(A) <= 8);
    using Signature = void(A...);
    IL2_DELEGATE_MEMBERS(Action, detail::kParamsT[sizeof...(A)], "System.Void");
    void Invoke(A... a) { detail::Raise<Signature>::call(M::Invoke::slot, this, a...); }
};
template <class... A>
struct ClassOf<Action<A...>> {
    IL2_CLASS value = closed_slot(&detail::GenericDelegates<int(sizeof...(A))>::action, slots<A...>);
    static constexpr const ClassSlot* slot() { return &value; }
};
template <>
struct ClassOf<Action<>> {
    IL2_CLASS value = class_slot("mscorlib.dll", "System", "Action");
    static constexpr const ClassSlot* slot() { return &value; }
};

/// UnityEngine.Events.UnityAction and UnityAction<...>.
template <class... A>
struct UnityAction : MulticastDelegate {
    static_assert(sizeof...(A) <= 4);
    using Signature = void(A...);
    IL2_DELEGATE_MEMBERS(UnityAction, detail::kParamsT0[sizeof...(A)], "System.Void");
    void Invoke(A... a) { detail::Raise<Signature>::call(M::Invoke::slot, this, a...); }
};
template <class... A>
struct ClassOf<UnityAction<A...>> {
    IL2_CLASS value = closed_slot(&detail::GenericDelegates<int(sizeof...(A))>::unity_action, slots<A...>);
    static constexpr const ClassSlot* slot() { return &value; }
};
template <>
struct ClassOf<UnityAction<>> {
    IL2_CLASS value = class_slot("UnityEngine.CoreModule.dll", "UnityEngine.Events", "UnityAction");
    static constexpr const ClassSlot* slot() { return &value; }
};

/// System.Func<..., R>: the last type is the result, as in C#.
template <class... T>
struct Func : MulticastDelegate {
    static_assert(sizeof...(T) >= 1 && sizeof...(T) <= 9);
    using Signature = typename detail::SplitLast<void(), T...>::Signature;
    IL2_DELEGATE_MEMBERS(Func, detail::kParamsT[sizeof...(T) - 1], "TResult");
    template <class... A>
    auto Invoke(const A&... a) {
        return detail::Raise<Signature>::call(M::Invoke::slot, this, a...);
    }
};
template <class... T>
struct ClassOf<Func<T...>> {
    IL2_CLASS value = closed_slot(&detail::GenericDelegates<int(sizeof...(T))>::func, slots<T...>);
    static constexpr const ClassSlot* slot() { return &value; }
};

}  // namespace il2
