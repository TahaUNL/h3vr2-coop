// What the copy at the host does to a man is what the guest has seen his weapon do to the picture, although he has seen it late and the host
// hears of it later still. Two houses: 40 ms each way, 12 ms of jitter, one packet of a hundred lost.
#include "toy.hpp"

using namespace coop;
using namespace coop::led;
using namespace coop::led::toy;

namespace {

/// The evening goes on for a while before anything is asked, until both clocks run evenly.
void settle(World& w) { w.run(2.5); }

}  // namespace

TEST(Nearest_IsThePlaceThatIsNearest) {
    net::Random r(11);
    const auto some = [&](float most) { return float(r.unit() * 2 - 1) * most; };
    float worse = 0, better = 0;
    for (int n = 0; n < 300; n++) {
        Stand he;
        he.links = puppet::standing_links();
        he.gone = {false, n % 7 == 0, false, n % 5 == 0};
        const Pose thing{{some(0.8f), 0.8f + some(0.8f), some(0.8f)}, normalized(Quat{some(1), some(1), some(1), some(1)})};
        const Box boxes[] = {{{{some(0.2f), 0, 0.3f}, axis_angle({1, 0, 0}, some(1))}, {0.03f, 0.05f, 0.4f}}, {{{0, 0, 0.7f}, {}}, {0.15f, 0.05f, 0.05f}}};
        const Place p = nearest(he, thing, boxes);
        // By trying: many points of the boxes against the axis of each link.
        float best = 1e9f;
        for (const Box& b : boxes)
            for (int i = 0; i <= 80; i++)
                for (int c = 0; c < 25; c++) {
                    const Vec3 at = (thing * b.at).point({b.half.x * (float(c % 5) / 2 - 1), b.half.y * (float(c / 5) / 2 - 1), b.half.z * (float(i) / 40 - 1)});
                    for (int l = 0; l < kLinks; l++) {
                        if (he.gone[size_t(l)]) continue;
                        Vec3 in = inverse(he.links[size_t(l)]).point(at);
                        in.y -= std::clamp(in.y, -puppet::kLinkCore, puppet::kLinkCore);
                        best = std::min(best, length(in) - puppet::kLinkRadius);
                    }
                }
        REQUIRE(p.link >= 0 && !he.gone[size_t(p.link)]);
        worse = std::max(worse, p.gap - best), better = std::max(better, best - p.gap);
        // It is on his skin, or where the thing is inside of him.
        Vec3 off = p.at;
        off.y -= std::clamp(off.y, -puppet::kLinkCore, puppet::kLinkCore);
        CHECK(length(off) <= puppet::kLinkRadius + 1e-4f);
    }
    std::printf("    further than the nearest that was tried by at most %.1f mm, nearer by %.1f\n", double(worse * 1000), double(better * 1000));
    CHECK(worse < 0.002f && better < 0.015f);  // the points that are tried lie a centimetre apart
    Stand nobody;
    nobody.gone = {true, true, true, true};
    CHECK_EQ(nearest(nobody, {}, {}).link, -1);
}

// Of a gun with twenty shapes most are not looked at closely, and the place is the same as if they were.
TEST(Nearest_OfManyIsThatOfTheNearest) {
    net::Random r(12);
    const auto some = [&](float most) { return float(r.unit() * 2 - 1) * most; };
    for (int n = 0; n < 2000; n++) {
        Stand he;
        he.links = puppet::standing_links();
        he.gone = {n % 9 == 0, n % 7 == 0, false, n % 5 == 0};
        const Pose thing{{some(1.2f), 0.8f + some(0.8f), some(1.2f)}, normalized(Quat{some(1), some(1), some(1), some(1)})};
        std::vector<Box> boxes(20);
        for (Box& b : boxes) b = {{{some(0.1f), some(0.1f), some(0.4f)}, normalized(Quat{some(1), some(1), some(1), some(1)})}, {0.01f + float(r.unit()) * 0.05f, 0.01f, 0.01f + float(r.unit()) * 0.3f}};
        float best = 1e9f;
        for (const Box& b : boxes) best = std::min(best, nearest(he, thing, {&b, 1}).gap);
        const Place p = nearest(he, thing, boxes);
        CHECK_MSG(std::fabs(p.gap - best) < 1e-5f, "it is %.4f m away and not %.4f", double(best), double(p.gap));
    }
}

