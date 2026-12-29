// The twins behind the glass, against a scene that is made up: things of many parts that move, are switched on and off, joined and taken apart. The
// scene has rules of its own: nothing is asked of what is closed, nothing is shown that nobody has made, and everything goes.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <new>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "game/mirror/twins.hpp"
#include "testing.hpp"

namespace {
bool g_counts = false;
long long g_allocations = 0;
}  // namespace

// The address sanitizer has its own.
#if !defined(__SANITIZE_ADDRESS__)
void* operator new(std::size_t size) {
    void* p = std::malloc(size ? size : 1);
    if (!p) throw std::bad_alloc();
    g_allocations += g_counts;
    return p;
}
void operator delete(void* p) noexcept { std::free(p); }
void* operator new[](std::size_t size) { return operator new(size); }
void operator delete[](void* p) noexcept { operator delete(p); }
void operator delete(void* p, std::size_t) noexcept { operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { operator delete(p); }
#endif

namespace coop::mirror {

namespace {

constexpr double kFrame = 1.0 / 72;

/// What the made-up scene takes for itself is not counted.
struct Mine {
    bool was = std::exchange(g_counts, false);
    ~Mine() { g_counts = was; }
};

using Dice = std::mt19937;
float roll(Dice& d, float from, float to) { return std::uniform_real_distribution<float>(from, to)(d); }
Vec3 anywhere(Dice& d, float by) { return {roll(d, -by, by), roll(d, -by, by), roll(d, -by, by)}; }
Quat any_turn(Dice& d) { return normalized(Quat{roll(d, -1, 1), roll(d, -1, 1), roll(d, -1, 1), roll(d, -1, 1)}); }

/// Something that is drawn of a real thing.
struct Mesh {
    int name;            // of itself, for good
    Pose beside;         // the object of the thing
    Vec3 scale{1, 1, 1};
    Vec3 middle;
    float radius = 0.1f;
    bool drawn = true, possible = true;
    u64 mesh = 1, paint = 1;
};
struct Real {
    u64 key;
    Pose at;
    bool lives = true;
    std::vector<Mesh> parts;
};

class MadeUpScene final : public Scene {
public:
    struct Twin {
        int name;
        bool shown = false;
        Pose beside;
        Vec3 scale;
        u64 mesh = 0, paint = 0;
    };
    struct Thing {
        Real* real = nullptr;
        bool shown = false;
        Pose at;
        float scale = 1;
        std::vector<int> order;  // names of its parts, as they were numbered last
        std::map<int, Twin> twins;
    };
    std::map<u64, Real*> reals;
    std::vector<std::unique_ptr<Thing>> things;
    std::map<std::string, int> calls;
    int made = 0;

    Thing& open_one(int n) {
        if (n < 0 || size_t(n) >= things.size() || !things[size_t(n)]) {
            CHECK_MSG(false, "thing %d is asked although it is closed", n);
            throw testing::Stop();
        }
        return *things[size_t(n)];
    }
    Mesh* mesh(int thing, int part) {
        Thing& t = open_one(thing);
        REQUIRE(part >= 0 && size_t(part) < t.order.size());
        for (Mesh& m : t.real->parts)
            if (m.name == t.order[size_t(part)]) return &m;
        return nullptr;
    }
    Twin& twin(int thing, int part) {
        Thing& t = open_one(thing);
        const auto it = t.twins.find(t.order.at(size_t(part)));
        REQUIRE_MSG(it != t.twins.end(), "part %d of thing %d has no twin", part, thing);
        return it->second;
    }

    int open(u64 key) override {
        calls["open"]++;
        for (const auto& t : things) CHECK_MSG(!t || t->real->key != key, "%d is there twice", int(key));
        auto t = std::make_unique<Thing>();
        t->real = reals.at(key);
        for (size_t i = 0; i < things.size(); i++)
            if (!things[i]) return things[i] = std::move(t), int(i);
        things.push_back(std::move(t));
        return int(things.size()) - 1;
    }
    void close(int thing) override {
        calls["close"]++;
        open_one(thing);
        things[size_t(thing)].reset();
    }
    bool alive(int thing) override { return calls["alive"]++, open_one(thing).real->lives; }
    Pose pose(int thing) override { return calls["pose"]++, open_one(thing).real->at; }
    bool search(int thing, std::vector<Found>& out) override {
        const Mine mine;
        calls["search"]++;
        Thing& t = open_one(thing);
        std::vector<int> now;
        for (const Mesh& m : t.real->parts) now.push_back(m.name);
        if (now == t.order) return false;
        for (const Mesh& m : t.real->parts) {
            Found f{-1, m.middle, m.radius};
            for (size_t i = 0; i < t.order.size(); i++)
                if (t.order[i] == m.name) f.was = int(i);
            out.push_back(f);
        }
        std::erase_if(t.twins, [&](const auto& one) { return std::find(now.begin(), now.end(), one.first) == now.end(); });
        t.order = now;
        return true;
    }
    void read(int thing, int part, Look& out) override {
        calls["read"]++;
        const Mesh* m = mesh(thing, part);
        out.drawn = m && m->drawn;
        if (!out.drawn) return;
        const Pose at = open_one(thing).real->at;
        out.at = at * m->beside, out.scale = m->scale, out.mesh = m->mesh, out.paint = m->paint;
    }
    void place(int thing, const Pose& at, float scale) override {
        calls["place"]++;
        Thing& t = open_one(thing);
        t.at = at, t.scale = scale;
    }
    void show(int thing, bool on) override {
        calls["show"]++;
        CHECK_MSG(open_one(thing).shown != on, "said twice");
        open_one(thing).shown = on;
    }
    bool make(int thing, int part) override {
        calls["make"]++;
        const Mesh* m = mesh(thing, part);
        if (!m || !m->possible) return false;
        Thing& t = open_one(thing);
        CHECK_MSG(!t.twins.contains(m->name), "a part has two twins");
        t.twins[m->name] = {m->name};
        made++;
        return true;
    }
    void dress(int thing, int part) override {
        calls["dress"]++;
        Twin& t = twin(thing, part);
        if (const Mesh* m = mesh(thing, part)) t.mesh = m->mesh, t.paint = m->paint;
    }
    void put(int thing, int part, const Pose& beside, Vec3 scale) override {
        calls["put"]++;
        Twin& t = twin(thing, part);
        t.beside = beside, t.scale = scale;
    }
    void show(int thing, int part, bool on) override {
        calls["show"]++;
        CHECK_MSG(twin(thing, part).shown != on, "said twice");
        twin(thing, part).shown = on;
    }

    int open_things() const {
        return int(std::count_if(things.begin(), things.end(), [](const auto& t) { return t != nullptr; }));
    }
};

/// My player before the glass, with whatever is to be seen of him.
struct Room {
    MadeUpScene scene;
    Tuning tuning;
    Twins twins;
    Pose glass{{3, 0.2f, -7}, axis_angle({0, 1, 0}, 2.1f)};
    Vec3 eyes;
    double now = 50;
    int names = 0;
    u64 keys = 100;
    std::vector<std::unique_ptr<Real>> reals;
    struct Shown {
        Real* real;
        Pose at;
        float scale = 1;
        bool moves = true;
        u32 made_of = 0;
        bool as_it_is = true;  // at its own pose
    };
    std::vector<Shown> shown;
    Dice dice{7};

    explicit Room(const Tuning& t = {}) : tuning(t), twins(scene, t) { eyes = glass.point({0.1f, 1.5f, 1.5f}); }

    /// `z`: so far before the glass.
    Real& thing(int parts, float z = 1.4f, float size = 0.1f) {
        reals.push_back(std::make_unique<Real>());
        Real& r = *reals.back();
        r.key = keys++;
        r.at = {glass.point({roll(dice, -0.5f, 0.5f), 1.2f, z}), any_turn(dice)};
        for (int i = 0; i < parts; i++) r.parts.push_back(part(size));
        scene.reals[r.key] = &r;
        return r;
    }
    Mesh part(float size = 0.1f) {
        Mesh m{names++};
        m.beside = {anywhere(dice, 0.2f), any_turn(dice)};
        m.scale = {roll(dice, 0.5f, 1.5f), roll(dice, 0.5f, 1.5f), roll(dice, 0.5f, 1.5f)};
        m.middle = anywhere(dice, 0.02f);
        m.radius = size * roll(dice, 0.5f, 1.5f);
        m.mesh = u64(names) * 3, m.paint = u64(names) * 5;
        return m;
    }
    Shown& show(Real& r, bool moves = true) {
        shown.push_back({&r, r.at, 1, moves});
        return shown.back();
    }
    void hide(const Real& r) {
        std::erase_if(shown, [&](const Shown& s) { return s.real == &r; });
    }

    void frame() {
        now += kFrame;
        g_counts = true;
        twins.begin(glass, eyes, now);
        for (const Shown& s : shown)
            if (s.real->lives) twins.seen(s.real->key, s.as_it_is ? s.real->at : s.at, s.scale, s.moves, s.made_of);
        twins.end();
        g_counts = false;
    }
    void frames(int n) {
        while (n-- > 0) frame();
    }

    MadeUpScene::Thing* behind(const Real& r) {
        for (const auto& t : scene.things)
            if (t && t->real == &r) return t.get();
        return nullptr;
    }

    /// Everything that is drawn has its twin, exactly where the glass has it, and nothing else is there. `unless`: what may be missing.
    void check(const char* when) {
        int missing = 0, wrong = 0, more = 0;
        float farthest = 0;
        for (const Shown& s : shown) {
            const MadeUpScene::Thing* t = behind(*s.real);
            for (const Mesh& m : s.real->parts) {
                const Pose at = s.as_it_is ? s.real->at : s.at;
                // A point of the real one, in the world and in the glass.
                const auto real = [&](Vec3 p) { return at.point(m.beside.point(coop::scale(p, m.scale)) * s.scale); };
                const Vec3 middle = relative(glass, {real(m.middle), {}}).p;
                const bool wanted = m.drawn && m.possible && middle.z > 0;
                const auto it = t ? t->twins.find(m.name) : std::map<int, MadeUpScene::Twin>::const_iterator{};
                const bool there = t && t->shown && it != t->twins.end() && it->second.shown;
                if (wanted != there) {
                    (wanted ? missing : more)++;
                    continue;
                }
                if (!there) continue;
                const MadeUpScene::Twin& twin = it->second;
                for (const Vec3 p : {m.middle, Vec3{0.1f, 0, 0}, Vec3{0, 0.1f, 0}, Vec3{0, 0, 0.1f}}) {
                    // What the engine makes of the chain: the object at the glass with the scale (1, 1, -1), the thing, the part.
                    Vec3 in = t->at.point(twin.beside.point(coop::scale(p, twin.scale)) * t->scale);
                    in.z = -in.z;
                    Vec3 mirrored = relative(glass, {real(p), {}}).p;
                    mirrored.z = -mirrored.z;
                    farthest = std::max(farthest, distance(in, mirrored));
                    wrong += distance(in, mirrored) > 1e-3f;
                }
                wrong += twin.mesh != m.mesh || twin.paint != m.paint;
            }
        }
        for (const auto& t : scene.things)
            if (t && t->shown && std::none_of(shown.begin(), shown.end(), [&](const Shown& s) { return s.real == t->real; })) more++;
        CHECK_MSG(missing == 0 && wrong == 0 && more == 0, "%s: %d are missing, %d are wrong (by up to %.4f m), %d are too many", when, missing, wrong, double(farthest), more);
    }
};

}  // namespace

TEST(Twins_AreTheExactReflection) {
    for (int seed = 0; seed < 40; seed++) {
        Room r;
        r.dice.seed(unsigned(seed));
        r.glass = {anywhere(r.dice, 30), any_turn(r.dice)};
        r.eyes = r.glass.point({0, 1.5f, 1.5f});
        for (int i = 0; i < 4; i++) r.show(r.thing(8));
        // One that hangs somewhere else than where it stands, and smaller.
        Room::Shown& hangs = r.show(r.thing(10), false);
        hangs.as_it_is = false;
        hangs.at = {r.glass.point({0.3f, 1, 1}), any_turn(r.dice)};
        hangs.scale = 0.6f;
        r.frames(8);
        r.check("at rest");
    }
}

TEST(Twins_FollowInTheSameFrame) {
    Room r;
    Real& gun = r.thing(20);
    r.show(gun);
    r.frames(5);
    r.check("at rest");
    for (int i = 0; i < 300; i++) {
        gun.at.p += anywhere(r.dice, 0.02f);
        gun.at.q = normalized(gun.at.q * axis_angle(normalized(anywhere(r.dice, 1)), 0.05f));
        Mesh& slide = gun.parts[size_t(i) % gun.parts.size()];
        slide.beside.p += anywhere(r.dice, 0.01f);
        if (i % 3 == 0) slide.drawn = !slide.drawn;
        if (i % 5 == 0) slide.mesh++;
        if (i % 7 == 0) slide.paint++;
        if (i % 11 == 0) slide.scale = slide.scale * roll(r.dice, 0.9f, 1.1f);
        r.frame();
        r.check("while it is used");
    }
}

/// Somebody steps before the glass with everything full: it comes bit by bit, first what is large for the eye.
TEST(Twins_ComeAFewInAFrameTheLargestFirst) {
    Room r;
    for (int i = 0; i < 10; i++) r.show(r.thing(30, roll(r.dice, 0.5f, 2.5f), roll(r.dice, 0.01f, 0.2f)), i < 2);
    int before = 0, frames = 0;
    for (; r.scene.made < 300 && frames < 60; frames++) {
        r.scene.calls.clear();
        r.frame();
        CHECK_MSG(r.scene.made - before <= r.tuning.made, "%d in one frame", r.scene.made - before);
        CHECK_MSG(r.scene.calls["search"] <= r.tuning.searched + 1, "%d things are looked through in one frame", r.scene.calls["search"]);
        before = r.scene.made;
    }
    CHECK_MSG(r.scene.made == 300 && frames <= 300 / r.tuning.made + 5, "%d after %d frames", r.scene.made, frames);
    r.frame();
    r.check("when all are there");

    // One thing alone, so that all of its parts are known in the first frame.
    Room one;
    Real& large = one.thing(40, 1.5f, 0.05f);
    one.show(large);
    one.frame();
    const auto size = [&](const Mesh& m) {
        const Vec3 middle = relative(one.glass, large.at * Pose{m.beside.point(coop::scale(m.middle, m.scale)), {}}).p;
        const Vec3 eyes = relative(one.glass, {one.eyes, {}}).p;
        return m.radius * std::max({m.scale.x, m.scale.y, m.scale.z}) / distance({middle.x, middle.y, -middle.z}, eyes);
    };
    float smallest_there = 1e9f, largest_missing = 0;
    for (const Mesh& m : large.parts)
        if (one.behind(large)->twins.contains(m.name)) smallest_there = std::min(smallest_there, size(m));
        else largest_missing = std::max(largest_missing, size(m));
    CHECK_MSG(smallest_there >= largest_missing * 0.999f && largest_missing > 0, "%.4f is there and %.4f is not", double(smallest_there), double(largest_missing));
}

/// What he has pushed through the pane would stand before the glass if it were reflected.
TEST(Twins_NothingComesOutOfTheGlass) {
    Room r;
    Real& rifle = r.thing(0);
    for (int i = 0; i < 10; i++) {
        Mesh m = r.part(0.05f);
        m.middle = {0, 0, 0.02f};
        m.scale = {1, 1, 1};
        m.beside = {{0, 0, -0.1f * float(i)}, {}};
        rifle.parts.push_back(m);
    }
    r.show(rifle);
    for (float z = 1.5f; z > -0.5f; z -= 0.01f) {
        rifle.at = {r.glass.point({0, 1.2f, z}), r.glass.q};
        r.frame();
    }
    r.check("behind the pane");
    CHECK(std::none_of(r.behind(rifle)->twins.begin(), r.behind(rifle)->twins.end(), [](const auto& t) { return t.second.shown; }));
    for (float z = -0.5f; z < 0.45f; z += 0.01f) {
        rifle.at = {r.glass.point({0, 1.2f, z}), r.glass.q};
        r.frame();
        r.check("on its way");
    }
}

/// What is dropped or put away leaves the mirror in the same frame; what comes back soon has its twins still.
TEST(Twins_NothingIsLeftOver) {
    Room r;
    Real &gun = r.thing(20), &card = r.thing(1);
    r.show(gun), r.show(card);
    r.frames(6);
    r.hide(gun);
    r.frame();
    r.check("dropped");
    const int made = r.scene.made;
    r.frames(30);
    r.show(gun);
    r.frame();
    r.check("taken up again");
    CHECK_EQ(r.scene.made, made);
    r.hide(gun);
    r.frames(int((r.tuning.kept + 0.1) / kFrame));
    CHECK(!r.behind(gun));
    r.check("gone for good");
    // The game destroys it while it is seen.
    r.show(gun);
    r.frames(5);
    gun.lives = false;
    r.hide(gun);
    r.frame();
    CHECK(!r.behind(gun));
}

TEST(Twins_WhatIsJoinedIsSeenAtOnce) {
    Room r;
    Real &gun = r.thing(10), &belt = r.thing(5);
    Room::Shown& held = r.show(gun);
    held.made_of = 1;
    r.show(belt, false);
    r.frames(30);
    // A magazine goes in, and comes out: it is told.
    std::vector<int> old;
    for (const auto& [name, t] : r.behind(gun)->twins) old.push_back(name);
    const int made = r.scene.made;
    for (int i = 0; i < 6; i++) gun.parts.push_back(r.part());
    r.shown[0].made_of = 2;
    r.frame();
    r.check("joined");
    CHECK_EQ(r.scene.made, made + 6);  // the others kept theirs
    gun.parts.erase(gun.parts.begin() + 3, gun.parts.begin() + 8);
    r.shown[0].made_of = 3;
    r.frame();
    r.check("taken apart");
    CHECK_EQ(r.scene.made, made + 6);
    // Something appears of which nobody says anything.
    gun.parts.push_back(r.part());
    r.frames(int(r.tuning.again / kFrame) + 3);
    r.check("found in the hand");
    belt.parts.push_back(r.part());
    r.frames(int(r.tuning.later / kFrame) + 3);
    r.check("found in a pocket");
}

/// He steps out of the box: all of it is gone at once, and after a while there is nothing that could cost anything.
TEST(Twins_NothingStaysWhenHeGoes) {
    Room r;
    for (int i = 0; i < 12; i++) r.show(r.thing(10), i < 2);
    r.frames(30);
    CHECK(!r.twins.put_away(r.now += kFrame));
    CHECK(std::none_of(r.scene.things.begin(), r.scene.things.end(), [](const auto& t) { return t && t->shown; }));
    // To and fro at the edge.
    const int made = r.scene.made;
    r.frame();
    r.check("back again");
    CHECK_EQ(r.scene.made, made);
    int frames = 0;
    for (bool gone = false; !gone && frames < 1000; frames++) {
        const int before = r.scene.open_things();
        gone = r.twins.put_away(r.now += kFrame);
        CHECK_MSG(before - r.scene.open_things() <= r.tuning.closed, "%d things go in one frame", before - r.scene.open_things());
    }
    CHECK_MSG(frames * kFrame < r.tuning.kept + 0.5, "%d frames", frames);
    CHECK(r.twins.empty() && r.scene.open_things() == 0);
    r.scene.calls.clear();
    CHECK(r.twins.put_away(r.now += kFrame) && r.scene.calls.empty());
    // The scene ends while he stands there.
    r.frames(10);
    r.scene.calls.clear();
    r.twins.forget();
    CHECK(r.scene.calls.empty() && r.twins.empty());
}

TEST(Twins_OnePartThatCannotBeMade) {
    Room r;
    Real& gun = r.thing(10);
    gun.parts[4].possible = false;
    r.show(gun);
    r.frames(20);
    r.check("without it");
    r.scene.calls.clear();
    r.frames(200);
    CHECK_EQ(r.scene.calls["make"], 0);
}

/// What is smaller than two pixels is not drawn, and does not flicker at the limit.
TEST(Twins_WhatIsTooSmallIsLeftOut) {
    Room r;
    Real& far = r.thing(0, 3);
    Mesh screw = r.part();
    screw.beside = {}, screw.scale = {1, 1, 1}, screw.middle = {}, screw.radius = 0.001f;
    Mesh stock = screw;
    stock.name = r.names++, stock.radius = 0.2f;
    far.parts = {screw, stock};
    r.show(far);
    r.frames(5);
    CHECK(r.behind(far)->twins.size() == 1);
    // A text that has not been written yet has no size that anybody could know.
    Mesh text = screw;
    text.name = r.names++, text.radius = 0;
    far.parts.push_back(text);
    r.shown[0].made_of = 5;
    r.frames(3);
    CHECK(r.behind(far)->twins.contains(text.name) && !r.behind(far)->twins.contains(screw.name));
    far.parts.pop_back();
    // At a distance where it is just seen or not.
    far.parts[0].radius = 0.0052f, far.parts.push_back(r.part());  // looked through anew
    r.shown[0].made_of = 9;
    int changes = 0;
    bool was = false;
    for (int i = 0; i < 200; i++) {
        far.at.p = r.glass.point({0, 1.5f, 2.2f + 0.1f * std::sin(float(i))});
        r.frame();
        const auto it = r.behind(far)->twins.find(screw.name);
        const bool is = it != r.behind(far)->twins.end() && it->second.shown;
        changes += is != was;
        was = is;
    }
    CHECK_MSG(changes <= 1, "%d times", changes);
}

/// Everything by chance, with rules that hold in every frame.
TEST(Twins_EveningsByChance) {
    const auto begun = std::chrono::steady_clock::now();
    for (unsigned seed = 0; seed < 60; seed++) {
        // With the sanitizer all of it takes a few hundred times as long.
        if (seed > 2 && std::chrono::steady_clock::now() - begun > std::chrono::seconds(10)) break;
        Room r;
        r.dice.seed(seed);
        const auto chance = [&](int one_in) { return int(r.dice() % unsigned(one_in)) == 0; };
        for (int i = 0; i < 6; i++) r.thing(1 + int(r.dice() % 12));
        for (int f = 0; f < 700; f++) {
            Real& any = *r.reals[r.dice() % r.reals.size()];
            const auto is_shown = [&] { return std::any_of(r.shown.begin(), r.shown.end(), [&](const Room::Shown& s) { return s.real == &any; }); };
            if (any.lives && chance(10)) {
                if (is_shown()) r.hide(any);
                else r.show(any, chance(2));
            }
            for (Room::Shown& s : r.shown)
                if (s.moves) s.real->at.p += anywhere(r.dice, 0.01f);
            if (chance(15) && is_shown()) {
                for (Room::Shown& s : r.shown)
                    if (s.real == &any) {
                        if (chance(2) || any.parts.size() < 2) any.parts.push_back(r.part());
                        else any.parts.erase(any.parts.begin() + std::ptrdiff_t(r.dice() % any.parts.size()));
                        s.made_of++;
                    }
            }
            if (chance(200) && any.lives) any.lives = false, r.hide(any), r.thing(1 + int(r.dice() % 12));
            if (chance(150))
                for (int out = int(r.dice() % 200); out > 0; out--) r.twins.put_away(r.now += kFrame);
            r.frame();
            // Never too many, and what is there is right: only what has not been made yet can be missing.
            for (const auto& t : r.scene.things)
                if (t && t->shown) CHECK(std::any_of(r.shown.begin(), r.shown.end(), [&](const Room::Shown& s) { return s.real == t->real; }));
        }
        r.frames(20);
        r.check("at the end of the evening");
        while (!r.twins.put_away(r.now += kFrame)) {}
        CHECK_EQ(r.scene.open_things(), 0);
    }
}

/// Two rifles in the hands and everything full on each of two players: no memory in a frame, and what hangs there is hardly asked anything.
TEST(Twins_WhatAFrameCosts) {
    Room r;
    std::vector<Real*> held;
    for (int i = 0; i < 4; i++) held.push_back(&r.thing(40)), r.show(*held.back());
    for (int i = 0; i < 60; i++) r.show(r.thing(12), false);
    r.frames(400);
    r.check("all there");
    for (auto& [name, n] : r.scene.calls) n = 0;
    g_allocations = 0;
    constexpr int kFrames = 144;
    for (int i = 0; i < kFrames; i++) {
        for (Room::Shown& s : r.shown) s.real->at.p += Vec3{0.001f, 0, 0};
        r.frame();
    }
    int all = 0;
    for (const auto& [name, n] : r.scene.calls) printf("    %-7s %6.1f in a frame\n", name.c_str(), double(n) / kFrames), all += n;
    CHECK_MSG(g_allocations == 0, "%lld times memory in %d frames", g_allocations, kFrames);
    CHECK_MSG(r.scene.calls["read"] <= (4 * 40 + 12) * kFrames, "%d reads", r.scene.calls["read"]);
    CHECK_MSG(r.scene.calls["search"] <= kFrames, "%d searches", r.scene.calls["search"]);
    CHECK_EQ(r.scene.calls["put"], 0);  // nothing in them moves
    CHECK_EQ(r.scene.calls["make"], 0);
}

}  // namespace coop::mirror
