// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Ballistics/BallisticMaterial.hpp"
#include "gen/Footlong.Ballistics/Ballistics.hpp"
#include "gen/Footlong.Ballistics/Dynamics.hpp"
#include "gen/Footlong.Ballistics/ProjectileEvent.hpp"
#include "gen/Footlong.Ballistics/ProjectileShape.hpp"
#include "gen/Footlong.Content.Definitions/PlayerArmorDef.hpp"
#include "gen/Footlong.Content.Definitions/ProjectileDefinition.hpp"
#include "gen/Footlong.Content.Definitions/SurfaceMaterialDef.hpp"
#include "gen/Footlong.Damage/DamageSummary.hpp"
#include "gen/Footlong/DamageCalculator.hpp"
#include "gen/Footlong/ForceExplosion.hpp"
#include "gen/Footlong/FragExplosion.hpp"
#include "gen/Footlong/HitSummary.hpp"
#include "gen/Footlong/InteractionHand.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/PlayerHitbox.hpp"
#include "gen/Footlong/PlayerHitbox_SubHitbox.hpp"
#include "gen/Footlong/PlayerMirrorBody.hpp"
#include "gen/Unity.Entities/EntityManager.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/il2.hpp"

#include "game/bodies/glue/suffering.hpp"

#include <algorithm>

#include "base/mutation.hpp"
#include "game/content.hpp"
#include "game/local_player.hpp"