TEST(Pull_IsThatOfTheGame) {
    const Pose is{{1, 1, 1}, axis_angle({0, 1, 0}, 0.4f)}, wanted{{1.02f, 1, 0.99f}, axis_angle({0, 1, 0}, 0.5f)};
    // At full strength it is there when the step is over, whatever it did before.
    Moves m = pull(is, {{3, 0, 0}, {0, 0, 5}}, wanted, {}, kStep);
    CHECK(distance(is.p + m.velocity * kStep, wanted.p) < 1e-5f && distance(m.spin * kStep, {0, 0.1f, 0}) < 1e-4f);
    // What is in a wound follows more slowly, and turns more slowly still.
    m = pull(is, {}, wanted, {0.5f}, kStep);
    CHECK(distance(m.velocity * kStep, (wanted.p - is.p) * 0.5f) < 1e-5f && distance(m.spin * kStep, {0, 0.025f, 0}) < 1e-4f);
    // A quarter of a degree is turned at half the speed.
    const float little = 0.25f * kDegToRad;
    m = pull(is, {}, {is.p, axis_angle({0, 1, 0}, 0.4f + little)}, {}, kStep);
    CHECK(std::fabs(m.spin.y * kStep - little / 2) < little * 0.02f);
    // A bare hand turns all the way at once (HandCollider.ExecuteFixedUpdate).
    m = pull(is, {}, {is.p, axis_angle({0, 1, 0}, 0.4f + little)}, {1, 10000, 10000, false}, kStep);
    CHECK(std::fabs(m.spin.y * kStep - little) < little * 0.02f);
    // It has no more strength than the game gives it.
    m = pull(is, {{0, 0, 2}, {}}, {{1, 1, 5}, is.q}, {1, 200, 200}, kStep);
    CHECK(std::fabs(m.velocity.z - (2 + 200 * kStep)) < 1e-3f);
}

TEST(Pull_ItsGripIsBroughtIntoThePalm) {
    // He holds a sledge by its end, and somebody keeps it from being turned as he wants it. The game brings the grip into his palm and lets it turn round that (InteractionHand.
    // TargetItemPosition: the palm less where the grip is now). Its origin has a long way to go meanwhile, and going there would be a blow of its own.
    const Vec3 grip{0, 0, -0.3f};
    const Pose wanted{{1, 1, 1}, {}}, twisted{{1.3f, 1, 0.7f}, axis_angle({0, 1, 0}, kPi / 2)};
    CHECK(distance(wanted.point(grip), {1, 1, 0.7f}) < 1e-5f && distance(twisted.point(grip), {1, 1, 0.7f}) < 1e-5f);
    const Moves m = pull(twisted, {}, wanted, {}, kStep, grip);
    CHECK_MSG(length(m.velocity) < 1e-3f, "the hand is where it is to be, and it is pulled with %.1f m/s", double(length(m.velocity)));
    CHECK(length(m.spin) > 50);
}

TEST(Law_WhoStandsIsStruckWhereHeStands) {
    World w({{.at = {0, 0, 6}}});
    w.hand = [](World& g) { return before(g.seen.of[0][puppet::kTorso].p, 0.05f + 0.2f * float(std::sin(g.t))); };
    settle(w);
    float most = 0, aside = 0;
    w.after = [&](World& g) { most = std::max(most, g.off(0)), aside = std::max(aside, length(g.law.aside())); };
    w.run(4);
    CHECK_MSG(most < 0.01f && aside < 0.001f, "off %.3f, aside %.3f", double(most), double(aside));
}

