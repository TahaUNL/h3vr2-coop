// Reading a live item, and the cases that a gun throws out.
#include <cmath>
#include <limits>

#include "game/ghost/cases.hpp"
#include "pistol.hpp"

using namespace coop;
using namespace coop::ghost;
using namespace coop::ghost::test;

namespace {

struct Live {
    Pistol p;
    Instance item = instantiate(p.scene, p.prefab);
    FakeItem source{p.scene, p.model, item};
    Capture capture{p.model};

    Thing& at(Handle prefab_part) { return p.scene.at(item.twin.at(prefab_part)); }
    const GhostState& read() { return capture.read(source); }
};

TEST(Capture_AnUntouchedItemIsAtRest) {
    Live l;
    l.at(l.p.prefab.root).local = {{120, 3, -80}, axis_angle({0, 1, 0}, 2)};
    const GhostState& s = l.read();
    for (size_t i = 0; i < s.parts.size(); i++) CHECK_MSG(s.parts[i] == rest_of(l.p.model.parts[i]), "part %d", int(i));
    CHECK(s.look.labels.size() == 1 && s.look.labels[0].text == "15");
    // Whether the item itself is switched on is not a matter of its look: in a pocket it is not.
    l.at(l.p.prefab.root).active = false;
    CHECK(l.read().parts[Pistol::kSlide].visible);
}

TEST(Capture_ClosedMagazinesShowTheNextRounds) {
    Live l;
    Instance::Magazine& m = l.item.magazines[0];
    m.shells.assign(17, {10, false});
    CHECK_EQ(l.read().look.stacks[0].shells.size(), 17u);
    m.locked_in_gun = true;
    CHECK_EQ(l.read().look.stacks[0].shells.size(), 2u);
    CHECK_EQ(l.capture.state().seats[0].poses.size(), 2u);
    m.shells.resize(1);
    CHECK_EQ(l.read().look.stacks[0].shells.size(), 1u);

    Template window = l.p.model;
    window.see_through = true;
    Capture capture(window);
    m.shells.assign(17, {10, false});
    CHECK_EQ(capture.read(l.source).look.stacks[0].shells.size(), 17u);
}

TEST(Capture_SeatsAreReadOnlyWhenTheContentChanges) {
    Live l;
    l.item.magazines[0].shells.assign(17, {10, false});
    for (int i = 0; i < 50; i++) l.read();
    CHECK_EQ(l.source.seat_reads, 1);
    l.item.magazines[0].shells.erase(l.item.magazines[0].shells.begin());
    l.read();
    CHECK_EQ(l.source.seat_reads, 2);
}

TEST(Capture_ARoundOnItsWayIsARoundThatMoves) {
    Live l;
    Instance::Magazine& m = l.item.magazines[0];
    m.shells.assign(5, {10, false});
    m.top_moves = true;
    m.top = {{0, 0.1f, 0}, {}};
    const GhostState& s = l.read();
    CHECK(s.look.stacks[0].top_moves && s.look.stacks[0].shells.size() == 5);
    CHECK(s.rounds[size_t(kMostRounds) - 1].type == 10 && s.rounds[size_t(kMostRounds) - 1].pose.p.y == 0.1f);
    m.top_moves = false;
    CHECK(l.read().rounds[size_t(kMostRounds) - 1].type == kNoItem);
}

TEST(Capture_KeepsTheLastValueWhenThereIsNoNumber) {
    Live l;
    l.at(l.p.slide).local.p.z -= 0.03f;
    l.item.rounds[0] = {10, false, l.item.root, {{0, 0.1f, 0}, {}}};
    l.item.look.sight = Sight{1, 1, 1, {1, 2, 3, 4}, {}};
    const GhostState before = l.read();
    const float bad = std::numeric_limits<float>::quiet_NaN();
    l.at(l.p.slide).local.p.x = bad;
    l.item.rounds[0].at.p.y = bad;
    l.item.look.sight->edge.w = bad;
    const GhostState& after = l.read();
    CHECK(after == before);
    CHECK(l.capture.not_finite >= 4);  // slide, extractor, round, sight
}

TEST(Capture_UnknownMeshesAreCountedAndLeftOut) {
    Live l;
    l.at(l.p.frame).drawing->mesh = 20;
    l.read();
    l.at(l.p.frame).drawing->mesh = 12345;
    l.at(l.p.slide).drawing->material = 0;
    const GhostState& s = l.read();
    CHECK_EQ(s.parts[Pistol::kFrame].mesh, number_of(l.p.model.meshes, 20));
    CHECK_EQ(l.capture.unknown_looks, 2);
    CHECK_MSG(s.parts[Pistol::kLens].visible, "a material of its own is none of ours");
}

/// Far from the origin world coordinates are rough. The barrel of a gun that is closed lies beside it below one object;
/// compared there it does not tremble.
TEST(Capture_LoosePartsDoNotTremble) {
    Live l;
    Scene& scene = l.p.scene;
    const Handle compound = scene.add(0, "Affixment Root", {{4000, 10, -3000}, {}});
    scene.move_to(l.item.root, compound);
    scene.at(l.item.root).local = {{0.1f, 0, 0}, axis_angle({1, 0, 0}, 0.3f)};
    const Handle slide = l.item.twin.at(l.p.slide);
    scene.move_to(slide, compound);
    scene.at(slide).local = scene.at(l.item.root).local * scene.at(l.p.slide).local;
    NotePad pad;
    FieldWriter writer(l.p.model);
    Random random(4);
    for (int i = 0; i < 300; i++) {
        scene.at(compound).local = {{4000 + random.real(-1, 1), 10, -3000 + random.real(-1, 1)}, random.rotation()};
        writer.write(l.read(), i * rep::kNetworkTick, pad);
    }
    CHECK(l.capture.state().parts[Pistol::kSlide].visible);
    CHECK_MSG(pad.count(kPart + Pistol::kSlide) <= 1, "it was sent %d times", pad.count(kPart + Pistol::kSlide));
}

// ---- cases

struct Gun {
    CaseWatch watch;
    std::array<RoundState, size_t(kMostRounds)> rounds;
    std::vector<SpentCase> thrown;
    double now = 0;
    static constexpr int kChamber = 0, kBolt = 1;

