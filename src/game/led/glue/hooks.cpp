// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Damage/DamageSource.hpp"
#include "gen/Footlong/BluntHitSummary.hpp"
#include "gen/Footlong/BoltCatchReleaseTrigger.hpp"
#include "gen/Footlong/ConfirmHandMeatCoordinationQuest.hpp"
#include "gen/Footlong/CyclicBoltHandleSlapInteraction.hpp"
#include "gen/Footlong/DoorControlButton.hpp"
#include "gen/Footlong/HandCollider.hpp"
#include "gen/Footlong/MagazineReleaseTrigger.hpp"
#include "gen/Footlong/MeleeBlade.hpp"
#include "gen/Footlong/MeleeWeapon.hpp"
#include "gen/Footlong/RevolverEjectorTrigger.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigLink.hpp"
#include "gen/Footlong/Throwable.hpp"
#include "gen/Footlong/UpdateManager.hpp"
#include "gen/UnityEngine.CoreModule/Pose.layout.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Collision.hpp"
#include "gen/UnityEngine.PhysicsModule/ContactPoint.layout.hpp"
#include "gen/UnityEngine.PhysicsModule/ForceMode.hpp"
#include "gen/UnityEngine.PhysicsModule/PhysicsMaterial.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "il2/il2.hpp"

#include "game/led/glue/hooks.hpp"

#include "base/mutation.hpp"
#include "game/combat/combat.hpp"
#include "mod/module.hpp"

