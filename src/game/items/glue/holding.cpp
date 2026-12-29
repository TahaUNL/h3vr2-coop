// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/Bag.hpp"
#include "gen/Footlong/BoolTimer.hpp"
#include "gen/Footlong/CompoundRigidbody.hpp"
#include "gen/Footlong/GridStorage.hpp"
#include "gen/Footlong/GridStorage_GridStored.hpp"
#include "gen/Footlong/IStorage.hpp"
#include "gen/Footlong/IStorage_ObjectStorage.hpp"
#include "gen/Footlong/Input.hpp"
#include "gen/Footlong/Input_XRHand.hpp"
#include "gen/Footlong/Input_XRKeyCode.hpp"
#include "gen/Footlong/InteractionHand.hpp"
#include "gen/Footlong/InteractionHand_GrabInfo.layout.hpp"
#include "gen/Footlong/InteractionHand_GrabInput.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/MultiGrabInstance.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/Player_InherentPockets.hpp"
#include "gen/Footlong/Player_WearableSlots.hpp"
#include "gen/Footlong/Pocket.hpp"
#include "gen/Footlong/RaycastCharacterController.hpp"
#include "gen/Footlong/Round.hpp"
#include "gen/Footlong/RoundData.hpp"
#include "gen/Footlong/Singleton_1.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigWearable.hpp"
#include "gen/Footlong/Storable.hpp"
#include "gen/Footlong/StoreBox.hpp"
#include "gen/Footlong/Store.hpp"
#include "gen/Footlong/Throwable.hpp"
#include "gen/Footlong/TwoHandedAimingFirearm.hpp"
#include "gen/Footlong/VelocityEstimator.hpp"
#include "gen/Footlong/VirtualJoint.hpp"
#include "gen/Footlong/VirtualRigidbody.hpp"
#include "gen/Footlong/WearableSlot.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.CoreModule/Vector2Int.hpp"
#include "gen/UnityEngine.PhysicsModule/Joint.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "il2/fast.hpp"
#include "il2/il2.hpp"

#include "game/items/glue/holding.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

#include "base/log.hpp"
#include "game/enemies/enemies.hpp"
#include "game/items/glue/anatomy.hpp"
#include "game/items/glue/grips.hpp"
#include "game/items/glue/handles.hpp"
#include "game/items/glue/rails.hpp"
#include "game/items/glue/sizes.hpp"
#include "game/stores/stores.hpp"

namespace coop::items {

namespace g = ::game;

namespace {

constexpr float kStep = 12 * kDegToRad;  // turned by this much in one frame: a snap turn. Smooth turning is far below
constexpr float kLeap = 0.5f, kLeapSpeed = 15;  // metres in one frame, and m/s: a teleport, as for his body
constexpr float kHeldUp = 0.05f;         // metres from where his hand wants it: something is in its way, or it comes after a quick hand
constexpr float kOutOfReach = 0.6f;      // metres from the hand: what was made for it has taken too long to come flying
constexpr double kForgotten = 1;          // seconds: nobody has asked about it, for it was in no hand
constexpr float kSticks = 2;             // seconds, as after a change of the scene
constexpr int kBagInBag = 8;

g::Input_XRHand side(Hand hand) { return hand == kLeft ? g::Input_XRHand::Left : g::Input_XRHand::Right; }

/// The buttons that keep a hand closed, as InteractionHand.CheckIfShouldDrop asks for them.
bool pressed(Hand hand) {
    g::Input* input = g::Singleton_1<g::Input*>::_instance();
    return il2::alive(input) && (input->GetButton(g::Input_XRKeyCode::Trigger, side(hand)) || input->GetButton(g::Input_XRKeyCode::Grip, side(hand)));
}

}  // namespace

struct Holding::Impl {
    Things& things;
    Rails& rails;
    Anatomies& anatomies;
    std::map<EntityId, std::unique_ptr<Grip>> handles;
    Circles circles;
    // How my player stood in the last frame, and how often he has been put somewhere else in one go.
    u32 rig = 0, leaps = 0;
    Pose stood;
    double looked = 0;
    struct Told {
        u32 leaps = 0;
        double at = 0;
        bool by_itself = false;
    };
    std::unordered_map<Thing, Told> told;
    Assembly asked;             // for where() …
    std::vector<Body*> joined;  // … and for stored_in(): they are asked often
    u32 not_taken = 0, stuck_fast = 0;

