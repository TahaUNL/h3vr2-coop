#include "game/led/wish.hpp"

#include <algorithm>
#include <cmath>

#include "base/bytes.hpp"
#include "base/mutation.hpp"

namespace coop::led {

namespace {

constexpr float kFine = 4;         // places go over in quarters of a millimetre
constexpr double kMoment = 1.0 / 8192;  // seconds: who runs goes half a millimetre meanwhile
constexpr float kQuickest = 5.1f;  // m/s of a hand; quicker is quick enough

enum : u8 { kHeld = 1, kIn = 2, kGrip = 4, kLeap = 8, kPowers = 16, kOver = 32, kBeat = 64, kLoose = 128 };

bool possible(const Wish& w) {
    bool all = finite(w.place) && std::isfinite(w.saw) && finite(w.centre) && std::isfinite(w.hand) && finite(w.velocity) && finite(w.spin);
    if (w.leap) all = all && finite(w.leap->from) && finite(w.leap->to);
    if (w.powers) all = all && std::isfinite(w.powers->meat) && std::isfinite(w.powers->weight);
    return all;
}

void write(Writer& w, const Pose& p) { w.vec3_mm(p.p * kFine, {}), w.quat48(p.q); }
Pose pose(Reader& r) {
    const Vec3 p = r.vec3_mm({}) / kFine;
    return {p, r.quat48()};
}
void rough(Writer& w, Vec3 v) { w.f16(v.x), w.f16(v.y), w.f16(v.z); }
Vec3 rough(Reader& r) {
    const float x = r.f16(), y = r.f16(), z = r.f16();
    return {x, y, z};
}

}  // namespace

Wish blend(const rep::Stretch<Wish>& s) {
    Wish w = s.u < 1 ? s.a : s.b;
    w.place = rep::blend(s.of(&Wish::place));
    // When the next one is late the place goes on for a while, and what he saw goes on with it.
    w.saw = s.a.saw + (s.b.saw - s.a.saw) * double(COOP_MUT("what_he_saw_waits") ? std::min(s.u, 1.0f) : s.u);
    if (!COOP_MUT("the_grip_leaps")) w.centre = lerp(s.a.centre, s.b.centre, std::min(s.u, 1.0f));
    return w;
}

bool write(std::vector<u8>& out, const Wish& wish, double said) {
    if (!possible(wish)) return false;
    Writer w(out);
    w.u8(u8((wish.held ? kHeld : 0) | (wish.in ? kIn : 0) | (wish.grip ? kGrip : 0) | (wish.leap ? kLeap : 0) | (wish.powers ? kPowers : 0) |
            (wish.over ? kOver : 0) | (wish.beat ? kBeat : 0) | (wish.loose ? kLoose : 0)));
    w.u8(wish.leaps);
    w.u16(u16(std::clamp((said - wish.saw) / kMoment, 0.0, 65535.0) + 0.5));
    // Rounded down: 0.6 m/s is where a hand is no longer still, and what is less must not become that.
    w.u8(u8(double(std::clamp(wish.hand, 0.0f, kQuickest)) * 50 + (COOP_MUT("a_still_hand_is_rounded_up") ? 0.5 : 0)));
    write(w, wish.place);
    w.vec3_mm(wish.centre * kFine, {});
    if (!wish.held) rough(w, wish.velocity), rough(w, wish.spin);
    if (wish.leap) write(w, wish.leap->from), write(w, wish.leap->to);
    if (wish.powers) w.f16(wish.powers->meat), w.f16(wish.powers->weight);
    return w.ok();
}

bool read(Bytes bytes, double said, Wish& out) {
    Reader r(bytes);
    Wish w;
    const u8 flags = r.u8();
    w.held = flags & kHeld, w.in = flags & kIn, w.grip = flags & kGrip, w.over = flags & kOver, w.beat = flags & kBeat, w.loose = flags & kLoose;
    w.leaps = r.u8();
    w.saw = said - double(r.u16()) * kMoment;
    w.hand = float(r.u8()) / 50;
    w.place = pose(r);
    w.centre = r.vec3_mm({}) / kFine;
    if (!w.held) w.velocity = rough(r), w.spin = rough(r);
    if (flags & kLeap) {
        w.leap.emplace();
        w.leap->from = pose(r);
        w.leap->to = pose(r);
    }
    if (flags & kPowers) {
        w.powers.emplace();
        w.powers->meat = r.f16();
        w.powers->weight = r.f16();
    }
    if (!r.done() || !possible(w)) return false;
    out = w;
    return true;
}

}  // namespace coop::led
