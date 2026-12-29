// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/FMODUnity/EventReference.hpp"
#include "gen/Footlong.Ballistics/BallisticsEventManager.hpp"
#include "gen/Footlong.Content.Definitions/AudioProfileMeleeBlade.hpp"
#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.System/ExternalReference_1.hpp"
#include "gen/Footlong.Damage/DamageSummary.hpp"
#include "gen/Footlong/AIManager.hpp"
#include "gen/Footlong/AIManager_DefaultMeleeBluntSounds.hpp"
#include "gen/Footlong/BluntHitSummary.hpp"
#include "gen/Footlong/DamageCalculator_SosigDamage.hpp"
#include "gen/Footlong/EventTracker.hpp"
#include "gen/Footlong/EventTracker_EventType.hpp"
#include "gen/Footlong/FootlongBallisticsManager.hpp"
#include "gen/Footlong/HandCollider.hpp"
#include "gen/Footlong/IGetHit.hpp"
#include "gen/Footlong/Input_XRHand.hpp"
#include "gen/Footlong/MeleeBlade.hpp"
#include "gen/Footlong/MeleeWeapon.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigDamageRenderer.hpp"
#include "gen/Footlong/SosigHands.hpp"
#include "gen/Footlong/SosigHands_Hand.hpp"
#include "gen/Footlong/SosigHoldable.hpp"
#include "gen/Footlong/SosigLink.hpp"
#include "gen/Footlong/SurfaceMaterial.hpp"
#include "gen/Footlong/Weenie.hpp"
#include "gen/UnityEngine.CoreModule/Allocator.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/CapsuleCollider.hpp"
#include "gen/UnityEngine.PhysicsModule/ForceMode.hpp"
#include "gen/UnityEngine.PhysicsModule/Physics.hpp"
#include "gen/UnityEngine.PhysicsModule/QueryTriggerInteraction.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "il2/il2.hpp"

#include "game/combat/glue/game_port.hpp"

#include "game/bodies/bodies.hpp"
#include "game/combat/glue/carrier.hpp"
#include "game/combat/glue/sources.hpp"
#include "game/combat/glue/standing.hpp"
#include "game/enemies/enemies.hpp"
#include "game/ghost/ghost.hpp"
#include "game/items/items.hpp"
#include "game/led/led.hpp"
#include "game/puppet/puppet.hpp"
#include "game/run/run.hpp"
#include "game/schema.hpp"
#include "game/sound/sound.hpp"
#include "game/world/world.hpp"
#include "mod/module.hpp"
#include "rep/replicator.hpp"