// He walks, runs, turns round, and the hand strikes at what it sees: at the host it is the same place on him.
TEST(Law_WhoGoesIsStruckWhereHeWasSeen) {
    for (const float speed : {1.4f, 3.5f}) {
        World w({{.at = {-6, 0, 6}, .lives = [=](Enemy& e, double) { e.walk({speed, 0, 0}); }}});
        w.hand = [](World& g) { return before(g.seen.of[0][puppet::kTorso].p, 0.05f); };
        settle(w);
        float most = 0, aside = 0;
        w.after = [&](World& g) { most = std::max(most, g.off(0)), aside = std::max(aside, length(g.law.aside())); };
        w.run(3);
        std::printf("    %.1f m/s: %.1f mm beside where he saw it, %.2f m beside his hand\n", double(speed), double(most * 1000), double(aside));
        CHECK_MSG(most < 0.02f, "at %.1f m/s it is off by %.3f", double(speed), double(most));
        CHECK(aside > 0.05f * speed);  // else this shows nothing
    }
}

// Every twentieth packet is lost, and with other dice each time: when one is missing the hand goes on, and so does what it has seen.
TEST(Law_WhatIsLostMovesNothing) {
    for (const float speed : {1.4f, 3.5f}) {
        float most = 0;
        for (u64 seed = 1; seed <= 12; seed++) {
            World w({{.at = {-9, 0, 6}, .lives = [=](Enemy& e, double) { e.walk({speed, 0, 0}); }}}, {0.04, 0.012, 0.05}, seed * 10);
            w.hand = [](World& g) { return before(g.seen.of[0][puppet::kTorso].p, 0.05f); };
            settle(w);
            w.after = [&](World& g) { most = std::max(most, g.off(0)); };
            w.run(3);
        }
        std::printf("    %.1f m/s: at worst %.1f mm beside where he saw it\n", double(speed), double(most * 1000));
        CHECK_MSG(most < 0.01f * speed, "at %.1f m/s it is off by %.3f", double(speed), double(most));
    }
}

// He turns, and the skin before the point goes to the side. The weapon goes along, but it does not turn.
TEST(Law_TheWeaponKeepsItsTurn) {
    World w({{.at = {0, 0, 6}, .lives = [](Enemy& e, double) { e.turned += 4 * kStep; }}});
    w.hand = [](World& g) { return Pose{g.seen.of[0][puppet::kTorso].p + Vec3{0.1f, 0, -1.1f}, axis_angle({0, 0, 1}, 0.7f)}; };
    settle(w);
    float turned = 0, aside = 0;
    w.after = [&](World& g) { turned = std::max(turned, angle_between(g.copy.q, g.wish.place.q)), aside = std::max(aside, length(g.law.aside())); };
    w.run(2);
    CHECK(turned < 0.001f);
    CHECK(aside > 0.02f && aside < 0.35f);
}

// Struck, he is thrown back. The hand of whoever plays alone does not go with him, and neither does this one: else nobody would be pushed.
TEST(Law_WhomItHasMetItPushes) {
    double struck = -1;
    World w({{.at = {-2, 0, 6}, .lives = [&](Enemy& e, double t) {
        if (struck < 0) return e.walk({0.6f, 0, 0});
        if (t - struck < 0.3) e.thrown({0, 0, 5});
    }}});
    Vec3 at;
    w.hand = [&](World& g) { return struck < 0 ? before(at = g.seen.of[0][puppet::kTorso].p, 0.0f) : before(at, 0.0f); };
    settle(w);
    const Vec3 was = w.law.aside();
    w.all[0].touched = true, struck = w.t;
    CHECK(length(was) > 0.03f);
    float most = 0, jump = 0;
    Vec3 last = was;
    w.after = [&](World& g) {
        most = std::max(most, g.law.aside().z), jump = std::max(jump, distance(g.law.aside(), last)), last = g.law.aside();
        g.all[0].touched = g.t < struck + 0.05;  // the contact is over soon, and it has met him all the same
    };
    w.run(2);
    CHECK(w.chest(0).z > 7.4f);
    CHECK(w.law.has_met(1));
    CHECK_MSG(most < 0.03f, "the hand has gone with him, by %.2f m", double(most));
    CHECK_MSG(jump < 0.012f, "it has leapt by %.3f m", double(jump));   // he had walked, and that way is let go of evenly
    CHECK(length(w.law.aside()) < 0.01f);
}

