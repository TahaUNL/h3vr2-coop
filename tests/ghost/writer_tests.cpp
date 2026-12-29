// The owner's side: what is sent, how often, and what is not.
#include <cmath>

#include "pistol.hpp"

using namespace coop;
using namespace coop::ghost;
using namespace coop::ghost::test;

namespace {

constexpr double kTick = rep::kNetworkTick;
constexpr rep::FieldId field(int part) { return rep::FieldId(kPart + part); }

/// What the others see of a part when everything has arrived.
PartState shown(const Pistol& p, NotePad& pad, int part) {
    PartChange change;
    if (const Bytes b = pad.stream(field(part)); !b.empty()) CHECK(read_part(b, change));
    return apply(p.model.parts[size_t(part)], change);
}
float off(const PartState& a, const PartState& b) { return distance(a.pose.p, b.pose.p); }

TEST(Writer_NothingToSayCostsNothing) {
    const Pistol p;
    NotePad pad;
    FieldWriter w(p.model);
    GhostState s = p.rest();
    s.look.labels.clear();
    w.write(s, 0, pad);
    CHECK_EQ(pad.stream_calls.size(), 1u);  // kMeta: that there is nothing else
    CHECK(pad.state_calls.empty());
    pad.clear_notes();
    for (int i = 1; i < 200; i++) CHECK_EQ(w.write(s, i * kTick, pad), 0);
    CHECK_EQ(pad.bytes, 0u);
}

/// Small steps do not add up unseen.
TEST(Writer_SlowMovementIsNoticed) {
    const Pistol p;
    NotePad pad;
    FieldWriter w(p.model);
    GhostState s = p.rest();
    for (int i = 0; i < 500; i++) {
        s.parts[Pistol::kSlide].pose.p.z -= 0.00002f;
        w.write(s, i * kTick, pad);
        CHECK(off(shown(p, pad, Pistol::kSlide), s.parts[Pistol::kSlide]) <= kStill.metres * 1.01f);
    }
    CHECK_IN_RANGE(pad.count(field(Pistol::kSlide)), 60, 170);
}

TEST(Writer_ComesBackToRestExactly) {
    const Pistol p;
    NotePad pad;
    FieldWriter w(p.model);
    GhostState s = p.rest();
    int tick = 0;
    for (float z : {0.0f, 0.02f, 0.04f, 0.01f, 0.00008f}) {
        s = p.rest();
        Pistol::slide_back(s, z);
        w.write(s, tick++ * kTick, pad);
    }
    for (int part : {Pistol::kSlide, Pistol::kExtractor, Pistol::kMuzzle}) {
        CHECK(shown(p, pad, part) == rest_of(p.model.parts[size_t(part)]));
        CHECK_EQ(pad.stream(field(part)).size(), 1u);
    }
    // And from very near, where nothing would have to be sent.
    s = p.rest();
    Pistol::slide_back(s, 0.00012f);
    w.write(s, tick++ * kTick, pad);
    CHECK(off(shown(p, pad, Pistol::kSlide), p.rest().parts[Pistol::kSlide]) > 0.00005f);
    s = p.rest();
    Pistol::slide_back(s, 0.00003f);
    w.write(s, tick++ * kTick, pad);
    CHECK(shown(p, pad, Pistol::kSlide) == rest_of(p.model.parts[Pistol::kSlide]));
}

TEST(Writer_TremblingIsNotSent) {
    const Pistol p;
    Random random(1);
    for (float middle : {0.0f, 0.00005f, 0.0001f, 0.00015f, 0.01f}) {
        NotePad pad;
        FieldWriter w(p.model);
        for (int i = 0; i < 1000; i++) {
            GhostState s = p.rest();
            Pistol::slide_back(s, middle + random.real(-0.00002f, 0.00002f));
            w.write(s, i * kTick, pad);
        }
        CHECK_MSG(pad.count(field(Pistol::kSlide)) <= 2, "around %g m: sent %d times", middle, pad.count(field(Pistol::kSlide)));
    }
}

TEST(Writer_SwingingPartsAreSentSeldom) {
    const Pistol p;
    NotePad pad;
    FieldWriter w(p.model);
    GhostState s = p.rest();
    for (int i = 0; i < 360; i++) {
        s.parts[Pistol::kSling].pose.q = axis_angle({1, 0, 0}, 0.8f * std::sin(float(i) * 0.3f));
        w.write(s, i * kTick, pad);
    }
    CHECK_IN_RANGE(pad.count(field(Pistol::kSling)), 80, 100);  // ten seconds
    // The last value comes, although it came to a stop between two of them.
    s.parts[Pistol::kSling].pose.q = axis_angle({1, 0, 0}, 0.33f);
    for (int i = 360; i < 370; i++) w.write(s, i * kTick, pad);
    CHECK(degrees(shown(p, pad, Pistol::kSling).pose.q, s.parts[Pistol::kSling].pose.q) <= 0.55f);
    // A small swing is none.
    pad.clear_notes();
    for (int i = 370; i < 500; i++) {
        s.parts[Pistol::kSling].pose.q = axis_angle({1, 0, 0}, 0.33f + 0.004f * std::sin(float(i)));
        w.write(s, i * kTick, pad);
    }
    CHECK(pad.count(field(Pistol::kSling)) <= 1);
}

TEST(Writer_SwingsOnWhenTheTimeGoesBack) {
    // The clock of the host has stood still for half a minute, and the time of the session is hers.
    const Pistol p;
    NotePad pad;
    FieldWriter w(p.model);
    GhostState s = p.rest();
    for (int i = 0; i < 72; i++) {
        s.parts[Pistol::kSling].pose.q = axis_angle({1, 0, 0}, 0.8f * std::sin(float(i) * 0.3f));
        if (i == 36) pad.clear_notes();
        w.write(s, i * kTick + (i < 36 ? 30 : 0), pad);
    }
    CHECK_IN_RANGE(pad.count(field(Pistol::kSling)), 8, 10);  // a second
}

TEST(Writer_HiddenPartsMayMoveUnseen) {
    const Pistol p;
    NotePad pad;
    FieldWriter w(p.model);
    GhostState s = p.rest();
    s.parts[Pistol::kExtractor].visible = false;
    w.write(s, 0, pad);
    CHECK_EQ(pad.stream(field(Pistol::kExtractor)).size(), 1u);
    pad.clear_notes();
    for (int i = 1; i < 50; i++) {
        s.parts[Pistol::kExtractor].pose.p.x += 0.01f;
        s.parts[Pistol::kExtractor].mesh = u16(i % 5);
        w.write(s, i * kTick, pad);
    }
    CHECK(pad.stream_calls.empty());
    // Where it is comes with its being seen.
    s.parts[Pistol::kExtractor].visible = true;
    w.write(s, 50 * kTick, pad);
    CHECK(off(shown(p, pad, Pistol::kExtractor), s.parts[Pistol::kExtractor]) < 0.0001f);
}

TEST(Writer_UnknownMeshIsNoChange) {
    const Pistol p;
    NotePad pad;
    FieldWriter w(p.model);
    GhostState s = p.rest();
    s.parts[Pistol::kFrame].mesh = number_of(p.model.meshes, 21);
    w.write(s, 0, pad);
    pad.clear_notes();
    s.parts[Pistol::kFrame].mesh = kUnknown;
    w.write(s, kTick, pad);
    CHECK(pad.stream_calls.empty());
    CHECK_EQ(shown(p, pad, Pistol::kFrame).mesh, number_of(p.model.meshes, 21));
}

TEST(Writer_LooksComeNotTooOftenAndTheLastOneComes) {
    const Pistol p;
    NotePad pad;
    FieldWriter w(p.model);
    GhostState s = p.rest();
    for (int i = 0; i < 72; i++) {
        s.look.labels[0].text = std::to_string(i);
        w.write(s, i * kTick, pad);
    }
    CHECK_IN_RANGE(int(pad.state_calls.size()), 30, 41);  // two seconds
    for (int i = 72; i < 76; i++) w.write(s, i * kTick, pad);
    Look last;
    REQUIRE(read_look(pad.state(kLook), last));
    CHECK(last.state.labels[0].text == "71");
}

TEST(Writer_WhatIsRefusedIsTriedAgain) {
    const Pistol p;
    NotePad pad;
    FieldWriter w(p.model);
    GhostState s = p.rest();
    p.load(s, 30);
    Pistol::slide_back(s, 0.03f);
    s.rounds[0] = {10, false, {{0, 0.05f, 0}, {}}};
    pad.refuses = true;
    for (int i = 0; i < 5; i++) CHECK_EQ(w.write(s, i * kTick, pad), 0);
    pad.refuses = false;
    CHECK(w.write(s, 5 * kTick, pad) > 0);
    CHECK(off(shown(p, pad, Pistol::kSlide), s.parts[Pistol::kSlide]) < 0.0001f);
    CHECK(!pad.stream(kRound).empty() && !pad.stream(kMeta).empty() && !pad.state(kLook).empty() && !pad.state(kSeats).empty());
}

/// He finds the fields of the last owner and corrects what is different, also what is at rest now.
TEST(Writer_NewOwnerCorrectsWhatTheLastOneLeft) {
    const Pistol p;
    NotePad pad;
    GhostState before = p.rest();
    Pistol::slide_back(before, 0.04f);
    before.parts[Pistol::kPin].visible = true;
    before.rounds[3] = {11, true, {}};
    p.load(before, 12);
    FieldWriter first(p.model);
    first.write(before, 0, pad);
    pad.clear_notes();

    GhostState now = p.rest();
    p.load(now, 12);
    FieldWriter second(p.model);
    second.write(now, 1, pad);
    for (size_t i = 0; i < p.model.parts.size(); i++) CHECK(shown(p, pad, int(i)) == rest_of(p.model.parts[i]));
    RoundState round;
    CHECK(read_round(pad.stream(kRound + 3), round) && round.type == kNoItem);
    CHECK_MSG(pad.state_calls.empty(), "the look is the same, nobody has to hear it again");
    Meta meta;
    REQUIRE(read_meta(pad.stream(kMeta), meta));
    CHECK(meta.live && meta.parts.test(Pistol::kSlide) && meta.rounds.test(3));
}

/// The last owner had written something newer; it arrives after we have begun, for fields that we have not touched.
TEST(Writer_CorrectsWhatTheLastOwnerSaysTooLate) {
    const Pistol p;
    NotePad pad, his;
    GhostState now = p.rest(), last = p.rest();
    Pistol::slide_back(last, 0.03f);
    last.rounds[2] = {10, true, {}};
    FieldWriter he(p.model), we(p.model);
    he.write(last, 0, his);
    we.write(now, 1, pad);
    for (rep::FieldId f : {field(Pistol::kSlide), rep::FieldId(kRound + 2)}) pad.streams[f] = his.streams[f];
    we.write(now, 1 + kTick, pad);
    CHECK(shown(p, pad, Pistol::kSlide) == rest_of(p.model.parts[Pistol::kSlide]));
    RoundState round;
    CHECK(read_round(pad.stream(kRound + 2), round) && round.type == kNoItem);
    Meta meta;
    REQUIRE(read_meta(pad.stream(kMeta), meta));
    CHECK(meta.parts.test(Pistol::kSlide) && meta.rounds.test(2));
    // He had stopped, and that arrives now. What we had written about the fields was the same as before.
    he.stop(0.5, his);
    pad.streams[kMeta] = his.streams[kMeta];
    we.write(now, 1 + 2 * kTick, pad);
    REQUIRE(read_meta(pad.stream(kMeta), meta));
    CHECK(meta.live);
    // Also much later, although not at once.
    pad.streams[field(Pistol::kExtractor)] = his.streams[field(Pistol::kExtractor)];
    for (int i = 0; i < 40; i++) we.write(now, 10 + i * kTick, pad);
    CHECK(shown(p, pad, Pistol::kExtractor) == rest_of(p.model.parts[Pistol::kExtractor]));
}

TEST(Writer_NoticesThatTheRegistrySaysSomethingElse) {
    const Pistol p;
    NotePad pad, other;
    FieldWriter w(p.model), last_owner(p.model);
    GhostState s = p.rest(), old = p.rest();
    p.load(s, 12);
    p.load(old, 25);
    last_owner.write(old, 0, other);
    w.write(s, 1, pad);
    // His last change was on its way when we began.
    pad.states = other.states;
    w.write(s, 2, pad);
    Look look;
    REQUIRE(read_look(pad.state(kLook), look));
    CHECK(look.state == s.look);
    CHECK(look.number != other.state(kLook)[0]);
    pad.clear_notes();
    w.write(s, 3, pad);
    CHECK(pad.state_calls.empty());
}

/// Emptying a magazine and filling it again needs the seats a few times, not with every round.
TEST(Writer_SeatsAreSentOnce) {
    const Pistol p;
    NotePad pad;
    FieldWriter w(p.model);
    GhostState s = p.rest();
    double time = 0;
    int seats = 0, looks = 0;
    size_t look_bytes = 0;
    const auto write = [&](int count, bool closed = false) {
        p.load(s, count, closed);
        pad.clear_notes();
        w.write(s, time += 0.1, pad);
        for (auto& call : pad.state_calls)
            for (auto& [f, bytes] : call) (f == kSeats ? seats : looks)++, look_bytes += f == kLook ? bytes.size() : 0;
    };
    for (int magazine = 0; magazine < 5; magazine++)
        for (int n = 30; n >= 0; n--) write(n);
    CHECK_EQ(seats, 2);
    CHECK_EQ(looks, 5 * 31);
    CHECK(look_bytes < size_t(looks) * 22);
    // By hand, from empty: the tables are there already.
    for (int n = 1; n <= 30; n++) write(n);
    CHECK_EQ(seats, 2);
    for (int n = 30; n > 0; n--) write(n, true);
    CHECK_EQ(seats, 2);
}

/// More arrangements than there is room for: the numbers begin anew, and every look still finds its seats.
TEST(Writer_ManyArrangements) {
    const Pistol p;
    Random random(3);
    NotePad pad;
    FieldWriter w(p.model);
    GhostState s = p.rest();
    int generations = 0;
    u8 last = 0;
    for (int i = 0; i < 200; i++) {
        p.load(s, random.from(1, 9));
        for (Pose& pose : s.seats[0].poses) pose.p.y += random.real(0, 0.02f);
        w.write(s, i, pad);
        Look look;
        SeatPlan plan;
        REQUIRE(read_look(pad.state(kLook), look) && read_seats(pad.state(kSeats), plan));
        REQUIRE(look.generation == plan.generation && look.tables[0] < plan.tables.size());
        const SeatTable& table = plan.tables[look.tables[0]];
        REQUIRE(table.size() >= s.seats[0].poses.size());
        for (size_t k = 0; k < s.seats[0].poses.size(); k++) CHECK(distance(table[k].p, s.seats[0].poses[k].p) < 0.0002f);
        generations += plan.generation != last;
        last = plan.generation;
    }
    CHECK(generations >= 5);
}

/// What one player costs who empties his gun.
TEST(Writer_TrafficOfAGunThatFires) {
    const Pistol p;
    for (bool window : {false, true}) {
        NotePad pad;
        FieldWriter gun(p.model), magazine(p.model);
        NotePad magazine_pad;
        GhostState g = p.rest();
        g.look.labels.clear();
        GhostState m = g;
        const double cycle = 0.075;  // 800 rounds a minute
        int shots = 0;
        const int ticks = 36 * 4;
        for (int i = 0; i < ticks; i++) {
            const double time = i * kTick, phase = std::fmod(time, cycle) / cycle;
            const int fired = int(time / cycle);
            shots = fired;
            g = p.rest();
            g.look.labels.clear();
            const float back = 0.045f * float(phase < 0.7 ? std::sin(phase / 0.7 * kPi) : 0);
            Pistol::slide_back(g, back);
            g.parts[Pistol::kExtractor].pose.q = axis_angle({0, 1, 0}, back * 3);
            g.rounds[0] = back > 0.001f ? RoundState{} : RoundState{10, phase >= 0.7, {{0, 0.05f, 0.06f}, {}}};
            g.rounds[1] = back > 0.001f ? RoundState{10, phase < 0.35, {{0, 0.05f, 0.06f - back}, {}}} : RoundState{};
            gun.write(g, time, pad);
            p.load(m, 60 - fired, !window);
            magazine.write(m, time, magazine_pad);
        }
        const double seconds = ticks * kTick;
        std::printf("    %d shots, magazine %s: gun %.0f B/s, magazine %.0f B/s, %.0f values/s\n", shots, window ? "with a window" : "closed",
                    double(pad.bytes) / seconds, double(magazine_pad.bytes) / seconds,
                    double(pad.stream_calls.size() + magazine_pad.stream_calls.size() + magazine_pad.state_calls.size()) / seconds);
        CHECK(double(pad.bytes) / seconds < 1500);
        CHECK(double(magazine_pad.bytes) / seconds < 500);
    }
}

}  // namespace
