// Writing down a shot, the cone of birdshot, and showing shots at the right moment.
#include <algorithm>
#include <cmath>

#include "game/combat/shots.hpp"
#include "net/random.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::combat;

namespace {

Shot start_of(Item gun = 7) {
    Shot s;
    s.gun = gun;
    s.ammo = 8;
    s.muzzle = {1, 2, 3};
    return s;
}

/// The pellets as FirearmBase.Fire throws them: two random points in a circle, each pulled to the middle by the square
/// of its distance, times half the spread.
std::vector<Vec3> load(net::Random& r, int pellets, float spread, Vec3 forward, float speed) {
    const Quat aim = look_rotation(forward);
    std::vector<Vec3> out;
    for (int i = 0; i < pellets; i++) {
        float x = 0, y = 0;
        for (int k = 0; k < 2; k++) {
            float a, b;
            do a = float(r.between(-1, 1)), b = float(r.between(-1, 1));
            while (a * a + b * b > 1);
            x += a * (a * a + b * b);
            y += b * (a * a + b * b);
        }
        const float half = spread * 0.5f * kDegToRad;
        out.push_back(aim * (axis_angle({0, 1, 0}, y * half) * (axis_angle({1, 0, 0}, x * half) * Vec3{0, 0, 1})) * speed);
    }
    return out;
}

double root_mean_square_angle(std::span<const Vec3> velocities, Vec3 middle) {
    double sum = 0;
    for (Vec3 v : velocities) {
        const double angle = std::atan2(length(cross(middle, v)), dot(middle, v)) * kRadToDeg;
        sum += angle * angle;
    }
    return std::sqrt(sum / double(velocities.size()));
}

}  // namespace

TEST(Recorder_KeepsWhatComesOut) {
    ShotRecorder r;
    r.begin(start_of());
    for (int i = 0; i < 20; i++) r.projectile({float(i), 1, 400});
    r.sound(true, true);
    r.flash(0.5f, 0.25f);
    const Shot* s = r.end();
    CHECK(s != nullptr);
    CHECK_EQ(s->count, 20);
    CHECK(!s->cone());
    for (int i = 0; i < 20; i++) CHECK_EQ(s->velocity[size_t(i)].x, float(i));
    CHECK(s->loud && s->subsonic && s->suppressed);
    CHECK_EQ(s->smoke, 0.5f);
    CHECK_EQ(s->flash, 0.25f);
    CHECK_EQ(int(s->gun), 7);
    CHECK(s->muzzle == Vec3(1, 2, 3));
    CHECK(r.end() == nullptr);
}

TEST(Recorder_AnEmptyChamberIsNoShot) {
    ShotRecorder r;
    r.begin(start_of());
    CHECK(r.end() == nullptr);
    // A dummy round has no projectile, but it bangs.
    r.begin(start_of());
    r.sound(false, false);
    const Shot* s = r.end();
    CHECK(s && s->count == 0 && s->loud);
    // The second shot of the same gun in one frame is not heard again.
    r.begin(start_of());
    r.projectile({0, 0, 800});
    s = r.end();
    CHECK(s && s->count == 1 && !s->loud);
}

TEST(Recorder_WhatHappensOutsideOfAShotIsNotKept) {
    ShotRecorder r;
    r.projectile({1, 2, 3});
    r.sound(true, true);
    r.flash(1, 1);
    r.launched({{}, {1, 2, 3}, {}});
    CHECK(r.end() == nullptr);
    r.begin(start_of());
    r.projectile({0, 0, 1});
    // The game has thrown: no end. The next one begins clean.
    r.begin(start_of(9));
    r.projectile({0, 0, 2});
    const Shot* s = r.end();
    CHECK(s && s->count == 1 && s->velocity[0].z == 2 && s->gun == 9);
}

TEST(Cone_LooksLikeTheLoadThatWasFired) {
    net::Random r(21);
    for (int run = 0; run < 40; run++) {
        const float spread = float(r.between(1, 6)), speed = float(r.between(200, 450));
        const Vec3 forward = normalized(Vec3{float(r.between(-1, 1)), float(r.between(-1, 1)), float(r.between(-1, 1))});
        const int pellets = 21 + r.below(200);
        ShotRecorder recorder;
        recorder.begin(start_of());
        const std::vector<Vec3> fired = load(r, pellets, spread, forward, speed);
        for (Vec3 v : fired) recorder.projectile(v);
        Shot s = *recorder.end();
        s.seed = u32(run);
        CHECK(s.cone());
        CHECK_EQ(s.count, pellets);
        CHECK_IN_RANGE(length(s.velocity[0]), speed * 0.999f, speed * 1.001f);

        std::vector<Vec3> shown, again, all;
        spread_out(s, false, shown);
        spread_out(s, false, again);
        spread_out(s, true, all);
        CHECK_EQ(shown.size(), size_t(std::min(pellets, kPellets)));
        CHECK_EQ(all.size(), size_t(pellets));
        CHECK(shown == again);  // everybody sees the same
        CHECK(std::equal(shown.begin(), shown.end(), all.begin()));
        for (Vec3 v : all) CHECK_IN_RANGE(length(v), speed * 0.999f, speed * 1.001f);
        const double was = root_mean_square_angle(fired, forward), is = root_mean_square_angle(all, forward);
        CHECK_MSG(is > was * 0.7 && is < was * 1.35, "%.3f degrees instead of %.3f", is, was);
    }
}

