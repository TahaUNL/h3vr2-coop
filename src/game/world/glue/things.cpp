#include "gen/Footlong/AIManager.hpp"
#include "gen/Footlong/BreakableProp.hpp"
#include "gen/Footlong/CHIP.hpp"
#include "gen/Footlong/CHIPSocket.hpp"
#include "gen/Footlong/DetachablePlug.hpp"
#include "gen/Footlong/DetachablePlugCollider.hpp"
#include "gen/Footlong/DetachablePlugSocket.hpp"
#include "gen/Footlong/Door.hpp"
#include "gen/Footlong/DoorControlButton.hpp"
#include "gen/Footlong/DoorFrameLaserGridEmitter.hpp"
#include "gen/Footlong/HitSummary.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/InteractionHand.hpp"
#include "gen/Footlong/PhysicsInteractionObject.hpp"
#include "gen/Footlong/KnockOutBar.hpp"
#include "gen/Footlong/LaserGrid_Type.hpp"
#include "gen/Footlong/NaniteCube.hpp"
#include "gen/Footlong/PopTarget.hpp"
#include "gen/Footlong/Port_SynthCoil.hpp"
#include "gen/Footlong/SecCardSlot.hpp"
#include "gen/Footlong/SecurityNode.hpp"
#include "gen/Footlong/SecuritySoundSensor.hpp"
#include "gen/Footlong/TrappedNPC.hpp"
#include "gen/Footlong/Vendo.hpp"
#include "gen/Unity.Entities/Entity.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.CoreModule/UnityEvent.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"

#include "game/world/glue/things.hpp"
#include "game/world/glue/vending.hpp"

#include <algorithm>
#include <utility>

#include "game/applying.hpp"
#include "game/enemies/enemies.hpp"
#include "game/items/items.hpp"

