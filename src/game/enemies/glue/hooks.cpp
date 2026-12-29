// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.System/ExternalReference_1.hpp"
#include "gen/Footlong.Damage/DamageSummary.hpp"
#include "gen/Footlong/AIManager.hpp"
#include "gen/Footlong/AIManager_Team.hpp"
#include "gen/Footlong/EnemyEncounter.hpp"
#include "gen/Footlong/GeneratedLevel.hpp"
#include "gen/Footlong/HallwayContents.hpp"
#include "gen/Footlong/HallwayContents_CellFilter.hpp"
#include "gen/Footlong/LevelLayout.hpp"
#include "gen/Footlong/LevelLayoutUtils.hpp"
#include "gen/Footlong/LevelLayoutUtils_CivilianSpawner.hpp"
#include "gen/Footlong/LevelLayoutUtils_EnemyEncounterGroup.hpp"
#include "gen/Footlong/LevelLayoutUtils_HallEnemies.hpp"
#include "gen/Footlong/LevelLayoutUtils_PatrolHall.hpp"
#include "gen/Footlong/NPCIdentity.hpp"
#include "gen/Footlong/NaniteCube.hpp"
#include "gen/Footlong/PROccludable.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/PlayerHitbox.hpp"
#include "gen/Footlong/PulseMine.hpp"
#include "gen/Footlong/PulseMine_PulseMineState.hpp"
#include "gen/Footlong/RoomPlan.hpp"
#include "gen/Footlong/SecuritySystem.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBehavior.hpp"
#include "gen/Footlong/SosigBehaviorGuard.hpp"
#include "gen/Footlong/SosigBehaviorPatrol.hpp"
#include "gen/Footlong/SosigBehaviorTriggerAlarm.hpp"
#include "gen/Footlong/SosigBehavior_PeriodicRandomizer.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigBody_EBodyState.hpp"
#include "gen/Footlong/SosigBrain.hpp"
#include "gen/Footlong/SosigVoice_Line.hpp"
#include "gen/Footlong/SosigDamageRenderer.hpp"
#include "gen/Footlong/SosigDamageRenderer_DamageRendererInput.hpp"
#include "gen/Footlong/SosigExtruder.hpp"
#include "gen/Footlong/SosigExtruder_PostProcessSosig.hpp"
#include "gen/Footlong/SosigHands_Hand.hpp"
#include "gen/Footlong/SosigHoldable.hpp"
#include "gen/Footlong/SosigLink.hpp"
#include "gen/Footlong/SosigNPCSpawner.hpp"
#include "gen/Footlong/SosigNaniteGrowths.hpp"
#include "gen/Footlong/SosigProfile.hpp"
#include "gen/Footlong/SosigSpawner.hpp"
#include "gen/Footlong/SosigSpawnerGun.hpp"
#include "gen/Footlong/SosigSpawnerGun_SelectorUI.hpp"
#include "gen/Footlong/SosigSpawnerGun_SelectorUI_SosigOption.hpp"
#include "gen/Footlong/SosigSquadDef.hpp"
#include "gen/Footlong/SosigWearable.hpp"
#include "gen/Footlong/SosigWearable_HardAttach.hpp"
#include "gen/Footlong/Threat.hpp"
#include "gen/Footlong/TurretBase.hpp"
#include "gen/Footlong/Weenie.hpp"
#include "gen/Footlong/WeenieMeathack.hpp"
#include "gen/Footlong/WeenieSpawner.hpp"
#include "gen/FootlongAI/AIBuild.hpp"
#include "gen/Unity.Entities/Entity.hpp"
#include "gen/Unity.Entities/EntityManager.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Random.hpp"
#include "gen/UnityEngine.CoreModule/Random_State.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Physics.hpp"
#include "gen/UnityEngine.PhysicsModule/QueryTriggerInteraction.hpp"
#include "gen/UnityEngine.UI/Slider.hpp"
#include "gen/UnityEngine.UI/Toggle.hpp"

#include "game/enemies/glue/hooks.hpp"

#include <algorithm>
#include <bit>

