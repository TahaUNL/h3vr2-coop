#include "rep/interp.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "base/mutation.hpp"

namespace coop::rep {

// ---- PlaybackClock

namespace {
constexpr double kBucket = 0.25;                // seconds
constexpr double kBin = 0.005;
constexpr double kMargin = 0.005;
constexpr double kLongestDelay = 0.3;
constexpr double kFurthest = 0.35;              // never further behind the newest moment that can be known here
constexpr double kStoodStill = 1;               // no way gets longer by so much at once
constexpr float kForget = 1.0f / 150;           // per frame
constexpr float kLate = 0.05f;                  // the share of frames that may come too late
}  // namespace

double PlaybackClock::lowest() const { return *std::min_element(quickest_.begin(), quickest_.end()); }

/// After a silence first comes what has been under way for as long. For more than a quarter of a second it does not come.
bool PlaybackClock::heard_for_a_while() const {
    return std::ranges::count_if(quickest_, [](double q) { return std::isfinite(q); }) > 2 || COOP_MUT("a_heap_of_old_frames");
}

/// The first that is heard of him, or his clock shows something else than it should. `transit`: the quickest one.
void PlaybackClock::begin(double said, double transit) {
    running_ = true;
    quickest_.fill(transit);
    waits_.fill(0);
    waits_[size_t(0.045 / kBin)] = 10;
    weight_ = 1;
    base_ = transit;
    delay_ = 0.05;
    said_ = said;
    newest_ = 0;
    time_ = said - delay_;
    known_ = {};
}

bool PlaybackClock::heard(double said, double now) {
    if (running_ && said <= said_ && said > said_ - 1) return false;
    const double transit = now - said;
    const double bucket = std::floor(now / kBucket);
    if (!running_ || said <= said_) {
        begin(said, transit);
        bucket_ = bucket;
        now_ = now;
        return true;
    }
    // What has been shown can not be shown in another way any more.
    if (time_ > newest_ && !COOP_MUT("shows_it_again")) know(time_);
    bucket_ = std::max(bucket_, bucket - kBuckets);
    while (bucket_ < bucket) {
        bucket_ += 1;
        quickest_[size_t(std::fmod(bucket_, kBuckets))] = std::numeric_limits<double>::infinity();
    }
    double& quickest = quickest_[size_t(std::fmod(bucket, kBuckets))];
    quickest = std::min(quickest, transit);
    base_ = std::min(base_, lowest());
    if (const int longer = std::min(int((lowest() - base_) / kBin), kBins); longer > 0 && !COOP_MUT("longer_way_is_jitter")) {
        // The way has got longer for good. What came late for the old one was in time for this one.
        for (int i = 1; i < kBins; i++) waits_[size_t(std::max(i - longer, 0))] += std::exchange(waits_[size_t(i)], 0.0f);
        base_ += longer * kBin;
    }

    const double wait = now - said_ - base_;
    waits_[size_t(std::clamp(wait / kBin, 0.0, double(kBins - 1)))] += weight_;
    weight_ *= 1 + kForget;
    if (weight_ > 1e6f) {
        for (float& w : waits_) w /= weight_;
        weight_ = 1;
    }
    float all = 0, late = 0;
    for (float w : waits_) all += w;
    int bin = kBins - 1;
    while (bin > 0 && late + waits_[size_t(bin)] <= kLate * all) late += waits_[size_t(bin--)];
    delay_ = std::min((bin + 1) * kBin + kMargin, kLongestDelay);
    said_ = said;
    return true;
}

void PlaybackClock::complete(double said) {
    if (said <= newest_) return;
    newest_ = said;
    know(said);
}

void PlaybackClock::know(double time) {
    if (time <= known_[0]) return;
    std::shift_right(known_.begin(), known_.end(), 1);
    known_[0] = time;
}

void PlaybackClock::advance(double now) {
    if (!running_) return;
    const double passed = std::max(now - now_, 0.0);
    now_ = now;
    const double known = now - lowest();  // his newest moment that can be known here
    if (time_ > known + kStoodStill && heard_for_a_while() && !COOP_MUT("time_that_never_was")) {
        // While nothing was heard of him this one went on and his did not: he has stood still together with it. Else all that is
        // his would stand still here for as long once more.
        const double newest = newest_;
        begin(said_, lowest());
        complete(newest);
        return;
    }
    double next = caught_up(time_, passed, known - delay_);
    if (!COOP_MUT("never_waits")) next = std::min(next, said_ + kNetworkTick);
    if (!COOP_MUT("waits_for_ever")) next = std::max(next, known - kFurthest);
    time_ = std::max(time_, next);
}

// ---- blend

namespace {

/// Velocity at a sample between two stretches of a curve, or that of the second when there is no first. So
/// small that the curve does not leave the range of its samples, unless it turns back.
Vec3 velocity(Vec3 first, float first_length, Vec3 second, float second_length) {
    const Vec3 v2 = second / second_length;
    if (first_length <= 0) return v2;
    const Vec3 v1 = first / first_length;
    const Vec3 v = (v1 * second_length + v2 * first_length) / (first_length + second_length);
    const float most = 2 * std::min(length(v1), length(v2)), size = length(v);
    return size > most && !COOP_MUT("curve_overshoots") ? v * (most / size) : v;
}

}  // namespace

float blend(const Stretch<float>& s) { return s.a + (s.b - s.a) * s.u; }

Vec3 blend(const Stretch<Vec3>& s) {
    const Vec3 way = s.b - s.a;
    if (s.u >= 1) return s.b + way * (s.u - 1);
    const Vec3 start = velocity(s.a - s.before, s.to_a, way, s.length) * s.length;
    const Vec3 end = velocity(s.after - s.b, s.from_b, way, s.length) * s.length;
    const float u = s.u, v = 1 - u;
    return s.a + way * (u * u * (3 - 2 * u)) + start * (u * v * v) - end * (u * u * v);
}

Quat blend(const Stretch<Quat>& s) { return slerp(s.a, s.b, s.u); }

Pose blend(const Stretch<Pose>& s) { return {blend(s.of(&Pose::p)), blend(s.of(&Pose::q))}; }

}  // namespace coop::rep
