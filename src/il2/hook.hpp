// Code of ours around a method of the game. Any number of features can attach to the same method.
//
//     using Die = il2::Hook<game::Player::M::Die>;
//     Die::before(pvp, [](game::Player* self, game::DamageSummary& damage, il2::Flow<void>& flow) {
//         if (ghost(self)) flow.skip();                       // the game's method does not run
//     });
//     Die::after(bodies, [](game::Player* self, game::DamageSummary& damage, bool ran) { ... });
//
// The callbacks get `this` (not for static methods) and the arguments as references, and at the end
//   before:  Flow<R>& flow             may be left out
//   after:   R& result, bool ran       `result` only when the method returns something. `ran` is false
//                                      when a `before` skipped the original; it, or both, may be left out
// A `before` may change the arguments, an `after` the result and what lies behind `ref` and `out`. There
// an object is an il2::Ref<T>&: it can be a field, and writing it has to tell the garbage collector.
// Order: First, Normal, Last, and registration order within these.
//
// Each callback runs in the guard of its feature. When it throws, its changes are undone, and the
// original and the other callbacks run as if it did not exist. An exception that the game's method
// throws passes through to its caller; then no `after` runs.
#pragma once

#include <optional>
#include <tuple>
#include <type_traits>
#include <utility>

#include "il2/bind.hpp"
#include "il2/guard.hpp"

namespace il2 {

enum class Order : u8 { First, Normal, Last };

/// Lets a `before` callback decide about the original.
template <class R>
class Flow {
public:
    /// The original does not run; its caller gets `result` (callbacks that follow may still change it).
    void skip(R result) { result_ = std::move(result); }
    bool skipped() const { return result_.has_value(); }
    R& result() { return *result_; }

private:
    std::optional<R> result_;
};
template <>
class Flow<void> {
public:
    void skip() { skipped_ = true; }
    bool skipped() const { return skipped_; }

private:
    bool skipped_ = false;
};

namespace detail {

struct HookState;

struct HookEntry {
    Feature* feature = nullptr;
    HookState* hook = nullptr;
    std::string what;  // "before Footlong.Player.Die(DamageSummary)"
    Order order = Order::Normal;
    bool on = true;
    bool wanted() const { return on && feature->on(); }
    virtual ~HookEntry() = default;
};

/// One per hooked method. Entries are switched, never removed.
struct HookState {
    static constexpr int kMost = 16;
    struct List {
        int count = 0;
        HookEntry* entries[kMost] = {};
    };

    void* original = nullptr;  // runs the game's own code; null until installed
    const MethodSlot* slot = nullptr;
    int active = 0;            // entries that are switched on; 0: the game's code runs directly
    List before, after;
};

/// Checks the method and installs the detour, once. Throws Error.
void install(HookState& hook, const MethodSlot& slot, void* detour);
/// Puts an entry in its place in the list and switches it on. Owns the entry from here on.
void add(HookState& hook, bool before, HookEntry* entry, Feature& feature, Order order);
/// Calls the game's own code of a hooked method; a managed exception becomes an Error.
Object* invoke_original(const HookState& hook, const void* self, void* const* args);

/// Undoes what a failed callback did to the arguments.
template <class P>
struct Saved {
    using T = std::remove_cvref_t<P>;
    static constexpr bool kKeep = !std::is_const_v<std::remove_reference_t<P>>;
    std::conditional_t<kKeep, T, char> copy;
    explicit Saved(const T& now) : copy(take(now)) {}
    static decltype(auto) take(const T& now) {
        if constexpr (kKeep) return (now);
        else return char(0);
    }
    void restore(T& now) const {
        if constexpr (kKeep) now = copy;
    }
};

template <class M, class Signature>
struct HookOf;

template <class M, class R, class... P>
struct HookOf<M, R(P...)> {
    static_assert(!std::is_reference_v<R>, "a method that returns `ref T` cannot be hooked");
    using Fn = R (*)(P..., const MethodInfo*);
    using Original = R(P...);
    using Result = std::conditional_t<std::is_void_v<R>, char, R>;
    static inline constinit HookState state{};

    struct Before : HookEntry {
        virtual void run(P&... p, Flow<R>& flow) = 0;
    };
    struct After : HookEntry {
        virtual void run(P&... p, Result& result, bool ran) = 0;
    };

    /// Replaces the game's function.
    static R detour(P... p, const MethodInfo* method) {
        if (state.active == 0) [[likely]] return reinterpret_cast<Fn>(state.original)(static_cast<P>(p)..., method);
        return dispatch(p..., method);
    }

