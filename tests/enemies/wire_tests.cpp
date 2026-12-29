// Every field and event: what is written is read back within its stated error, and nothing else is taken.
#include <cstdio>
#include <random>

#include "game/enemies/posture.hpp"
#include "game/enemies/wire.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::enemies;
using puppet::kLinks;

namespace {

struct Random {
    std::mt19937 r;
    explicit Random(u32 seed) : r(seed) {}
    u32 below(u32 n) { return n ? r() % n : 0; }
    float f(float lo, float hi) { return lo + (hi - lo) * float(r() / 4294967296.0); }
    bool chance(double p) { return r() / 4294967296.0 < p; }
    Vec3 vec(float size) { return {f(-size, size), f(-size, size), f(-size, size)}; }
    Quat turn() { return normalized(Quat{f(-1, 1), f(-1, 1), f(-1, 1), f(-1, 1)}); }
    Quat turn(float degrees) { return axis_angle(normalized(vec(1)), f(0, degrees) * kDegToRad); }
};

/// A body whose joints are closed (within `slack` metres), bent up to so many degrees per joint.
puppet::Links body(Random& r, Vec3 at, float bend, float slack) {
    puppet::Links links;
    links[puppet::kTorso] = {at, axis_angle({0, 1, 0}, r.f(-kPi, kPi)) * r.turn(bend)};
    const auto hang = [&](int link, int from, float side) {
        const Pose& a = links[size_t(from)];
        Pose& b = links[size_t(link)];
        b.q = normalized(a.q * r.turn(bend));
        b.p = a.point({0, side * 0.2f, 0}) + b.q * Vec3{0, side * 0.2f, 0} + r.vec(slack);
    };
    hang(puppet::kHead, puppet::kTorso, 1);
    hang(puppet::kUpperLegs, puppet::kTorso, -1);
    hang(puppet::kLowerLegs, puppet::kUpperLegs, -1);
    return links;
}

template <class T>
void refuses_damage(const T& value) {
    std::vector<u8> buffer;
    const Bytes whole = pack(buffer, value);
    T out{};
    CHECK(unpack(whole, out));
    for (size_t n = 0; n < whole.size(); n++) CHECK_MSG(!unpack(whole.first(n), out), "%zu of %zu bytes were enough", n, whole.size());
    std::vector<u8> longer(whole.begin(), whole.end());
    longer.push_back(0);
    CHECK(!unpack(longer, out));
}

}  // namespace

TEST(PostureKeepsEveryLinkWithinFiveMillimetresAndOneDegree) {
    Random r(1);
    std::vector<u8> buffer;
    size_t standing = 0, most = 0;
    float worst_place = 0, worst_turn = 0;
    for (int i = 0; i < 20000; i++) {
        Posture p;
        const int kind = i % 4;
        p.links = body(r, r.vec(300), kind == 0 ? 10.0f : 60.0f, kind == 0 ? 0.003f : 0.015f);
        if (kind == 2)
            for (Pose& link : p.links) link.p += r.vec(4);  // in pieces
        if (kind == 3) p.there = u8(r.below(16));
        p.cut = u8(r.below(4));
        p.pace = Pace(r.below(kPaces));
        const Bytes bytes = pack(buffer, p);
        most = std::max(most, bytes.size());
        if (kind == 0) standing += bytes.size();
        Posture q;
        REQUIRE(unpack(bytes, q));
        CHECK_EQ(int(q.there), int(p.there));
        CHECK_EQ(int(q.cut), int(p.cut));
        CHECK(q.pace == p.pace);
        for (int k = 0; k < kLinks; k++) {
            if (!(p.there >> k & 1)) continue;
            worst_place = std::max(worst_place, distance(p.links[size_t(k)].p, q.links[size_t(k)].p));
            worst_turn = std::max(worst_turn, angle_between(p.links[size_t(k)].q, q.links[size_t(k)].q) * kRadToDeg);
        }
    }
    std::printf("  standing: %.1f bytes, longest: %zu, off by %.2f mm and %.2f degrees at most\n", double(standing) / 5000, most,
                double(worst_place) * 1000, double(worst_turn));
    CHECK(worst_place < 0.0015f && worst_turn < 0.35f);
    CHECK(double(standing) / 5000 < 34 && most < 80);
}

