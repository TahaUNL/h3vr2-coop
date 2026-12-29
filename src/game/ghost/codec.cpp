#include "game/ghost/codec.hpp"

#include <algorithm>
#include <cmath>

#include "base/mutation.hpp"

namespace coop::ghost {

namespace {

constexpr int kAssetBits = 10;  // Template keeps fewer than 1023 candidates
constexpr int kTypeBits = 14, kThrownBits = 6;
static_assert(kThrownRound == (1 << kThrownBits) - 1);
constexpr float kThrownStep = 0.001f, kThrownTurn = 1 * kDegToRad;  // it flies from there, nobody sees it lie still
constexpr size_t kMostText = 200, kMostRefId = 160;

struct Steps {
    i32 v[3] = {};
    bool any() const { return v[0] || v[1] || v[2]; }
};

i32 to_steps(float v, float step, i32 most) {
    if (!std::isfinite(v)) return 0;
    return i32(std::lround(clamp(v / step, float(-most), float(most))));
}
Steps to_steps(Vec3 v, float step, i32 most = kMostSteps) {
    return {{to_steps(v.x, step, most), to_steps(v.y, step, most), to_steps(v.z, step, most)}};
}
Vec3 from_steps(const Steps& s, float step) { return Vec3{float(s.v[0]), float(s.v[1]), float(s.v[2])} * step; }

Steps to_steps(Quat q) { return to_steps(rotation_vector(q), kAngleStep); }
Quat to_rotation(const Steps& s, float step = kAngleStep) {
    const Vec3 v = from_steps(s, step);
    const float angle = length(v);
    return angle > 0 ? normalized(axis_angle(v / angle, angle)) : Quat{};
}

/// Three small integers: which of them are not 0, how many bits the largest needs, and these.
void put(Writer& w, const Steps& s) {
    w.bools(s.v[0] != 0, s.v[1] != 0, s.v[2] != 0);
    if (!s.any()) return;
    int bits = 2;
    for (i32 v : s.v)
        while (v < -(1 << (bits - 1)) || v >= 1 << (bits - 1)) bits++;
    if (COOP_MUT("steps_lose_a_bit")) bits = std::min(bits, 12);
    w.bits(u64(bits - 2), 4);
    for (i32 v : s.v)
        if (v) w.bits(u64(i64(v)), bits);
}
Steps get(Reader& r) {
    Steps s;
    bool there[3];
    r.bools(there[0], there[1], there[2]);
    if (!there[0] && !there[1] && !there[2]) return s;
    const int bits = int(r.bits(4)) + 2;
    for (int i = 0; i < 3; i++)
        if (there[i]) {
            const u32 v = u32(r.bits(bits)) << (32 - bits);
            s.v[i] = i32(v) >> (32 - bits);
        }
    return s;
}

/// Factor against the prefab's scale. One that is 0 there cannot be multiplied: the scale itself then.
float base_of(float scale) { return std::fabs(scale) > 1e-6f ? scale : 1.0f; }
Vec3 grown(Vec3 scale, Vec3 rest) { return {scale.x / base_of(rest.x), scale.y / base_of(rest.y), scale.z / base_of(rest.z)}; }

void put_item(Writer& w, Item type) { w.bits(type, kTypeBits); }

}  // namespace

// ---- kPart

void write_rest(Writer& w) { w.bit(false); }

void write_part(const Part& part, const PartState& state, Writer& w) {
    w.bools(true, state.visible);
    if (!state.visible) return;
    const Steps move = to_steps(state.pose.p - part.rest.p, kLengthStep);
    const Steps turn = to_steps(inverse(part.rest.q) * state.pose.q);
    const Steps grow = to_steps(grown(state.scale, part.rest_scale) - grown(part.rest_scale, part.rest_scale), kRatioStep);
    const bool mesh = state.mesh != part.mesh && state.mesh != kUnknown;
    const bool material = state.material != part.material && state.material != kUnknown;
    const bool blend = part.kind == PartKind::Skinned && std::fabs(state.blend - part.blend) >= 0.5f;
    put(w, move);
    put(w, turn);
    const bool more = grow.any() || mesh || material || blend;
    w.bit(more);
    if (!more) return;
    put(w, grow);
    w.bools(mesh, material, blend);
    if (mesh) w.bits(state.mesh, kAssetBits);
    if (material) w.bits(state.material, kAssetBits);
    if (blend) w.quantized(state.blend - part.blend, -100, 100, 8);
}

bool read_part(Bytes value, PartChange& out) {
    Reader r(value);
    out = {};
    out.away = r.bit();
    if (!out.away) return r.done();
    const bool visible = r.bit();
    out.sight = visible ? PartChange::Sight::Shown : PartChange::Sight::Hidden;
    if (!visible) return r.done();
    out.move = from_steps(get(r), kLengthStep);
    out.turn = to_rotation(get(r));
    if (r.bit()) {
        out.grow += from_steps(get(r), kRatioStep);
        bool mesh, material, blend;
        r.bools(mesh, material, blend);
        if (mesh) out.mesh = u16(r.bits(kAssetBits));
        if (material) out.material = u16(r.bits(kAssetBits));
        if (blend) out.blend = r.quantized(-100, 100, 8);
    }
    return r.done();
}

PartState apply(const Part& part, const PartChange& c) {
    PartState s = rest_of(part);
    if (!c.away) return s;
    if (c.sight != PartChange::Sight::AsInPrefab) s.visible = c.sight == PartChange::Sight::Shown;
    if (!s.visible) return s;
    s.pose = {part.rest.p + c.move, normalized(part.rest.q * c.turn)};
    s.scale = part.rest_scale;
    for (float Vec3::*axis : {&Vec3::x, &Vec3::y, &Vec3::z}) {
        const float base = base_of(part.rest_scale.*axis);
        s.scale.*axis = part.rest_scale.*axis + base * (c.grow.*axis - 1);
    }
    if (c.mesh != kUnknown) s.mesh = c.mesh;
    if (c.material != kUnknown) s.material = c.material;
    s.blend = clamp(part.blend + c.blend, 0, 100);
    return s;
}

PartChange blend(const rep::Stretch<PartChange>& s) {
    if (s.u >= 1) return s.b;
    if ((s.a.sight == PartChange::Sight::Hidden || s.b.sight == PartChange::Sight::Hidden) && !COOP_MUT("hidden_parts_slide")) return s.a;
    PartChange c = s.a;  // what switches, switches at the sample
    c.away = s.a.away || s.b.away;
    c.move = rep::blend(s.of(&PartChange::move));
    c.turn = rep::blend(s.of(&PartChange::turn));
    c.grow = lerp(s.a.grow, s.b.grow, s.u);
    c.blend = lerp(s.a.blend, s.b.blend, s.u);
    return c;
}

// ---- kRound

void write_round(const RoundState& round, Writer& w) {
    const bool there = round.type != kNoItem;
    w.bits(round.thrown.count, kThrownBits);
    if (round.thrown.count > 0) {
        put_item(w, round.thrown.type);
        put(w, to_steps(round.thrown.from.p, kThrownStep));
        put(w, to_steps(rotation_vector(round.thrown.from.q), kThrownTurn));
    }
    w.bit(there);
    if (!there) return;
    w.bit(round.fired);
    put_item(w, round.type);
    put(w, to_steps(round.pose.p, kLengthStep));
    put(w, to_steps(round.pose.q));
}

bool read_round(Bytes value, RoundState& out) {
    Reader r(value);
    out = {};
    out.thrown.count = u8(r.bits(kThrownBits));
    if (out.thrown.count > 0) {
        out.thrown.type = Item(r.bits(kTypeBits));
        out.thrown.from.p = from_steps(get(r), kThrownStep);
        out.thrown.from.q = to_rotation(get(r), kThrownTurn);
    }
    if (!r.bit()) return r.done();
    out.fired = r.bit();
    out.type = Item(r.bits(kTypeBits));
    out.pose.p = from_steps(get(r), kLengthStep);
    out.pose.q = to_rotation(get(r));
    return r.done();
}

RoundState blend(const rep::Stretch<RoundState>& s) {
    if (s.u >= 1) return s.b;
    if (s.a.type == kNoItem || s.a.type != s.b.type) return s.a;
    RoundState round = s.a;
    round.pose = rep::blend(s.of(&RoundState::pose));
    return round;
}

// ---- kMeta

void write_meta(const Meta& meta, Writer& w) {
    if (!meta.live) {
        w.u8(0);
        return;
    }
    const auto bytes = [](const auto& mask) {
        size_t n = mask.size();
        while (n > 0 && !mask.test(n - 1)) n--;
        return (n + 7) / 8;
    };
    const auto put_mask = [&](const auto& mask, size_t n) {
        for (size_t i = 0; i < n * 8; i++) w.bit(i < mask.size() && mask.test(i));
    };
    const size_t parts = bytes(meta.parts), rounds = bytes(meta.rounds);
    w.u8(meta.look);
    w.u8(u8(parts | rounds << 4));
    put_mask(meta.parts, parts);
    put_mask(meta.rounds, rounds);
}

bool read_meta(Bytes value, Meta& out) {
    Reader r(value);
    out = {};
    if (value.size() == 1) return r.u8() == 0;
    out.live = true;
    out.look = r.u8();
    const u8 sizes = r.u8();
    const auto get_mask = [&](auto& mask, size_t n) {
        for (size_t i = 0; i < n * 8 && r.ok(); i++)
            if (r.bit()) {
                if (i < mask.size()) mask.set(i);
                else r.fail();
            }
    };
    get_mask(out.parts, sizes & 15);
    get_mask(out.rounds, sizes >> 4);
    return r.done();
}

// ---- kSeats

namespace {

struct SixSteps {
    Steps at, turn;
};
constexpr i32 kMostSeatSteps = kMostSteps / 2;  // so that differences fit too

SixSteps to_steps(const Pose& p) { return {to_steps(p.p, kLengthStep, kMostSeatSteps), to_steps(p.q)}; }
Pose to_pose(const SixSteps& s) { return {from_steps(s.at, kLengthStep), to_rotation(s.turn)}; }
Steps operator-(const Steps& a, const Steps& b) { return {{a.v[0] - b.v[0], a.v[1] - b.v[1], a.v[2] - b.v[2]}}; }
Steps operator+(const Steps& a, const Steps& b) { return {{a.v[0] + b.v[0], a.v[1] + b.v[1], a.v[2] + b.v[2]}}; }

/// The seat that this one is compared with: in two columns the next one of the same column.
size_t neighbour(size_t i) { return i >= 2 ? i - 2 : 0; }

}  // namespace

void write_seats(const SeatPlan& plan, Writer& w) {
    w.u8(plan.generation);
    w.varint(plan.mounts.size());
    w.varint(plan.tables.size());
    for (const SeatTable& t : plan.tables) w.varint(t.size());
    for (const Pose& mount : plan.mounts) {
        put(w, to_steps(mount.p, kLengthStep));
        put(w, to_steps(mount.q));
    }
    std::vector<SixSteps> seats;
    for (const SeatTable& t : plan.tables) {
        seats.clear();
        for (size_t i = 0; i < t.size(); i++) {
            seats.push_back(to_steps(t[i]));
            const SixSteps from = i == 0 ? SixSteps{} : seats[neighbour(i)];
            put(w, seats[i].at - from.at);
            put(w, seats[i].turn - from.turn);
        }
    }
}

bool read_seats(Bytes value, SeatPlan& out) {
    Reader r(value);
    out.generation = r.u8();
    out.mounts.resize(r.count(kMostStacks));
    out.tables.resize(r.count(kMostTables));
    for (SeatTable& t : out.tables) t.resize(r.count(kMostShells));
    if (!r.ok()) return false;
    for (Pose& mount : out.mounts) {
        const Steps at = get(r), turn = get(r);
        mount = to_pose({at, turn});
    }
    std::vector<SixSteps> seats;
    for (SeatTable& t : out.tables) {
        seats.clear();
        for (size_t i = 0; i < t.size() && r.ok(); i++) {
            const SixSteps from = i == 0 ? SixSteps{} : seats[neighbour(i)];
            const Steps at = get(r), turn = get(r);
            seats.push_back({at + from.at, turn + from.turn});
            t[i] = to_pose(seats[i]);
        }
    }
    return r.done();
}

// ---- kLook

u32 look_time(double seconds) { return u32(u64(std::llround(std::max(seconds, 0.0) * 10000))); }
bool is_due(u32 time, double now) { return i32(look_time(now) - time) >= 0; }

void write_look(const Look& look, Writer& w) {
    const LookState& s = look.state;
    w.u8(look.number);
    w.u8(look.generation);
    w.u32(look.time);
    w.bools(s.laser, s.activated, s.sight.has_value(), s.decal.has_value(), !s.flag.empty());
    w.varint(s.stacks.size());
    for (size_t i = 0; i < s.stacks.size(); i++) {
        const std::vector<Shell>& shells = s.stacks[i].shells;
        size_t runs = 0;
        for (size_t k = 0; k < shells.size(); k++) runs += k == 0 || shells[k] != shells[k - 1];
        w.varint(runs);
        if (!runs) continue;
        w.u8(i < look.tables.size() ? look.tables[i] : 0);
        w.bit(s.stacks[i].top_moves);
        for (size_t k = 0; k < shells.size();) {
            size_t end = k + 1;
            while (end < shells.size() && shells[end] == shells[k]) end++;
            w.bit(shells[k].fired);
            put_item(w, shells[k].type);
            w.bits(end - k - 1, 7);
            k = end;
        }
    }
    w.varint(s.labels.size());
    for (const Label& l : s.labels) {
        w.u8(l.part);
        w.str(l.text, kMostText);
    }
    if (s.sight) {
        w.u8(s.sight->reticle);
        w.u8(s.sight->color);
        w.u8(s.sight->intensity);
        for (const Vec4& v : {s.sight->place, s.sight->edge}) w.f32(v.x), w.f32(v.y), w.f32(v.z), w.f32(v.w);
    }
    if (s.decal) {
        w.u16(s.decal->contents);
        const Vec4& v = s.decal->place;
        w.f32(v.x), w.f32(v.y), w.f32(v.z), w.f32(v.w);
    }
    if (!s.flag.empty()) w.str(s.flag, kMostRefId);
}

bool read_look(Bytes value, Look& out) {
    Reader r(value);
    LookState& s = out.state;
    out.number = r.u8();
    if (out.number == 0) r.fail();
    out.generation = r.u8();
    out.time = r.u32();
    bool sight, decal, flag;
    r.bools(s.laser, s.activated, sight, decal, flag);
    const auto vector = [&] {
        Vec4 v;
        v.x = r.f32(), v.y = r.f32(), v.z = r.f32(), v.w = r.f32();
        if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z) || !std::isfinite(v.w)) r.fail();
        return v;
    };
    s.stacks.resize(r.count(kMostStacks));
    out.tables.assign(s.stacks.size(), 0);
    for (size_t i = 0; i < s.stacks.size(); i++) {
        Stack& stack = s.stacks[i];
        stack.shells.clear();
        stack.top_moves = false;
        const size_t runs = r.count(kMostShells);
        if (!runs) continue;
        out.tables[i] = r.u8();
        stack.top_moves = r.bit();
        for (size_t k = 0; k < runs && r.ok(); k++) {
            Shell shell;
            shell.fired = r.bit();
            shell.type = Item(r.bits(kTypeBits));
            const size_t length = size_t(r.bits(7)) + 1;
            if (stack.shells.size() + length > kMostShells) r.fail();
            else stack.shells.insert(stack.shells.end(), length, shell);
        }
    }
    s.labels.resize(r.count(kMostLabels));
    for (Label& l : s.labels) {
        l.part = r.u8();
        l.text = r.str(kMostText);
    }
    s.sight.reset();
    if (sight) {
        Sight v;
        v.reticle = r.u8(), v.color = r.u8(), v.intensity = r.u8();
        v.place = vector();
        v.edge = vector();
        s.sight = v;
    }
    s.decal.reset();
    if (decal) {
        Decal v;
        v.contents = r.u16();
        v.place = vector();
        s.decal = v;
    }
    s.flag.clear();
    if (flag) s.flag = r.str(kMostRefId);
    return r.done();
}

}  // namespace coop::ghost
