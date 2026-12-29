#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong/ContainerHingedLid.hpp"
#include "gen/Footlong/ContainerHingedLid_Latch.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/InteractionAphysical.hpp"
#include "gen/Footlong/InteractionHand.hpp"
#include "gen/Footlong/Items.hpp"
#include "gen/Footlong/LeverAphysical.hpp"
#include "gen/Footlong/LootPoint.hpp"
#include "gen/Footlong/SpawnedItem.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/HingeJoint.hpp"
#include "gen/UnityEngine.PhysicsModule/JointLimits.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"

#include "game/world/glue/hands.hpp"

#include "game/items/items.hpp"
#include "game/local_player.hpp"
#include "game/world/glue/survey.hpp"

namespace coop::world::glue {

namespace g = ::game;

namespace {

constexpr int kFollows = 30;  // frames after which the game has to know where a lid stands

bool in_a_hand(g::Interactable* i) {
    return il2::alive(i) && i->holdingHands() && i->holdingHands()->size() > 0;
}

g::LeverAphysical* lever_of(Thing* t) {
    return t && t->cls == Class::Lever && il2::alive(t->it.get()) ? static_cast<g::LeverAphysical*>(t->it.get()) : nullptr;
}

bool all_open(g::ContainerHingedLid* lid) {
    if (!lid->hasLatches() || !lid->latches()) return true;
    for (g::ContainerHingedLid_Latch* l : *lid->latches())
        if (l && !l->isOpen() && !COOP_MUT("one_latch_is_enough")) return false;
    return true;
}

}  // namespace

// ---- the scene

void Hands::scene_stands() {
    for (size_t i = 0; i < things_.all().size(); i++) {
        Thing& t = things_.all()[i];
        if (t.cls != Class::Crate || !il2::alive(t.it.get())) continue;
        run(parts_.hands, "a crate of the level", [&] {
            Crate c;
            c.root = static_cast<g::Transform*>(t.it.get())->get_gameObject();
            take_measure(c);
            crates_[int(i)] = std::move(c);
        });
    }
}

void Hands::clear() {
    for (auto& [number, c] : crates_) mod::work::cancel(c.job);
    crates_.clear();
    levers_.clear();
}

/// The lid turns about its hinge, which sits in its own origin.
void Hands::take_measure(Crate& c) {
    auto* lid = il2::get_component_in_children<g::ContainerHingedLid>(c.root.get(), true);
    g::HingeJoint* joint = lid ? lid->joint().get() : nullptr;
    if (!il2::alive(joint)) return;
    c.at = joint->get_transform();
    c.body = il2::get_component<g::Rigidbody>(joint);
    c.axis = normalized(joint->get_axis());
    g::JointLimits limits = joint->get_limits();
    c.from = limits.get_min();
    c.to = limits.get_max();
    // It can stand open already when this is a second look at the level.
    c.shut = il2::fast::local_rotation(c.at) * axis_angle(c.axis, -lerp(c.from, c.to, lid->OpenProgress_backing()) * kDegToRad);
    c.lid = lid;
}

// ---- in my hand, or shown

g::Interactable* Hands::handle_of(int number) {
    if (g::LeverAphysical* lever = lever_of(things_.get(number))) {
        g::InteractionAphysical* body = lever->lever();
        return il2::alive(body) ? body->Interactable_backing().get() : nullptr;
    }
    Crate* c = crate_of(number);
    return c && il2::alive(c->lid.get()) ? c->lid->interactable().get() : nullptr;
}

bool Hands::held(int number) {
    bool is = false;
    run(parts_.hands, "held", [&] { is = in_a_hand(handle_of(number)); });
    return is;
}

float Hands::where(int number) {
    float at = 0;
    run(parts_.hands, "where", [&] {
        if (g::LeverAphysical* lever = lever_of(things_.get(number))) {
            if (g::InteractionAphysical* body = lever->lever(); il2::alive(body)) at = body->position();
        } else if (Crate* c = crate_of(number); c && il2::alive(c->lid.get())) {
            at = c->lid->OpenProgress_backing();
        }
    });
    return std::isfinite(at) ? clamp01(at) : 0;
}

void Hands::drive(int number, float where) {
    run(parts_.hands, "move for somebody else", [&] {
        if (g::LeverAphysical* lever = lever_of(things_.get(number))) {
            g::InteractionAphysical* body = lever->lever();
            if (!il2::alive(body)) return;
            Lever& l = levers_[number];
            if (!l.driven) {
                // Between two frames its spring would pull it back. It clicks as it moves, but does nothing here.
                l.spring = std::exchange(body->springPower(), 0.0f);
                l.acts = std::exchange(lever->canActivate(), COOP_MUT("a_shown_lever_acts"));
                l.driven = true;
            }
            body->position() = where;
            body->velocity() = 0;
            return;
        }
        Crate* c = crate_of(number);
        if (!c || !il2::alive(c->at.get())) return;
        if (!c->driven) {
            if (il2::alive(c->body.get())) il2::fast::set_kinematic(c->body, true);
            c->driven = true;
        }
        // The game reads the angle of the hinge: from 5 % on the crate counts as open and puts out what is in it.
        const float turned = lerp(c->from, c->to, where) * (COOP_MUT("lids_open_downwards") ? -1.0f : 1.0f);
        il2::fast::set_local_rotation(c->at, c->shut * axis_angle(c->axis, turned * kDegToRad));
        if (std::fabs(where - c->asked) > 0.001f) {
            c->asked = where;
            c->frames = 0;
        } else if (++c->frames == kFollows && il2::alive(c->lid.get()) && std::fabs(c->lid->OpenProgress_backing() - where) > 0.1f) {
            COOP_WARN("world: a lid stands open by %.2f, but the game reads %.2f from its hinge", double(where), double(c->lid->OpenProgress_backing()));
        }
    });
}

void Hands::release(int number) {
    run(parts_.hands, "leave to the game", [&] {
        if (const auto it = levers_.find(number); it != levers_.end() && it->second.driven) {
            it->second.driven = false;
            g::LeverAphysical* lever = lever_of(things_.get(number));
            if (!lever) return;
            lever->canActivate() = it->second.acts;
            if (g::InteractionAphysical* body = lever->lever(); il2::alive(body)) body->springPower() = it->second.spring;
            return;
        }
        Crate* c = crate_of(number);
        if (!c || !c->driven) return;
        c->driven = false;
        // A gun case holds its lid for as long as a latch is shut.
        if (il2::alive(c->body.get()) && il2::alive(c->lid.get())) il2::fast::set_kinematic(c->body, !all_open(c->lid));
    });
}

void Hands::open_hand(int number) {
    run(parts_.hands, "open my hand", [&] {
        g::Interactable* i = handle_of(number);
        // Interactable.ForceDrop lets go with the first of two hands only.
        for (int n = 0; n < 2 && in_a_hand(i); n++) (*i->holdingHands())[0]->ForceDrop();
    });
}

// ---- latches

u8 Hands::latches(int number) {
    u8 open = 0;
    run(parts_.hands, "latches", [&] {
        Crate* c = crate_of(number);
        if (!c || !il2::alive(c->lid.get()) || !c->lid->hasLatches() || !c->lid->latches()) return;
        int n = 0;
        for (g::ContainerHingedLid_Latch* l : *c->lid->latches()) {
            if (l && l->isOpen() && n < 8) open |= u8(1 << n);
            n++;
        }
    });
    return open;
}

void Hands::open_latches(int number, u8 latches, bool) {
    run(parts_.hands, "open a latch", [&] {
        Crate* c = crate_of(number);
        if (!c || !il2::alive(c->lid.get()) || !c->lid->hasLatches() || !c->lid->latches()) return;
        g::ContainerHingedLid* lid = c->lid;
        int n = 0;
        for (g::ContainerHingedLid_Latch* l : *lid->latches()) {
            const bool wanted = l && n < 8 && (latches >> n & 1);
            n++;
            if (!wanted || l->isOpen()) continue;
            // What the game's coroutine leaves behind when a hand has done it.
            if (il2::alive(l->transform().get())) il2::fast::set_local_rotation(l->transform(), l->openRot());
            l->isOpen() = true;
            if (il2::alive(l->interactable().get())) l->interactable()->set_enabled(false);
        }
        if (!all_open(lid)) return;
        if (il2::alive(lid->interactable().get())) lid->interactable()->set_enabled(true);
        if (!c->driven && il2::alive(c->body.get())) il2::fast::set_kinematic(c->body, false);
    });
}

// ---- crates

CrateInfo Hands::crate(int number) {
    CrateInfo info;
    run(parts_.hands, "describe a crate", [&] {
        Crate* c = crate_of(number);
        if (!c || !il2::alive(c->root.get())) return;
        info.item = content::index_of(definition_of(c->root));
        info.at = il2::fast::pose(c->root->get_transform());
    });
    return info;
}

void Hands::build(int number, const CrateInfo& info) {
    remove(number);
    Crate& c = crates_[number];
    c.prefab = content::Prefab(content::Index(info.item));
    const float far = distance(info.at.p, local::player().eyes.p);
    c.job = mod::work::add(parts_.hands.feature, "build a crate", -far / 5, [this, number, info] { return step(number, info); });
    if (!c.job) c.given_up = true;
}

/// True: there is nothing more to do.
bool Hands::step(int number, const CrateInfo& info) {
    Crate* c = crate_of(number);
    if (!c) return true;
    g::ItemDef* definition = content::item(content::Index(info.item));
    if (!definition || c->prefab.failed()) {
        COOP_WARN("world: a crate of kind %d cannot be built", int(info.item));
        c->given_up = true;
        return true;
    }
    if (!c->prefab.ready()) return false;
    c->given_up = true;  // unless it comes out well
    {
        const items::MadeBy nobody(items::Origin::Nothing);
        c->root = g::Items::SpawnItem(definition, info.at.p, info.at.q);
    }
    if (!il2::alive(c->root.get())) return true;
    take_measure(*c);
    if (!COOP_MUT("his_lids_are_kicked")) items::put_there(c->root);
    c->made_at = il2::fast::frame_count();
    c->given_up = false;
    return true;
}

bool Hands::built(int number) {
    Crate* c = crate_of(number);
    if (!c || c->given_up) return true;
    // Its Start shuts the latches and takes down how they stand when they are open.
    return c->made_at >= 0 && il2::fast::frame_count() > c->made_at + 1;
}

void Hands::remove(int number) {
    Crate* c = crate_of(number);
    if (!c) return;
    mod::work::cancel(c->job);
    run(parts_.hands, "remove a crate", [&] { il2::destroy(c->root.get()); });
    crates_.erase(number);
}

void Hands::put_out_loot(int number) {
    run(parts_.hands, "put out what is in a crate", [&] {
        Crate* c = crate_of(number);
        if (!c || !il2::alive(c->root.get())) return;
        // The lid itself does that when it opens, and the game does it once. This is for a hinge that has not followed.
        for (g::LootPoint* p : *il2::get_components<g::LootPoint>(c->root.get(), il2::SearchFlags(il2::kChildren | il2::kInactiveToo)))
            if (!p->_hasSpawnedLoot()) p->SpawnLoot();
    });
}

}  // namespace coop::world::glue
