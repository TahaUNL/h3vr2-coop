// What bullets meet, what stops me, where the slots and the tag are.
#include <functional>

#include "game/bodies/shapes.hpp"
#include "helpers.hpp"

namespace coop::bodies {

using puppet::Links;

// ---- hit shapes

TEST(Boxes_AreThoseOfTheGame) {  // Player.Update_Hitboxes, UpdateHandHitbox
    const Pose eyes{{2, 1.65f, -3}, look(70, 30, 10)};
    const Pose wrists[2] = {{{1.7f, 1.2f, -2.8f}, turn(kY, 90)}, {{2.4f, 1.3f, -2.7f}, {}}};
    const GameBoxes s = game_boxes(eyes, 0, wrists);
    CHECK(s.head == eyes);
    CHECK(near(s.torso.p, {2, 0, -3}, 1e-6f));
    CHECK(near(s.torso.q, turn(kY, 70), 0.01f));  // turned like the head, not like the torso
    CHECK(std::fabs(s.height - 1.5f) < 1e-6f);
    CHECK(near(s.hand[1], Vec3{2.4f - 0.0201f, 1.3f - 0.0627f, -2.7f + 0.1159f}, 1e-5f));
    CHECK(near(s.hand[0], Vec3{1.7f + 0.1159f, 1.2f - 0.0627f, -2.8f - 0.0201f}, 1e-5f));  // the other palm is mirrored
    // With the crouch button the floor of his room is a metre below the ground. The game's capsule starts there,
    // and with it the part of the legs that takes a quarter of the damage.
    const GameBoxes low = game_boxes({{0, 0.65f, 0}, {}}, -1, wrists);
    CHECK(near(low.torso.p, {0, -1, 0}, 1e-6f) && std::fabs(low.height - 1.5f) < 1e-6f);
    CHECK_EQ(game_boxes({{0, 0.1f, 0}, {}}, 0, wrists).height, 0.0f);
}

TEST(Shapes_YawIsUnitysEulerAngle) {
    CHECK(std::fabs(euler_yaw(turn(kY, 30)) - 30 * kDegToRad) < 1e-5f);
    CHECK(std::fabs(euler_yaw(look(-115, 35)) + 115 * kDegToRad) < 1e-5f);
    CHECK(std::fabs(euler_yaw(turn(kZ, 70))) < 1e-5f);
    CHECK(std::fabs(euler_yaw(turn(kX, -57))) < 1e-5f);
    for (float down : {-90.0f, 90.0f}) CHECK(std::fabs(std::remainder(euler_yaw(look(40, down)) - 40 * kDegToRad, 2 * kPi)) < 1e-3f);
    Random random{1};
    for (int i = 0; i < 1000; i++) {
        const float yaw = between(random, -179, 179);
        CHECK(std::fabs(std::remainder(euler_yaw(look(yaw, between(random, -87, 87), between(random, -179, 179))) - yaw * kDegToRad, 2 * kPi)) < 1e-3f);
    }
}

// ---- blocker

TEST(Blocker_Rule) {
    const Vec3 his{0, 0, 0};
    const auto at = [&](Vec3 me, bool solid = true) { return blocker(me, his, 1.6f, solid); };
    CHECK(at({3, 0, 0}).on && at({3, 0, 0}).radius == 0.2f);
    CHECK(std::fabs(at({0.35f, 0, 0}).radius - (0.35f - 0.2f - 0.003f)) < 1e-6f);
    CHECK(!at({0.24f, 0, 0}).on && !at({0, 0, 0}).on);
    CHECK(!at({3, 0, 0}, false).on);
    CHECK(!at({0.3f, 1.5f, 0}).on);   // I fall on his head
    CHECK(at({0.4f, 1.2f, 0}).on);    // I stand on a crate beside him
    CHECK(!at({0.4f, -2.1f, 0}).on);  // I am on the floor below
    const Blocker b = at({1, 0, 0});
    CHECK(near(b.foot, {0, 0.1f, 0}, 1e-6f) && std::fabs(b.height - 1.8f) < 1e-6f);
    CHECK(std::fabs(blocker({1, 0, 0}, his, 2.0f, true).height - 2.15f) < 1e-6f);
}

namespace {

/// The game's mover of a player, as far as it matters here (KinematicCharacterMotor): it goes as far as it can,
/// stops a centimetre before an obstacle, slides along it, and is pushed out of one that has come into it.
struct Mover {
    Vec3 at;
    float pushed = 0, most_pushed = 0;  // by others: all of it, and the most in one step

