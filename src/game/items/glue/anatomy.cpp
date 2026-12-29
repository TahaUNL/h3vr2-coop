// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/Bag.hpp"
#include "gen/Footlong/CompoundRigidbody.hpp"
#include "gen/Footlong/GridStorage.hpp"
#include "gen/Footlong/KeyItem.hpp"
#include "gen/Footlong/MeleeBlade.hpp"
#include "gen/Footlong/MultiGrabInstance.hpp"
#include "gen/Footlong/Pocket.hpp"
#include "gen/Footlong/Round.hpp"
#include "gen/Footlong/SecCard.hpp"
#include "gen/Footlong/SosigWearable.hpp"
#include "gen/Footlong/Stickable.hpp"
#include "gen/Footlong/StoreBox.hpp"
#include "gen/Footlong/Throwable.hpp"
#include "gen/Footlong/VirtualJoint.hpp"
#include "gen/Footlong/VirtualRigidbody.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "il2/fast.hpp"
#include "il2/il2.hpp"

#include "game/items/glue/anatomy.hpp"

#include <algorithm>

namespace coop::items {

namespace g = ::game;

namespace {

/// What the items of a definition can have.
enum Has : u16 { kLookedAt = 1, kStorage = 2, kBlades = 4, kPoint = 8, kBag = 16, kRound = 32, kClothes = 64, kKey = 128, kCard = 256, kBox = 512 };

constexpr il2::SearchFlags kAll = il2::kChildren | il2::kInactiveToo;
constexpr int kSwept = 8;   // per call
constexpr int kLooks = 12;  // some frames

template <class T>
void keep_all(std::vector<il2::Handle<T>>& out, const il2::Object* root) {
    for (T* one : *il2::get_components<T>(root, kAll)) out.emplace_back(one);
}

}  // namespace

Anatomy& Anatomies::of(const Body& item) {
    const auto [it, unknown] = all_.try_emplace(item.number);
    Anatomy& a = it->second;
    if (!unknown) return a;
    g::GameObject* root = item.object;
    u16& kind = kinds_[item.def];
    const bool first = !kind || item.def == content::kNone;
    const auto may_have = [&](Has what) { return first || (kind & what); };
    a.throwable = il2::get_component_in_children<g::Throwable>(root, true);
    if (item.barrel) a.joint = il2::get_component<g::VirtualJoint>(item.barrel.get());
    if (may_have(kStorage)) keep_all(a.pockets, root), keep_all(a.grids, root);
    if (may_have(kBlades)) keep_all(a.blades, root);
    if (may_have(kRound)) a.round = il2::get_component<g::Round>(root);
    if (may_have(kPoint)) a.stickable = il2::get_component<g::Stickable>(root);
    if (may_have(kBag)) a.bag = il2::get_component<g::Bag>(root);
    if (may_have(kClothes)) a.clothes = il2::get_component<g::SosigWearable>(root);
    if (may_have(kBox)) a.box = il2::get_component<g::StoreBox>(root);
    // A bag has such a script only as long as there is something in it that has one.
    if (may_have(kKey)) a.irreplaceable = !a.bag && il2::get_component<g::KeyItem>(root);
    if (may_have(kCard)) a.card = il2::get_component<g::SecCard>(root) != nullptr;
    if (!item.body) {
        a.plain = il2::get_component<g::Rigidbody>(root);
        if (!a.plain && a.throwable) {
            a.plain = il2::get_component<g::Rigidbody>(a.throwable.get());
            a.stand = a.throwable->get_transform();
            a.stood = relative(il2::fast::pose(item.transform.get()), il2::fast::pose(a.stand.get()));
        }
    }
    if (first)
        kind = u16(kLookedAt | (a.stores() ? kStorage : 0) | (!a.blades.empty() ? kBlades : 0) | (a.round ? kRound : 0) | (a.stickable ? kPoint : 0) | (a.bag ? kBag : 0) |
                  (a.clothes ? kClothes : 0) | (a.irreplaceable ? kKey : 0) | (a.card ? kCard : 0) | (a.box ? kBox : 0));
    return a;
}

void Anatomies::clear() {
    all_.clear();
    turn_.clear();
    loose_.clear();
}

void Anatomies::sweep(Things& things) {
    if (turn_.empty())
        for (const auto& [thing, a] : all_) turn_.push_back(thing);
    for (int n = 0; n < kSwept && !turn_.empty(); n++) {
        if (!things.find_going(turn_.back())) all_.erase(turn_.back());
        turn_.pop_back();
    }
}

g::Rigidbody* Assembly::body(const Piece& p, Anatomies& anatomies) {
    g::Rigidbody* body = p.compound ? p.compound->_rigidbody().get() : p.single ? p.single->localRigidbody().get() : anatomies.of(*p.plain).plain.get();
    return il2::alive(body) ? body : nullptr;
}

g::Transform* Assembly::top(const Piece& p) {
    return p.compound ? p.compound->get_transform() : p.single ? p.single->get_transform() : p.plain->transform.get();
}

g::Throwable* Assembly::throwable(const Piece& p, Anatomies& anatomies) {
    g::Throwable* t = p.compound ? p.compound->throwable_backing().get() : p.single ? p.single->get_throwable() : anatomies.of(*p.plain).throwable.get();
    return il2::alive(t) ? t : nullptr;
}

bool Assembly::has(const g::VirtualRigidbody* body) const { return std::find(parts.begin(), parts.end(), body) != parts.end(); }

bool assemble(Things& things, Thing thing, Assembly& out) {
    out.items.clear();
    out.parts.clear();
    out.pieces.clear();
    Body* asked = things.find_going(thing);
    if (!asked) return false;
    if (!asked->body) {
        out.items.push_back(asked);
        out.pieces.push_back({nullptr, nullptr, asked});
        return true;
    }
    const auto add = [&](g::VirtualRigidbody* one) {
        g::CompoundRigidbody* compound = one->parent_backing();
        if (!il2::alive(compound)) {
            out.pieces.push_back({nullptr, one, nullptr});
            out.parts.push_back(one);
            return;
        }
        out.pieces.push_back({compound, nullptr, nullptr});
        if (handful(compound) && il2::fast::active_in_hierarchy(compound->get_gameObject())) {
            out.parts.push_back(one);
            return;
        }
        for (g::VirtualRigidbody* child : *compound->childBodies())
            if (il2::alive(child)) out.parts.push_back(child);
    };
    add(asked->body);
    // A gun and its open barrel lead to each other, whichever of them the asked item is joined to.
    for (size_t i = 0; i < out.parts.size(); i++) {
        Body* item = things.find_going(things.with_body(out.parts[i]));
        if (!item) continue;
        const bool barrel = item->body != out.parts[i];
        if (!barrel) out.items.push_back(item);
        g::VirtualRigidbody* other = barrel ? item->body.get() : item->barrel.get();
        if (il2::alive(other) && !out.has(other)) add(other);
    }
    return true;
}

void Anatomies::watch(g::VirtualRigidbody* body) { loose_.push_back({body, 0}); }

void Anatomies::revive() {
    std::erase_if(loose_, [](Loose& l) { return !l.body.live() || il2::alive(l.body->parent_backing().get()) || ++l.looks > kLooks; });
    for (const Loose& l : loose_)
        // The game makes one whenever somebody asks for it.
        if (!COOP_MUT("things_lose_their_bodies") && !il2::alive(l.body->localRigidbody().get()) && il2::fast::active_in_hierarchy(l.body->get_gameObject())) l.body->get_Rigidbody();
}

void Movable::note(g::VirtualRigidbody* body) { was_.emplace_back(body, body->_isKinematic()); }
Movable::~Movable() {
    for (const auto& [body, still] : was_) {
        if (!body.live()) continue;
        if (!COOP_MUT("dying_bodies_are_believed")) body->_isKinematic() = still;
        if (!il2::alive(body->parent_backing().get())) anatomies_.watch(body);
    }
}

g::MultiGrabInstance* handful(g::CompoundRigidbody* compound) {
    if (!il2::alive(compound)) return nullptr;
    g::Throwable* whole = compound->throwable_backing();
    if (!il2::alive(whole) || !whole->IsMultiGrab()) return nullptr;
    auto* of = whole->selfMultiGrab().get();
    return il2::alive(of) ? of : il2::get_component<g::MultiGrabInstance>(compound);
}

}  // namespace coop::items
