#include "il2/delegate.hpp"

#include <algorithm>
#include <memory>
#include <optional>
#include <vector>

namespace il2 {

namespace {

std::vector<std::unique_ptr<detail::Callback>> g_callbacks;
size_t g_sweep = 0;

/// Frees callbacks whose delegate the collector has taken. Looks at a few per new delegate, so the
/// list cannot grow without limit and no call takes long.
void sweep() {
    for (int i = 0; i < 4 && !g_callbacks.empty() && !COOP_MUT("callables_leak"); i++) {
        g_sweep %= g_callbacks.size();
        auto& c = g_callbacks[g_sweep];
        const bool unused = c->running == 0 || COOP_MUT("freed_while_running");
        if (unused && c->delegate && api.gchandle_get_target(c->delegate) == nullptr) {
            api.gchandle_free(c->delegate);
            // Out of the list first: what the callable has captured may end other subscriptions when it goes.
            const std::unique_ptr<detail::Callback> gone = std::exchange(c, nullptr);
            std::swap(c, g_callbacks.back());
            g_callbacks.pop_back();
        } else {
            g_sweep++;
        }
    }
}

}  // namespace

Object* detail::create_delegate(const ClassSlot& type, const MethodSlot& ctor, const MethodSlot& invoke_slot, void* entry, Callback* callback) {
    std::unique_ptr<Callback> owned(callback);
    sweep();
    // The game's own constructor sets everything up, also what Delegate.Combine needs. It wants a method
    // of the right shape and an object to call it on: the delegate's own Invoke, on the delegate itself.
    // So Remove finds this delegate and no other, and reflection (DynamicInvoke) calls it like everybody
    // else. Then the two fields that a normal call goes through are pointed at us.
    const MethodInfo* shape = resolve(invoke_slot);
    if (shape->fully_shared())
        fail("%s: this game has only fully shared code for this delegate type, which passes arguments in another way", describe(type).c_str());
    Object* delegate = allocate(type);
    void* args[] = {COOP_MUT("foreign_target") ? allocate(*slot_of<Object>()) : delegate, &shape};
    invoke(ctor, delegate, args);
    *reinterpret_cast<void**>(field(Delegate::F::invoke_impl, delegate)) = entry;
    *reinterpret_cast<void**>(field(Delegate::F::method_code, delegate)) = callback;
    callback->delegate = api.gchandle_new_weakref(delegate, false);
    g_callbacks.push_back(std::move(owned));
    return delegate;
}

detail::Callback* detail::callback_of(Object* delegate) {
    if (delegate == nullptr) return nullptr;
    auto* code = *reinterpret_cast<void**>(field(Delegate::F::method_code, delegate));
    for (const auto& c : g_callbacks)
        if (c.get() == code) return c.get();
    return nullptr;
}

void detail::forget_callbacks() {
    g_callbacks.clear();
    g_sweep = 0;
}

Subscription::Subscription(Object* source, Object* delegate, void (*remove)(Object*, Object*, const void*), const void* how, size_t how_size)
    : source_(source), delegate_(delegate), remove_(remove) {
    std::memcpy(how_, how, std::min(how_size, sizeof how_));
}

Subscription& Subscription::operator=(Subscription&& other) noexcept {
    if (this != &other) {
        stop();
        source_ = std::move(other.source_);
        delegate_ = std::move(other.delegate_);
        remove_ = std::exchange(other.remove_, nullptr);
        std::memcpy(how_, other.how_, sizeof how_);
    }
    return *this;
}

void Subscription::stop() {
    Object* delegate = delegate_;
    if (delegate == nullptr) return;
    if (ready()) {
        // From now on nothing of ours runs, whatever the game still does with the delegate.
        Feature* feature = nullptr;
        if (detail::Callback* c = detail::callback_of(delegate)) {
            c->active = COOP_MUT("stopped_still_runs");
            feature = c->feature;
        }
        // A destroyed source needs no cleaning, and its methods may not be called any more.
        if (feature && (source_ == nullptr || alive(source_.get()) || COOP_MUT("destroyed_source_called"))) {
            std::optional<Stir> stir;
            if (!COOP_MUT("delegates_stay_when_asleep")) stir.emplace();
            const Feature::State state = feature->state;
            if (!COOP_MUT("off_feature_stays_subscribed")) feature->state = Feature::State::On;  // also a feature that is off cleans up behind itself
            guard(*feature, "unsubscribe", [&] { remove_(source_, delegate, how_); });
            if (feature->state == Feature::State::On) feature->state = state;
        }
    }
    delegate_.reset();
    source_.reset();
    remove_ = nullptr;
}

}  // namespace il2