    Impl(Things& t, Rails& r) : things(t), rails(r), anatomies(r.anatomies()) {}

    /// Some item of what the game calls one thing: it, or any of those that are joined in it.
    Thing item_of(g::Storable* storable) {
        if (!il2::alive(storable)) return 0;
        g::CompoundRigidbody* compound = storable->compound();
        return il2::alive(compound) ? item_of(compound) : there(things.of(storable));
    }
    Thing item_of(g::CompoundRigidbody* compound) {
        if (!compound->childBodies()) return 0;
        for (g::VirtualRigidbody* child : *compound->childBodies())
            if (const Thing t = there(things.with_body(child))) return t;
        return 0;
    }
    Thing there(Thing t) { return t && things.find(t) ? t : 0; }

    /// What somebody has on is part of him, with all that is joined to it: his hat and his glasses to his head.
    bool worn(const Assembly& a) {
        return std::any_of(a.items.begin(), a.items.end(), [&](const Body* one) {
            g::SosigWearable* clothes = anatomies.of(*one).clothes.live();
            return clothes && il2::alive(clothes->WornBy_backing().get()) && !COOP_MUT("clothes_lie_about");
        });
    }
    /// Whoever has him by his head has no hat in his hand.
    bool is_his(Thing t) { return assemble(things, t, asked) && worn(asked) && !COOP_MUT("his_hat_is_in_my_hand"); }

    /// The holster of what he wears to which my player has locked it, wherever it is now.
    void add_tie(const Assembly& a, Spot& spot) {
        g::Pocket* pocket = COOP_MUT("locks_are_not_seen") ? nullptr : locked_to(a, &spot.plugged);
        const int slot = pocket ? worn_slot(pocket) : -1;
        if (slot < 0) {
            spot.plugged = false;
            return;
        }
        spot.tied = true;
        spot.tied_slot = u8(slot);
        shown_by(things, anatomies, pocket, &spot.tied_pocket);
    }

    /// f(Anatomy&) for everything that my player has on.
    template <class F>
    void each_worn(F&& f) {
        g::Player* player = local::rig();
        g::Player_WearableSlots* s = player ? player->wearableSlots().get() : nullptr;
        if (!s) return;
        for (g::WearableSlot* slot : {s->head().get(), s->face().get(), s->ears().get(), s->outfit().get(), s->chest().get(), s->belt().get(), s->backpack().get(), s->gloveLeft().get(), s->gloveRight().get()})
            if (const Thing clothes = il2::alive(slot) ? item_of(slot->storage().storable.get()) : 0) f(anatomies.of(*things.find(clothes)));
    }

    /// `group`: of the thing that they are stored in.
    void add_stored(const std::vector<Body*>& group, std::vector<Thing>& out, int depth) {
        if (depth >= kBagInBag) return;
        for (const Body* item : group) {
            const Anatomy& inside = anatomies.of(*item);
            if (!inside.stores()) continue;
            const auto take = [&](g::IStorage_ObjectStorage& s) {
                const Thing first = item_of(s.storable.get());
                if (!first || std::find(out.begin(), out.end(), first) != out.end()) return;
                std::vector<Body*> all;
                things.group(first, all);
                for (const Body* one : all) out.push_back(one->number);
                add_stored(all, out, depth + 1);
            };
            for (const auto& pocket : inside.pockets)
                if (pocket.live() && !pocket->virtualPocket()) take(pocket->m_storage());
            for (const auto& grid : inside.grids)
                if (auto* all = grid.live() ? grid->allStored().get() : nullptr)
                    for (g::GridStorage_GridStored* one : *all)
                        if (one) take(one->storage());
        }
    }

