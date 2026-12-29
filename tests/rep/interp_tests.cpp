// What a player sees of a movement that has come over a bad way, against the movement as it was.
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

#include "net/random.hpp"
#include "rep/interp.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::rep;

namespace {

struct Way {
    double latency = 0.03, jitter = 0, loss = 0;
    // It stops for a moment now and then: so often a second, so long. What is sent then is lost or comes later.
    double pauses = 0, shortest = 0.05, longest = 0.25;
    bool keeps = false;
};

/// A sender with some things that move, a way, a viewer. All times are the viewer's; the sender's clock shows
/// `ahead` more. Like the registry he sends a frame in every network tick, if only an empty one, and once more what
/// was lost while it is still the newest value.
struct View {
    explicit View(Way w, u64 seed = 1) : way(w), random(seed) {}

    Way way;
    net::Random random;
    double ahead = 1000;
    double sender_frame = 1.0 / 72, viewer_frame = 1.0 / 90;

    struct Thing {
        std::function<double(double)> position = [](double t) { return 0.5 * std::sin(6 * t); };  // a hand that waves
        std::function<u32(double)> cut = [](double) { return 0u; };
        std::function<bool(double)> moves = [](double) { return true; };
        double interval = kNetworkTick;  // between two samples

        Track<Vec3> track;
        double shown = 0, speed = 0;
        double next_sample = 0, sampled = 0;
        double again_at = 1e9;  // it is known by then that the last sample was lost
        int newest = 0;
    };
    std::vector<Thing> things{1};
    Thing& thing() { return things[0]; }

    double now = 100;
    PlaybackClock clock;

    // What was seen of the first one since forget().
    int frames = 0, starved = 0;
    double worst = 0, sum = 0, behind = 0, slowest = 9, fastest = 0;
    std::vector<double> speeds;
    void forget() { frames = starved = 0, worst = sum = behind = 0, slowest = 9, fastest = 0, speeds.clear(); }
    double mean() const { return sum / frames; }

    /// True when a frame was shown.
    bool step() {
        if (next_frame_ > next_view_) return view();
        now = next_frame_;
        const double tick = std::max(next_tick_, now - sender_frame);
        next_frame_ += sender_frame;
        if (now + sender_frame / 2 < tick) return false;
        next_tick_ = tick + kNetworkTick;
        Frame f{now + way.latency + way.jitter * random.unit(), number_++, now + ahead, {}};
        for (size_t i = 0; i < things.size(); i++) {
            Thing& t = things[i];
            if (now + sender_frame / 2 >= t.next_sample && (t.moves(now) || t.sampled == 0)) {
                t.next_sample = std::max(t.next_sample + t.interval, now);
                t.sampled = now;
            } else if (now < t.again_at) {
                continue;
            }
            t.again_at = 1e9;
            f.samples.push_back({i, t.sampled + ahead, float(t.position(t.sampled)), t.cut(t.sampled), t.interval});
        }
        if (now >= out_until_ + 0.3 && random.chance(way.pauses * kNetworkTick)) out_until_ = now + random.between(way.shortest, way.longest);
        const bool out = now < out_until_;
        if (random.chance(way.loss) || (out && !way.keeps)) {
            for (const Sample& x : f.samples) things[x.thing].again_at = std::max(now, out_until_) + 2 * way.latency + way.jitter + 0.03;
            return false;
        }
        if (out) f.arrives += out_until_ - now;
        under_way_.push_back(f);
        return false;
    }
    void run(double seconds) {
        for (const double end = now + seconds; now < end;) step();
    }

private:
    struct Sample {
        size_t thing;
        double time;
        float value;
        u32 cut;
        double interval;
    };
    struct Frame {
        double arrives;
        int number;
        double time;
        std::vector<Sample> samples;
    };

