// The wish as bytes, and the record of where somebody has stood.
#include <cstring>

#include "toy.hpp"

using namespace coop;
using namespace coop::led;

namespace {

Pose anywhere(net::Random& r, float far_) {
    const auto some = [&](float most) { return float(r.unit() * 2 - 1) * most; };
    return {{some(far_), some(5), some(far_)}, normalized(Quat{some(1), some(1), some(1), some(1)})};
}
Wish any(net::Random& r, double said) {
    const auto some = [&](float most) { return float(r.unit() * 2 - 1) * most; };
    Wish w;
    w.place = anywhere(r, 300);
    w.saw = said - r.unit() * 0.5;
    w.centre = {some(0.6f), some(0.6f), some(0.6f)};
    w.hand = float(r.unit() * 5);
    w.held = r.below(4) != 0, w.in = r.below(2) != 0, w.grip = r.below(2) != 0, w.over = r.below(5) == 0, w.beat = r.below(2) != 0, w.loose = r.below(4) == 0;
    if (!w.held) w.velocity = {some(20), some(20), some(20)}, w.spin = {some(60), some(60), some(60)};
    w.leaps = u8(r.below(256));
    if (r.below(3) == 0) w.leap = {anywhere(r, 300), anywhere(r, 300)};
    if (r.below(3) == 0) w.powers = {float(1 + r.unit() * 4), float(0.5 + r.unit())};
    return w;
}
bool same(const Pose& a, const Pose& b) { return distance(a.p, b.p) < 0.0005f && length(rotation_vector(inverse(a.q) * b.q)) < 0.0004f; }

}  // namespace

TEST(Wish_ComesBackAsItWas) {
    net::Random r(3);
    size_t largest = 0, usual = 0;
    for (int i = 0; i < 4000; i++) {
        const double said = 40 + r.unit() * 9000;
        const Wish a = any(r, said);
        std::vector<u8> bytes;
        REQUIRE(write(bytes, a, said));
        Wish b;
        REQUIRE(read(bytes, said, b));
        CHECK(same(a.place, b.place));
        CHECK(std::fabs(a.saw - b.saw) < 0.0001);
        CHECK(distance(a.centre, b.centre) < 0.0005f && a.hand - b.hand > -1e-6f && a.hand - b.hand < 0.0201f);
        CHECK(a.held == b.held && a.in == b.in && a.grip == b.grip && a.over == b.over && a.beat == b.beat && a.leaps == b.leaps && a.loose == b.loose);
        CHECK(distance(a.velocity, b.velocity) < 0.03f && distance(a.spin, b.spin) < 0.07f);
        CHECK(a.leap.has_value() == b.leap.has_value() && (!a.leap || (same(a.leap->from, b.leap->from) && same(a.leap->to, b.leap->to))));
        CHECK(a.powers.has_value() == b.powers.has_value() && (!a.powers || std::fabs(a.powers->meat - b.powers->meat) < 0.003f));
        largest = std::max(largest, bytes.size());
        if (a.held && !a.leap && !a.powers) usual = std::max(usual, bytes.size());
    }
    std::printf("    a thing in a hand %zu bytes, the most that there can be %zu\n", usual, largest);
    CHECK(usual <= 27);
    CHECK(largest <= 80);  // a stream field has room for 255
}

TEST(Wish_WhatIsNoneIsRefused) {
    net::Random r(4);
    for (int i = 0; i < 3000; i++) {
        const Wish a = any(r, 50);
        std::vector<u8> bytes;
        REQUIRE(write(bytes, a, 50));
        Wish b;
        CHECK(!read(Bytes(bytes).first(size_t(r.below(int(bytes.size())))), 50, b));
        bytes.push_back(0);
        CHECK(!read(bytes, 50, b));
        bytes.pop_back();
        bytes[size_t(r.below(int(bytes.size())))] ^= u8(1 << r.below(8));
        if (read(bytes, 50, b)) CHECK(finite(b.place) && finite(b.velocity) && finite(b.spin) && finite(b.centre));
        std::vector<u8> noise(r.below(60));
        for (u8& n : noise) n = u8(r.below(256));
        if (read(noise, 50, b)) CHECK(finite(b.place) && finite(b.velocity) && finite(b.spin));
    }
    Wish none;
    std::vector<u8> bytes;
    none.place.p.y = NAN;
    CHECK(!write(bytes, none, 1) && bytes.empty());
    none = {};
    none.powers = {INFINITY, 1};
    CHECK(!write(bytes, none, 1) && bytes.empty());
}

