// A made-up game for the ghosts: transforms with renderers, prefabs and live copies of them, rounds and magazines. And
// eyes: what somebody would see who looks at an item, found out without any code of the ghosts.
#pragma once

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

#include "game/ghost/capture.hpp"
#include "game/ghost/picture.hpp"
#include "game/ghost/template.hpp"
#include "testing.hpp"

namespace coop::ghost::test {

class Random {
public:
    explicit Random(u32 seed) : engine_(seed) {}
    int below(int n) { return int(engine_() % u32(n)); }
    int from(int lo, int hi) { return lo + below(hi - lo + 1); }
    float real(float lo, float hi) { return lo + (hi - lo) * float(engine_() >> 8) / float(1 << 24); }
    bool chance(double p) { return double(engine_()) < p * 4294967296.0; }
    Vec3 vec(float size) { return {real(-size, size), real(-size, size), real(-size, size)}; }
    Quat rotation() {
        while (true) {
            const Quat q{real(-1, 1), real(-1, 1), real(-1, 1), real(-1, 1)};
            if (dot(q, q) > 0.01f && dot(q, q) < 1) return normalized(q);
        }
    }
    Quat small_rotation(float radians) { return axis_angle(normalized(vec(1), {0, 1, 0}), real(-radians, radians)); }
    template <class T>
    const T& of(const std::vector<T>& list) {
        return list[size_t(below(int(list.size())))];
    }

private:
    std::mt19937 engine_;
};

/// Degrees between two rotations, exact for small ones.
inline float degrees(Quat a, Quat b) { return length(rotation_vector(normalized(inverse(a) * b))) * kRadToDeg; }

struct Drawing {
    PartKind kind = PartKind::Mesh;
    bool enabled = true, own_material = false;
    Asset mesh = 0, material = 0;
    float blend = 0;
    std::string text;
};

struct Thing {
    Handle parent = 0;
    std::vector<Handle> children;
    std::string name;
    Pose local;
    Vec3 scale{1, 1, 1};
    bool active = true;
    std::unique_ptr<Drawing> drawing;
};

/// Everything there is, prefabs too.
class Scene final : public Tree {
public:
    Handle add(Handle parent, std::string name, Pose local = {}, Vec3 scale = {1, 1, 1}) {
        const Handle h = next_ += 16;
        Thing& t = things_[h];
        t.parent = parent;
        t.name = std::move(name);
        t.local = local;
        t.scale = scale;
        if (parent) things_.at(parent).children.push_back(h);
        return h;
    }
    bool alive(Handle h) const { return things_.contains(h); }
    Thing& at(Handle h) { return things_.at(h); }

    /// Like SetParent(parent, true): it stays where it is in the world.
    void move_to(Handle h, Handle parent) {
        const Pose here = world(h);
        Thing& t = at(h);
        if (t.parent) std::erase(at(t.parent).children, h);
        t.parent = parent;
        if (parent) at(parent).children.push_back(h);
        t.local = parent ? relative(world(parent), here) : here;
    }
    void destroy(Handle h) {
        while (!at(h).children.empty()) destroy(at(h).children.back());
        if (at(h).parent) std::erase(at(at(h).parent).children, h);
        things_.erase(h);
    }
    Pose world(Handle h) const {
        const Thing& t = things_.at(h);
        if (!t.parent) return t.local;
        const Pose above = world(t.parent);
        return above * Pose{coop::scale(world_scale(t.parent), t.local.p), t.local.q};
    }
    Vec3 world_scale(Handle h) const {
        const Thing& t = things_.at(h);
        return t.parent ? coop::scale(world_scale(t.parent), t.scale) : t.scale;
    }