namespace coop::combat::glue {

namespace app = mod::app;

// ---- the registry

rep::PeerId GamePort::self() const { return app::self(); }
double GamePort::host_time() const { return app::registry().host_time(); }
double GamePort::playback(rep::PeerId p) const { return app::registry().playback(p).time; }
bool GamePort::friendly_fire() const { return run::rules().friendly_fire; }
bool GamePort::send(rep::EntityId about, rep::EventKind kind, Bytes bytes, rep::Audience to, rep::Delivery how) {
    return app::registry().send_event(about, kind, bytes, to, how);
}

// ---- what is there

namespace {

::game::Collider* collider_of(i32 id) { return il2::try_cast<::game::Collider>(::game::UnityObject::FindObjectFromInstanceID(::game::EntityId{id})); }

/// Something of the game answers to a hit on it, not only with sparks.
bool answers_to_hits(::game::Collider* collider) {
    for (::game::IGetHit* receiver : *il2::get_components<::game::IGetHit>(collider))
        if (receiver && !il2::is<::game::SurfaceMaterial>(reinterpret_cast<il2::Object*>(receiver))) return true;
    return false;
}

}  // namespace

Struck GamePort::what_is(i32 id) {
    Struck s;
    ::game::Collider* collider = collider_of(id);
    if (!il2::alive(collider)) return s;
    const auto box = me.box_of(id);
    if (const int part = bodies::part_of_me(collider); part >= 0 || box) {
        s.thing = Thing::Player;
        s.player = self();
        s.boxed = part < 0;
        if (part >= 0) s.part = Part(part - bodies::kHitLinks);
        s.frame = il2::fast::pose(collider->get_transform());
        return s;
    }
    if (const HeldWeapons::Holder* he = held.who_holds(id, &s.frame)) {
        s.thing = Thing::Enemy;
        s.here = false;
        s.holder = he->enemy;
        s.hand = he->hand;
        return s;
    }
    mod::Identity who;
    if (app::identify(collider, who) && who.entity) {
        s.here = who.mine;
        switch (who.entity->kind) {
            case game::kPlayer:
                s.here = false;
                // Bullets meet the shapes that go with his body. Should one be stopped by something else of him, it is a picture like that
                // of an enemy.
                if (who.part < bodies::kHitLinks || who.part > bodies::kHitRightHand) {
                    s.thing = Thing::Enemy;
                    return s;
                }
                s.thing = Thing::Player;
                s.player = bodies::player_of(who.entity->id);
                s.part = Part(who.part - bodies::kHitLinks);
                s.frame = il2::fast::pose(collider->get_transform());
                return s;
            case game::kEnemy: {
                s.thing = Thing::Enemy;
                if (puppet::Puppet* picture = s.here ? nullptr : enemies::puppet_of(who.entity->id))
                    if (::game::Transform* link = picture->link_transform(who.part); il2::alive(link)) s.enemy = who.entity->id, s.link = who.part, s.frame = il2::fast::pose(link);
                return s;
            }
            case game::kDrone:
                s.thing = Thing::Drone;
                s.drone = who.entity->id;
                s.piece = piece_number(s.drone, collider);
                s.frame = il2::fast::pose(collider->get_transform());
                return s;
            case game::kItem: s.thing = Thing::Loose; return s;
            default: s.thing = Thing::Level; return s;
        }
    }
    ::game::GameObject* object = collider->get_gameObject();
    const bool picture = puppet::Puppet::of(collider) != nullptr;
    if (picture || body_of(collider)) {
        // A picture that nobody knows is a corpse; what reaches it is written down as the deed of my player, so nobody else's
        // bullets may.
        s.thing = Thing::Enemy;
        s.here = !picture;
        s.person = is_person(collider);
    } else if (world::key_of(object) != 0 || answers_to_hits(collider)) {
        s.thing = Thing::Level;
        s.here = app::is_host();
    } else if (il2::alive(collider->get_attachedRigidbody())) {
        s.thing = Thing::Loose;
        s.here = items::mine(object);
    }
    return s;
}

bool GamePort::wake(i32 id) {
    ::game::Collider* collider = collider_of(id);
    return il2::alive(collider) && items::wake(collider->get_gameObject());
}

bool GamePort::can_be_hit(rep::PeerId p) const {
    const bodies::RemotePlayer* him = bodies::other(p);
    return him && him->can_be_hit();
}

static_assert(int(Part::LeftHand) == bodies::kHitLeftHand - bodies::kHitLinks && int(Part::RightHand) == bodies::kHitRightHand - bodies::kHitLinks);
bool GamePort::part_pose(rep::PeerId p, Part part, Pose& out) const { return bodies::part_pose(p, bodies::kHitLinks + int(part), out); }

Weapon GamePort::weapon(::game::Component* what) {
    if (!what || il2::is<::game::HandCollider>(what)) return {};
    auto* melee = il2::try_cast<::game::MeleeWeapon>(what);
    ::game::ItemDef* own = melee && il2::alive(melee->itemDef().get()) ? melee->itemDef().get() : definition_of(what);
    // Whatever it is called for the others, it hurts as what it is.
    return {told_weapon(own), damage_to_players(COOP_MUT("it_hurts_as_what_it_is_called") ? content::item(told_weapon(own)) : own)};
}

rep::EntityId GamePort::item_of(::game::Component* weapon) { return weapon && !il2::is<::game::HandCollider>(weapon) ? items::entity_of(weapon) : rep::kNoEntity; }
bool GamePort::is_mine(rep::EntityId thing) const {
    const rep::Entity* e = app::registry().find(thing);
    return e && e->owner == app::self();
}
u8 GamePort::fist(::game::Component* weapon) const {
    auto* palm = weapon ? il2::try_cast<::game::HandCollider>(weapon) : nullptr;
    return !palm ? 0 : palm->hand() == ::game::Input_XRHand::Right ? 2 : 1;
}
led::Stroke GamePort::stroke(rep::EntityId thing, u8 fist, rep::EntityId enemy, rep::PeerId from, double said, double waited) {
    if (fist != 0) return led::stroke(fist == 1 ? local::kLeft : local::kRight, enemy, from, said, waited);
    return led::stroke(thing, enemy, from, said, waited);
}

bool GamePort::in_sight(Vec3 from, Vec3 to) const {
    constexpr i32 kWalls = 1 << 3;  // Environment: what the eyes of enemies do not see through
    return !::game::Physics::Linecast(from, to, kWalls, ::game::QueryTriggerInteraction::Ignore);
}

// ---- pictures

bool GamePort::muzzle(rep::EntityId gun, int barrel, Vec3& out) {
    ::game::Transform* t = pictures.muzzle(gun, barrel);
    if (!t) return false;
    out = il2::fast::position(t);
    return true;
}

void GamePort::show_shot(const Shot& s, rep::EntityId gun, rep::PeerId from) {
    guard(effects_, "show a shot", [&] { pictures.shot(s, gun, from); });
}

u64 GamePort::fire(const Shot& s, Vec3 at, Vec3 velocity, const Culprit& who) { return pictures.fire(s, at, velocity, who); }
i32 GamePort::launch(const Shot& s) { return pictures.launch(s); }
void GamePort::move_launched(i32 copy, const Flight& f) { pictures.move(copy, f); }
void GamePort::remove_launched(i32 copy) { pictures.remove(copy); }
bool GamePort::holds_launched(i32 object) { return pictures.held(object); }
void GamePort::let_go_of_launched(i32 object) { pictures.let_go(object); }
void GamePort::free_launched(i32 object) { pictures.release(object); }
bool GamePort::flight_of(i32 object, Flight& out) { return pictures.flight_of(object, out); }

void GamePort::noise(Vec3 at, rep::PeerId who, bool subsonic, bool suppressed) {
    using enemies::Noise;
    enemies::alert_noise(at, who, suppressed ? (subsonic ? Noise::SuppressedSubsonicShot : Noise::SuppressedShot) : subsonic ? Noise::SubsonicShot : Noise::Shot);
}

void GamePort::explosion_coming(rep::EntityId thing) { items::keep_shown(thing); }
rep::PeerId GamePort::last_in_hand(rep::EntityId thing) { return items::last_in_hand(thing); }
bool GamePort::explode(const Blast& b, const Culprit& who, rep::PeerId hand) { return pictures.explode(b, who, hand); }

void GamePort::crush(const Capsule& c, rep::PeerId) {
    guard(effects_, "show a crushed capsule", [&] { pictures.crush(c); });
}

void GamePort::painted(rep::EntityId enemy, std::span<const puppet::Mark> marks) { enemies::painted_here(enemy, marks); }
void GamePort::painted(rep::PeerId player, std::span<const puppet::Mark> marks) { bodies::painted_here(player, marks); }

// ---- hits on my player

void GamePort::spare_me(float seconds) {
    if (::game::Player* p = local::rig()) p->invincibleTimer().Set(seconds);
}
void GamePort::really_hit(Vec3 told, Part part, Vec3 at) { bodies::really_hit(told, is_hand(part) ? -1 : int(part), at); }
Harm GamePort::hit_me(Box box, const PlayerHit::Bullets& b, const Culprit& who) { return me.hit(box, b, who, b.ammo == kNoItem ? gear.of(b.gun) : nullptr); }
Harm GamePort::strike_me(Box box, const PlayerHit::Blow& b, const Culprit& who, std::span<const puppet::Mark> marks) { return me.strike(box, b, who, marks); }
void GamePort::mark_me(std::span<const puppet::Mark> marks) { bodies::add_wounds(marks); }
void GamePort::strain_me(int link, float integrity, float severed) { bodies::strain(link, integrity, severed); }

// ---- hits of others on what lives here

namespace {

/// Also one that has just burst: the first call of a stroke can do that, and the game goes on with the others.
::game::SosigLink* link_of(rep::EntityId enemy, int link) {
    ::game::Sosig* sosig = enemies::sosig_of(enemy);
    auto* links = il2::alive(sosig) && il2::alive(sosig->body().get()) ? sosig->body()->links().get() : nullptr;
    ::game::SosigLink* l = links && link >= 0 && link < int(links->size()) ? (*links)[link] : nullptr;
    if (!il2::alive(l)) il2::fail("an enemy does not have the link that was hit");
    return l;
}

/// The numbers of a call as the game would have them, in the world.
::game::DamageSummary summary_of(const puppet::Hit& h, const Culprit& who, ::game::SosigLink* link) {
    const Pose frame = il2::fast::pose(link->get_transform());
    ::game::DamageSummary d{};
    d.amount = h.amount;
    d.source = source_of(who);
    d.collider = link->collider();
    d.position = frame.point(h.at);
    d.normal = frame.q * h.normal;
    d.direction = frame.q * h.direction;
    return d;
}

::game::DamageCalculator_SosigDamage damage_of(const puppet::Hit& h, const Culprit& who, ::game::SosigLink* link) {
    ::game::DamageCalculator_SosigDamage d{};
    d.summary = summary_of(h, who, link);
    d.integrityDamage = h.integrity;
    d.staggerDamage = h.stagger;
    d.mustardLossInstant = h.mustard;
    d.mustardBleed = h.bleeding;
    d.headTrauma = h.trauma;
    d.impactStrengthNormalized = h.impact;
    d.penetratedShell = h.penetrated;
    d.exitWound = h.exit_wound;
    return d;
}

}  // namespace

bool GamePort::enemy_here(rep::EntityId enemy) {
    ::game::Sosig* sosig = enemies::sosig_of(enemy);
    return il2::alive(sosig) && il2::alive(sosig->body().get());
}

bool GamePort::link_here(rep::EntityId enemy, int link) { return il2::alive(enemies::host_link(enemy, link)); }

bool GamePort::resist(rep::EntityId enemy, const Culprit& who, puppet::Hit& h) {
    ::game::SosigLink* link = enemies::host_link(enemy, h.link);
    if (!il2::alive(link)) return true;  // it has burst: what is left of the hit is a number
    ::game::DamageCalculator_SosigDamage d = damage_of(h, who, link);
    enemies::sosig_of(enemy)->ApplyDamageResistModifiers(d);
    h.amount = d.summary.amount;
    h.integrity = d.integrityDamage;
    h.stagger = d.staggerDamage;
    h.mustard = d.mustardLossInstant;
    h.bleeding = d.mustardBleed;
    h.trauma = d.headTrauma;
    h.impact = d.impactStrengthNormalized;
    return !d.ignored;
}

void GamePort::call(rep::EntityId enemy, const Culprit& who, const puppet::Hit& h) {
    ::game::SosigBody* body = enemies::sosig_of(enemy)->body();
    if (h.leaf == puppet::Leaf::DepleteMustard && !link_here(enemy, h.link)) {
        // The link is gone, his body has lost it all the same. Who did it counts if he dies of it.
        ::game::DamageSummary d{};
        d.amount = h.amount;
        d.source = source_of(who);
        d.position = il2::fast::position(body->get_transform());
        body->DepleteMustard(h.amount, d);
        return;
    }
    ::game::SosigLink* link = link_of(enemy, h.link);
    switch (h.leaf) {
        case puppet::Leaf::DamageIntegrity: link->DamageIntegrity(h.amount, summary_of(h, who, link), false); break;
        case puppet::Leaf::DepleteMustard: body->DepleteMustard(h.amount, summary_of(h, who, link)); break;
        case puppet::Leaf::AddBleeding: {
            const ::game::DamageSummary d = summary_of(h, who, link);
            // SosigLink.EndCut names the place itself; a bullet gives its summary, which is remembered as what he bleeds of.
            if (h.blow == puppet::Blow::BladeOut) body->AddBleeding(h.amount, d.position, d.normal, link->get_transform());
            else body->AddBleeding(h.amount, d);
            break;
        }
        case puppet::Leaf::PartiallySever: link->PartiallySever(h.amount, source_of(who)); break;
        case puppet::Leaf::TookDamage:
            body->TookDamage(damage_of(h, who, link), h.link);
            // SosigLink.StartCut ends with that: he cries out, whether it has cost him much or not.
            if (h.blow == puppet::Blow::BladeIn) body->Stabbed();
            break;
        case puppet::Leaf::Paint: break;
    }
}

void GamePort::paint(rep::EntityId enemy, const puppet::Mark& m) {
    ::game::SosigLink* link = link_of(enemy, m.link);
    ::game::SosigDamageRenderer* skin = link->body()->damageRenderer();
    if (!il2::alive(skin)) return;
    const Pose frame = il2::fast::pose(link->get_transform());
    if (m.line) skin->AddDamageLine(frame.point(m.at), m.radius, frame.point(m.to), m.to_radius, m.damage, m.deform, 0);
    else skin->AddDamage(frame.point(m.at), m.radius, m.damage, m.deform, 0);
}

/// As SosigHoldable.OnHit does it with its HitSummary.
void GamePort::hit_weapon(rep::EntityId enemy, int hand, float joules) {
    ::game::SosigHands* hands = enemies::sosig_of(enemy)->hands();
    ::game::SosigHands_Hand* h = !il2::alive(hands) ? nullptr : hand == 0 ? hands->leftHand().get() : hands->rightHand().get();
    // He can have let go of it meanwhile, and an empty hand is not stunned.
    ::game::SosigHoldable* weapon = h ? h->Holding_backing().get() : nullptr;
    struck_ = {enemy, hand, weapon};
    if (il2::alive(weapon)) h->KnockoutDamage(joules * 0.5f);
}

/// As ProjectileCbImpact.ApplyHitForce. The body of a link that wears a helmet or a pack is another one than its own.
void GamePort::push(rep::EntityId enemy, int what, Vec3 push, Vec3 turn) {
    ::game::Rigidbody* body = nullptr;
    Vec3 origin;
    if (what < puppet::kLinks) {
        ::game::SosigLink* link = link_of(enemy, what);
        body = link->get_rigidbody();
        origin = il2::fast::position(link->get_transform());
    } else if (::game::SosigHoldable* weapon = struck_.weapon.live(); weapon && struck_.enemy == enemy && struck_.hand == what - puppet::kLinks) {
        body = weapon->get_Rigidbody();
        origin = il2::fast::position(weapon->get_transform());
    }
    if (!il2::alive(body) || body->get_isKinematic()) return;
    body->AddForceAtPosition(push, origin, ::game::ForceMode::Impulse);
    body->AddTorque(turn, ::game::ForceMode::Impulse);
}

// ---- drones

namespace {

il2::Array<::game::Collider*>* pieces(rep::EntityId drone) {
    ::game::GameObject* object = enemies::drone_of(drone);
    return il2::alive(object) ? il2::get_components<::game::Collider>(object, il2::kChildren | il2::kInactiveToo) : nullptr;
}

}  // namespace

::game::Collider* piece_of(rep::EntityId drone, int piece) {
    auto* all = pieces(drone);
    return all && piece >= 0 && piece < int(all->size()) ? (*all)[piece] : nullptr;
}

int piece_number(rep::EntityId drone, ::game::Collider* collider) {
    if (auto* all = pieces(drone))
        for (int i = 0; i < int(all->size()); i++)
            if ((*all)[i] == collider) return i;
    return 0;
}

bool GamePort::piece_pose(rep::EntityId drone, int piece, Pose& out) {
    ::game::Collider* collider = piece_of(drone, piece);
    if (!il2::alive(collider)) return false;
    out = il2::fast::pose(collider->get_transform());
    return true;
}

void GamePort::hit_drone(rep::EntityId drone, const DroneHit& h, const Culprit& who) {
    ::game::Collider* collider = piece_of(drone, h.piece);
    if (!il2::alive(collider)) il2::fail("a drone has lost the part that was hit");
    if (h.contacts.empty()) {
        auto* weenie = il2::get_component<::game::Weenie>(enemies::drone_of(drone));
        if (!weenie) return;  // the game's other drones do not feel blows
        ::game::BluntHitSummary blow{};
        blow.source = source_of(who);
        blow.position = h.at;
        blow.normal = h.normal;
        blow.strength = h.strength;
        blow.soundClass = ::game::MeleeWeapon_BluntSoundClass(h.sound);
        weenie->BluntHit(blow);
        return;
    }
    auto* dispatcher = il2::try_cast<::game::FootlongBallisticsManager>(::game::BallisticsEventManager::Instance().get());
    if (!il2::alive(dispatcher)) il2::fail("nobody hands out hits in this moment");
    const Vec3 muzzle = normalized(h.contacts[0].velocity, {0, 0, 1}) * std::max(h.speed, 1.0f);
    const Carrier carrier(projectile_of(h.ammo, h.ammo == kNoItem ? gear.of(h.gun) : nullptr), muzzle, source_of(who));
    std::vector<::game::ProjectileEvent> events = events_of(h.contacts, carrier.entity(), collider->GetInstanceID());
    // The game's own way from a hit to everything that follows: damage, broken parts, push, sparks, noise.
    ::game::NativeArray<::game::ProjectileEvent> one{events.data(), i32(events.size()), ::game::Allocator::None};
    il2::Hook<::game::FootlongBallisticsManager::M::HandleFrame>::original(dispatcher, {&one, 1, ::game::Allocator::None});
}

// ---- my own account

void GamePort::credit_damage(rep::EntityId enemy, float amount, bool bare) {
    puppet::Puppet* picture = enemies::puppet_of(enemy);
    auto* tracker = standing<::game::EventTracker>();
    ::game::SosigBody* body = picture ? picture->body() : nullptr;
    if (!tracker || !il2::alive(body)) return;
    ::game::DamageSummary d{};
    d.amount = amount;
    d.source = source_of({self(), rep::kNoEntity, kNoItem, bare});
    auto* data = il2::new_array<il2::Object*>(1);
    (*data)[0] = il2::box(d);
    tracker->Track(::game::EventTracker_EventType::TakeDamage, body->sosig(), data);
}

// ---- enemies' blows

bool GamePort::blade(rep::EntityId weapon, Item item, Stick& out) {
    Kind* kind = gear.of(item);
    Stick local;
    if (!kind || !kind->hitter(local)) return false;
    Pose here;
    if (ghost::Ghost* picture = items::ghost_of(weapon); picture && picture->shown()) here = picture->pose();
    else if (::game::GameObject* real = items::object_of(weapon).object; il2::alive(real)) here = il2::fast::pose(real->get_transform());
    else return false;
    out = {here.point(local.a), here.point(local.b), local.radius};
    return true;
}

void GamePort::blade_sound(rep::EntityId weapon, Item item) {
    guard(effects_, "sound of a blow", [&] {
        Kind* kind = gear.of(item);
        auto* melee = kind ? il2::get_component<::game::MeleeWeapon>(kind->prefab()) : nullptr;
        auto* manager = standing<::game::AIManager>();
        if (!melee || !manager) return;
        // As SosigHoldable.PlayPlayerHitSFX chooses it.
        ::game::EventReference what{};
        if (melee->blades() && melee->blades()->size() > 0) {
            ::game::AudioProfileMeleeBlade *usual = nullptr, *own = nullptr;
            ::game::MeleeBlade* blade = (*melee->blades())[0];
            if (blade && blade->_audioProfile().TryGetAsset(own) && il2::alive(own)) what = own->_slash();
            else if (manager->defaultMeleeBladeSound().TryGetAsset(usual) && il2::alive(usual)) what = usual->_slash();
        } else if (::game::AIManager_DefaultMeleeBluntSounds* sounds = manager->defaultMeleeBluntSounds()) {
            what = sounds->Get(melee->bluntSoundClass());
        }
        if (!is_none(what)) sound::play(event_of(what), weapon);
    });
}

}  // namespace coop::combat::glue
