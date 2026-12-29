#include "game/bodies/fields.hpp"

#include "base/mutation.hpp"

namespace coop::bodies {

namespace {

constexpr float kLargestSmaller = 0.70710678f;  // no component of a unit quaternion but the largest is larger
constexpr float kFeetDeepest = -1.5f, kFeetHighest = 3.0f;  // eyes above the feet: also with the crouch button
constexpr float kRoomShift = 1.5f;
constexpr float kPushLow = -Push::kMost, kPushHigh = Push::kMost * (1 + 1.0f / 511);  // an odd number of steps: none is none

void write_point(Writer& w, Vec3 p) { w.vec3_mm(p * 2, {}); }
Vec3 read_point(Reader& r) { return r.vec3_mm({}) * 0.5f; }

void write_yaw(Writer& w, float yaw) { w.bits(u64(i64(std::lround(std::isfinite(yaw) ? yaw / (2 * kPi) * 4096 : 0))) & 4095, 12); }
float read_yaw(Reader& r) {
    const float yaw = float(r.bits(12)) / 4096 * 2 * kPi;
    return yaw > kPi ? yaw - 2 * kPi : yaw;
}

/// Three smaller components in 8 bits each. An odd number of steps, so that zero stays zero.
constexpr float kJointLow = -kLargestSmaller, kJointHigh = kLargestSmaller * (1 + 1.0f / 127);
void write_joint(Writer& w, Quat q) {
    q = finite(q) ? normalized(q) : Quat{};
    const float c[4] = {q.x, q.y, q.z, q.w};
    int largest = 0;
    for (int i = 1; i < 4; i++)
        if (std::fabs(c[i]) > std::fabs(c[largest])) largest = i;
    const float sign = c[largest] < 0 ? -1.0f : 1.0f;
    w.bits(u64(largest), 2);
    for (int i = 0; i < 4; i++)
        if (i != largest) w.quantized(c[i] * sign, kJointLow, kJointHigh, 8);
}
Quat read_joint(Reader& r) {
    const int largest = int(r.bits(2));
    float c[4], rest = 1;
    for (int i = 0; i < 4; i++)
        if (i != largest) c[i] = r.quantized(kJointLow, kJointHigh, 8), rest -= c[i] * c[i];
    c[largest] = std::sqrt(std::max(rest, 0.0f));
    return normalized(Quat{c[0], c[1], c[2], c[3]});
}

/// Heights follow the same curve as positions, or feet and eyes would drift apart in a jump.
float blend_height(const rep::Stretch<BodySample>& s, float BodySample::*member) {
    const Vec3 before{0, s.before.*member, 0}, a{0, s.a.*member, 0}, b{0, s.b.*member, 0}, after{0, s.after.*member, 0};
    return rep::blend(rep::Stretch<Vec3>{before, a, b, after, s.to_a, s.length, s.from_b, s.u}).y;
}

}  // namespace

void write(Writer& w, const LifeState& s) {
    w.u8(u8(s.life));
    w.u8(s.number);
    w.u8(s.deaths);
    if (s.life != Life::Dead) return;
    w.bits(s.exploded, 4);
    w.bits(s.severed, 4);
    w.bits(s.push.link, 3);
    for (float v : {s.push.impulse.x, s.push.impulse.y, s.push.impulse.z}) w.quantized(clamp(v, -Push::kMost, Push::kMost), kPushLow, kPushHigh, 10);
}
bool read(Bytes bytes, LifeState& s) {
    Reader r{bytes};
    LifeState v;
    v.life = r.enumeration(Life::Leaving);
    v.number = r.u8();
    v.deaths = r.u8();
    if (v.life == Life::Dead) {
        v.exploded = u8(r.bits(4));
        v.severed = u8(r.bits(4));
        v.push.link = u8(r.bits(3));
        if (v.push.link >= puppet::kLinks && v.push.link != Push::kAll) return false;
        for (float* c : {&v.push.impulse.x, &v.push.impulse.y, &v.push.impulse.z}) {
            *c = r.quantized(kPushLow, kPushHigh, 10);
            if (std::fabs(*c) < 0.01f) *c = 0;
        }
    }
    if (!r.done()) return false;
    s = v;
    return true;
}

void write_health(Writer& w, float health) { w.u8(u8(std::ceil(clamp01(std::isfinite(health) ? health : 0) * 255 - 1e-3f))); }
bool read_health(Bytes bytes, float& health) {
    Reader r{bytes};
    const float v = float(r.u8()) / 255;
    if (!r.done()) return false;
    health = v;
    return true;
}

void write(Writer& w, const Outfit& outfit) {
    u16 worn = 0;
    for (size_t i = 0; i < outfit.size(); i++) worn |= u16((outfit[i] != local::kNothing) << i);
    w.u16(worn);
    for (local::ItemIndex item : outfit)
        if (item != local::kNothing) w.u16(item);
}
bool read(Bytes bytes, Outfit& outfit) {
    Reader r{bytes};
    Outfit v = local::Player::no_clothes();
    const u16 worn = r.u16();
    if (worn >> v.size()) return false;
    for (size_t i = 0; i < v.size(); i++)
        if (worn >> i & 1) v[i] = r.u16();
    if (!r.done()) return false;
    outfit = v;
    return true;
}

void write(Writer& w, const Condition& c) {
    w.bools(c.ghost, c.quad_damage, c.in_menu, c.sits);
}
bool read(Bytes bytes, Condition& c) {
    Reader r{bytes};
    Condition v;
    r.bools(v.ghost, v.quad_damage, v.in_menu, v.sits);
    if (!r.done()) return false;
    c = v;
    return true;
}

void write_tall(Writer& w, float tall) {
    w.u8(u8(std::lround(clamp(std::isfinite(tall) ? tall : puppet::kStandingEyes, puppet::kShortest, puppet::kTallest) * 100)));
}
bool read_tall(Bytes bytes, float& tall) {
    Reader r{bytes};
    const float v = float(r.u8()) / 100;
    if (!r.done() || v < puppet::kShortest || v > puppet::kTallest) return false;
    tall = v;
    return true;
}

void write(Writer& w, const BodySample& s) {
    write_point(w, s.eyes.p);
    w.quat48(s.eyes.q);
    w.quantized(s.eyes.p.y - s.feet, kFeetDeepest, kFeetHighest, 13);
    w.quantized(s.room_floor - s.feet, -kRoomShift, kRoomShift, 11);
    write_yaw(w, s.yaw);
    w.bits(s.cut % kCuts, 3);
    w.bits(s.life % kCuts, 3);
}
bool read(Bytes bytes, BodySample& s) {
    Reader r{bytes};
    BodySample v;
    v.eyes.p = read_point(r);
    v.eyes.q = r.quat48();
    v.feet = v.eyes.p.y - r.quantized(kFeetDeepest, kFeetHighest, 13);
    v.room_floor = v.feet + r.quantized(-kRoomShift, kRoomShift, 11);
    v.yaw = read_yaw(r);
    v.cut = u8(r.bits(3));
    v.life = u8(r.bits(3));
    if (!r.done()) return false;
    s = v;
    return true;
}

void write(Writer& w, const HandSample& s) {
    w.bits(s.cut % kCuts, 3);
    w.bit(s.on != rep::kNoEntity);
    write_point(w, s.wrist.p);
    w.quat48(s.wrist.q);
    if (s.on != rep::kNoEntity) w.varint(s.on);
}
bool read(Bytes bytes, HandSample& s) {
    Reader r{bytes};
    HandSample v;
    v.cut = u8(r.bits(3));
    const bool held = r.bit();
    v.wrist.p = read_point(r);
    v.wrist.q = r.quat48();
    if (held) {
        const u64 id = r.varint();
        if (id == rep::kNoEntity || id > 0xFFFFFFFF) return false;
        v.on = rep::EntityId(id);
    }
    if (!r.done()) return false;
    s = v;
    return true;
}

void write(Writer& w, const local::Fingers& fingers) {
    for (const Quat& joint : fingers) write_joint(w, joint);
}
bool read(Bytes bytes, local::Fingers& fingers) {
    Reader r{bytes};
    local::Fingers v;
    for (Quat& joint : v) joint = read_joint(r);
    if (!r.done()) return false;
    fingers = v;
    return true;
}

BodySample blend(const rep::Stretch<BodySample>& s) {
    BodySample v = s.u < 1 ? s.a : s.b;
    v.eyes = rep::blend(s.of(&BodySample::eyes));
    v.feet = blend_height(s, &BodySample::feet);
    v.room_floor = blend_height(s, &BodySample::room_floor);
    const float turn = s.b.yaw - s.a.yaw;
    v.yaw = s.a.yaw + (COOP_MUT("turns_the_long_way") ? turn : std::remainder(turn, 2 * kPi)) * s.u;
    return v;
}

HandSample blend(const rep::Stretch<HandSample>& s) {
    HandSample v = s.u < 1 ? s.a : s.b;
    if (s.a.on == s.b.on || COOP_MUT("hands_ignore_what_they_hold")) {
        // A neighbour that is on something else is no part of this movement.
        const HandSample &before = s.before.on == s.a.on ? s.before : s.a, &after = s.after.on == s.b.on ? s.after : s.b;
        v.wrist = rep::blend(rep::Stretch<Pose>{before.wrist, s.a.wrist, s.b.wrist, after.wrist, &before == &s.a ? 0.0f : s.to_a, s.length,
                                                &after == &s.b ? 0.0f : s.from_b, s.u});
        return v;
    }
    v = s.b;
    if (s.u < 1) {
        v.share = s.u;
        v.from_on = s.a.on;
        v.from_wrist = s.a.wrist;
        v.cut = s.a.cut;
    }
    return v;
}

}  // namespace coop::bodies

namespace coop::local {

Fingers blend(const rep::Stretch<Fingers>& s) {
    Fingers v;
    for (size_t i = 0; i < v.size(); i++) v[i] = slerp(s.a[i], s.b[i], std::min(s.u, 1.0f));
    return v;
}

}  // namespace coop::local
