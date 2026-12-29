// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.Definitions/ItemFirearmDef.hpp"
#include "gen/Footlong.Content.Definitions/ItemMeleeWeaponDef.hpp"
#include "gen/Footlong.Content.Definitions/PerceivableSoundProfile.hpp"
#include "gen/Footlong.Content.System/ExternalReference_1.hpp"
#include "gen/Footlong/AIManager.hpp"
#include "gen/Footlong/AIManager_DefaultSounds.hpp"
#include "gen/Footlong/AIManager_Team.hpp"
#include "gen/Footlong/NPCIdentity.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBehavior.hpp"
#include "gen/Footlong/SosigBehaviorCombat.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigBody_EBodyState.hpp"
#include "gen/Footlong/SosigBrain.hpp"
#include "gen/Footlong/SosigLink.hpp"
#include "gen/Footlong/SosigProfile.hpp"
#include "gen/Footlong/Threat.hpp"
#include "gen/Footlong/Weenie.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Physics.hpp"
#include "gen/UnityEngine.PhysicsModule/QueryTriggerInteraction.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"

#include "game/enemies/glue/module.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "base/mutation.hpp"
#include "game/bodies/bodies.hpp"
#include "game/content.hpp"
#include "game/enemies/enemies.hpp"
#include "game/enemies/glue/ai_world.hpp"
#include "game/enemies/glue/client_game.hpp"
#include "game/enemies/glue/common.hpp"
#include "game/enemies/glue/hooks.hpp"
#include "game/enemies/glue/host_game.hpp"
#include "game/enemies/glue/level_crowd.hpp"
#include "game/enemies/glue/level_turrets.hpp"
#include "game/enemies/glue/mercy.hpp"
#include "game/enemies/glue/real.hpp"
#include "game/enemies/glue/shown_drone.hpp"
#include "game/enemies/glue/shown_body.hpp"
#include "game/items/fields.hpp"
#include "game/local_player.hpp"
#include "game/scene/scene.hpp"
#include "game/schema.hpp"
#include "il2/fast.hpp"
#include "rep/replicator.hpp"

namespace coop::enemies::glue {

namespace app = mod::app;

namespace {
EnemiesModule* g_module = nullptr;

/// A sound sensor listens once in a second, and what the one at his own machine says has a way to go. By the clock of the game: in slow
/// motion all of it takes longer.
constexpr double kNoiseCounts = 1.5;
double noise_clock() { return COOP_MUT("noises_go_by_the_wall_clock") ? app::frame().now : double(il2::fast::time()); }

/// All enemies are everybody's in this scene. In the hub only the people one can talk to are.
bool shared_here() { return scene::current().kind != scene::Kind::Hub; }
}  // namespace

struct Inside {
    explicit Inside(Feature& feature)
        : client_game(feature, singles), hooks(feature, {host, client, players, host_game, crowd, strays, strays_kept}), mercy(feature, host, air) {}

    Patient singles;
    double friends_again = 0;  // when the players in the AI world are looked at again after an error

    GameAiWorld air;
    Players players{air};
    LevelTurrets turrets{air, singles};
    GameHost host_game{singles};
    LevelCrowd crowd{singles, host_game};
    GameClient client_game;
    std::unique_ptr<Host> host;
    std::unique_ptr<Client> client;
    Strays strays;
    std::vector<il2::Handle<::game::Sosig>> strays_kept;
    Hooks hooks;
    Mercy mercy;
    double drones_looked_at = 0;
    std::vector<Thing> things;

    // The last noise of each kind that each of the others has made here.
    struct Made {
        Vec3 where;
        float volume = 0;
        double at = -1e9;
    };
    std::array<std::array<Made, size_t(Noise::Explosion) + 1>, rep::kMaxPeers> noises;

    // What the others have in their hands, for neutral guards.
    std::array<Armed, rep::kMaxPeers> armed;
    double armed_looked_at = 0;
    enum Weapon : u8 { kNone, kMelee, kFirearm };
    std::unordered_map<u16, Weapon> weapons;