    bool view() {
        now = next_view_;
        next_view_ += viewer_frame;
        std::ranges::stable_sort(under_way_, {}, &Frame::arrives);
        size_t done = 0;
        for (; done < under_way_.size() && under_way_[done].arrives <= now; done++) {
            const Frame& f = under_way_[done];
            // Like the registry: only the newest frame says how late it is.
            if (f.number > heard_) clock.heard(f.time, now), heard_ = f.number;
            clock.complete(f.time);
            for (const Sample& x : f.samples) {
                Thing& t = things[x.thing];
                if (f.number <= t.newest) continue;
                t.newest = f.number;
                t.track.push(x.time, {x.value, 0, 0}, x.cut, x.interval);
            }
        }
        under_way_.erase(under_way_.begin(), under_way_.begin() + std::ptrdiff_t(done));
        const double before = clock.playback().time;
        clock.advance(now);
        const Playback p = clock.playback();
        for (Thing& t : things) {
            if (t.track.empty()) return false;
            const double shown = double(t.track.at(p).x);
            t.speed = (shown - t.shown) / viewer_frame;
            t.shown = shown;
        }
        frames++;
        starved += p.time > p.newest;
        behind += now + ahead - p.time;
        const Thing& t = things[0];
        const double error = std::fabs(t.shown - t.position(p.time - ahead - std::max(t.interval - kNetworkTick, 0.0)));
        worst = std::max(worst, error);
        sum += error;
        speeds.push_back(t.speed);
        const double speed = (p.time - before) / viewer_frame;
        slowest = std::min(slowest, speed);
        fastest = std::max(fastest, speed);
        return true;
    }

    std::vector<Frame> under_way_;
    int number_ = 1, heard_ = 0;
    double next_frame_ = 100, next_view_ = 100.003, next_tick_ = 100, out_until_ = 0;
};

}  // namespace

TEST(Playback_IsEvenAndCloseOverAnyWay) {
    struct Case {
        Way way;
        double behind, starved, mean, worst, slowest;
    };
    for (const Case& c : {Case{{0.002, 0, 0}, 0.06, 0.001, 0.001, 0.004, 0.98}, Case{{0.03, 0.01, 0.01}, 0.11, 0.02, 0.001, 0.01, 0.95},
                          Case{{0.05, 0.03, 0.03}, 0.16, 0.02, 0.001, 0.02, 0.9}, Case{{0.08, 0.06, 0.1}, 0.26, 0.04, 0.002, 0.03, 0}}) {
        View v(c.way, 5);
        v.run(6);
        v.forget();
        v.run(60);
        std::printf("    %3.0f ms + %2.0f, loss %2.0f %%: %3.0f ms behind, %4.1f %% of the frames without a newer sample, off by %.1f mm on average, %.0f at most, speed %.2f to %.2f\n",
                    1000 * c.way.latency, 1000 * c.way.jitter, 100 * c.way.loss, 1000 * v.behind / v.frames, 100.0 * v.starved / v.frames, 1000 * v.mean(), 1000 * v.worst, v.slowest, v.fastest);
        CHECK(v.behind / v.frames <= c.behind);
        CHECK(double(v.starved) / v.frames <= c.starved);
        CHECK(v.mean() <= c.mean && v.worst <= c.worst);
        CHECK(v.slowest >= c.slowest && v.fastest <= 1.1);
    }
}

TEST(Playback_PausesOfTheNetworkAreNotSeen) {
    // He walks past, his gun in his hand. The network stops for 50 to 250 ms about every second.
    for (bool keeps : {false, true}) {
        View v({.latency = 0.01, .jitter = 0.01, .loss = 0.01, .pauses = 1, .keeps = keeps}, 7);
        v.things.resize(2);
        v.things[0].position = [](double t) { return 1.5 * t; };
        v.things[1].position = [](double t) { return 1.5 * t + 0.4; };
        v.run(3);
        v.forget();
        for (const double end = v.now + 900; v.now < end;)
            if (v.step()) CHECK_MSG(std::fabs(v.things[1].shown - v.things[0].shown - 0.4) < 0.001, "the gun is %.3f m from the hand", v.things[1].shown - v.things[0].shown);
        std::ranges::sort(v.speeds);
        const double most = v.speeds.back(), usual = v.speeds[v.speeds.size() * 99 / 100], least = v.speeds.front();
        std::printf("    walks at 1.5 m/s, what is sent in a pause %s: %.1f to %.1f m/s, 99 of 100 frames below %.1f, %.0f ms behind\n", keeps ? "comes later" : "is lost", least, most,
                    usual, 1000 * v.behind / v.frames);
        CHECK(least > -0.01 && most < 1.5 * 2.3 && usual < 1.5 * 1.8 && v.behind / v.frames < 0.13);
    }
}