    // Tree
    Handle parent(Handle h) override { return at(h).parent; }
    int children(Handle h) override { return int(at(h).children.size()); }
    Handle child(Handle h, int i) override { return at(h).children[size_t(i)]; }
    std::string name(Handle h) override { return at(h).name; }
    void read(Handle h, Pose& local, Vec3& scale, bool& active) override {
        const Thing& t = at(h);
        local = t.local, scale = t.scale, active = t.active;
    }

private:
    std::map<Handle, Thing> things_;
    Handle next_ = 1000;
};

struct Prefab {
    Handle root = 0;
    std::vector<Handle> renderers;  // in depth-first order
    std::vector<Handle> can_leave;  // named by a component
    std::vector<Handle> stacks;
    std::vector<Asset> spare_meshes, spare_materials;
    Findings findings;
    int capacity = 30;              // of each magazine
    bool two_columns = true;
};

/// Fills in what the renderers of the finished tree are.
inline void find_renderers(Scene& scene, Prefab& p, Handle h) {
    if (const Drawing* d = scene.at(h).drawing.get()) {
        p.renderers.push_back(h);
        p.findings.renderers.push_back({h, d->kind, d->enabled, d->own_material, d->mesh, d->material, d->blend});
    }
    for (Handle child : scene.at(h).children) find_renderers(scene, p, child);
}

/// A round: a case and a bullet for the unfired one, the case alone for the fired one. All rounds look like this here.
inline Prefab make_round_prefab(Scene& scene, Asset first_mesh) {
    Prefab p;
    p.root = scene.add(0, "Round");
    for (const char* name : {"unfired", "fired"}) {
        const Handle h = scene.add(p.root, name);
        scene.at(h).drawing = std::make_unique<Drawing>();
        scene.at(h).drawing->mesh = first_mesh++;
        scene.at(h).drawing->material = 7;
    }
    find_renderers(scene, p, p.root);
    return p;
}

/// Any item: up to `most` renderers in a tree with many equal names.
inline Prefab make_prefab(Scene& scene, Random& random, int most) {
    static const std::vector<std::string> names = {"Body", "Slide", "Cube", "Cube", "Pin", "Trigger", "cols"};
    Prefab p;
    p.root = scene.add(0, "Item");
    std::vector<Handle> all = {p.root};
    const int things = random.from(1, most * 2);
    int renderers = 0;
    Asset mesh = 100, material = 500;
    for (int i = 0; i < things; i++) {
        const Handle h = scene.add(random.of(all), random.of(names), {random.vec(0.3f), random.rotation()});
        all.push_back(h);
        Thing& t = scene.at(h);
        t.active = random.chance(0.85);
        if (renderers == most || random.chance(0.4)) continue;
        renderers++;
        t.drawing = std::make_unique<Drawing>();
        Drawing& d = *t.drawing;
        d.kind = random.chance(0.8) ? PartKind::Mesh : random.chance(0.5) ? PartKind::Text : PartKind::Skinned;
        d.enabled = random.chance(0.85);
        d.mesh = d.kind == PartKind::Text ? 0 : random.chance(0.2) ? mesh : ++mesh;
        d.material = d.kind == PartKind::Text ? 0 : random.chance(0.4) ? material : ++material;
        d.own_material = d.kind == PartKind::Mesh && random.chance(0.1);
        d.blend = d.kind == PartKind::Skinned && random.chance(0.5) ? 30.0f : 0.0f;
        d.text = d.kind == PartKind::Text ? "text" : "";
    }
    // Scales only where nothing is below: anything else would shear.
    for (Handle h : all)
        if (h != p.root && scene.at(h).children.empty() && random.chance(0.3)) scene.at(h).scale = Vec3{1, 1, 1} * random.real(0.05f, 3) + random.vec(0.02f);
    for (Handle h : all)
        if (h != p.root && random.chance(0.15)) p.can_leave.push_back(h);
    for (int i = random.below(3); i > 0; i--) p.stacks.push_back(random.of(all));
    for (int i = 0; i < 3; i++) p.spare_meshes.push_back(900 + Asset(i)), p.spare_materials.push_back(950 + Asset(i));

    find_renderers(scene, p, p.root);
    p.findings.movers = p.can_leave;
    p.findings.stacks = p.stacks;
    p.findings.meshes = p.spare_meshes;
    p.findings.materials = p.spare_materials;
    p.findings.see_through = random.chance(0.4);
    for (Handle h : all) {
        if (h != p.root && random.chance(0.05)) p.findings.private_below.push_back(h);
        if (h != p.root && random.chance(0.08)) p.findings.dangling_below.push_back(h);
        if (p.findings.muzzles.size() < 4 && random.chance(0.05)) p.findings.muzzles.push_back(h);
    }
    return p;
}

/// Where the i-th round from the top sits when there are `count`: as the game has it, in two columns the side depends on
/// whether the count is even. Relative to the magazine.
inline Pose seat_pose(const Prefab& p, int i, int count) {
    const float way = float(i) * 0.0101f, bend = -2.9f * way;
    const float side = p.two_columns ? ((i + count) % 2 ? 0.0047f : -0.0047f) : 0.0f;
    return {{side, -way, 0.12f * way}, axis_angle({1, 0, 0}, bend)};
}

/// A copy of a prefab that is alive.
struct Instance {
    const Prefab* prefab = nullptr;
    Handle root = 0;
    std::unordered_map<Handle, Handle> twin;  // of each transform of the prefab
    struct Loose {
        Item type = kNoItem;
        bool fired = false;
        Handle under = 0;  // a transform of the item
        Pose at;           // relative to that
    };
    std::array<Loose, 6> rounds;  // chambers, bolts
    struct Magazine {
        std::vector<Shell> shells;
        bool locked_in_gun = false;
        bool top_moves = false;
        Pose top;  // relative to the item
    };
    std::vector<Magazine> magazines;
    LookState look;  // what is neither magazine nor text
};

inline Handle copy_tree(Scene& scene, Handle from, Handle parent, Instance& out) {
    const Handle h = scene.add(parent, scene.at(from).name, scene.at(from).local, scene.at(from).scale);
    scene.at(h).active = scene.at(from).active;
    if (scene.at(from).drawing) scene.at(h).drawing = std::make_unique<Drawing>(*scene.at(from).drawing);
    out.twin[from] = h;
    for (size_t i = 0; i < scene.at(from).children.size(); i++) copy_tree(scene, scene.at(from).children[i], h, out);
    return h;
}
inline Instance instantiate(Scene& scene, const Prefab& p) {
    Instance item;
    item.prefab = &p;
    item.root = copy_tree(scene, p.root, 0, item);
    item.magazines.resize(p.stacks.size());
    return item;
}

/// What the glue is in the mod.
class FakeItem final : public LiveItem {
public:
    FakeItem(Scene& scene, const Template& t, Instance& item) : scene_(scene), template_(t), item_(item) {
        std::vector<Handle> movers;
        for (Handle h : item.prefab->can_leave) movers.push_back(scene.alive(item.twin.at(h)) ? item.twin.at(h) : 0);
        nodes_ = find_nodes(t, scene, item.root, movers);
    }

