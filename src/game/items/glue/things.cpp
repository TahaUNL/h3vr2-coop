// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.System/ExternalReference.hpp"
#include "gen/Footlong/BreachLoadingFirearm.hpp"
#include "gen/Footlong/BreakActionHingePhysical.hpp"
#include "gen/Footlong/CompoundRigidbody.hpp"
#include "gen/Footlong/DerringerLinearBarrel.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/SerializableObjectRoot.hpp"
#include "gen/Footlong/Storable.hpp"
#include "gen/Footlong/Throwable.hpp"
#include "gen/Footlong/VirtualJoint.hpp"
#include "gen/Footlong/VirtualRigidbody.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/il2.hpp"

#include "game/items/glue/things.hpp"

#include <algorithm>

#include "base/mutation.hpp"

namespace coop::items {

namespace g = ::game;

namespace {

constexpr int kSwept = 8;  // per frame

/// Null: it is part of no item, or it is what the game puts above a group.
g::SerializableObjectRoot* root_of(const il2::Object* any) {
    if (auto* root = il2::get_component_in_parent<g::SerializableObjectRoot>(any, true)) return root;
    // An open barrel is not below its gun.
    auto* joint = il2::get_component_in_parent<g::VirtualJoint>(any, true);
    g::VirtualRigidbody* gun = joint ? joint->_connectedVirtualBody().get() : nullptr;
    return il2::alive(gun) ? il2::get_component<g::SerializableObjectRoot>(gun) : nullptr;
}

/// What the game has joined this body to. Null: nothing.
g::CompoundRigidbody* above(const g::VirtualRigidbody* body) { return body ? const_cast<g::VirtualRigidbody*>(body)->parent_backing().get() : nullptr; }

/// The bodies in it are one thing, and not what only a hand holds together.
bool is_group(g::CompoundRigidbody* compound) {
    if (!il2::alive(compound) || !compound->childBodies()) return false;
    g::Throwable* throwable = compound->throwable_backing();
    return !throwable || !throwable->IsMultiGrab() || !il2::fast::active_in_hierarchy(compound->get_gameObject()) || COOP_MUT("handfuls_are_one");
}

}  // namespace

content::Index Things::definition_of(g::SerializableObjectRoot* root) { return content::index_of(il2::to_utf8(root->_itemDef()._refId)); }

void Things::name_after(g::GameObject* object, g::ItemDef* definition) {
    auto* root = il2::alive(object) ? il2::get_component<g::SerializableObjectRoot>(object) : nullptr;
    const content::Index is = root ? content::index_of(definition) : content::kNone;
    // One out of another pack that says it is one of the game's would be saved as that.
    if ((is == content::kNone && (!root || !content::only_here(definition))) || COOP_MUT("the_knife_is_a_club")) return;
    if (const content::Index says = definition_of(root); says == is || says == content::kNone) return;
    const g::ExternalReference name = definition->RefId();
    auto& of = root->_itemDef();
    of._refId = name._refId;
    of._moduleName = name._moduleName;
    of._objectPath = name._objectPath;
    of._cachedAsset = definition;
}

/// The gun is asked, and not looked through: closed its barrel is joined to it, open it stands at the top of the scene or hangs
/// below a sight. Of all guns of the game only those that break open and the one that is pushed open have a body for it.
g::VirtualRigidbody* Things::barrel_of(g::GameObject* object) {
    auto* gun = il2::get_component<g::BreachLoadingFirearm>(object);
    if (!gun || COOP_MUT("barrels_are_strangers")) return nullptr;
    g::VirtualRigidbody* barrel = nullptr;
    if (g::BreakActionHingePhysical* hinge = gun->breakActionHinge(); hinge && il2::alive(hinge->joint().get())) barrel = hinge->barrelBody();
    else if (g::DerringerLinearBarrel* slide = gun->derringerLinearBarrel(); slide && slide->usePhysicsJoint()) barrel = slide->barrelPhysicsBody();
    if (!il2::alive(barrel) || (COOP_MUT("barrels_hang_below_guns") && !barrel->get_transform()->IsChildOf(object->get_transform()))) return nullptr;
    return barrel;
}

Thing Things::of(g::GameObject* any) const { return of(static_cast<const il2::Object*>(any)); }

Thing Things::of(const il2::Object* any) const {
    if (!il2::alive(any)) return 0;
    if (const g::SerializableObjectRoot* root = root_of(any)) {
        const auto it = by_root_.find(root);
        return it == by_root_.end() ? 0 : it->second;
    }
    auto* compound = il2::get_component_in_parent<g::CompoundRigidbody>(any, true);
    if (!compound || !compound->childBodies()) return 0;
    if (const Thing leads = with_body(leads_in(compound))) return leads;
    for (const g::VirtualRigidbody* child : *compound->childBodies())
        if (const Thing thing = with_body(child)) return thing;
    return 0;
}

bool Things::there(const Body& body) { return !body.going && il2::alive(body.object.get()); }

Body* Things::find_going(Thing thing) {
    const auto it = all_.find(thing);
    return it != all_.end() && il2::alive(it->second->object.get()) ? it->second.get() : nullptr;
}

Body* Things::find(Thing thing) {
    Body* body = find_going(thing);
    return body && !body->going ? body : nullptr;
}

/// The game's root of what is joined; but on an open barrel that is the sight that came last, and the gun is what counts. And it can be one that is not in there any more: when the trigger takes
/// the first round of a stack out of a pocket the game puts the rest back and goes on calling it by that one.
const g::VirtualRigidbody* Things::leads_in(g::CompoundRigidbody* compound) const {
    const g::VirtualRigidbody *root = compound->root(), *first = nullptr;
    bool in_there = COOP_MUT("a_stack_is_called_by_what_is_gone");
    for (const g::VirtualRigidbody* child : *compound->childBodies()) {
        if (const auto it = by_body_.find(child); it != by_body_.end() && all_.at(it->second)->barrel.get() == child && !COOP_MUT("sights_lead_open_guns")) return child;
        if (!first) first = child;
        in_there |= child == root;
    }
    return in_there ? root : first;
}

Thing Things::with_body(const g::VirtualRigidbody* body) const {
    const auto it = by_body_.find(body);
    return it == by_body_.end() ? 0 : it->second;
}

Body& Things::add(g::GameObject* object) {
    auto* root = il2::get_component<g::SerializableObjectRoot>(object);
    if (!root) il2::fail("%s is no item", il2::name_of(object).c_str());
    if (const auto known = by_root_.find(root); known != by_root_.end()) return *all_.at(known->second);
    auto body = std::make_unique<Body>();
    body->number = ++last_;
    body->def = definition_of(root);
    body->object = object;
    body->transform = object->get_transform();
    body->root = root;
    body->body = il2::get_component<g::VirtualRigidbody>(object);
    body->storable = il2::get_component<g::Storable>(object);
    body->interactable = il2::get_component<g::Interactable>(object);
    body->barrel = barrel_of(object);
    nameless_ |= body->def == content::kNone && content::ready();
    by_root_[root] = body->number;
    if (body->body) by_body_[body->body.get()] = body->number;
    if (body->barrel) by_body_[body->barrel.get()] = body->number;
    return *(all_[body->number] = std::move(body));
}

bool Things::only_here(const Body& body) {
    if (!more() || COOP_MUT("he_tells_of_what_nobody_knows")) return false;
    if (body.told != content::kNone) return false;
    if (strange(body)) return true;
    // In a stack each one is what it is, and which of them leads is chance.
    if (const g::CompoundRigidbody* joined = above(body.body.get()); joined && !COOP_MUT("a_stack_is_what_its_first_is"))
        if (g::Throwable* all = const_cast<g::CompoundRigidbody*>(joined)->throwable_backing(); all && all->IsMultiGrab()) return false;
    group(body.number, joined_);
    return !joined_.empty() && joined_[0] != &body && strange(*joined_[0]);
}

void Things::forget(Thing thing) {
    const auto it = all_.find(thing);
    if (it == all_.end()) return;
    by_root_.erase(it->second->root.get());
    by_body_.erase(it->second->body.get());
    by_body_.erase(it->second->barrel.get());
    all_.erase(it);
}

Body& Things::note(g::GameObject* root, Origin origin, u64 key, Thing from) {
    Body& body = add(root);
    body.birth = {body.number, body.def, origin, key, from};
    body.stood = true;
    born.push_back(body.birth);
    return body;
}

void Things::comes_from(Body& body, Origin origin) {
    body.birth.origin = origin;
    for (Born& b : born)
        if (b.thing == body.number) b.origin = origin;
}

void Things::start_anew() {
    born.clear();
    made.clear();
    turn_.clear();
    building = false;
    std::vector<Thing> gone;
    for (const auto& [thing, body] : all_) {
        if (!there(*body)) {
            if (!COOP_MUT("the_dead_are_kept")) gone.push_back(thing);
            continue;
        }
        body->birth.from = 0;
        if (body->birth.thing) born.push_back(body->birth);
    }
    for (Thing thing : gone) forget(thing);
    std::sort(born.begin(), born.end(), [](const Born& a, const Born& b) { return a.thing < b.thing; });
}

void Things::forget_all() {
    born.clear();
    made.clear();
    turn_.clear();
    building = false;
    by_root_.clear();
    by_body_.clear();
    all_.clear();
}

void Things::sweep() {
    if (turn_.empty())
        for (const auto& [thing, body] : all_) turn_.push_back(thing);
    for (int n = 0; n < kSwept && !turn_.empty(); n++) {
        const Thing thing = turn_.back();
        turn_.pop_back();
        if (!all_.count(thing) || find_going(thing)) continue;
        forget(thing);
        gone_++;
    }
}

void Things::group(Thing thing, std::vector<Body*>& out) {
    out.clear();
    Body* one = find(thing);
    if (!one) return;
    const auto take = [&](const g::VirtualRigidbody* child) {
        Body* body = child ? find(with_body(child)) : nullptr;
        if (body && std::find(out.begin(), out.end(), body) == out.end()) out.push_back(body);
    };
    if (g::CompoundRigidbody* compound = above(one->body); compound && is_group(compound)) take(leads_in(compound));
    if (out.empty()) out.push_back(one);
    // An open gun is in one compound at most, its barrel in another one. All that is in one of them says the same, so each is
    // looked through once.
    const g::CompoundRigidbody* seen[2] = {};
    for (size_t i = 0; i < out.size(); i++)
        for (const g::VirtualRigidbody* part : {out[i]->body.get(), out[i]->barrel.get()}) {
            g::CompoundRigidbody* compound = above(part);
            if (!compound || compound == seen[0] || compound == seen[1]) continue;
            seen[seen[0] ? 1 : 0] = compound;
            if (!is_group(compound)) continue;
            for (const g::VirtualRigidbody* child : *compound->childBodies()) take(child);
        }
}

}  // namespace coop::items
