// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Ballistics/Ballistics.hpp"
#include "gen/Footlong.Ballistics/Ballistics_ProjectileBuild.hpp"
#include "gen/Footlong.Ballistics/ProjectileEventType.hpp"
#include "gen/Footlong.Ballistics/ProjectileSource.hpp"
#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.Definitions/ItemSosigHoldableDef.hpp"
#include "gen/Footlong.Content.Definitions/ItemSosigHoldableDef_MeleeAttack.hpp"
#include "gen/Footlong.Content.Definitions/MuzzleVFXProfile.hpp"
#include "gen/Footlong.Content.Definitions/SosigHandAnim.hpp"
#include "gen/Footlong.Content.System/ExternalReference_1.hpp"
#include "gen/Footlong.Damage/DamageSummary.hpp"
#include "gen/Footlong.Damage/IInheritDamageSource.hpp"
#include "gen/Footlong/AIManager.hpp"
#include "gen/Footlong/AIManager_DefaultSounds.hpp"
#include "gen/Footlong/AutoFire.hpp"
#include "gen/Footlong/Barrel.hpp"
#include "gen/Footlong/BluntHitSummary.hpp"
#include "gen/Footlong/ChaffExplosion.hpp"
#include "gen/Footlong/Chamber.hpp"
#include "gen/Footlong/CleanseExplosion.hpp"
#include "gen/Footlong/CryoExplosion.hpp"
#include "gen/Footlong/DeathTrigger.hpp"
#include "gen/Footlong/DifficultyManager.hpp"
#include "gen/Footlong/DifficultyManager_Damage.hpp"
#include "gen/Footlong/DifficultyManager_Difficulty.hpp"
#include "gen/Footlong/DifficultyManager_PowerupDuration.hpp"
#include "gen/Footlong/EventTracker.hpp"
#include "gen/Footlong/EventTracker_EventType.hpp"
#include "gen/Footlong/FirearmBase.hpp"
#include "gen/Footlong/FootlongBallisticsManager.hpp"
#include "gen/Footlong/ForceExplosion.hpp"
#include "gen/Footlong/FragExplosion.hpp"
#include "gen/Footlong/GravSinkExplosion.hpp"
#include "gen/Footlong/HandCollider.hpp"
#include "gen/Footlong/HandGrenade.hpp"
#include "gen/Footlong/MeleeBlade.hpp"
#include "gen/Footlong/MeleeBlade_Edges.hpp"
#include "gen/Footlong/MeleeBlade_Cut.hpp"
#include "gen/Footlong/MeleeWeapon.hpp"
#include "gen/Footlong/MuzzleDevice.hpp"
#include "gen/Footlong/MuzzleFlashManager.hpp"
#include "gen/Footlong/NaniteGrenade.hpp"
#include "gen/Footlong.Content.Definitions/PerceivableSoundProfile.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/PlayerHitbox.hpp"
#include "gen/Footlong/Player_Handedness.hpp"
#include "gen/Footlong/PowerupCapsule.hpp"
#include "gen/Footlong/ProjectileCbImpact.hpp"
#include "gen/Footlong/PulseMine.hpp"
#include "gen/Footlong/PulseMine_PulseMineState.hpp"
#include "gen/Footlong/RoundData.hpp"
#include "gen/Footlong/SimpleGun.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBrain.hpp"
#include "gen/Footlong/SosigGun.hpp"
#include "gen/Footlong/SosigHands.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigHands_Hand.hpp"
#include "gen/Footlong/SosigHands_Hand_AnimState.hpp"
#include "gen/Footlong/SosigHoldable.hpp"
#include "gen/Footlong/SosigLink.hpp"
#include "gen/Footlong/SosigLink_CutState.hpp"
#include "gen/Footlong/SosigMeleePlayerHitter.hpp"
#include "gen/Footlong/SosigStatEffects.hpp"
#include "gen/Footlong/SosigStatEffects_EffectCurve.hpp"
#include "gen/Footlong/StunExplosion.hpp"
#include "gen/Footlong/TechGrenade.hpp"
#include "gen/Footlong/TurretBase.hpp"
#include "gen/Footlong/VoltExplosion.hpp"
#include "gen/Footlong/Weenie.hpp"
#include "gen/UnityEngine.CoreModule/AnimationCurve.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Physics.hpp"
#include "gen/UnityEngine.PhysicsModule/QueryTriggerInteraction.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "il2/il2.hpp"

#include "game/combat/glue/hooks.hpp"

#include <algorithm>

#include "game/applying.hpp"
#include "game/bodies/bodies.hpp"
#include "game/combat/combat.hpp"
#include "game/combat/glue/carrier.hpp"
#include "game/combat/glue/sources.hpp"
#include "game/combat/glue/standing.hpp"
#include "game/combat/glue/still.hpp"
#include "game/enemies/enemies.hpp"
#include "game/items/items.hpp"
#include "game/led/led.hpp"
#include "game/puppet/puppet.hpp"
#include "game/run/run.hpp"
#include "mod/module.hpp"