    void node(int i, NodeNow& out) override {
        const Handle h = nodes_[size_t(i)];
        out.alive = h && scene_.alive(h);
        if (!out.alive) return;
        const Thing& t = scene_.at(h);
        const i16 parent = template_.nodes[size_t(i)].parent;
        out.attached = t.parent == (parent == kRoot ? item_.root : nodes_[size_t(parent)]);
        out.active = t.active, out.local = t.local, out.scale = t.scale;
    }
    Whereabouts whereabouts(int node) override {
        const Handle h = node == kRoot ? item_.root : nodes_[size_t(node)];
        return {scene_.at(h).parent, scene_.at(h).local, scene_.world(h)};
    }
    void renderer(int part, RendererNow& out) override {
        const Drawing& d = *drawing(part);
        out = {d.enabled, d.mesh, d.material, d.blend};
    }
    std::string_view text(int part) override { return drawing(part)->text; }
    void rounds(std::span<RoundState> out) override {
        for (size_t i = 0; i < item_.rounds.size(); i++) {
            const Instance::Loose& r = item_.rounds[i];
            if (r.type == kNoItem || !scene_.alive(r.under)) continue;
            out[i] = {r.type, r.fired, relative(scene_.world(item_.root), scene_.world(r.under) * r.at)};
        }
    }
    void stack(int i, StackNow& out) override {
        const Instance::Magazine& m = item_.magazines[size_t(i)];
        out.shells = m.shells;
        out.enclosed = m.locked_in_gun;
        out.top_moves = m.top_moves;
        out.top = m.top;
    }
    void seats(int i, size_t count, std::vector<Pose>& out) override {
        const int all = int(item_.magazines[size_t(i)].shells.size());
        for (int k = 0; k < int(count); k++) out.push_back(seat_pose(*item_.prefab, k, all));
        seat_reads++;
    }
    void look(LookState& out) override {
        out.laser = item_.look.laser, out.activated = item_.look.activated;
        out.sight = item_.look.sight, out.decal = item_.look.decal, out.flag = item_.look.flag;
    }
    int seat_reads = 0;

private:
    const Drawing* drawing(int part) {
        const i16 node = template_.parts[size_t(part)].node;
        return scene_.at(node == kRoot ? item_.root : nodes_[size_t(node)]).drawing.get();
    }