    /// Where a bag is that something is in, as far up as it goes: also one that is in another bag.
    enum class Kept : u8 { Somewhere, OnMe, Lost };
    Kept kept(Thing thing, int depth = 0) {
        Assembly a;
        if (!thing || depth >= kBagInBag || !assemble(things, thing, a)) return Kept::Somewhere;
        if (left_behind(storable_of(a))) return Kept::Lost;
        g::IStorage* storage = storage_of(a);
        if (!storage) return Kept::Somewhere;
        if (worn_in(storage) >= 0) return Kept::OnMe;
        return kept(item_of(storage->GetParentStorable()), depth + 1);
    }

    /// GridStorage.Grabbed with the trigger: it takes one off a stack, stores the rest again, and then says of that that it is stored nowhere, for a stack of three and more has the same Storable as before. For the
    /// game that is harmless, its bag knows better. Here it would lie in the open and in the bag at once. So it is told where it is.
    g::IStorage* still_stored(const Assembly& a, g::Storable* stack) {
        if (!stack || a.pieces.empty() || !a.pieces[0].compound || !handful(a.pieces[0].compound) || il2::fast::active_in_hierarchy(a.pieces[0].compound->get_gameObject()) || COOP_MUT("the_rest_is_nowhere")) return nullptr;
        g::GridStorage* in = nullptr;
        things.each([&](Body& bag) {
            for (const auto& grid : anatomies.of(bag).grids)
                if (auto* all = !in && grid.live() ? grid->allStored().get() : nullptr)
                    for (g::GridStorage_GridStored* one : *all)
                        if (one && one->storage().storable.get() == stack) in = grid.live();
        });
        if (!in) return nullptr;
        stack->inStorage() = reinterpret_cast<g::IStorage*>(in);
        return stack->inStorage().get();
    }

    void back_into(const Anatomy& bag, g::Storable*);