// He walks on with the blade in him: the hand that goes along with what it sees is where it was seen, as if both were in one game.
TEST(Law_WhoWalksOnWithTheBladeInHim) {
    World w({{.at = {-6, 0, 6}, .lives = [](Enemy& e, double) { e.walk({1.4f, 0, 0}); }}});
    w.hand = [](World& g) { return before(g.seen.of[0][puppet::kTorso].p, -0.1f); };
    settle(w);
    w.all[0].touched = w.all[0].in = true;
    float most = 0;
    w.after = [&](World& g) { most = std::max(most, g.off(0)); };
    w.run(4);
    CHECK_MSG(most < 0.01f, "off by %.3f", double(most));  // a step of him is 19 mm
}

// A blade that is in him has met him, also when nothing touches him any more: while it is in, the game lets the two pass through each other.
TEST(Law_ABladeInHimHasMetHim) {
    double struck = -1;
    World w({{.at = {0, 0, 6}, .lives = [&](Enemy& e, double t) { if (struck > 0 && t - struck < 0.3) e.thrown({0, 0, 3}); }}});
    w.hand = [](World&) { return before({0, 1, 6}, -0.1f); };
    settle(w);
    w.all[0].in = true, struck = w.t;
    float most = 0;
    w.after = [&](World& g) { most = std::max(most, length(g.law.aside())); };
    w.run(1);
    CHECK(w.law.has_met(1));
    CHECK_MSG(most < 0.01f, "the hand has gone with him, by %.2f m", double(most));
}

// He goes up with the blade in him. Of the way of his legs only what is level counts.
TEST(Law_LegsGoLevel) {
    World w({{.at = {0, 0, 6}, .in = true, .lives = [](Enemy& e, double) { e.walk({0, 0.8f, 0.8f}); }}});
    w.hand = [](World& g) { return before(g.seen.of[0][puppet::kTorso].p, -0.1f); };
    settle(w);
    w.after = [](World& g) { CHECK(std::fabs(g.law.aside().y) < 1e-4f && g.law.aside().z > 0.05f); };
    w.run(1);
}

// Who is down has no legs that walk, although the game takes his root along with him.
TEST(Law_WhoLiesThereDoesNotWalk) {
    World w({{.at = {0, 0, 6}, .limp = true, .touched = true, .lives = [](Enemy& e, double) { e.walk({0, 0, 1}); }}});
    const Pose still{{0, 0.9f, 5.6f}, {}};
    w.hand = [&](World&) { return still; };
    settle(w);
    float most = 0;
    w.after = [&](World& g) { most = std::max(most, length(g.law.aside())); };
    w.run(1);
    CHECK_MSG(most < 0.01f, "%.3f", double(most));
}