namespace coop::combat::glue {

namespace app = mod::app;
using il2::Flow;
using il2::Hook;

namespace {
bool alone() { return app::role() == app::Role::None; }
}  // namespace

void Hooks::install() {
    install_projectiles();
    install_guns();
    install_explosions();
    install_blows();
    install_player();
}

// ---- projectiles

void Hooks::install_projectiles() {
    using Spawn = Hook<::game::Ballistics::M::Spawn>;
    Spawn::after(combat_, [this](::game::Ballistics*, ::game::Entity&, Vec3& velocity, ::game::Ballistics_ProjectileBuild& made, bool ran) {
        if (ran) core_.projectile_made(number_of(made.Entity), velocity);
    });

    // First: whoever else looks at the hits of a frame sees what is left of them.
    using HandleFrame = Hook<::game::FootlongBallisticsManager::M::HandleFrame>;
    HandleFrame::before(combat_, [this](::game::FootlongBallisticsManager*, ::game::NativeArray<Events>& stream) { filter(stream); }, il2::Order::First);
    HandleFrame::after(combat_, [this](::game::FootlongBallisticsManager*, ::game::NativeArray<Events>&, bool) { cow(), show_impacts(); });

    // It fires on every machine by itself.
    using TurretFires = Hook<::game::TurretBase::M::Fire>;
    TurretFires::before(combat_, [this](::game::TurretBase*) {
        if (!alone()) core_.enter(Tag::Shared);
    });
    TurretFires::after(combat_, [this](::game::TurretBase*, bool) {
        if (!alone()) core_.leave();
    });
}

/// One array for each projectile that has met something in this frame. They are copies: nobody else looks at them
/// afterwards, and an empty one is skipped.
void Hooks::filter(::game::NativeArray<Events>& stream) {
    shown_.clear(), harmless_.clear(), heard_.clear();
    for (auto& hits : on_me_) hits.clear();
    if (alone() || stream.m_Length <= 0) return;
    auto* projectiles = static_cast<Events*>(stream.m_Buffer);
    const auto events_of_one = [&](int i) { return static_cast<::game::ProjectileEvent*>(projectiles[i].m_Buffer); };

    // All of them are asked before anything is taken out: when the game throws in between, the frame is as it was.
    verdicts_.clear();
    const bool judged = guard(combat_, "judge the hits of a frame", [&] {
        for (int i = 0; i < stream.m_Length; i++)
            for (int k = 0; k < projectiles[i].m_Length; k++) {
                const ::game::ProjectileEvent& e = events_of_one(i)[k];
                using Type = ::game::ProjectileEventType;
                // Where a projectile moves on, it can be inside of something, and pushes it.
                const i32 collider = e.Type == Type::Start ? 0 : e.Type == Type::Move ? e.InsideColliderID.m_Data : e.Hit.m_Collider.m_Data;
                verdicts_.push_back(core_.judge(number_of(e.Instance), collider, contact_of(e)));
            }
    });

    size_t n = 0;
    for (int i = 0; i < stream.m_Length; i++) {
        ::game::ProjectileEvent* events = events_of_one(i);
        int kept = 0;
        for (int k = 0; k < projectiles[i].m_Length; k++) {
            // If they could not be judged, at least nothing of others does anything here.
            const Core::Verdict v = judged ? verdicts_[n++] : Core::Verdict{core_.tag_of(number_of(events[k].Instance)) == Tag::Own, false};
            if (v.show) (v.harmless ? harmless_ : shown_).push_back(events[k]);
            if (v.cows) heard_.push_back(events[k]);
            if (v.told) {
                // What it does to the skin is seen where it is. What it does to me is counted on a box.
                ::game::ProjectileEvent& told = on_me_[size_t(v.told->box)].emplace_back(events[k]);
                told.Hit.m_Point = v.told->at;
                if (::game::Collider* box = port_.me.collider(v.told->box)) told.Hit.m_Collider.m_Data = box->GetInstanceID();
            }
            if (!v.keep) continue;
            if (kept != k) events[kept] = events[k];
            kept++;
        }
        projectiles[i].m_Length = kept;
    }
    hurt_me();
}

/// Everything that has met one box in this frame is one hit, as in ProjectileCbHitSend.Distribute.
void Hooks::hurt_me() {
    for (const Box box : {Box::LeftHand, Box::RightHand, Box::Torso, Box::Head})
        if (auto& hits = on_me_[size_t(box)]; !hits.empty()) guard(combat_, "a bullet that has hit me", [&] { port_.me.hit(box, hits); });
}

void Hooks::cow() {
    if (heard_.empty()) return;
    guard(combat_, "let enemies hear what a bullet has struck", [&] {
        for (const ::game::ProjectileEvent& e : heard_) ::game::ProjectileCbImpact::SpawnEvent(e);
    });
    heard_.clear();
}

void Hooks::show_impacts() {
    if (shown_.empty() && harmless_.empty()) return;
    guard(effects_, "show impacts", [&] { port_.pictures.impacts(shown_, false), port_.pictures.impacts(harmless_, true); });
    shown_.clear(), harmless_.clear();
}

// ---- guns

void Hooks::install_guns() {
    using Fire = Hook<::game::FirearmBase::M::Fire>;
    Fire::before(combat_, [this](::game::FirearmBase* gun, ::game::Chamber*& chamber, ::game::Barrel*& barrel) { firearm_fires(gun, chamber, barrel); });
    Fire::after(combat_, [this](::game::FirearmBase*, ::game::Chamber*&, ::game::Barrel*&, bool) {
        if (!was_untold()) core_.shot_ends();
    });

    using ToyFire = Hook<::game::SimpleGun::M::Fire>;
    ToyFire::before(combat_, [this](::game::SimpleGun* gun) { toy_fires(gun); });
    ToyFire::after(combat_, [this](::game::SimpleGun*, bool ran) {
        if (was_untold()) return;
        if (ran) core_.recorder().sound(false, false);  // it always bangs, by a way of its own
        core_.shot_ends();
    });

    using EnemyFires = Hook<::game::SosigGun::M::TryToFire>;
    EnemyFires::before(combat_, [this](::game::SosigGun* gun) { enemy_fires(gun); });
    EnemyFires::after(combat_, [this](::game::SosigGun* gun, bool) { enemy_has_fired(gun); });

    // Inside FirearmBase.Fire: asked once per frame and gun, exactly when the shot is heard. The answer is not touched.
    using Loudness = Hook<::game::AIManager_DefaultSounds::M::GetGunshot>;
    Loudness::before(combat_, [this](::game::AIManager_DefaultSounds*, bool& subsonic, bool& suppressed) { core_.recorder().sound(subsonic, suppressed); });

    using Flash = Hook<::game::MuzzleFlashManager::M::CreateMuzzleFlash_MuzzleVFXProfile_Transform_Single_Single>;
    Flash::before(combat_, [this](::game::MuzzleFlashManager*, ::game::MuzzleVFXProfile*&, ::game::Transform*&, float& smoke, float& flash) {
        core_.recorder().flash(smoke, flash);
    });

    // Inside SosigGun.TryToFire: what a launcher has thrown gets its source when its speed is set already.
    using Launched = Hook<::game::IInheritDamageSource::M::SetInChildren>;
    Launched::before(combat_, [this](::game::GameObject*& thing, ::game::DamageSource&) {
        if ((goes_off_.by != rep::kNoPeer || goes_off_.doer != rep::kNoPeer) && il2::alive(thing) && !COOP_MUT("my_grenades_are_nobodys")) return port_.pictures.note(thing, goes_off_.by, goes_off_.doer);  // or what comes out of a grenade or a drone, inside of its Explode
        if (!core_.recorder().running() || core_.recorder().start().enemy == rep::kNoEntity || !il2::alive(thing)) return;
        auto* body = il2::get_component<::game::Rigidbody>(thing);
        if (!body) return;
        const i32 id = thing->GetInstanceID();
        port_.pictures.watch(id, thing);
        core_.launched(id, {il2::fast::pose(thing->get_transform()), il2::fast::velocity(body), il2::fast::angular_velocity(body)});
    });
}

void Hooks::untold(Tag tag) {
    core_.enter(tag);
    untold_ = true;
}

bool Hooks::was_untold() {
    if (!untold_) return false;
    untold_ = false;
    core_.leave();
    return true;
}

void Hooks::firearm_fires(::game::FirearmBase* gun, ::game::Chamber* chamber, ::game::Barrel* barrel) {
    untold_ = false;
    if (alone() || !chamber || !barrel) return;
    // Items does not let the gun of somebody else fire here. Should it ever, these are not my player's bullets.
    if (!items::mine(gun)) return untold(Tag::Ghost);
    const rep::EntityId entity = items::entity_of(gun);
    // The hub warms itself up with a shot far away, on every machine.
    if (entity == rep::kNoEntity && il2::get_component<::game::AutoFire>(gun)) return;
    ::game::RoundData* round = chamber->LoadedRound();
    if (!round || round->fired()) return;

    Shot s;
    s.gun = told_gun(gun->get_itemDef(), round->def());
    s.ammo = told_round(round->def());
    s.barrel = u8(std::clamp(barrel->index(), 0, 255));
    if (barrel->attachedMuzzles()) s.device = item_of(barrel->get_LastMuzzle());
    if (::game::Transform* end = barrel->get_MuzzleTransform(); il2::alive(end)) s.muzzle = il2::fast::position(end);
    core_.shot_begins(entity, s);
}

void Hooks::toy_fires(::game::SimpleGun* gun) {
    untold_ = false;
    if (alone() || gun->curRounds() < 1) return;
    if (!items::mine(gun)) return untold(Tag::Ghost);
    const rep::EntityId entity = items::entity_of(gun);
    if (entity == rep::kNoEntity && il2::get_component<::game::AutoFire>(gun)) return;
    Shot s;
    s.gun = told_toy(definition_of(gun));
    if (auto* round = content::asset<::game::ItemDef>(il2::to_utf8(gun->roundItem()._refId))) s.ammo = told_round(round);
    if (il2::alive(gun->muzzle().get())) s.muzzle = il2::fast::position(gun->muzzle());
    core_.shot_begins(entity, s);
}

void Hooks::enemy_fires(::game::SosigGun* gun) {
    untold_ = false;
    if (alone()) return;
    ::game::SosigHoldable* held = gun->Holdable_backing();
    ::game::SosigHands_Hand* hand = il2::alive(held) ? held->heldBy().get() : nullptr;
    ::game::Sosig* shooter = hand && il2::alive(hand->hands().get()) ? hand->hands()->sosig().get() : nullptr;
    const rep::EntityId enemy = app::is_host() ? enemy_of(shooter) : rep::kNoEntity;
    if (enemy == rep::kNoEntity) return untold(Tag::Shared);  // of the hub, or one can talk to him: each machine has its own
    Shot s;
    s.enemy = enemy;
    s.gun = COOP_MUT("an_enemy_with_a_gun_of_a_pack_is_harmless") ? item_of(gun) : told_enemys_gun(definition_of(gun));
    if (il2::alive(gun->Muzzle().get())) s.muzzle = il2::fast::position(gun->Muzzle());
    // Whom he does not see any more he shoots at where he has seen him last, and he may.
    if (::game::SosigBrain* mind = shooter->brain(); il2::alive(mind) && mind->_mainThreat().canSee)
        if (const rep::PeerId whom = enemies::player_of(mind->_mainThreat().entity); whom != app::self() && whom != rep::kNoPeer) {
            s.target = whom;
            s.aimed = hand->hands()->aimTarget();
        }
    rounds_ = gun->RoundsLeft_backing();
    core_.shot_begins(items::entity_of(gun), s);
}

void Hooks::enemy_has_fired(::game::SosigGun* gun) {
    if (was_untold()) return;
    if (core_.recorder().running() && gun->RoundsLeft_backing() < rounds_) core_.recorder().sound(false, false);
    core_.shot_ends();
}

// ---- explosions

i32 Hooks::without_the_spared(il2::Array<::game::Collider*>& found, i32 n) {
    const bool me_too = core_.spares_me();
    i32 kept = 0;
    for (i32 i = 0; i < n; i++) {
        ::game::Collider* c = found[i];
        if (is_person(c) || (me_too && port_.me.has(c))) continue;
        if (kept != i) found[kept] = c;
        kept++;
    }
    return kept;
}

void Hooks::install_explosions() {
    // All that explosions do to bodies: pressure, fragments, stun, shock, frost, pull, and the push of chaff. They go off on every machine.
    const auto explodes = [this](auto hook) {
        using Explodes = decltype(hook);
        Explodes::before(combat_, [this](auto* self) {
            if (!alone()) core_.enter(Tag::Shared, port_.pictures.thrower(self), port_.pictures.doer(self));
        });
        Explodes::after(combat_, [this](auto*, bool) {
            if (!alone()) core_.leave();
        });
    };
    explodes(Hook<::game::ForceExplosion::M::Explode>{});
    explodes(Hook<::game::FragExplosion::M::Explode>{});
    explodes(Hook<::game::StunExplosion::M::Explode>{});
    explodes(Hook<::game::VoltExplosion::M::Explode>{});
    explodes(Hook<::game::CryoExplosion::M::Explode>{});
    explodes(Hook<::game::GravSinkExplosion::M::Explode>{});
    if (!COOP_MUT("chaff_pushes_everybody")) explodes(Hook<::game::ChaffExplosion::M::Explode>{});
    // Each of them first asks who is near, and whatever it does then, at once or for seconds, it does to those. What another
    // player has thrown does not find the people whom only this machine has, nor my player when friendly fire is off.
    using Near = Hook<::game::Physics::M::OverlapSphereNonAlloc_Vector3_Single_ColliderArray_Int32>;
    // A grenade aims some of its fragments at everything that it finds near it. They meet what bullets meet, so that is what it is to find.
    // It puts what it has found where nobody else does.
    Near::before(combat_, [this](Vec3&, float&, il2::Array<::game::Collider*>*& found, i32& layers) {
        if (found && found == ::game::FragExplosion::overlapBuffer().get()) layers = port_.targets.aimed_at(layers);
    });
    Near::after(combat_, [this](Vec3&, float&, il2::Array<::game::Collider*>*& found, i32&, i32& n, bool) {
        if (core_.foreign() && found) n = without_the_spared(*found, n);
    });
    using NearToo = Hook<::game::Physics::M::OverlapSphereNonAlloc_Vector3_Single_ColliderArray_Int32_QueryTriggerInteraction>;
    NearToo::after(combat_, [this](Vec3&, float&, il2::Array<::game::Collider*>*& found, i32&, ::game::QueryTriggerInteraction&, i32& n, bool) {
        if (core_.foreign() && found) n = without_the_spared(*found, n);
    });
    // Two do not ask. Pressure hurts the player of this machine wherever he stands, and the grenade that cleans takes his powerups from him.
    Hook<::game::Player::M::Damage_DamageSummary_Boolean_Boolean_Boolean>::before(
        combat_, [this](::game::Player*, ::game::DamageSummary&, bool&, bool&, bool&, Flow<void>& flow) {
            if (core_.spares_me() && !COOP_MUT("pressure_asks_nobody")) flow.skip();
        },
        il2::Order::First);
    Hook<::game::CleanseExplosion::M::Cleanse>::before(combat_, [this](::game::CleanseExplosion* cloud, Flow<void>& flow) {
        if (!alone() && core_.spares(port_.pictures.thrower(cloud), app::self()) && !COOP_MUT("a_cloud_cleans_everybody")) flow.skip();
    });

    const auto where = [](::game::Component* c) { return il2::fast::pose(c->get_transform()); };
    // Of these three the explosion does not turn with the thing (maps/07, 5.1).
    const auto upright = [](::game::Component* c) { return Pose{il2::fast::position(c->get_transform()), Quat{}}; };

    Hook<::game::HandGrenade::M::Explode>::before(combat_, [this, where](::game::HandGrenade* g, Flow<void>& flow) {
        if (!may_explode(g, g->payloadPrefab(), where(g))) flow.skip();
    });
    Hook<::game::HandGrenade::M::Explode>::after(combat_, [this](::game::HandGrenade*, bool) { goes_off_ = {}; });
    Hook<::game::TechGrenade::M::Explode>::before(combat_, [this, upright](::game::TechGrenade* g, Flow<void>& flow) {
        if (!g->exploded() && !may_explode(g, g->explosionPrefab(), upright(g))) flow.skip();
    });
    Hook<::game::TechGrenade::M::Explode>::after(combat_, [this](::game::TechGrenade*, bool) { goes_off_ = {}; });
    // The grenade of the enemies' launcher. Copies of it count as exploded from the start.
    Hook<::game::NaniteGrenade::M::Explode>::before(combat_, [this, upright](::game::NaniteGrenade* g, Flow<void>& flow) {
        if (!app::is_host() || g->exploded()) return;
        const i32 thing = g->get_gameObject()->GetInstanceID();
        const rep::PeerId hand = COOP_MUT("what_he_throws_back_is_still_theirs") ? rep::kNoPeer : core_.hand_of_launched(thing);
        if (!core_.launched_explodes(thing, upright(g))) return flow.skip();
        goes_off_.doer = hand;
    });
    Hook<::game::NaniteGrenade::M::Explode>::after(combat_, [this](::game::NaniteGrenade*, bool) { goes_off_ = {}; });
    // Drones and mines live on the host. What a client does to its picture of one is none of this.
    Hook<::game::Weenie::M::Destruct>::before(combat_, [this, where](::game::Weenie* w, Flow<void>& flow) {
        if (!app::is_host() || w->_isDestroyed()) return;
        Blast b;
        b.item = content::index_of(il2::to_utf8(w->_weenieItemDef()._refId));
        b.entity = b.enemy = drone_of(w);
        b.pose = where(w);
        if (b.item != kNoItem && !core_.explodes(w->get_gameObject()->GetInstanceID(), b)) return flow.skip();
        goes_off_.doer = COOP_MUT("a_drone_is_never_shot_down") ? rep::kNoPeer : enemies::player_of(w->lastHitSource().entity);
    });
    Hook<::game::Weenie::M::Destruct>::after(combat_, [this](::game::Weenie*, bool) { goes_off_ = {}; });
    // It pulls for seconds, and of what it breaks in them the game says nothing about who has done it.
    using Pulls = Hook<::game::GravSinkExplosion::M::Update>;
    Pulls::before(combat_, [this](::game::GravSinkExplosion* self) {
        if (alone()) return;
        const rep::PeerId doer = port_.pictures.doer(self);
        core_.acts(doer != rep::kNoPeer ? doer : port_.pictures.thrower(self));
    });
    Pulls::after(combat_, [this](::game::GravSinkExplosion*, bool) { core_.acts(rep::kNoPeer); });
    // Fragments fly after the explosion is over. An enemy's hit has a source of its own.
    using Struck = Hook<::game::SosigLink::M::TakeHitDamage>;
    Struck::before(combat_, [this](::game::SosigLink*, ::game::HitSummary& hit, bool&, float&, float&, bool&, bool&, bool&, bool&, bool&, bool&) {
        if (app::is_host() && hit.Hits.m_Length > 0) core_.strikes(number_of(static_cast<::game::ProjectileEvent*>(hit.Hits.m_Buffer)->Instance));
    });
    Struck::after(combat_, [this](::game::SosigLink*, ::game::HitSummary&, bool&, float&, float&, bool&, bool&, bool&, bool&, bool&, bool&, bool) { core_.acts(rep::kNoPeer); });
    Hook<::game::PulseMine::M::Explode>::before(combat_, [this, upright](::game::PulseMine* m, Flow<void>& flow) {
        if (!app::is_host() || m->PState() == ::game::PulseMine_PulseMineState::Dead) return;
        Blast b;
        b.item = content::index_of("extref://footlong.base/PressureMine");
        b.entity = b.enemy = drone_of(m);
        b.pose = upright(m);
        if (b.item != kNoItem && !core_.explodes(m->get_gameObject()->GetInstanceID(), b)) flow.skip();
    });
}

bool Hooks::may_explode(::game::Component* grenade, ::game::GameObject* bursts, const Pose& pose) {
    if (alone()) return true;
    ::game::GameObject* object = grenade->get_gameObject();
    // Its owner decides when, and tells everybody.
    if (!items::mine(object)) return false;
    Blast b;
    b.item = item_of(grenade);
    if (b.item == kNoItem && content::more_than_the_game() && !COOP_MUT("his_own_grenade_is_told_to_nobody")) b.item = told_grenade(definition_of(grenade), bursts);
    b.entity = items::entity_of(object);
    b.by = COOP_MUT("who_has_it_has_thrown_it") ? app::self() : items::thrown_by(object);
    b.pose = pose;
    // Without a definition it is part of a scene, and nobody else could show it. One out of a pack has no entity, but it bursts for everybody.
    const bool may = b.item == kNoItem || core_.explodes(object->GetInstanceID(), b);
    goes_off_ = {};
    if (may) goes_off_.by = b.by, goes_off_.doer = COOP_MUT("a_touch_is_enough") ? app::self() : items::last_in_hand(b.entity);
    return may;
}

// ---- blows

void Hooks::install_blows() {
    Hook<::game::SosigHands_Hand::M::TryMeleeSwing>::after(combat_, [this](::game::SosigHands_Hand* hand, bool& started, bool) {
        if (started && app::is_host()) swings(hand);
    });

    // Both ways in which a club or a blade hurts ask this as the last of their questions, with what it has touched.
    Hook<::game::MeleeWeapon::M::IsSelfSosig>::before(combat_, [this](::game::MeleeWeapon* weapon, ::game::Collider*& touched, Flow<bool>& flow) {
        if (alone()) return;
        // A guest's hand has it in this game: it strikes enemies, and nobody else.
        if (led::whose_hand(weapon) != rep::kNoPeer) {
            if (!led::may_strike(weapon, touched)) flow.skip(true);
            return;
        }
        // What somebody else has thrown strikes on his machine. It flies here too, and if I had thrown it before him it
        // still counts as thrown by me: the game sees the end of a throw only at bodies that it moves itself.
        if (!items::mine(weapon)) return flow.skip(true);
        // Enemies hurt players with SosigMeleePlayerHitter and not with this. But the pictures of the others are bodies
        // like their own.
        ::game::SosigHoldable* held = weapon->sosigHoldable();
        if (il2::alive(held) && held->heldBy() && puppet::Puppet::of(touched)) return flow.skip(true);
        if (is_spared(touched) && !COOP_MUT("weapons_hurt_whom_they_touch")) flow.skip(true);  // it touches him, and does nothing: neither blade nor club
    });
    // Fists do not ask it. And a blade can stick in him already when friendly fire is switched off: it comes out again, and that is all.
    Hook<::game::SosigLink::M::BluntHit>::before(
        combat_, [this](::game::SosigLink* link, ::game::BluntHitSummary& blow, Flow<void>& flow) {
            if ((is_spared(link) && !COOP_MUT("fists_know_no_friends")) || by_a_still_hand(blow)) flow.skip();
        },
        il2::Order::First);
    // The game asks no blade about the hand. Against enemies that stays; another player who runs into a knife that I only hold is not cut.
    // And what has no edge is a claw, a pick, the head of an axe: with a blow it goes in, or not at all.
    Hook<::game::MeleeBlade::M::TryStartCut>::before(
        combat_, [this](::game::MeleeBlade* blade, ::game::Collider*& met, Vec3&, Vec3&, Vec3&, Vec3&, Flow<void>& flow) {
            if (alone()) return;
            const puppet::Puppet* body = puppet::Puppet::of(met);
            if (!body || body->spec().role != puppet::Role::Player) return;
            if (in_a_still_hand(blade->weapon()) && !COOP_MUT("a_still_blade_cuts_a_player")) return flow.skip();
            if (blade->edges() == ::game::MeleeBlade_Edges::None && core_.pushed_on(blade->weapon().get(), bodies::player_of(body->spec().entity))) flow.skip();
        },
        il2::Order::First);
    Hook<::game::SosigLink::M::UpdateCut>::before(
        combat_, [this](::game::SosigLink* link, ::game::MeleeBlade_Cut*&, Flow<void>& flow) {
            if (is_spared(link) && !COOP_MUT("blades_cut_on")) flow.skip();
        },
        il2::Order::First);
    Hook<::game::SosigLink::M::EndCut>::before(
        combat_, [this](::game::SosigLink* link, ::game::MeleeBlade_Cut*& cut, Flow<void>& flow) {
            if (!is_spared(link) || COOP_MUT("a_wound_opens_as_the_blade_comes_out")) return;
            link->cutStates()->Remove(cut);
            flow.skip();
        },
        il2::Order::First);

    // It asks for the boxes of my player. What the others see of him is his body, and that can be struck as well.
    Hook<::game::SosigMeleePlayerHitter::M::CheckForHit>::after(combat_, [this](::game::SosigMeleePlayerHitter* hitter, il2::Ref<::game::Collider>& hit, bool& found, bool) {
        const Pose here = il2::fast::pose(hitter->get_transform());
        const float half = hitter->height() * 0.5f;
        ::game::Collider* box = nullptr;
        if (!touches_me(here.point({0, 0, half}), here.point({0, 0, -half}), hitter->radius(), box)) return;
        hit = box;
        found = box != nullptr;
    });
    Hook<::game::PlayerHitbox::M::MeleeHit>::before(combat_, [this](::game::PlayerHitbox*, ::game::DamageSummary& blow) {
        if (blow_at_) blow.position = *blow_at_;
        blow_at_.reset();
    });

    Hook<::game::Weenie::M::BluntHit>::before(combat_, [this](::game::Weenie* w, ::game::BluntHitSummary& blow, Flow<void>& flow) {
        if (!drone_may_feel(w, blow)) flow.skip();
    });
}

bool Hooks::is_spared(::game::Component* touched) const {
    if (alone() || port_.friendly_fire() || !touched) return false;
    puppet::Puppet* body = puppet::Puppet::of(touched);
    return body && body->spec().role == puppet::Role::Player && core_.spares(app::self(), bodies::player_of(body->spec().entity));
}

bool Hooks::touches_me(Vec3 a, Vec3 b, float radius, ::game::Collider*& box) {
    blow_at_.reset();
    box = nullptr;
    if (alone() || !bodies::body_can_be_hit()) return false;
    if (const auto struck = core_.struck_by({a, b, radius})) {
        box = port_.me.collider(struck->box);
        blow_at_ = struck->at;
    }
    return true;
}

void Hooks::swings(::game::SosigHands_Hand* hand) {
    ::game::SosigHoldable* weapon = hand->Holding_backing();
    ::game::ItemSosigHoldableDef* definition = il2::alive(weapon) ? weapon->Def_backing().get() : nullptr;
    ::game::ItemSosigHoldableDef_MeleeAttack* attack = hand->CurrentMeleeAttack_backing();
    ::game::SosigHandAnim* anim = hand->meleeSwingAnimState().anim;
    ::game::Sosig* sosig = il2::alive(hand->hands().get()) ? hand->hands()->sosig().get() : nullptr;
    auto* manager = standing<::game::AIManager>();
    const float speed = hand->meleeSwingAnimState().speed;
    if (!il2::alive(definition) || !attack || !il2::alive(anim) || !anim->damageCurve() || !manager || speed <= 0) return;
    if (!il2::alive(weapon->playerHitter().get())) return;  // it hurts no player
    const rep::EntityId enemy = enemy_of(sosig), blade = items::entity_of(weapon);
    if (enemy == rep::kNoEntity || blade == rep::kNoEntity) return;

    // SosigHandAnim.Evaluate: it hurts while this curve is above a half.
    constexpr float kStep = 0.01f;
    float from = -1, to = -1;
    for (float t = 0; t <= anim->length(); t += kStep)
        if (anim->damageCurve()->Evaluate(t) > 0.5f) {
            if (from < 0) from = t;
            to = t + kStep;
        }
    if (from < 0) return;
    Swing s;
    s.weapon = blade;
    s.item = weapon_of(weapon);
    s.from = from / speed;
    s.to = to / speed;
    s.amount = definition->playerMeleeDamage() * attack->playerDamageMultiplier() *
               manager->get_StatEffects()->meleeDamage()->Get(reinterpret_cast<::game::ISosigStatProvider*>(sosig));
    core_.enemy_swings(enemy, s);
}

bool Hooks::drone_may_feel(::game::Weenie* weenie, const ::game::BluntHitSummary& blow) {
    if (by_a_still_hand(blow)) return false;
    if (!app::is_client()) return true;
    const rep::EntityId drone = drone_of(weenie);
    if (drone == rep::kNoEntity) return true;
    Pose frame;
    if (!port_.piece_pose(drone, 0, frame)) return false;
    ::game::Collider* weapon = blow.collider.get();
    const Item item = il2::alive(weapon) && !il2::get_component_in_parent<::game::HandCollider>(weapon) ? weapon_of(weapon) : kNoItem;
    core_.drone_struck(drone, frame, item, blow.strength, u8(blow.soundClass), blow.position, blow.normal);
    return false;
}

// ---- my player, his account

void Hooks::install_player() {
    // First and always: what is not counted here must not reach any list of the game.
    Hook<::game::EventTracker::M::Track>::before(
        combat_,
        [this](::game::EventTracker*, ::game::EventTracker_EventType& type, il2::Object*& source, il2::Array<il2::Object*>*& data, Flow<void>& flow) {
            if (type == ::game::EventTracker_EventType::Shoot || alone()) return;
            if (!counts(type, source, data)) flow.skip();
        },
        il2::Order::First);

    Hook<::game::DifficultyManager::M::GetCurrentDifficulty>::before(combat_, [](::game::DifficultyManager*, Flow<::game::DifficultyManager_Difficulty>& flow) {
        if (const run::Difficulty* hosts = run::difficulty())
            flow.skip({::game::DifficultyManager_Damage(hosts->player_damage), ::game::DifficultyManager_Damage(hosts->enemy_damage),
                       ::game::DifficultyManager_PowerupDuration(hosts->powerup_duration)});
    });

    // A pit takes whatever falls into it, also the pictures of others.
    Hook<::game::DeathTrigger::M::OnTriggerEnter>::before(combat_, [](::game::DeathTrigger*, ::game::Collider*& other, Flow<void>& flow) {
        if (alone() || !il2::alive(other) || il2::get_component<::game::Player>(other)) return;
        ::game::Rigidbody* body = other->get_attachedRigidbody();
        if (il2::alive(body) && (puppet::Puppet::of(body) || !items::mine(body))) flow.skip();
    });

    Hook<::game::PowerupCapsule::M::Crush>::before(combat_, [this](::game::PowerupCapsule* capsule, ::game::Player_Handedness& hand) {
        if (alone() || capsule->crushed()) return;
        Capsule c;
        c.item = item_of(capsule);
        c.entity = items::entity_of(capsule);
        c.hand = hand == ::game::Player_Handedness::Right ? 1 : 0;
        c.pose = il2::fast::pose(capsule->get_transform());
        core_.crushed(c);
    });
}

bool Hooks::counts(::game::EventTracker_EventType type, il2::Object* source, il2::Array<il2::Object*>* data) {
    using Type = ::game::EventTracker_EventType;
    const auto at = [&](int i) { return data && data->size() > i ? (*data)[i] : nullptr; };
    Deed deed;
    deed.what = Deed::What::Harm;
    deed.to_me = il2::is<::game::Player>(source);
    const ::game::DamageSource* who = nullptr;
    switch (type) {
        case Type::Kill:
            if (il2::Object* o = at(1); o && il2::is<::game::DamageSource>(o)) who = &il2::unbox<::game::DamageSource>(o);
            break;
        case Type::TakeDamage:
            if (il2::Object* o = at(0); o && il2::is<::game::DamageSummary>(o)) who = &il2::unbox<::game::DamageSummary>(o).source;
            break;
        case Type::HitWithProjectile:
            if (il2::Object* o = at(0); o && il2::is<::game::ProjectileSource>(o)) who = &il2::unbox<::game::ProjectileSource>(o).Source;
            break;
        case Type::HitWithMelee:
            if (il2::Object* o = at(0); o && il2::is<::game::DamageSource>(o)) who = &il2::unbox<::game::DamageSource>(o);
            break;
        case Type::Explode:  // once for every fragment
            if (auto* fragments = il2::try_cast<::game::FragExplosion>(source)) who = &fragments->damageSource();
            break;
        default: deed.what = Deed::What::Other; break;
    }
    if (who) deed.culprit = culprit_of(*who);
    // On the host the game says here what the hits of others have done, also those of fragments a moment after the blast.
    if (type == Type::TakeDamage && app::is_host() && deed.culprit != rep::kNoPeer)
        if (auto* sosig = il2::try_cast<::game::Sosig>(source))
            if (const rep::EntityId enemy = enemy_of(sosig); enemy != rep::kNoEntity && (!enemies::spared_by_guests(enemy) || COOP_MUT("harm_that_is_none_counts"))) core_.damage_by(deed.culprit, enemy, il2::unbox<::game::DamageSummary>(at(0)).amount, is_nobody(*who));
    if (type == Type::Kill && app::is_host())
        if (auto* body = il2::try_cast<::game::SosigBody>(source))
            if (const rep::EntityId enemy = enemy_of(body->sosig())) core_.dies(enemy);
    return counts_for_me(deed, app::self());
}

}  // namespace coop::combat::glue
