// What is drawn, when, and in what steps.
#include <cmath>
#include <set>
#include <stdexcept>

#include "pistol.hpp"

using namespace coop;
using namespace coop::ghost;
using namespace coop::ghost::test;

namespace {

constexpr Item kPistol = 1, kRound = 10, kTracer = 11;
constexpr double kFrame = 1.0 / 72;

/// A ghost of the pistol and the owner's fields, without a network.
struct Stage {
    Pistol p;
    Prefab round = make_round_prefab(p.scene, 2000), tracer = make_round_prefab(p.scene, 2010);
    FakeSource source{p.scene};
    const bool filled = fill();
    PrefabStore store{source};
    FakeCanvas canvas;
    Picture picture{store, kPistol, canvas};
    NotePad pad;
    FieldWriter writer{p.model};
    double now = 10;
    float away = 0;

    bool fill() {
        source.shelves[kPistol].prefab = &p.prefab;
        source.shelves[kRound].prefab = &round;
        source.shelves[kTracer].prefab = &tracer;
        return true;
    }
    void frame(int count = 1) {
        for (int i = 0; i < count; i++) {
            now += kFrame;
            store.update(now);
            canvas.made_now = 0;
            picture.look_from(away);
            if (picture.has_work()) picture.work({now, now});
            if (canvas.parts.empty() && picture.model()) canvas.begin(*picture.model());
            // Whoever has the ghost asks nothing more of it before it is complete.
            if (!picture.complete()) continue;
            picture.update({now, now});
            picture.place({}, 1);
            picture.show(true);
        }
    }
    /// The owner sees this now; the fields arrive at once.
    void owner(const GhostState& s) {
        pad.clear_notes();
        writer.write(s, now, pad);
        for (auto& call : pad.stream_calls) picture.take_stream(call.field, call.bytes, call.time);
        for (auto& call : pad.state_calls)
            for (auto& [f, bytes] : call) picture.take_state(f, bytes);
    }
    int rounds() const {
        int n = 0;
        for (auto& r : canvas.rounds) n += r.visible;
        return n;
    }
    const SeenPart& part(int i) const { return canvas.parts[size_t(i)].look; }
};

TEST(Picture_NothingIsShownBeforeItIsKnown) {
    Stage s;
    s.source.shelves[kPistol].is_here = [n = 0]() mutable { return ++n > 5; };
    for (int i = 0; i < 3; i++) {
        s.frame();
        CHECK(!s.picture.ready() && !s.picture.complete() && !s.canvas.shown);
    }
    s.frame(20);
    CHECK(s.picture.ready() && !s.picture.complete() && !s.canvas.shown);
    for (auto& o : s.canvas.parts) CHECK_EQ(o.made, 0);

    GhostState seen = s.p.rest();
    seen.parts[Pistol::kExtractor].visible = false;
    s.owner(seen);
    s.frame(10);
    CHECK(s.picture.complete() && s.canvas.shown && s.picture.shown());
    CHECK(s.part(Pistol::kSlide).visible && s.part(Pistol::kLabel).text == "15");
    // What is not seen is not made.
    for (int part : {Pistol::kExtractor, Pistol::kPin, Pistol::kPocket, Pistol::kLine, Pistol::kDot}) CHECK_MSG(s.canvas.parts[size_t(part)].made == 0, "part %d", part);
    CHECK_EQ(s.canvas.parts[Pistol::kMuzzle].made, 1);
}

TEST(Picture_FirstPictureStaysUntilTheFieldsAreComplete) {
    Stage s;
    s.frame(3);
    REQUIRE(s.picture.model());
    GhostState first = s.p.rest();
    Pistol::slide_back(first, 0.04f);
    first.parts[Pistol::kPin].visible = true;
    s.p.load(first, 7);
    s.picture.fill(first);
    s.frame(20);
    REQUIRE(s.picture.complete());
    CHECK_EQ(s.rounds(), 7);
    CHECK(std::fabs(s.part(Pistol::kSlide).pose.p.z + 0.03f) < 1e-5f);

    // The owner's fields come one after the other.
    GhostState real = s.p.rest();
    s.p.load(real, 9);
    real.parts[Pistol::kFrame].mesh = number_of(s.p.model.meshes, 20);
    s.pad.clear_notes();
    s.writer.write(real, s.now, s.pad);
    s.picture.take_state(kSeats, s.pad.state(kSeats));
    s.picture.take_state(kLook, s.pad.state(kLook));
    for (auto& call : s.pad.stream_calls) {
        s.frame(3);
        CHECK(s.rounds() == 7 && s.part(Pistol::kPin).visible);
        s.picture.take_stream(call.field, call.bytes, call.time);
    }
    s.frame(10);
    CHECK_EQ(s.rounds(), 9);
    CHECK(!s.part(Pistol::kPin).visible && s.part(Pistol::kFrame).mesh == 20);
    CHECK(s.part(Pistol::kSlide).pose.p.z == s.p.model.parts[Pistol::kSlide].rest.p.z);
    // From now on a picture of the past has no effect.
    s.picture.fill(first);
    s.frame(5);
    CHECK_EQ(s.rounds(), 9);
}

/// A ghost is kept while the item lies free for a moment. Nobody updates it then, and the item changes.
TEST(Picture_IsUsedAgain) {
    Stage s;
    GhostState seen = s.p.rest();
    s.p.load(seen, 4);
    s.owner(seen);
    s.frame(20);
    s.writer.stop(s.now, s.pad);
    s.picture.take_stream(kMeta, s.pad.stream(kMeta), s.now);
    s.picture.show(false);
    s.p.load(seen, 9);
    s.picture.fill(seen);
    CHECK(s.picture.complete());
    s.frame(3);
    CHECK_EQ(s.rounds(), 9);
}

/// Whoever made it gives it the first picture at once, before any of its steps. The prefab is there, because the real
/// object is.
TEST(Picture_TakesTheFirstPictureBeforeItsFirstStep) {
    Stage s;
    PrefabRef ref = s.store.get(kPistol);
    s.store.update(s.now);
    ref.describe();
    FakeCanvas canvas;
    canvas.begin(*ref.model());
    Picture picture(s.store, kPistol, canvas);
    GhostState first = s.p.rest();
    Pistol::slide_back(first, 0.04f);
    picture.fill(first);
    for (int i = 0; i < 10 && picture.has_work(); i++) picture.work({s.now, s.now});
    CHECK(picture.complete());
    CHECK(std::fabs(canvas.parts[Pistol::kSlide].look.pose.p.z + 0.03f) < 1e-5f);
}

TEST(Picture_StaysWhenTheOwnerStopsOrChanges) {
    Stage s;
    GhostState seen = s.p.rest();
    Pistol::slide_back(seen, 0.03f);
    s.p.load(seen, 4);
    s.owner(seen);
    s.frame(20);
    REQUIRE(s.rounds() == 4);
    const auto same = [&] { return s.rounds() == 4 && std::fabs(s.part(Pistol::kSlide).pose.p.z + 0.02f) < 1e-4f && s.canvas.shown; };

    s.writer.stop(s.now, s.pad);
    s.picture.take_stream(kMeta, s.pad.stream(kMeta), s.now);
    s.frame(20);
    CHECK(same());
    // He takes it again, and nothing has changed.
    s.owner(seen);
    s.frame(20);
    CHECK(same());

    s.picture.forget_fields();
    s.frame(20);
    CHECK(same());
}

TEST(Picture_MakesFewObjectsAtOnce) {
    Stage s;
    GhostState seen = s.p.rest();
    s.p.load(seen, 30);
    s.owner(seen);
    int frames = 0;
    while (!s.picture.complete() && frames < 100) {
        s.frame();
        frames++;
        CHECK_MSG(s.canvas.made_now <= 6, "%d objects in one step", s.canvas.made_now);
    }
    CHECK_IN_RANGE(frames, 6, 12);  // 7 parts and 30 rounds
    CHECK_EQ(s.rounds(), 30);
}

/// The magazine is pulled out of the gun: until now only the next rounds could be seen.
TEST(Picture_RoundsOfAPulledMagazineComeFromTheTop) {
    Stage s;
    GhostState seen = s.p.rest();
    s.p.load(seen, 28, true);
    s.owner(seen);
    s.frame(20);
    REQUIRE(s.rounds() == 2);
    s.p.load(seen, 28);
    s.owner(seen);
    int before = 2;
    for (int i = 0; i < 6 && before < 28; i++) {
        s.frame();
        CHECK(s.canvas.made_now <= 8);
        CHECK(s.rounds() >= std::min(before + 8, 28));
        for (int k = 0; k < s.rounds(); k++) CHECK(s.canvas.rounds[size_t(kMostRounds + k)].visible);
        before = s.rounds();
    }
    CHECK_EQ(before, 28);
}

/// Of a full magazine that somebody carries on his belt only the open end is drawn, of one with a window a part of the rest.
TEST(Picture_RoundsFarAwayAreLeftOut) {
    for (bool window : {false, true}) {
        Stage s;
        s.p.prefab.findings.see_through = window;
        GhostState seen = s.p.rest();
        s.p.load(seen, 30);
        s.owner(seen);
        s.away = 20;
        s.frame(20);
        REQUIRE(s.picture.complete());
        const int few = window ? 3 + 7 : 3, some = window ? 3 + 13 : 3;  // 4 8 .. 28 and 4 6 .. 28
        CHECK_EQ(s.rounds(), few);
        CHECK(s.canvas.rounds[size_t(kMostRounds)].visible && s.canvas.rounds[size_t(kMostRounds + 2)].visible);
        s.away = 4;
        s.frame(6);
        CHECK_EQ(s.rounds(), some);
        s.away = 1.4f;
        s.frame(6);
        CHECK_EQ(s.rounds(), 30);
        s.away = 1.8f;  // not to and fro
        s.frame(6);
        CHECK_EQ(s.rounds(), 30);
        s.away = 1.9f;
        s.frame();
        CHECK_EQ(s.rounds(), some);
        s.away = 6;
        s.frame();
        CHECK_EQ(s.rounds(), some);
        s.away = 6.3f;
        s.frame();
        CHECK_EQ(s.rounds(), few);
        // What is left out stays so when a round goes.
        s.p.load(seen, 29);
        s.owner(seen);
        s.frame(10);
        CHECK_EQ(s.rounds(), few);
    }
}

TEST(Picture_RoundsMoveUpWhenTheFirstOneGoes) {
    Stage s;
    GhostState seen = s.p.rest();
    s.p.load(seen, 10);
    s.owner(seen);
    s.frame(20);
    const auto at = [&](int k) { return s.canvas.rounds[size_t(kMostRounds + k)].pose.p; };
    const Vec3 second = at(1), third = at(2);
    s.p.load(seen, 9);
    s.owner(seen);
    const Vec3 first_seat = seen.seats[0].mount.point(seen.seats[0].poses[0].p);
    float before = distance(second, first_seat);
    s.frame();
    CHECK_MSG(distance(at(0), second) < before / 2, "it does not begin where it was");
    for (int i = 0; i < 6; i++) {
        s.frame();
        const float now = distance(at(0), first_seat);
        CHECK(now <= before + 1e-6f);
        before = now;
    }
    CHECK(before < 0.0002f);
    CHECK(distance(at(1), third) > 0.005f);
    CHECK_EQ(s.rounds(), 9);
    // One is pushed in: it comes to its seat as a round that moves, the others go down.
    s.p.load(seen, 10);
    seen.look.stacks[0].shells[0].type = kTracer;
    seen.look.stacks[0].top_moves = true;
    seen.rounds[23] = {kTracer, false, {{0, 0.1f, 0}, {}}};
    s.owner(seen);
    s.frame(10);
    CHECK_EQ(s.rounds(), 10);
    CHECK(s.canvas.rounds[23].visible && !s.canvas.rounds[size_t(kMostRounds)].visible);
    seen.look.stacks[0].top_moves = false;
    seen.rounds[23] = {};
    s.owner(seen);
    s.frame(10);
    CHECK(!s.canvas.rounds[23].visible && s.canvas.rounds[size_t(kMostRounds)].visible);
    CHECK(s.canvas.rounds[size_t(kMostRounds)].model == s.store.get(kTracer).model());
}

TEST(Picture_RoundsThatAreStillLoadingComeLater) {
    Stage s;
    bool here = false;
    s.source.shelves[kTracer].is_here = [&] { return here; };
    GhostState seen = s.p.rest();
    s.p.load(seen, 3);
    seen.look.stacks[0].shells[1].type = kTracer;
    s.owner(seen);
    s.frame(10);
    CHECK_MSG(!s.picture.complete(), "it should wait a moment for the rounds");
    s.frame(30);
    CHECK_MSG(s.picture.complete(), "it should not wait for ever");
    CHECK_EQ(s.rounds(), 2);
    here = true;
    s.frame(3);
    CHECK_EQ(s.rounds(), 3);
}

TEST(Picture_ItemsThatCannotBeLoaded) {
    Stage s;
    s.source.shelves[kPistol].broken = true;
    for (int i = 0; i < 40; i++) {
        s.now += 1;
        s.frame();
    }
    CHECK(s.picture.failed() && !s.picture.complete() && !s.canvas.shown);
    FakeCanvas canvas;
    Picture unknown(s.store, 999, canvas);
    CHECK(unknown.failed());

    // A round that this build does not have is left out.
    Stage t;
    GhostState seen = t.p.rest();
    t.p.load(seen, 3);
    seen.look.stacks[0].shells[2].type = 999;
    t.owner(seen);
    t.frame(20);
    CHECK(t.picture.complete());
    CHECK_EQ(t.rounds(), 2);
}

TEST(Picture_SightsTextsAndPictures) {
    Stage s;
    GhostState seen = s.p.rest();
    seen.parts[Pistol::kLens].visible = false;
    seen.look.sight = Sight{1, 2, 3, {0.1f, 0.2f, 5, 5}, {1, 2, 3, 0}};
    seen.look.flag = "extref://a/flag";
    s.owner(seen);
    s.frame(20);
    CHECK(s.canvas.sight == seen.look.sight && s.canvas.flag == "extref://a/flag");
    // The lens is made now, and with it a new material.
    s.canvas.sight.reset();
    seen.parts[Pistol::kLens].visible = true;
    s.owner(seen);
    s.frame(3);
    CHECK(s.canvas.sight == seen.look.sight);
    seen.look.labels[0].text = "14";
    s.now += 1;
    s.owner(seen);
    s.frame(3);
    CHECK(s.part(Pistol::kLabel).text == "14");
    // To me it says something else, also when it says something new, and it is not written anew for nothing.
    s.picture.reword([](std::string& text) { text = text == "13" ? "mine" : text; });
    seen.look.labels[0].text = "13";
    s.now += 1;
    s.owner(seen);
    s.frame(3);
    CHECK(s.part(Pistol::kLabel).text == "mine");
    const int calls = s.canvas.calls;
    seen.look.activated = !seen.look.activated;
    s.now += 1;
    s.owner(seen);
    s.frame(3);
    CHECK(s.part(Pistol::kLabel).text == "mine" && s.canvas.calls <= calls + 1);
}

TEST(Picture_LaserFindsItsOwnEnd) {
    Stage s;
    GhostState seen = s.p.rest();
    seen.look.laser = true;
    s.owner(seen);
    s.frame(20);
    CHECK(s.canvas.beam_on && !s.canvas.beam.hits);
    CHECK_EQ(s.canvas.beam.length, 500.0f);
    s.canvas.wall = 10;
    const Pose world{{100, 2, 3}, axis_angle({0, 1, 0}, kPi / 2)};
    s.picture.place(world, 1);
    const Vec3 from = world.point({0, -0.02f, 0.1f});
    CHECK(distance(s.canvas.asked_from.p, from) < 1e-4f);
    CHECK(s.canvas.beam.hits && s.canvas.beam.length == 10);
    CHECK(distance(s.canvas.beam.dot, from + Vec3{10, 0, 0}) < 1e-3f);
    CHECK(std::fabs(s.canvas.beam.end_width - 0.012f) < 1e-6f && std::fabs(s.canvas.beam.dot_size - 0.018f) < 1e-6f);
    CHECK_EQ(s.canvas.parts[Pistol::kLine].made, 1);
    seen.look.laser = false;
    s.now += 1;
    s.owner(seen);
    s.frame(3);
    CHECK(!s.canvas.beam_on);
}

TEST(Picture_StaysWhereItIsWhenThePlaceIsNoNumber) {
    Stage s;
    s.owner(s.p.rest());
    s.frame(20);
    s.picture.place({{1, 2, 3}, {}}, 1);
    s.picture.place({{std::nanf(""), 2, 3}, {}}, 1);
    const Vec3 there{1, 2, 3};
    CHECK(s.canvas.pose.p == there && s.picture.pose().p == there);
}

TEST(Picture_AStillGhostCostsNothing) {
    Stage s;
    GhostState seen = s.p.rest();
    s.p.load(seen, 20);
    s.owner(seen);
    s.frame(60);
    s.canvas.calls = 0;
    s.frame(100);
    CHECK_EQ(s.canvas.calls, 0);
}

/// Draws, but not always.
struct Error : std::runtime_error {
    Error() : std::runtime_error("no such component") {}
};
struct Unwilling final : public Canvas {
    FakeCanvas inner;
    Random random{5};
    double fails = 0;
    std::set<int> missing, missing_rounds;
    void risk() {
        if (random.chance(fails)) throw Error();
    }
    template <class F>
    void part(int i, F&& f) {
        if (missing.contains(i)) return;
        risk();
        f();
    }
    void make(int i) override {
        missing.insert(i);
        risk();
        missing.erase(i);
        inner.make(i);
    }
    void show_part(int i, bool on) override { part(i, [&] { inner.show_part(i, on); }); }
    void put_part(int i, const Pose& p, Vec3 v) override { part(i, [&] { inner.put_part(i, p, v); }); }
    void set_mesh(int i, u16 c) override { part(i, [&] { inner.set_mesh(i, c); }); }
    void set_material(int i, u16 c) override { part(i, [&] { inner.set_material(i, c); }); }
    void set_blend(int i, float w) override { part(i, [&] { inner.set_blend(i, w); }); }
    void set_text(int i, const std::string& t) override { part(i, [&] { inner.set_text(i, t); }); }
    void make_round(int s, const Template& t, bool f) override {
        missing_rounds.insert(s);
        risk();
        missing_rounds.erase(s);
        inner.make_round(s, t, f);
    }
    void show_round(int s, bool on) override {
        if (missing_rounds.contains(s)) return;
        risk();
        inner.show_round(s, on);
    }
    void put_round(int s, const Pose& p) override {
        if (missing_rounds.contains(s)) return;
        risk();
        inner.put_round(s, p);
    }
    void set_sight(const Sight& v) override { risk(), inner.set_sight(v); }
    void set_flag(const std::string& f) override { risk(), inner.set_flag(f); }
    void set_decal(const Decal& d) override { risk(), inner.set_decal(d); }
    void set_activated(bool on) override { risk(), inner.set_activated(on); }
    void set_beam(const Beam* b) override { risk(), inner.set_beam(b); }
    float reach(const Pose& p, float r) override { return risk(), inner.reach(p, r); }
    void show(bool on) override { inner.show(on); }
    void place(const Pose& p, float s) override { inner.place(p, s); }
};

/// Everything a canvas can do throws now and then. Each error goes through once and no more, the ghost is complete in the
/// end, and what could be drawn is drawn.
TEST(Picture_GoesOnAfterErrors) {
    for (u32 seed = 0; seed < 200; seed++) {
        Stage s;
        Unwilling canvas;
        canvas.random = Random(seed);
        canvas.fails = 0.15;
        Picture picture(s.store, kPistol, canvas);
        picture.look_from(0);
        GhostState seen = s.p.rest();
        s.p.load(seen, 12);
        seen.look.sight = Sight{1, 1, 1, {}, {}};
        Pistol::slide_back(seen, 0.02f);
        s.writer.write(seen, s.now, s.pad);
        for (auto& call : s.pad.stream_calls) picture.take_stream(call.field, call.bytes, call.time);
        for (auto& call : s.pad.state_calls)
            for (auto& [f, bytes] : call) picture.take_state(f, bytes);
        int errors = 0, late = 0;
        for (int i = 0; i < 200; i++) {
            s.store.update(s.now += kFrame);
            try {
                if (picture.has_work()) picture.work({s.now, s.now});
                if (canvas.inner.parts.empty() && picture.model()) canvas.inner.begin(*picture.model());
                if (picture.complete()) picture.update({s.now, s.now});
            } catch (const Error&) {
                errors++;
                late += i > 100;
            }
        }
        CHECK_MSG(picture.complete(), "seed %u: never complete after %d errors", seed, errors);
        CHECK_MSG(late == 0, "seed %u: %d errors go on for ever", seed, late);
        for (int part : {Pistol::kFrame, Pistol::kSlide, Pistol::kLens})
            if (errors == 0) CHECK(canvas.inner.parts[size_t(part)].look.visible);
        // A part that could not be shown is shown with its next change.
        canvas.fails = 0;
        Pistol::slide_back(seen, 0.01f);
        s.pad.clear_notes();
        s.writer.write(seen, s.now, s.pad);
        for (auto& call : s.pad.stream_calls) picture.take_stream(call.field, call.bytes, call.time);
        for (int i = 0; i < 20; i++) picture.update({s.now, s.now += kFrame});
        const bool made = canvas.inner.parts[Pistol::kSlide].made > 0;
        CHECK_MSG(made == !canvas.missing.contains(Pistol::kSlide) && canvas.inner.parts[Pistol::kSlide].look.visible == made, "seed %u: the slide", seed);
    }
}

}  // namespace