    Scene& scene_;
    const Template& template_;
    Instance& item_;
    std::vector<Handle> nodes_;
};

// ---- eyes

struct SeenPart {
    bool visible = false;
    Pose pose;  // relative to the item
    Vec3 scale;
    Asset mesh = 0, material = 0;
    float blend = 0;
    std::string text;
};
struct SeenRound {
    Item type = kNoItem;
    bool fired = false;
    Pose pose;
};
struct Seen {
    std::vector<SeenPart> parts;  // by renderer of the prefab
    std::vector<SeenRound> rounds;
};

inline Seen look_at(Scene& scene, const Instance& item) {
    Seen seen;
    const Pose root = scene.world(item.root);
    const auto place = [&](Handle h) { return relative(root, scene.world(h)); };
    for (size_t i = 0; i < item.prefab->renderers.size(); i++) {
        SeenPart& part = seen.parts.emplace_back();
        const Handle h = item.twin.at(item.prefab->renderers[i]);
        if (!scene.alive(h)) continue;
        const Drawing& d = *scene.at(h).drawing;
        part.visible = d.enabled;
        for (Handle up = h; up && up != item.root; up = scene.at(up).parent) part.visible = part.visible && scene.at(up).active;
        part.pose = place(h);
        part.scale = scene.world_scale(h);
        part.mesh = d.mesh, part.material = d.material, part.blend = d.blend, part.text = d.text;
        // What is further than 3 m from its place is not looked for.
        const Pose home = relative(scene.world(item.prefab->root), scene.world(item.prefab->renderers[i]));
        if (distance(part.pose.p, home.p) > 3) part.visible = false;
    }
    for (const Instance::Loose& r : item.rounds)
        if (r.type != kNoItem && scene.alive(r.under))
            if (const Pose at = place(r.under) * r.at; length(at.p) <= 3) seen.rounds.push_back({r.type, r.fired, at});
    for (size_t s = 0; s < item.magazines.size(); s++) {
        const Instance::Magazine& m = item.magazines[s];
        const Handle h = item.twin.at(item.prefab->stacks[s]);
        if (!scene.alive(h) || length(place(h).p) > 3) continue;
        const bool closed = m.locked_in_gun && !item.prefab->findings.see_through;
        for (int i = 0; i < int(m.shells.size()) && (!closed || i < 2); i++)
            seen.rounds.push_back({m.shells[size_t(i)].type, m.shells[size_t(i)].fired,
                                   i == 0 && m.top_moves ? m.top : place(h) * seat_pose(*item.prefab, i, int(m.shells.size()))});
    }
    return seen;
}

/// The canvas of a ghost, as a list.
class FakeCanvas final : public Canvas {
public:
    struct PartObject {
        int made = 0;
        SeenPart look;
    };
    struct RoundObject {
        const Template* model = nullptr;
        bool fired = false, visible = false;
        Pose pose;
    };

    void begin(const Template& t) {
        template_ = &t;
        parts.resize(t.parts.size());
    }
    void make(int i) override {
        PartObject& o = parts.at(size_t(i));
        o.made++;
        made_now++;
        const Part& p = template_->parts[size_t(i)];
        o.look = {false, p.rest, p.rest_scale, p.mesh == kUnknown ? 0 : template_->meshes[p.mesh], p.material == kUnknown ? 0 : template_->materials[p.material], p.blend, ""};
    }
    void show_part(int i, bool on) override { made(i).visible = on, calls++; }
    void put_part(int i, const Pose& at, Vec3 size) override { made(i).pose = at, made(i).scale = size, calls++; }
    void set_mesh(int i, u16 c) override { made(i).mesh = template_->meshes.at(c), calls++; }
    void set_material(int i, u16 c) override { made(i).material = template_->materials.at(c), calls++; }
    void set_blend(int i, float w) override { made(i).blend = w, calls++; }
    void set_text(int i, const std::string& text) override { made(i).text = text, calls++; }

