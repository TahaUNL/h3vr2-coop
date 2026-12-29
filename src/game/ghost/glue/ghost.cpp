// Behind ghost/ghost.hpp: a Picture with a canvas in the scene, a Capture with a writer into the registry, and the yard
// where all of them are looked after.
#include "gen/Footlong/CyclicBolt_Breech.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Mesh.hpp"
#include "gen/UnityEngine.CoreModule/MeshFilter.hpp"
#include "gen/UnityEngine.CoreModule/MeshRenderer.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/il2.hpp"

#include "game/ghost/ghost.hpp"

#include <algorithm>
#include <map>
#include <vector>

#include "base/log.hpp"
#include "game/content/loader.hpp"
#include "game/ghost/glue/canvas.hpp"
#include "game/ghost/glue/flying.hpp"
#include "game/ghost/glue/live.hpp"
#include "game/ghost/glue/rooms.hpp"
#include "game/ghost/glue/yard.hpp"
#include "game/ghost/writer.hpp"
#include "game/local_player.hpp"
#include "mod/module.hpp"
#include "mod/work.hpp"
#include "rep/replicator.hpp"

namespace coop::ghost {

namespace {

namespace g = ::game;
using glue::LiveObject;
using glue::SceneCanvas;

constexpr double kMuzzleStays = 5;     // seconds after its ghost, for what still hangs on it
constexpr int kFramesPerLook = 16;     // between two looks at how far away a ghost is
constexpr float kReach = 0.6f;         // metres: nothing of an item is further from its middle
constexpr int kMostTold = 3;           // errors of one kind of item that are written out
constexpr int kMostFailures = 20;      // steps of building that may go wrong before a ghost is given up
constexpr double kPause = 0.5, kLongestPause = 30;  // seconds, after a live item could not be read

struct Shown;    // what a Ghost is
struct Watched;  // what a LookWriter is

struct Muzzle {
    int part = 0;
    il2::Handle<g::Transform> transform;
    double until = 0;
};

struct Yard {
    Feature* feature = nullptr;
    std::vector<Shown*> ghosts;
    std::vector<Watched*> writers;
    std::vector<Muzzle> left;  // muzzles without a ghost
    glue::Rooms rooms;
    glue::FlyingCases cases;
    std::vector<SpentCase> spent;
    std::map<content::Index, int> told;
    int errors = 0, frame = 0;
};
Yard& yard() {
    static Yard& y = *new Yard;
    return y;
}

/// What goes wrong with one picture costs a part of it and nothing else; the core does not try the same thing again.
template <class F>
bool attempt(content::Index item, const char* what, F&& f) {
    try {
        f();
        return true;
    } catch (const std::exception& e) {
        Yard& y = yard();
        y.errors++;
        if (y.told[item]++ < kMostTold) COOP_WARN("ghost: %s: %s: %s", std::string(content::ref_id(item)).c_str(), what, e.what());
        return false;
    }
}

Pose scaled(const Pose& p, float scale) { return {p.p * scale, p.q}; }

void destroy_object(g::Transform* t) {
    if (il2::alive(t)) il2::destroy(t->get_gameObject());
}

/// The fields of one entity.
class RegistryPort final : public FieldPort {
public:
    RegistryPort(rep::Replicator& registry, rep::EntityId id) : registry_(registry), id_(id), entity_(registry.find(id)) {}
    bool mine() const { return entity_ && entity_->owner == registry_.self(); }

    Bytes state(rep::FieldId f) override { return entity_->state(f); }
    Bytes stream(rep::FieldId f) override { return entity_->stream(f); }
    bool set_state(std::span<const rep::FieldValue> fields) override { return registry_.set_state(id_, fields); }
    bool set_stream(rep::FieldId f, Bytes value, double time) override { return registry_.set_stream(id_, f, value, time); }

private:
    rep::Replicator& registry_;
    rep::EntityId id_;
    rep::Entity* entity_;
};

// ---- a ghost

struct Shown {
    explicit Shown(content::Index i) : item(i), canvas(content::loader()), picture(content::prefabs(), i, canvas) {}

    void seen_at(Vec3 place) {
        const local::Player& me = local::player();
        if (!me.there) return;
        const float away = distance(me.eyes.p, place);
        urgency = -away / 5;
        picture.look_from(away);
    }

    void take_first_look() {
        if (!first) return;
        g::GameObject* real = first.live();
        if (real && !canvas.begun()) return;
        first.reset();
        if (!real) return;
        attempt(item, "its first look", [&] {
            const Template& t = *picture.model();
            LiveObject live(*content::loader().model(&t), t, real);
            Capture capture(t);
            picture.fill(capture.read(live));
        });
    }