TEST(PostureRefusesDamage) {
    Random r(2);
    for (int i = 0; i < 200; i++) {
        Posture p;
        p.links = body(r, r.vec(50), 40, 0.01f);
        p.there = u8(r.below(16));
        std::vector<u8> buffer;
        const Bytes whole = pack(buffer, p);
        Posture out;
        for (size_t n = 0; n < whole.size(); n++) CHECK(!unpack(whole.first(n), out));
        for (int k = 0; k < 50; k++) {
            std::vector<u8> junk(r.below(60));
            for (u8& b : junk) b = u8(r.below(256));
            if (unpack(junk, out))
                for (const Pose& link : out.links) CHECK(finite(link));
        }
    }
}

TEST(FieldsComeBack) {
    Random r(3);
    std::vector<u8> buffer;
    for (int i = 0; i < 3000; i++) {
        EnemyInfo info;
        info.profile = i % 3 ? "extref://footlong.base/SosigProfile/SProfile_SoSecGuard_T0" : "extref://footlong.base/Blank Sosig Profile";
        info.seed = i32(r.r());
        info.clothes.resize(r.below(kMostClothes + 1));
        for (u16& c : info.clothes) c = u16(r.r());
        EnemyInfo info2;
        CHECK(unpack(pack(buffer, info), info2) && info2 == info);

        Look look;
        look.team = u8(r.below(3));
        look.worn = r.r();
        look.growths = r.chance(0.5) ? 0 : u64(r.r()) << 32 | r.r();
        for (auto& id : look.became)
            if (r.chance(0.2)) id = 1 + r.below(1u << 24);
        Look look2;
        CHECK(unpack(pack(buffer, look), look2) && look2 == look);

        Life life;
        life.body = Body(r.below(3));
        life.burst = u8(r.below(16));
        life.cut = u8(r.below(16));
        life.killer = r.chance(0.3) ? rep::kNoPeer : rep::PeerId(r.below(4));
        for (int k = 0; k < kLinks; k++)
            if (life.burst >> k & 1) life.force[size_t(k)] = u8(r.below(16));
        life.since = r.below(1u << 30) * 0.01;
        Life life2;
        CHECK(unpack(pack(buffer, life), life2));
        CHECK(std::fabs(life2.since - life.since) < 0.006);
        life2.since = life.since;
        CHECK(life2 == life);
        CHECK(buffer.size() <= 8);

        Wound wound{r.f(0, 200), u8(r.below(4)), r.vec(0.4f), normalized(r.vec(1)), r.f(0, 10000)}, wound2;
        CHECK(unpack(pack(buffer, wound), wound2));
        CHECK(std::fabs(wound2.rate - wound.rate) <= wound.rate * 0.001f + 0.001f && wound2.link == wound.link);
        CHECK(distance(wound2.at, wound.at) < 0.001f && dot(wound2.direction, wound.direction) > 0.999f);
        CHECK(std::fabs(wound2.since - wound.since) < 0.006);

        DroneLife drone;
        drone.is = u8(r.r());
        drone.killer = r.chance(0.3) ? rep::kNoPeer : rep::PeerId(r.below(4));
        for (u32 n = r.below(9); n > 0; n--) drone.beams.push_back(1 + r.below(1u << 24));
        if (drone.destroyed()) drone.end = {r.vec(100), r.turn()};
        DroneLife drone2;
        CHECK(unpack(pack(buffer, drone), drone2));
        CHECK(drone2.is == drone.is && drone2.killer == drone.killer && drone2.beams == drone.beams);
        CHECK(distance(drone2.end.p, drone.end.p) < 0.001f && angle_between(drone2.end.q, drone.end.q) < 0.01f);

        DronePose pose{{r.vec(100), r.turn()}, u8(r.below(4)), Pace(r.below(kPaces))}, pose2;
        CHECK(unpack(pack(buffer, pose), pose2));
        CHECK(pose2.cut == pose.cut && pose2.pace == pose.pace && buffer.size() <= 14);
        CHECK(distance(pose2.pose.p, pose.pose.p) < 0.001f && angle_between(pose2.pose.q, pose.pose.q) < 0.01f);

        TurretAim aim;
        aim.at = TurretAim::At(r.below(4));
        if (aim.at == TurretAim::At::Player) aim.player = rep::PeerId(r.below(4));
        if (aim.at == TurretAim::At::Enemy) aim.enemy = 1 + r.below(1u << 24);
        if (aim.at != TurretAim::At::Nobody) aim.sees = r.chance(0.5);
        aim.shocked = r.chance(0.3), aim.chaffed = r.chance(0.3);
        if (aim.at != TurretAim::At::Nobody && !aim.sees) aim.last_seen = r.vec(100), aim.seen_ago = r.f(0, 12);
        aim.rest.reset();
        if (r.chance(0.7)) aim.rest = {r.chance(0.5), r.chance(0.5) ? 1.0f : r.f(0, 1), full_circle(r.f(-1000, 1000))};
        TurretAim aim2;
        CHECK(unpack(pack(buffer, aim), aim2));
        CHECK(distance(aim2.last_seen, aim.last_seen) < 0.001f && std::fabs(aim2.seen_ago - aim.seen_ago) < 0.03f);
        aim2.last_seen = aim.last_seen, aim2.seen_ago = aim.seen_ago;
        REQUIRE(aim2.rest.has_value() == aim.rest.has_value());
        if (aim.rest) {
            CHECK(aim.rest->turned >= 0 && aim.rest->turned < 360 && aim2.rest->turned >= 0 && aim2.rest->turned < 360);
            CHECK(std::fabs(std::remainder(aim2.rest->turned - aim.rest->turned, 360.0f)) < 0.05f && std::fabs(aim2.rest->lift - aim.rest->lift) < 0.003f);
            aim.rest->turned = aim2.rest->turned, aim.rest->lift = aim2.rest->lift;
        }
        CHECK(aim2 == aim);

        Order order;
        order.what = Order::What(r.below(2));
        if (order.what == Order::What::MakeEnemy) {
            order.profile = info.profile;
            order.team = u8(r.below(3));
            order.neutral = r.chance(0.5), order.passive = r.chance(0.5), order.immortal = r.chance(0.5);
            order.own_stats = r.chance(0.5);
            if (order.own_stats)
                for (u8& s : order.stats) s = u8(r.below(11));
        }
        const GrowthHit hit{u8(r.below(kMostGrowths))};
        GrowthHit hit2;
        CHECK(unpack(pack(buffer, hit), hit2) && hit2.point == hit.point);
        if (order.what != Order::What::Remove) order.at = r.vec(100), order.yaw = r.f(-3.1f, 3.1f);
        Order order2;
        CHECK(unpack(pack(buffer, order), order2));
        CHECK(distance(order2.at, order.at) < 0.001f && std::fabs(order2.yaw - order.yaw) < 0.002f);
        order2.at = order.at, order2.yaw = order.yaw;
        CHECK(order2 == order);
    }
    for (int m = 0; m <= int(Mood::Fleeing); m++) {
        Mood mood{};
        CHECK(unpack(pack(buffer, Mood(m)), mood) && mood == Mood(m));
    }
}