namespace coop::world::glue {

namespace g = ::game;

namespace {

constexpr float kFallen = -88;  // degrees. A steel target lies at -90 and counts as fallen from -60 on

template <class T>
T* as(const Thing& t) {
    return static_cast<T*>(t.it.get());
}

}  // namespace

std::vector<Remembered> Things::remember(size_t n) const {
    std::vector<Remembered> all;
    for (size_t i = 0; i < std::min(n, things_.size()); i++) {
        const Thing& t = things_[i];
        all.push_back({t.cls, il2::WeakHandle<g::Component>(t.it.get()), il2::WeakHandle<g::UnityObject>(t.more.get()), t.at, il2::WeakHandle<g::Component>(t.item.get()), t.key, t.last,
                       t.others});
    }
    return all;
}

void Things::take_up(const std::vector<Remembered>& things) {
    things_.clear();
    for (const Remembered& r : things) {
        Thing& t = things_.emplace_back();
        t.cls = r.cls;
        t.it = r.it.get();
        t.more = r.more.get();
        t.at = r.at;
        t.item = r.item.get();
        t.key = r.key;
        t.last = r.last;
        t.others = r.others;
    }
}

// ---- what they say

bool Things::read(int number, Values& out) {
    Thing* t = get(number);
    if (!t) return false;
    if (t->broken || !parts_.things.feature.on()) {
        out = t->last;
        return true;
    }
    bool there = false;
    if (!run(parts_.things, "read", [&] { there = look(*t, out); })) {
        COOP_WARN("world: %s %d cannot be read and is left alone from now on", rules_of(t->cls).name, number);
        t->broken = true;
        out = t->last;
        return true;
    }
    if (there) t->last = out;
    return there;
}

/// Runs for everything near the player in every frame: fields only.
bool Things::look(Thing& t, Values& out) {
    if (!il2::alive(t.it.get())) {
        // Some of them are destroyed when they break.
        if (t.cls != Class::Breakable) return false;
        out[0] = 1;
        return true;
    }
    switch (t.cls) {
        case Class::Door: {
            g::Door* d = as<g::Door>(t);
            g::DoorControlButton* button = d->controlButton();
            out[door::kOpen] = d->shouldOpen();
            out[door::kLocked] = il2::alive(button) && button->m_locked();
            break;
        }
        case Class::CardSlot: out[0] = as<g::SecCardSlot>(t)->accepted(); break;
        case Class::LaserFrame: out[0] = u64(as<g::DoorFrameLaserGridEmitter>(t)->activeType()); break;
        case Class::FuseBox: out[0] = !as<g::SecurityNode>(t)->localPowered(); break;
        case Class::Breakable: out[0] = as<g::BreakableProp>(t)->Broken_backing(); break;
        case Class::NaniteCube: out[0] = as<g::NaniteCube>(t)->isShattered(); break;
        case Class::Bar: out[0] = as<g::KnockOutBar>(t)->_dead(); break;
        case Class::SoundSensor: out[0] = as<g::SecuritySoundSensor>(t)->_dead(); break;
        case Class::CoilPort: out[0] = as<g::Port_SynthCoil>(t)->isOpen(); break;
        case Class::PlugSocket: {
            g::DetachablePlugSocket* s = as<g::DetachablePlugSocket>(t);
            g::DetachablePlugCollider* in = s->hasPlug() ? s->plugCollider().get() : nullptr;
            out[0] = item_in(t, il2::alive(in) ? in->plug().get() : nullptr, t.last[0]);
            break;
        }
        case Class::ChipSocket: {
            g::CHIPSocket* s = as<g::CHIPSocket>(t);
            out[chip_socket::kChip] = item_in(t, s->_currentChip(), t.last[chip_socket::kChip]);
            out[chip_socket::kLocked] = s->_socketLocked();
            break;
        }
        case Class::PopTarget: out[0] = as<g::PopTarget>(t)->scored(); break;
        case Class::Merchant: out[0] = as<g::TrappedNPC>(t)->hasSetFree(); break;
        case Class::VendingMachine: out[vending_machine::kApp] = u64(VendingMachines::open_app(as<g::Vendo>(t))); break;
        default: break;
    }
    return true;
}

/// Which item this is for the registry. One that has no entity yet is not spoken of: it stays what it was.
u64 Things::item_in(Thing& t, g::Component* item, u64 before) {
    if (!il2::alive(item)) {
        // A socket lets go of a coil by itself when that is moved away. When somebody else has moved it, it is not for
        // this machine to say so. Nor when its object is gone here: the items feature was switched off, here or at its owner's.
        const bool there = il2::alive(t.sits.get());
        if (there && before != kNoItem && !items::mine(t.sits.get()) && !COOP_MUT("a_coil_carried_off_is_my_deed")) return before;
        const bool lost = !there && t.others && before != kNoItem && before != kLostItem && !COOP_MUT("a_lost_coil_is_my_deed");
        t.seen = nullptr;
        t.sits.reset();
        t.others = false;
        return lost ? kLostItem : kNoItem;
    }
    const bool known = t.seen == item && before != kNoItem;
    g::GameObject* object = known ? t.sits.get() : item->get_gameObject();
    const rep::EntityId id = items::entity_of(object);
    // In the frame in which the items feature goes off the object still stands, and nobody can say any more whose it is.
    if (!known || id != rep::kNoEntity || COOP_MUT("all_is_mine_without_items")) t.others = !items::mine(object);
    if (known && before == kFirstItem) return before;
    // An item that was told anew has another number.
    const u64 value = !known && t.key && items::find_keyed(t.key) == object ? kFirstItem : u64(id);
    if (!value || (known && COOP_MUT("numbers_never_change"))) return before;
    t.seen = item;
    t.sits = object;
    return value;
}

// ---- how they are changed

Applied Things::apply(int number, int which, u64 value, const How& how) {
    Thing* t = get(number);
    if (!t || t->broken || !parts_.things.feature.on() || !il2::alive(t->it.get())) return Applied::Never;
    Applied a = Applied::Failed;
    if (rules_of(t->cls).values[size_t(which)].item) {
        // Whatever is found in it after this is what we have put there.
        t->last[size_t(which)] = kNoItem;
        t->seen = nullptr;
        t->sits.reset();
        t->others = false;
    }
    run(parts_.things, rules_of(t->cls).name, [&] {
        const Uncounted nobody_here(coop::game::Applying::foreign() && !COOP_MUT("friends_deeds_are_counted"));
        a = make(*t, which, value, how);
    });
    return a;
}

Applied Things::make(Thing& t, int which, u64 value, const How& how) {
    switch (t.cls) {
        case Class::Door: return door(t, which, value != 0, how.instantly);
        case Class::CardSlot: {
            g::SecCardSlot* s = as<g::SecCardSlot>(t);
            if (!value) return Applied::Never;
            // My player is pushing his own card in. It would stay hidden for ever.
            if (s->inserting()) s->StopInserting();
            s->AcceptCard();
            return Applied::Done;
        }
        case Class::LaserFrame: as<g::DoorFrameLaserGridEmitter>(t)->SetActiveGrid(g::LaserGrid_Type(value)); return Applied::Done;
        case Class::FuseBox: return value ? fuse_box(t, how) : Applied::Never;
        case Class::Breakable:
            if (!value) return Applied::Never;
            as<g::BreakableProp>(t)->Break();
            return Applied::Done;
        case Class::NaniteCube: return value ? cube(t, how.instantly) : Applied::Never;
        case Class::Bar: return value ? bar(t, how.instantly) : Applied::Never;
        case Class::SoundSensor:
            if (!value) return Applied::Never;
            as<g::SecuritySoundSensor>(t)->TakeDamage(100000);
            return Applied::Done;
        case Class::CoilPort: {
            g::Port_SynthCoil* port = as<g::Port_SynthCoil>(t);
            if (port->isOpen() != (value != 0)) port->ToggleDoors();
            return Applied::Done;
        }
        case Class::PlugSocket: return plug(t, value);
        case Class::ChipSocket: return chip(t, which, value);
        case Class::PopTarget: return target(t, value != 0);
        case Class::Merchant:
            if (!value) return Applied::Never;
            as<g::TrappedNPC>(t)->SetFree();
            return Applied::Done;
        default: return Applied::Never;
    }
}

Applied Things::door(Thing& t, int which, bool value, bool instantly) {
    g::Door* d = as<g::Door>(t);
    if (which == door::kLocked) {
        if (!il2::alive(d->controlButton().get())) return Applied::Never;
        d->SetLocked(value);
        return Applied::Done;
    }
    // First the way that tells the lights of the rooms, then the jump. SetOpenInstantly needs what Awake has prepared, and
    // Awake sets hasSetLocked.
    if (value) d->Open();
    else d->Close();
    if (instantly && d->hasSetLocked()) d->SetOpenInstantly(value);
    return Applied::Done;
}

Applied Things::fuse_box(Thing& t, const How& how) {
    g::SecurityNode* box = as<g::SecurityNode>(t);
    auto* fuse = static_cast<g::Interactable*>(t.more.get());
    // RemoveFuse needs the fuse. Without it, or when it has been out for long, only the power goes, without a sound.
    if (how.instantly || !il2::alive(fuse)) box->set_LocalPowered(false);
    else box->RemoveFuse(nullptr, {}, fuse);
    if (how.by == rep::kNoPeer) return Applied::Done;
    // The game shows it to the guards when a hand of my player does it.
    g::AIManager* guards = standing<g::AIManager>();
    g::Transform* seen_at = box->visualPosition();
    if (guards && il2::alive(seen_at)) guards->IllegalEventVisual(il2::fast::position(seen_at), enemies::ai_entity(how.by), 1, 1);
    return Applied::Done;
}

Applied Things::cube(Thing& t, bool instantly) {
    g::NaniteCube* c = as<g::NaniteCube>(t);
    if (!instantly) {
        // As when it is hit. On a client its neighbours are held back, see hold_still().
        const bool around = c->shatterCubesAroundIt();
        c->Shatter();
        if (around) c->ShatterAround();
        return Applied::Done;
    }
    // No shards behind a black screen. The hardware that it sits on listens to onPop and asks isShattered.
    c->isShattered() = true;
    if (g::UnityEvent* pop = c->onPop()) pop->Invoke();
    il2::destroy(c->get_gameObject());
    return Applied::Done;
}

Applied Things::bar(Thing& t, bool instantly) {
    g::KnockOutBar* b = as<g::KnockOutBar>(t);
    b->TakeDamage(1000);
    if (instantly) il2::destroy(b->get_gameObject());  // else it lies on the ground for a while
    return Applied::Done;
}

/// The socket's own two functions, as if the plug had come and gone by itself.
Applied Things::plug(Thing& t, u64 value) {
    g::DetachablePlugSocket* s = as<g::DetachablePlugSocket>(t);
    if (g::DetachablePlugCollider* in = s->plugCollider(); il2::alive(in)) {
        // As long as the doors before it are shut the game lets nobody grip a coil. For somebody who comes when it lies on the floor already they have never been open.
        g::DetachablePlug* plug = in->plug();
        g::PhysicsInteractionObject* body = il2::alive(plug) ? plug->interactionObject().get() : nullptr;
        if (il2::alive(body) && il2::alive(body->interactable().get()) && !COOP_MUT("a_coil_from_behind_shut_doors_is_stiff")) body->interactable()->set_enabled(true);
        if (auto* collider = il2::get_component<g::Collider>(in)) s->OnTriggerExit(collider);
    }
    s->hasPlug() = false;
    s->plugCollider() = nullptr;
    if (value == kNoItem) return Applied::Done;
    g::GameObject* item = object_for(t, value);
    if (!item) return Applied::Later;
    auto* plug = il2::get_component_in_children<g::DetachablePlugCollider>(item, true);
    auto* collider = plug ? il2::get_component<g::Collider>(plug) : nullptr;
    if (!collider) return Applied::Never;
    s->OnTriggerEnter(collider);
    return Applied::Done;
}

Applied Things::chip(Thing& t, int which, u64 value) {
    g::CHIPSocket* s = as<g::CHIPSocket>(t);
    if (which == chip_socket::kLocked) {
        s->set_SocketLocked(value != 0);
        return Applied::Done;
    }
    // A locked socket neither gives nor takes. Whoever has done it was there before the lock, which the theft itself has
    // set off: RemoveChip locks all sockets of the machine.
    struct Unlocked {
        g::CHIPSocket* socket;
        bool locked = false;
        void lift() {
            if (!COOP_MUT("a_lock_keeps_the_chip")) locked |= std::exchange(socket->_socketLocked(), false);
        }
        ~Unlocked() { socket->_socketLocked() = socket->_socketLocked() || locked; }
    } lock{s};
    lock.lift();
    if (il2::alive(s->_currentChip().get())) s->RemoveChip();
    else s->_currentChip() = nullptr;
    if (value == kNoItem) return Applied::Done;
    g::GameObject* item = object_for(t, value);
    if (!item) return Applied::Later;
    auto* chip = il2::get_component<g::CHIP>(item);
    if (!chip) return Applied::Never;
    lock.lift();
    return s->InsertChip(chip, il2::Nullable<float>(0.0f)) ? Applied::Done : Applied::Later;
}

/// The real object of an item that belongs into a socket. Null: not here now, or in somebody's hand.
g::GameObject* Things::object_for(const Thing& t, u64 value) {
    if (value == kFirstItem) {
        value = items::entity_with_key(t.key);
        if (value == rep::kNoEntity) return items::find_keyed(t.key);
    }
    const items::Standing s = items::object_of(rep::EntityId(value));
    return s.as == items::Standing::As::Live || s.as == items::Standing::As::OnRails ? s.object : nullptr;
}

Applied Things::target(Thing& t, bool fallen) {
    g::PopTarget* p = as<g::PopTarget>(t);
    if (!fallen) {
        p->ResetTarget();
        return Applied::Done;
    }
    // All of them hang on a hinge along x through their own origin. The game sees where it is in its next Update and tells
    // whoever listens.
    g::Transform* at = p->get_transform();
    const Quat down = p->defaultRot() * axis_angle({1, 0, 0}, kFallen * kDegToRad);
    il2::fast::set_rotation(at, down);
    if (auto* body = il2::get_component<g::Rigidbody>(p)) {
        il2::fast::set_rotation(body, down);
        if (!il2::fast::kinematic(body)) {
            il2::fast::set_velocity(body, {});
            il2::fast::set_angular_velocity(body, {});
        }
    }
    p->scored() = true;
    return Applied::Done;
}

// ---- what runs by itself

void Things::hold_still(int number, bool still) {
    Thing* t = get(number);
    if (!t || t->still == still || !il2::alive(t->it.get())) return;
    run(parts_.things, "hold still", [&] {
        if (t->cls == Class::Door && !COOP_MUT("doors_close_by_themselves")) {
            g::Door* d = as<g::Door>(*t);
            if (still) {
                t->borrowed = std::exchange(d->autoClose(), false);
            } else {
                d->autoClose() = t->borrowed;
                if (t->borrowed && d->shouldOpen()) d->autoCloseTimer() = d->autoCloseTime();  // it would stand open for ever
            }
        } else if (t->cls == Class::NaniteCube && !COOP_MUT("cubes_take_their_neighbours")) {
            g::NaniteCube* c = as<g::NaniteCube>(*t);
            if (still) t->borrowed = std::exchange(c->shatterCubesAroundIt(), false);
            else c->shatterCubesAroundIt() = t->borrowed;
        }
        t->still = still;
    });
}

}  // namespace coop::world::glue
