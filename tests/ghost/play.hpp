// Somebody plays with an item, one machine watches, others have a ghost of it.
#pragma once

#include <cmath>
#include <optional>

#include "fake_game.hpp"
#include "game/ghost/writer.hpp"

namespace coop::ghost::test {

inline constexpr Item kThing = 1, kFirstRound = 10;
inline constexpr int kRoundTypes = 3;

/// Does everything to an item that a game could do to it.
class Player {
public:
    Player(Scene& scene, Random& random, Instance& item, const Template& t) : scene_(scene), random_(random), item_(item), template_(t) {
        for (auto& [from, to] : item.twin)
            if (to != item.root) things_.push_back(from);
        std::sort(things_.begin(), things_.end());
        for (Handle h : item.prefab->findings.dangling_below) swinging_.push_back({item.twin.at(h), scene.at(h).local, random.real(0.2f, 1), random.real(3, 12)});
    }

    bool calm = false;

    void step(double now) {
        if (!calm)
            for (int i = 0; i < 2; i++)
                if (random_.chance(0.08)) act(now);
        std::erase_if(motions_, [&](const Motion& m) {
            if (!scene_.alive(m.thing)) return true;
            const float u = clamp01(float((now - m.start) / (m.end - m.start)));
            scene_.at(m.thing).local = u < 1 ? lerp(m.from, m.to, u) : m.to;
            return u >= 1;
        });
        for (const Swing& s : swinging_)
            if (!calm && scene_.alive(s.thing) && scene_.at(s.thing).parent) scene_.at(s.thing).local.q = normalized(s.rest.q * axis_angle({1, 0, 0}, s.size * std::sin(float(now) * s.speed)));
    }

private:
    struct Motion {
        Handle thing;
        Pose from, to;
        double start, end;
    };
    struct Swing {
        Handle thing;
        Pose rest;
        float size, speed;
    };

    void move(double now, Handle h, const Pose& to) {
        std::erase_if(motions_, [&](const Motion& m) { return m.thing == h; });
        motions_.push_back({h, scene_.at(h).local, to, now, now + random_.real(0.01f, 0.4f)});
    }
    Drawing* any_drawing() {
        if (item_.prefab->renderers.empty()) return nullptr;
        const Handle h = item_.twin.at(random_.of(item_.prefab->renderers));
        return scene_.alive(h) ? scene_.at(h).drawing.get() : nullptr;
    }
    Shell shell() { return {Item(kFirstRound + (random_.chance(0.8) ? 0 : random_.below(kRoundTypes))), random_.chance(0.03)}; }

    void act(double now) {
        if (things_.empty()) return;
        const Handle origin = random_.of(things_), h = item_.twin.at(origin);
        const bool alive = scene_.alive(h);
        const Thing& prefab = scene_.at(origin);
        switch (random_.below(16)) {
            case 0:
            case 1:
            case 2:  // a part moves, or goes back
                if (alive && scene_.at(h).parent) {
                    Pose to = prefab.local;
                    if (random_.chance(0.6)) to.p += random_.chance(0.5) ? random_.vec(0.05f) : Vec3{0, 0, random_.real(-0.05f, 0)};
                    if (random_.chance(0.6)) to.q = normalized(to.q * random_.small_rotation(1));
                    if (random_.chance(0.4)) to = prefab.local;
                    move(now, h, to);
                }
                break;
            case 3:
                if (alive) scene_.at(h).active = random_.chance(0.7);
                break;
            case 4:
                if (Drawing* d = any_drawing()) d->enabled = random_.chance(0.8);
                break;
            case 5:
                if (Drawing* d = any_drawing(); d && d->mesh && !template_.meshes.empty()) d->mesh = random_.of(template_.meshes);
                break;
            case 6:
                if (Drawing* d = any_drawing(); d && d->material && !d->own_material && !template_.materials.empty()) d->material = random_.of(template_.materials);
                break;
            case 7:
                if (Drawing* d = any_drawing()) {
                    if (d->kind == PartKind::Text) d->text = std::to_string(random_.below(1000));
                    if (d->kind == PartKind::Skinned) d->blend = random_.real(0, 100);
                }
                break;
            case 8:  // a spring
                if (alive && prefab.children.empty()) scene_.at(h).scale = scale(prefab.scale, random_.chance(0.3) ? Vec3{1, 1, 1} : Vec3{1, 1, random_.real(0.2f, 1.5f)});
                break;
            case 9:  // something comes off, flies away, comes back or is gone
                if (item_.prefab->can_leave.empty()) break;
                {
                    const Handle from = random_.of(item_.prefab->can_leave), part = item_.twin.at(from);
                    if (!scene_.alive(part)) break;
                    const Handle home = item_.twin.at(scene_.at(from).parent);
                    if (scene_.at(part).parent != home) {
                        if (random_.chance(0.2)) scene_.destroy(part);
                        else if (scene_.alive(home)) scene_.move_to(part, home), scene_.at(part).local = scene_.at(from).local;
                    } else {
                        std::erase_if(motions_, [&](const Motion& m) { return m.thing == part; });
                        scene_.move_to(part, 0);
                        const Vec3 where = scene_.world(item_.root).p + (random_.chance(0.8) ? random_.vec(0.8f) : Vec3{9, 0, 0});
                        move(now, part, {where, random_.rotation()});
                    }
                }
                break;
            case 10:
            case 11: {
                Instance::Loose& r = item_.rounds[size_t(random_.below(int(item_.rounds.size())))];
                if (random_.chance(0.3)) r = {};
                else if (r.type == kNoItem) r = {shell().type, false, alive ? h : item_.root, {random_.vec(0.05f), random_.rotation()}};
                else if (random_.chance(0.5)) r.fired = true;
                else r.at = {random_.vec(0.05f), random_.rotation()};
                break;
            }
            case 12:
            case 13:
                if (!item_.magazines.empty()) use_magazine(item_.magazines[size_t(random_.below(int(item_.magazines.size())))]);
                break;
            case 14: {
                LookState& l = item_.look;
                const int what = random_.below(5);
                if (what == 0) l.laser = !l.laser;
                if (what == 1) l.sight = Sight{u8(random_.below(5)), u8(random_.below(5)), 1, {random_.real(-1, 1), 0, 3, 4}, {1, 2, 3, 4}};
                if (what == 2) l.flag = "extref://a/flag" + std::to_string(random_.below(9));
                if (what == 3) l.decal = Decal{Item(random_.below(845)), {1, 1, random_.real(0, 1), 0}};
                if (what == 4) l.activated = !l.activated;
                break;
            }
            case 15:
                move(now, item_.root, {scene_.at(item_.root).local.p + random_.vec(0.3f), random_.rotation()});
                break;
        }
    }