    void step(Vec3 wish, const Blocker& b) {
        const float touch = kMoverRadius + b.radius;
        if (b.on) {
            Vec3 off = at - b.foot;
            off.y = 0;
            if (const float apart = length(off); apart < touch) {
                const float way = touch - apart + kMoverKeepsOff;
                at += normalized(off, kX) * way;
                pushed += way;
                most_pushed = std::max(most_pushed, way);
            }
        }
        // In small pieces, each slides along what it meets.
        const int pieces = std::max(int(length(wish) / 0.002f), 1);
        for (int i = 0; i < pieces; i++) {
            Vec3 next = at + wish / float(pieces);
            if (b.on) {
                Vec3 off = next - b.foot;
                off.y = 0;
                const float apart = length(off), before = length(Vec3{at.x - b.foot.x, 0, at.z - b.foot.z});
                if (apart < touch + kMoverKeepsOff && apart < before) {
                    const Vec3 out = normalized(off, kX);
                    const Vec3 piece = wish / float(pieces);
                    next = at + piece - out * std::min(dot(piece, out), 0.0f);
                }
            }
            at = next;
        }
    }
};

/// Two machines, each with its own player and an old picture of the other one.
struct Two {
    Mover a, b;
    double latency;
    std::vector<Vec3> past_a, past_b;
    float closest = 1e9f;
    static constexpr float kStep = 1.0f / 72;

    Two(Vec3 at_a, Vec3 at_b, double latency) : a{at_a}, b{at_b}, latency(latency) {}

