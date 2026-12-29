// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/FMODUnity/EventReference.hpp"
#include "gen/Footlong.Ballistics/BakeEcsExt.hpp"
#include "gen/Footlong.Ballistics/Ballistics.hpp"
#include "gen/Footlong.Ballistics/Ballistics_ProjectileBuild.hpp"
#include "gen/Footlong.Ballistics/VfxTrail.hpp"
#include "gen/Footlong.Content.Definitions/AudioProfileGunShot.hpp"
#include "gen/Footlong.Content.Definitions/MuzzleVFXProfile.hpp"
#include "gen/Footlong.Content.Definitions/ProjectileDefinition.hpp"
#include "gen/Footlong.Content.Definitions/ProjectileImpactEffectDef.hpp"
#include "gen/Footlong.Content.Definitions/SurfaceMaterialDef.hpp"
#include "gen/Footlong.Content.Definitions/VisualEffectDef.hpp"
#include "gen/Footlong.Damage/IInheritDamageSource.hpp"
#include "gen/Footlong/Audio.hpp"
#include "gen/Footlong/Barrel.hpp"
#include "gen/Footlong/DamageCalculator.hpp"
#include "gen/Footlong/DamageCalculator_SosigDamage.hpp"
#include "gen/Footlong/FirearmBase.hpp"
#include "gen/Footlong/HandGrenade.hpp"
#include "gen/Footlong/HitSummary.hpp"
#include "gen/Footlong/IGetHit.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/InteractionHand.hpp"
#include "gen/Footlong/MuzzleFlashManager.hpp"
#include "gen/Footlong/NaniteGrenade.hpp"
#include "gen/Footlong/ParticlesFlyToHands.hpp"
#include "gen/Footlong/PowerupCapsule.hpp"
#include "gen/Footlong/ProjectileCbImpact.hpp"
#include "gen/Footlong/PulseMine.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigGun.hpp"
#include "gen/Footlong/SosigLink.hpp"
#include "gen/Footlong/SosigLinkStatsProfile.hpp"
#include "gen/Footlong/SosigLinkStatsProfile_SosigLinkStats.hpp"
#include "gen/Footlong/SosigStatsProfile.hpp"
#include "gen/Footlong/SosigVFX.hpp"
#include "gen/Footlong/SoundParamsGunshot.hpp"
#include "gen/Footlong/SoundZone.hpp"
#include "gen/Footlong/SoundZoneController.hpp"
#include "gen/Footlong/SurfaceMaterial.hpp"
#include "gen/Footlong/TechGrenade.hpp"
#include "gen/Footlong/VfxManager.hpp"
#include "gen/Footlong/Weenie.hpp"
#include "gen/Footlong/Weenie_PrefabAtPoint.hpp"
#include "gen/Unity.Entities/EntityManager.hpp"
#include "gen/Unity.Entities/UnityObjectRef.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Material.hpp"
#include "gen/UnityEngine.CoreModule/Ray.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.ParticleSystemModule/ParticleSystem.hpp"
#include "gen/UnityEngine.ParticleSystemModule/ParticleSystem_MainModule.hpp"
#include "gen/UnityEngine.ParticleSystemModule/ParticleSystem_MinMaxGradient.hpp"
#include "gen/UnityEngine.PhysicsModule/CapsuleCollider.hpp"
#include "gen/UnityEngine.PhysicsModule/Joint.hpp"
#include "gen/UnityEngine.PhysicsModule/RaycastHit.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "il2/il2.hpp"

#include "game/combat/glue/pictures.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "base/log.hpp"
#include "game/combat/glue/sources.hpp"
#include "game/combat/glue/standing.hpp"
#include "game/combat/glue/try_to.hpp"
#include "game/ghost/ghost.hpp"
#include "game/items/items.hpp"
#include "game/schema.hpp"
#include "mod/module.hpp"
#include "rep/replicator.hpp"