TEST(Playback_NothingJumpsWhateverTheWay) {
    double worst = 0;
    for (u64 seed = 1; seed <= 300; seed++) {
        net::Random random(seed);
        View v({.latency = random.between(0.002, 0.1),
                .jitter = random.between(0, 0.06),
                .loss = random.chance(0.5) ? 0 : random.between(0, 0.1),
                .pauses = random.between(0, 2),
                .longest = random.between(0.05, 0.25),
                .keeps = random.chance(0.5)},
               seed);
        v.ahead = random.between(-50, 1000);
        v.things.resize(3);
        // One waves, one runs and rests, one is far away and sampled ten times a second. All of them up to 3 m/s.
        const double period = random.between(1, 4), runs = random.between(0.1, 0.9);
        v.things[1].moves = [=](double t) { return std::fmod(t, period) < runs + 0.04; };
        v.things[1].position = [=](double t) { return 3 * std::min(std::fmod(t, period), runs) * (std::fmod(t, 2 * period) < period ? 1 : -1) + (std::fmod(t, 2 * period) < period ? 0 : 3 * runs); };
        v.things[2].interval = 0.1;
        v.things[2].position = [](double t) { return 1.5 * std::sin(2 * t); };
        v.run(3);
        v.forget();
        for (const double end = v.now + 20; v.now < end;) {
            if (!v.step()) continue;
            for (size_t i = 0; i < 3; i++) {
                worst = std::max(worst, std::fabs(v.things[i].speed));
                CHECK_MSG(std::fabs(v.things[i].speed) < 3 * 2.3 * 2, "seed %d, %.3f: thing %d moves with %.1f m/s", int(seed), v.now, int(i), v.things[i].speed);
            }
        }
        CHECK_MSG(v.slowest >= 0 && v.fastest < 2.3, "seed %d: time runs %.2f to %.2f times as fast", int(seed), v.slowest, v.fastest);
    }
    std::printf("    300 ways: up to %.1f m/s where 3 is right\n", worst);
}

TEST(Playback_ASilenceThatLasts) {
    View v({.latency = 0.03, .jitter = 0.01}, 9);
    v.thing().position = [](double t) { return 1.5 * t; };
    v.run(5);
    v.way.loss = 1;
    v.run(0.1);  // what was under way has arrived
    const double newest = v.clock.playback().newest, last = v.thing().position(newest - v.ahead);
    v.run(2);
    // It is where he had it last, and what he has said to happen then has happened.
    CHECK_MSG(std::fabs(v.thing().shown - last) < 1e-3 && v.thing().track.settled(v.clock.playback()), "%.3f m beside", v.thing().shown - last);
    CHECK_MSG(v.clock.playback().time > newest + 1.5, "time stands at %.2f s", v.clock.playback().time - newest);
    // He is heard again, more than three metres further. It goes there, quickly but evenly.
    v.way.loss = 0;
    double step = 0;
    const double back = v.now;
    for (double before = v.thing().shown; v.now < back + 0.5; before = v.thing().shown)
        if (v.step()) step = std::max(step, std::fabs(v.thing().shown - before));
    CHECK_MSG(step < 0.35, "%.2f m in one frame", step);
    CHECK_MSG(std::fabs(v.thing().shown - v.thing().position(v.clock.playback().time - v.ahead)) < 0.01, "%.2f m beside", v.thing().shown - v.thing().position(v.clock.playback().time - v.ahead));
}

TEST(Playback_FollowsAWayThatChangesAndNeverRunsBack) {
    View v({0.03, 0.01, 0}, 2);
    v.run(5);
    v.way.latency = 0.18;
    v.forget();
    v.run(3);
    CHECK_MSG(v.slowest >= 0, "it ran back: %.2f", v.slowest);
    v.forget();
    v.run(3);
    CHECK_MSG(double(v.starved) / v.frames < 0.05 && v.behind / v.frames < 0.28, "%d of %d starved, %.0f ms behind", v.starved, v.frames, 1000 * v.behind / v.frames);
    v.way.latency = 0.03;
    v.run(5);
    v.forget();
    v.run(3);
    CHECK_MSG(v.behind / v.frames < 0.12, "%.0f ms behind", 1000 * v.behind / v.frames);
}