#include "base/mutation.hpp"
#include "game/applying.hpp"
#include "game/combat/combat.hpp"
#include "game/enemies/enemies.hpp"
#include "game/enemies/glue/common.hpp"
#include "game/enemies/glue/real.hpp"
#include "game/items/items.hpp"
#include "game/puppet/puppet.hpp"
#include "game/run/run.hpp"
#include "game/run/size.hpp"
#include "game/scene/scene.hpp"
#include "mod/module.hpp"
#include "rep/replicator.hpp"

namespace coop::enemies::glue {

namespace app = mod::app;
using il2::Flow;
using il2::Hook;

namespace {

/// All enemies are everybody's here, and this machine has the real ones. In the hub only the people one can talk to are.
bool sharing() { return app::is_host() && scene::current().kind != scene::Kind::Hub; }
/// Enemies come from the host. Already while the level is being built.
bool guest() { return app::is_client() && scene::blocks_spawns(); }

template <class Signature>
struct Skip;
template <class... P>
struct Skip<void(P...)> {
    void operator()(P&..., Flow<void>& flow) const {
        if (guest() && !COOP_MUT("levels_of_guests_have_enemies")) flow.skip();
    }
};
/// This method of the game does nothing on a guest.
template <class Method>
void nobody_comes(Feature& feature) {
    Hook<Method>::before(feature, Skip<typename Method::Signature>{});
}

}  // namespace

void Hooks::install() {
    install_spawns();
    install_larger_levels();
    install_ghosts();
    install_tools();
    install_wounds();
    install_minds();
    install_growths();
    install_drones();
    install_people();
}

/// What the last frame has left open, because the game has thrown in between.
void Hooks::frame_starts() {
    person_.reset();
    gun_is_making_ = popping_ = false;
    if (std::exchange(growing_, false)) ::game::Random::set_state(std::bit_cast<::game::Random_State>(chance_));
    give_back_the_wave();
}

void Hooks::let_go() {
    frame_starts();
    grabs_refused_ = 0;
    hidden_.clear();
    shapes_.reset();
    try_to("where people look", [this] { they_look_by_chance(); });
}

// ---- who is made

void Hooks::install_spawns() {
    // Whoever calls these has drawn the seed for them before, and none of them gives anything back: without them a level is
    // built exactly as it is on the host.
    using Utils = ::game::LevelLayoutUtils::M;
    nobody_comes<Utils::SpawnEnemyEncounter_EnemyEncounterGroup_RoomPlan_Boolean_Int32>(feature_);
    nobody_comes<Utils::SpawnEnemyEncounter_EnemyEncounterGroup_GameObject_Single_Boolean_Int32>(feature_);
    nobody_comes<Utils::SpawnHallPatrol>(feature_);
    nobody_comes<Utils::SpawnSquad>(feature_);
    nobody_comes<::game::LevelLayoutUtils_CivilianSpawner::M::Spawn>(feature_);
    nobody_comes<::game::HallwayContents::M::SpawnAmbientEnemies>(feature_);
    nobody_comes<::game::SosigSpawner::M::SpawnAsync_SosigProfile>(feature_);
    // With something to do afterwards it is the tube of a person whom one can talk to.
    Hook<::game::SosigExtruder::M::ExtrudeSosig>::before(
        feature_, [](::game::SosigExtruder*, ::game::SosigProfile*&, ::game::AIManager_Team&, ::game::SosigExtruder_PostProcessSosig*& then, Flow<void>& flow) {
            if (guest() && !then) flow.skip();
        });
    // Null is what it answers when there is no such drone.
    Hook<::game::WeenieSpawner::M::Spawn_ItemDef>::before(feature_, [](::game::WeenieSpawner*, ::game::ItemDef*&, Flow<::game::Weenie*>& flow) {
        if (guest()) flow.skip(nullptr);
    });

    using Person = Hook<::game::SosigNPCSpawner::M::Spawn>;
    Person::before(feature_, [this](::game::SosigNPCSpawner* s) {
        if (app::role() != app::Role::None) person_ = seed_of_person(il2::to_utf8(s->identity()._refId));
    });
    Person::after(feature_, [this](::game::SosigNPCSpawner*, bool) { person_.reset(); });

    using Spawn = Hook<::game::AIManager::M::SpawnSosig>;
    Spawn::before(feature_, [this](::game::AIManager*, ::game::SosigProfile*&, Vec3&, Quat&, ::game::AIManager_Team&, i32& seed) {
        if (person_) seed = *std::exchange(person_, std::nullopt);
    });
    Spawn::after(feature_, [this](::game::AIManager*, ::game::SosigProfile*&, Vec3&, Quat&, ::game::AIManager_Team&, i32&, ::game::Sosig*& made, bool) {
        if (!il2::alive(made)) return;
        if (guest()) {
            a_.strays.made(made);
            a_.strays_kept.emplace_back(made);
        } else if (gun_is_making_ && a_.host) {
            a_.host->made_by_gun(made);
        }
    });
}

// ---- more of them for more players

void Hooks::install_larger_levels() {
    // Which halls the game sends its own patrols into is noted: into the same ones others are sent when the level is finished (level_crowd.hpp).
    using Patrols = Hook<::game::LevelLayoutUtils::M::SpawnHallPatrol>;
    Patrols::before(feature_, [this](::game::LevelLayoutUtils_PatrolHall&, ::game::LevelLayout*&, ::game::LevelLayoutUtils_HallEnemies& enemies, i32& seed) {
        if (!sharing() || run::level_is_for() < 2) return;
        seed = a_.crowd.luck_of_next_hall(seed);
        if (run::stage_of(run::current().level) == run::kFloodedStage && !COOP_MUT("halls_are_flooded"))
            enemies.maxPerHall = std::min(enemies.maxPerHall, run::kPatrolsInAHall);
    });
    Patrols::after(feature_, [this](::game::LevelLayoutUtils_PatrolHall& hall, ::game::LevelLayout*& layout, ::game::LevelLayoutUtils_HallEnemies& enemies, i32&, bool ran) {
        if (ran && sharing()) a_.crowd.hall(hall, layout, enemies);
    });

    using Wave = Hook<::game::SecuritySystem::M::SpawnAlertSosigs>;
    Wave::before(feature_, [this](::game::SecuritySystem* security) {
        if (sharing()) send_our_wave(security);
    });
    Wave::after(feature_, [this](::game::SecuritySystem*, bool) { give_back_the_wave(); });
}

void Hooks::send_our_wave(::game::SecuritySystem* security) {
    // Those who are there now, and not those for whom the level was made: nobody has to stand up to a wave for somebody who has left, or who only watches.
    int players = 0;
    for (rep::PeerId p = 0; p < rep::kMaxPeers; p++) players += app::registry().phase(p) != rep::PeerPhase::Absent && (!run::watching(p) || COOP_MUT("the_wave_counts_watchers"));
    const int stage = run::stage_of(run::current().level);
    wave_ = security;
    stock_wave_ = security->maxResponseSosigs();
    stock_side_ = i32(security->sosigTeam());
    security->maxResponseSosigs() = run::responders(stage, players, stock_wave_, a_.crowd.census().with_a_brain());
    if (wave_is_infected(stage) && !COOP_MUT("the_wave_fights_the_infected")) security->sosigTeam() = ::game::AIManager_Team::Infected;
}

void Hooks::give_back_the_wave() {
    if (wave_.get() && !COOP_MUT("the_wave_stays_large")) {
        wave_->maxResponseSosigs() = stock_wave_;
        wave_->sosigTeam() = ::game::AIManager_Team(stock_side_);
    }
    wave_.reset();
}

// ---- tools of a sandbox

void Hooks::install_tools() {
    using Gun = Hook<::game::SosigSpawnerGun::M::SpawnSosig>;
    Gun::before(feature_, [this](::game::SosigSpawnerGun* gun, Vec3& at, Flow<void>& flow) {
        if (!gun_fires(gun, at)) flow.skip();
    });
    Gun::after(feature_, [this](::game::SosigSpawnerGun*, Vec3&, bool) { gun_is_making_ = false; });

    // The other gun, and pits. A puppet has all parts of a sosig, but it is not for the game to destroy it.
    Hook<::game::Sosig::M::DestroySosig>::before(feature_, [this](::game::Sosig* sosig, bool&, bool&, Flow<void>& flow) {
        if (app::role() == app::Role::None) return;
        const puppet::Puppet* p = puppet::Puppet::of(sosig);
        if (!p) return;
        flow.skip();
        if (!a_.client || p->spec().role != puppet::Role::Enemy || p->spec().entity == rep::kNoEntity) return;
        std::vector<u8> bytes;
        Order o;
        o.what = Order::What::Remove;
        app::registry().send_event(p->spec().entity, kOrder, pack(bytes, o), rep::Audience::host(), rep::Delivery::Ordered);
    });
}

// ---- a dead host

void Hooks::install_ghosts() {
    // Twenty times a second the game writes down who its player is. Who is only neutral is not shot at, but he is still perceived, and in the memory of an
    // enemy he would stand in the place of the friend beside whom he walks.
    Hook<::game::Player::M::IAIWrite_Write>::after(feature_, [](::game::Player*, ::game::Entity& entity, ::game::EntityManager& manager, bool) {
        if (!app::is_host() || !scene::ghost() || COOP_MUT("enemies_remember_the_watcher")) return;
        ::game::AIBuild{entity, manager}.SetMaxRange(0);
    });
}

/// May the game make him here?
bool Hooks::gun_fires(::game::SosigSpawnerGun* gun, Vec3 at) {
    if (app::role() == app::Role::None || scene::current().kind == scene::Kind::Hub) return true;
    if (app::is_host()) {
        gun_is_making_ = a_.host && a_.host->gun_may_make();
        return gun_is_making_ || !a_.host;
    }
    ::game::SosigSpawnerGun_SelectorUI* ui = gun->ui();
    ::game::SosigSpawnerGun_SelectorUI_SosigOption* chosen = ui ? ui->selectedSosig().get() : nullptr;
    ::game::SosigProfile* profile = chosen ? chosen->profile().get() : nullptr;
    if (!il2::alive(profile) || !app::in_world()) return false;
    const auto on = [](::game::Toggle* t) { return il2::alive(t) && t->m_IsOn(); };
    const auto level = [](::game::Slider* s) { return il2::alive(s) ? u8(std::clamp(s->get_value(), 0.0f, 255.0f)) : u8(0); };
    Order o;
    o.profile = il2::to_utf8(profile->RefId()._refId);
    o.team = u8(ui->team());
    o.neutral = on(ui->neutralSecurityToggle());
    o.passive = on(ui->noAIToggle());
    o.immortal = on(ui->infiniteHealthToggle());
    o.own_stats = on(ui->overrideStatsToggle());
    if (o.own_stats)
        o.stats = {level(ui->statSliderAlacrity()),     level(ui->statSliderBrawn()), level(ui->statSliderPerception()), level(ui->statSliderReflex()),
                   level(ui->statSliderCoordination()), level(ui->statSliderGrit()),  level(ui->statSliderNerve())};
    o.at = at;
    o.yaw = ::game::Random::get_value() * 2 * kPi;
    std::vector<u8> bytes;
    app::registry().send_event(rep::kNoEntity, kOrder, pack(bytes, o), rep::Audience::host(), rep::Delivery::Ordered);
    return false;
}

// ---- wounds, on the host

void Hooks::install_wounds() {
    // Before: with the gore of the host's settings switched off the game does nothing in there.
    Hook<::game::SosigDamageRenderer::M::AddDamage>::before(
        feature_, [this](::game::SosigDamageRenderer* skin, Vec3& at, float& radius, float& damage, float& deform, float&) {
            wounded(skin, at, radius, at, radius, false, damage, deform);
        });
    Hook<::game::SosigDamageRenderer::M::AddDamageLine>::before(
        feature_, [this](::game::SosigDamageRenderer* skin, Vec3& from, float& radius, Vec3& to, float& to_radius, float& damage, float& deform, float&) {
            wounded(skin, from, radius, to, to_radius, true, damage, deform);
        });
    // By a drone that heals: 1 takes a 255th of all paint away.
    Hook<::game::SosigDamageRenderer::M::HealDamage>::before(feature_, [this](::game::SosigDamageRenderer* skin, float& damage, float&, float&) {
        if (!a_.host) return;
        if (auto* body = il2::get_component_in_parent<::game::SosigBody>(skin, true)) a_.host->healed(body->sosig(), damage / 255);
    });

    Hook<::game::SosigBody::M::AddBleeding_Single_Nullable_DamageSummary>::after(
        feature_, [this](::game::SosigBody* body, float&, il2::Nullable<::game::DamageSummary>& hit, bool ran) {
            if (ran && a_.host && hit.has) bleeds(body, hit.value.position, hit.value.normal);
        });
    Hook<::game::SosigBody::M::AddBleeding_Single_Vector3_Vector3_Transform>::after(
        feature_, [this](::game::SosigBody* body, float&, Vec3& at, Vec3& normal, ::game::Transform*&, bool ran) {
            if (ran) bleeds(body, at, normal);
        });

    // SosigBody.ExplodeLink makes the same strength of the noise out of the damage.
    Hook<::game::SosigBody::M::ExplodeLink>::before(feature_, [this](::game::SosigBody* body, ::game::SosigLink*& link, ::game::DamageSummary& damage) {
        if (a_.host && il2::alive(link)) a_.host->burst(body->sosig(), link->linkIndex(), clamp01(damage.amount / 10));
    });
    // First: what others do in here is already about a dead one. Dying can burst him and cut him, and both let him die once more.
    Hook<::game::SosigBody::M::Die>::before(
        feature_,
        [this](::game::SosigBody* body, ::game::DamageSummary& hit) {
            if (!a_.host || body->BodyState_backing() == ::game::SosigBody_EBodyState::Dead) return;
            a_.host->died(body->sosig(), COOP_MUT("nobody_has_killed_him") ? rep::kNoPeer : combat::who_did(hit.source));
            // He says another thing when it was the player, and the game asks for its own only. By a fist he does not know who it was: that names nobody.
            const rep::PeerId by = player_of(hit.source.entity);
            ::game::Sosig* he = body->sosig();
            blames_ = by != rep::kNoPeer && by != app::self() && il2::alive(he) ? he->brain().get() : nullptr;
        },
        il2::Order::First);
    Hook<::game::SosigBrain::M::Speak_Line>::before(feature_, [this](::game::SosigBrain* brain, ::game::SosigVoice_Line& line) {
        if (line != ::game::SosigVoice_Line::Death || blames_ != brain || !brain) return;
        blames_ = nullptr;
        if (!COOP_MUT("he_does_not_say_who_it_was")) line = ::game::SosigVoice_Line::DeathFromPlayer;
    });
}

void Hooks::wounded(::game::SosigDamageRenderer* skin, Vec3 from, float radius, Vec3 to, float to_radius, bool line, float damage, float deform) {
    if (!a_.host || popping_) return;
    auto* body = il2::get_component_in_parent<::game::SosigBody>(skin, true);
    if (!body) return;
    ::game::Sosig* sosig = body->sosig();
    const rep::EntityId id = a_.host->entity_of(sosig);
    RealEnemy* real = a_.host->enemy(id);
    if (!real) return;
    puppet::Links links;
    for (Pose& p : links) p.p = {0, -1e6f, 0};  // who has burst is far away
    real->pose(links);
    puppet::Mark mark;
    mark.link = u8(puppet::nearest_link(links, from).link);
    const Pose to_link = COOP_MUT("wounds_are_told_in_the_world") ? Pose{} : inverse(links[mark.link]);
    mark.line = line;
    mark.at = to_link.point(from);
    mark.to = to_link.point(to);
    mark.radius = radius;
    mark.to_radius = to_radius;
    mark.damage = damage;
    mark.deform = deform;
    a_.host->wounded(sosig, mark);
}

void Hooks::bleeds(::game::SosigBody* body, Vec3 at, Vec3 normal) {
    if (!a_.host) return;
    ::game::Sosig* sosig = body->sosig();
    RealEnemy* real = a_.host->enemy(a_.host->entity_of(sosig));
    if (!real) return;
    puppet::Links links;
    for (Pose& p : links) p.p = {0, -1e6f, 0};
    real->pose(links);
    const int link = puppet::nearest_link(links, at).link;
    const Pose to_link = inverse(links[size_t(link)]);
    a_.host->bleeds(sosig, link, to_link.point(at), to_link.q * normal);
}

// ---- what they see and want, on the host

void Hooks::install_minds() {
    // What our own player cannot see stands still, and bodies stand up straight. The others can see it.
    Hook<::game::PROccludable::M::get_SuperOccluded>::after(feature_, [this](::game::PROccludable* self, bool& hidden, bool) {
        if (hidden && app::is_host() && stays_awake(self) && !COOP_MUT("frozen_before_the_eyes_of_a_guest")) hidden = false;
    });

    Hook<::game::SosigBehaviorTriggerAlarm::M::ShouldTryToTriggerAlarm>::after(feature_, [this](::game::SosigBehaviorTriggerAlarm* self, bool& runs, bool) {
        if (!runs && sharing() && runs_for_the_alarm(self) && !COOP_MUT("guests_are_no_reason_for_alarm")) runs = true;
    });

    // A weapon in the hand of another player is switched off here, or awake beside whom he can strike with it, and enemies must not find it. One that
    // an enemy has in his own hand can be switched off as well: with a gun in each hand he puts one away to reload, and gets it back like that.
    Hook<::game::SosigHoldable::M::get_IsBeingHeldByPlayer>::after(feature_, [](::game::SosigHoldable* self, bool& held, bool) {
        if (held || !sharing() || (self->heldBy() && !COOP_MUT("switched_off_is_a_players"))) return;
        ::game::GameObject* object = self->get_gameObject();
        held = !il2::fast::active_self(object) || (items::in_a_friends_hand(object) && !COOP_MUT("he_goes_for_the_stick_in_a_hand"));
    });
    // What a guest has left lying there has to become the host's first. He tries again five times a second.
    Hook<::game::SosigHands_Hand::M::Grab>::before(feature_, [this](::game::SosigHands_Hand*, ::game::SosigHoldable*& what, Flow<void>& flow) {
        if (!sharing() || !il2::alive(what) || items::secure(what->get_gameObject()) || COOP_MUT("enemies_take_what_is_not_the_hosts")) return;
        grabs_refused_++;
        flow.skip();
    });

    // Turrets of a guest are told whom they have.
    Hook<::game::TurretBase::M::OnThink>::before(feature_, [](::game::TurretBase*, ::game::Entity&, ::game::EntityManager&, Flow<void>& flow) {
        if (guest()) flow.skip();
    });
}

bool Hooks::stays_awake(::game::PROccludable* self) {
    auto [it, first] = hidden_.try_emplace(self);
    Hidden& h = it->second;
    if (first) {
        h.self = self;
        h.body = il2::get_component<::game::SosigBody>(self);
    }
    ::game::SosigBody* body = h.body.live();
    if (!sharing() && (!body || !common(body->sosig()) || COOP_MUT("he_freezes_when_the_host_looks_away"))) return false;
    const bool lies = body && body->BodyState_backing() != ::game::SosigBody_EBodyState::InControl;
    if (const float now = il2::fast::unscaled_time(); now >= h.asked + 0.25f || now < h.asked) {
        h.asked = now;
        h.near = !a_.players.may_freeze(il2::fast::position(self->get_transform()), false);
    }
    return lies || h.near;
}

/// The game's own question with one word changed: it is not only our own player who can be the threat.
bool Hooks::runs_for_the_alarm(::game::SosigBehaviorTriggerAlarm* self) const {
    ::game::SosigBrain* brain = self->brain();
    if (!il2::alive(brain) || !il2::alive(brain->sosig().get()) || brain->sosig()->team() != ::game::AIManager_Team::Hostile) return false;
    ::game::Threat& threat = brain->_mainThreat();
    const rep::PeerId who = player_of(threat.entity);
    if (who == rep::kNoPeer || who == app::self() || !threat.IsValid(brain->threatMemoryTime())) return false;
    using Security = ::game::SecuritySystem;
    return Security::get_Exists() && !Security::get_AlertActive() && Security::get_TimeSinceAlertActive() > self->cooldownAfterAlertEnds();
}

// ---- what grows on the infected

void Hooks::install_growths() {
    // The game draws them from its own chance. On the host that is a number that the others get too.
    using Grow = Hook<::game::SosigNaniteGrowths::M::Start>;
    Grow::before(feature_, [this](::game::SosigNaniteGrowths* self) {
        growing_ = false;
        if (!sharing()) return;
        auto* sosig = il2::get_component<::game::Sosig>(self);
        if (!sosig || puppet::Puppet::of(sosig)) return;
        chance_ = std::bit_cast<std::array<i32, 4>>(::game::Random::get_state());
        growing_ = true;
        ::game::Random::InitState(COOP_MUT("growths_are_never_the_same") ? 1 : a_.game.seed_for_growths(sosig));
    });
    Grow::after(feature_, [this](::game::SosigNaniteGrowths*, bool) {
        if (std::exchange(growing_, false)) ::game::Random::set_state(std::bit_cast<::game::Random_State>(chance_));
    });

    using Pop = Hook<::game::SosigNaniteGrowths::M::GrowthPop>;
    Pop::before(feature_, [this](::game::SosigNaniteGrowths*, ::game::GameObject*&) { popping_ = true; });
    Pop::after(feature_, [this](::game::SosigNaniteGrowths*, ::game::GameObject*&, bool) { popping_ = false; });

    Hook<::game::NaniteCube::M::Shatter>::before(feature_, [this](::game::NaniteCube* cube) {
        if (a_.client && !cube->isShattered() && !game::Applying::active()) growth_breaks(cube);
    });
}

/// My player has broken a growth on a picture.
void Hooks::growth_breaks(::game::NaniteCube* cube) {
    const puppet::Puppet* p = puppet::Puppet::of(cube);
    if (!p || p->spec().role != puppet::Role::Enemy || p->spec().entity == rep::kNoEntity) return;
    if (const int point = p->growth_at(cube); point >= 0) a_.client->growth_broken(p->spec().entity, point);
}

// ---- people one can talk to

std::optional<i32> Hooks::common(::game::Sosig* he) const {
    if (app::role() == app::Role::None || !il2::alive(he)) return std::nullopt;
    if (app::is_client()) {
        const puppet::Puppet* p = puppet::Puppet::of(he);
        return p && p->lent() ? std::optional(p->spec().seed) : std::nullopt;
    }
    if (!a_.host || !il2::alive(he->identity().get())) return std::nullopt;
    const auto* real = static_cast<const Real*>(a_.host->enemy(a_.host->entity_of(he)));
    return real ? std::optional(real->seed()) : std::nullopt;
}

void Hooks::install_people() {
    // A guest's hand at his hat goes on holding his head: the hat is on the host's, and comes from there into this hand.
    Hook<::game::SosigWearable::M::GrabbedWhileWorn>::before(
        feature_, [this](::game::SosigWearable* piece, ::game::InteractionHand*&, ::game::SosigWearable_HardAttach*&, Flow<void>& flow) {
            ::game::SosigBody* body = app::is_client() ? piece->WornBy_backing().get() : nullptr;
            if (il2::alive(body) && common(body->sosig()) && !COOP_MUT("the_guest_takes_it_for_himself")) flow.skip();
        });
    Hook<::game::SosigBehaviorGuard::M::Tick>::before(feature_, [this](::game::SosigBehaviorGuard* self, float&) { keeps_watch(self); });
}

constexpr float kNever = 1e9f;

/// All that a guard does by chance is where he looks. Without a word about it he looks the same way on all machines, and does not spin round when he falls and is put where the
/// host's is.
void Hooks::keeps_watch(::game::SosigBehaviorGuard* self) {
    auto& look = self->lookAround();
    ::game::SosigBrain* brain = app::role() == app::Role::None || !app::in_world() ? nullptr : self->brain().get();
    const auto who = il2::alive(brain) && !COOP_MUT("each_looks_where_he_likes") ? common(brain->sosig()) : std::nullopt;
    if (who) {
        look.value = gaze_.at(*who, app::registry().host_time(), self->lookAroundMaxAngle());
        look.timer = 0;
        look.nextTime = kNever;
    } else if (look.nextTime >= kNever) {
        look.nextTime = 0;  // the game draws again
    }
}

/// The game draws again where they look. After a session nobody else says so: the mod may sleep from now on.
void Hooks::they_look_by_chance() {
    auto* manager = standing<::game::AIManager>();
    if (!manager || !manager->sosigs() || COOP_MUT("he_looks_there_for_ever")) return;
    for (::game::Sosig* he : *manager->sosigs()) {
        ::game::SosigBrain* brain = il2::alive(he) && il2::alive(he->identity().get()) ? he->brain().get() : nullptr;
        if (!il2::alive(brain) || !brain->behaviors()) continue;
        for (::game::SosigBehavior* one : *brain->behaviors())
            if (auto* watch = il2::try_cast<::game::SosigBehaviorGuard>(one); watch && watch->lookAround().nextTime >= kNever) watch->lookAround().nextTime = 0;
    }
}

// ---- drones

void Hooks::install_drones() {
    // First: combat stops the second explosion of the same thing, and its end is told once anyway.
    Hook<::game::Weenie::M::Destruct>::before(
        feature_,
        [this](::game::Weenie* w, Flow<void>& flow) {
            if (a_.host) {
                if (!w->_isDestroyed()) a_.host->destroyed(w->get_gameObject(), player_of(w->lastHitSource().entity), il2::fast::pose(w->get_transform()));
            } else if (guest() && !game::Applying::active()) {
                flow.skip();  // a picture that has bumped into something
            }
        },
        il2::Order::First);
    Hook<::game::PulseMine::M::Explode>::before(
        feature_,
        [this](::game::PulseMine* m, Flow<void>& flow) {
            if (a_.host) {
                if (m->PState() != ::game::PulseMine_PulseMineState::Dead) a_.host->destroyed(m->get_gameObject(), rep::kNoPeer, il2::fast::pose(m->get_transform()));
            } else if (guest() && !game::Applying::active()) {
                flow.skip();
            }
        },
        il2::Order::First);

    // The saw of a drone asks which box of a player it touches. While others see my player his body counts too. If combat
    // cannot say it: there is room for one answer, and the boxes of the others lie on the same layer: one of them in that place, and
    // my player stands beside him unharmed. So mine is put there; the others are hurt on their own machines. The movement of my
    // player asks the same function, with a list of its own.
    using Touched = ::game::Physics::M::OverlapCapsuleNonAlloc_Vector3_Vector3_Single_ColliderArray_Int32_QueryTriggerInteraction;
    Hook<Touched>::after(feature_, [this](Vec3& from, Vec3& to, float& radius, il2::Array<::game::Collider*>*& answer, i32& layers,
                                          ::game::QueryTriggerInteraction& triggers, i32& count, bool) {
        if (app::role() == app::Role::None || !answer || answer != ::game::WeenieMeathack::_playerColBuffer().get()) return;
        if (::game::Collider* box = nullptr; combat::touches_me(from, to, radius, box)) {
            (*answer)[0] = box;
            count = box ? 1 : 0;
            return;
        }
        if (count < 1) return;
        if (is_me((*answer)[0]) || COOP_MUT("the_saw_takes_the_first")) return;
        constexpr int kMost = 16;  // four players with a head, a torso and two hands
        if (!shapes_.get()) shapes_ = il2::new_array<::game::Collider*>(kMost);
        const i32 all = Hook<Touched>::original(from, to, radius, shapes_.get(), layers, triggers);
        for (i32 i = 0; i < all; i++)
            if (::game::Collider* shape = (*shapes_.get())[i]; is_me(shape)) {
                (*answer)[0] = shape;
                return;
            }
    });
}

/// The question that the game asks itself. The shapes of the others have no PlayerHitbox.
bool Hooks::is_me(::game::Collider* shape) { return il2::alive(shape) && il2::get_component<::game::PlayerHitbox>(shape); }

}  // namespace coop::enemies::glue