    void make_round(int spot, const Template& round, bool fired) override {
        if (rounds.size() <= size_t(spot)) rounds.resize(size_t(spot) + 1);
        rounds[size_t(spot)].model = &round;
        rounds[size_t(spot)].fired = fired;
        made_now++;
    }
    void show_round(int spot, bool on) override {
        REQUIRE(rounds.at(size_t(spot)).model);
        rounds[size_t(spot)].visible = on, calls++;
    }
    void put_round(int spot, const Pose& at) override { rounds.at(size_t(spot)).pose = at, calls++; }

    void set_sight(const Sight& s) override { sight = s; }
    void set_flag(const std::string& f) override { flag = f; }
    void set_decal(const Decal& d) override { decal = d; }
    void set_activated(bool on) override {
        CHECK_MSG(on != activated, "told again that it is %s", on ? "on" : "off");
        activated = on;
    }
    void set_beam(const Beam* b) override {
        beam_on = b != nullptr;
        if (b) beam = *b;
    }
    float reach(const Pose& from, float) override {
        asked_from = from;
        return wall;
    }
    void show(bool on) override { shown = on; }
    void place(const Pose& world, float s) override { pose = world, scale = s; }

    std::vector<PartObject> parts;
    std::vector<RoundObject> rounds;
    std::optional<Sight> sight;
    std::optional<Decal> decal;
    std::string flag;
    bool activated = false;
    bool beam_on = false, shown = false;
    Beam beam;
    Pose asked_from, pose;
    float wall = -1, scale = 0;
    int made_now = 0, calls = 0;  // since the test set them to 0

private:
    SeenPart& made(int i) {
        REQUIRE_MSG(parts.at(size_t(i)).made == 1, "part %d was made %d times", i, parts.at(size_t(i)).made);
        return parts[size_t(i)].look;
    }
    const Template* template_ = nullptr;
};

/// Loads prefabs from a list, as slowly and as badly as a test wants it, and watches how it is used.
class FakeSource final : public PrefabSource {
public:
    struct Shelf {
        const Prefab* prefab = nullptr;
        std::function<bool()> is_here = [] { return true; };  // asked at every poll
        bool broken = false;                                  // loading fails
    };
    explicit FakeSource(Scene& scene) : scene_(scene) {}

    Ticket begin(content::Index item, content::Role role) override {
        if (role != content::Role::Main || !shelves.contains(item)) return 0;
        for (auto& [ticket, load] : loads) CHECK_MSG(load.item != item || load.gone, "item %d is loaded twice", item);
        loads[++last_] = {item};
        return last_;
    }
    Progress poll(Ticket t, bool insist) override {
        Load& l = loads.at(t);
        REQUIRE(!l.gone);
        if (!shelves.at(l.item).is_here() && !insist) return Progress::Loading;
        if (shelves.at(l.item).broken) {
            l.gone = true;
            return Progress::Failed;
        }
        l.ready = true;
        return Progress::Ready;
    }
    std::unique_ptr<Template> describe(Ticket t) override {
        REQUIRE(loads.at(t).ready && !loads.at(t).gone);
        const Prefab& p = *shelves.at(loads.at(t).item).prefab;
        return std::make_unique<Template>(ghost::describe(scene_, p.root, p.findings));
    }
    void release(Ticket t) override {
        Load& l = loads.at(t);
        CHECK_MSG(l.ready, "a prefab that was not loaded is given back");
        CHECK_MSG(!l.gone, "a prefab is given back twice");
        l.gone = true;
        released++;
    }
    int in_memory() const {
        int n = 0;
        for (auto& [ticket, load] : loads) n += !load.gone;
        return n;
    }