    static Vec3 seen(const std::vector<Vec3>& past, double latency) {
        const int back = std::min(int(latency * 72), int(past.size()) - 1);
        return past[past.size() - 1 - size_t(back)];
    }
    template <class A, class B>
    void run(float seconds, A&& wish_a, B&& wish_b) {
        for (int i = 0; i < int(seconds * 72); i++) {
            past_a.push_back(a.at);
            past_b.push_back(b.at);
            const Vec3 b_here = seen(past_b, latency), a_there = seen(past_a, latency);
            const Blocker of_b = blocker(a.at, b_here, 1.6f, true), of_a = blocker(b.at, a_there, 1.6f, true);
            a.step(wish_a(a.at, b_here) * kStep, of_b);
            b.step(wish_b(b.at, a_there) * kStep, of_a);
            closest = std::min(closest, distance(a.at, b.at));
        }
    }
    float pushed() const { return std::max(a.pushed, b.pushed); }
};

const auto kStands = [](Vec3, Vec3) { return Vec3{}; };
constexpr double kLatencies[] = {0, 0.05, 0.12, 0.25};

}  // namespace

TEST(Blocker_IWalkIntoHim) {
    for (double latency : kLatencies) {
        Two two{{-3, 0, 0.02f}, {0, 0, 0}, latency};
        two.run(4, [](Vec3 me, Vec3 him) { return normalized(him - me) * 2.5f; }, kStands);
        const float apart = distance(two.a.at, two.b.at);
        CHECK_MSG(apart > 0.39f && apart < 0.43f, "%.0f ms: stopped at %.3f m", latency * 1000, apart);
        CHECK_MSG(two.pushed() == 0, "%.3f", two.pushed());
        // Pressing on for a minute does not bring me closer.
        two.run(60, [](Vec3 me, Vec3 him) { return normalized(him - me) * 2.5f; }, kStands);
        CHECK_MSG(two.closest > 0.39f, "%.0f ms: crept to %.3f m", latency * 1000, two.closest);
        CHECK_EQ(two.pushed(), 0.0f);
    }
}

TEST(Blocker_WeWalkIntoEachOther) {
    for (double latency : kLatencies)
        for (float speed : {1.0f, 2.5f, 5.0f}) {
            Two two{{-4, 0, 0.05f}, {4, 0, 0}, latency};
            const auto go = [&](Vec3 me, Vec3 him) { return normalized(him - me) * speed; };
            two.run(10, go, go);
            // Nobody is shoved. At high speed and a slow network they end up a little inside each other.
            CHECK_MSG(two.a.most_pushed < 0.012f && two.b.most_pushed < 0.012f, "%.0f ms, %.1f m/s: %.3f m in one step", latency * 1000, speed,
                      std::max(two.a.most_pushed, two.b.most_pushed));
            CHECK_MSG(two.pushed() < 0.05f, "%.0f ms, %.1f m/s: %.3f m", latency * 1000, speed, two.pushed());
            if (latency * speed < 0.15f) CHECK_MSG(two.closest > 0.25f, "%.0f ms, %.1f m/s: %.3f m apart", latency * 1000, speed, two.closest);
        }
}

TEST(Blocker_HeWalksIntoMeWhileIStand) {
    // I stand with my back to a wall; he runs at me. I must not feel anything.
    for (double latency : kLatencies) {
        Two two{{3, 0, 0}, {0, 0, 0}, latency};
        two.run(5, [](Vec3 me, Vec3 him) { return normalized(him - me) * 4.0f; }, kStands);
        CHECK_MSG(two.b.pushed == 0, "%.0f ms: %.3f m", latency * 1000, two.b.pushed);
    }
}

TEST(Blocker_StartInsideEachOtherAndLeave) {
    Random random{2};
    for (double latency : kLatencies)
        for (int i = 0; i < 80; i++) {
            const float apart = between(random, 0, 0.45f), where = between(random, 0, 2 * kPi);
            const Vec3 at = i == 0 ? Vec3{} : Vec3{std::sin(where), 0, std::cos(where)} * apart;
            Two two{{0, 0, 0}, at, latency};
            two.run(1, kStands, kStands);
            CHECK_EQ(two.pushed(), 0.0f);
            // Inside each other he may go wherever he likes, also straight through the other one. If they only
            // touch he may go everywhere but further in.
            const float direction = between(random, 0, 2 * kPi);
            const Vec3 way{std::sin(direction), 0, std::cos(direction)};
            if (length(at) > 0.25f && dot(way, normalized(at)) > 0) continue;
            two.run(1, [&](Vec3, Vec3) { return way * 1.5f; }, kStands);
            const float walked = dot(two.a.at, way);
            CHECK_MSG(walked > 1.4f, "%.0f ms, he is at %.2f %.2f, direction %.0f: only %.2f m", latency * 1000, at.x, at.z, direction * kRadToDeg, walked);
            CHECK_MSG(two.pushed() == 0, "%.3f %.3f", two.a.pushed, two.b.pushed);
        }
}

TEST(Blocker_CircleAroundEachOther) {
    for (double latency : kLatencies) {
        Two two{{-0.42f, 0, 0}, {0.42f, 0, 0}, latency};
        const auto round = [](Vec3 me, Vec3 him) {
            const Vec3 to = normalized(him - me);
            return (Vec3{to.z, 0, -to.x} + to * 0.6f) * 1.2f;  // sideways, and always pressing inwards
        };
        const Vec3 start = two.a.at;
        float walked = 0;
        Vec3 last = start;
        for (int i = 0; i < 60; i++) {
            two.run(0.5f, round, round);
            walked += distance(two.a.at, last);
            last = two.a.at;
        }
        CHECK_MSG(two.a.most_pushed < 0.012f && two.b.most_pushed < 0.012f, "%.0f ms: %.3f m in one step", latency * 1000, two.a.most_pushed);
        CHECK_MSG(two.pushed() < 0.6f, "%.0f ms: %.3f m in half a minute", latency * 1000, two.pushed());
        CHECK_MSG(walked > 12, "%.0f ms: stuck after %.1f m", latency * 1000, walked);
        if (latency < 0.1) CHECK_MSG(two.closest > 0.3f, "%.0f ms: %.3f m apart", latency * 1000, two.closest);
    }
}

// ---- slots, tag, mirror

TEST(Slots_HangWhereTheGameHasThem) {
    for (float yaw : {0.0f, 130.0f}) {
        const Pose eyes{{1, 1.6f, 2}, turn(kY, yaw)};
        const Links links = puppet::body_links({eyes, 0, yaw * kDegToRad});
        const auto from_torso = [&](Vec3 v) { return eyes.p + eyes.q * v; };  // Player.Torso
        CHECK(near(slot_place(links, eyes, local::kShoulder).p, from_torso({0.303f, -0.052f, -0.268f}), 1e-3f));
        CHECK(near(slot_place(links, eyes, local::kBackpack).p, from_torso({-0.303f, -0.052f, -0.268f}), 1e-3f));
        CHECK(near(slot_place(links, eyes, local::kChest).p, from_torso({0, -0.25f, 0}), 1e-3f));
        CHECK(near(slot_place(links, eyes, local::kBelt).p, from_torso({0, -0.5f, 0}), 1e-3f));
        CHECK(near(slot_place(links, eyes, local::kShoulder).q, eyes.q, 0.1f));
        CHECK(slot_place(links, eyes, local::kHat) == eyes);
    }
    // Kneeling, the rifle stays on his back and does not float behind it.
    const Pose eyes{{0, 0.9f, 0}, {}};
    const Links links = puppet::body_links({eyes, 0, 0});
    CHECK(puppet::nearest_link(links, slot_place(links, eyes, local::kShoulder).p).distance < 0.35f);
    CHECK(puppet::nearest_link(links, slot_place(links, eyes, local::kBelt).p).distance < 0.0f);
}

TEST(Tag_IsAboveTheHeadAndReadable) {
    const Vec3 eyes{1, 1.7f, 1};
    for (Vec3 viewer : {Vec3{1, 1.6f, 4}, Vec3{-5, 0.3f, 1}, Vec3{2, 9, 2}}) {
        const Pose tag = tag_place(eyes, viewer);
        CHECK(near(tag.p - kY * (kTagHeight / 2), eyes + kY * 0.23f, 1e-5f));
        CHECK(near(tag.q * kY, kY, 1e-5f));
        Vec3 look_at = tag.p - viewer;
        look_at.y = 0;
        CHECK(dot(tag.q * kZ, normalized(look_at)) > 0.9999f);  // a canvas is read along its forward axis
    }
    CHECK(finite(tag_place(eyes, eyes)));
    CHECK_EQ(bar_fill(1, 0.063f, 0.935f), 1.0f);
    CHECK_EQ(bar_fill(0, 0.063f, 0.935f), 0.0f);
    CHECK(std::fabs(bar_fill(0.5f, 0.063f, 0.935f) - 0.499f) < 1e-3f);
    CHECK_EQ(bar_fill(3, 0.063f, 0.935f), 1.0f);
}

TEST(Mirror_WhoIsSeen) {
    const Box box{{{10, 0, 0}, turn(kY, 90)}, {0, 1.5f, 2.3f}, {1.5f, 1.5f, 2.3f}};
    const Vec3 inside{12, 1.6f, 0}, edge{14.7f, 1.6f, 0}, outside{15, 1.6f, 0};
    CHECK(seen_in_mirror(box, true, inside, false));
    CHECK(!seen_in_mirror(box, false, inside, true));
    CHECK(!seen_in_mirror(box, true, edge, false) && seen_in_mirror(box, true, edge, true));
    CHECK(!seen_in_mirror(box, true, outside, true));
    CHECK(!seen_in_mirror(box, true, {8, 1.6f, 0}, true));
}

TEST(Body_IsHiddenFromInside) {
    const Links links = puppet::standing_links();
    CHECK(too_close(links, {0, 1.5f, 0.1f}));
    CHECK(too_close(links, {0, 1.5f, 0.18f}));
    CHECK(!too_close(links, {0, 1.5f, 0.2f}));
}

}  // namespace coop::bodies