TEST(Playback_StartsAnewWhenTheClockOfTheSenderJumps) {
    for (double by : {-20.0, 20.0}) {
        View v({0.03, 0.01, 0}, 3);
        v.run(3);
        v.ahead += by;
        v.run(0.3);
        v.forget();
        v.run(3);
        CHECK_MSG(v.mean() < 0.01 && v.behind / v.frames < 0.15, "after %.0f s: off by %.0f mm, %.0f ms behind", by, 1000 * v.mean(), 1000 * v.behind / v.frames);
    }
}

TEST(Playback_ACorrectionOfTheClockIsNotSeen) {
    // The time of the session is put right now and then: by some milliseconds at once, by more in the course of seconds.
    for (double by : {-0.15, -0.03, -0.005, 0.005, 0.03, 0.15}) {
        View v({0.03, 0.01, 0}, 3);
        v.thing().position = [](double t) { return 1.5 * t; };
        v.run(3);
        v.forget();
        for (double left = by; left != 0;) {
            const double now = std::fabs(by) < 0.01 ? by : std::clamp(left, -0.02 / 72, 0.02 / 72);
            v.ahead += now;
            left = std::fabs(left - now) < 1e-9 ? 0 : left - now;
            v.run(1.0 / 72);
        }
        v.run(1);
        const auto [least, most] = std::ranges::minmax(v.speeds);
        CHECK_MSG(least > 1 && most < 2 && v.slowest > 0.9 && v.fastest < 1.1, "by %.3f s: %.2f to %.2f m/s, time runs %.2f to %.2f times as fast", by, least, most, v.slowest, v.fastest);
        CHECK_MSG(v.behind / v.frames < 0.15, "by %.3f s: %.0f ms behind", by, 1000 * v.behind / v.frames);
    }
}

TEST(Playback_WhoHasStoodStillWithHisClockGoesOnAtOnce) {
    // Nothing is heard of him for half a minute. Whether his clock has gone on meanwhile or not: he goes his way from where he was.
    for (double stood : {0.0, 2.5, 30.0}) {
        View v({0.03, 0.01, 0}, 3);
        double gone = 0;  // while he stood still
        v.thing().position = [&](double t) { return 1.5 * (t - gone); };
        v.run(3);
        const double nothing = v.way.loss, from = v.now;
        v.way.loss = 1;
        v.run(30);
        v.way.loss = nothing;
        gone = v.now - from;
        v.ahead -= stood;
        v.run(0.5);
        v.forget();
        v.run(1);
        CHECK_MSG(v.mean() < 0.01 && v.behind / v.frames < 0.15 && v.slowest > 0.8, "his clock stood for %.1f s: off by %.0f mm, %.0f ms behind, time runs %.2f times as fast at least", stood, 1000 * v.mean(),
                  1000 * v.behind / v.frames, v.slowest);
    }
}

TEST(Playback_AfterAHoleOldFramesComeFirst) {
    // The network stops for some seconds and then lets through what has been waiting, in a heap. His clock has gone on: the time
    // that is shown does not go back to that of the first of them.
    for (u64 seed = 1; seed <= 200; seed++) {
        net::Random random(seed);
        View v({.latency = 0.03, .jitter = random.between(0, 0.1), .longest = 6, .keeps = true}, seed);
        v.way.shortest = v.way.longest;
        v.run(3);
        v.way.pauses = 1e9;
        v.run(0.05);
        v.way.pauses = 0;
        v.run(5.8);
        v.forget();
        v.run(1);
        CHECK_MSG(v.slowest >= 0 && v.behind / v.frames < 0.4, "seed %d: time runs %.2f times as fast at least, %.0f ms behind", int(seed), v.slowest, 1000 * v.behind / v.frames);
    }
}

TEST(Playback_ARestIsNotAPoorConnection) {
    // It moves for 0.4 s and rests for two, again and again, always a little earlier or later than a tick.
    constexpr double kPeriod = 2.41;
    View v({0.03, 0.01, 0}, 4);
    v.thing().moves = [](double t) { return std::fmod(t, kPeriod) < 0.44; };  // the end is still sent
    v.thing().position = [](double t) { return std::floor(t / kPeriod) + 2.5 * std::min(std::fmod(t, kPeriod), 0.4); };
    v.run(20);
    v.forget();
    v.run(60);
    CHECK_MSG(v.clock.delay() < 0.08, "%.3f", v.clock.delay());
    // Where it stops it stays, and it does not creep towards where it goes on later.
    CHECK_MSG(v.mean() < 0.002 && v.worst < 0.05, "off by %.1f mm, %.0f at most", 1000 * v.mean(), 1000 * v.worst);
}

