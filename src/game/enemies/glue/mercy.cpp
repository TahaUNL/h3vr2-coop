// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Damage/DamageSource.hpp"
#include "gen/Footlong.Damage/DamageSummary.hpp"
#include "gen/Footlong/AIManager.hpp"
#include "gen/Footlong/BluntHitSummary.hpp"
#include "gen/Footlong/DamageCalculator_SosigDamage.hpp"
#include "gen/Footlong/DeathTrigger.hpp"
#include "gen/Footlong/MeleeBlade.hpp"
#include "gen/Footlong/MeleeBlade_Cut.hpp"
#include "gen/Footlong/MeleeWeapon.hpp"
#include "gen/Footlong/NPCIdentity.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigBody_EBodyState.hpp"
#include "gen/Footlong/SosigBrain.hpp"
#include "gen/Footlong/SosigLink.hpp"
#include "gen/Footlong/SosigLink_CutState.hpp"
#include "gen/Footlong/SosigStatEffects.hpp"
#include "gen/Footlong/SosigStatEffects_EffectCurve.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"

#include "game/enemies/glue/mercy.hpp"

#include <algorithm>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/combat/combat.hpp"
#include "game/enemies/glue/ai_world.hpp"
#include "game/enemies/glue/common.hpp"
#include "game/enemies/glue/real.hpp"
#include "game/enemies/host.hpp"
#include "mod/module.hpp"