    /// One small step of building it. True: nothing is left to do.
    bool step() {
        if (!canvas.begun()) {
            const bool read = attempt(item, "its prefab", [&] {
                picture.work(now);
                if (const Template* t = picture.model()) canvas.begin(*content::loader().model(t), *t);
            });
            broken = !read || !canvas.begun();
            if (!broken) take_first_look();
            return broken || !picture.has_work();
        }
        take_first_look();
        if (!attempt(item, "a part of it", [&] { picture.work(now); })) broken = ++failures >= kMostFailures;
        return broken || !picture.has_work();
    }

    void wake() {
        if (broken || !picture.has_work() || mod::work::pending(job) || !yard().feature) return;
        job = mod::work::add(*yard().feature, "building a ghost", urgency, [this] { return step(); });
    }

    void move_muzzles() {
        for (Muzzle& m : muzzles)
            if (g::Transform* t = m.transform.live()) il2::fast::set_pose(t, picture.pose() * scaled(canvas.pose_of(m.part), scale));
    }

    void throw_cases() {
        Yard& y = yard();
        picture.take_cases(y.spent);
        const glue::Model* model = y.spent.empty() ? nullptr : content::loader().model(picture.model());
        for (const SpentCase& c : y.spent) {
            const Pose from = picture.pose() * scaled(c.pose, scale);
            const Vec3 out = picture.pose().q * (model ? model->ejection(c.place) : Vec3{});
            attempt(item, "a spent case", [&] { y.cases.throw_out(c.type, from, out, mod::app::frame().now); });
        }
    }

    content::Index item;
    SceneCanvas canvas;  // before the picture, which draws on it
    Picture picture;
    il2::Handle<g::GameObject> first;  // the real object that it is to look like for the time being
    std::vector<Muzzle> muzzles;
    rep::Playback now{};
    mod::JobId job = 0;
    float urgency = 0, scale = 1;
    int failures = 0;
    bool broken = false;
};

// ---- an item that is watched

struct Watched {
    rep::EntityId entity;
    content::Index item;
    PrefabRef prefab;  // before those that read its template
    std::unique_ptr<LiveObject> live;
    std::unique_ptr<Capture> capture;
    std::unique_ptr<FieldWriter> writer;
    int failures = 0;
    double try_again = 0;
    bool told_unknown = false;

