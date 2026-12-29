// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/HandCollider.hpp"
#include "gen/Footlong/InteractionHand.hpp"
#include "il2/il2.hpp"

#include "game/bodies/glue/module.hpp"

#include <algorithm>
#include <string>

#include "base/mutation.hpp"
#include "game/puppet/marks.hpp"
#include "game/schema.hpp"
#include "mod/settings.hpp"
#include "rep/replicator.hpp"

namespace coop::bodies {

namespace app = mod::app;

namespace glue {
namespace {
BodiesModule* g_module = nullptr;
}

BodiesModule::BodiesModule()
    : Module("bodies", {game::kPlayer}),
      stage(feature),
      core(stage),
      own_switch_(feature, [this](bool on) {
          mod::settings().set_flag(mod::key::kOwnBody, on);
          core.me.show_own_body(on);
      }),
      suffering_(feature, [this](const Hurt& hurt) { core.me.hurt(hurt, app::frame().now); }, [this] { return core.me.paints_my_images() || COOP_MUT("alone_is_not_alone"); }) {
    g_module = this;
}

BodiesModule::~BodiesModule() { g_module = nullptr; }

std::vector<rep::KindRules> BodiesModule::rules() const {
    rep::KindRules player;
    player.kind = game::kPlayer;
    player.name = "player";
    player.anyone_creates = true;
    player.when_owner_leaves = rep::KindRules::Orphan::Despawn;
    player.max_info = 0;
    player.max_state = 4096;  // all wounds of a life are less than half of this
    player.spawns_per_second = 2;
    return {player};
}

void BodiesModule::install() {
    guard(extras_, "notice what hurts me", [&] { suffering_.install(); });
    guard(extras_, "switch in the shop", [&] { own_switch_.install(); });
}

// ---- life

void BodiesModule::session_started() { core.session(&app::registry()); }
void BodiesModule::session_ended() { core.session(nullptr); }
void BodiesModule::world_opened() { core.world_opened(); }
void BodiesModule::scene_ready() { core.scene_ready(); }

void BodiesModule::scene_leaving() {
    core.scene_leaving();
    stage.scene_leaving();
    own_switch_.scene_leaving();
}

// ---- frame

/// The game's hand goes where the controller is and nothing feels it, until something of a layer that it knows is near: then the
/// physics leads it, and only so it strikes. Of players it knows nothing.
void BodiesModule::hands_know_players(const local::Player& me) {
    if (!me.there || me.rig == rig_) return;
    rig_ = me.rig;
    taught_ = {};
    guard(extras_, "fists", [&] {
        for (int h = 0; h < local::kHands; h++) {
            ::game::InteractionHand* hand = local::hand(local::Hand(h));
            if (!hand || !il2::alive(hand->collider().get())) continue;
            i32& mask = hand->collider()->collisionMask().m_Mask;
            taught_[size_t(h)] = !(mask & 1 << puppet::kLayerOfPlayers);
            mask |= 1 << puppet::kLayerOfPlayers;
        }
    });
}

bool BodiesModule::rest() {
    const bool same = local::player().rig == rig_;  // else those hands are gone
    rig_ = 0;
    if (!same || COOP_MUT("the_mask_stays")) return true;
    for (int h = 0; h < local::kHands; h++)
        if (::game::InteractionHand* hand = local::hand(local::Hand(h)); taught_[size_t(h)] && hand && il2::alive(hand->collider().get()))
            hand->collider()->collisionMask().m_Mask &= ~(1 << puppet::kLayerOfPlayers);
    return true;
}

void BodiesModule::update(const mod::Frame& frame) {
    stage.frame(frame.now);
    suffering_.frame();
    hands_know_players(local::player());
    core.update(frame.now, frame.dt, local::player());
}

void BodiesModule::late(const mod::Frame& frame) {
    // Without the scenes nobody says how my player is.
    if (!app::works("scene") && local::player().there) core.me.set_life(local::player().alive ? Life::Alive : Life::Dead);
    core.late(frame.now, frame.dt, local::player());
    stage.late(local::player());
}

void BodiesModule::really_hit(Vec3 told, int link, Vec3 at) {
    const bool body = link >= 0 && link < puppet::kLinks;
    suffering_.really(told, {body ? link : Spot::kHand, at}, body ? core.me.drawn()[size_t(link)].point(at) : told);
}

// ---- registry

void BodiesModule::spawned(rep::Entity& e) { core.spawned(e); }
void BodiesModule::despawned(rep::Entity& e) { core.despawned(e); }
void BodiesModule::state_changed(rep::Entity& e, rep::FieldId field) { core.state_changed(e, field); }
void BodiesModule::streamed(rep::Entity& e, rep::FieldId field) { core.streamed(e, field); }
void BodiesModule::resynced() { core.resynced(); }

void BodiesModule::numbers(std::string& line) {
    const auto others = core.cast.others();
    const auto shown = std::count_if(others.begin(), others.end(), [](const RemotePlayer& p) { return p.shown; });
    line += "others " + std::to_string(others.size()) + ", seen " + std::to_string(shown) + ", corpses " + std::to_string(core.cast.corpses()) + ", my wounds " +
            std::to_string(core.me.wounds());
}

// ---- questions of other features

/// For what sticks in a player. The items ask before my turn in the frame.
bool BodiesModule::pose_of(const rep::Entity& e, int part, Pose& out) { return core.seen_pose(e.owner, part, out, local::player(), app::frame().dt); }

bool BodiesModule::identify(::game::Collider* collider, mod::Identity& out) {
    return app::role() != app::Role::None && stage.identify(collider, out);
}

}  // namespace glue

// ---- bodies.hpp

using glue::g_module;

std::span<const RemotePlayer> others() { return g_module ? g_module->core.cast.others() : std::span<const RemotePlayer>{}; }
const RemotePlayer* other(rep::PeerId peer) { return g_module ? g_module->core.cast.find(peer) : nullptr; }
rep::EntityId entity_of(rep::PeerId peer) { return g_module ? g_module->core.entity_of(peer) : rep::kNoEntity; }
rep::PeerId player_of(rep::EntityId entity) { return g_module ? g_module->core.player_of(entity) : rep::kNoPeer; }
bool part_pose(rep::PeerId peer, int part, Pose& out) { return g_module && g_module->core.part_pose(peer, part, out); }
InTube in_tube(rep::PeerId peer, int hand, Vec3& moved) { return g_module ? g_module->core.cast.in_tube(peer, hand, moved) : InTube::No; }
local::ItemIndex worn(rep::PeerId peer, int slot) { return g_module ? g_module->core.cast.worn(peer, slot) : local::kNothing; }
Lives lives() { return g_module ? g_module->core.lives() : Lives{}; }

const Pose* glass() {
    const Mirror* mirror = g_module && g_module->feature.on() ? g_module->stage.mirror() : nullptr;
    return mirror && mirror->on ? &mirror->plane : nullptr;
}

bool reflected(rep::PeerId peer, int part, Pose& out) {
    if (!glass()) return false;
    if (peer != app::self()) {
        const RemotePlayer* his = other(peer);
        return his && his->in_mirror && part_pose(peer, part, out);
    }
    if (part >= 0 && part < puppet::kLinks) return g_module->stage.my_reflected(part, out);
    if (part < kSlots || part > kSlots + local::kShoulder) return part_pose(peer, part, out);
    puppet::Links links{};  // a slot hangs on the torso, or before the eyes
    if (!g_module->stage.my_reflected(puppet::kTorso, links[puppet::kTorso])) return false;
    out = slot_place(links, local::player().eyes, part - kSlots);
    return true;
}

void set_life(Life life, int deaths) {
    if (g_module) g_module->core.me.set_life(life, deaths);
}
void lie_down(int deaths) {
    if (g_module) g_module->core.me.lie_down(deaths);
}
Life my_life() { return g_module ? g_module->core.me.life() : Life::Waiting; }

void show_own_body(bool on) {
    if (g_module) g_module->show_own_body(on);
}

bool body_can_be_hit() { return g_module && g_module->stage.my_shapes_stand(); }
int part_of_me(::game::Collider* collider) { return g_module ? g_module->stage.part_of_me(collider) : -1; }
void really_hit(Vec3 told, int link, Vec3 at) {
    if (g_module) g_module->really_hit(told, link, at);
}

void add_wounds(std::span<const puppet::Mark> marks) {
    if (g_module) g_module->core.me.add_wounds(marks);
}
void strain(int link, float integrity, float severed) {
    if (g_module) g_module->core.me.strain(link, integrity, severed);
}

void painted_here(rep::PeerId peer, std::span<const puppet::Mark> marks) {
    if (!g_module) return;
    for (const puppet::Mark& mark : marks) g_module->core.cast.painted_here(peer, mark, app::frame().now);
}

std::unique_ptr<mod::Module> make_module() { return std::make_unique<glue::BodiesModule>(); }

}  // namespace coop::bodies