TEST(Playback_IsEvenAgainRightAfterAnOutage) {
    View v({0.03, 0.08, 0}, 5);
    v.run(20);
    int late = 0, frames = 0;
    for (int i = 0; i < 60; i++) {
        v.way.loss = 1;
        v.run(4);
        v.way.loss = 0;
        v.run(0.5);
        v.forget();
        v.run(1.5);
        late += v.starved, frames += v.frames;
    }
    CHECK_MSG(late < 0.01 * frames, "%d of %d frames without a newer sample", late, frames);
}

TEST(Track_JumpsWhereTheOwnerSaysSo) {
    View v({0.03, 0.02, 0.05}, 6);
    v.thing().cut = [](double t) { return u32(t / 0.7); };
    v.thing().position = [](double t) { return 100 * std::floor(t / 0.7) + 0.2 * std::sin(5 * t); };
    v.run(1);
    for (int i = 0; i < 5000; i++) {
        v.step();
        const double shown = v.thing().shown, off = std::fabs(shown - 100 * std::round(shown / 100));
        CHECK_MSG(off < 0.35, "shows %.2f", shown);
    }
    // Something that is seldom sampled lies still and is put elsewhere: it is there at that moment, not later.
    Track<float> track;
    track.push(1, 0, 0, 0.3);
    CHECK_EQ(track.at({2, 2}), 0.0f);
    track.push(2.1, 5, 1, 0.3);
    CHECK_EQ(track.at({2.09, 2.1}), 0.0f);
    CHECK_EQ(track.at({2.11, 2.1}), 5.0f);
}

TEST(Track_LiesStillUntilItMoves) {
    const auto shown = [](double time, const std::array<double, 16>& known) {
        Track<float> track;
        track.push(1, 0);
        track.at({1.5, 1.5, known});
        track.push(3, 1);
        track.at({1.6, 3, known});  // it is heard of in time
        return track.at({time, 3, known});
    };
    using Known = std::array<double, 16>;
    // Every moment is known; or none was ever missing; or his clock runs only since a moment ago.
    for (const Known& known : {Known{3, 3 - kNetworkTick, 3 - 2 * kNetworkTick}, Known{}, Known{3}}) {
        CHECK_EQ(shown(2.9, known), 0.0f);
        CHECK(std::fabs(shown(3 - kNetworkTick / 2, known) - 0.5f) < 0.001f);
    }
    // What was between 2 and 3 is missing.
    CHECK(std::fabs(shown(2.5, {3, 2, 2 - kNetworkTick}) - 0.5f) < 0.001f);
}

TEST(Track_SlowerStreamsAreEvenToo) {
    View v({0.03, 0.01, 0.01}, 7);
    v.thing().interval = 0.1;  // something far away
    v.thing().position = [](double t) { return 0.5 * std::sin(2 * t); };
    v.run(5);
    v.forget();
    v.run(20);
    CHECK_MSG(v.mean() < 0.003, "off by %.1f mm, %.0f at most", 1000 * v.mean(), 1000 * v.worst);
    // Oftener because it comes near, and less often again: without a jump.
    v.way.loss = 0;
    for (int i = 0; i < 20; i++) {
        v.thing().interval = i % 2 ? 0.1 : kNetworkTick;
        for (const double end = v.now + 1.03; v.now < end;)
            if (v.step()) CHECK_MSG(std::fabs(v.thing().speed) < 1.5, "%.1f m/s", v.thing().speed);
    }
}

