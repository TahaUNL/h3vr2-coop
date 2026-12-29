// Another player as he is shown here, from his streams over good and bad networks.
#include <functional>
#include <map>

#include "game/bodies/playback.hpp"
#include "game/bodies/sampler.hpp"
#include "stream.hpp"

namespace coop::bodies {

namespace {

/// Things that move on their own: item 7 is a gun.
struct FakeThings : Things {
    std::map<rep::EntityId, std::function<bool(Pose&)>> items;
    bool shown_at(rep::EntityId item, rep::PeerId, Pose& out) override {
        const auto i = items.find(item);
        return i != items.end() && i->second(out);
    }
};

enum { kBody, kHand0, kHand1, kFingers0, kFingers1, kGun };

/// He, as he really is at a moment.
using Script = std::function<local::Player(double)>;

local::Player standing(Vec3 feet, float yaw = 0) {
    local::Player me;
    me.there = me.alive = true;
    me.rig = 1;
    const Quat facing = turn(kY, yaw);
    me.eyes = {feet + kY * 1.65f, facing};
    me.feet = feet;
    me.room_floor = feet.y;
    me.yaw = yaw * kDegToRad;
    for (int h = 0; h < 2; h++) {
        me.hand[h].wrist = {feet + facing * Vec3{h ? 0.25f : -0.25f, 1.2f, 0.35f}, facing};
        me.hand[h].fingers_known = true;
    }
    return me;
}

/// Walks a round, looks about, waves his hands, crouches and jumps.
local::Player busy(double time) {
    const float t = float(time);
    const Vec3 feet{4 * std::sin(t * 0.5f), 0.3f * std::max(0.0f, std::sin(t * 1.7f)), 4 * std::cos(t * 0.5f)};
    local::Player me = standing(feet, 40 * std::sin(t * 0.8f));
    me.eyes.p.y += 0.35f * std::sin(t * 1.1f) - 0.35f;
    me.eyes.q = me.eyes.q * look(30 * std::sin(t * 2.3f), 20 + 25 * std::sin(t * 1.9f), 8 * std::sin(t));
    for (int h = 0; h < 2; h++) {
        const float phase = t * 5 + float(h) * 2;
        me.hand[h].wrist.p += Vec3{0.12f * std::sin(phase), 0.18f * std::cos(phase * 0.8f), 0.15f * std::sin(phase * 1.2f)};
        me.hand[h].wrist.q = me.hand[h].wrist.q * look(40 * std::sin(phase), 30 * std::cos(phase), 0);
        for (Quat& q : me.hand[h].fingers) q = turn(kX, 45 + 45 * std::sin(t * 6 + float(h)));
    }
    return me;
}

struct Session {
    StreamPath net;
    Playback playback;
    Picture picture;
    FakeThings things;
    Sampler sampler;
    double clock_difference = -1234.5;  // my clock minus his
    double now = 0;
    u8 life = 1;
    bool shown = false, drawn = true;
    int frame = 0;
    // What is moved by hand in the tests.
    std::function<void(double, Sampler::Grip (&)[2])> grips = [](double, Sampler::Grip (&)[2]) {};
    std::function<Pose(double)> gun;
    rep::Track<Pose> gun_track;
    double newest_body = 0;  // time of the newest sample that has arrived

    Session(u64 seed, const Path& path) : net(seed, path) {}

    /// The moment of his that is shown now.
    double shown_time() const { return net.clock.playback().time + clock_difference; }