// One slash through two who stand side by side, and the second one comes running. Where the blade meets him he is where he was seen.
TEST(Law_TwoOfWhomOneRuns) {
    for (const bool first_runs : {false, true}) {
        double begins = -1;
        const auto runs = [&](Enemy& e, double t) { if (begins > 0 && t > begins) e.walk({0, 0, -3.5f}); };
        World w({{.id = 1, .at = {-0.3f, 0, first_runs ? 8.6f : 6}}, {.id = 2, .at = {0.3f, 0, first_runs ? 6 : 8.6f}}});
        w.all[first_runs ? 0 : 1].lives = runs;
        // From the left to the right at five metres a second, level, a metre before those who stand; the blade reaches 0.2 m behind their middle.
        double cut = -1;
        w.hand = [&](World& g) {
            const float x = cut < 0 ? -1.3f : std::min(-1.3f + 5 * float(g.t - cut), 1.3f);
            const Vec3 runner = g.seen.of[first_runs ? 0 : 1][puppet::kTorso].p;
            if (cut < 0 && begins > 0 && runner.z < (first_runs ? 6.75f : 7.05f)) cut = g.t;
            return Pose{{x, 0.95f, 5.2f}, {}};
        };
        settle(w);
        begins = w.t;
        std::array<float, 2> off{9, 9};
        std::array<bool, 2> met{};
        w.after = [&](World& g) {
            for (size_t e = 0; e < 2; e++) {
                // The moment in which it passes his middle, as the guest sees it.
                if (!met[e] && g.as_seen(e).x > -0.16f) met[e] = true, off[e] = g.off(e), g.all[e].touched = true;
            }
        };
        w.run(3);
        REQUIRE(met[0] && met[1]);
        std::printf("    the %s one runs: beside the first by %.0f mm, beside the second by %.0f\n", first_runs ? "first" : "second", double(off[0] * 1000), double(off[1] * 1000));
        CHECK_MSG(off[0] < 0.08f, "the first one: %.3f", double(off[0]));
        CHECK_MSG(off[1] < 0.12f, "the second one: %.3f", double(off[1]));
    }
}

// In the middle between two it is on its way to one of them, and it is he who counts.
TEST(Law_OfTwoHeCountsToWhomItComes) {
    for (const int to : {0, 1}) {
        World w({{.id = 1, .at = {-1.2f, 0, 4}, .lives = [](Enemy& e, double) { e.walk({0, 0, 0.4f}); }}, {.id = 2, .at = {1.2f, 0, 6}, .lives = [](Enemy& e, double) { e.walk({0, 0, -0.4f}); }}});
        double begins = -1;
        const float way = to ? 1.0f : -1.0f;
        w.hand = [&](World& g) { return Pose{{begins < 0 ? -0.6f * way : way * std::min(-0.6f + 3 * float(g.t - begins), 0.9f), 0.95f, 4.5f}, {}}; };
        settle(w);
        begins = w.t;
        float share = -9;
        w.after = [&](World& g) {
            const float a = nearest(g.records[0].then(g.wish.saw), g.wish.place, g.boxes).gap, b = nearest(g.records[1].then(g.wish.saw), g.wish.place, g.boxes).gap;
            // Both walk towards the other one's side: by which of them it goes says the way.
            const float his = (g.records[size_t(to)].newest().legs - g.records[size_t(to)].then(g.wish.saw).legs).z;
            if (std::fabs(a - b) < 0.05f) share = g.law.aside().z / his;
        };
        w.run(1);
        CHECK_MSG(share > 0.75f, "%.2f of his way", double(share));
    }
}

// With a blade in one of them it is his alone: who runs past beside him does not draw it out.
TEST(Law_ABladeInOneDoesNotHeedTheOthers) {
    World w({{.id = 1, .at = {0, 0, 6}, .touched = true, .in = true}, {.id = 2, .at = {-0.33f, 0, 3}, .lives = [](Enemy& e, double t) { if (t > 103) e.walk({0, 0, 3.5f}); }}});
    w.hand = [](World& g) { return before(g.seen.of[0][puppet::kTorso].p, -0.1f); };
    settle(w);
    float most = 0, nearest_ = 9;
    w.after = [&](World& g) { most = std::max(most, g.off(0)), nearest_ = std::min(nearest_, nearest(g.records[1].newest(), g.copy, g.boxes).gap); };
    w.run(3);
    CHECK(nearest_ < 0.25f);  // else he was never near
    CHECK_MSG(most < 0.01f, "off by %.3f", double(most));
}

