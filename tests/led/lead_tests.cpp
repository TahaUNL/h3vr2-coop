// When a guest tells of his hand, what the host's copy does with it, and which of his strokes count.
#include "game/led/lead.hpp"
#include "game/led/tell.hpp"
#include "toy.hpp"

using namespace coop;
using namespace coop::led;
using toy::kStep;

namespace {

/// The host as it hears one guest: he says something with every tick, and it is here `way` later.
struct Host {
    Lead lead;
    rep::PlaybackClock clock;
    double t = 100, way = 0.02, sent = 0;
    Wish w;
    bool speaks = true;
    std::vector<std::pair<double, Wish>> under_way;

    void frame() {
        t += kStep;
        if (speaks && t - sent >= rep::kNetworkTick - 0.001) {
            sent = t;
            w.beat = !w.beat;
            under_way.push_back({t, w});
        }
        while (!under_way.empty() && under_way.front().first + way <= t) {
            clock.arrived(under_way.front().first, t);
            lead.hears(under_way.front().first, under_way.front().second, t);
            under_way.erase(under_way.begin());
        }
        clock.advance(t);
        lead.frame(clock.playback(), t);
    }
    void run(double seconds, const std::function<void()>& each = {}) {
        for (const double end = t + seconds; t < end;) {
            frame();
            if (each) each();
        }
    }
};

/// Somebody a hand's breadth before the rod of the wish, who goes as fast as this.
struct Him {
    toy::Enemy e;
    Vec3 speed;
    Record record;
    explicit Him(rep::EntityId id, Vec3 at, Vec3 v = {}) : speed(v) { e.id = id, e.at = at; }
};
void step(Lead& lead, double t, std::vector<Him>& them) {
    std::vector<Near> near_;
    for (Him& h : them) {
        h.record.add({t, h.e.links(), {}, h.e.legs, false});
        Near n{h.e.id, &h.record, {}, h.e.touched, h.e.in};
        for (Moves& m : n.links) m.velocity = h.speed;
        near_.push_back(n);
        h.e.walk(h.speed);
    }
    static constexpr Box kRod{{{0, 0, 0.5f}, {}}, {0.02f, 0.02f, 0.5f}};
    if (lead.wish()) lead.law.step(*lead.wish(), {&kRod, 1}, near_, kStep);
}

}  // namespace

TEST(Tell_FromTheMomentAtWhichItIsNear) {
    Teller he;
    double t = 10;
    const auto tick = [&](float gap, float speed = 0, bool in = false) { return t += rep::kNetworkTick, he.tick({gap, speed, in, {}}, t); };
    CHECK(!tick(5).wish);
    CHECK(!tick(0.31f).wish);
    CHECK(tick(0.85f, 10).wish);  // it is there in a moment
    CHECK(tick(0.4f).wish);       // a little further away is near enough to go on
    int said = 0, last = 0;
    for (int i = 0; i < 40; i++) {
        const auto s = tick(0.45f);
        said += s.wish, last += s.last;
    }
    CHECK_EQ(said, 40);
    CHECK_EQ(last, 0);
    said = 0;
    for (int i = 0; i < 40; i++) {
        const auto s = tick(2);
        said += s.wish, last += s.last;
        if (s.last) CHECK(!tick(2).wish);
    }
    CHECK(said >= 8 && said <= 11);
    CHECK_EQ(last, 1);
    // A blade in somebody is near, wherever the grip is.
    CHECK(tick(3, 0, true).wish);
}

TEST(Tell_WhatLiesThereIsNotThrownAnyMore) {
    CHECK(Teller::flies(true, 5) && Teller::flies(true, 1.5f));
    CHECK(!Teller::flies(true, 0.4f) && !Teller::flies(true, 0));
    CHECK(!Teller::flies(false, 5));
}