    void step(const Script& script, u8 his_life = 1) {
        constexpr double dt = 1.0 / 72;
        now += dt;
        const double his = now - clock_difference;
        const local::Player him = script(now);
        sampler.watch(him, float(dt));
        if (++frame % 2 == 0) {
            Sampler::Grip g[2];
            grips(now, g);
            const Sampler::Sample& s = sampler.take(him, g, his_life, his);
            net.set(kBody, encoded(s.body), his);
            for (int h = 0; h < 2; h++) {
                net.set(kHand0 + h, encoded(s.hand[h]), his);
                if (s.fingers_changed[h]) net.set(kFingers0 + h, encoded(s.fingers[h]), his);
            }
            if (gun) {
                BodySample carrier;  // any pose with the precision of a pose
                carrier.eyes = gun(now);
                net.set(kGun, encoded(carrier), his);
            }
            net.send(now);
        }
        net.receive(now, [&](int field, Bytes bytes, double time) {
            BodySample body;
            HandSample hand;
            local::Fingers fingers;
            if (field == kBody && read(bytes, body)) {
                playback.body(time, body);
                newest_body = std::max(newest_body, time);
            }
            if ((field == kHand0 || field == kHand1) && read(bytes, hand)) playback.hand(field - kHand0, time, hand);
            if ((field == kFingers0 || field == kFingers1) && read(bytes, fingers)) playback.fingers(field - kFingers0, time, fingers);
            if (field == kGun && read(bytes, body)) gun_track.push(time, body.eyes);
        });
        if (drawn) shown = playback.show(net.clock.playback(), life, 2, things, float(dt), picture);
    }
};

/// How fast his eyes and his right hand are, looked up.
class Speeds {
public:
    Speeds(const Script& script, double until) {
        local::Player before = script(0);
        for (int i = 1; double(i) * kStep < until; i++) {
            const local::Player now = script(double(i) * kStep);
            eyes.push_back(distance(now.eyes.p, before.eyes.p) / float(kStep));
            hand.push_back(distance(now.hand[1].wrist.p, before.hand[1].wrist.p) / float(kStep));
            before = now;
        }
    }
    static float top(const std::vector<float>& speeds, double from, double to) {
        float most = 0;
        for (size_t i = size_t(std::max(from, 0.0) / kStep); i < speeds.size() && double(i) * kStep < to; i++) most = std::max(most, speeds[i]);
        return most;
    }
    std::vector<float> eyes, hand;

private:
    static constexpr double kStep = 0.005;
};

const Path kHome{0.006, 0.006, 0.005};
const Path kInternet{0.05, 0.02, 0.02, 0.01, 0.01, 0.06};
const Path kBad{0.15, 0.03, 0.1, 0.05, 0.03, 0.12};

}  // namespace

TEST(Playback_IsWhereHeWas) {
    struct Case {
        const char* name;
        Path path;
        float eyes, wrist, degrees;  // most of 99 of 100 frames
    };
    for (const Case& c : {Case{"home", kHome, 0.0035f, 0.008f, 1.0f}, Case{"internet", kInternet, 0.004f, 0.015f, 2.0f}, Case{"bad", kBad, 0.02f, 0.06f, 8.0f}}) {
        Session s{7, c.path};
        std::vector<float> eyes, wrists, turns, fingers;
        for (int i = 0; i < 72 * 60; i++) {
            s.step(busy);
            if (s.now < 3) continue;
            CHECK(s.shown);
            const local::Player him = busy(s.shown_time()), a_little_earlier = busy(s.shown_time() - rep::kNetworkTick);
            eyes.push_back(distance(s.picture.eyes.p, him.eyes.p));
            turns.push_back(degrees_between(s.picture.eyes.q, him.eyes.q));
            for (int h = 0; h < 2; h++) wrists.push_back(distance(s.picture.wrist[h].p, him.hand[h].wrist.p));
            fingers.push_back(most_turned(s.picture.fingers[0], a_little_earlier.hand[0].fingers));
            CHECK(std::fabs(s.picture.feet.y - him.feet.y) < 0.12f);
        }
        const auto usual = [](std::vector<float>& v) {
            std::sort(v.begin(), v.end());
            return v[v.size() * 99 / 100];
        };
        CHECK_MSG(usual(eyes) < c.eyes, "%s: eyes %.4f m off", c.name, usual(eyes));
        CHECK_MSG(usual(wrists) < c.wrist, "%s: wrists %.4f m off", c.name, usual(wrists));
        CHECK_MSG(usual(turns) < c.degrees, "%s: head %.2f degrees off", c.name, usual(turns));
        CHECK_MSG(usual(fingers) < 15 + 2 * c.degrees, "%s: fingers %.2f degrees off", c.name, usual(fingers));
    }
}

// Whatever the network does: in one frame nothing moves much further than he has moved in that time. After a pause he
// glides to his place, and that is the only thing that can be quicker.
TEST(Playback_NoJumpsLargerThanTheMovement) {
    const Speeds speeds{busy, 41};
#ifdef _DEBUG
    constexpr u64 kSeeds = 2;
#else
    constexpr u64 kSeeds = 8;
#endif
    for (const Path& path : {kHome, kInternet, kBad})
        for (u64 seed = 1; seed <= kSeeds; seed++) {
            Session s{seed, path};
            Picture before;
            double shown_before = 0, glides_until = 0;
            float worst = 0, quickest = 0;
            for (int i = 0; i < 72 * 40; i++) {
                s.step(busy);
                const double shown = s.shown_time();
                if (s.net.clock.playback().time > s.newest_body) glides_until = s.now + 0.35;
                if (s.now > 3) {
                    CHECK(!s.picture.jumped);
                    const double from = std::min(shown_before, shown) - 0.2, to = std::max(shown_before, shown) + 0.1;
                    const float passed = std::max(float(shown - shown_before), 1.0f / 72);
                    const auto judge = [&](Vec3 a, Vec3 b, const std::vector<float>& he) {
                        const float most = Speeds::top(he, from, to);
                        if (s.now > glides_until) worst = std::max(worst, distance(a, b) / (most * passed + 0.001f));
                        quickest = std::max(quickest, distance(a, b) / passed - most);
                    };
                    judge(before.eyes.p, s.picture.eyes.p, speeds.eyes);
                    judge(before.wrist[1].p, s.picture.wrist[1].p, speeds.hand);
                }
                before = s.picture;
                shown_before = shown;
            }
            // A curve through its samples is up to twice as quick at its ends as on the whole.
            CHECK_MSG(worst < 1.6f, "seed %d, %.0f ms: %.2f times the true movement", int(seed), path.latency * 1000, worst);
            CHECK_MSG(quickest < (path.loss < 0.05 ? 1.5f : 4.0f), "seed %d, %.0f ms: %.2f m/s faster than he", int(seed), path.latency * 1000, quickest);
        }
}

// A wireless network that stops for a moment now and then, while he walks past.
TEST(Playback_PausesOfTheNetworkAreNotSeen) {
#ifdef _DEBUG
    constexpr u64 kSeeds = 3;
#else
    constexpr u64 kSeeds = 15;
#endif
    constexpr float kWalks = 1.5f;
    const Script walk = [](double t) {
        local::Player me = standing({kWalks * float(t), 0, 0}, 90);
        me.hand[1].wrist.p.y += 0.3f * std::sin(float(t) * 6);
        return me;
    };
    std::vector<float> speeds;
    for (u64 seed = 1; seed <= kSeeds; seed++) {
        Session s{seed, {0.01, 0.01, 0.01}};
        Random random{seed * 77};
        double out_until = 0;
        Picture before;
        for (int i = 0; i < 72 * 60; i++) {
            if (s.now > out_until && random.chance(0.01)) {
                out_until = s.now + random.between(0.05, 0.25);
                s.net.path.outage_from = s.now;
                s.net.path.outage_until = out_until;
            }
            s.step(walk);
            if (s.now > 3) {
                CHECK(!s.picture.jumped);
                const float along = (s.picture.eyes.p.x - before.eyes.p.x) * 72;
                speeds.push_back(along);
                CHECK_MSG(along > -0.3f, "seed %d, %.2f s: %.2f m/s backwards", int(seed), s.now, along);
                // His hands are where hands are, also while he glides.
                const float ahead = s.picture.wrist[1].p.x - s.picture.eyes.p.x, down = s.picture.eyes.p.y - s.picture.wrist[1].p.y;
                CHECK_MSG(std::fabs(ahead - 0.35f) < 0.12f && std::fabs(down - 0.45f) < 0.45f, "seed %d, %.2f s: his hand is %.2f m ahead of him, %.2f m down", int(seed), s.now, ahead, down);
                CHECK_MSG(distance(before.wrist[1].p, s.picture.wrist[1].p) < 0.12f, "seed %d, %.2f s: his hand jumps by %.2f m", int(seed), s.now, distance(before.wrist[1].p, s.picture.wrist[1].p));
            }
            before = s.picture;
        }
    }
    std::sort(speeds.begin(), speeds.end());
    CHECK_MSG(speeds.back() < 6.5f, "%.1f m/s at most", speeds.back());
    CHECK_MSG(speeds[speeds.size() * 99 / 100] < 3.5f, "%.1f m/s in one of a hundred frames", speeds[speeds.size() * 99 / 100]);
}

// He was not drawn for a while (something about him had failed, or this machine stood still): then he is where he is.
TEST(Playback_ComesBackWhereHeIs) {
    for (bool pause_of_the_network : {false, true}) {
        Path path = kHome;
        if (pause_of_the_network) path.outage_from = 4.9, path.outage_until = 5.5;
        Session s{5, path};
        const Script walk = [](double t) { return standing({float(t) * 0.5f, 0, 0}); };
        while (s.now < 5) s.step(walk);
        const Picture before = s.picture;
        s.drawn = false;
        while (s.now < 7) s.step(walk);
        CHECK(near(s.picture.eyes.p, before.eyes.p));
        s.drawn = true;
        s.step(walk);
        CHECK(s.shown && s.picture.jumped);
        CHECK_MSG(distance(s.picture.eyes.p, walk(s.shown_time()).eyes.p) < 0.01f, "%.2f m beside", distance(s.picture.eyes.p, walk(s.shown_time()).eyes.p));
    }
}

// Nothing is lost, he has only not moved for a while: then he starts when he starts.
TEST(Playback_RestIsNoPause) {
    const Script script = [](double t) {
        const float way = float(std::max(std::fmod(t, 3.0) - 2, 0.0)) * 2 + float(int(t / 3)) * 2;  // two seconds of rest, one of walking
        return standing({way, 0, 0});
    };
    Session s{4, kHome};
    float worst = 0;
    for (int i = 0; i < 72 * 30; i++) {
        s.step(script);
        if (s.now > 2) worst = std::max(worst, distance(s.picture.eyes.p, script(s.shown_time()).eyes.p));
    }
    CHECK_MSG(worst < 0.07f, "%.3f m beside his place", worst);
}

TEST(Playback_OutageIsAPauseAndNotAFlight) {
    Path path = kInternet;
    path.outage_from = 10;
    path.outage_until = 13;
    Session s{3, path};
    Vec3 last;
    float furthest = 0;
    for (int i = 0; i < 72 * 20; i++) {
        s.step(busy);
        if (s.now > 9.5 && s.now < 13) furthest = std::max(furthest, distance(s.picture.eyes.p, busy(9.9).eyes.p));
        if (s.now > 14.5) CHECK(distance(s.picture.eyes.p, busy(s.shown_time()).eyes.p) < 0.05f);
        last = s.picture.eyes.p;
    }
    CHECK_MSG(furthest < 1.2f, "%.2f m", furthest);
}

/// He has walked away while nothing was heard of him: he is somewhere else then, and does not fly there.
TEST(Playback_JumpsWhenHeIsFarAwayAfterASilence) {
    Path path = kHome;
    path.outage_from = 5;
    path.outage_until = 8;
    Session s{9, path};
    const Script walk = [](double t) { return standing({float(t) * 2, 0, 0}, 90); };
    while (s.now < 5) s.step(walk);
    int jumps = 0;
    while (s.now < 10) {
        const Vec3 before = s.picture.eyes.p;
        s.step(walk);
        jumps += s.picture.jumped;
        CHECK_MSG(s.picture.jumped || distance(before, s.picture.eyes.p) < 0.12f, "%.2f s: %.2f m in one frame", s.now, distance(before, s.picture.eyes.p));
        CHECK(distance(s.picture.wrist[1].p, s.picture.eyes.p) < 0.8f);
    }
    CHECK_EQ(jumps, 1);
    CHECK(distance(s.picture.eyes.p, walk(s.shown_time()).eyes.p) < 0.02f);
}

TEST(Playback_TeleportIsNotFlownThrough) {
    const Script script = [](double t) { return standing(t < 5 ? Vec3{float(t) * 0.5f, 0, 0} : Vec3{40 + float(t) * 0.5f, 6, -20}); };
    for (const Path& path : {kHome, kBad}) {
        Session s{5, path};
        int jumps = 0, between = 0;
        for (int i = 0; i < 72 * 8; i++) {
            s.step(script);
            if (s.now < 2) continue;
            jumps += s.picture.jumped;
            const float x = s.picture.eyes.p.x;
            between += x > 3 && x < 42;
            for (const Pose& wrist : s.picture.wrist) CHECK(distance(wrist.p, s.picture.eyes.p) < 1);  // the hands come along
        }
        CHECK_EQ(jumps, 1);
        CHECK_EQ(between, 0);
        CHECK(std::fabs(s.picture.eyes.p.x - (40 + 4)) < 0.4f);
    }
}

TEST(Playback_TurnsTheShortWay) {
    // His body turns round and round: past the back it goes from 180 to -180 degrees.
    const Script script = [](double t) { return standing({}, float(std::remainder(t * 90, 360))); };
    Session s{12, kHome};
    float before = 0;
    for (int i = 0; i < 72 * 10; i++) {
        s.step(script);
        const float turned = std::fabs(std::remainder(s.picture.yaw - before, 2 * kPi)) * kRadToDeg;
        if (s.now > 1) CHECK_MSG(turned < 2, "%.1f degrees in one frame", turned);
        before = s.picture.yaw;
    }
}

TEST(Playback_NothingOfTheLastLife) {
    Session s{6, kInternet};
    // Dies at 3 s, lies there, and starts again at 5 s somewhere else. The word of it can be quicker or slower
    // than the stream.
    const Script script = [](double t) { return standing(t < 5 ? Vec3{0, 0, 0} : Vec3{30, 0, 0}); };
    for (double word : {-0.06, 0.0, 0.06, 0.4}) {
        s = Session{6, kInternet};
        int shown_before = 0;
        for (int i = 0; i < 72 * 7; i++) {
            const double t = s.now;
            s.life = t < 5 + 0.05 + word ? 1 : 2;
            s.step(script, t < 5 ? 1 : 2);
            if (s.life == 2 && s.shown) {
                CHECK_MSG(s.picture.eyes.p.x > 29, "%.2f s after the word: shown at %.1f", t - 5.05 - word, s.picture.eyes.p.x);
                shown_before++;
            }
        }
        CHECK(shown_before > 72);
    }
}

// ---- hands on things

namespace {

/// A gun that he swings about, from `from` on; before that it lies on the floor.
Pose swung(double time, double from = 0) {
    const float t = float(time);
    if (time < from) return {{0.4f, 0.02f, 0.9f}, turn(kZ, 90)};
    return {{0.1f + 0.2f * std::sin(t * 3), 1.3f + 0.15f * std::cos(t * 4), 0.5f + 0.1f * std::sin(t * 5)}, look(50 * std::sin(t * 2.5f), 30 * std::sin(t * 3.5f), 20 * std::sin(t * 2))};
}
const Pose kGripPose{{0, -0.06f, -0.12f}, turn(kX, 15)};

}  // namespace

TEST(Playback_HandAndGunMoveAsOne) {
    for (const Path& path : {kHome, kBad}) {
        Session s{8, path};
        s.gun = [](double t) { return swung(t); };
        s.grips = [](double, Sampler::Grip (&g)[2]) { g[1] = {7, kGripPose}; };
        const Script script = [](double t) {
            local::Player me = standing({});
            me.hand[1].wrist = swung(t) * kGripPose;
            return me;
        };
        Pose drawn_gun;
        s.things.items[7] = [&](Pose& out) {
            if (s.gun_track.empty()) return false;
            out = drawn_gun = s.gun_track.at(s.net.clock.playback());
            return true;
        };
        for (int i = 0; i < 72 * 20; i++) {
            s.step(script);
            if (s.now < 2) continue;
            const Pose grip = relative(drawn_gun, s.picture.wrist[1]);
            CHECK_MSG(near(grip.p, kGripPose.p, 0.0007f) && near(grip.q, kGripPose.q, 0.1f), "%.4f m, %.2f degrees", distance(grip.p, kGripPose.p),
                      small_degrees(grip.q, kGripPose.q));
        }
    }
}

TEST(Playback_TakingAndLettingGoIsSmooth) {
    // Takes the gun from the floor at 3 s, puts it back at 6 s. The registry on this machine knows it a little
    // sooner or later than the stream.
    for (double word : {-0.05, 0.0, 0.05, 0.3}) {
        Session s{9, kInternet};
        const auto hand_at = [](double t) {
            const Pose rest = standing({}).hand[1].wrist, on_floor = swung(0, 1) * kGripPose;
            const float u = float(clamp01(float(t < 4.5 ? (t - 2) / 1 : (7 - t) / 1)));  // down within a second, and up again
            return lerp(rest, on_floor, u * u * (3 - 2 * u));
        };
        s.gun = [&](double) { return swung(0, 1); };
        s.grips = [&](double t, Sampler::Grip (&g)[2]) {
            if (t > 3 && t < 6) g[1] = {7, relative(swung(0, 1), hand_at(t))};
        };
        const Script script = [&](double t) {
            local::Player me = standing({});
            me.hand[1].wrist = hand_at(t);
            return me;
        };
        s.things.items[7] = [&](Pose& out) {
            out = swung(0, 1);
            return s.now > 3 + 0.05 + word && s.now < 6 + 0.05 + word;
        };
        Pose before;
        float worst = 0;
        for (int i = 0; i < 72 * 9; i++) {
            s.step(script);
            if (s.now > 1.5) worst = std::max(worst, distance(before.p, s.picture.wrist[1].p));
            before = s.picture.wrist[1];
        }
        // He moves up to 2 m/s, and the clock may run a fifth faster: 3.3 cm in a frame.
        CHECK_MSG(worst < 0.035f, "word %.2f s later: %.3f m in one frame", word, worst);
        CHECK(near(before.p, standing({}).hand[1].wrist.p, 0.002f));
    }
}

TEST(Playback_TakesAGunAtHisChest) {
    // From one hand into the other, in front of his chest, back and forth. Between two samples of which only one is
    // on the gun, each of them counts where it is.
    Session s{14, kHome};
    const Pose gun{{0.1f, 1.25f, 0.4f}, turn(kY, 70)};
    const auto holds = [](double t) { return std::fmod(t, 0.4) < 0.2; };
    s.grips = [&](double t, Sampler::Grip (&g)[2]) {
        if (holds(t)) g[1] = {7, relative(gun, standing({}).hand[1].wrist)};
    };
    s.things.items[7] = [&](Pose& out) {
        out = gun;
        return true;
    };
    float worst = 0;
    for (int i = 0; i < 72 * 6; i++) {
        s.step([](double) { return standing({}); });
        if (s.now > 1) worst = std::max(worst, distance(s.picture.wrist[1].p, standing({}).hand[1].wrist.p));
    }
    CHECK_MSG(worst < 0.002f, "%.3f m beside its place", worst);
}

TEST(Playback_HandNeverFliesToAThingThatIsNotHisYet) {
    // He pulls a gun into his hand that lies five metres away; for this machine it still lies there.
    Session s{10, kInternet};
    const Script script = [](double) { return standing({}); };
    bool his = false;
    s.grips = [](double t, Sampler::Grip (&g)[2]) {
        if (t > 2) g[1] = {7, kGripPose};
    };
    s.things.items[7] = [&](Pose& out) {
        out = {{0, 0, 5}, {}};
        return his;
    };
    for (int i = 0; i < 72 * 4; i++) {
        s.step(script);
        if (s.now < 1) continue;
        CHECK_MSG(distance(s.picture.wrist[1].p, standing({}).hand[1].wrist.p) < 0.01f, "%.2f m away", distance(s.picture.wrist[1].p, standing({}).hand[1].wrist.p));
        his = s.now > 3;  // it is his now, but the picture of it is still far away
    }
    // Then it is there.
    s.things.items[7] = [&](Pose& out) {
        out = standing({}).hand[1].wrist * inverse(kGripPose) * Pose{{0, 0.1f, 0}, {}};
        return true;
    };
    Vec3 before = s.picture.wrist[1].p;
    float worst = 0;
    for (int i = 0; i < 36; i++) {
        s.step(script);
        worst = std::max(worst, distance(before, s.picture.wrist[1].p));
        before = s.picture.wrist[1].p;
    }
    CHECK_MSG(worst < 0.04f, "%.3f m in one frame", worst);
    CHECK(near(before, (standing({}).hand[1].wrist * inverse(kGripPose) * Pose{{0, 0.1f, 0}, {}} * kGripPose).p, 0.001f));
}

TEST(Playback_UnknownHandsHangAtHisSides) {
    Playback playback;
    FakeThings things;
    Picture picture;
    BodySample body;
    body.eyes = {{1, 1.6f, 2}, turn(kY, 90)};
    body.yaw = kPi / 2;
    body.life = 1;
    CHECK(!playback.show({0.1, 0.1}, 1, 1, things, 0.01f, picture));
    playback.body(0.0, body);
    CHECK(playback.show({0.1, 0.1}, 1, 1, things, 0.01f, picture));
    CHECK(picture.jumped);
    CHECK(near(picture.wrist[1].p, body.eyes.p + turn(kY, 90) * Vec3{0.25f, -0.75f, 0.05f}, 1e-3f));
    CHECK(!playback.show({0.1, 0.1}, 2, 1, things, 0.01f, picture));  // another life
}

}  // namespace coop::bodies