    std::array<PlayerNow, rep::kMaxPeers> players_now() const;
    void look_at_players(const mod::Frame&);
    void look_at_hands();
    Weapon weapon(u16 item);
    void clear_strays(double now);
    void look_for_strays();
    /// For the log: whom they fight, the infected by themselves.
    void whom_they_fight(std::string& line);
    /// kNoEntity: a part of nobody whom the others know.
    rep::EntityId who_is(const il2::Object* part, int& link);
};

// ---- the players in the AI world

Inside::Weapon Inside::weapon(u16 item) {
    if (const auto known = weapons.find(item); known != weapons.end()) return known->second;
    ::game::ItemDef* definition = content::item(item);
    Weapon w = kNone;
    if (property_of<::game::ItemFirearmDef>(definition)) w = kFirearm;
    else if (property_of<::game::ItemMeleeWeaponDef>(definition)) w = kMelee;
    return weapons[item] = w;
}

/// What Player.Write says about our own player: what is in his hands, and where a gun points.
void Inside::look_at_hands() {
    armed = {};
    app::registry().each(game::kItem, [&](rep::Entity& e) {
        items::Place place;
        items::Info info;
        if (e.owner == rep::kHost || e.owner >= rep::kMaxPeers || !items::read(e.state(game::item_state::kPlace), place)) return;
        if (place.kind != items::Place::Kind::Hand || place.who != e.owner || !place.hands || !items::read(e.info(), info)) return;
        Armed& his = armed[e.owner];
        const Weapon what = weapon(info.def);
        if (what == kMelee) his.melee = true;
        if (what != kFirearm) return;
        his.firearm = true;
        Pose gun;
        for (Armed::Aim& aim : his.aim)
            if (!aim.there && app::pose_of(e.id, 0, gun)) {
                aim = {true, gun.p, gun.q * Vec3{0, 0, 1}};
                break;
            }
    });
}

std::array<PlayerNow, rep::kMaxPeers> Inside::players_now() const {
    std::array<PlayerNow, rep::kMaxPeers> now{};
    const local::Player& me = local::player();
    now[app::self()] = {me.there, me.alive && bodies::my_life() == bodies::Life::Alive, me.ghost, false, me.eyes, {}};
    for (const bodies::RemotePlayer& he : bodies::others())
        if (he.peer < rep::kMaxPeers) now[he.peer] = {true, he.life == bodies::Life::Alive, he.ghost, he.silent, he.eyes, armed[he.peer]};
    return now;
}

void Inside::look_at_players(const mod::Frame& frame) {
    std::array<PlayerNow, rep::kMaxPeers> now{};
    const bool in_world = app::role() != app::Role::None && app::in_world();
    if (!in_world && !players.busy()) return;
    if (in_world) {
        const bool host_here = app::is_host() && shared_here();
        if (host_here && frame.now >= armed_looked_at + 0.1) {
            armed_looked_at = frame.now;
            look_at_hands();
        }
        now = players_now();
    }
    players.update(app::self(), now, {in_world && app::is_host(), in_world && shared_here()}, frame.now);
}

// ---- who has slipped through on a guest

/// While the feature is off nothing stops the game here, and nobody notes whom it makes.
void Inside::look_for_strays() {
    if (!scene::blocks_spawns() || COOP_MUT("nobody_looks_for_them")) return;
    things.clear();
    host_game.list_enemies(things);
    for (Thing t : things) {
        strays.made(t);
        strays_kept.emplace_back(as<::game::Sosig>(t));
    }
}

void Inside::clear_strays(double now) {
    if (!strays.empty()) {
        strays.judge([](Thing t) { return il2::alive(as<::game::Sosig>(t)); }, [](Thing t) { return il2::alive(as<::game::Sosig>(t)->identity().get()); },
                     [this](Thing t) {
                         guard(singles, "remove an enemy of my own", [&] {
                             auto* sosig = as<::game::Sosig>(t);
                             COOP_WARN("enemies: %s was made here and not by the host; it goes", il2::name_of(sosig->profile().get()).c_str());
                             sosig->DestroySosig(true, true);
                         });
                     });
        if (strays.empty()) strays_kept.clear();
    }
    if (!scene::blocks_spawns() || now < drones_looked_at + 1) return;
    drones_looked_at = now;
    things.clear();
    host_game.list_drones(things);
    for (Thing t : things) {
        auto* object = as<::game::GameObject>(t);
        COOP_WARN("enemies: %s was made here and not by the host; it goes", il2::name_of(object).c_str());
        il2::destroy(body_of_drone(object));
        il2::destroy(object);
    }
}

// ---- who is who

void Inside::whom_they_fight(std::string& line) {
    struct Fight {
        int me = 0, others = 0, enemies = 0;
    } infected, rest;
    // Of the infected who stand there and fight nobody, the one next to a player who is not hidden from him.
    struct {
        float away = 90, turned = 0;  // none of them sees further
        rep::PeerId player = rep::kNoPeer;
        std::string does;
    } idle;
    int idlers = 0;
    const std::array<PlayerNow, rep::kMaxPeers> here = players_now();
    things.clear();
    host_game.list_enemies(things);
    for (Thing t : things) {
        auto* sosig = as<::game::Sosig>(t);
        ::game::SosigBrain* brain = sosig->brain();
        ::game::SosigBody* body = sosig->body();
        if (!il2::alive(brain) || !il2::alive(body) || body->BodyState_backing() == ::game::SosigBody_EBodyState::Dead) continue;
        ::game::SosigBehavior* now = brain->CurrentBehavior_backing();
        const bool dog = sosig->team() == ::game::AIManager_Team::Infected;
        // Who flees has a threat as well.
        ::game::Threat& threat = brain->_mainThreat();
        if (il2::alive(now) && il2::is<::game::SosigBehaviorCombat>(now) && threat.IsValid(brain->threatMemoryTime())) {
            Fight& fight = dog ? infected : rest;
            const rep::PeerId who = player_of(threat.entity);
            ++(who == rep::kNoPeer ? fight.enemies : who == app::self() ? fight.me : fight.others);
            continue;
        }
        if (!dog) continue;
        idlers++;
        const auto* links = body->links().get();
        ::game::SosigLink* chest = links && links->size() > kTorso ? (*links)[kTorso] : nullptr;
        if (!il2::alive(chest) || body->BodyState_backing() != ::game::SosigBody_EBodyState::InControl) continue;
        const Pose eyes = il2::fast::pose(chest->get_transform());
        for (rep::PeerId p = 0; p < rep::kMaxPeers; p++) {
            constexpr i32 kWalls = 1 << 3;  // Environment: what the eyes of enemies do not see through, glass and barriers of light too
            const Vec3 to = here[p].eyes.p - eyes.p;
            if (!here[p].here || !here[p].alive || here[p].ghost || here[p].silent || length(to) >= idle.away) continue;
            if (::game::Physics::Linecast(eyes.p, here[p].eyes.p, kWalls, ::game::QueryTriggerInteraction::Ignore)) continue;
            idle = {length(to), std::acos(std::clamp(dot(normalized(to), eyes.q * Vec3{0, 0, 1}), -1.0f, 1.0f)) * 180 / kPi, p, il2::alive(now) ? il2::class_name(now) : "nothing"};
        }
    }
    char text[200];
    if (infected.me + infected.others + infected.enemies + idlers) {
        std::snprintf(text, sizeof text, "; infected: %d after me, %d after the others, %d after other enemies, %d after nobody", infected.me, infected.others, infected.enemies, idlers);
        line += text;
        if (idle.player != rep::kNoPeer) {
            std::snprintf(text, sizeof text, " (in sight of player %d, %.0f m, turned %.0f degrees away from him: %s)", int(idle.player), double(idle.away), double(idle.turned),
                          idle.does.substr(idle.does.rfind('.') + 1).c_str());
            line += text;
        }
    }
    std::snprintf(text, sizeof text, "; the rest: %d after me, %d after the others, %d after other enemies", rest.me, rest.others, rest.enemies);
    line += text;
}

rep::EntityId Inside::who_is(const il2::Object* part, int& link) {
    link = 0;
    if (client) {
        auto* transform = il2::get_component<::game::Transform>(part);
        if (const puppet::Puppet* p = puppet::Puppet::of(transform, &link)) {
            if (link < 0) link = kTorso;
            return p->spec().role == puppet::Role::Enemy ? p->spec().entity : rep::kNoEntity;
        }
    } else if (host) {
        // His links stand at the top of the scene as soon as he lives; his skin and soft clothes stay with the rest of him.
        ::game::Sosig* sosig = nullptr;
        if (auto* l = il2::get_component_in_parent<::game::SosigLink>(part, true)) {
            link = l->linkIndex();
            sosig = il2::alive(l->body().get()) ? l->body()->sosig().get() : nullptr;
        } else {
            link = kTorso;
            sosig = il2::get_component_in_parent<::game::Sosig>(part, true);
        }
        if (il2::alive(sosig)) return host->entity_of(sosig);
    } else {
        return rep::kNoEntity;
    }
    link = 0;
    auto* rigid = il2::get_component_in_parent<::game::Rigidbody>(part, true);
    if (!rigid) return rep::kNoEntity;
    const i32 id = rigid->get_gameObject()->GetInstanceID();
    if (client) return client_game.drone_with_part(id);
    const Thing drone = host_game.drone_with_part(id);
    return drone ? host->entity_of(drone) : rep::kNoEntity;
}

// ---- module: life

EnemiesModule::EnemiesModule() : Module("enemies", {game::kEnemy, game::kDrone}, {game::kEnemyOrder, game::kSteal, game::kGrowthHit, game::kBodyPull}) { g_module = this; }
EnemiesModule::~EnemiesModule() { g_module = nullptr; }

std::vector<rep::KindRules> EnemiesModule::rules() const { return {kEnemyRules, kDroneRules}; }

void EnemiesModule::install() {
    inside_ = std::make_unique<Inside>(feature);
    inside_->hooks.install();
    inside_->mercy.install();
}

void EnemiesModule::session_started() {
    if (!inside_) return;
    Inside& in = *inside_;
    if (app::is_host()) {
        in.host = std::make_unique<Host>(app::registry(), in.host_game);
        in.host_game.set_core(in.host.get());
    } else {
        in.client = std::make_unique<Client>(app::registry(), in.client_game);
        in.client_game.set_core(in.client.get());
    }
}

void EnemiesModule::session_ended() {
    if (!inside_) return;
    Inside& in = *inside_;
    in.host_game.set_core(nullptr);
    in.client_game.set_core(nullptr);
    in.host.reset();
    in.client.reset();
    guard(in.singles, "my own people again", [&] { in.client_game.session_over(); });
    in.host_game.session_ended();
    in.crowd.forget();
    in.noises = {};
    in.hooks.let_go();
    in.mercy.let_go();
    in.turrets.world_opened();
    in.strays.clear();
    in.strays_kept.clear();
}

void EnemiesModule::world_opened() {
    if (!inside_) return;
    Inside& in = *inside_;
    if (in.host) in.host->world_opened();
    if (in.client) in.client->world_opened();
    in.turrets.world_opened();
}

void EnemiesModule::scene_leaving() {
    if (!inside_) return;
    Inside& in = *inside_;
    if (in.client) in.client->scene_leaving();
    in.players.scene_leaving();
    in.turrets.scene_leaving();
    in.host_game.scene_leaving();
    in.crowd.forget();
    in.client_game.scene_leaving();
    in.hooks.let_go();
    in.mercy.let_go();
    in.air.scene_leaving();
    in.strays.clear();
    in.strays_kept.clear();
}

// ---- module: frame

void EnemiesModule::update(const mod::Frame& frame) {
    if (!inside_) return;
    Inside& in = *inside_;
    in.hooks.frame_starts();
    in.mercy.frame_starts();
    if (frame.now >= in.friends_again && !guard(in.singles, "players in the AI world", [&] { in.look_at_players(frame); })) in.friends_again = frame.now + 2;
    if (!in.client) {
        if (in.host) in.crowd.update();
        in.turrets.rest(frame.now);
        return;
    }
    in.client->update(frame.now);
    in.client_game.step(frame.dt);
    in.clear_strays(frame.now);
    if (app::in_world()) in.turrets.aim(*in.client, frame.now);
}

void EnemiesModule::fixed(const mod::Frame&) {
    if (inside_ && inside_->host && app::in_world()) inside_->host->physics_step();
}

void EnemiesModule::late(const mod::Frame& frame) {
    if (inside_ && inside_->client && app::in_world() && app::registry().network_tick()) inside_->client->tell_hands(frame.now);
    if (!inside_ || !inside_->host || !app::in_world()) return;
    if (COOP_MUT("told_only_where_the_session_began") && app::registry().world() != 1) return;
    // Also not when the game has loaded the scene once more by itself, and there is no world for it yet.
    if (scene::world_here() == 0 && !COOP_MUT("told_on_the_way")) return;
    inside_->host->late(frame.now);
    if (shared_here() && app::registry().network_tick()) inside_->turrets.tell(*inside_->host);
}

// ---- module: registry

void EnemiesModule::spawned(rep::Entity& e) {
    if (inside_ && inside_->client) inside_->client->spawned(e);
}
void EnemiesModule::despawned(rep::Entity& e) {
    if (inside_ && inside_->client) inside_->client->despawned(e);
}
void EnemiesModule::state_changed(rep::Entity& e, rep::FieldId field) {
    if (inside_ && inside_->client) inside_->client->state_changed(e, field);
}
void EnemiesModule::streamed(rep::Entity& e, rep::FieldId field) {
    if (inside_ && inside_->client) inside_->client->streamed(e, field);
}
void EnemiesModule::event(rep::Entity* about, rep::EventKind kind, Bytes bytes, rep::PeerId from, double time) {
    if (inside_ && inside_->host) inside_->host->event(about, kind, bytes, from, time);
}
void EnemiesModule::resynced() {
    if (!inside_) return;
    if (inside_->client) {
        inside_->client->resynced();
        inside_->look_for_strays();
    }
    // On the host this comes only when the feature was switched off for a while.
    if (inside_->host) inside_->host->begin_again();
}
void EnemiesModule::peer_left(rep::PeerId p) {
    if (inside_ && inside_->host) inside_->host->peer_left(p);
}
float EnemiesModule::priority(const rep::Entity& e, rep::PeerId receiver) { return inside_ && inside_->host ? inside_->host->priority(e, receiver) : 1; }

// ---- module: for others

void EnemiesModule::numbers(std::string& line) {
    if (!inside_) return;
    char text[160];
    if (inside_->host)
        std::snprintf(text, sizeof text, "%zu enemies, %zu drones, %d turrets, they see %d of the others", inside_->host->enemies(), inside_->host->drones(),
                      inside_->turrets.count(), inside_->players.seen());
    else std::snprintf(text, sizeof text, "%d enemies, %d drones shown, %d turrets", inside_->client_game.shown_enemies(), inside_->client_game.shown_drones(), inside_->turrets.count());
    line += text;
    if (!inside_->host) {
        int people = 0, led = 0;
        inside_->client_game.people(people, led);
        if (people || inside_->client_game.exchanged()) {
            std::snprintf(text, sizeof text, "; %d people, %d of them led, %d exchanged", people, led, inside_->client_game.exchanged());
            line += text;
        }
    }
    if (inside_->host && shared_here()) inside_->whom_they_fight(line);
    // If this grows with every new enemy, they do not get the weapons that they come with.
    if (const int n = inside_->hooks.grabs_refused()) line += ", " + std::to_string(n) + " grabs refused";
    if (inside_->singles.errors > 0) line += ", errors " + std::to_string(inside_->singles.errors);
}

bool EnemiesModule::pose_of(const rep::Entity& e, int part, Pose& out) {
    if (!inside_) return false;
    return inside_->host ? inside_->host->pose_of(e.id, part, out) : inside_->client && inside_->client->pose_of(e.id, part, out);
}

bool EnemiesModule::identify(::game::Collider* collider, mod::Identity& out) {
    if (!inside_ || app::role() == app::Role::None || !il2::alive(collider)) return false;
    int link = 0;
    const rep::EntityId id = inside_->who_is(collider, link);
    rep::Entity* e = id != rep::kNoEntity ? app::registry().find(id) : nullptr;
    if (!e) return false;
    out = {e, link, app::is_host()};
    return true;
}

namespace {
/// Null without a session.
Inside* running() { return g_module && g_module->feature.on() && app::role() != app::Role::None ? g_module->inside() : nullptr; }
Real* real(rep::EntityId id) {
    Inside* in = running();
    return in && in->host ? static_cast<Real*>(in->host->enemy(id)) : nullptr;
}
}  // namespace

}  // namespace coop::enemies::glue