TEST(FieldsRefuseDamage) {
    EnemyInfo info{"extref://footlong.base/SosigProfile/SProfile_Greydog_Fast", 12345, {1, 200, 844}};
    refuses_damage(info);
    Look look;
    look.worn = 5;
    look.became[1] = 77;
    refuses_damage(look);
    refuses_damage(Life{Body::Dead, 8, 0, {0, 0, 0, 9}, 2, 100});
    refuses_damage(Wound{10, 2, {0.1f, 0, 0}, {1, 0, 0}, 5});
    refuses_damage(Mood::Fleeing);
    refuses_damage(DroneInfo{800, DroneKind::Hauler});
    refuses_damage(DroneLife{DroneLife::kDestroyed, 1, {5, 9}, {{1, 2, 3}, {}}});
    refuses_damage(DronePose{{{1, 2, 3}, {}}, 1, Pace::Slow});
    refuses_damage(Steal{3, 1});
    refuses_damage(BodyPull{1, 2, true, true, {{0.1f, 0, -0.2f}, {1, 2, 3}, {}}, 0.5f});
    refuses_damage(BodyPull{0, 3, false, false, {}});
    Order order;
    order.profile = "extref://footlong.base/SosigProfile/X";
    order.own_stats = true;
    refuses_damage(order);

    Random r(4);
    EnemyInfo a;
    Look b;
    Life c;
    Wound d;
    DroneLife e;
    TurretAim f;
    Order g;
    Steal h;
    BodyPull k;
    for (int i = 0; i < 50000; i++) {
        std::vector<u8> junk(r.below(40));
        for (u8& x : junk) x = u8(r.below(4) ? r.below(256) : r.below(3));
        unpack(junk, a), unpack(junk, b), unpack(junk, c), unpack(junk, f), unpack(junk, g);
        if (unpack(junk, d)) CHECK(std::isfinite(d.rate) && finite(d.at) && finite(d.direction));
        if (unpack(junk, e)) CHECK(e.beams.size() <= kMostBeams && finite(e.end));
        if (unpack(junk, h)) CHECK(h.piece < kMostClothes && h.hand <= 1);
        if (unpack(junk, k)) CHECK(k.hand <= 1 && k.link < kLinks && finite(k.how.at) && finite(k.how.hand) && finite(k.how.turn) && k.arm >= 0 && k.arm <= 4);
        CHECK(a.clothes.size() <= size_t(kMostClothes) && u8(c.body) <= 2);
    }
}

