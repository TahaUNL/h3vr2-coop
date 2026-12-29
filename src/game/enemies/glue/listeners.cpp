// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.Definitions/ItemSosigWearableDef.hpp"
#include "gen/Footlong/CompoundRigidbody.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/Interactable_InteractEvent.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigWearable.hpp"
#include "gen/Footlong/SosigWearable_HardAttach.hpp"
#include "gen/Footlong/Store.hpp"
#include "gen/Footlong/VirtualRigidbody.hpp"

#include "game/enemies/glue/listeners.hpp"

#include <algorithm>

#include "base/mutation.hpp"

namespace coop::enemies::glue {

namespace {

struct Listeners {
    IL2_FIELD target = {&il2::Delegate::il2_class, "m_target", "System.Object", 0x20, false};
    IL2_FIELD several = {&il2::MulticastDelegate::il2_class, "delegates", "System.Delegate[]", 0x78, false};
    IL2_METHOD combine = {&il2::Delegate::il2_class, "Combine", "System.Delegate,System.Delegate", "System.Delegate", nullptr, il2::kStatic};
};

il2::Object* target_of(const il2::Object* one) { return *reinterpret_cast<il2::Object* const*>(il2::field(Listeners::target, one)); }

/// f(delegate) for each of them.
template <class F>
void each_listener(const il2::MulticastDelegate* event, F&& f) {
    if (!event) return;
    auto* several = *reinterpret_cast<il2::Array<il2::Object*>* const*>(il2::field(Listeners::several, event));
    if (!several) return f(static_cast<const il2::Object*>(event));
    for (il2::Object* one : *several)
        if (one) f(static_cast<const il2::Object*>(one));
}

}  // namespace

bool hears(const void* listener, const il2::MulticastDelegate* event) {
    bool does = false;
    each_listener(event, [&](const il2::Object* one) { does |= target_of(one) == listener; });
    return does;
}

bool comes_off(::game::SosigWearable* piece) {
    ::game::ItemSosigWearableDef* what = piece->Def_backing();
    if (!il2::alive(what) || !what->canPlayerSteal()) return false;
    if (COOP_MUT("a_guest_gets_both")) return true;
    auto* parts = piece->hardAttaches().get();
    return parts && std::ranges::any_of(*parts, [](::game::SosigWearable_HardAttach* part) {
        ::game::VirtualRigidbody* own = part ? part->get_VirtualRigidbody() : nullptr;
        ::game::CompoundRigidbody* whole = il2::alive(own) ? own->parent_backing().get() : nullptr;
        ::game::Interactable* handle = il2::alive(whole) ? whole->interactable_backing().get() : nullptr;
        return il2::alive(handle) && hears(part, handle->OnGrab());
    });
}

void same_store_for(::game::SosigBody* now, ::game::SosigBody* before) {
    each_listener(before->OnDie(), [&](const il2::Object* one) {
        const il2::Object* who = target_of(one);
        if (!who || !il2::is<::game::Store>(who)) return;
        void* both[] = {now->OnDie().get(), const_cast<il2::Object*>(one)};
        now->OnDie() = reinterpret_cast<il2::Action<>*>(il2::invoke(Listeners::combine, nullptr, both));
    });
}

}  // namespace coop::enemies::glue