TEST(Tell_WhatChangesSeldomIsSaidForASecond) {
    Teller he;
    double t = 10;
    Powers powers{0, 1.1f};
    const auto counts = [&](double seconds) {
        std::array<int, 3> n{};
        for (const double end = t + seconds; t < end;) {
            t += rep::kNetworkTick;
            const auto s = he.tick({0.1f, 0, false, powers}, t);
            n[0]++, n[1] += s.powers.has_value(), n[2] += s.leap.has_value();
            if (s.powers) CHECK(*s.powers == powers);
        }
        return n;
    };
    auto n = counts(3);
    CHECK(n[1] >= 35 && n[1] <= 38 && n[2] == 0);
    powers.meat = 3;
    he.leapt({}, {{1, 0, 0}, {}}, t);
    CHECK_EQ(int(he.leaps()), 1);
    n = counts(3);
    CHECK(n[1] >= 35 && n[1] <= 38);
    CHECK(n[2] >= 34 && n[2] <= 38);
}

TEST(Tell_ATeleportWithATurnIsOneLeap) {
    Teller he;
    double t = 10;
    const auto tick = [&] { return t += rep::kNetworkTick, he.tick({0.1f, 0, true, {}}, t); };
    tick();
    const Pose is{{1, 1, 1}, {}}, there{{5, 1, 2}, {}}, turned = Pose{{}, axis_angle({0, 1, 0}, 1.5f)} * there;
    he.leapt(is, there, t);
    he.leapt(there, turned, t);
    CHECK_EQ(int(he.leaps()), 1);
    const auto said = tick();
    REQUIRE(said.leap.has_value());
    CHECK(distance(said.leap->from.p, is.p) < 1e-4f && distance(said.leap->to.p, turned.p) < 1e-4f && angle_between(said.leap->to.q, turned.q) < 1e-3f);
    // The next one is another one.
    he.leapt(turned, is, t);
    CHECK_EQ(int(he.leaps()), 2);
    CHECK(distance(tick().leap->from.p, turned.p) < 1e-4f);
}

TEST(Lead_WithoutAWordOfHimNobodyPulls) {
    Host h;
    h.w.powers = {3, 0.9f};
    h.run(1);
    REQUIRE(h.lead.wish());
    CHECK_EQ(h.lead.powers().meat, 3.0f);
    h.w.powers.reset();
    h.speaks = false;
    h.run(0.2);
    CHECK(h.lead.wish());
    h.run(0.3);
    CHECK(!h.lead.wish());
    CHECK(!h.lead.over());  // it hangs there, and he can come back
    h.speaks = true;
    h.run(0.3);
    CHECK(h.lead.wish());
    CHECK_EQ(h.lead.powers().meat, 3.0f);
}

// He has struck, has gone away and comes back at a run. What stood here since then is not drawn after him through all that is between.
TEST(Lead_WhoComesBackBeginsWhereHeIs) {
    for (const bool says_so : {true, false}) {
        Host h;
        h.w.place = {{0, 1, -2}, {}};
        h.run(0.5);
        if (says_so) h.w.over = true, h.run(rep::kNetworkTick);
        h.speaks = false;
        h.run(0.6);
        CHECK(!h.lead.wish());
        h.speaks = true, h.w.over = false;
        h.w.place.p = {0, 1, 1};
        float back = 9;
        h.run(0.3, [&] {
            if (const Wish* w = h.lead.wish()) back = std::min(back, w->place.p.z);
        });
        REQUIRE(h.lead.wish());
        CHECK_MSG(back > 0.99f, "it is wanted at %.2f on the way", double(back));
    }
}

TEST(Lead_HisLastWordEndsIt) {
    Host h;
    h.run(0.5);
    h.w.over = true;
    h.run(rep::kNetworkTick);
    h.speaks = false;
    h.run(0.15);
    CHECK(h.lead.over());
    CHECK(!h.lead.wish());
    h.speaks = true, h.w.over = false;
    h.run(0.3);
    CHECK(!h.lead.over());
    CHECK(h.lead.wish());
    // Nothing else has come of him: she was away while he pulled.
    Host late;
    late.speaks = false;
    late.run(0.2);
    CHECK(!late.lead.over());
    late.speaks = true, late.w.over = true;
    late.run(rep::kNetworkTick);
    late.speaks = false;
    late.run(0.15);
    CHECK(late.lead.over() && !late.lead.wish());
    // Somebody else has it now, and has said nothing yet.
    late.lead.changes_hands(0);
    late.run(0.1);
    CHECK(!late.lead.over());
}