TEST(BleedingFollowsTheGame) {
    for (float start : {0.2f, 1.0f, 5.0f, 30.0f, 150.0f}) {
        // SosigBody.OnUpdate, 72 times a second.
        float rate = start, since = 0;
        const float dt = 1.0f / 72;
        for (int i = 0; i < 72 * 20; i++) {
            // Near its end the one has stopped and the other not yet.
            const float left = bled(start, double(i) * double(dt));
            CHECK_MSG(std::fabs(left - rate) < 0.02f + start * 0.004f || (rate < 0.12f && left < 0.12f), "start %g, after %g s: %g, not %g", double(start),
                      i / 72.0, double(left), double(rate));
            if (rate > 0.1f) rate = std::max(rate - dt * (0.5f * rate + 0.2f + 0.1f * clamp01(since / 5)), 0.0f);
            since += dt;
        }
    }
    CHECK_EQ(bled(0, 1), 0.0f);
    CHECK_EQ(bled(-3, 1), 0.0f);
}

TEST(JointsStayClosedBetweenTwoSamples) {
    Random r(5);
    for (int i = 0; i < 500; i++) {
        Posture a, b;
        const Vec3 at = r.vec(50);
        a.links = body(r, at, 40, 0), b.links = body(r, at + r.vec(0.3f), 40, 0);
        for (float u : {0.0f, 0.25f, 0.5f, 0.9f, 1.0f, 1.5f}) {
            const Posture p = blend(rep::Stretch<Posture>{a, a, b, b, 0, 0.055f, 0, u});
            for (int k = 1; k < kLinks; k++) {
                const float open = distance(puppet::upper_joint(p.links[size_t(k - 1)]), puppet::lower_joint(p.links[size_t(k)]));
                CHECK_MSG(open < 0.001f, "joint %d open by %g mm at %g", k, double(open) * 1000, double(u));
            }
        }
        const Posture end = blend(rep::Stretch<Posture>{a, a, b, b, 0, 0.055f, 0, 1.0f});
        CHECK(!differs(b, end));
    }
}

TEST(ALinkThatBurstsBetweenTwoSamplesDoesNotMoveTheOthers) {
    Random r(6);
    for (int gone = 0; gone < kLinks; gone++) {
        Posture a, b;
        a.links = body(r, {1, 1, 1}, 30, 0);
        b = a;
        b.there = kAllLinks & ~(1u << gone);
        b.links[size_t(gone)] = {};
        for (float u : {0.0f, 0.3f, 0.99f, 1.0f}) {
            const Posture p = blend(rep::Stretch<Posture>{a, a, b, b, 0, 0.055f, 0, u});
            CHECK_EQ(int(p.there), int(u < 1 ? a.there : b.there));
            for (int k = 0; k < kLinks; k++)
                if (k != gone || u < 1) CHECK(distance(p.links[size_t(k)].p, a.links[size_t(k)].p) < 0.001f);
        }
        hang_missing(b);
        const float off = distance(b.links[size_t(gone)].p, a.links[size_t(gone)].p);
        CHECK_MSG(off < 0.25f, "link %d hangs %g m away", gone, double(off));
    }
}