    void write(g::GameObject* object, RegistryPort& port, double time) {
        const Template* t = prefab.describe();
        if (!t) return;
        if (!writer) {
            capture = std::make_unique<Capture>(*t);
            writer = std::make_unique<FieldWriter>(*t);
        }
        if (!live || !live->is(object)) live = std::make_unique<LiveObject>(*content::loader().model(t), *t, object);
        writer->write(capture->read(*live), time, port);
        if (capture->unknown_looks > 0 && !told_unknown) {
            told_unknown = true;
            COOP_WARN("ghost: %s has a mesh or a material that is not known from its prefab", std::string(content::ref_id(item)).c_str());
        }
    }
};

}  // namespace

// ---- Ghost

struct Ghost::Body : Shown {
    using Shown::Shown;
};

Ghost::Ghost(content::Index item) : body_(std::make_unique<Body>(item)) { yard().ghosts.push_back(body_.get()); }

Ghost::~Ghost() {
    Yard& y = yard();
    std::erase(y.ghosts, body_.get());
    mod::work::cancel(body_->job);
    for (Muzzle& m : body_->muzzles) {
        m.until = mod::app::frame().now + kMuzzleStays;
        y.left.push_back(std::move(m));
    }
}

content::Index Ghost::item() const { return body_->item; }

void Ghost::fill_from(g::GameObject* live) {
    if (!il2::alive(live)) return;
    body_->first = live;
    body_->seen_at(il2::fast::position(live->get_transform()));
    body_->take_first_look();
    body_->wake();
}

void Ghost::reword(std::function<void(std::string&)> f) { body_->picture.reword(std::move(f)); }

void Ghost::read(const rep::Entity& e) {
    body_->picture.forget_fields();
    e.each_stream([&](rep::FieldId f, Bytes value, double time) { body_->picture.take_stream(f, value, time); });
    e.each_state([&](rep::FieldId f, Bytes value) { body_->picture.take_state(f, value); });
    body_->wake();
}
void Ghost::streamed(const rep::Entity& e, rep::FieldId f) { body_->picture.take_stream(f, e.stream(f), e.stream_time(f)); }
void Ghost::state_changed(const rep::Entity& e, rep::FieldId f) { body_->picture.take_state(f, e.state(f)); }

bool Ghost::ready() const { return body_->picture.ready(); }
bool Ghost::complete() const { return body_->picture.complete() && body_->canvas.root(); }
bool Ghost::failed() const { return body_->broken || body_->picture.failed(); }

void Ghost::update(const rep::Playback& now) {
    body_->now = now;
    attempt(body_->item, "a change of it", [&] { body_->picture.update(now); });
    body_->throw_cases();
}

void Ghost::place(const Pose& world, float scale) {
    Body& b = *body_;
    b.scale = scale;
    b.seen_at(world.p);
    attempt(b.item, "its place", [&] {
        b.picture.place(world, scale);
        b.move_muzzles();
    });
}

void Ghost::show(bool on) {
    attempt(body_->item, "showing it", [&] { body_->picture.show(on); });
}
bool Ghost::shown() const { return body_->picture.shown(); }

bool Ghost::opened() const { return body_->canvas.glow().shown(); }
void Ghost::lies_in(std::vector<Lies> lies, bool hangs) {
    attempt(body_->item, "what lies in it", [&] { body_->canvas.glow().tell(std::move(lies), hangs); });
}

const Pose& Ghost::pose() const { return body_->picture.pose(); }
g::Transform* Ghost::transform() const { return body_->picture.complete() ? body_->canvas.root() : nullptr; }

g::Transform* Ghost::muzzle(int barrel) {
    Body& b = *body_;
    const Template* t = b.picture.model();
    const int part = t && complete() ? t->muzzle(barrel) : -1;
    if (part < 0 || t->parts[size_t(part)].kind != PartKind::Anchor) return nullptr;
    for (Muzzle& m : b.muzzles)
        if (g::Transform* there = m.part == part ? m.transform.live() : nullptr) return there;
    std::erase_if(b.muzzles, [](const Muzzle& m) { return !m.transform.live(); });
    g::Transform* made = g::GameObject::New("coop muzzle")->get_transform();
    b.muzzles.push_back({part, made, 0});
    b.move_muzzles();
    return made;
}

g::GameObject* Ghost::prefab() const { return content::loader().prefab(body_->picture.prefab().ticket()); }

// ---- LookWriter

struct LookWriter::Body : Watched {};

LookWriter::LookWriter(rep::EntityId entity, content::Index item) : body_(std::make_unique<Body>()) {
    body_->entity = entity;
    body_->item = item;
    body_->prefab = content::prefabs().get(item);
    yard().writers.push_back(body_.get());
}
LookWriter::~LookWriter() { std::erase(yard().writers, body_.get()); }

bool LookWriter::write(g::GameObject* live) {
    Body& b = *body_;
    const double now = mod::app::frame().now;
    if (!il2::alive(live) || !b.prefab.ready() || now < b.try_again) return false;
    rep::Replicator& registry = mod::app::registry();
    RegistryPort port(registry, b.entity);
    if (!port.mine()) return false;
    if (attempt(b.item, "reading it", [&] { b.write(live, port, registry.host_time()); })) {
        b.failures = 0;
        return b.writer != nullptr;
    }
    // Something about it is in between; it is looked at anew, from the beginning, a little later.
    b.live.reset();
    b.try_again = now + std::min(kPause * double(1 << std::min(b.failures++, 10)), kLongestPause);
    return false;
}

void LookWriter::stop() {
    if (!body_->writer) return;
    rep::Replicator& registry = mod::app::registry();
    RegistryPort port(registry, body_->entity);
    if (port.mine()) body_->writer->stop(registry.host_time(), port);
}
void LookWriter::restart() {
    if (body_->writer) body_->writer->restart();
}

// ---- StaticGhost

struct StaticGhost::Body {
    PrefabRef prefab;
    content::Index item = content::kNone;
    std::vector<il2::Handle<g::GameObject>> pieces;
    bool shown = false;