// What he tells comes at once, and what his hand wants comes when the playback is there.
TEST(Lead_AStrokeWaitsForItsMoment) {
    Host h;
    h.way = 0.04;
    h.speaks = false;
    h.run(1);
    h.speaks = true;
    h.frame(), h.frame();
    const double struck = h.t;  // two frames after his first word of it
    double heard = 0;
    Stroke is = Stroke::Later;
    int asked = 0;
    h.run(0.5, [&] {
        if (h.lead.wish() && !h.lead.leads()) h.lead.begins(h.t);
        if (h.t < struck + h.way || is != Stroke::Later) return;
        if (!heard) heard = h.t;
        is = h.lead.stroke(5, struck, h.t - heard, h.t);
        asked++;
    });
    CHECK(asked > 1);
    // He is not near the copy: it waits for that as well.
    CHECK(is == Stroke::Counts);
    // And one that was done before anybody pulled counts at once.
    CHECK(h.lead.stroke(6, struck - 0.3, 0, h.t) == Stroke::Counts);
}

// The host's machine has stood still for a while, and he has gone on. What he has struck then counts as he tells it, from the moment on that was played last before; the copy does not play it back.
TEST(Lead_WhatHeHasDoneMeanwhileHeHasTold) {
    for (const double hangs : {0.35, 20.0}) {
        Host h;
        const auto each = [&] {
            if (h.lead.wish() && !h.lead.leads()) h.lead.begins(h.t);
        };
        h.w.place = {{0, 1, -2}, {}};
        h.run(1, each);
        REQUIRE(h.lead.leads());
        const double last = h.clock.playback().time;
        // No frame of hers, and he says what he does.
        for (const double end = h.t + hangs; h.t < end;) {
            h.t += kStep;
            if (h.t - h.sent < rep::kNetworkTick - 0.001) continue;
            h.sent = h.t, h.w.beat = !h.w.beat;
            h.w.place.p.z = h.t < end - 0.05 ? 0.0f : 1.0f;
            h.under_way.push_back({h.t, h.w});
        }
        const double until = h.t;
        h.lead.stood_still(until), h.lead.ends(h.t);
        for (const double said : {last + 0.01, last + 0.1, until - 0.3, until - 0.02}) CHECK_MSG(h.lead.stroke(5, said, 0, h.t) == Stroke::Counts, "%.2f s: struck %.2f s before she was back", hangs, until - said);
        float back = 9;
        double began = 0;
        h.run(1, [&] {
            each();
            if (!h.lead.leads()) return;
            if (began == 0) began = h.clock.playback().time;
            back = std::min(back, h.lead.wish() ? h.lead.wish()->place.p.z : 9);
        });
        REQUIRE(h.lead.leads());
        CHECK_MSG(back > 0.99f, "%.2f s: it is wanted at %.2f, where his hand was meanwhile", hangs, double(back));
        CHECK(began >= until && began < until + 0.05);
        CHECK(h.lead.stroke(5, h.clock.playback().time, 0, h.t) != Stroke::Counts);
    }
}

TEST(Lead_NoStrokeCountsTwice) {
    Host h;
    std::vector<Him> them;
    them.emplace_back(rep::EntityId(5), Vec3{0, 0, 1.3f});
    h.w.place = {{0, 1.1f, 0}, {}};
    h.run(1, [&] {
        if (h.lead.wish() && !h.lead.leads()) h.lead.begins(h.t);
        h.w.saw = h.t - 0.03;
        step(h.lead, h.t, them);
    });
    const double shown = h.clock.playback().time;
    CHECK(h.lead.stroke(5, shown, 0, h.t) == Stroke::Nothing);
    CHECK(h.lead.stroke(5, shown + 0.02, 0, h.t) == Stroke::Later);
    h.lead.ends(h.t);
    CHECK(h.lead.stroke(5, shown - 0.01, 0, h.t) == Stroke::Nothing);
    h.run(0.2);
    CHECK(h.lead.stroke(5, h.clock.playback().time, 0, h.t) == Stroke::Nothing);
    h.run(0.2);
    CHECK(h.lead.stroke(5, h.clock.playback().time, 0, h.t) == Stroke::Counts);
}