    void use_magazine(Instance::Magazine& m) {
        const int what = random_.below(6);
        if (m.top_moves) m.top_moves = false;
        if (what == 0) {
            m.shells.clear();
            for (int i = random_.from(1, 30); i > 0; i--) m.shells.push_back(shell());
        } else if (what == 1) {
            m.locked_in_gun = !m.locked_in_gun;
        } else if (what == 2 && int(m.shells.size()) < 30) {
            m.shells.insert(m.shells.begin(), shell());
            m.top_moves = random_.chance(0.5);
            m.top = {random_.vec(0.1f), random_.rotation()};
        } else if (!m.shells.empty()) {
            m.shells.erase(m.shells.begin());
        }
    }

    Scene& scene_;
    Random& random_;
    Instance& item_;
    const Template& template_;
    std::vector<Handle> things_;  // of the prefab
    std::vector<Motion> motions_;
    std::vector<Swing> swinging_;
};

/// The owner's side on one machine.
struct Watcher {
    FakeItem item;
    Capture capture;
    FieldWriter writer;
    Watcher(Scene& scene, const Template& t, Instance& instance) : item(scene, t, instance), capture(t), writer(t) {}
};

/// The other side.
struct Viewer {
    FakeCanvas canvas;
    Picture picture;
    std::optional<GhostState> first;  // from the object that stood here

    explicit Viewer(PrefabStore& store) : picture(store, kThing, canvas) { picture.look_from(0); }

    void frame(const rep::Playback& now) {
        if (picture.has_work()) picture.work(now);
        if (canvas.parts.empty() && picture.model()) canvas.begin(*picture.model());
        if (first && picture.model()) picture.fill(*first), first.reset();
        picture.update(now);
        picture.place({}, 1);
        picture.show(true);
    }
};

/// The things of one game: the item, its prefab, rounds, and the prefabs in memory.
struct Props {
    Random random;
    Scene scene;
    Prefab prefab;
    std::vector<Prefab> rounds;
    FakeSource source{scene};
    PrefabStore store{source};
    Template model;
    Instance item;
    Player player;

    Props(u32 seed, int most_parts)
        : random(seed), prefab(make_prefab(scene, random, most_parts)), model(describe(scene, prefab.root, prefab.findings)), item(instantiate(scene, prefab)),
          player(scene, random, item, model) {
        for (int i = 0; i < kRoundTypes; i++) rounds.push_back(make_round_prefab(scene, Asset(2000 + 10 * i)));
        for (int i = 0; i < kRoundTypes; i++) source.shelves[content::Index(kFirstRound + i)].prefab = &rounds[size_t(i)];
        source.shelves[kThing].prefab = &prefab;
        for (auto& [index, shelf] : source.shelves) shelf.is_here = [this] { return random.chance(0.2); };
    }

    /// The ghost looks like the item.
    void check(const Viewer& v, const std::string& when) {
        std::map<const Template*, Item> types;
        std::vector<PrefabRef> refs;
        for (int i = 0; i < kRoundTypes; i++) {
            PrefabRef& ref = refs.emplace_back(store.get(Item(kFirstRound + i)));
            if (ref.ready()) types[ref.describe()] = Item(kFirstRound + i);
        }
        REQUIRE_MSG(v.picture.complete() && v.canvas.shown, "%s: nothing is shown", when.c_str());
        const std::string difference = compare(look_at(scene, item), look_at(v.canvas, prefab.renderers.size(), types), model);
        CHECK_MSG(difference.empty(), "%s: %s", when.c_str(), difference.c_str());
        const LookState &a = item.look, &b = v.picture.state().look;
        CHECK_MSG(a.laser == b.laser && a.activated == b.activated && a.sight == b.sight && a.flag == b.flag && a.decal == b.decal, "%s: another look", when.c_str());
        CHECK_MSG(!a.sight || v.canvas.sight == a.sight, "%s: another sight", when.c_str());
        CHECK(!a.decal || v.canvas.decal == a.decal);
        CHECK(a.flag.empty() || v.canvas.flag == a.flag);
        CHECK_EQ(v.canvas.activated, a.activated);
        CHECK_MSG(v.picture.unreadable() == 0, "%s: %d values could not be read", when.c_str(), v.picture.unreadable());
    }
};

/// --seeds N plays N games, --seed N one of them.
template <class F>
void many_games(int count, F&& play) {
    if (const char* more = testing::option("seeds")) count = std::atoi(more);
    const char* only = testing::option("seed");
    for (int seed = only ? std::atoi(only) : 0; seed < (only ? std::atoi(only) + 1 : count) && testing::failures() == 0; seed++) play(u32(seed));
}

}  // namespace coop::ghost::test