// When a packet is late the hand goes on for a tick, and the moment that he saw goes on with it: else the way of whom he strikes at would count twice.
TEST(Wish_BetweenTwoAndBeyondTheNewest) {
    Wish a, b;
    a.place.p = {0, 0, 0}, b.place.p = {0.1f, 0, 0};
    a.centre = {0, 0, 0}, b.centre = {0, 0.2f, 0};
    a.saw = 10, b.saw = 10 + rep::kNetworkTick;
    a.leaps = 3, b.leaps = 4;
    const float d = float(rep::kNetworkTick);
    for (const float u : {0.0f, 0.25f, 0.75f, 1.0f, 1.5f, 2.0f}) {
        const Wish w = blend(rep::Stretch<Wish>{a, a, b, b, d, d, d, u});
        CHECK_MSG(std::fabs((w.saw - 10) / rep::kNetworkTick - double(u)) < 1e-4, "at %.2f he saw %.2f", double(u), (w.saw - 10) / rep::kNetworkTick);
        CHECK(u < 1 || std::fabs(w.place.p.x - 0.1f * u) < 1e-5f);
        CHECK_MSG(std::fabs(w.centre.y - 0.2f * std::min(u, 1.0f)) < 1e-5f, "at %.2f the grip is at %.3f", double(u), double(w.centre.y));  // it is gripped anew, and the grip does not go on
        CHECK_EQ(int(w.leaps), u < 1 ? 3 : 4);
    }
}

// Whether a hand is still is decided at the same place for the host and for a guest (COMBAT.md, 7).
TEST(Wish_AStillHandIsStillAtTheHost) {
    for (float v = 0.55f; v < 0.65f; v = std::nextafter(v, 1.0f) + 0.00001f)
        for (const float is : {v, std::nextafter(0.6f, 0.0f), 0.6f}) {
            Wish w, b;
            w.hand = is;
            std::vector<u8> bytes;
            REQUIRE(write(bytes, w, 1) && read(bytes, 1, b));
            CHECK_MSG((b.hand < 0.6f) == (is < 0.6f), "%.6f has become %.6f", double(is), double(b.hand));
        }
}

// The clock of the host stands still during a frame, and at half the rate of the headset the physics makes two steps in one.
TEST(Record_TwoStepsOfOneFrame) {
    Record he;
    const auto x = [](int step) { return float(step) / 72 * 3.5f; };
    for (int n = 0; n < 144; n++) {
        Stand s;
        s.time = 10 + (n / 2) / 36.0;  // so he was seen before the first step of the frame
        s.links[puppet::kTorso].p = s.legs = {x(n), 0, 0};
        he.add(s);
        CHECK(he.newest().legs == s.legs);  // now is now, also in the second step
        if (n > 0) CHECK_MSG(std::fabs(he.newest().legs.x - he.last().legs.x - x(1)) < 1e-5f, "step %d: his last step was %.3f m", n, double(he.newest().legs.x - he.last().legs.x));
        for (const double ago : {0.1, 0.5}) {
            if (n < 40) continue;
            const double when = s.time - ago;
            const float beside = he.then(when).links[puppet::kTorso].p.x - float(when - 10) * 3.5f;
            CHECK_MSG(std::fabs(beside) < 0.001f, "step %d, %.1f s ago: %.2f m beside", n, ago, double(beside));
        }
    }
    CHECK(he.newest().time - he.then(0).time > 0.95);
    // A clock that is put right by a hair takes nothing away; one that begins anew takes all.
    Stand s;
    s.time = he.newest().time - 0.004, he.add(s);
    CHECK(he.newest().time - he.then(0).time > 0.95);
    s.time = 3, he.add(s);
    CHECK(he.then(12).time == 3 && he.last().time == 3);
}

TEST(Record_KnowsWhereHeWas) {
    Record he;
    CHECK(he.empty());
    const auto stand = [](double t) {
        Stand s;
        s.time = t;
        for (size_t i = 0; i < size_t(kLinks); i++) s.links[i] = {{float(t - 10) * 3, float(i), 0}, axis_angle({0, 1, 0}, float(t - 10))};
        s.legs = {0, 0, float(t - 10)};
        s.limp = t > 11;
        return s;
    };
    for (int n = 0; n < 150; n++) he.add(stand(10 + n / 72.0));
    CHECK(std::fabs(he.newest().time - (10 + 149 / 72.0)) < 1e-9 && he.last().time < he.newest().time);
    for (double t = he.newest().time - 0.99; t < he.newest().time; t += 0.0031) {
        const Stand s = he.then(t), right = stand(t);
        CHECK(distance(s.links[2].p, right.links[2].p) < 0.0005f && angle_between(s.links[2].q, right.links[2].q) < 0.001f && distance(s.legs, right.legs) < 0.0005f);
    }
    // What is longer ago nobody knows any more, and what is still to come neither.
    CHECK(he.newest().time - he.then(0).time >= Record::kKept);
    CHECK(he.then(99).time == he.newest().time);
    // He has been put somewhere else: there is no way from there to here.
    he.add(stand(20), true);
    CHECK(he.then(12).time == 20 && he.last().time == 20);
}