// He turns by stick with the knife in somebody: the game puts the knife round at once.
TEST(Law_ALeapIsNoWay) {
    World w({{.at = {-3, 0, 6}, .in = true, .lives = [](Enemy& e, double) { e.walk({0.7f, 0, 0}); }}});
    double turned = -1;
    const auto round = [](const Pose& p) { return Pose{{p.p.z - 6 + p.p.x, p.p.y, 6 - 0.7f * (p.p.z - 6)}, axis_angle({0, 1, 0}, 0.8f) * p.q}; };
    w.hand = [&](World& g) {
        const Pose is = before(g.seen.of[0][puppet::kTorso].p, -0.1f);
        if (turned > 0 && g.t >= turned) {
            if (g.leaps == 0) g.leaps = 1, g.leap = {is, round(is)};
            return round(is);
        }
        return is;
    };
    settle(w);
    turned = w.t + 0.2;
    int leaps = 0, since = -1, between = 0;
    Pose old_, was = w.copy;
    w.after = [&](World& g) {
        if (g.leapt) {
            leaps++, since = 0, old_ = was;
            const Vec3 a = g.law.aside();
            // With whatever hangs on it, beside the hand by as much as before.
            CHECK(distance(g.leapt->from.p, g.wish.leap->from.p + a) < 1e-4f && distance(g.leapt->to.p, g.wish.leap->to.p + a) < 1e-4f);
            CHECK(length(a) > 0.03f);
        } else if (since >= 0) {
            since++;
        }
        if (since == 0) CHECK_MSG(distance(g.copy.p, old_.p) > 0.5f, "the hand does not come after it");
        const float to_old = distance(g.copy.p, before(g.chest(0), -0.1f).p), to_new = distance(g.copy.p, round(before(g.chest(0), -0.1f)).p);
        between += to_old > 0.15f && to_new > 0.15f;
        was = g.copy;
    };
    w.run(1.5);
    CHECK_EQ(leaps, 1);
    CHECK_EQ(between, 0);
    // Who has not heard from where to where knows that it was one.
    Law law;
    const Record& r = w.records[0];
    Wish a = w.wish, b = a;
    a.leap.reset(), b.leap.reset(), b.leaps++, b.place.p.x += 1;
    const Near n{1, &r, {}, false, false};
    law.step(a, w.boxes, {&n, 1}, kStep);
    const auto s = law.leap(b);
    CHECK(s && std::fabs(distance(s->from.p, s->to.p) - 1) < 0.02f);
    CHECK(!law.leap(b));
}

// He turns and opens his hand in the same moment: it flies from where he is now.
TEST(Law_HeTurnsAndThrows) {
    Law law;
    Wish w;
    w.place.p = {0, 1, 0};
    law.step(w, {}, {}, kStep);
    w.leaps++, w.place.p = {3, 1, 0};
    CHECK(distance(law.step(w, {}, {}, kStep).p, {0, 1, 0}) < 0.001f);  // in his hand it waits
    w.held = false, w.velocity = {0, 0, 5};
    CHECK(distance(law.step(w, {}, {}, kStep).p, {3, 1, 0}) < 0.001f);
}

// He turns twice, and what told of the first turn is lost. The game moves the thing by the way from the one place to the other, so it has to be the way of both.
TEST(Law_TwoLeapsOfWhichOneIsHeard) {
    for (const bool wraps : {false, true}) {
        Law law;
        Wish w;
        w.place.p = {0, 1, 0}, w.leaps = wraps ? 255 : 7;
        law.step(w, {}, {}, kStep);
        const Pose is = law.step(w, {}, {}, kStep);
        w.leaps = u8(w.leaps + 2), w.place = {{5, 1, 5}, axis_angle({0, 1, 0}, 1.2f)}, w.leap = {{{5, 1, 0}, {}}, w.place};
        const auto s = law.leap(w);
        REQUIRE(s.has_value());
        CHECK(law.step(w, {}, {}, kStep) == w.place);
        const Pose then = s->to * inverse(s->from) * is;
        CHECK_MSG(distance(then.p, w.place.p) < 0.001f && angle_between(then.q, w.place.q) < 0.001f, "it is put %.1f m beside the hand", double(distance(then.p, w.place.p)));
        // And once more. Nobody asks in time: it waits where it was.
        w.leaps = u8(w.leaps + 1), w.place.p = {9, 1, 5}, w.leap.reset();
        CHECK(distance(law.step(w, {}, {}, kStep).p, then.p) < 0.001f);
        const auto again = law.leap(w);
        REQUIRE(again.has_value());
        CHECK_MSG(distance(again->from.p, then.p) < 0.001f && distance(again->to.p, w.place.p) < 0.001f, "the second time it leaps from %.1f m beside where it is", double(distance(again->from.p, then.p)));
        CHECK(law.step(w, {}, {}, kStep) == w.place);
    }
}