    struct Load {
        content::Index item = 0;
        bool ready = false, gone = false;
    };
    std::map<Ticket, Load> loads;
    std::map<content::Index, Shelf> shelves;
    int released = 0;

private:
    Scene& scene_;
    Ticket last_ = 0;
};

/// What one sees of a ghost that is drawn on this canvas.
inline Seen look_at(const FakeCanvas& canvas, size_t renderers, const std::map<const Template*, Item>& types) {
    Seen seen;
    for (size_t i = 0; i < renderers; i++) seen.parts.push_back(canvas.parts.at(i).made ? canvas.parts[i].look : SeenPart{});
    for (const FakeCanvas::RoundObject& r : canvas.rounds)
        if (r.visible) seen.rounds.push_back({types.at(r.model), r.fired, r.pose});
    return seen;
}

struct Allowed {
    float metres = 0.00013f, degrees = 0.11f;
    float swinging_metres = 0.0006f, swinging_degrees = 0.55f;
    float round_metres = 0.0007f, round_degrees = 0.25f;  // the magazine may be 0.1 degrees off, its last round is 0.3 m away
    float ratio = 0.0026f, blend = 1.1f;
};

/// Differences between the item and its ghost, as text; empty when they look the same.
inline std::string compare(const Seen& real, const Seen& ghost, const Template& t, const Allowed& allowed = {}) {
    std::string out;
    const auto say = [&](const std::string& s) { out += out.size() < 600 ? s + "; " : ""; };
    for (size_t i = 0; i < real.parts.size(); i++) {
        const Part& part = t.parts[i];
        const SeenPart &a = real.parts[i], &b = ghost.parts[i];
        if (part.kind == PartKind::Never) {
            if (b.visible) say(testing::format("part %d is private and is shown", int(i)));
            continue;
        }
        if (a.visible != b.visible) say(testing::format("part %d is %s", int(i), a.visible ? "missing" : "too much"));
        if (!a.visible || !b.visible) continue;
        const float mm = distance(a.pose.p, b.pose.p), deg = degrees(a.pose.q, b.pose.q);
        if (mm > (part.dangling ? allowed.swinging_metres : allowed.metres)) say(testing::format("part %d is %.2f mm off", int(i), mm * 1000));
        if (deg > (part.dangling ? allowed.swinging_degrees : allowed.degrees)) say(testing::format("part %d is %.2f degrees off", int(i), deg));
        for (float Vec3::*axis : {&Vec3::x, &Vec3::y, &Vec3::z})
            if (std::fabs(a.scale.*axis - b.scale.*axis) > allowed.ratio * std::fabs(part.rest_scale.*axis)) say(testing::format("part %d has another size: %g, %g", int(i), a.scale.*axis, b.scale.*axis));
        if (part.kind == PartKind::Text) {
            if (a.text != b.text) say(testing::format("part %d says '%s', not '%s'", int(i), b.text.c_str(), a.text.c_str()));
            continue;
        }
        if (a.mesh != b.mesh) say(testing::format("part %d has mesh %d, not %d", int(i), int(b.mesh), int(a.mesh)));
        if (a.material != b.material && !part.own_material) say(testing::format("part %d has material %d, not %d", int(i), int(b.material), int(a.material)));
        if (part.kind == PartKind::Skinned && std::fabs(a.blend - b.blend) > allowed.blend) say(testing::format("part %d has blend %g, not %g", int(i), b.blend, a.blend));
    }
    std::vector<SeenRound> left = ghost.rounds;
    for (const SeenRound& r : real.rounds) {
        const auto same = [&](const SeenRound& g) {
            return g.type == r.type && g.fired == r.fired && distance(g.pose.p, r.pose.p) <= allowed.round_metres && degrees(g.pose.q, r.pose.q) <= allowed.round_degrees;
        };
        const auto at = std::find_if(left.begin(), left.end(), same);
        if (at != left.end()) {
            left.erase(at);
            continue;
        }
        float mm = 1e6f, deg = 0;
        for (const SeenRound& g : left)
            if (g.type == r.type && g.fired == r.fired && distance(g.pose.p, r.pose.p) * 1000 < mm) mm = distance(g.pose.p, r.pose.p) * 1000, deg = degrees(g.pose.q, r.pose.q);
        say(testing::format("a round of type %d%s is missing, the next one is %.2f mm and %.2f degrees off", r.type, r.fired ? " (fired)" : "", mm, deg));
    }
    if (!left.empty()) say(testing::format("%d rounds too many", int(left.size())));
    return out;
}

}  // namespace coop::ghost::test
