// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Ballistics/Ballistics.hpp"
#include "gen/Footlong.Damage/DamageSource.hpp"
#include "gen/Footlong/EventTracker.hpp"
#include "gen/Footlong/EventTracker_EventType.hpp"
#include "il2/il2.hpp"

#include "game/combat/glue/module.hpp"

#include <chrono>
#include <utility>

#include "game/applying.hpp"
#include "game/bodies/bodies.hpp"
#include "game/combat/combat.hpp"
#include "game/combat/glue/sources.hpp"
#include "game/combat/glue/standing.hpp"
#include "game/items/fields.hpp"
#include "game/puppet/puppet.hpp"
#include "game/schema.hpp"
#include "rep/replicator.hpp"

namespace coop::combat {

namespace app = mod::app;

namespace glue {

namespace {
CombatModule* g_module = nullptr;

u32 seed_of_this_start() { return u32(std::chrono::steady_clock::now().time_since_epoch().count()); }
}  // namespace

CombatModule::CombatModule()
    : Module("combat", {game::kItem}, {game::kShot, game::kBlast, game::kSwing, game::kPlayerHit, game::kEnemyHit, game::kObjectHit, game::kHitResult, game::kCapsule}),
      core(port, seed_of_this_start()),
      hooks(core, port, feature, effects) {
    g_module = this;
}

CombatModule::~CombatModule() { g_module = nullptr; }

// ---- life

void CombatModule::session_started() {
    effects.set_on(true);  // nobody else knows of it
    forget_things();
    core.session_started();
}

void CombatModule::session_ended() {
    core.session_ended();
    port.targets.give_back();
    guard(feature, "clear up the pictures", [&] { port.pictures.end(app::frame().now); });
    port.held.clear();
    port.gear.let_go();
    theirs_.clear();
}

void CombatModule::world_opened() {
    core.world_opened();
    forget_things();
}

void CombatModule::forget_things() {
    port.held.clear();
    port.gear.clear();
    theirs_.clear();
}

void CombatModule::scene_leaving() {
    port.targets.give_back();
    port.held.clear();
    port.me.forget();
    port.pictures.forget();
}

/// What is known of weapons goes half a minute after its last use at other times. No scene stands in which one of them was fired.
bool CombatModule::rest() {
    port.gear.clear();
    return true;
}

// ---- frame

void CombatModule::update(const mod::Frame& frame) {
    void* const world = ::game::Ballistics::Instance().get();
    if (world != projectiles_) {
        projectiles_ = world;
        core.other_ballistics();
    }
    hooks.frame();
    port.me.look();
    port.targets.update();
    port.gear.update(frame.now);
    port.held.update(port.gear);
    if (app::role() != app::Role::None) guard(effects, "load the effects", [&] { port.pictures.prepare(frame.dt, port.friendly_fire()); });
    core.update(frame.now);
}

void CombatModule::late(const mod::Frame&) {
    if (app::role() == app::Role::None) return;
    puppet::Hits::each([&](puppet::Puppet& body, std::span<const puppet::Hit> hits) {
        const rep::EntityId whose = body.spec().entity;
        if (whose == rep::kNoEntity) return;  // a corpse
        if (body.spec().role == puppet::Role::Enemy) core.enemy_struck(whose, hits);
        else if (const rep::PeerId victim = bodies::player_of(whose); victim != rep::kNoPeer) core.player_struck(victim, hits);
    });
    core.late(app::registry().network_tick());
}

// ---- things of others

void CombatModule::look_at(const rep::Entity& e) {
    if (e.kind != game::kItem) return;
    if (app::is_client()) port.held.look_at(e);
    const bool his = e.owner != app::self();
    const auto known = theirs_.find(e.id);
    if (his == (known != theirs_.end())) return;
    if (!his) {
        port.gear.went(known->second);
        theirs_.erase(known);
        return;
    }
    items::Info info;
    if (!items::read(e.info(), info)) return;
    theirs_[e.id] = info.def;
    port.gear.appeared(info.def);
}

void CombatModule::owner_changed(rep::Entity& e, rep::PeerId, Bytes) { look_at(e); }

/// What enemies hold are pictures for guests only.
void CombatModule::state_changed(rep::Entity& e, rep::FieldId field) {
    if (e.kind == game::kItem && field == game::item_state::kPlace && app::is_client()) port.held.look_at(e);
}

void CombatModule::despawned(rep::Entity& e) {
    port.held.ended(e.id);
    const auto known = theirs_.find(e.id);
    if (known == theirs_.end()) return;
    port.gear.went(known->second);
    theirs_.erase(known);
}

void CombatModule::resynced() {
    if (app::role() == app::Role::None) return;
    const auto before = std::exchange(theirs_, {});
    app::registry().each(game::kItem, [&](rep::Entity& e) { look_at(e); });
    for (const auto& [id, item] : before) port.gear.went(item);
}

void CombatModule::event(rep::Entity* about, rep::EventKind kind, Bytes bytes, rep::PeerId from, double time) {
    core.event(about ? about->id : rep::kNoEntity, kind, bytes, from, time);
}

void CombatModule::numbers(std::string& line) {
    line += core.counts().text() + ", gear " + std::to_string(port.gear.size());
    if (port.held.size()) line += ", solid parts of weapons " + std::to_string(port.held.size());
}

namespace {
/// Null: there is no session, or the feature is switched off.
CombatModule* running() { return g_module && g_module->feature.on() && app::role() != app::Role::None ? g_module : nullptr; }
}  // namespace

}  // namespace glue

// ---- combat.hpp

std::unique_ptr<mod::Module> make_module() { return std::make_unique<glue::CombatModule>(); }

void show_shot(const Shot& shot, const Pose* muzzle, Tag tag) {
    glue::CombatModule* m = glue::running();
    if (!m) return;
    Shot from_here = shot;
    if (muzzle) from_here.muzzle = muzzle->p;
    m->core.show(from_here, rep::kNoEntity, app::self(), tag);
}

void show_blast(const Blast& blast) {
    if (glue::CombatModule* m = glue::running()) m->core.show(blast, app::self());
}

rep::PeerId whose_deed() {
    const glue::CombatModule* m = glue::running();
    return m ? m->core.deed() : rep::kNoPeer;
}

bool touches_me(Vec3 a, Vec3 b, float radius, ::game::Collider*& box) {
    glue::CombatModule* m = glue::running();
    return m && m->hooks.touches_me(a, b, radius, box);
}

void credit_kill(rep::EntityId enemy, rep::PeerId killer, ::game::Component* body, ::game::UnityObject* definition) {
    glue::CombatModule* m = glue::running();
    auto* tracker = glue::standing<::game::EventTracker>();
    if (!m || !tracker || !m->core.credits_kill(enemy, killer)) return;
    // The words of SosigBody.Die and Weenie.Destruct: what died, and who did it.
    auto* data = il2::new_array<il2::Object*>(2);
    (*data)[0] = reinterpret_cast<il2::Object*>(definition);
    (*data)[1] = il2::box(m->core.with_bare_hand(enemy) ? ::game::DamageSource{} : attacker(killer));
    const game::Applying mine(game::Applying::Credit::LocalPlayer);
    tracker->Track(::game::EventTracker_EventType::Kill, reinterpret_cast<il2::Object*>(body), data);
}

}  // namespace coop::combat
