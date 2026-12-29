#include "game/enemies/wire.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

namespace coop::enemies {

using rep::kNoEntity;
using rep::kNoPeer;

namespace {

constexpr size_t kLongestRef = 160;  // the longest reference id of the game has 79
constexpr std::string_view kProfiles = "extref://footlong.base/SosigProfile/";
constexpr int kCircle = 4096;  // steps of a turret: half a millimetre at its cubes

void write_peer(Writer& w, rep::PeerId p) { w.bits(p < rep::kMaxPeers ? p : 7, 3); }
rep::PeerId read_peer(Reader& r) {
    const u32 p = u32(r.bits(3));
    if (p >= rep::kMaxPeers && p != 7) r.fail();
    return p == 7 ? kNoPeer : rep::PeerId(p);
}

void write_time(Writer& w, double t) { w.u32(u32(std::llround(std::max(t, 0.0) * 100))); }
double read_time(Reader& r) { return r.u32() * 0.01; }

template <class E>
E read_enum(Reader& r, int bits, E last) {
    const u32 v = u32(r.bits(bits));
    if (v > u32(last)) r.fail();
    return r.ok() ? E(v) : E{};
}

/// A profile, whose name mostly starts with the same words.
void write_profile(Writer& w, std::string_view ref) {
    const bool usual = ref.starts_with(kProfiles);
    w.u8(usual);
    w.str(usual ? ref.substr(kProfiles.size()) : ref, kLongestRef);
}
std::string read_profile(Reader& r) {
    const u8 usual = r.u8();
    if (usual > 1) r.fail();
    const std::string_view rest = r.str(kLongestRef);
    return (usual ? std::string(kProfiles) : std::string()).append(rest);
}

}  // namespace

// ---- enemy

void write(Writer& w, const EnemyInfo& v) {
    write_profile(w, v.profile);
    w.i32(v.seed);
    const size_t n = std::min(v.clothes.size(), size_t(kMostClothes));
    w.varint(n << 1 | size_t(v.person));
    for (size_t i = 0; i < n; i++) w.varint(v.clothes[i]);
}

bool read(Reader& r, EnemyInfo& v) {
    EnemyInfo got;
    got.profile = read_profile(r);
    got.seed = r.i32();
    const size_t clothes = r.count(kMostClothes << 1 | 1);
    got.person = clothes & 1;
    got.clothes.resize(clothes >> 1);
    for (u16& item : got.clothes) item = u16(r.count(0xFFFF));
    if (!r.ok()) return false;
    v = std::move(got);
    return true;
}

void write(Writer& w, const Look& v) {
    w.u8(v.team);
    w.varint(v.worn);
    w.varint(v.growths);
    size_t n = 0;
    for (rep::EntityId id : v.became) n += id != kNoEntity;
    w.varint(n);
    for (size_t i = 0; i < v.became.size(); i++) {
        if (v.became[i] == kNoEntity) continue;
        w.u8(u8(i));
        w.varint(v.became[i]);
    }
}

bool read(Reader& r, Look& v) {
    Look got;
    got.team = r.u8();
    got.worn = u32(r.count(0xFFFFFFFF));
    got.growths = r.varint();
    for (size_t n = r.count(kMostClothes); n > 0; n--) {
        const u8 i = r.u8();
        const auto id = rep::EntityId(r.count(0xFFFFFFFF));
        if (i >= kMostClothes || id == kNoEntity) r.fail();
        if (!r.ok()) return false;
        got.became[i] = id;
    }
    if (!r.ok()) return false;
    v = got;
    return true;
}

void write(Writer& w, const Life& v) {
    w.bits(u8(v.body), 2);
    w.bits(v.burst, puppet::kLinks);
    w.bits(v.cut, puppet::kLinks);
    write_peer(w, v.killer);
    for (int i = 0; i < puppet::kLinks; i++)
        if (v.burst >> i & 1) w.bits(v.force[size_t(i)], 4);
    write_time(w, v.since);
}

bool read(Reader& r, Life& v) {
    Life got;
    got.body = read_enum(r, 2, Body::Dead);
    got.burst = u8(r.bits(puppet::kLinks));
    got.cut = u8(r.bits(puppet::kLinks));
    got.killer = read_peer(r);
    for (int i = 0; i < puppet::kLinks; i++)
        if (got.burst >> i & 1) got.force[size_t(i)] = u8(r.bits(4));
    got.since = read_time(r);
    if (!r.ok()) return false;
    v = got;
    return true;
}

void write(Writer& w, const Wound& v) {
    w.f16(v.rate);
    w.bits(v.link, 2);
    w.vec3_mm(v.at, {});
    for (float d : {v.direction.x, v.direction.y, v.direction.z}) w.quantized(d, -1, 1, 8);
    write_time(w, v.since);
}

bool read(Reader& r, Wound& v) {
    Wound got;
    got.rate = r.f16();
    got.link = u8(r.bits(2));
    got.at = r.vec3_mm({});
    got.direction.x = r.quantized(-1, 1, 8);
    got.direction.y = r.quantized(-1, 1, 8);
    got.direction.z = r.quantized(-1, 1, 8);
    got.direction = normalized(got.direction);
    got.since = read_time(r);
    if (!std::isfinite(got.rate) || got.rate < 0) r.fail();
    if (!r.ok()) return false;
    v = got;
    return true;
}

float bled(float rate, double seconds) {
    // SosigBody.OnUpdate: rate' = -(rate / 2 + 0.2 + 0.1 * min(t / 5, 1)), solved.
    if (!(rate > 0)) return 0;
    const double t = std::max(seconds, 0.0), first = std::min(t, 5.0);
    double left = (rate + 0.32) * std::exp(-first / 2) - 0.32 - 0.04 * first;
    if (t > 5) left = (left + 0.6) * std::exp(-(t - 5) / 2) - 0.6;
    return left > 0.1 ? float(left) : 0.0f;
}

void write(Writer& w, const Mood& v) { w.u8(u8(v)); }
bool read(Reader& r, Mood& v) {
    const Mood got = r.enumeration(Mood::Fleeing);
    if (r.ok()) v = got;
    return r.ok();
}

// ---- drone

void write(Writer& w, const DroneInfo& v) {
    w.u16(v.item);
    w.u8(u8(v.kind));
}
bool read(Reader& r, DroneInfo& v) {
    DroneInfo got;
    got.item = r.u16();
    got.kind = r.enumeration(DroneKind::Mine);
    if (r.ok()) v = got;
    return r.ok();
}

void write(Writer& w, const DroneLife& v) {
    w.u8(v.is);
    write_peer(w, v.killer);
    const size_t n = std::min(v.beams.size(), kMostBeams);
    w.bits(n, 4);
    for (size_t i = 0; i < n; i++) w.varint(v.beams[i]);
    if (!v.destroyed()) return;
    w.vec3_mm(v.end.p, {});
    w.quat32(v.end.q);
}
bool read(Reader& r, DroneLife& v) {
    DroneLife got;
    got.is = r.u8();
    got.killer = read_peer(r);
    const size_t n = size_t(r.bits(4));
    if (n > kMostBeams) r.fail();
    if (!r.ok()) return false;
    for (size_t i = 0; i < n; i++) got.beams.push_back(rep::EntityId(r.count(0xFFFFFFFF)));
    if (got.destroyed()) {
        got.end.p = r.vec3_mm({});
        got.end.q = r.quat32();
    }
    if (!r.ok()) return false;
    v = std::move(got);
    return true;
}

DronePose blend(const rep::Stretch<DronePose>& s) {
    DronePose out = s.u < 1 ? s.a : s.b;
    out.pose = rep::blend(s.of(&DronePose::pose));
    return out;
}

void write(Writer& w, const DronePose& v) {
    w.bits(v.cut, 2);
    w.bits(u8(v.pace), 2);
    w.quat32(v.pose.q);
    w.vec3_mm(v.pose.p, {});
}
bool read(Reader& r, DronePose& v) {
    DronePose got;
    got.cut = u8(r.bits(2));
    got.pace = read_enum(r, 2, Pace::Slow);
    got.pose.q = r.quat32();
    got.pose.p = r.vec3_mm({});
    if (!r.ok()) return false;
    v = got;
    return true;
}

// ---- turret

float full_circle(float degrees) {
    const float d = std::fmod(degrees, 360.0f), up = d < 0 ? d + 360 : d;
    return up < 360 ? up : 0;
}

void write(Writer& w, const TurretAim& v) {
    w.bits(u8(v.at), 2);
    w.bools(v.sees, v.shocked, v.chaffed, v.rest.has_value());
    if (v.at == TurretAim::At::Player) write_peer(w, v.player);
    if (v.rest) {
        w.bit(v.rest->raised);
        w.quantized(v.rest->lift, 0, 1, 8);
        w.bits(u64(std::lround(full_circle(v.rest->turned) / 360 * kCircle)) % kCircle, 12);
    }
    if (v.at != TurretAim::At::Nobody && !v.sees) {
        w.quantized(v.seen_ago, 0, 12.75f, 8);
        w.vec3_mm(v.last_seen, {});
    }
    if (v.at == TurretAim::At::Enemy) w.varint(v.enemy);
}
bool read(Reader& r, TurretAim& v) {
    TurretAim got;
    bool rests = false;
    got.at = TurretAim::At(r.bits(2));
    r.bools(got.sees, got.shocked, got.chaffed, rests);
    if (got.at == TurretAim::At::Player) got.player = read_peer(r);
    got.rest.reset();
    if (rests) {
        const bool raised = r.bit();
        const float lift = r.quantized(0, 1, 8);
        got.rest = {raised, lift, float(r.bits(12)) * 360 / kCircle};
    }
    if (got.at != TurretAim::At::Nobody && !got.sees) {
        got.seen_ago = r.quantized(0, 12.75f, 8);
        got.last_seen = r.vec3_mm({});
    }
    if (got.at == TurretAim::At::Enemy) got.enemy = rep::EntityId(r.count(0xFFFFFFFF));
    if (!r.ok()) return false;
    v = got;
    return true;
}

// ---- events

void write(Writer& w, const Steal& v) {
    w.u8(v.piece);
    w.u8(v.hand);
}
bool read(Reader& r, Steal& v) {
    const Steal got{r.u8(), r.u8()};
    if (got.piece >= kMostClothes || got.hand > 1) r.fail();
    if (r.ok()) v = got;
    return r.ok();
}

void write(Writer& w, const BodyPull& v) {
    w.bits(v.hand, 1);
    w.bits(v.link, 2);
    w.bit(v.closed);
    if (!v.closed) return;
    w.bit(v.strong);
    w.vec3_mm(v.how.hand, {});
    for (float x : {v.how.at.x, v.how.at.y, v.how.at.z}) w.quantized(x, -1, 1, 11);
    w.quat32(v.how.turn);
    w.quantized(v.arm, 0, 4, 8);
}
bool read(Reader& r, BodyPull& v) {
    static_assert(puppet::kLinks == 4);
    BodyPull got;
    got.hand = u8(r.bits(1));
    got.link = u8(r.bits(2));
    got.closed = r.bit();
    if (got.closed) {
        got.strong = r.bit();
        got.how.hand = r.vec3_mm({});
        for (float* x : {&got.how.at.x, &got.how.at.y, &got.how.at.z}) *x = r.quantized(-1, 1, 11);
        got.how.turn = r.quat32();
        got.arm = r.quantized(0, 4, 8);
    }
    if (r.ok()) v = got;
    return r.ok();
}

void write(Writer& w, const GrowthHit& v) { w.u8(v.point); }
bool read(Reader& r, GrowthHit& v) {
    const GrowthHit got{r.u8()};
    if (got.point >= kMostGrowths) r.fail();
    if (r.ok()) v = got;
    return r.ok();
}

void write(Writer& w, const Order& v) {
    w.u8(u8(v.what));
    if (v.what == Order::What::Remove) return;
    write_profile(w, v.profile);
    w.u8(v.team);
    w.bools(v.neutral, v.passive, v.immortal, v.own_stats);
    if (v.own_stats) w.raw(v.stats);
    w.vec3_mm(v.at, {});
    w.quantized(std::remainder(v.yaw, 2 * kPi), -kPi, kPi, 12);
}
bool read(Reader& r, Order& v) {
    Order got;
    got.what = r.enumeration(Order::What::Remove);
    if (got.what != Order::What::Remove) {
        got.profile = read_profile(r);
        got.team = r.u8();
        r.bools(got.neutral, got.passive, got.immortal, got.own_stats);
        if (got.own_stats)
            for (u8& s : got.stats) s = r.u8();
        got.at = r.vec3_mm({});
        got.yaw = r.quantized(-kPi, kPi, 12);
    }
    if (!r.ok()) return false;
    v = std::move(got);
    return true;
}

}  // namespace coop::enemies