    // Nothing in here catches: an exception from the original runs through this frame.
#if defined(__clang__)
    [[clang::noinline]]
#endif
    static R dispatch(P&... p, const MethodInfo* method) {
        Flow<R> flow;
        const HookState::List list = state.before;  // a copy: a callback may register another one
        for (int i = 0; i < list.count; i++) {
            auto* entry = static_cast<Before*>(list.entries[i]);
            if (!entry->wanted()) continue;
            const std::tuple<Saved<P>...> saved(p...);
            Flow<R> theirs = flow;
            if (guard(*entry->feature, entry->what.c_str(), [&] { entry->run(p..., theirs); })) flow = theirs;
            else if (!COOP_MUT("failed_changes_stay")) restore(saved, p...);
        }
        const bool ran = !flow.skipped() || COOP_MUT("skip_ignored");
        if constexpr (std::is_void_v<R>) {
            if (ran) reinterpret_cast<Fn>(state.original)(static_cast<P>(p)..., method);
            Result nothing{};
            finish(p..., nothing, ran);
        } else {
            R result = ran ? reinterpret_cast<Fn>(state.original)(static_cast<P>(p)..., method) : flow.result();
            finish(p..., result, ran);
            return result;
        }
    }

    static void finish(P&... p, Result& result, bool ran) {
        const HookState::List list = state.after;
        for (int i = 0; i < list.count; i++) {
            auto* entry = static_cast<After*>(list.entries[i]);
            if (!entry->wanted()) continue;
            const std::tuple<Saved<P>...> saved(p...);
            const Result before = result;
            if (guard(*entry->feature, entry->what.c_str(), [&] { entry->run(p..., result, ran); })) continue;
            if (!COOP_MUT("failed_result_stays")) result = before;
            if (!COOP_MUT("failed_after_changes_stay")) restore(saved, p...);
        }
    }

    static void restore(const std::tuple<Saved<P>...>& saved, P&... p) {
        std::apply([&](const Saved<P>&... s) { (s.restore(const_cast<std::remove_cvref_t<P>&>(p)), ...); }, saved);
    }

    template <class F>
    struct BeforeFn final : Before {
        explicit BeforeFn(F f) : fn(std::move(f)) {}
        void run(P&... p, Flow<R>& flow) override {
            if constexpr (std::is_invocable_v<F&, P&..., Flow<R>&>) fn(p..., flow);
            else fn(p...);
        }
        F fn;
    };
    template <class F>
    struct AfterFn final : After {
        explicit AfterFn(F f) : fn(std::move(f)) {}
        void run(P&... p, [[maybe_unused]] Result& result, [[maybe_unused]] bool ran) override {
            if constexpr (std::is_void_v<R>) {
                if constexpr (std::is_invocable_v<F&, P&..., bool>) fn(p..., ran);
                else fn(p...);
            } else {
                if constexpr (std::is_invocable_v<F&, P&..., R&, bool>) fn(p..., result, ran);
                else if constexpr (std::is_invocable_v<F&, P&..., R&>) fn(p..., result);
                else fn(p...);
            }
        }
        F fn;
    };

    template <class F>
    static constexpr bool fits_before = std::is_invocable_v<F&, P&..., Flow<R>&> || std::is_invocable_v<F&, P&...>;
    template <class F>
    static constexpr bool fits_after = std::is_invocable_v<F&, P&...> || std::is_invocable_v<F&, P&..., bool> ||
                                       std::is_invocable_v<F&, P&..., Result&> || std::is_invocable_v<F&, P&..., Result&, bool>;
    /// Becomes a bool and nothing else; becomes nothing at all.
    struct OnlyBool {
        template <class T>
            requires std::same_as<T, bool>
        operator T() const;
    };
    struct Nothing {};
    /// Does the callable expect `ran` where it would get the result? Numbers and pointers become a bool without a word.
    template <class F>
    static constexpr bool ran_without_result = !std::is_void_v<R> && std::is_invocable_v<F&, P&..., OnlyBool&> && !std::is_invocable_v<F&, P&..., Nothing&>;