    void take_down() {
        for (auto& p : pieces) il2::destroy(p);
        pieces.clear();
    }
};

StaticGhost::StaticGhost(content::Index wearable) : body_(std::make_unique<Body>()) {
    body_->item = wearable;
    body_->prefab = content::prefabs().get(wearable);
}
StaticGhost::~StaticGhost() {
    if (il2::ready()) attempt(body_->item, "taking it off", [&] { body_->take_down(); });
}

bool StaticGhost::ready() const { return body_->prefab.ready(); }
bool StaticGhost::failed() const { return body_->prefab.failed(); }

bool StaticGhost::attach(std::span<g::Transform* const> links, int layer) {
    Body& b = *body_;
    const Template* t = b.prefab.ready() ? b.prefab.describe() : nullptr;
    const glue::Model* model = content::loader().model(t);
    if (!model) return false;
    b.take_down();
    for (const Attach& attach : t->attaches) {
        g::Transform* link = attach.link < links.size() ? links[attach.link] : nullptr;
        if (!il2::alive(link)) continue;
        for (const Piece& piece : pieces_of(*t, attach)) {
            attempt(b.item, "a piece of it", [&] {
                const glue::Source& source = model->source(piece.part);
                if (!source.mesh) return;
                g::GameObject* object = g::GameObject::New("coop worn");
                b.pieces.emplace_back(object);
                object->SetActive(b.shown);
                object->set_layer(layer);
                g::Transform* at = object->get_transform();
                il2::fast::set_parent(at, link, false);
                il2::fast::set_local_pose(at, piece.pose);
                il2::fast::set_local_scale(at, piece.scale);
                il2::add_component<g::MeshFilter>(object)->set_sharedMesh(source.mesh);
                auto* renderer = il2::add_component<g::MeshRenderer>(object);
                renderer->set_sharedMaterials(source.renderer->get_sharedMaterials());
                renderer->set_shadowCastingMode(source.renderer->get_shadowCastingMode());
                renderer->set_receiveShadows(source.renderer->get_receiveShadows());
            });
        }
    }
    return true;
}

void StaticGhost::show(bool on) {
    body_->shown = on;
    for (auto& p : body_->pieces)
        if (p.live()) il2::fast::set_active(p, on);
}

// ---- the yard

void glue::begin_yard(Feature& feature) { yard().feature = &feature; }

void glue::hook_ejection(Feature& feature) {
    // By itself, or because somebody pulls the bolt back. What is fired by hand only (revolvers, guns that break open, bolt actions) shows
    // its spent round for long enough. The guns of others do not run here.
    il2::Hook<g::CyclicBolt_Breech::M::EjectRound>::before(feature, [](g::CyclicBolt_Breech* breech, auto&...) {
        int place = 0;
        RoundState round;
        for (Watched* w : yard().writers)
            if (w->live && w->capture && w->live->leaves(breech, place, round)) return w->capture->throws_out(place, round);
    });
}

void glue::look_after_yard() {
    for (Shown* b : yard().ghosts) b->wake();
}

void glue::end_frame_of_yard(double now, float dt) {
    Yard& y = yard();
    y.frame++;
    const local::Player& me = local::player();
    y.rooms.look();
    for (size_t i = 0; i < y.ghosts.size(); i++) {
        Shown& b = *y.ghosts[i];
        if (!b.picture.shown()) continue;
        attempt(b.item, "its lights", [&] {
            b.canvas.frame(now);
            b.canvas.behind_walls(y.rooms.out_of_sight(b.picture.pose().p, kReach));
            if (me.there && (size_t(y.frame) + i) % kFramesPerLook == 0) b.canvas.look_from(me.eyes.p);
        });
    }
    y.cases.frame(now, dt);
    std::erase_if(y.left, [&](Muzzle& m) {
        if (now < m.until && m.transform.live()) return false;
        destroy_object(m.transform);
        return true;
    });
}

void glue::clear_yard() {
    Yard& y = yard();
    y.cases.clear();
    for (Muzzle& m : y.left) destroy_object(m.transform);
    y.left.clear();
    y.rooms = {};
}

void glue::describe_yard(std::string& line) {
    Yard& y = yard();
    int building = 0, shown = 0, behind = 0, drawn = 0, odd = 0;
    for (const Shown* b : y.ghosts) {
        building += !b->picture.complete();
        shown += b->picture.shown();
        behind += b->picture.shown() && b->canvas.behind();
        drawn += b->picture.shown() ? b->canvas.drawn() : 0;
    }
    for (const Watched* b : y.writers)
        if (b->capture) odd += b->capture->not_finite + b->capture->unknown_looks;
    line += "ghosts " + std::to_string(shown) + " shown";
    if (behind) line += " (" + std::to_string(behind) + " in rooms that cannot be seen)";
    line += ", " + std::to_string(building) + " being built, " + std::to_string(drawn) + " renderers, " +
            std::to_string(y.writers.size()) + " items watched";
    if (y.cases.size()) line += ", " + std::to_string(y.cases.size()) + " cases";
    if (y.errors) line += ", " + std::to_string(y.errors) + " errors";
    if (odd) line += ", " + std::to_string(odd) + " odd values";
}

}  // namespace coop::ghost
