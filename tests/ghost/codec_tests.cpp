// The fields as bytes: every number comes back within its stated error, and nothing that is broken gets through.
#include <algorithm>
#include <cmath>
#include <limits>

#include "fake_game.hpp"

using namespace coop;
using namespace coop::ghost;
using namespace coop::ghost::test;

namespace {

constexpr float kFloatNoise = 4e-7f;  // of positions within a few metres
constexpr float kAngleError = 0.0434f, kAngleNoise = 0.0002f;  // degrees

template <class F>
std::vector<u8> bytes_of(F&& write) {
    std::vector<u8> bytes;
    Writer w(bytes);
    write(w);
    CHECK(w.ok());
    return bytes;
}

float step_error(Vec3 a, Vec3 b) { return std::max({std::fabs(a.x - b.x), std::fabs(a.y - b.y), std::fabs(a.z - b.z)}); }

Part random_part(Random& random) {
    Part p;
    p.kind = random.chance(0.7) ? PartKind::Mesh : PartKind::Skinned;
    p.rest = {random.vec(1.8f), random.rotation()};
    p.rest_scale = random.chance(0.6) ? Vec3{1, 1, 1} : Vec3{random.real(0.003f, 3), random.real(-2, -0.01f), random.real(0.01f, 100)};
    p.visible = random.chance(0.7);
    p.mesh = u16(random.below(1000));
    p.material = u16(random.below(1000));
    p.blend = random.chance(0.5) ? random.real(0, 100) : 0;
    return p;
}

PartState random_state(Random& random, const Part& p) {
    PartState s = rest_of(p);
    s.visible = random.chance(0.9);
    if (!s.visible) return s;
    const float far = random.chance(0.1) ? 3.2f : random.chance(0.5) ? 0.15f : 0.002f;
    if (random.chance(0.6)) s.pose.p += random.chance(0.5) ? random.vec(far) : Vec3{0, 0, random.real(-far, far)};
    if (random.chance(0.6)) s.pose.q = normalized(s.pose.q * (random.chance(0.3) ? random.rotation() : random.small_rotation(0.6f)));
    if (random.chance(0.3)) s.scale = scale(s.scale, {random.real(0, 2), 1, random.real(-1, 3)});
    if (random.chance(0.2)) s.mesh = u16(random.below(1000));
    if (random.chance(0.2)) s.material = u16(random.below(1000));
    if (p.kind == PartKind::Skinned && random.chance(0.5)) s.blend = random.real(0, 100);
    return s;
}

TEST(Codec_PartsComeBackWithinTheirError) {
    Random random(1);
    size_t most = 0;
    for (int i = 0; i < 100000; i++) {
        const Part p = random_part(random);
        const PartState sent = random_state(random, p);
        const std::vector<u8> bytes = bytes_of([&](Writer& w) { write_part(p, sent, w); });
        most = std::max(most, bytes.size());
        PartChange change;
        REQUIRE(read_part(bytes, change));
        const PartState got = apply(p, change);
        REQUIRE(got.visible == sent.visible);
        if (!sent.visible) {
            CHECK_EQ(bytes.size(), 1u);
            continue;
        }
        CHECK(step_error(got.pose.p, sent.pose.p) <= kLengthStep / 2 + kFloatNoise * 2);
        CHECK(degrees(got.pose.q, sent.pose.q) <= kAngleError + kAngleNoise);
        for (float Vec3::*axis : {&Vec3::x, &Vec3::y, &Vec3::z})
            CHECK(std::fabs(got.scale.*axis - sent.scale.*axis) <= std::fabs(p.rest_scale.*axis) * (kRatioStep / 2 + 1e-6f));
        CHECK(got.mesh == sent.mesh && got.material == sent.material);
        CHECK(std::fabs(got.blend - sent.blend) <= (p.kind == PartKind::Skinned ? 0.5f : 0));
    }
    CHECK(most <= 26);
}

TEST(Codec_RestIsExact) {
    Random random(2);
    for (int i = 0; i < 1000; i++) {
        const Part p = random_part(random);
        const std::vector<u8> bytes = bytes_of([](Writer& w) { write_rest(w); });
        CHECK_EQ(bytes.size(), 1u);
        PartChange change;
        CHECK(read_part(bytes, change));
        CHECK(apply(p, change) == rest_of(p));
    }
}

/// What the moving parts of guns cost.
TEST(Codec_MovingPartsAreSmall) {
    Random random(3);
    double slide = 0, hinge = 0, both = 0, round = 0, spent = 0;
    const int n = 2000;
    for (int i = 0; i < n; i++) {
        Part p;
        p.rest = {{0, 0.05f, 0.02f}, axis_angle({1, 0, 0}, -kPi / 2)};
        PartState s = rest_of(p);
        s.visible = true;
        const auto size = [&](PartState state) { return double(bytes_of([&](Writer& w) { write_part(p, state, w); }).size()); };
        PartState a = s, b = s, c = s;
        a.pose.p.z += random.real(-0.05f, 0);
        b.pose.q = normalized(p.rest.q * axis_angle({1, 0, 0}, random.real(0, 0.6f)));
        c.pose = {p.rest.p + random.vec(0.1f), normalized(p.rest.q * random.small_rotation(1))};
        slide += size(a), hinge += size(b), both += size(c);
        RoundState r{Item(random.below(845)), random.chance(0.5), {random.vec(0.4f), random.rotation()}};
        round += double(bytes_of([&](Writer& w) { write_round(r, w); }).size());
        r.thrown = {5, r.type, {random.vec(0.2f), random.rotation()}};
        spent += double(bytes_of([&](Writer& w) { write_round(r, w); }).size());
    }
    std::printf("    bytes per part: slide %.1f, hinge %.1f, everything %.1f; round %.1f, with a case that has left %.1f\n", slide / n, hinge / n, both / n, round / n, spent / n);
    CHECK(slide / n <= 4);
    CHECK(hinge / n <= 4);
    CHECK(both / n <= 12);
    CHECK(round / n <= 15);
    CHECK((spent - round) / n <= 12);
}

TEST(Codec_RoundsComeBackWithinTheirError) {
    Random random(4);
    for (int i = 0; i < 50000; i++) {
        RoundState sent;
        if (random.chance(0.9)) sent = {Item(random.below(16384)), random.chance(0.5), {random.vec(3), random.rotation()}};
        if (random.chance(0.5)) sent.thrown = {u8(random.from(1, kThrownRound)), Item(random.below(16384)), {random.vec(3), random.rotation()}};
        const std::vector<u8> bytes = bytes_of([&](Writer& w) { write_round(sent, w); });
        RoundState got;
        REQUIRE(read_round(bytes, got));
        CHECK(got.type == sent.type && got.fired == sent.fired);
        CHECK(got.thrown.count == sent.thrown.count && got.thrown.type == sent.thrown.type);
        CHECK(distance(got.thrown.from.p, sent.thrown.from.p) < 0.001f && degrees(got.thrown.from.q, sent.thrown.from.q) < 1);
        CHECK(step_error(got.pose.p, sent.pose.p) <= kLengthStep / 2 + kFloatNoise);
        CHECK(degrees(got.pose.q, sent.pose.q) <= kAngleError + kAngleNoise);
    }
}

TEST(Codec_NumbersThatAreNoneBecomeHarmless) {
    const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    Part p;
    p.rest = {{0.1f, 0.2f, 0.3f}, axis_angle({0, 1, 0}, 1)};
    for (float bad : {nan, inf, -inf, 1e30f, -1e30f}) {
        PartState s = rest_of(p);
        s.visible = true;
        s.pose.p.x = bad;
        s.pose.q.y = bad;
        s.scale.z = bad;
        s.blend = bad;
        PartChange change;
        REQUIRE(read_part(bytes_of([&](Writer& w) { write_part(p, s, w); }), change));
        const PartState got = apply(p, change);
        CHECK(finite(got.pose) && finite(got.scale) && std::isfinite(got.blend));
        CHECK(std::fabs(got.pose.p.x) < 4);
        RoundState r;
        REQUIRE(read_round(bytes_of([&](Writer& w) { write_round({3, false, {{bad, 0, 0}, {bad, 0, 0, 1}}}, w); }), r));
        CHECK(finite(r.pose));
    }
}

Meta random_meta(Random& random) {
    Meta m;
    m.live = true;
    m.look = u8(random.below(256));
    const double parts = random.real(0, 1), rounds = random.real(0, 0.5f);
    for (int i = 0; i < random.from(0, kMostParts); i++) m.parts.set(size_t(i), random.chance(parts));
    for (int i = 0; i < random.from(0, kMostRounds); i++) m.rounds.set(size_t(i), random.chance(rounds));
    return m;
}

TEST(Codec_MetaComesBack) {
    Random random(5);
    for (int i = 0; i < 5000; i++) {
        const Meta sent = i ? random_meta(random) : Meta{};
        const std::vector<u8> bytes = bytes_of([&](Writer& w) { write_meta(sent, w); });
        CHECK(bytes.size() <= 17 && !bytes.empty());
        Meta got;
        CHECK(read_meta(bytes, got));
        CHECK(got == sent);
    }
}

Look random_look(Random& random) {
    Look l;
    l.number = u8(random.from(1, 255));
    l.generation = u8(random.below(256));
    l.time = u32(random.below(1 << 30));
    LookState& s = l.state;
    s.laser = random.chance(0.5), s.activated = random.chance(0.2);
    s.stacks.resize(size_t(random.below(int(kMostStacks) + 1)));
    for (Stack& stack : s.stacks) {
        const Item type = Item(random.below(16384));
        for (int i = random.below(int(kMostShells) + 1); i > 0; i--) stack.shells.push_back({random.chance(0.8) ? type : Item(random.below(16384)), random.chance(0.05)});
        stack.top_moves = !stack.shells.empty() && random.chance(0.3);
        l.tables.push_back(stack.shells.empty() ? u8(0) : u8(random.below(int(kMostTables))));
    }
    const auto vec4 = [&] { return Vec4{random.real(-1, 1), random.real(-1, 1), random.real(0, 90), random.real(0, 90)}; };
    if (random.chance(0.4)) s.sight = Sight{u8(random.below(9)), u8(random.below(9)), u8(random.below(9)), vec4(), vec4()};
    if (random.chance(0.2)) s.decal = Decal{Item(random.below(845)), vec4()};
    if (random.chance(0.2)) s.flag = "extref://footlong.base/Flag_" + std::to_string(random.below(1000));
    for (int i = random.below(4); i > 0; i--) s.labels.push_back({u8(random.below(95)), std::to_string(random.below(100000)) + " J \xC3\xA9"});
    return l;
}

TEST(Codec_LookComesBackExactly) {
    Random random(6);
    Look got;  // used again: nothing of the last one may stay
    for (int i = 0; i < 5000; i++) {
        const Look sent = random_look(random);
        REQUIRE(read_look(bytes_of([&](Writer& w) { write_look(sent, w); }), got));
        CHECK(got.number == sent.number && got.generation == sent.generation && got.time == sent.time);
        CHECK(got.state == sent.state);
        CHECK(got.tables == sent.tables);
    }
}

TEST(Codec_SeatsComeBackWithinTheirError) {
    Random random(7);
    SeatPlan got;
    for (int i = 0; i < 500; i++) {
        SeatPlan sent;
        sent.generation = u8(random.below(256));
        for (int s = random.below(int(kMostStacks) + 1); s > 0; s--) sent.mounts.push_back({random.vec(1), random.rotation()});
        for (int t = random.below(int(kMostTables) + 1); t > 0; t--) {
            SeatTable& table = sent.tables.emplace_back();
            for (int k = random.below(60); k > 0; k--) table.push_back({random.vec(1.6f), random.rotation()});
        }
        REQUIRE(read_seats(bytes_of([&](Writer& w) { write_seats(sent, w); }), got));
        REQUIRE(got.generation == sent.generation && got.mounts.size() == sent.mounts.size() && got.tables.size() == sent.tables.size());
        const auto close = [](const Pose& a, const Pose& b) {
            return step_error(a.p, b.p) <= kLengthStep / 2 + kFloatNoise && degrees(a.q, b.q) <= kAngleError + kAngleNoise;
        };
        for (size_t m = 0; m < sent.mounts.size(); m++) CHECK(close(got.mounts[m], sent.mounts[m]));
        for (size_t t = 0; t < sent.tables.size(); t++) {
            REQUIRE(got.tables[t].size() == sent.tables[t].size());
            for (size_t k = 0; k < sent.tables[t].size(); k++) CHECK(close(got.tables[t][k], sent.tables[t][k]));
        }
    }
    SeatPlan full;
    Prefab two_columns;
    full.mounts.resize(1);
    full.tables.resize(2);
    for (int k = 0; k < 30; k++) full.tables[0].push_back(seat_pose(two_columns, k, 30)), full.tables[1].push_back(seat_pose(two_columns, k, 29));
    const size_t size = bytes_of([&](Writer& w) { write_seats(full, w); }).size();
    std::printf("    both seat tables of a magazine with 30 rounds: %d bytes\n", int(size));
    CHECK(size < 400);
}

/// Every value that is cut anywhere, or has something behind it, is refused.
TEST(Codec_HalfAValueIsNoValue) {
    Random random(8);
    const auto check = [](const char* what, std::vector<u8> bytes, auto&& read) {
        for (size_t n = 0; n < bytes.size(); n++) CHECK_MSG(!read(Bytes(bytes.data(), n)), "%s: %d of %d bytes", what, int(n), int(bytes.size()));
        CHECK(read(Bytes(bytes)));
        bytes.push_back(0);
        CHECK_MSG(!read(Bytes(bytes)), "%s with a byte too many", what);
    };
    for (int i = 0; i < 300; i++) {
        const Part p = random_part(random);
        const PartState s = random_state(random, p);
        check("part", bytes_of([&](Writer& w) { write_part(p, s, w); }), [](Bytes b) { PartChange c; return read_part(b, c); });
        check("round", bytes_of([&](Writer& w) { write_round({5, true, {random.vec(1), random.rotation()}}, w); }), [](Bytes b) { RoundState r; return read_round(b, r); });
        check("look", bytes_of([&](Writer& w) { write_look(random_look(random), w); }), [](Bytes b) { Look l; return read_look(b, l); });
        SeatPlan plan;
        plan.mounts.resize(2);
        for (int k = 0; k < 9; k++) plan.tables.resize(1), plan.tables[0].push_back({random.vec(1), random.rotation()});
        check("seats", bytes_of([&](Writer& w) { write_seats(plan, w); }), [](Bytes b) { SeatPlan q; return read_seats(b, q); });
        // A meta of one byte is one that has ended.
        const std::vector<u8> meta = bytes_of([&](Writer& w) { write_meta(random_meta(random), w); });
        for (size_t n = 2; n < meta.size(); n++) {
            Meta m;
            CHECK(!read_meta(Bytes(meta.data(), n), m));
        }
    }
}

TEST(Codec_GarbageDoesNoHarm) {
    Random random(9);
    std::vector<u8> bytes;
    int read = 0;
    for (int i = 0; i < 200000; i++) {
        bytes.resize(size_t(random.below(60)));
        for (u8& b : bytes) b = u8(random.below(256));
        PartChange c;
        RoundState r;
        Meta m;
        Look l;
        SeatPlan q;
        if (read_part(bytes, c)) {
            read++;
            CHECK(finite(c.move) && finite(c.turn) && finite(c.grow) && std::isfinite(c.blend));
        }
        if (read_round(bytes, r)) {
            read++;
            CHECK(finite(r.pose));
        }
        read_meta(bytes, m);
        if (read_look(bytes, l) && l.state.sight) CHECK(std::isfinite(l.state.sight->place.x));
        read_seats(bytes, q);
    }
    CHECK(read > 100);
}

TEST(Codec_LookTimeGoesRound) {
    CHECK(is_due(look_time(10), 10));
    CHECK(is_due(look_time(10), 10.5));
    CHECK(!is_due(look_time(10.1), 10));
    const double round = 429496.7296;
    CHECK(is_due(look_time(round - 0.01), round + 0.01));
    CHECK(!is_due(look_time(round + 0.01), round - 0.01));
}

}  // namespace