    static void install() {
        static_assert(M::hookable != Hookable::TooShort, "this method's code is too short to be hooked; hook its callers or what it calls");
        static_assert(M::hookable != Hookable::Shared, "this method shares its code with other methods; a hook would catch them all");
        static_assert(M::hookable != Hookable::BadStart, "the first instructions of this method cannot be moved; hook its callers or what it calls");
        static_assert(M::hookable != Hookable::Generic, "methods of generic classes share their code between types and cannot be hooked");
        static_assert(M::hookable != Hookable::NoCode, "an abstract or interface method has no code; hook the implementations");
        detail::install(state, M::slot, reinterpret_cast<void*>(&detour));
    }

    static R original(P... p) {
        const bool with_self = !(M::slot.flags & kStatic);
        [[maybe_unused]] int index = with_self ? -1 : 0;
        void* args[] = {const_cast<void*>(address<P>(p, index++))..., nullptr};
        if (state.original == nullptr) install();
        [[maybe_unused]] Object* result = invoke_original(state, with_self ? args[0] : nullptr, args + with_self);
        if constexpr (!std::is_void_v<R>) return result_as<R>(M::slot, result);
    }
    /// The argument as the runtime wants it: an object and a raw pointer as they are; a value, and whatever
    /// stands behind `ref`, by its address.
    template <class Declared>
    static const void* address(std::remove_reference_t<Declared>& p, [[maybe_unused]] int index) {
        if constexpr (std::is_pointer_v<Declared>)
            if (std::is_class_v<std::remove_pointer_t<Declared>> || is_raw_pointer(M::slot.params, index)) return p;
        return &p;
    }
};

}  // namespace detail

/// Switches one callback on and off at run time. Copies refer to the same callback.
class HookSwitch {
public:
    HookSwitch() = default;
    explicit HookSwitch(detail::HookEntry* entry) : entry_(entry) {}
    void set_on(bool on) {
        if (entry_ == nullptr || entry_->on == on) return;
        entry_->on = on;
        entry_->hook->active += on ? 1 : -1;
    }
    bool is_on() const { return entry_ && entry_->on; }

private:
    detail::HookEntry* entry_ = nullptr;
};

/// A method of the game, named by its descriptor: Hook<game::Player::M::Die>.
template <class M>
struct Hook {
    using Of = detail::HookOf<M, typename M::Signature>;

    template <class F>
    static HookSwitch before(Feature& feature, F&& fn, Order order = Order::Normal) {
        static_assert(Of::template fits_before<std::decay_t<F>>,
                      "expected (this, arguments..., il2::Flow<R>&) with the types of the method; an object behind ref or out is an il2::Ref<T>&");
        Of::install();
        auto* entry = new typename Of::template BeforeFn<std::decay_t<F>>(std::forward<F>(fn));
        detail::add(Of::state, true, entry, feature, order);
        return HookSwitch(entry);
    }
    template <class F>
    static HookSwitch after(Feature& feature, F&& fn, Order order = Order::Normal) {
        static_assert(Of::template fits_after<std::decay_t<F>>,
                      "expected (this, arguments..., R& result, bool ran) with the types of the method; an object behind ref or out is an il2::Ref<T>&");
        static_assert(!Of::template ran_without_result<std::decay_t<F>>, "take the result in front of `ran`: (this, arguments..., R& result, bool ran)");
        Of::install();
        auto* entry = new typename Of::template AfterFn<std::decay_t<F>>(std::forward<F>(fn));
        detail::add(Of::state, false, entry, feature, order);
        return HookSwitch(entry);
    }
    /// `original(this, arguments...)` runs the game's own code without any callback. For `ref` and `out` of an object give
    /// it an il2::Ref<T>. Not from inside a callback of the same method: there, let it run or skip it.
    static constexpr typename Of::Original* original = &Of::original;
    static bool installed() { return Of::state.original != nullptr; }
};

/// How many methods of the game have a hook. One that cannot get its hook is named in an error of its feature.
int hooked_methods();

/// The methods on which a feature has a callback that is awake always, as "before Footlong.Player.Died(DamageSummary)".
std::vector<std::string> hooks_of_the_awake();

/// Puts the original code of every hooked method back. For the unload callback; needs no managed call.
void remove_hooks();

/// The machine part: how a function is redirected. Tests put a stand-in here.
struct HookBackend {
    /// Redirects `target` to `detour` while `*active` is not zero. Stores the address that runs the
    /// original code in `*original` before anything can call the detour. False with the reason in
    /// `why` when it is not possible; then nothing was changed.
    bool (*install)(void* target, void* detour, const int* active, void** original, std::string& why);
    /// Restores a target; false when that is not possible.
    bool (*remove)(void* target);
};
extern HookBackend hook_backend;

}  // namespace il2