// He walks with the blade in him, and one after the other a dozen others come by: whoever is near is known for as long as he is.
TEST(Law_ManyComeByWithTheBladeInOne) {
    Law law;
    std::vector<Record> all(13);
    Wish w;
    w.place.p = {0, 1, 0};
    const std::vector<Box> boxes{{{{0, 0, 0.3f}, {}}, {0.02f, 0.02f, 0.3f}}};
    float jump = 0;
    Vec3 last;
    for (int n = 0; n < 72 * 14; n++) {
        const double t = n / 72.0;
        std::vector<Near> near_;
        for (size_t i = 0; i < all.size(); i++) {
            Stand s;
            s.time = 10 + t, s.links = puppet::standing_links();
            s.legs = {float(t) * 0.8f + (i ? 0.9f : 0.0f), 0, i ? 0.6f : 0.5f};
            for (Pose& l : s.links) l.p += s.legs;
            all[i].add(s);
            // Number i is there from second i on, for a second.
            if (i == 0 || (t > double(i) && t < double(i) + 1)) near_.push_back({rep::EntityId(i + 1), &all[i], {}, i == 0 && n < 144, i == 0});
        }
        w.place.p.x = float(t - 0.1) * 0.8f, w.saw = 10 + t - 0.1;
        law.step(w, boxes, near_, kStep);
        if (n > 144) jump = std::max(jump, distance(law.aside(), last));
        last = law.aside();
        CHECK(law.has_met(1));
    }
    CHECK_MSG(jump < 0.002f, "the wanted place has leapt by %.3f m", double(jump));
}

// Numbers that are some and mean nothing: a place at the end of the world, a moment that never was.
TEST(Law_WhatMeansNothingBreaksNothing) {
    Law law;
    Record r;
    Stand s;
    s.links = puppet::standing_links();
    for (int i = 0; i < 20; i++) s.time = 10 + i / 72.0, r.add(s);
    const Near he{1, &r, {}, false, false};
    const Box box{{{0, 0, 0.3f}, {}}, {0.02f, 0.02f, 0.3f}};
    for (const Vec3 at : {Vec3{1e5f, 0, 0}, Vec3{-130000, 5, 99}, Vec3{}})
        for (const double saw : {-1e9, 0.0, 10.1, 1e12}) {
            Wish w;
            w.place.p = at, w.saw = saw, w.leaps++;
            law.leap(w);
            CHECK(finite(law.step(w, {&box, 1}, {&he, 1}, kStep)) && length(law.aside()) < 0.001f);
        }
}

// Nobody near, nothing left of him, more than there is room for: it goes where the hand wants it, and nothing breaks.
TEST(Law_NobodyAndTooMany) {
    Law law;
    Wish w;
    w.place.p = {1, 2, 3};
    CHECK(law.step(w, {}, {}, kStep) == w.place);
    std::vector<Record> all(12);
    std::vector<Near> near_;
    for (size_t i = 0; i < all.size(); i++) {
        Stand s;
        s.time = 1;
        for (Pose& l : s.links) l.p = {float(i), 2, 3};
        s.gone = {i == 0, i == 0, i == 0, i == 0};
        all[i].add(s);
        near_.push_back({rep::EntityId(i + 1), &all[i], {}, true, false});
    }
    for (int i = 0; i < 50; i++) CHECK(finite(law.step(w, {}, near_, kStep)));
    CHECK(!law.has_met(1) && law.has_met(2));
    law.begins();
    CHECK(!law.has_met(2));
}