// ---- enemies.hpp

namespace coop::enemies {

using namespace glue;
namespace app = mod::app;

std::unique_ptr<mod::Module> make_module() { return std::make_unique<EnemiesModule>(); }

::game::Entity ai_entity(rep::PeerId peer) {
    Inside* in = running();
    if (!in) return {};
    return peer == app::self() ? own_entity() : glue::entity_of(in->players.body(peer));
}

rep::PeerId player_of(::game::Entity who) {
    Inside* in = running();
    if (!in || is_null(who)) return rep::kNoPeer;
    if (same(who, own_entity())) return app::self();
    for (rep::PeerId p = 0; p < rep::kMaxPeers; p++)
        if (const AiBody* body = in->players.body(p); body && same(who, glue::entity_of(body))) return p;
    return rep::kNoPeer;
}

/// What FirearmBase.Fire does for our own player. The game gives every noise of a player to the friendly team.
void alert_noise(Vec3 where, rep::PeerId who, Noise noise) {
    Inside* in = running();
    auto* manager = standing<::game::AIManager>();
    ::game::AIManager_DefaultSounds* sounds = manager ? manager->defaultSounds().get() : nullptr;
    if (!in || !in->host || !shared_here() || !sounds || !finite(where) || COOP_MUT("guests_are_not_heard")) return;
    ::game::ExternalReference_1<::game::PerceivableSoundProfile*>* which = nullptr;
    switch (noise) {
        case Noise::Shot: which = &sounds->gunshotSupersonic(); break;
        case Noise::SubsonicShot: which = &sounds->gunshotSubsonic(); break;
        case Noise::SuppressedShot: which = &sounds->gunshotSupersonicSuppressed(); break;
        case Noise::SuppressedSubsonicShot: which = &sounds->gunshotSubsonicSuppressed(); break;
        case Noise::Explosion: which = &sounds->explosion(); break;
    }
    ::game::PerceivableSoundProfile* profile = nullptr;
    if (!which || !which->TryGetAsset(profile) || !il2::alive(profile)) return;
    manager->SoundEvent(profile, where, ::game::AIManager_Team::Friendly);
    if (who < rep::kMaxPeers) in->noises[who][size_t(noise)] = {where, profile->_baseVolume(), noise_clock()};
}

rep::PeerId noise_by(const std::function<bool(Vec3 where, float volume)>& heard) {
    Inside* in = running();
    if (!in || !in->host) return rep::kNoPeer;
    for (rep::PeerId p = 0; p < rep::kMaxPeers; p++)
        for (const Inside::Made& m : in->noises[p])
            if (noise_clock() - m.at < kNoiseCounts && heard(m.where, m.volume)) return p;
    return rep::kNoPeer;
}

::game::Sosig* sosig_of(rep::EntityId enemy) {
    const Real* he = real(enemy);
    return he ? he->sosig() : nullptr;
}

::game::SosigLink* host_link(rep::EntityId enemy, int link) {
    const Real* he = real(enemy);
    return he ? he->link(link) : nullptr;
}

puppet::Puppet* puppet_of(rep::EntityId enemy) {
    Inside* in = running();
    EnemyPicture* picture = in && in->client ? in->client->enemy(enemy) : nullptr;
    return picture ? &static_cast<ShownBody*>(picture)->puppet() : nullptr;
}

bool is_person(rep::EntityId enemy) {
    Inside* in = running();
    if (!in) return false;
    if (in->host) {
        const Real* he = real(enemy);
        return he && il2::alive(he->sosig()) && il2::alive(he->sosig()->identity().get());
    }
    const EnemyInfo* info = in->client ? in->client->info_of(enemy) : nullptr;
    return info && info->person;
}

bool spared_by_guests(rep::EntityId enemy) {
    Inside* in = running();
    return in && in->host && in->host->is_merchant(enemy);
}

bool common_person(::game::Sosig* he) {
    // Not whether the feature runs: in the frame in which it breaks he is still borrowed.
    const puppet::Puppet* p = il2::alive(he) ? puppet::Puppet::of(he) : nullptr;
    return p && p->lent() && !COOP_MUT("his_death_costs_the_guest_his_shop");
}

::game::Sosig* own_person(rep::EntityId enemy) {
    const puppet::Puppet* he = puppet_of(enemy);
    ::game::SosigBody* body = he && he->lent() ? he->body() : nullptr;
    return il2::alive(body) ? body->sosig().get() : nullptr;
}

bool unseen(rep::EntityId enemy) {
    if (Inside* in = running()) return in->client && is_person(enemy) && !in->client->enemy(enemy);
    // Without this feature each game has its own people, and none of the host's is here.
    const rep::Entity* e = app::role() == app::Role::Client ? app::registry().find(enemy) : nullptr;
    if (!e || e->kind != game::kEnemy) return false;
    EnemyInfo info;
    Reader r(e->info());
    return read(r, info) && info.person;
}

bool mine_alone_near(Vec3 at, float within) {
    Inside* in = running();
    return in && in->client && OwnPeople::alone_near(at, within);
}

bool waits_for_a_piece(local::Hand hand) {
    Inside* in = running();
    return in && in->client && in->client_game.waits_for_a_piece(int(hand));
}

::game::SosigProfile* profile_of(rep::EntityId enemy) {
    if (::game::Sosig* sosig = sosig_of(enemy)) return sosig->profile();
    Inside* in = running();
    const EnemyInfo* info = in && in->client ? in->client->info_of(enemy) : nullptr;
    return info ? content::asset<::game::SosigProfile>(info->profile) : nullptr;
}

::game::GameObject* drone_of(rep::EntityId drone) {
    Inside* in = running();
    if (!in) return nullptr;
    if (in->host) {
        const auto* it = static_cast<RealBot*>(in->host->drone(drone));
        return it ? it->body() : nullptr;
    }
    const auto* picture = in->client ? static_cast<ShownDrone*>(in->client->drone(drone)) : nullptr;
    return picture ? picture->body() : nullptr;
}

rep::EntityId entity_of(::game::GameObject* part, int* link) {
    Inside* in = running();
    int found = 0;
    const rep::EntityId id = in && il2::alive(part) ? in->who_is(part, found) : rep::kNoEntity;
    if (link) *link = found;
    return id;
}

bool only_here(::game::SosigLink* link) {
    ::game::SosigBody* body = il2::alive(link) ? link->body().get() : nullptr;
    if (!il2::alive(body) || !il2::alive(body->sosig().get()) || puppet::Puppet::of(link)) return false;
    return entity_of(link->get_gameObject()) == rep::kNoEntity;
}

void painted_here(rep::EntityId enemy, std::span<const puppet::Mark> marks) {
    if (Inside* in = running(); in && in->client) in->client->painted_here(enemy, marks, app::frame().now);
}

void hangs_on_a_hand(rep::EntityId enemy, int link, bool is, bool strong) {
    if (Real* he = real(enemy); he && he->exists()) he->hangs_on_a_hand(link, is, strong);
}

bool sample_due(rep::EntityId enemy) {
    Inside* in = running();
    return !in || !in->host || in->host->due(enemy);
}

double sample_interval(rep::EntityId enemy) {
    Inside* in = running();
    if (in && in->host) return in->host->interval(enemy);
    return in && in->client ? in->client->interval(enemy) : rep::kNetworkTick;
}

void led_by_a_blade(rep::EntityId enemy) {
    if (Inside* in = running(); in && in->host) in->host->led_by_a_blade(enemy);
}

bool let_player_take(::game::GameObject* item, rep::PeerId player) {
    Inside* in = running();
    return in && in->host && in->host->let_player_take(item, player);
}

void tell_belongings_again() {
    if (Inside* in = running(); in && in->host) in->host->tell_belongings_again();
}

bool ready() {
    Inside* in = running();
    return !in || !in->host || in->crowd.ready();
}

Crowd crowd() {
    Inside* in = running();
    return in && in->host ? in->crowd.crowd() : Crowd{};
}

}  // namespace coop::enemies
