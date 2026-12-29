// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/AIManager.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Physics.hpp"
#include "gen/UnityEngine.PhysicsModule/QueryTriggerInteraction.hpp"
#include "il2/il2.hpp"

#include "game/bodies/glue/stage.hpp"

#include <utility>

#include "base/mutation.hpp"
#include "game/bodies/glue/figures.hpp"
#include "game/items/items.hpp"
#include "game/map/colours.hpp"
#include "game/scene/scene.hpp"
#include "game/sound/sound.hpp"
#include "mod/session.hpp"
#include "mod/work.hpp"
#include "rep/replicator.hpp"

namespace coop::bodies::glue {

namespace app = mod::app;
namespace queue = mod::work;

void GameStage::scene_leaving() {
    for (Beside& b : beside_) b = {};
    my_shapes_ = {};
    images_.scene_leaving();
    workshop_.close();
}

// ---- figures

std::unique_ptr<Figure> GameStage::figure(Figure::As as, rep::PeerId, rep::EntityId entity) {
    if (!standing<::game::AIManager>()) return nullptr;  // it knows what a sosig is made of
    return GameFigure::make(as, entity, workshop_, parts_);
}

u32 GameStage::work(const char* what, float urgency, std::function<bool()> step) {
    // Whoever has asked for the figure throws it away in time, also when a scene ends.
    return queue::add(feature_, what, urgency, [this, what, step = std::move(step)] {
        try {
            return step();
        } catch (...) {
            failed(what);
            return true;  // the job is over, and not done: that is how the core learns of it
        }
    }, queue::Lives::Game);
}

void GameStage::hurry(u32 job, float urgency) { queue::set_urgency(job, urgency); }
void GameStage::cancel(u32 job) { queue::cancel(job); }
bool GameStage::working(u32 job) { return queue::pending(job); }

// ---- besides the figure

template <class T, class Make, class Use>
void GameStage::keep(Extra<T>& extra, const char* what, bool needed, Make&& make, Use&& use) {
    if (!extra.made && (!needed || !extra.pause.over(now_) || !std::exchange(may_build_, false))) return;
    const bool well = guard(parts_, what, [&] {
        if (!extra.made) extra.made = make();
        use(*extra.made);
    });
    if (well) return;
    if (COOP_MUT("no_name_no_player")) il2::fail("%s", what);
    extra.made.reset();
    extra.pause.failed(now_);
}

void GameStage::shapes(rep::PeerId peer, rep::EntityId entity, const HitShapes* where) {
    Beside& his = beside_[peer];
    his.entity = entity;
    keep(his.shapes, "what bullets meet of a player", where, [&] { return std::make_unique<HitBoxes>(workshop_, false); }, [&](HitBoxes& b) { b.place(where); });
}

void GameStage::boxes(rep::PeerId peer, const GameBoxes* where) {
    // Bullets look for these too, as long as nothing else stands for my own player.
    if (!my_shapes_stand()) where = nullptr;
    keep(beside_[peer].boxes, "where beams end at a player", where, [&] { return std::make_unique<BeamBoxes>(workshop_); }, [&](BeamBoxes& b) { b.place(where); });
}

void GameStage::my_shapes(rep::EntityId entity, const HitShapes* where) {
    me_ = entity;
    if (!where) return my_shapes_.made.reset();  // alone the game has its player for itself
    keep(my_shapes_, "what bullets meet of my player", true, [&] { return std::make_unique<HitBoxes>(workshop_, true); }, [&](HitBoxes& b) { b.place(where); });
}

void GameStage::block(rep::PeerId peer, const Blocker& blocker) {
    keep(beside_[peer].barrier, "what keeps me out of a player", blocker.on, [] { return std::make_unique<Barrier>(); }, [&](Barrier& b) { b.place(blocker); });
}

void GameStage::tag(rep::PeerId peer, const Tag* tag) {
    // Who leaves goes from the list of the session a moment before he goes from the registry.
    const net::Peer* he = tag ? mod::session::player(peer) : nullptr;
    const std::string_view name = he ? std::string_view(he->name) : std::string_view();
    const letters::Shapes shapes = he ? he->shapes : letters::Shapes::Unsaid;
    // With one other player everybody knows whose mark that on the map is.
    std::optional<Color> ink;
    if (mod::session::players().size() > 2 && !COOP_MUT("names_have_no_colour")) ink = map::tone_of(peer).ink;
    keep(beside_[peer].tag, "name of a player", tag, [&] { return std::make_unique<NameTag>(workshop_); }, [&](NameTag& t) { t.show(name, shapes, ink, tag); });
}

void GameStage::forget(rep::PeerId peer) { beside_[peer] = {}; }

void GameStage::step(Vec3 at, float intensity, float pitch) { sound::step(at, intensity, pitch); }
void GameStage::cry(rep::EntityId me, Vec3 head, bool dying) { sound::cry(me, kHead, head, dying); }

bool GameStage::identify(::game::Collider* collider, mod::Identity& out) const {
    rep::EntityId whose = me_;
    int part = part_of_me(collider);
    const bool mine = part >= 0;
    for (const Beside& his : beside_) {
        if (part >= 0) break;
        if (his.shapes.made) part = his.shapes.made->part_of(collider);
        if (part < 0 && ((his.boxes.made && his.boxes.made->is(collider)) || (his.barrier.made && his.barrier.made->is(collider)))) part = kTorso;
        whose = his.entity;
    }
    if (part < 0) {
        const puppet::Puppet* body = puppet::Puppet::of(collider, &part);
        if (!body || body->spec().role != puppet::Role::Player) return false;
        whose = body->spec().entity;
        if (part < 0) part = kTorso;
    }
    rep::Entity* entity = app::registry().find(whose);
    if (!entity) return false;
    out = {entity, part, mine};
    return true;
}

// ---- questions

bool GameStage::hides(rep::PeerId peer) { return app::works("scene") && scene::hides_body(peer); }
std::optional<scene::Birth> GameStage::birth(rep::PeerId peer) { return app::works("scene") ? scene::birth(peer) : std::nullopt; }

const Mirror* GameStage::mirror() {
    const Mirror* found = nullptr;
    guard(parts_, "mirror in the hub", [&] { found = images_.mirror(); });
    return found;
}

bool GameStage::ground_below(Vec3 feet) {
    // Environment, DefaultNoSelfCollide, PlayerBarrierWalkable: what the game's mover stands on. On stairs his feet are above the step or in it.
    constexpr i32 kGround = 1 << 3 | 1 << 13 | 1 << 17;
    constexpr float kAbove = 0.5f, kBelow = 0.3f;
    return ::game::Physics::Raycast(feet + Vec3{0, kAbove, 0}, Vec3{0, -1, 0}, kAbove + kBelow, kGround, ::game::QueryTriggerInteraction::Ignore);
}

Stage::Held GameStage::in_hand(int hand) {
    if (!app::works("items")) return {};
    const items::InHand held = items::in_hand(items::Hand(hand));
    return {held.item, held.pose};
}

bool GameStage::shown_at(rep::EntityId item, rep::PeerId owner, Pose& out) {
    if (app::role() == app::Role::None) return false;
    const rep::Entity* entity = app::registry().find(item);
    return entity && entity->owner == owner && app::pose_of(item, 0, out);
}

void GameStage::late(const local::Player& me) {
    if (const Mirror* found = mirror(); found && found->on) guard(parts_, "my hands in the mirror", [&] { images_.follow(me); });
}

void GameStage::say(const char* title, const char* text) { app::toast(title, text); }

void GameStage::failed(const char* what) { coop::detail::guard_failed(parts_, what); }

}  // namespace coop::bodies::glue