namespace coop::combat::glue {

namespace {

constexpr float kLongestDevice = 0.4f;  // metres: a silencer
constexpr float kAstray = 2;            // metres: a gun that is seen so far from its shot is not where it was fired
constexpr float kMuzzleStays = 5;       // seconds. A kilometre away a shot begins after three; what rings already stays where it is when this goes

::game::GameObject* place(::game::GameObject* prefab, const Pose& at) {
    if (!il2::alive(prefab)) return nullptr;
    // Not the player's and not a thing of the world: items must not take it for one.
    const items::MadeBy nobody(items::Origin::Nothing);
    return ::game::UnityObject::Instantiate(prefab, at.p, at.q);
}

}  // namespace

void Pictures::forget() {
    launched_.clear();
    in_hands_.clear();
    behind_devices_.clear();
    flesh_ = {}, concrete_ = {};
    thrown_.clear();
}

void Pictures::end(double now) {
    for (auto* kept : {&flesh_, &concrete_})
        if (auto* surface = std::exchange(*kept, {}).live()) il2::destroy(surface->get_gameObject());
    // At once: one that is about to go off would be nobody else's any more.
    for (const Thrown& t : std::exchange(thrown_, {}))
        if (::game::GameObject* object = t.explosion.live(); object && t.by != mod::app::self()) il2::destroy_now(object);
    first_heard_.clear();
    const auto all = std::exchange(fired_, {});
    if (!::game::Ballistics::Instance()) return;
    ::game::EntityManager manager = ::game::Ballistics::get_EM();
    for (const Fired& f : all)
        if (now - f.at < kLongestFlight && manager.Exists(f.entity)) manager.DestroyEntity(f.entity);
}

// ---- shots

namespace {

::game::Transform* picture_of_muzzle(rep::EntityId gun, int barrel) {
    ghost::Ghost* picture = gun != rep::kNoEntity ? items::ghost_of(gun) : nullptr;
    return picture && picture->shown() ? picture->muzzle(barrel) : nullptr;
}

/// Of our own, where it was fired and looking the way of the bullet: half of what one hears of a shot is lost behind the gun.
::game::Transform* where_it_was_fired(const Shot& shot) {
    ::game::GameObject* there = ::game::GameObject::New("coop muzzle");
    const Vec3 way = normalized(shot.count > 0 ? shot.velocity[0] : shot.flight.velocity, {0, 0, 1});
    il2::fast::set_pose(there->get_transform(), {shot.muzzle, COOP_MUT("shots_look_north") ? Quat{} : look_rotation(way)});
    ::game::UnityObject::Destroy(there, kMuzzleStays);
    return there->get_transform();
}

}  // namespace

::game::Transform* Pictures::muzzle(rep::EntityId gun, int barrel) {
    if (::game::Transform* picture = picture_of_muzzle(gun, barrel)) return picture;
    // He has let go of it in this moment, or it lies there and fires by itself.
    ::game::GameObject* object = gun != rep::kNoEntity ? items::object_of(gun).object : nullptr;
    auto* firearm = il2::alive(object) ? il2::get_component<::game::FirearmBase>(object) : nullptr;
    auto* barrels = firearm ? firearm->GetBarrels() : nullptr;
    if (!barrels || barrels->size() == 0) return nullptr;
    ::game::Barrel* b = (*barrels)[std::clamp(barrel, 0, int(barrels->size()) - 1)];
    ::game::Transform* end = b ? b->get_MuzzleTransform() : nullptr;
    return il2::alive(end) ? end : nullptr;
}

/// Where a shot flashes and is heard: in front of the last muzzle device. A picture of a gun knows its barrel only; how far
/// the device reaches says the shot.
/// Never on the gun itself: a shot is shown a moment after it was fired, and by then I can have taken the gun out of his hand, or it has come home to my
/// holster, or I pick it up while the shot still rings. What hangs on it would come along in my hand.
::game::Transform* Pictures::flash_point(const Shot& shot, rep::EntityId gun) {
    ::game::Transform* bare = COOP_MUT("his_shot_in_my_hand") ? muzzle(gun, shot.barrel) : picture_of_muzzle(gun, shot.barrel);
    if (COOP_MUT("his_shot_in_my_hand") && bare) return bare;
    if (!il2::alive(bare)) return where_it_was_fired(shot);
    const Pose at = il2::fast::pose(bare);
    // He was put somewhere else, or his picture is still on its way there.
    if (distance(at.p, shot.muzzle) > kAstray && !COOP_MUT("it_fires_where_it_is_seen")) return where_it_was_fired(shot);
    if (shot.device == kNoItem) return bare;
    const float beyond = std::clamp(dot(shot.muzzle - at.p, at.q * Vec3{0, 0, 1}), 0.0f, kLongestDevice);
    std::erase_if(behind_devices_, [](const auto& e) { return !e.second.live(); });
    il2::Handle<::game::Transform>& end = behind_devices_[bare->GetInstanceID()];
    if (!end.live()) {
        ::game::Transform* t = ::game::GameObject::New("coop muzzle")->get_transform();
        il2::fast::set_parent(t, bare, false);
        end = il2::Handle<::game::Transform>(t);
    }
    il2::fast::set_local_position(end, {0, 0, beyond});
    return end;
}

void Pictures::shot(const Shot& shot, rep::EntityId gun, rep::PeerId from) {
    Kind* kind = gear_.of(shot.gun);
    if (!kind) return;  // it is being loaded; the next one will be heard
    Kind* device = shot.device != kNoItem ? gear_.of(shot.device) : nullptr;
    ::game::Transform* at = flash_point(shot, gun);

    if (auto* audio = standing<::game::Audio>(); audio && shot.loud) {
        if (kind->sound()) {
            // Not its own, which is made for the ears of the one who fires it and comes from nowhere.
            if (const ::game::EventReference& theirs = kind->shot_of_others(shot.suppressed); !is_none(theirs)) {
                auto* how = ::game::SoundParamsGunshot::New();
                how->Transform() = at;
                how->WorldPos() = shot.muzzle;
                how->Subsonic() = shot.subsonic;
                how->Intensity() = 1;
                how->OccludeFromPlayer() = true;  // the game needs it for enemies only: its player's gun is never behind a wall
                audio->PlaySound(theirs, how);
                try_to("write down how a shot is heard", [&] { write_down(shot, *kind, from, il2::fast::position(at)); });
            }
            if (device && !is_none(device->extra_sound())) audio->PlaySound(device->extra_sound(), shot.muzzle);
        } else if (::game::SosigGun* enemys = kind->enemys()) {
            auto* how = ::game::SoundParamsGunshot::New();
            how->Transform() = at;
            how->WorldPos() = shot.muzzle;
            how->OccludeFromPlayer() = true;
            audio->PlaySound(enemys->ShotSound(), how);
        } else if (!is_none(kind->extra_sound())) {
            audio->PlaySound(kind->extra_sound(), shot.muzzle);
        }
    }
    ::game::MuzzleVFXProfile* flash = device ? device->flash(0) : nullptr;
    if (!flash) flash = kind->flash(shot.barrel);
    if (auto* flashes = standing<::game::MuzzleFlashManager>(); flashes && flash && (shot.smoke > 0 || shot.flash > 0))
        flashes->CreateMuzzleFlash(flash, at, shot.smoke, shot.flash);
}

/// Walls and room as SoundParamsGunshot.Apply asks for them.
void Pictures::write_down(const Shot& shot, const Kind& gun, rep::PeerId from, Vec3 at) {
    auto* audio = standing<::game::Audio>();
    const float metres = distance(at, audio->GetPlayerHeadPos());
    if (!first_heard_(shot, from, metres)) return;
    const sound::Event his = event_of(shot.suppressed ? gun.sound()->_shotsSuppressed() : gun.sound()->_shots()), here = event_of(gun.shot_of_others(shot.suppressed));
    if (gun.is_a_guess(shot.suppressed))
        // A gun of another build of the game, or one that somebody has added to it.
        COOP_WARN("sound: the mod does not know %s of %s: from the hand of player %d it is heard here as %s", sound::name_of(his).c_str(),
                  std::string(content::ref_id(shot.gun)).c_str(), int(from), sound::name_of(here).c_str());
    ::game::SoundZone* zone = nullptr;
    ::game::SoundZoneController::TryGetSoundZone(at, zone);
    const auto tail = il2::alive(zone) ? zone->TailClass() : ::game::SoundZoneController::GetDefaultTailClass();
    COOP_INFO("sound: player %d has done %s, heard here as %s, %.0f m away, walls %.2f, tail class %d", int(from), sound::name_of(his).c_str(), sound::name_of(here).c_str(),
              double(metres), double(audio->GetOcclusionFromPlayer(at, zone)), int(tail));
}

u64 Pictures::fire(const Shot& shot, Vec3 at, Vec3 velocity, const Culprit& who) {
    ::game::Ballistics* world = ::game::Ballistics::Instance();
    Kind* gun = shot.ammo == kNoItem || shot.enemy != rep::kNoEntity ? gear_.of(shot.gun) : nullptr;
    ::game::ProjectileDefinition* definition = projectile_of(shot.ammo, gun);
    if (!world || !il2::alive(definition)) return 0;
    ::game::Ballistics_ProjectileBuild build = world->Spawn(::game::BakeEcsExt::Baked(reinterpret_cast<::game::IBakeEcs*>(definition)), velocity);
    const double now = mod::app::frame().now;
    while (!fired_.empty() && now - fired_.front().at > kLongestFlight) fired_.pop_front();
    fired_.push_back({build.Entity, now});
    build.WithPosition(at);
    build.WithSource(source_of(who));
    // As SosigGun.TryToFire does it: the rounds of enemies have no trail of their own.
    if (::game::SosigGun* enemys = gun ? gun->enemys() : nullptr; enemys && il2::alive(enemys->TracerMaterial().get())) {
        ::game::EntityManager manager = ::game::Ballistics::get_EM();
        const ::game::VfxTrail trail{::game::UnityObjectRef<::game::Material*>::FromInstanceID(enemys->TracerMaterial()->GetInstanceID())};
        if (manager.HasComponent<::game::VfxTrail>(build.Entity)) manager.SetComponentData(build.Entity, trail);
        else manager.AddComponentData(build.Entity, trail);
    }
    return number_of(build.Entity);
}

// ---- impacts

void Pictures::prepare(float dt, bool friendly_fire) {
    flesh();
    if (!friendly_fire) plain();
    glide(dt);
}

namespace {

/// Asks for the prefabs of its effect, and gives them back when it goes.
::game::SurfaceMaterial* surface(il2::Handle<::game::SurfaceMaterial>& kept, const char* name, std::string_view kind) {
    if (auto* there = kept.live()) return there;
    auto* definition = content::asset<::game::SurfaceMaterialDef>(kind);
    if (!il2::alive(definition) || !::game::Ballistics::Instance()) return nullptr;
    auto* made = il2::add_component<::game::SurfaceMaterial>(::game::GameObject::New(name));
    made->set_Def(definition);
    kept = il2::Handle<::game::SurfaceMaterial>(made);
    return made;
}

/// The game throws at an effect whose prefabs nobody has asked for.
::game::ProjectileImpactEffectDef* usable(::game::ProjectileImpactEffectDef* effect) { return il2::alive(effect) && effect->_referenceCount() > 0 ? effect : nullptr; }

}  // namespace

/// The game shows nothing when its player is hit, and his surface has neither a sound nor an effect. The others are seen
/// as sosigs, so a hit on them looks and sounds like one on a sosig.
::game::SurfaceMaterial* Pictures::flesh() { return surface(flesh_, "coop flesh", "extref://footlong.base/SurfaceMaterial/Sosig"); }

/// It is that of concrete, and the game trusts that something of concrete stands in every level and has asked for it.
::game::ProjectileImpactEffectDef* Pictures::plain() {
    surface(concrete_, "coop concrete", "extref://footlong.base/SurfaceMaterial/Concrete_Solid");
    return usable(::game::VfxManager::get_DefaultImpactEffectDef());
}

namespace {

/// The blood of SosigLink.TakeHitDamage, without anything else that this function does.
void show_blood(::game::SosigLink* link, ::game::HitSummary& hit) {
    ::game::SosigBody* body = link->body();
    ::game::CapsuleCollider* shape = link->collider();
    if (!il2::alive(body) || !il2::alive(shape)) return;
    ::game::SosigStatsProfile* stats = link->get_Stats();
    ::game::SosigLinkStatsProfile* links = link->get_LinkStats();
    if (!il2::alive(stats) || !il2::alive(links)) return;
    const ::game::DamageCalculator_SosigDamage damage =
        ::game::DamageCalculator::CalculateBallisticSosigDamage(hit, stats, links->LinkStats(link->linkIndex()), link->shellDamagePassthrough(),
                                                                link->shellDamagePassthroughOnPenetration(), link->shellStaggerStrength(), 1, false, 1);
    if (!damage.penetratedShell) {
        auto* skin = il2::get_component<::game::SurfaceMaterial>(link);
        if (skin && il2::alive(skin->_defUnref().get()))
            if (auto* effect = usable(skin->_defUnref()->get_ProjectileImpactEffect())) ::game::VfxManager::SpawnProjectileImpactEffects(effect, hit);
        return;
    }
    ::game::SosigVFX* effects = body->get_VFX();
    ::game::ProjectileImpactEffectDef* wounds = il2::alive(effects) ? usable(effects->get_Damage()) : nullptr;
    if (!wounds) return;
    const Vec3 way = normalized(hit.AverageVelocity, {0, 0, 1});
    const Pose here = il2::fast::pose(shape->get_transform());
    const Vec3 in = inverse(here.q) * way, on = inverse(here).point(hit.AveragePoint);
    const float straight = std::fabs(dot(normalized(Vec3{-in.x, 0, -in.z}), normalized(Vec3{on.x, 0, on.z})));
    ::game::GameObject* prefab = straight >= 0.6f ? wounds->GetPrefabDirect(damage.impactStrengthNormalized) : wounds->GetPrefabGrazing(damage.impactStrengthNormalized);
    place(prefab, {hit.AveragePoint, look_rotation(-way)});
    if (!damage.exitWound) return;
    // From behind: where the bullet comes out.
    ::game::Ray back{};
    back.m_Origin = hit.AveragePoint + way * 5.0f;
    back.m_Direction = -way;
    ::game::RaycastHit out{};
    const Vec3 end = shape->Raycast(back, out, 5) ? out.m_Point : hit.AveragePoint + way * shape->get_radius();
    place(prefab, {end, look_rotation(way)});
}

bool of_another_player(::game::Collider* collider) {
    mod::Identity who;
    return mod::app::identify(collider, who) && who.entity && who.entity->kind == game::kPlayer;
}

/// What hangs on a joint of a thing (the plate of a steel target) swings on every machine by itself: only the thing is told,
/// not how its parts swing. Everything else is pushed where it is decided about.
void swing(const std::vector<::game::ProjectileEvent>& events, ::game::Collider* collider) {
    ::game::Rigidbody* body = collider->get_attachedRigidbody();
    if (!il2::alive(body) || !il2::get_component<::game::Joint>(body)) return;
    mod::Identity who;
    if (!mod::app::identify(collider, who) || !who.entity || who.entity->kind != game::kItem) return;
    for (const ::game::ProjectileEvent& e : events) ::game::ProjectileCbImpact::ApplyHitForce(e, collider);
}

void show_impact(std::vector<::game::ProjectileEvent>& events, ::game::SurfaceMaterial* flesh) {
    ::game::Collider* collider = events[0].Hit.get_collider();
    if (!il2::alive(collider)) return;
    ::game::HitSummary hit = summary_of(events);
    if (of_another_player(collider)) {
        if (flesh) flesh->IGetHit_OnHit(hit);
        return;
    }
    if (auto* link = il2::get_component<::game::SosigLink>(collider)) show_blood(link, hit);
    if (auto* surface = il2::get_component<::game::SurfaceMaterial>(collider)) surface->IGetHit_OnHit(hit);
    else if (!il2::get_component<::game::IGetHit>(collider))  // as ProjectileCbHitSend.Distribute does it
        if (auto* usual = usable(::game::VfxManager::get_DefaultImpactEffectDef())) ::game::VfxManager::SpawnProjectileImpactEffects(usual, hit);
    swing(events, collider);
}

}  // namespace

void Pictures::impacts(std::vector<::game::ProjectileEvent>& events, bool harmless) {
    const auto collider = [](const ::game::ProjectileEvent& e) { return e.Hit.m_Collider.m_Data; };
    std::stable_sort(events.begin(), events.end(), [&](const auto& a, const auto& b) { return collider(a) < collider(b); });
    std::vector<::game::ProjectileEvent> one;
    for (size_t begin = 0, end = 0; begin < events.size(); begin = end) {
        while (end < events.size() && collider(events[end]) == collider(events[begin])) end++;
        one.assign(events.begin() + std::ptrdiff_t(begin), events.begin() + std::ptrdiff_t(end));
        if (!harmless || COOP_MUT("he_bleeds_all_the_same")) show_impact(one, flesh());
        else if (auto* effect = plain()) ::game::VfxManager::SpawnProjectileImpactEffects(effect, summary_of(one));
    }
}

// ---- what enemies launch

i32 Pictures::launch(const Shot& shot) {
    Kind* kind = gear_.of(shot.gun);
    ::game::SosigGun* gun = kind ? kind->enemys() : nullptr;
    ::game::GameObject* copy = gun ? place(gun->rigidbodyProjectilePrefab(), shot.flight.pose) : nullptr;
    if (!copy) return 0;
    // It beeps and burns down, but NaniteGrenade.Explode returns at once. My player can pick it up all the same: the real one follows.
    if (auto* grenade = il2::get_component<::game::NaniteGrenade>(copy)) grenade->exploded() = true;
    const i32 name = next_copy_++;
    launched_[name] = il2::Handle<::game::GameObject>(copy);
    move(name, shot.flight);
    return name;
}

::game::Rigidbody* Pictures::body_of(i32 id) const {
    const auto it = launched_.find(id);
    ::game::GameObject* object = it != launched_.end() ? it->second.live() : nullptr;
    return object ? il2::get_component<::game::Rigidbody>(object) : nullptr;
}

/// In the hand of another player it is where that one says, and nothing here pushes it: his picture is solid, and would. My own hand
/// finds it all the same.
void Pictures::move(i32 copy, const Flight& f) {
    ::game::Rigidbody* body = body_of(copy);
    if (!body) return;
    if (f.held) in_hands_[copy] = f.velocity;
    else in_hands_.erase(copy);
    il2::fast::set_kinematic(body, f.held);
    il2::fast::set_position(body, f.pose.p);
    il2::fast::set_rotation(body, f.pose.q);
    if (f.held) return;
    il2::fast::set_velocity(body, f.velocity);
    il2::fast::set_angular_velocity(body, f.spin);
}

/// He says where it is less often than frames come.
void Pictures::glide(float dt) {
    for (const auto& [id, speed] : in_hands_)
        if (::game::Rigidbody* body = body_of(id)) il2::fast::set_position(body, il2::fast::pose(body).p + speed * dt);
}

void Pictures::release(i32 id) {
    if (in_hands_.erase(id) == 0) return;
    if (::game::Rigidbody* body = body_of(id)) il2::fast::set_kinematic(body, false);
}

void Pictures::remove(i32 copy) {
    const auto it = launched_.find(copy);
    if (it == launched_.end()) return;
    if (::game::GameObject* object = it->second.live()) {
        object->SetActive(false);  // as the game's own does: so it leaves the hand that holds it
        il2::destroy(object);
    }
    launched_.erase(it);
    in_hands_.erase(copy);
}

::game::Interactable* Pictures::handle_of(i32 id) const {
    const auto it = launched_.find(id);
    ::game::GameObject* object = it != launched_.end() ? it->second.live() : nullptr;
    return object ? il2::get_component<::game::Interactable>(object) : nullptr;
}

bool Pictures::held(i32 id) const {
    ::game::Interactable* handle = handle_of(id);
    return handle && handle->get_IsBeingHeld();
}

void Pictures::let_go(i32 id) {
    // Interactable.ForceDrop lets go with the first of two hands only.
    for (int n = 0; n < 2 && held(id); n++) (*handle_of(id)->holdingHands())[0]->ForceDrop();
}

void Pictures::watch(i32 id, ::game::GameObject* object) { launched_[id] = il2::Handle<::game::GameObject>(object); }

bool Pictures::flight_of(i32 id, Flight& out) {
    const auto it = launched_.find(id);
    ::game::GameObject* object = it != launched_.end() ? it->second.live() : nullptr;
    auto* body = object ? il2::get_component<::game::Rigidbody>(object) : nullptr;
    if (!body) {
        if (it != launched_.end()) launched_.erase(it);
        return false;
    }
    out = {il2::fast::pose(body), il2::fast::velocity(body), il2::fast::angular_velocity(body)};
    return true;
}

// ---- explosions

bool Pictures::explode(const Blast& blast, const Culprit& who, rep::PeerId hand) {
    Kind* kind = gear_.of(blast.item);
    if (!kind) return false;
    ::game::GameObject* prefab = kind->prefab();
    // Whatever stands here of a grenade goes, and nobody makes it again. How a drone goes is for the enemies feature.
    if (blast.entity != rep::kNoEntity && blast.enemy == rep::kNoEntity) items::used_up(blast.entity);

    // Its parts explode by themselves in the next frame (Start), so there is time to say whose it is.
    const auto explosion = [&](::game::GameObject* payload, const Pose& at, const Culprit& whose) {
        ::game::GameObject* effect = place(payload, at);
        if (!effect) return;
        if (whose.player != rep::kNoPeer) note(effect, COOP_MUT("who_tells_it_has_thrown_it") ? whose.player : blast.by, hand);
        ::game::IInheritDamageSource::SetInChildren(effect, source_of(whose));
    };
    const Culprit nobody, itself{rep::kNoPeer, blast.enemy, blast.item};  // never the host's player, who has told it
    if (auto* grenade = il2::get_component<::game::HandGrenade>(prefab)) {
        explosion(grenade->payloadPrefab(), blast.pose, who);
    } else if (auto* tech = il2::get_component<::game::TechGrenade>(prefab)) {
        explosion(tech->explosionPrefab(), blast.pose, who);
    } else if (::game::SosigGun* gun = kind->enemys()) {
        ::game::GameObject* launched = gun->rigidbodyProjectilePrefab();
        auto* thrown = il2::alive(launched) ? il2::get_component<::game::NaniteGrenade>(launched) : nullptr;
        if (thrown) explosion(thrown->explosionPrefab(), blast.pose, itself);
    } else if (auto* mine = il2::get_component<::game::PulseMine>(prefab)) {
        explosion(mine->ExplosionPrefab(), blast.pose, nobody);  // as in the game
    } else if (auto* drone = il2::get_component<::game::Weenie>(prefab)) {
        const Pose root = inverse(il2::fast::pose(prefab->get_transform()));
        if (auto* parts = drone->_spawnOnDestroy().get())
            for (const ::game::Weenie_PrefabAtPoint& part : *parts)
                if (il2::alive(part.SpawnPoint.get())) explosion(part.Prefab, blast.pose * (root * il2::fast::pose(part.SpawnPoint)), itself);
    } else {
        il2::fail("nobody knows how %s explodes", std::string(content::ref_id(blast.item)).c_str());
    }
    return true;
}

void Pictures::note(::game::GameObject* explosion, rep::PeerId by, rep::PeerId doer) {
    std::erase_if(thrown_, [](const Thrown& t) { return !t.explosion.live(); });
    thrown_.push_back({il2::Handle<::game::GameObject>(explosion), by, doer});
}

const Pictures::Thrown& Pictures::whose(::game::Component* explosion) const {
    static const Thrown nobodys;
    for (::game::Transform* t = thrown_.empty() ? nullptr : explosion->get_transform(); t; t = il2::fast::parent(t))
        for (const Thrown& made : thrown_)
            if (made.explosion.get() == t->get_gameObject()) return made;
    return nobodys;
}

// ---- a capsule

void Pictures::crush(const Capsule& capsule) {
    Kind* kind = gear_.of(capsule.item);
    if (!kind) return;
    ::game::VisualEffectDef* effect = kind->crush_effect();  // its sound comes from the sound feature
    ::game::GameObject* cloud = effect ? effect->Instantiate(capsule.pose.p, capsule.pose.q) : nullptr;
    if (!cloud) return;
    // PowerupCapsule.Crush sends the particles to the hand of the local player. He has not eaten it.
    if (auto* to_my_hand = il2::get_component_in_children<::game::ParticlesFlyToHands>(cloud)) il2::destroy_now(to_my_hand);
    auto* real = il2::get_component<::game::PowerupCapsule>(kind->prefab());
    if (!real) return;
    for (::game::ParticleSystem* particles : *il2::get_components<::game::ParticleSystem>(cloud, il2::kChildren))
        particles->get_main().set_startColor(::game::ParticleSystem_MinMaxGradient::New(real->crushVFXColor()));
}

}  // namespace coop::combat::glue