TEST(Track_WhatIsOverdueGoesOnALittleAndComesBack) {
    Track<float> track;
    for (int i = 0; i < 5; i++) track.push(i * kNetworkTick, float(i));
    const double last = 4 * kNetworkTick;
    // Nothing has been heard of him since: it goes on for one tick, and slowly back when he stays away.
    double before = 4;
    for (double t = last; t < last + 1; t += 0.01) {
        const double at = double(track.at({t, last}));
        CHECK_MSG(at >= 3.999 && at <= 5.001 && at > before - 0.03, "%.3f after %.3f", at, before);
        if (std::fabs(t - last - kNetworkTick) < 0.006) CHECK_MSG(at > 4.7, "%.3f", at);
        CHECK(!track.settled({t, last}) || at == 4);
        before = at;
    }
    CHECK_EQ(track.at({last + 0.6, last}), 4.0f);
    CHECK(track.settled({last + 0.6, last}));
    // He has gone on and says nothing about this one: it rests.
    CHECK_EQ(track.at({last + 0.02, last + 0.03}), 4.0f);
    CHECK(track.settled({last + 0.02, last + 0.03}));
}

TEST(Track_SettledMeansTheSameFromThenOn) {
    net::Random random(8);
    for (int game = 0; game < 300; game++) {
        Track<float> track;
        double time = 10;
        double now = 10;
        for (int push = 0; push < 12; push++) {
            time += random.chance(0.3) ? random.between(0.1, 1) : random.between(0.01, 0.05);
            track.push(time, float(random.unit()), u32(random.below(2)), random.chance(0.5) ? kNetworkTick : 0.1);
            double newest = random.chance(0.5) ? time : time + random.between(0, 0.3);
            bool settled = false;
            float value = 0;
            for (int i = 0; i < 40; i++) {
                now += random.between(0, 0.03);
                if (random.chance(0.2)) newest = std::max(newest, now);
                const float shown = track.at({now, newest});
                if (settled) CHECK_MSG(shown == value, "game %d", game);
                if (!settled && track.settled({now, newest})) settled = true, value = shown;
            }
        }
    }
}

TEST(Track_TakesTheLastPushForTheTruth) {
    Track<float, 4> track;
    for (int i = 0; i < 10; i++) track.push(i, float(i));
    CHECK_EQ(track.newest(), 9.0f);
    track.push(2, 20);  // his clock was set back
    CHECK_EQ(track.newest(), 20.0f);
    CHECK_EQ(track.at({9, 9}), 20.0f);
    CHECK_EQ(track.at({0, 9}), 20.0f);
    track.clear();
    CHECK(track.empty() && track.settled({0, 0}));
}

TEST(Blend_StaysBetweenItsSamples) {
    net::Random random(9);
    for (int i = 0; i < 20000; i++) {
        Vec3 p[4];
        float gap[3];
        for (Vec3& v : p) v = {float(random.between(-1, 1)), 0, 0};
        for (float& g : gap) g = float(random.between(0.01, 0.1));
        const float u = float(random.unit());
        if (random.chance(0.2)) p[0] = p[1];
        if (random.chance(0.2)) p[3] = p[2];
        const float x = blend(Stretch<Vec3>{p[0], p[1], p[2], p[3], gap[0], gap[1], gap[2], u}).x, way = p[2].x - p[1].x;
        const bool turns = (p[1].x - p[0].x) * way < 0 || (p[3].x - p[2].x) * way < 0;
        const float over = 1e-4f + (turns ? 0.3f * std::fabs(way) : 0);
        CHECK_MSG(x >= std::min(p[1].x, p[2].x) - over && x <= std::max(p[1].x, p[2].x) + over, "%.3f between %.3f and %.3f", x, p[1].x, p[2].x);
    }
    // It goes through its samples, and evenly when they are even.
    const Vec3 a{0, 0, 0}, b{1, 2, 3}, c{2, 4, 6}, d{3, 6, 9};
    CHECK(distance(blend(Stretch<Vec3>{a, b, c, d, 1, 1, 1, 0}), b) < 1e-5f);
    CHECK(distance(blend(Stretch<Vec3>{a, b, c, d, 1, 1, 1, 1}), c) < 1e-5f);
    CHECK(distance(blend(Stretch<Vec3>{a, b, c, d, 1, 1, 1, 0.25f}), lerp(b, c, 0.25f)) < 1e-5f);
    CHECK(distance(blend(Stretch<Vec3>{a, b, c, d, 1, 1, 1, 1.5f}), Vec3{2.5f, 5, 7.5f}) < 1e-5f);
    // The short way round.
    const Quat q = blend(Stretch<Quat>{{}, {0, 0, 0, 1}, {0, 0, 0, -1}, {}, 0, 1, 0, 0.5f});
    CHECK(std::fabs(std::fabs(q.w) - 1) < 1e-5f);
}