    void put(int place, bool fired, Item type = 10) { rounds[size_t(place)] = {type, fired, {{float(place), 0, 0}, {}}}; }
    void take(int place) { rounds[size_t(place)] = {}; }
    void frames(int count) {
        for (int i = 0; i < count; i++) watch.look(now += 1.0 / 72, rounds, thrown);
    }
};

TEST(Cases_LeaveOnce) {
    Gun g;
    g.put(Gun::kChamber, false);
    g.frames(5);
    g.put(Gun::kChamber, true);  // the shot
    g.frames(2);
    CHECK(g.thrown.empty());
    g.take(Gun::kChamber);
    g.put(Gun::kBolt, true);
    g.frames(5);
    CHECK_MSG(g.thrown.empty(), "it is on the bolt");
    g.put(Gun::kBolt, false);  // the next round
    g.frames(5);
    REQUIRE(g.thrown.size() == 1);
    CHECK(g.thrown[0].type == 10 && g.thrown[0].place == Gun::kBolt && g.thrown[0].pose.p.x == Gun::kBolt);
    g.frames(50);
    CHECK_EQ(g.thrown.size(), 1u);
}

TEST(Cases_NewsAboutTheTwoPlacesCanComeApart) {
    for (int bolt_first = 0; bolt_first < 2; bolt_first++) {
        Gun g;
        g.put(Gun::kChamber, true);
        g.frames(5);
        if (bolt_first) g.put(Gun::kBolt, true);
        else g.take(Gun::kChamber);
        g.frames(2);
        if (bolt_first) g.take(Gun::kChamber);
        else g.put(Gun::kBolt, true);
        g.frames(10);
        CHECK(g.thrown.empty());
        g.take(Gun::kBolt);
        g.frames(10);
        CHECK_EQ(g.thrown.size(), 1u);
    }
}

TEST(Cases_LiveRoundsAndNewPicturesAreNone) {
    Gun g;
    g.put(Gun::kChamber, false);
    g.put(Gun::kBolt, true);
    g.frames(3);
    g.take(Gun::kChamber);
    g.frames(10);
    CHECK(g.thrown.empty());
    g.watch.forget();
    g.take(Gun::kBolt);
    g.frames(10);
    CHECK(g.thrown.empty());
}

/// The owner looks at his gun in every second frame, and on full automatic it fires, throws the case out and loads anew within one. The
/// others hear of each case all the same, once.
TEST(Cases_ThatLeaveBetweenTwoLooks) {
    Pistol p;
    Instance item = instantiate(p.scene, p.prefab);
    FakeItem source{p.scene, p.model, item};
    constexpr int kChamber = 0, kBolt = 1;
    const auto put = [&](int place, Item type, bool fired) { item.rounds[size_t(place)] = {type, fired, item.root, {{0.01f * float(place), 0, 0}, {}}}; };
    const RoundState spent{10, true, {{0, 0.02f, 0}, {}}};
    struct Shooting {
        const char* what;
        int looks_between;    // from one shot to the next
        int at_once;          // cases in one frame: two bolts, or a very quick gun
        bool lingers;         // the spent round is seen on the bolt before it goes: a shot by hand
        bool in_chamber;      // and in the chamber before that
    };
    for (const Shooting& s : {Shooting{"full automatic", 3, 1, false, false}, {"one with every look", 1, 1, false, false}, {"two at once", 5, 2, false, false}, {"faster than anybody looks", 1, 6, false, false}, {"one by one", 6, 1, true, false},
                              {"one by one, first in the chamber", 6, 1, true, true}, {"seen in the chamber only", 6, 1, false, true}}) {
        Capture capture(p.model);
        CaseWatch watch;
        std::vector<SpentCase> thrown;
        double now = 0;
        put(kChamber, 10, false), item.rounds[kBolt] = {};
        const auto looks = [&](int n) {
            for (int i = 0; i < n; i++) watch.look(now += rep::kNetworkTick, capture.read(source).rounds, thrown);
        };
        looks(3);
        constexpr int kShots = 12;
        for (int shot = 0; shot < kShots; shot++) {
            if (s.in_chamber) put(kChamber, 10, true), looks(1), item.rounds[kChamber] = {};
            if (s.lingers) put(kBolt, 10, true), looks(1);
            for (int i = 0; i < s.at_once; i++) capture.throws_out(kBolt, spent);
            item.rounds[kBolt] = {};
            put(kChamber, 10, false);
            looks(s.looks_between);
        }
        looks(20);
        CHECK_MSG(thrown.size() == size_t(kShots * s.at_once), "%s: %zu cases of %d", s.what, thrown.size(), kShots * s.at_once);
        for (const SpentCase& c : thrown) CHECK(c.type == 10);
        // Afterwards the gun looks as it is.
        CHECK(capture.state().rounds[kBolt].type == kNoItem && !capture.state().rounds[kChamber].fired);
    }
}

/// The network of a friend is gone while he fires, and comes back. Nothing is heard of him for a second and a half, and then the count says how many it were.
TEST(Cases_AfterASilence) {
    for (const auto& [per_second, silence] : {std::pair{15.0, 1.5}, {15.0, 0.4}, {20.0, 1.5}}) {
        CaseWatch watch;
        std::vector<SpentCase> thrown;
        std::array<RoundState, size_t(kMostRounds)> rounds{};
        watch.look(0, rounds, thrown);
        int shots = 0;
        for (double now = 0; now < 60; now += silence) {
            for (; shots < now * per_second; shots++) rounds[1].thrown = {thrown_more(rounds[1].thrown.count, 1), 10, {}};
            watch.look(now, rounds, thrown);
        }
        CHECK_MSG(int(thrown.size()) == shots, "%.0f shots a second, silent for %.1f s: %zu cases of %d", per_second, silence, thrown.size(), shots);
    }
}

/// Two barrels at once, and a revolver that is emptied: six cases in one frame.
TEST(Cases_ManyAtOnce) {
    Gun g;
    for (int i = 0; i < 6; i++) g.put(i, true);
    g.frames(3);
    for (int i = 0; i < 6; i++) g.take(i);
    g.frames(5);
    CHECK_EQ(g.thrown.size(), 6u);
}

}  // namespace
