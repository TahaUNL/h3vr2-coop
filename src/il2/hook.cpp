#include "il2/hook.hpp"

#include <algorithm>
#include <iterator>
#include <memory>
#include <vector>

#include "base/hash.hpp"
#include "base/log.hpp"

namespace il2 {

namespace {

struct Hooked {
    detail::HookState* state;
    void* target;
};
std::vector<Hooked> g_hooked;

/// What no hook may be put on, because this project never touches it: methods as XXH64 of "Class.Method", whole assemblies as that of their file.
/// The two that stand here are in no game, the tests try with them. The real ones come from a private list, through the generator, which leaves
/// them out of the headers (tools/bindgen/off_limits.py). They are in the tests and in the lab only. The library for the headset does without:
/// build.ps1 looks through everything that it refers to, when it is finished.
constexpr u64 kOffLimits[] = {
    0x7232a3b56c3b92ea, 0x242cc2d86fa96164,
#if defined(COOP_OFF_LIMITS) && __has_include("gen/off_limits.inc")
#include "gen/off_limits.inc"
#endif
};

bool listed(const std::string& name) {
    return std::find(std::begin(kOffLimits), std::end(kOffLimits), hash64({reinterpret_cast<const u8*>(name.data()), name.size()})) != std::end(kOffLimits);
}

/// Only a descriptor that somebody has written by hand can come to that.
bool off_limits(const MethodSlot& slot) {
    const ClassSlot* owner = slot.owner;
    while (owner->is != ClassSlot::Is::Named) owner = owner->of;
    return listed(std::string(owner->name) + '.' + slot.name) || listed(owner->image);
}

}  // namespace

void detail::install(HookState& hook, const MethodSlot& slot, void* detour) {
    if (hook.original != nullptr) return;
    const std::string name = describe(slot);
    if (off_limits(slot) && !COOP_MUT("off_limits_hooked")) fail("%s is off limits", name.c_str());
    const MethodInfo* method = resolve(slot);
    void* const target = method->code;
    if (target == nullptr) fail("%s cannot be hooked: it has no code", name.c_str());
    for (const Hooked& h : g_hooked)
        if (h.target == target && !COOP_MUT("same_code_twice")) fail("%s cannot be hooked: its code is also that of %s", name.c_str(), describe(*h.state->slot).c_str());
    std::string why;
    hook.slot = &slot;
    if (!hook_backend.install(target, detour, &hook.active, &hook.original, why)) {
        hook.original = nullptr;
        fail("%s cannot be hooked: %s", name.c_str(), why.c_str());
    }
    g_hooked.push_back({&hook, target});
}

void detail::add(HookState& hook, bool before, HookEntry* entry, Feature& feature, Order order) {
    std::unique_ptr<HookEntry> owned(entry);
    HookState::List& list = before ? hook.before : hook.after;
    if (list.count == HookState::kMost) fail("%s: too many callbacks", describe(*hook.slot).c_str());
    entry->feature = &feature;
    entry->hook = &hook;
    entry->order = order;
    entry->what = (before ? "before " : "after ") + describe(*hook.slot);
    int at = list.count++;
    for (; at > 0 && list.entries[at - 1]->order > order && !COOP_MUT("order_ignored"); at--) list.entries[at] = list.entries[at - 1];
    list.entries[at] = owned.release();
    hook.active++;
}

Object* detail::invoke_original(const HookState& hook, const void* self, void* const* args) {
    // The runtime's invoker does the work, with a copy of the method that points past our detour.
    MethodInfo method = *resolve(*hook.slot);
    method.code = hook.original;
    if (!(hook.slot->flags & kStatic) && self == nullptr) throw Error(Error::Kind::NullObject, describe(*hook.slot) + ": called on null");
    Exception* error = nullptr;
    Object* result = api.runtime_invoke(&method, const_cast<void*>(self), const_cast<void**>(args), &error);
    if (error) throw_managed(*hook.slot, error);
    return result;
}

int hooked_methods() { return int(g_hooked.size()); }

std::vector<std::string> hooks_of_the_awake() {
    std::vector<std::string> all;
    for (const Hooked& h : g_hooked)
        for (const detail::HookState::List* list : {&h.state->before, &h.state->after})
            for (int i = 0; i < list->count; i++)
                if (list->entries[i]->on && list->entries[i]->feature->awake_always) all.push_back(list->entries[i]->what);
    return all;
}

void remove_hooks() {
    for (const Hooked& h : g_hooked) {
        h.state->active = 0;
        if (hook_backend.remove(h.target)) h.state->original = nullptr;
    }
    g_hooked.clear();
}

}  // namespace il2
