#include "game/ranges/stand.hpp"

#include "base/mutation.hpp"

namespace coop::ranges {

namespace {

// The firing line of the range for timed challenges, seen from where the host stands: three piers with stairs between
// them, a platform behind. He is on the middle one, at a folding table. The outer ones have a concrete block at the
// front, a metre high. The fourth player stands behind the stairs, looks through between two others, and finds his things
// in front of his feet.
struct Stand {
    Vec3 feet, table;
};
constexpr Vec3 kStockTable{0, 0.70f, 1.03f};
constexpr Stand kStands[rep::kMaxPeers] = {
    {{0, 0, 0}, kStockTable},
    {{-3.5f, 0, 0.3f}, {-4.35f, 1.0f, 0.75f}},
    {{3.5f, 0, 0.3f}, {4.35f, 1.0f, 0.75f}},
    {{2.0f, 0, -3.0f}, {2.0f, 0, -2.6f}},
};
// The start room of every course is 7.0 m wide and 3.8 m deep, with its player in the middle and the panel 1.7 m before him.
constexpr Vec3 kStartRoom[rep::kMaxPeers] = {{0, 0, 0}, {-1.6f, 0, 0}, {1.6f, 0, 0}, {0, 0, -1.4f}};
constexpr float kCloser = 0.5f;  // these tables are smaller
constexpr float kAbove = 0.03f;

const Stand& stand(rep::PeerId p) { return kStands[p < rep::kMaxPeers ? p : 0]; }

}  // namespace

Pose stand_of(rep::PeerId p, const Pose& bay) { return {bay.point(stand(p).feet), bay.q}; }

Pose course_stand_of(rep::PeerId p, const Pose& bay) { return {bay.point(kStartRoom[p < rep::kMaxPeers ? p : 0]), bay.q}; }

Vec3 on_table_of(rep::PeerId p, const Pose& bay, Vec3 stock) {
    if (p == rep::kHost) return stock;
    const Vec3 off = inverse(bay).point(stock) - kStockTable;
    return bay.point(stand(p).table + Vec3{off.x * kCloser, std::max(off.y, 0.0f) + kAbove, off.z * kCloser});
}

void Ride::update(double now) {
    if (dark_) {
        if (now - dark_at_ < kFade && !(work_ && COOP_MUT("set_up_in_the_light"))) return;
        if (work_) {
            // It may ask for another ride.
            const std::function<bool(double)> work = work_;
            if (!work(now)) return;
            work_ = nullptr;
        } else if (wanted_) {
            port_.move_to(place_);
        }
        wanted_ = dark_ = false;
        port_.darken(false);
        return;
    }
    if ((!wanted_ && !work_) || port_.body() != Body::Free) return;
    if (!work_ && distance(port_.feet(), place_.p) < kThereAlready && !COOP_MUT("jumps_on_the_spot")) {
        wanted_ = false;
        return;
    }
    dark_ = true;
    dark_at_ = now;
    port_.darken(true);
}

void Ride::cancel() {
    wanted_ = false;
    work_ = nullptr;
    if (dark_) port_.darken(false);
    dark_ = false;
}

}  // namespace coop::ranges
