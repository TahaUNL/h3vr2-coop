// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/Attachment.hpp"
#include "gen/Footlong/Attachment_HoveringMount.layout.hpp"
#include "gen/Footlong/CompoundRigidbody.hpp"
#include "gen/Footlong/IStorage.hpp"
#include "gen/Footlong/InteractionHand.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/LocalPoint.hpp"
#include "gen/Footlong/MultiGrabInstance.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/Player_InherentPockets.hpp"
#include "gen/Footlong/Player_WearableSlots.hpp"
#include "gen/Footlong/Pocket.hpp"
#include "gen/Footlong/Storable.hpp"
#include "gen/Footlong/Throwable.hpp"
#include "gen/Footlong/VirtualRigidbody.hpp"
#include "gen/Footlong/WearableSlot.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "il2/fast.hpp"
#include "il2/il2.hpp"

#include "game/items/glue/grips.hpp"

#include <exception>

#include "base/log.hpp"

namespace coop::items {

namespace g = ::game;

g::Interactable* in(g::InteractionHand* hand) {
    if (!hand || !hand->IsHoldingSomething_backing()) return nullptr;
    g::Interactable* held = hand->HoldingInteractable_backing();
    return il2::alive(held) ? held : nullptr;
}

bool has(g::InteractionHand* hand, const Assembly& a, const Things& things) {
    g::Interactable* held = in(hand);
    if (!held) return false;
    if (g::CompoundRigidbody* compound = held->compound(); il2::alive(compound)) {
        for (const Assembly::Piece& p : a.pieces)
            if (p.compound == compound) return true;
        return false;
    }
    const Thing thing = things.of(held);
    for (const Body* item : a.items)
        if (item->number == thing) return true;
    return false;
}

void open(g::InteractionHand* hand) {
    try {
        hand->ForceDrop();
    } catch (...) {
        // Else it believes that it still has something, and never grips anything again.
        hand->HoldingInteractable_backing() = nullptr;
        hand->HoldingStorable_backing() = nullptr;
        throw;
    }
}

void out_of_hands(const Assembly& a, const Things& things) {
    std::exception_ptr failed;
    for (Hand h : {kLeft, kRight}) {
        g::InteractionHand* hand = local::hand(h);
        if (!has(hand, a, things) || (h == kRight && COOP_MUT("the_second_hand_stays"))) continue;
        for (const Body* item : a.items)
            if (auto* sight = il2::get_component<g::Attachment>(item->object.get())) sight->_hovering().CanFit = false;
        try {
            open(hand);
        } catch (...) {
            failed = std::current_exception();
        }
    }
    if (failed) std::rethrow_exception(failed);
}

bool out_of_handful(Anatomies& anatomies, const Body& item) {
    if (!item.body || !handful(item.body->parent_backing()) || !il2::fast::active_in_hierarchy(item.object)) return false;
    auto* one = item.body->get_throwable();
    auto* all = one ? one->parentMultiGrab().get() : nullptr;
    if (!il2::alive(all) || COOP_MUT("a_handful_goes_as_one")) return false;
    Movable movable(anatomies);
    for (g::VirtualRigidbody* child : *item.body->parent_backing()->childBodies()) movable.note(child);
    // Of the last two the other one is put back into the hand by the game.
    all->RemoveChild(one);
    return true;
}

g::Storable* storable_of(const Assembly& a) {
    g::Storable* first = nullptr;
    for (const Assembly::Piece& p : a.pieces) {
        g::Storable* s = p.compound ? p.compound->storable_backing().get() : nullptr;
        if (il2::alive(s) && s->inStorage()) return s;
        if (!first && il2::alive(s)) first = s;
    }
    for (const Body* item : a.items) {
        g::Storable* s = item->storable;
        if (il2::alive(s) && s->inStorage()) return s;
        if (!first && il2::alive(s)) first = s;
    }
    return first;
}

bool left_behind(const g::Storable* stored) {
    const g::IStorage* storage = stored ? const_cast<g::Storable*>(stored)->inStorage().get() : nullptr;
    return storage && !il2::alive(static_cast<const il2::Object*>(storage)) && !COOP_MUT("lost_bags_are_asked");
}

g::IStorage* storage_of(const Assembly& a) {
    g::Storable* s = storable_of(a);
    return s && !left_behind(s) ? s->inStorage().get() : nullptr;
}

g::Pocket* shown_by(Things& things, Anatomies& anatomies, g::Pocket* pocket, u8* which) {
    g::Storable* belt = pocket->Storable_backing();
    auto* slot = il2::alive(belt) ? il2::try_cast<g::WearableSlot>(belt->inStorage()) : nullptr;
    g::GameObject* copy = slot ? slot->wearingPrefabInst().get() : nullptr;
    const Body* item = il2::alive(copy) ? things.find_going(things.of(belt)) : nullptr;
    if (!item || COOP_MUT("pictures_are_not_looked_for")) return pocket;
    Anatomy& inside = anatomies.of(*item);
    if (inside.copy.get() != copy) {
        inside.copy = copy;
        inside.shown.clear();
        for (g::Pocket* one : *il2::get_components<g::Pocket>(copy, il2::kChildren | il2::kInactiveToo)) inside.shown.emplace_back(one);
    }
    for (size_t i = 0; i < inside.shown.size(); i++) {
        g::Pocket* one = inside.shown[i].live();
        if (!one || one->virtualPocketSource() != pocket) continue;
        if (which) *which = u8(i);
        return one;
    }
    return pocket;
}

bool seen_in_pocket(g::Pocket* shows, g::Storable* stored, Pose& out, float& scale) {
    if (!il2::alive(shows) || !il2::alive(stored)) return false;
    // The game shows nothing of the gun on the shoulder when a hand has put it there, and everything after a change of
    // the scene. For others it is there.
    scale = shows->alignTargetScl() > 0 ? shows->alignTargetScl() : 1;
    const Pose picture = il2::fast::pose(shows->get_transform()) * Pose{shows->alignTargetPos(), normalized(shows->alignTargetRot())};
    Pose origin;
    if (g::LocalPoint* point = stored->PocketOrigin(); point && !COOP_MUT("things_hang_by_their_roots")) origin = {point->localPosition(), normalized(point->localRotation())};
    const Quat turned = normalized(picture.q * inverse(origin.q));
    out = {picture.p - turned * (origin.p * scale), turned};
    return finite(out);
}

int worn_in(g::IStorage* storage) {
    g::Player* player = local::rig();
    g::Player_WearableSlots* s = player ? player->wearableSlots().get() : nullptr;
    if (!s || !storage) return -1;
    // In the order of local::Worn.
    g::WearableSlot* const slots[local::kWornSlots] = {s->head(), s->face(), s->ears(), s->outfit(), s->chest(), s->belt(), s->backpack(), s->gloveLeft(), s->gloveRight()};
    for (int i = 0; i < local::kWornSlots; i++)
        if (static_cast<il2::Object*>(slots[i]) == static_cast<il2::Object*>(storage)) return i;
    return -1;
}

int worn_slot(g::Pocket* pocket) {
    if (pocket == sling()) return local::kShoulder;
    g::Storable* clothes = pocket->Storable_backing();
    return il2::alive(clothes) ? worn_in(clothes->inStorage()) : -1;
}

g::Pocket* sling() {
    g::Player* player = local::rig();
    g::Player_InherentPockets* pockets = player ? player->pockets().get() : nullptr;
    g::Pocket* pocket = pockets ? pockets->rifleSling().get() : nullptr;
    return il2::alive(pocket) ? pocket : nullptr;
}

namespace {
/// The one of its storables that is locked: of joined things it is not one of theirs. Null: none.
g::Storable* locked(const Assembly& a) {
    const auto is = [](g::Storable* s) { return s && s->_harnessedTo() && il2::alive(s); };
    for (const Assembly::Piece& p : a.pieces)
        if (g::Storable* s = p.compound ? p.compound->storable_backing().get() : nullptr; is(s)) return s;
    for (const Body* item : a.items)
        if (g::Storable* s = item->storable; is(s)) return s;
    return nullptr;
}
}  // namespace

g::Pocket* locked_to(const Assembly& a, bool* plugged) {
    g::Storable* s = locked(a);
    auto* to = s ? static_cast<il2::Object*>(s->_harnessedTo().get()) : nullptr;
    auto* pocket = il2::alive(to) ? il2::try_cast<g::Pocket>(to) : nullptr;
    if (pocket && pocket->virtualPocket()) pocket = pocket->virtualPocketSource();
    if (!il2::alive(pocket)) return nullptr;
    if (plugged) *plugged = !s->inStorage() && !s->get_enabled() && il2::fast::active_in_hierarchy(s->get_gameObject());
    return pocket;
}

void untie(const Assembly& a) {
    for (const Assembly::Piece& p : a.pieces)
        if (g::Storable* s = p.compound ? p.compound->storable_backing().get() : nullptr; il2::alive(s) && s->_harnessedTo()) s->ClearHarnessed();
    for (const Body* item : a.items)
        if (g::Storable* s = item->storable; il2::alive(s) && s->_harnessedTo()) s->ClearHarnessed();
}

bool out_of_storage(Things& things, Anatomies& anatomies, const Assembly& a) {
    g::Storable* stored = storable_of(a);
    if (!stored) return true;
    untie(a);
    if (left_behind(stored)) {
        stored->inStorage() = nullptr;
        il2::fast::set_active(stored->get_gameObject(), true);
        return true;
    }
    g::IStorage* storage = stored->inStorage();
    if (!storage) return true;

    g::Transform* top = stored->get_transform();
    auto* pocket = il2::try_cast<g::Pocket>(storage);
    g::Pocket* shows = pocket ? shown_by(things, anatomies, pocket) : nullptr;
    // A bag on his back has stayed where he put it on, switched off. What is in there comes out on his back.
    g::Storable* bag = storage->GetParentStorable();
    auto* worn = il2::alive(bag) && !il2::fast::active_in_hierarchy(bag->get_gameObject()) ? il2::try_cast<g::WearableSlot>(bag->inStorage()) : nullptr;
    Pose seen;
    float scale = 1;
    bool placed = pocket && (!worn || shows != pocket) && seen_in_pocket(shows, stored, seen, scale);
    if (!placed && worn && !COOP_MUT("bags_open_where_they_were_put_on")) seen = il2::fast::pose(worn->get_transform()), placed = true;
    storage->Remove(stored);
    if (stored->inStorage()) {
        COOP_WARN("items: %s does not come out of its %s", il2::name_of(top).c_str(), il2::class_name(storage).c_str());
        return false;
    }
    // The next thing that is put in would be copied for ever.
    if (pocket && pocket->m_spawnLocked() && !COOP_MUT("empty_pockets_go_on_copying")) pocket->SetSpawnLockedInternal(false);
    // A pocket brings it back where it was when it was put in. The others take care of that.
    if (!placed) return true;
    il2::fast::set_pose(top, seen);
    if (auto* body = il2::get_component<g::Rigidbody>(top)) {
        il2::fast::set_position(body, seen.p);
        il2::fast::set_rotation(body, seen.q);
    }
    return true;
}

}  // namespace coop::items