namespace coop::led::glue {

namespace g = ::game;
namespace app = mod::app;
using il2::Hook;
using il2::Order;

namespace {

/// MeleeWeapon.ExtraCollisionImpulse for the fist of everybody who has eaten Muscle Meat, my own player's too. The game pushes along the impulse of the contact, and whether that points at him
/// who is struck or at the fist depends on which of the two bodies the engine has made earlier. Alone the hand is older than every enemy, and he flies; with the mod now the one is and now
/// the other, and he was held where he stood. Here it is always away from the fist. A club is now older and now younger than he is alone, too, and he goes off or is held: that is as it was.
void throw_back(g::Collision* c, g::Rigidbody* self, float strength) {
    g::Rigidbody* he = c->get_rigidbody();
    if (!il2::alive(he) || !il2::alive(self) || !(strength > 1)) return;
    const float share = (strength - 1) / (he->get_mass() + self->get_mass());
    for (int i = 0, all = c->get_contactCount(); i < all; i++) {
        const g::ContactPoint at = c->GetContact(i);
        const Vec3 push = at.get_impulse() * share;
        he->AddForceAtPosition(dot(push, at.get_normal()) > 0 ? -push : push, at.get_point(), g::ForceMode::VelocityChange);
    }
}

}  // namespace

void Hooks::deals_with(Host::One* one) {
    if (one && !COOP_MUT("a_blow_is_heard_twice")) foreign_.emplace();
}

void Hooks::install() {
    // ---- the guest
    Hook<g::UpdateManager::M::RunFixedUpdates>::before(feature_, [this] {
        if (app::is_client()) guest_.steps();
    });
    Hook<g::UpdateManager::M::RunFixedUpdates>::after(feature_, [this](bool) {
        if (app::is_client()) guest_.stepped();
    });
    Hook<g::Throwable::M::OnHoldingCharacterInstantMove>::before(feature_, [this](g::Throwable* self, g::Pose& from, g::Pose& to) {
        if (app::is_client()) guest_.leaps(self, {from.position, from.rotation}, {to.position, to.rotation});
    });
    Hook<g::Throwable::M::HoldingPhysicsStop>::after(feature_, [this](g::Throwable* self, bool) {
        if (app::is_client()) guest_.opens(self);
    });
    if (COOP_MUT("a_led_blade_is_nobodys")) return;

    // ---- the host: all ways to a stab and to a blow ask this
    Hook<g::MeleeWeapon::M::IsBeingUsedByPlayer>::after(feature_, [this](g::MeleeWeapon* self, bool& used, bool) {
        // What is thrown the game takes for its own player's by itself, also while it is to reckon without anybody.
        if (const Host::Striker he = host_.striker(self)) used = (he.leads || used) && (!plain_ || COOP_MUT("what_he_throws_strikes_twice_as_hard"));
    });
    Hook<g::MeleeWeapon::M::GetDamageSource>::after(feature_, [this](g::MeleeWeapon* self, g::DamageSource& source, bool) {
        const Host::Striker he = host_.striker(self);
        if (!he || COOP_MUT("the_host_has_struck_him")) return;
        const g::DamageSource with = source;
        source = combat::attacker(he.who);
        if (source.entity.Index == 0 && source.entity.Version == 0) source = combat::bare_hand(he.who);  // he has left, and nobody stands for him any more: that one is known by its words
        source.weaponName = with.weaponName;
    });
    // The game takes the strength of its own player. So it reckons without anybody, and what the guest can is added, by the same formulas.
    Hook<g::MeleeWeapon::M::GetCutEffectivenessMultiplier>::before(feature_, [this](g::MeleeWeapon* self) { plain_ = host_.striker(self) && !COOP_MUT("it_strikes_with_the_hosts_arm"); });
    Hook<g::MeleeWeapon::M::GetCutEffectivenessMultiplier>::after(feature_, [this](g::MeleeWeapon* self, float& much, bool) {
        const Host::Striker he = std::exchange(plain_, false) ? host_.striker(self) : Host::Striker{};
        if (!he) return;
        const Powers& p = he.arm;
        much *= (p.meat > 0 ? p.meat + 1 : 1) * p.weight * self->playerDamageMultiplier();
    });
    Hook<g::MeleeWeapon::M::GetBluntDamageMultiplier>::before(feature_, [this](g::MeleeWeapon* self, g::Collider*&, float&, float&) { plain_ = host_.striker(self) && !COOP_MUT("it_strikes_with_the_hosts_arm"); });
    Hook<g::MeleeWeapon::M::GetBluntDamageMultiplier>::after(feature_, [this](g::MeleeWeapon* self, g::Collider*&, float& damage, float& impulse, bool) {
        const Host::Striker he = std::exchange(plain_, false) ? host_.striker(self) : Host::Striker{};
        if (!he) return;
        const Powers& p = he.arm;
        damage *= (p.meat > 0 ? p.meat * 1.5f : 1) * p.weight * self->playerDamageMultiplier();
        impulse += p.meat;
    });

    // ---- what it touches
    Hook<g::MeleeWeapon::M::OnCollisionEnter>::before(
        feature_, [this](g::MeleeWeapon* self, g::Collision*& c) {
            Host::One* one = host_.led_by(self);
            deals_with(one);
            if (one && c) host_.touches(*one, c->get_rigidbody());
        },
        Order::First);
    Hook<g::MeleeWeapon::M::OnCollisionEnter>::after(feature_, [this](g::MeleeWeapon*, g::Collision*&, bool) { foreign_.reset(); }, Order::Last);
    Hook<g::MeleeWeapon::M::CheckForContinuousCut>::before(
        feature_, [this](g::MeleeWeapon* self, g::Collision*& c) {
            Host::One* one = host_.led_by(self);
            deals_with(one);
            if (one && c) host_.touches(*one, c->get_rigidbody());
        },
        Order::First);
    Hook<g::MeleeWeapon::M::CheckForContinuousCut>::after(feature_, [this](g::MeleeWeapon*, g::Collision*&, bool) { foreign_.reset(); }, Order::Last);
    Hook<g::MeleeBlade::M::FixedUpdate>::before(
        feature_, [this](g::MeleeBlade* self) {
            if (!host_.anything() || !self->get_IsCutting()) return;
            Host::One* one = host_.led_by(self->weapon());
            deals_with(one);
            if (one) host_.turns_again(*one);
        },
        Order::First);
    Hook<g::MeleeBlade::M::FixedUpdate>::after(feature_, [this](g::MeleeBlade*, bool) { foreign_.reset(); }, Order::Last);

    install_fists();
    install_what_feels_it();
}

/// The hand of my own player answers for what this one is asked: whether it is a fist, how strong it is. And it does nothing but to enemies.
void Hooks::install_fists() {
    using Touches = Hook<g::HandCollider::M::OnCollisionEnter>;
    Touches::before(
        feature_, [this](g::HandCollider* self, g::Collision*& c, il2::Flow<void>& flow) {
            Fists::One* one = host_.fists.led_by(self);
            if (!one) return;
            g::Rigidbody* other = c ? c->get_rigidbody() : nullptr;
            if (!one->lead.leads() || !host_.touches(*one, other)) {
                // It slides along what stands fast and takes along what gives way, as the game has it.
                const bool gives_way = il2::alive(other) && !other->get_isKinematic();
                self->SetPhysicsMaterial(gives_way ? g::HandCollider::physicMaterial_highfriction() : g::HandCollider::physicMaterial_lowfriction());
                return flow.skip();
            }
            fist_ = one, thrown_back_ = false;
            if (!COOP_MUT("a_blow_is_heard_twice")) foreign_.emplace();
        },
        Order::First);
    Touches::after(
        feature_, [this](g::HandCollider* self, g::Collision*& c, bool ran) {
            Fists::One* one = std::exchange(fist_, nullptr);
            foreign_.reset();
            if (!one || !ran) return;
            // The game asks only its own player whether he has eaten Muscle Meat.
            if (const float meat = one->lead.powers().meat; meat > 0 && !thrown_back_) g::MeleeWeapon::ExtraCollisionImpulse(c, self->rigidbody(), meat);
        },
        Order::Last);
    Hook<g::MeleeWeapon::M::ExtraCollisionImpulse>::before(feature_, [this](g::Collision*& c, g::Rigidbody*& self, float& strength, il2::Flow<void>& flow) {
        if (fist_ && !COOP_MUT("he_punches_with_the_hosts_meat")) strength = fist_->lead.powers().meat, thrown_back_ = true;
        if (COOP_MUT("meat_pulls_him_near") || !c || !il2::alive(self) || !il2::get_component<g::HandCollider>(self)) return;
        throw_back(c, self, strength);
        flow.skip();
    });
    Hook<g::SosigLink::M::BluntHit>::before(feature_, [this](g::SosigLink*, g::BluntHitSummary& blow) {
        if (!fist_) return;
        blow.source = combat::bare_hand(fist_->who);
        if (COOP_MUT("he_punches_with_the_hosts_arm")) return;
        g::HandCollider* palm = fist_->palm.hand;
        const Wish* w = fist_->lead.wish();
        const float mine = Fists::arm(my_powers(), is_closed(palm), palm);
        if (mine > 0) blow.strength *= Fists::arm(fist_->lead.powers(), w && w->grip, palm) / mine;
    });
}

/// What the game has built to be touched, by a hand or by whatever goes past. That is about somebody's own hand and his own gun: what the hand of a guest does to a door or to a quest
/// his own machine tells, and what is struck here is an enemy, not the catch of the gun in the hand of whoever stands beside him.
void Hooks::install_what_feels_it() {
    Hook<g::DoorControlButton::M::OnCollisionEnter>::before(feature_, [this](g::DoorControlButton*, g::Collision*& c, il2::Flow<void>& flow) {
        if (c && host_.is_led(c->get_rigidbody()) && !COOP_MUT("his_hand_opens_a_door_twice")) flow.skip();
    });
    const auto feels_nothing = [this](auto*, g::Collider*& other, il2::Flow<void>& flow) {
        if (host_.anything_here() && il2::alive(other) && host_.is_led(other->get_attachedRigidbody()) && !COOP_MUT("the_gun_in_my_hand_feels_his_fist")) flow.skip();
    };
    Hook<g::RevolverEjectorTrigger::M::OnTriggerEnter>::before(feature_, feels_nothing);
    Hook<g::BoltCatchReleaseTrigger::M::OnTriggerEnter>::before(feature_, feels_nothing);
    Hook<g::CyclicBoltHandleSlapInteraction::M::OnTriggerEnter>::before(feature_, feels_nothing);
    Hook<g::MagazineReleaseTrigger::M::OnTriggerEnter>::before(feature_, feels_nothing);
    Hook<g::ConfirmHandMeatCoordinationQuest::M::OnTriggerEnter>::before(feature_, feels_nothing);
}

}  // namespace coop::led::glue