// The rod is in the one who stands; the other one has run on since the guest saw him, and the copy passes him.
TEST(Lead_OfTwoOneIsPassed) {
    Host h;
    std::vector<Him> them;
    them.emplace_back(rep::EntityId(5), Vec3{0, 0, 0.6f});
    them.emplace_back(rep::EntityId(6), Vec3{0.3f, 0, 0.6f}, Vec3{4, 0, 0});
    them[0].e.in = true;
    h.w.place = {{0, 1.1f, 0}, {}};
    h.run(0.2, [&] {
        if (h.lead.wish() && !h.lead.leads()) h.lead.begins(h.t);
        h.w.saw = h.t - 0.05;
        step(h.lead, h.t, them);
    });
    const double shown = h.clock.playback().time;
    CHECK(h.lead.law.another_way(6) > 0.15f);
    CHECK(h.lead.stroke(5, shown, 0, h.t) == Stroke::Nothing);
    CHECK(h.lead.stroke(6, shown, 0, h.t) == Stroke::Later);
    CHECK(h.lead.stroke(6, shown, 0.1, h.t) == Stroke::Later);
    CHECK(!h.lead.passes(6, h.t));
    CHECK(h.lead.stroke(6, shown, 0.16, h.t) == Stroke::Counts);
    // It has counted, so the copy does nothing to him, and whatever else he tells of this stroke counts at once.
    CHECK(h.lead.passes(6, h.t) && h.lead.passes(6, h.t + 0.2) && !h.lead.passes(6, h.t + 0.3) && !h.lead.passes(5, h.t));
    CHECK(h.lead.stroke(6, shown, 0, h.t + 0.2) == Stroke::Counts);
    CHECK(h.lead.passes(6, h.t + 0.4));
    // Has it met him after all, it was the copy.
    them[1].e.touched = true;
    h.run(0.6, [&] { step(h.lead, h.t, them); });
    CHECK(h.lead.stroke(6, h.clock.playback().time, 0, h.t) == Stroke::Nothing);
}

TEST(Lead_HeHearsThatItIsOut) {
    Host h;
    int told = 0;
    double at = 0;
    const auto each = [&] {
        if (h.lead.wish() && !h.lead.leads()) h.lead.begins(h.t);
        h.lead.is_in(h.lead.in(), h.t);
        if (h.lead.is_out(h.t)) told++, at = h.t;
    };
    h.run(1, each);
    CHECK_EQ(told, 0);
    h.w.in = true;
    h.run(0.2, each);
    CHECK_EQ(told, 0);
    h.lead.is_in(5, h.t);  // here it is in him, too
    h.run(1, each);
    CHECK_EQ(told, 0);
    CHECK(h.lead.seen(h.t));
    const double out = h.t;
    h.lead.is_in(rep::kNoEntity, h.t);
    h.run(0.4, each);
    CHECK_EQ(told, 1);
    CHECK(at - out > 0.24 && at - out < 0.3);
    h.w.in = false;
    h.run(1, each);
    CHECK_EQ(told, 1);
}

TEST(Lead_OneSeesWhatTouches) {
    Host h;
    h.run(0.5);
    h.lead.begins(h.t);
    CHECK(!h.lead.seen(h.t));
    h.lead.touches(5, h.t);
    CHECK(h.lead.seen(h.t) && h.lead.seen(h.t + 0.2) && !h.lead.seen(h.t + 0.3));
    CHECK(h.lead.touched(5) && !h.lead.touched(5) && !h.lead.touched(6));
}

// He lets go while it goes into somebody. In the picture it stands still a moment later, and what he says then is with which speed it has left his hand.
TEST(Tell_WhatWasStillGoingInGoesOn) {
    Teller t;
    const Moves in_flight{{0, 0, 5}, {1, 0, 0}}, stopped{{0, 0, 0.1f}, {}}, quick{{0, 0, 4}, {}};
    CHECK(t.goes_on(true, stopped).velocity == stopped.velocity);  // his hand has not opened yet
    t.opens(quick);
    CHECK(t.goes_on(true, stopped).velocity == quick.velocity);
    CHECK(t.goes_on(false, in_flight).velocity == in_flight.velocity && t.goes_on(false, in_flight).spin == in_flight.spin);
    t.holds();
    CHECK(t.goes_on(true, stopped).velocity == stopped.velocity);
}