    bool in_hand(Thing thing) {
        Assembly a;
        if (!assemble(things, thing, a)) return false;
        return has(local::hand(kLeft), a, things) || has(local::hand(kRight), a, things);
    }
};

Holding::Holding(Things& things, Rails& rails) : impl_(std::make_unique<Impl>(things, rails)) {}
Holding::~Holding() = default;

// ---- hands

void Holding::held(Hand h, std::vector<Thing>& out) {
    Impl& i = *impl_;
    g::Interactable* held = in(local::hand(h));
    if (!held || Grip::is_one(held)) return;
    if (g::CompoundRigidbody* compound = held->compound(); il2::alive(compound)) {
        if (handful(compound)) {
            for (g::VirtualRigidbody* child : *compound->childBodies())
                if (const Thing t = i.there(i.things.with_body(child))) out.push_back(t);
        } else if (const Thing t = i.item_of(compound); t && !i.is_his(t)) {
            out.push_back(t);
        }
        return;
    }
    const Thing thing = i.there(i.things.of(held));
    if (!thing || i.is_his(thing)) return;
    // A hand in an empty pocket of something that lies there does not hold that.
    if (held != i.things.find(thing)->interactable && il2::get_component<g::IStorage>(held)) return;
    out.push_back(thing);
}

EntityId Holding::handle_in(Hand h) {
    g::Interactable* held = in(local::hand(h));
    if (held)
        for (const auto& [item, handle] : impl_->handles)
            if (handle->is(held)) return item;
    return rep::kNoEntity;
}

bool Holding::grasping(Hand h) {
    // Who has died goes on pressing, and the game's own way into a hand (ForceGrab) does not ask whether he may take anything.
    if (local::player().there && !local::player().alive && !COOP_MUT("the_dead_take_things")) return false;
    g::InteractionHand* hand = local::hand(h);
    if (!hand || handle_in(h) != rep::kNoEntity) return false;
    g::Interactable* held = in(hand);
    // At the hat of somebody one can talk to a guest's hand has hold of his real head, and the hat takes its place.
    return (!held || Grip::is_one(held) || (enemies::waits_for_a_piece(h) && !COOP_MUT("the_hat_falls_at_his_feet"))) && pressed(h);
}

/// Not he opens it: he dies, he leaves, or it goes home. The game throws whatever leaves a hand, with the greatest of the last eight speeds that the hand has wanted for it. What could
/// not get where the hand was, because a wall was in the way or what the other hand has, has wanted some ten metres a second and more, and shot off through the room. Here it falls: with the
/// speed that it has, as the gun of a guard, and if something holds it up in this moment with that of his hand and his feet, for then the engine does not know how slow it is.
void Holding::open_hand(Hand h) {
    g::InteractionHand* hand = local::hand(h);
    if (!hand) return;
    g::Interactable* held = in(hand);
    g::Throwable* thrown = held ? held->get_throwable() : nullptr;
    if (!il2::alive(thrown) || COOP_MUT("dying_hands_throw")) return open(hand);
    thrown->ClearVelocityBuffer();
    const float behind = distance(il2::fast::position(held->get_transform()), hand->TargetItemPosition(false));
    float most = 0;
    if (g::VelocityEstimator* moves = hand->velocityEstimator(); il2::alive(moves)) most += length(moves->GetVelocityEstimate());
    g::Player* player = local::rig();
    if (g::RaycastCharacterController* legs = player ? player->_characterController().get() : nullptr; il2::alive(legs)) most += length(legs->get_Velocity());
    open(hand);
    if (behind < kHeldUp || COOP_MUT("it_flies_after_a_dead_hand")) return;
    g::Rigidbody* body = il2::alive(thrown) && !held->get_IsBeingHeld() ? thrown->get_Rigidbody() : nullptr;
    if (!il2::alive(body) || il2::fast::kinematic(body)) return;
    const Vec3 flies = il2::fast::velocity(body);
    if (const float share = most / std::max(length(flies), 1e-3f); share < 1) {
        il2::fast::set_velocity(body, flies * share);
        il2::fast::set_angular_velocity(body, il2::fast::angular_velocity(body) * share);
    }
}

bool Holding::put_in_hand(Hand h, Thing thing) {
    Impl& i = *impl_;
    g::InteractionHand* hand = local::hand(h);
    Assembly a;
    if (!hand || !i.things.find(thing) || !assemble(i.things, thing, a)) return false;
    if (has(hand, a, i.things)) return true;
    // Of an open gun with a sight on its barrel the gun is meant.
    size_t which = 0;
    for (const Body* item : a.items)
        for (size_t n = 0; n < a.pieces.size() && item->barrel; n++)
            if (a.pieces[n].compound ? a.pieces[n].compound == item->body->parent_backing() : a.pieces[n].single == item->body) which = n;
    const Assembly::Piece& piece = a.pieces[which];
    g::Transform* top = Assembly::top(piece);
    if (!il2::fast::active_in_hierarchy(top->get_gameObject())) return false;
    auto* whole = piece.compound ? piece.compound->interactable_backing().get() : il2::get_component<g::Interactable>(top);
    if (!whole)  // a rack of plates is held by its foot
        if (g::Throwable* t = Assembly::throwable(piece, i.anatomies)) whole = il2::get_component<g::Interactable>(t), top = t->get_transform();
    if (!il2::alive(whole) || !whole->get_isActiveAndEnabled()) return false;

    // One that has never been in a hand turns into it slowly.
    for (const Body* item : a.items)
        if (auto* gun = il2::get_component<g::TwoHandedAimingFirearm>(item->object.get())) gun->_filterStrength() = 0;
    const bool closed = pressed(h);
    // Where the hand is anyway, or where one takes hold of it when it comes out of a holster.
    const bool near = distance(il2::fast::position(top), il2::fast::position(hand->get_transform())) < kOutOfReach;
    auto* storable = near || !Assembly::throwable(piece, i.anatomies) ? nullptr : il2::get_component<g::Storable>(top);
    hand->ForceGrab(whole, storable ? storable->GetPreferredGrabPoint() : nullptr, g::InteractionHand_GrabInput::Generic);
    if (in(hand) != whole) {
        i.not_taken++;
        COOP_WARN("items: the hand does not take %s", il2::name_of(top).c_str());
        return false;
    }
    if (!closed && !COOP_MUT("open_hands_keep_nothing")) hand->doNotDrop().Set(kSticks);
    if (!near) {
        // The game puts what it pulls to a hand there at once, too.
        hand->grabInfo().easeIn = 1;
        const Pose from = il2::fast::pose(top), to{hand->TargetItemPosition(false), normalized(hand->TargetItemRotation(false))};
        if (finite(to)) i.rails.move(thing, to * relative(from, i.rails.pose(thing)));
    }
    // An open barrel weighs too much for its hinge in the first frame, and would swing shut.
    for (const Body* item : a.items)
        if (auto* joint = item->barrel.live() ? il2::get_component<g::VirtualJoint>(item->barrel.get()) : nullptr; joint && joint->get_isActiveAndEnabled() && il2::alive(joint->Joint_backing().get()))
            joint->UpdateMassScaling();
    return true;
}

// ---- pockets and bags

void Holding::in_slots(std::vector<Thing>& out) {
    Impl& i = *impl_;
    const auto take = [&](g::Pocket* pocket) {
        if (const Thing t = i.item_of(pocket->m_storage().storable.get())) out.push_back(t);
    };
    if (g::Pocket* pocket = sling()) take(pocket);
    i.each_worn([&](Anatomy& clothes) {
        for (const auto& pocket : clothes.pockets)
            if (pocket.live() && !pocket->virtualPocket()) take(pocket);
    });
}

/// The game asks each of them whether it takes the thing: how large it is, whether something is in there or locked to it.
bool Holding::put_on_him(Thing thing) {
    Impl& i = *impl_;
    Assembly a;
    if (!i.things.find(thing) || !assemble(i.things, thing, a)) return false;
    g::Storable* stored = storable_of(a);
    if (!stored) return false;
    const auto in = [&] { return stored->inStorage().get() != nullptr; };
    const auto try_pocket = [&](g::Pocket* pocket) {
        if (!in() && il2::alive(pocket) && pocket->CanStore(stored, true)) pocket->Store(stored, false, true, false);
    };
    const auto pockets_of = [&](Anatomy& one) {
        for (const auto& pocket : one.pockets)
            if (pocket.live() && !pocket->virtualPocket()) try_pocket(shown_by(i.things, i.anatomies, pocket));
    };
    const auto grids_of = [&](Anatomy& one) {
        for (const auto& grid : one.grids)
            if (!in() && grid.live()) grid->DumpStore(stored, false, 0, 0);
    };
    try_pocket(sling());
    i.each_worn(pockets_of);
    i.each_worn(grids_of);
    // The belt that he has just taken off.
    std::vector<Thing> in_hands;
    for (Hand h : {kLeft, kRight})
        if (!COOP_MUT("a_belt_in_his_hand_has_no_holsters")) held(h, in_hands);
    for (Thing t : in_hands)
        if (Anatomy& one = i.anatomies.of(*i.things.find(t)); t != thing) pockets_of(one), grids_of(one);
    return in();
}

Spot Holding::where(Thing thing) {
    Impl& i = *impl_;
    Spot spot;
    Body* item = i.things.find(thing);
    if (!item) return spot;
    if (g::Round* round = i.anatomies.of(*item).round.live(); round && round->roundData() && round->roundData()->fired() && !COOP_MUT("spent_cases_count")) {
        spot.in = Spot::In::Nothing;
        return spot;
    }
    if (g::StoreBox* box = i.anatomies.of(*item).box.live(); box && box->purchasable() && !box->purchased() && il2::alive(box->store().get())) {
        spot.store = u8(stores::number(box->store()));
        if (spot.store) spot.goods = stores::common(spot.store) ? Spot::Goods::Common : Spot::Goods::Own;
    }
    assemble(i.things, thing, i.asked);
    g::Storable* stored = storable_of(i.asked);
    g::IStorage* storage = stored ? stored->inStorage().get() : nullptr;
    if (!storage) storage = i.still_stored(i.asked, stored);
    i.add_tie(i.asked, spot);
    if (!storage) {
        spot.in = i.worn(i.asked) ? Spot::In::Private : Spot::In::Open;
        return spot;
    }
    if (left_behind(stored)) {
        spot.in = Spot::In::Nothing;
        return spot;
    }
    spot.in = Spot::In::Private;
    if (worn_in(storage) >= 0) {
        spot.on_me = true;
        return spot;
    }
    auto* pocket = il2::try_cast<g::Pocket>(storage);
    g::Storable* bag = storage->GetParentStorable();
    int slot = -1;
    if (pocket && pocket == sling()) slot = local::kShoulder;
    else if (pocket && il2::alive(bag)) slot = worn_in(bag->inStorage());
    if (slot < 0) {
        spot.inside = i.item_of(bag);
        const Impl::Kept kept = i.kept(spot.inside);
        spot.on_me = kept == Impl::Kept::OnMe;
        if (kept == Impl::Kept::Lost) spot = {Spot::In::Nothing};
        return spot;
    }
    Pose world;
    if (!seen_in_pocket(shown_by(i.things, i.anatomies, pocket, &spot.pocket), stored, world, spot.scale)) world = local::slot_pose(slot);
    spot.in = Spot::In::Slot;
    spot.slot = u8(slot);
    // Of the one that was asked for, and not of what it is joined to.
    const Pose top = il2::fast::pose(stored->get_transform());
    const Pose beside = relative(top, il2::fast::pose(item->transform.get()));
    world = world * Pose{beside.p * spot.scale, beside.q};
    spot.pose = relative(local::slot_pose(slot), world);
    spot.copies = pocket->m_spawnLocked() && g::Pocket::SpawnLockAllowed();
    return spot;
}

void Holding::stored_in(Thing thing, std::vector<Thing>& out) {
    impl_->things.group(thing, impl_->joined);
    impl_->add_stored(impl_->joined, out, 0);
}

bool Holding::irreplaceable(Thing thing) {
    const Body* item = impl_->things.find(thing);
    return item && impl_->anatomies.of(*item).irreplaceable;
}

bool Holding::card(Thing thing) {
    const Body* item = impl_->things.find(thing);
    return item && impl_->anatomies.of(*item).card;
}

bool Holding::is_bag(Thing thing) {
    const Body* item = impl_->things.find(thing);
    return item && impl_->anatomies.of(*item).bag.live() != nullptr;
}

void Holding::take_away(Thing thing) {
    Impl& i = *impl_;
    Body* item = i.things.find(thing);
    Assembly a;
    if (!item || !assemble(i.things, thing, a)) return;
    // What else the hand has stays in it.
    if (storage_of(a) == nullptr && out_of_handful(i.anatomies, *item)) assemble(i.things, thing, a);
    out_of_hands(a, i.things);
    if (!out_of_storage(i.things, i.anatomies, a)) i.stuck_fast++;
    i.rails.loosen(thing);
}

/// The game has put the root of what came out of a grid where its picture was: in the grid that is nearest to that it goes back into its cell, and lies there as before.
void Holding::Impl::back_into(const Anatomy& bag, g::Storable* stored) {
    const Vec3 at = il2::fast::position(stored->get_transform());
    g::GridStorage* nearest = nullptr;
    float least = 1e9f;
    for (const auto& one : bag.grids) {
        g::GridStorage* grid = one.live();
        if (!grid) continue;
        const Vec3 p = grid->get_transform()->InverseTransformPoint(at);
        const g::Vector2Int n = grid->gridSize();
        const float half = grid->cellSize() / 2, d = std::max(0.0f, std::fabs(p.x) - half * float(n.m_X)) + std::max(0.0f, std::fabs(p.y) - half * float(n.m_Y)) + std::fabs(p.z);
        if (d < least) least = d, nearest = grid;
    }
    if (nearest && !COOP_MUT("it_goes_back_to_the_first_free_cell")) nearest->Store(stored, false, false, false);
    for (const auto& one : bag.grids)
        if (!stored->inStorage() && one.live()) one->DumpStore(stored, false, 0, 0);
    auto* in = stored->inStorage() ? il2::try_cast<g::GridStorage>(stored->inStorage().get()) : nullptr;
    auto* all = in ? in->allStored().get() : nullptr;
    for (int n = 0; all && n < all->size(); n++) {
        g::GridStorage_GridStored* one = (*all)[n].get();
        if (!one || one->storage().storable.get() != stored || one->alignLerp() >= 1 || !il2::alive(one->proxy())) continue;
        g::Transform* picture = one->proxy()->get_transform();
        const float large = one->alignTargetScl();
        picture->set_localPosition(one->alignTargetPos());
        picture->set_localRotation(one->alignTargetRot());
        picture->set_localScale({large, large, large});
        one->alignLerp() = 1;
    }
}

/// A stack comes out of a grid as a whole, and is one until the end of the frame. Only these go back: what else is in it stays outside.
void Holding::put_into(Thing bag, const std::vector<Thing>& all) {
    Impl& i = *impl_;
    const Body* holder = i.things.find(bag);
    if (!holder) return;
    const Anatomy& inside = i.anatomies.of(*holder);
    for (Thing t : all) {
        Assembly a;
        Body* item = i.things.find(t);
        if (!item || !assemble(i.things, t, a)) continue;
        if (g::CompoundRigidbody* stack = item->body ? item->body->parent_backing().get() : nullptr; handful(stack) && il2::fast::active_in_hierarchy(stack->get_gameObject()) && !COOP_MUT("it_goes_back_with_the_others")) {
            std::vector<Thing> others;
            for (g::VirtualRigidbody* child : *stack->childBodies())
                if (const Thing one = i.there(i.things.with_body(child)); one && std::find(all.begin(), all.end(), one) == all.end()) others.push_back(one);
            for (Thing one : others) out_of_handful(i.anatomies, *i.things.find(one));
            if (!assemble(i.things, t, a)) continue;  // of two the last one is for itself now
        }
        if (g::Storable* stored = storable_of(a); stored && !stored->inStorage()) i.back_into(inside, stored);
    }
}

/// GridStorage.Grabbed, without the hand.
bool Holding::take_one_off(Thing first) {
    Impl& i = *impl_;
    const Body* item = i.things.find(first);
    g::CompoundRigidbody* compound = item && item->body ? item->body->parent_backing().get() : nullptr;
    g::MultiGrabInstance* stack = handful(compound);
    Assembly a;
    if (!stack || !assemble(i.things, first, a)) return false;
    g::Storable* stored = storable_of(a);
    auto* grid = stored && stored->inStorage() ? il2::try_cast<g::GridStorage>(stored->inStorage().get()) : nullptr;
    auto* all = stack->children().get();
    if (!grid || !all || all->size() < 2) return false;
    g::Throwable* own = item->body->get_throwable();
    g::Storable* other = nullptr;
    for (int n = 0; n < all->size(); n++)
        if (g::Throwable* one = (*all)[n].get(); one != own) other = one->get_Storable();
    const bool pair = all->size() == 2;
    grid->Remove(stored);
    if (!out_of_handful(i.anatomies, *item)) return false;
    // Of two the second one is for itself now, and lies there alone.
    g::Storable* rest = pair ? other : stored;
    if (!il2::alive(rest)) return true;
    grid->Store(rest, false, false, false);
    if (!rest->inStorage()) grid->DumpStore(rest, false);
    return true;
}

bool Holding::unstack(Thing thing) {
    Impl& i = *impl_;
    const Body* item = i.things.find(thing);
    Assembly a;
    if (!item || !item->body || !handful(item->body->parent_backing()) || !assemble(i.things, thing, a) || !storage_of(a) || COOP_MUT("stacks_come_apart_in_there")) return false;
    take_away(thing);
    return true;
}

// ---- how it moves

void Holding::late() {
    Impl& i = *impl_;
    g::Player* player = local::rig();
    if (!player) {
        i.rig = 0;
        return;
    }
    const double now = il2::fast::realtime();
    const Pose at = il2::fast::pose(player->get_transform());
    if (const u32 rig = local::player().rig; rig != i.rig) {
        i.rig = rig;
    } else {
        const float way = distance(at.p, i.stood.p), dt = clamp(float(now - i.looked), 0.001f, 0.1f);
        if (angle_between(at.q, i.stood.q) > (COOP_MUT("every_turn_is_a_jump") ? 0.01f : kStep) || (way > kLeap && way > kLeapSpeed * dt && !COOP_MUT("nobody_teleports"))) i.leaps++;
    }
    i.stood = at;
    i.looked = now;
    if (i.told.size() > 200) std::erase_if(i.told, [&](const auto& e) { return !i.things.find(e.first); });
}

bool Holding::jumped(Thing thing) {
    Impl& i = *impl_;
    Impl::Told& told = i.told[thing];
    const bool since = i.looked - told.at < kForgotten && told.leaps != i.leaps, by_itself = std::exchange(told.by_itself, false);
    told = {i.leaps, i.looked};
    if (by_itself) return true;
    if (!since) return false;
    return i.in_hand(thing) || COOP_MUT("all_things_jump");
}

void Holding::has_jumped(Thing thing) { impl_->told[thing].by_itself = true; }

// ---- what others have

void Holding::set_handle(EntityId item, u16 def, const Pose& at, const Place* on, Vec3 moved, Thing like) {
    auto& handle = impl_->handles[item];
    if (!handle) handle = std::make_unique<Grip>(def, nullptr);
    // All boxes have one definition, and each is as large as what is in it.
    if (const Body* real = like ? impl_->things.find(like) : nullptr)
        if (g::StoreBox* box = impl_->anatomies.of(*real).box.live()) handle->size_like(box->BoxSize_backing());
    const bool enemys = on && on->at_enemy();
    handle->be_like_the_real_one(enemys);
    handle->hangs(enemys ? nullptr : on, moved);
    handle->place(at);
}

void Holding::lock_pocket(const Place& p, u16 def, Vec3 moved) {
    // A handle would say what hangs in there, and that has none.
    const Size* size = p.kind == Place::Kind::Slot && !COOP_MUT("locked_holsters_look_empty") ? size_of(def) : nullptr;
    if (size) impl_->circles.full(p, p.pose.point(size->hook * p.scale), moved, false);
    if (!size || !p.locked()) impl_->circles.lock(p.tied.who, p.tied.at, p.tied.pocket);
}

void Holding::show_pockets(float dt) {
    Impl& i = *impl_;
    for (const auto& [item, handle] : i.handles) handle->fill(i.circles);
    i.circles.show(dt);
    for (const auto& [item, handle] : i.handles) handle->reach_around(i.circles);
}

void Holding::hide_pockets() { impl_->circles.clear(); }

void Holding::no_handle(EntityId item) { impl_->handles.erase(item); }

void Holding::clear() {
    Impl& i = *impl_;
    for (const auto& [item, handle] : i.handles) handle->forget();
    i.handles.clear();
    i.circles.forget();
    i.told.clear();
    i.rig = 0;
}

void Holding::numbers(std::string& line) const {
    if (!impl_->handles.empty()) line += ", handles " + std::to_string(impl_->handles.size());
    if (const int n = impl_->circles.count()) line += ", pockets " + std::to_string(n);
    if (impl_->not_taken) line += ", not taken by a hand " + std::to_string(impl_->not_taken);
    if (impl_->stuck_fast) line += ", stuck in a pocket " + std::to_string(impl_->stuck_fast);
}

}  // namespace coop::items