namespace coop::bodies::glue {

using ::game::Player;

namespace {

/// The joules that a bullet leaves in one of the game's figures. My player stops whatever hits him, but a rifle bullet flies
/// out of a figure again with a good part of what it had. By the functions with which the game itself works that out.
float left_in_a_figure(const ::game::ProjectileEvent& e) {
    using ::game::Dynamics;
    const float left = e.get_KineticEnergyImparted();
    auto* figure = content::asset<::game::SurfaceMaterialDef>("extref://footlong.base/SurfaceMaterial/Sosig");
    ::game::EntityManager all = ::game::Ballistics::get_EM();
    if (!(left > 0) || !il2::alive(figure) || !all.Exists(e.Instance) || COOP_MUT("rifles_tear_me_apart")) return left;
    ::game::ProjectileShape shape = all.GetComponentData<::game::ProjectileShape>(e.Instance);
    shape.MassKg = e.Mass;
    shape.Erosion = 0;  // by what it has hit just now
    ::game::BallisticMaterial flesh = figure->_ballisticMaterial();
    ::game::Dynamics_ProjectileImpactProperties impact{};
    const float speed = length(e.Velocity);
    Dynamics::GetImpactProperties(impact, shape, flesh);
    if (Dynamics::ExpandProjectile(impact, shape, flesh, false, speed)) Dynamics::GetImpactProperties(impact, shape, flesh);
    const float behind = Dynamics::VelocityAfterPenetration(speed, impact.projectileMassKg, impact.targetMassKg, impact.penetrationThresholdJ);
    return std::min(left, 0.5f * impact.projectileMassKg * (speed * speed - behind * behind));
}

}  // namespace

/// By the very number that the game was given: it hands it on unchanged.
const Suffering::Place* Suffering::place_of(Vec3 told) const {
    for (const Place& p : places_)
        if (p.told == told) return &p;
    return nullptr;
}

Piece Suffering::piece_of(const ::game::ProjectileEvent& e) const {
    Piece piece{e.Hit.m_Point, e.Velocity, left_in_a_figure(e)};
    if (const Place* really = place_of(piece.at)) piece.at = really->at, piece.spot = really->spot;
    // A fragment flies in a straight line: in these few metres it falls by a millimetre.
    const Vec3 way = normalized(e.Velocity, {});
    for (const Burst& b : bursts_)
        if (const Vec3 gone = piece.at - b.at; dot(way, gone) > 0 && length(cross(way, gone)) < 0.05f) piece.from = b.at, piece.thrown = b.thrown;
    return piece;
}

void Suffering::bullets() {
    il2::Hook<::game::FragExplosion::M::Explode>::before(feature_, [this](::game::FragExplosion* grenade) {
        ::game::ProjectileDefinition* fragment = grenade->projectile();
        if (!il2::alive(fragment)) return;
        const float speed = grenade->projectileSpeed();
        constexpr float kSlower = 0.813f;  // each gets 0.8 to 1 of the speed, by chance: this is what that makes of the energy
        bursts_.push_back({il2::fast::position(grenade->get_transform()), grenade->virtualFragmentAmount() * 0.5f * fragment->Shape().MassKg * speed * speed * kSlower});
    });
    using Hit = il2::Hook<Player::M::ProjectileHit>;
    Hit::before(feature_, [this](Player*, ::game::PlayerHitbox*& shape, ::game::HitSummary& hit, auto&...) {
        Hurt& hurt = causes_.emplace_back().hurt;
        hurt.by = Hurt::By::Bullet;
        if (!shape) return;
        if (il2::alive(shape->_hand()) && !COOP_MUT("hands_are_limbs")) {  // the figures have no hands to be hit
            hurt.spot.link = Spot::kHand;
            return;
        }
        hurt.round = hit.DamageSettings.DamageMultiplier;
        const auto* events = static_cast<const ::game::ProjectileEvent*>(hit.Hits.m_Buffer);
        for (int i = 0; i < hit.Hits.m_Length; i++)
            if (const Piece piece = piece_of(events[i]); piece.energy > 0) hurt.pieces.push_back(piece);  // none when it flies out of him
    }, il2::Order::First);
    // The same hit again as if he wore nothing: the difference is what his armour is worth.
    il2::Hook<::game::DamageCalculator::M::CalculateBallisticPlayerDamage>::after(
        feature_, [this](::game::HitSummary& hit, ::game::PlayerArmorDef*& armour, bool&, float& damage, bool) {
            if (causes_.empty() || !il2::alive(armour)) return;
            bool stopped = false;
            const float bare = ::game::DamageCalculator::CalculateBallisticPlayerDamage(hit, nullptr, stopped);
            if (bare > 0) causes_.back().hurt.armour = damage / bare;
        });
    Hit::after(feature_, [this](Player* self, auto&...) {
        if (causes_.empty()) return;
        const Cause cause = std::move(causes_.back());
        causes_.pop_back();
        // The pressure of a grenade kills before its fragments fly.
        if (!cause.told && !cause.hurt.pieces.empty() && self == local::rig() && self->_isDead()) hurt_(cause.hurt);
    }, il2::Order::Last);
}

// While these two run, whatever hurts him is a blow, or a blast.

void Suffering::blows() {
    using Hit = il2::Hook<Player::M::MeleeHit>;
    Hit::before(feature_, [this](Player*, ::game::PlayerHitbox*& shape, auto&...) {
        Hurt& hurt = causes_.emplace_back().hurt;
        hurt.by = Hurt::By::Blow;
        if (shape && il2::alive(shape->_hand())) hurt.spot.link = Spot::kHand;
    }, il2::Order::First);
    Hit::after(feature_, [this](auto&...) {
        if (!causes_.empty()) causes_.pop_back();
    }, il2::Order::Last);
}

void Suffering::blasts() {
    using Explode = il2::Hook<::game::ForceExplosion::M::Explode>;
    Explode::before(feature_, [this](auto&...) { causes_.emplace_back().hurt.by = Hurt::By::Blast; }, il2::Order::First);
    Explode::after(feature_, [this](auto&...) {
        if (!causes_.empty()) causes_.pop_back();
    }, il2::Order::Last);
}

void Suffering::install() {
    bullets();
    blows();
    blasts();

    // The game's own figures of him, on his wrist and in the mirror of the hub, open his flesh for whatever costs him something, at the skin that is nearest to where its
    // upright box was hit. With others they show the wounds that all other pictures of him show (Me::show_images); alone they are the game's.
    il2::Hook<::game::PlayerMirrorBody::M::PlayerTakeDamage>::before(feature_, [this](::game::PlayerMirrorBody*, ::game::DamageSummary&, il2::Flow<void>& flow) {
        if (painted_() && !COOP_MUT("his_figures_go_by_the_box")) flow.skip();
    });

    // The amount stays what it was for us: the game applies the difficulty to a copy.
    using Damage = il2::Hook<Player::M::Damage_DamageSummary_Boolean_Boolean_Boolean>;
    Damage::before(feature_, [this](Player* self, auto&...) { healths_.push_back(self->_currentHealth()); }, il2::Order::Last);
    Damage::after(feature_, [this](Player* self, ::game::DamageSummary& damage, bool&, bool&, bool&) {
        if (healths_.empty()) return;
        const float before = healths_.back();
        healths_.pop_back();
        // It may have bounced off: who is dead or cannot be hurt loses nothing.
        if (self != local::rig() || !(self->_currentHealth() < before)) return;
        Hurt hurt;
        if (!causes_.empty()) {
            hurt = causes_.back().hurt;
            causes_.back().told = true;
        }
        hurt.cost = before - self->_currentHealth();
        hurt.amount = COOP_MUT("wounds_heal_with_the_difficulty") ? hurt.cost : damage.amount;
        hurt.at = damage.position;
        hurt.direction = damage.direction;
        if (const Place* really = place_of(hurt.at)) hurt.at = really->at, hurt.spot = really->spot;
        hurt_(hurt);
    }, il2::Order::First);
}

}  // namespace coop::bodies::glue