namespace coop::enemies::glue {

namespace app = mod::app;
using il2::Flow;
using il2::Hook;

namespace {
bool another(rep::PeerId p) { return p != rep::kNoPeer && p != app::self(); }
}  // namespace

// ---- whose body, and whose deed

Real* Mercy::merchant(::game::SosigBody* body) const {
    ::game::Sosig* he = host_ && il2::alive(body) ? body->sosig().get() : nullptr;
    if (!il2::alive(he) || !il2::alive(he->identity().get()) || body->BodyState_backing() == ::game::SosigBody_EBodyState::Dead) return nullptr;
    const rep::EntityId id = host_->entity_of(he);
    return host_->is_merchant(id) ? static_cast<Real*>(host_->enemy(id)) : nullptr;
}

/// The game's own word of it. Who has left has no number any more, but what he had done until then goes on: his fragments fly, and his blade is in him.
bool Mercy::is_a_guests(const ::game::DamageSource& source) const {
    return another(combat::who_did(source)) || (air_.is_somebody_elses(source.entity) && !COOP_MUT("who_has_left_kills_merchants"));
}

/// Combat knows better than the source: a gravity grenade names nobody, the pressure of a grenade nobody either when he whose it was has left, and a grenade that somebody has only touched names him.
bool Mercy::is_a_guests_deed(const ::game::DamageSource* source) const {
    const rep::PeerId whose = combat::whose_deed();
    if (whose != rep::kNoPeer && !COOP_MUT("a_grenade_kills_merchants")) return another(whose);
    return source && is_a_guests(*source);
}

Real* Mercy::spared(::game::SosigBody* body, const ::game::DamageSource* source) const {
    Real* he = merchant(body);
    if (!he || !(cut_.guests || is_a_guests_deed(source))) return nullptr;
    if (!COOP_MUT("pressure_brings_nobody_anywhere")) he->handled(true);
    return he;
}

/// As in SosigBody.TookDamage, by the game's own law for how long. It knocks nobody out who is out already, and GoBallistic adds to what is left: he would lie there for minutes.
void Mercy::knock_out(::game::SosigBody* body) {
    if (runs(body->_stunned()) && !COOP_MUT("he_is_knocked_out_again_and_again")) return;
    auto* manager = standing<::game::AIManager>();
    ::game::SosigStatEffects* effects = manager ? manager->get_StatEffects() : nullptr;
    if (!il2::alive(effects) || !effects->stunDuration() || COOP_MUT("a_guest_kills_in_vain")) return;
    const float stunned = effects->stunDuration()->Get(static_cast<::game::ISosigStatProvider*>(static_cast<void*>(body->sosig().get())));
    if (::game::SosigBrain* brain = body->sosig()->brain(); il2::alive(brain)) brain->StopSpeaking();
    body->GoBallistic(stunned);
    body->_stunned().Set(stunned);
    body->headTraumaAmount() = 0;
}

void Mercy::install() {
    install_blows();
    install_blades();
    install_pits();
}

// ---- what all ways end in

void Mercy::install_blows() {
    using Damage = ::game::DamageSummary;
    using MaybeDamage = il2::Nullable<Damage>;
    Hook<::game::SosigLink::M::DamageIntegrity>::before(feature_, [this](::game::SosigLink* link, float& amount, Damage& damage, bool&, Flow<void>& flow) {
        Real* he = spared(link->body(), &damage.source);
        if (!he || COOP_MUT("guests_break_merchants")) return;
        flow.skip();
        if (he->bears({.link = link->linkIndex(), .integrity = amount})) knock_out(link->body());
    });
    // Who bleeds loses it here as well, by the source of what has struck him last. That is never a guest: his do not get this far.
    Hook<::game::SosigBody::M::DepleteMustard>::before(feature_, [this](::game::SosigBody* body, float& amount, MaybeDamage& damage, Flow<void>& flow) {
        Real* he = spared(body, damage.has ? &damage.value.source : nullptr);
        if (!he || COOP_MUT("guests_drain_merchants")) return;
        flow.skip();
        if (he->bears({.mustard = amount})) knock_out(body);
    });
    Hook<::game::SosigBody::M::AddBleeding_Single_Nullable_DamageSummary>::before(feature_, [this](::game::SosigBody* body, float&, MaybeDamage& damage, Flow<void>& flow) {
        if (spared(body, damage.has ? &damage.value.source : nullptr) && !COOP_MUT("merchants_bleed_for_guests")) flow.skip();
    });
    Hook<::game::SosigLink::M::PartiallySever>::before(feature_, [this](::game::SosigLink* link, float& amount, ::game::DamageSource& source, Flow<void>& flow) {
        Real* he = spared(link->body(), &source);
        if (!he || COOP_MUT("guests_cut_merchants_apart")) return;
        flow.skip();
        if (he->bears({.link = link->linkIndex(), .severed = amount})) knock_out(link->body());
    });

    // What has struck him last has thrown him to where he falls (install_pits).
    Hook<::game::SosigBody::M::TookDamage>::before(feature_, [this](::game::SosigBody* body, ::game::DamageCalculator_SosigDamage& damage, i32&) {
        if (Real* he = merchant(body)) he->handled(cut_.guests || is_a_guests_deed(&damage.summary.source));
    });
    // The bang of a stun grenade, a shock and the pull of a gravity grenade throw him down and strike him with nothing.
    Hook<::game::SosigBody::M::GoBallistic>::before(feature_, [this](::game::SosigBody* body, float&) {
        const rep::PeerId whose = combat::whose_deed();
        if (whose == rep::kNoPeer || COOP_MUT("a_bang_brings_nobody_anywhere")) return;
        if (Real* he = merchant(body)) he->handled(another(whose));
    });

    // The source of a bare hand is written into the blow on the way (game/led), so whose it was is asked afterwards.
    using Blunt = Hook<::game::SosigLink::M::BluntHit>;
    Blunt::before(feature_, [this](::game::SosigLink* link, ::game::BluntHitSummary&) {
        blow_ = {};
        if (merchant(link->body())) blow_ = {link, link->_bluntCapRefillTime(), link->_bluntMustardDamageCapCur(), link->_bluntIntegrityDamageCapCur()};
    });
    Blunt::after(feature_, [this](::game::SosigLink* link, ::game::BluntHitSummary& blow, bool) {
        const Blow was = std::exchange(blow_, {});
        if (was.link != link || !is_a_guests(blow.source) || COOP_MUT("his_blows_use_up_hers")) return;
        link->_bluntCapRefillTime() = was.refilled;
        link->_bluntMustardDamageCapCur() = was.mustard;
        link->_bluntIntegrityDamageCapCur() = was.integrity;
    });
}

// ---- blades

/// His in whose hand it is or who has thrown it. A blade that sticks in him and is in no hand is still his who had it last: it can slip, and it falls out when he falls.
bool Mercy::is_a_guests(::game::MeleeBlade_Cut* cut) {
    ::game::MeleeBlade* blade = cut->blade();
    ::game::MeleeWeapon* weapon = il2::alive(blade) ? blade->weapon().get() : nullptr;
    const auto known = std::ranges::find_if(hosts_, [cut](const auto& one) { return one.get() == cut; });
    if (!il2::alive(weapon)) return known == hosts_.end();
    const ::game::DamageSource source = weapon->GetDamageSource();
    const bool guests = is_a_guests(source);
    if (!guests && is_null(source.entity)) return known == hosts_.end() && !COOP_MUT("a_blade_in_nobodys_hand_is_the_hosts");
    if (guests && known != hosts_.end()) hosts_.erase(known);
    if (!guests && known == hosts_.end()) {
        std::erase_if(hosts_, [](const auto& one) { return !one.get() || !il2::alive(one->blade().get()); });
        hosts_.emplace_back(cut);
    }
    return guests;
}

void Mercy::install_blades() {
    using Moves = Hook<::game::SosigLink::M::UpdateCut>;
    Moves::before(feature_, [this](::game::SosigLink* link, ::game::MeleeBlade_Cut*& cut) {
        cut_ = {};
        if (!cut || !merchant(link->body()) || !is_a_guests(cut)) return;
        cut_.guests = true;
        ::game::SosigLink_CutState state{};
        cut_.known = link->cutStates()->TryGetValue(cut, state);
        cut_.internal = state.internalDamage;
    });
    Moves::after(feature_, [this](::game::SosigLink* link, ::game::MeleeBlade_Cut*& cut, bool) {
        const Cut was = std::exchange(cut_, {});
        ::game::SosigLink_CutState state{};
        // Whoever draws it out opens the wound that all have cut. It is as large as the host has made it.
        if (!was.known || !link->cutStates()->TryGetValue(cut, state) || COOP_MUT("his_wound_waits_for_her")) return;
        state.internalDamage = was.internal;
        link->cutStates()->set(cut, state);
    });
    using ComesOut = Hook<::game::SosigLink::M::EndCut>;
    ComesOut::before(feature_, [this](::game::SosigLink* link, ::game::MeleeBlade_Cut*& cut) {
        cut_ = {};
        if (cut && merchant(link->body())) cut_.guests = is_a_guests(cut);
    });
    ComesOut::after(feature_, [this](::game::SosigLink*, ::game::MeleeBlade_Cut*& cut, bool) {
        cut_ = {};
        std::erase_if(hosts_, [cut](const auto& one) { return one.get() == cut; });
    });
    // What the host has cut bleeds, whoever draws the blade out. A guest's own cut is no wound (see above), and none makes one that is there already bleed longer.
    Hook<::game::SosigBody::M::AddBleeding_Single_Vector3_Vector3_Transform>::before(feature_, [this](::game::SosigBody*, float& amount, Vec3&, Vec3&, ::game::Transform*&, Flow<void>& flow) {
        if (cut_.guests && (!(amount > 0) || COOP_MUT("her_wound_stays_shut")) && !COOP_MUT("merchants_bleed_as_the_blade_comes_out")) flow.skip();
    });
}

// ---- pits

void Mercy::install_pits() {
    // The game takes away whoever falls in there, and nobody comes after a merchant. Whom a guest has dragged or thrown to it finds himself at his place.
    Hook<::game::DeathTrigger::M::OnTriggerEnter>::before(feature_, [this](::game::DeathTrigger*, ::game::Collider*& other, Flow<void>& flow) {
        if (!host_ || !il2::alive(other)) return;
        ::game::Rigidbody* fallen = other->get_attachedRigidbody();
        auto* link = il2::alive(fallen) ? il2::get_component_in_children<::game::SosigLink>(fallen, true) : nullptr;
        Real* he = link ? merchant(link->body()) : nullptr;
        if (!he) return;
        const rep::EntityId id = host_->entity_of(he->sosig());
        COOP_INFO("enemies: a merchant, %u, has fallen into a pit%s", id, he->by_a_guest() ? " by the hand of a guest" : "");
        if (!he->by_a_guest() || COOP_MUT("a_pit_takes_merchants_from_guests")) return;
        host_->out_of_their_hands(id);
        if (he->goes_home()) flow.skip();
    });
}

}  // namespace coop::enemies::glue