TEST(Cone_FewProjectilesAreExact) {
    Shot s = start_of();
    s.count = 9;
    for (int i = 0; i < 9; i++) s.velocity[size_t(i)] = {float(i), 0, 1};
    std::vector<Vec3> v;
    spread_out(s, false, v);
    CHECK_EQ(v.size(), size_t(9));
    CHECK(std::equal(v.begin(), v.end(), s.velocity.begin()));
}

// ---- timing

TEST(Moment_ShownWithHimAndNotLater) {
    CHECK(moment(10, {9.9, 10.05}, 0.3) == Moment::NotYet);
    CHECK(moment(10, {10.0, 10.15}, 0.3) == Moment::Now);
    CHECK(moment(10, {10.29, 10.44}, 0.3) == Moment::Now);
    CHECK(moment(10, {10.31, 10.46}, 0.3) == Moment::Missed);
    // Nothing is known about how he is shown yet.
    CHECK(moment(10, {0, 10.1}, 0.3) == Moment::Now);
    CHECK(moment(10, {0, 10.5}, 0.3) == Moment::Missed);
    // His clock hangs: nobody waits for ever.
    CHECK(moment(10, {5, 10.6}, 0.3) == Moment::NotYet);
    CHECK(moment(10, {5, 10.75}, 0.3) == Moment::Now);
}

TEST(Queue_InTheOrderOfTheirMoments) {
    ShotQueue q;
    net::Random r(4);
    std::vector<double> times;
    for (int i = 0; i < 200; i++) {
        ShotQueue::Waiting w;
        w.from = rep::PeerId(1 + r.below(2));
        w.time = 10 + r.unit();
        w.shot.number = u32(i);
        times.push_back(w.time);
        q.add(w);
    }
    double last = 0;
    int shown = 0;
    for (double now = 10; now < 12; now += 1.0 / 72) {
        while (auto w = q.next([&](rep::PeerId) { return Clock{now - 0.1, now}; })) {
            CHECK(w->time >= last);
            CHECK(w->time <= now - 0.1 && w->time > now - 0.1 - 1.01 / 72);
            last = w->time;
            shown++;
        }
    }
    CHECK_EQ(shown, 200);
    CHECK_EQ(q.missed(), u64(0));
}

TEST(Queue_LatePicturesGoLateBulletsStay) {
    ShotQueue q;
    for (int i = 0; i < 2; i++) {
        ShotQueue::Waiting w;
        w.from = 0;
        w.time = 10;
        w.shot.enemy = i == 0 ? rep::kNoEntity : 5u;
        q.add(w);
    }
    int shown = 0;
    while (auto w = q.next([](rep::PeerId) { return Clock{10.6, 10.7}; })) {
        CHECK_EQ(w->shot.enemy, 5u);
        shown++;
    }
    CHECK_EQ(shown, 1);
    CHECK_EQ(q.missed(), u64(1));
    CHECK_EQ(q.size(), size_t(0));
}

// ---- the log

TEST(Log_SaysOnceHowAShotIsHeard) {
    FirstHeard first;
    Shot s = start_of();
    // The game has another recording from 20 m on and from 100 m on, and beside me the ear has to find him by the direction.
    for (const auto& [near_, far_] : {std::pair{0.5f, 4.9f}, {5.1f, 19.9f}, {20.1f, 99.0f}, {101.0f, 400.0f}}) {
        CHECK_MSG(first(s, 1, near_), "%g m", double(near_));
        CHECK_MSG(!first(s, 1, far_) && !first(s, 1, near_), "%g m", double(far_));
    }
    CHECK(first(s, 2, 1));  // of everybody
    s.suppressed = true;
    CHECK(first(s, 1, 1) && !first(s, 1, 1));
    s = start_of(8);
    CHECK(first(s, 1, 1) && !first(s, 1, 1));
    first.clear();
    CHECK(first(s, 1, 1));
}
