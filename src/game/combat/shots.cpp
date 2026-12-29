#include "game/combat/shots.hpp"

#include <algorithm>
#include <cmath>

#include "base/hash.hpp"
#include "base/mutation.hpp"

namespace coop::combat {

// ---- ShotRecorder

void ShotRecorder::begin(const Shot& start) {
    shot_ = start;
    shot_.count = 0;
    shot_.loud = shot_.subsonic = shot_.suppressed = shot_.launched = false;
    shot_.smoke = shot_.flash = 0;
    velocities_.clear();
    running_ = true;
    happened_ = false;
}

void ShotRecorder::projectile(Vec3 velocity) {
    if (!running_) return;
    happened_ = true;
    velocities_.push_back(velocity);
}

void ShotRecorder::launched(const Flight& flight) {
    if (!running_) return;
    happened_ = true;
    shot_.launched = true;
    shot_.flight = flight;
}

void ShotRecorder::sound(bool subsonic, bool suppressed) {
    if (!running_) return;
    happened_ = true;
    shot_.loud = true;
    shot_.subsonic = subsonic;
    shot_.suppressed = suppressed;
}

void ShotRecorder::flash(float smoke, float flash) {
    if (!running_) return;
    happened_ = true;
    shot_.smoke = smoke;
    shot_.flash = flash;
}

const Shot* ShotRecorder::end() {
    if (!running_) return nullptr;
    running_ = false;
    if (!happened_) return nullptr;
    if (shot_.launched) return &shot_;
    shot_.count = int(velocities_.size());
    if (shot_.cone()) make_cone(shot_, velocities_);
    else std::copy(velocities_.begin(), velocities_.end(), shot_.velocity.begin());
    return &shot_;
}

// ---- the cone
//
// The game turns each pellet by two random points of a circle, each multiplied by the square of its distance from the
// middle, times half the spread. The mean square of that angle is an eighth of the square of the spread.

namespace {

/// Two directions across `forward`.
void across(Vec3 forward, Vec3& right, Vec3& up) {
    right = normalized(cross(std::fabs(forward.y) < 0.9f ? Vec3{0, 1, 0} : Vec3{1, 0, 0}, forward));
    up = cross(forward, right);
}

class Dice {
public:
    explicit Dice(u32 seed) : state_(seed) {}
    float unit() { return float(mix64(++state_ * 0x9E3779B97F4A7C15ull) >> 40) * 0x1p-24f; }
    /// A point in the circle, thinned out towards the edge as in the game.
    Vec2 point() {
        const float square = unit(), angle = unit() * 2 * kPi, far = square * std::sqrt(square);
        return {far * std::cos(angle), far * std::sin(angle)};
    }

private:
    u64 state_;
};

}  // namespace

void make_cone(Shot& shot, std::span<const Vec3> velocities) {
    Vec3 sum;
    float speed = 0;
    for (Vec3 v : velocities) {
        sum += normalized(v);
        speed += length(v);
    }
    const Vec3 middle = normalized(sum);
    double squares = 0;
    for (Vec3 v : velocities) {
        const double angle = std::atan2(length(cross(middle, v)), dot(middle, v)) * kRadToDeg;
        squares += angle * angle;
    }
    const float n = float(std::max<size_t>(velocities.size(), 1));
    shot.velocity[0] = middle * (speed / n);
    shot.spread = std::sqrt(8 * float(squares) / n);
}

void spread_out(const Shot& shot, bool all, std::vector<Vec3>& out) {
    out.clear();
    if (!shot.cone()) {
        out.assign(shot.velocity.begin(), shot.velocity.begin() + std::max(shot.count, 0));
        return;
    }
    const Vec3 forward = normalized(shot.velocity[0]);
    const float speed = length(shot.velocity[0]);
    Vec3 right, up;
    across(forward, right, up);
    Dice dice(shot.seed);
    const int n = all ? shot.count : std::min(shot.count, kPellets);
    for (int i = 0; i < n; i++) {
        const Vec2 a = dice.point(), b = dice.point();
        const float half = shot.spread * 0.5f * kDegToRad;
        const Vec3 way = forward + right * std::tan((a.x + b.x) * half) + up * std::tan((a.y + b.y) * half);
        out.push_back(normalized(way) * speed);
    }
}

// ---- timing

Moment moment(double time, const Clock& clock, double patience) {
    if (COOP_MUT("shows_at_once")) return Moment::Now;
    // Nobody is shown later than this. If he seems to be, his clock hangs, and the one of the session has to do.
    constexpr double kLongest = 0.7;
    double shown = clock.playback;
    if (shown <= 0) shown = clock.now;
    else if (clock.now - shown > kLongest) shown = clock.now - kLongest;
    const double late = shown - time;
    if (late < 0) return Moment::NotYet;
    return late > patience && !COOP_MUT("shows_everything") ? Moment::Missed : Moment::Now;
}

void ShotQueue::add(Waiting w) {
    const auto at = std::upper_bound(waiting_.begin(), waiting_.end(), w.time, [](double t, const Waiting& other) { return t < other.time; });
    waiting_.insert(at, std::move(w));
}

ShotQueue::Waiting ShotQueue::take(size_t i) {
    Waiting w = std::move(waiting_[i]);
    waiting_.erase(waiting_.begin() + std::ptrdiff_t(i));
    return w;
}

// ---- the log

bool FirstHeard::operator()(const Shot& shot, rep::PeerId from, float metres) {
    const u32 how_far = metres < 5 ? 0 : metres < 20 ? 1 : metres < 100 ? 2 : 3;
    return said_.insert(u32(shot.gun) << 16 | u32(from) << 8 | u32(shot.suppressed) << 4 | how_far).second || COOP_MUT("every_shot_is_written_down");
}

}  // namespace coop::combat
