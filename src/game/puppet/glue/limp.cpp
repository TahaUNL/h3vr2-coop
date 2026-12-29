#include "gen/Footlong/AIManager.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/MeleeBlade.hpp"
#include "gen/Footlong/MeleeBlade_Cut.hpp"
#include "gen/Footlong/MeleeWeapon.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigBody_EBodyState.hpp"
#include "gen/Footlong/SosigHands.hpp"
#include "gen/Footlong/SosigHands_Hand.hpp"
#include "gen/Footlong/SosigHoldable.hpp"
#include "gen/Footlong/SosigLink.hpp"
#include "gen/Footlong/SosigLink_CutState.hpp"
#include "gen/Footlong/Throwable.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Physics.hpp"
#include "gen/UnityEngine.PhysicsModule/QueryTriggerInteraction.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"

#include "game/puppet/glue/common.hpp"

#include "game/puppet/glue/limp.hpp"

#include <algorithm>

#include "base/mutation.hpp"
#include "game/puppet/puppet.hpp"

namespace coop::puppet::glue {

/// It fails alone: then the pictures push whoever is limp, and everything else of them goes on. What is given back is given back without asking it.
Feature g_limp{"puppets"};  // the same name for all: after a crash the mod looks for the feature by it

namespace {

constexpr i32 kPlayers = 1 << kLayerOfPlayers;
constexpr float kClear = 0.1f;  // metres between him and a picture: what he wears is thicker than he is

/// f(SosigLink&, root of the body that it is one with: with a helmet or a pack that is another object) for every link that is still there.
template <class F>
void each_link(::game::SosigBody* body, F&& f) {
    auto* links = body->links().get();
    for (i32 i = 0; links && i < links->size(); i++) {
        ::game::SosigLink* link = (*links)[i];
        if (!il2::alive(link) || link->IsExploded_backing()) continue;
        ::game::Interactable* handle = link->get_Interactable();
        ::game::Interactable* root = il2::alive(handle) ? handle->get_Root() : nullptr;
        if (il2::alive(root)) f(*link, *root);
    }
}

/// All that is solid of it lets the pictures pass, and is one of these parts from now on.
void lets_pass(const il2::Object* thing, std::vector<il2::Handle<::game::Collider>>& parts) {
    for (::game::Collider* c : *il2::get_components<::game::Collider>(thing, il2::kChildren | il2::kInactiveToo)) {
        if (c->get_isTrigger()) continue;
        parts.emplace_back(c);
        if (!COOP_MUT("the_limp_are_pushed_about")) let_players_pass(c, Passes::Limp, true);
    }
}

/// f(what he has in a hand, or a weapon of which a blade sticks in him). For every frame: only fields are read.
template <class F>
void each_on(::game::SosigBody* body, F&& f) {
    if (::game::SosigHands* hands = body->hands(); il2::alive(hands) && !COOP_MUT("his_gun_is_no_part_of_him"))
        for (::game::SosigHands_Hand* hand : {hands->leftHand().get(), hands->rightHand().get()})
            if (::game::SosigHoldable* thing = hand ? hand->Holding_backing().get() : nullptr; il2::alive(thing)) f(thing);
    auto* links = body->links().get();
    for (i32 i = 0; links && i < links->size(); i++) {
        ::game::SosigLink* link = (*links)[i];
        auto* cuts = il2::alive(link) && !COOP_MUT("a_knife_in_him_is_pushed") ? link->cutStates().get() : nullptr;
        if (!cuts || cuts->size() == 0) continue;
        for (const auto [cut, state] : *cuts) {
            ::game::MeleeBlade* blade = cut->blade();
            if (::game::MeleeWeapon* weapon = il2::alive(blade) ? blade->weapon().get() : nullptr; il2::alive(weapon)) f(weapon);
        }
    }
}

bool on_his_feet(::game::SosigBody* body) {
    return body->BodyState_backing() == ::game::SosigBody_EBodyState::InControl &&
           (!body->isRecoveringFromBallisticState() || COOP_MUT("he_is_solid_while_he_gets_up"));
}

/// By a hand of my player, or of a guest: for that one the host writes down the same (Real::note_held).
bool held(::game::SosigBody* body) {
    bool is = false;
    each_link(body, [&](::game::SosigLink&, ::game::Interactable& root) {
        ::game::Throwable* thrown = is ? nullptr : root.get_throwable();
        is |= il2::alive(thrown) && thrown->SelfOrJointedHeld();
    });
    return is && !COOP_MUT("he_is_solid_in_a_hand");
}

bool met(::game::SosigBody* body) {
    bool is = false;
    each_link(body, [&](::game::SosigLink& link, ::game::Interactable&) {
        const Pose at = il2::fast::pose(link.get_transform());
        is = is || ::game::Physics::CheckCapsule(at.point({0, kLinkCore, 0}), at.point({0, -kLinkCore, 0}), kLinkRadius + kClear, kPlayers,
                                                 ::game::QueryTriggerInteraction::Ignore);
    });
    return is && !COOP_MUT("he_is_solid_around_a_player");
}

}  // namespace

void Limp::falls(::game::SosigBody* body) {
    if (!il2::alive(body) || body->BodyState_backing() == ::game::SosigBody_EBodyState::InControl) return;
    if (std::ranges::any_of(all_, [&](const One& one) { return one.body.get() == body; })) return;
    One& one = all_.emplace_back();
    one.body = body;
    each_link(body, [&](::game::SosigLink&, ::game::Interactable& root) { lets_pass(&root, one.parts); });
}

void Limp::find() {
    auto* manager = standing<::game::AIManager>();
    auto* people = manager && !COOP_MUT("who_lay_there_before_is_forgotten") ? manager->sosigs().get() : nullptr;
    for (i32 i = 0; people && i < people->size(); i++)
        if (::game::Sosig* one = (*people)[i]; il2::alive(one)) falls(one->body());
}

void Limp::look_at_what_hangs_on(One& one, ::game::SosigBody* body) {
    for (Hung& it : one.hung) it.still = false;
    each_on(body, [&](auto* thing) {
        for (Hung& it : one.hung)
            if (it.thing.get() == thing) return void(it.still = true);
        ::game::Rigidbody* its = thing->get_Rigidbody();
        if (il2::alive(its)) lets_pass(its, one.hung.emplace_back(Hung{thing, {}}).parts);
    });
    std::erase_if(one.hung, [](const Hung& it) {
        if (it.still || COOP_MUT("what_he_drops_is_his")) return false;
        meets_again(it.parts);
        return true;
    });
}

void Limp::meets_again(const Parts& parts) {
    for (const auto& part : parts)
        if (::game::Collider* c = part.live()) let_players_pass(c, Passes::Limp, false);
}

void Limp::meets_again(const One& one) {
    meets_again(one.parts);
    for (const Hung& it : one.hung)
        if (!COOP_MUT("his_gun_is_never_solid_again")) meets_again(it.parts);
}

void Limp::look() {
    for (size_t i = 0; i < all_.size();) {
        ::game::SosigBody* body = all_[i].body.live();
        // When the game has taken him away what he has lost lies there by itself.
        bool over = !body;
        const bool known = !body || guard(g_limp, "whether somebody stands again", [&] {
            look_at_what_hangs_on(all_[i], body);
            over = on_his_feet(body) && !held(body) && !met(body) && !COOP_MUT("he_is_never_solid_again");
        });
        if (known && !over) {
            i++;
            continue;
        }
        const One done = std::move(all_[i]);
        all_.erase(all_.begin() + std::ptrdiff_t(i));
        // Nobody looks at him any more, also when this look has failed or this has stopped. He must not stay like this for good.
        if (known || !COOP_MUT("stopped_it_gives_nobody_back")) try_to("somebody is solid again", [&] { meets_again(done); });
    }
}

void Limp::give_back() {
    for (const One& one : std::exchange(all_, {})) try_to("give back who is limp", [&] {
            if (!COOP_MUT("the_limp_stay_as_they_are")) meets_again(one);
        });
}

}  // namespace coop::puppet::glue
