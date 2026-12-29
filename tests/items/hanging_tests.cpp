// What hangs on a friend touches his clothes: the measures of real pockets and of real things, every way round.
#include <cmath>

#include "game/items/hanging.hpp"
#include "game/local_player.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::items;

namespace {

constexpr float kDegrees = kPi / 180;

struct Pocket {
    const char* name;
    int slot;
    Vec3 at;       // in the space of the torso of a figure that stands
    float turned;  // degrees
};
// On his side, in front, at his back, one after the other along a belt, above each other on a vest; in the middle of his chest; beside his head.
const Pocket kPockets[] = {
    {"holster", local::kBelt, {0.240f, -0.1f, 0.050f}, 90},        {"holster in front", local::kBelt, {0.110f, -0.1f, 0.290f}, 30},
    {"behind the hip", local::kBelt, {-0.240f, -0.1f, -0.040f}, -90}, {"magazine in front", local::kBelt, {-0.020f, -0.1f, 0.230f}, 90},
    {"magazine beside it", local::kBelt, {-0.089f, -0.1f, 0.218f}, 71}, {"magazine at the side", local::kBelt, {-0.231f, -0.1f, 0.050f}, 12},
    {"magazine on the vest", local::kChest, {0.170f, 0.06f, 0.160f}, -55}, {"small one on the vest", local::kChest, {-0.260f, 0.03f, 0.160f}, -50},
    {"high on the vest", local::kChest, {0.125f, 0.21f, 0.225f}, 45}, {"rifle on the vest", local::kChest, {0, 0.17f, 0.1f}, 0},
    {"shoulder", local::kShoulder, {0.303f, 0.448f, -0.168f}, 0},
};

struct Thing {
    const char* name;
    Vec3 low, high;  // as it hangs, around the middle of the pocket
};
const Thing kThings[] = {
    {"pistol", {-0.017f, -0.143f, -0.061f}, {0.016f, 0.077f, 0.076f}},       {"revolver", {-0.021f, -0.216f, -0.075f}, {0.021f, 0.078f, 0.067f}},
    {"pistol magazine", {-0.014f, -0.055f, -0.018f}, {0.014f, 0.069f, 0.020f}}, {"rifle magazine", {-0.015f, -0.038f, -0.069f}, {0.015f, 0.187f, 0.117f}},
    {"grenade", {-0.052f, -0.029f, -0.031f}, {0.031f, 0.060f, 0.031f}},      {"knife", {-0.011f, -0.254f, -0.034f}, {0.011f, 0.077f, 0.013f}},
    {"carbine", {-0.028f, -0.543f, -0.085f}, {0.037f, 0.232f, 0.133f}},      {"long rifle", {-0.024f, -0.964f, -0.118f}, {0.038f, 0.318f, 0.082f}},
};

/// The same thing with its root somewhere else and turned, as they really are: the pocket does not hold them by the root.
Hung hung(const Thing& t, const Pocket& p, float turned, Measures& m) {
    static const Pose root_in_pocket{{0.013f, 0.045f, -0.06f}, axis_angle({1, 0, 0}, 90 * kDegrees)};
    const Pose pocket_in_root = inverse(root_in_pocket);
    const Vec3 half = (t.high - t.low) * 0.5f, turned_half = pocket_in_root.q * half;
    m.middle = pocket_in_root.point((t.low + t.high) * 0.5f);
    m.half = {std::fabs(turned_half.x), std::fabs(turned_half.y), std::fabs(turned_half.z)};
    m.hook = pocket_in_root.p;
    return {&m, Pose{p.at, axis_angle({0, 1, 0}, (p.turned + turned) * kDegrees)} * root_in_pocket, 1};
}

/// The nearest point of its box to the axis of his body, looked for everywhere on it.
float nearest(const Hung& h, Vec3 moved) {
    float best = 1e9f;
    const Measures& m = *h.measures;
    for (int face = 0; face < 6; face++)
        for (int i = 0; i <= 60; i++)
            for (int k = 0; k <= 60; k++) {
                float e[3];
                e[face / 2] = face & 1 ? 1.0f : -1.0f;
                e[(face / 2 + 1) % 3] = float(i) / 30 - 1;
                e[(face / 2 + 2) % 3] = float(k) / 30 - 1;
                const Vec3 p = h.at.point((m.middle + Vec3{e[0] * m.half.x, e[1] * m.half.y, e[2] * m.half.z}) * h.scale) + moved;
                best = std::min(best, std::hypot(p.x, p.z));
            }
    return best;
}

float clothes(int slot) { return slot == local::kShoulder ? 0.2f : slot == local::kChest ? 0.182f : 0.178f; }

}  // namespace

TEST(Hanging_TouchesHisClothes) {
    for (const Pocket& p : kPockets)
        for (const Thing& t : kThings)
            for (float turned = 0; turned < 360; turned += 90) {
                Measures m;
                const Hung h = hung(t, p, turned, m);
                CHECK(length(h.at.point(m.hook) - p.at) < 1e-4f);
                const Vec3 move = to_his_clothes({&h, 1}, p.slot);
                const float gap = nearest(h, move) - clothes(p.slot);
                CHECK_MSG(gap > 0 && gap < 0.006f, "%s, %s, turned by %.0f: %.1f cm from his clothes, moved by %.3f %.3f %.3f", p.name, t.name, double(turned), double(gap * 100), double(move.x), double(move.y), double(move.z));
                // Straight out or in: what is beside each other on a belt stays beside each other, and at its height.
                const Vec3 middle = p.at + move;
                if (std::hypot(p.at.x, p.at.z) > 0.05f) CHECK_MSG(std::fabs(middle.x * p.at.z - middle.z * p.at.x) < 1e-4f && dot(Vec3{middle.x, 0, middle.z}, Vec3{p.at.x, 0, p.at.z}) > 0, "%s, %s: it goes around him", p.name, t.name);
                if (p.slot != local::kShoulder) CHECK_EQ(move.y, 0.0f);
            }
}

TEST(Hanging_OnTheShoulderItIsAtHisShoulder) {
    const Pocket& shoulder = kPockets[std::size(kPockets) - 1];
    const auto drop = [&](const Thing& t) {
        Measures m;
        const Hung h = hung(t, shoulder, 0, m);
        return to_his_clothes({&h, 1}, local::kShoulder).y;
    };
    CHECK(std::fabs(drop(kThings[6]) + 0.2f) < 1e-3f);  // a carbine, and a pistol that somebody has put there
    CHECK(std::fabs(drop(kThings[0]) + 0.2f) < 1e-3f);
    CHECK(std::fabs(drop(kThings[7])) < 1e-3f);         // this one is in the floor as soon as he crouches
    // One in between comes down as far as it can.
    const Thing musket{"musket", {-0.02f, -0.85f, -0.1f}, {0.03f, 0.3f, 0.08f}};
    CHECK(std::fabs(drop(musket) + 0.098f) < 1e-3f);
}

/// What the game draws of an empty pocket hangs by the same rule: the balls of holsters, the flat shapes of magazines, and the long one for a rifle
/// that lies across a vest, however the pocket is turned. A ball touches his clothes and not one of the corners that it does not have. And the
/// middle of none is more than 5.5 cm before them, where it is with a pistol in it: the rest of a large one is inside of him.
TEST(Hanging_AnEmptyPocketTouchesHisClothes) {
    const Vec3 shapes[] = {{0.075f, 0.075f, 0.075f}, {0.05f, 0.05f, 0.05f}, {0.0375f, 0.0375f, 0.0375f}, {0.02f, 0.045f, 0.03f}, {0.025f, 0.05f, 0.05f}, {0.175f, 0.0875f, 0.0875f}};
    int touch = 0, stand_in_him = 0;
    for (const Pocket& p : kPockets)
        for (const Vec3 half : shapes)
            for (float turned = 0; turned < 360; turned += 30) {
                const bool ball = half.x == half.y;
                const Measures drawn{ball ? Vec3{} : Vec3{0, -0.025f, 0}, half, {}};
                const Pose at{p.at, axis_angle({0, 1, 0}, turned * kDegrees)};
                const Vec3 move = to_his_clothes(drawn, at, p.slot), middle = p.at + move;
                const Hung h{&drawn, at, 1};
                const float before = std::hypot(middle.x, middle.z) - clothes(p.slot);
                const float gap = (ball ? before - half.x : nearest(h, move) - clothes(p.slot));
                const bool touches = gap > 0 && gap < 0.006f;
                (touches ? touch : stand_in_him)++;
                CHECK_MSG(touches ? before < 0.0551f : gap < 0 && std::fabs(before - 0.055f) < 1e-3f, "%s, %.1f cm large, turned by %.0f: %.1f cm from his clothes, its middle %.1f", p.name, double(half.y) * 200,
                          double(turned), double(gap) * 100, double(before) * 100);
                if (ball) CHECK_EQ(touches, half.x < 0.052f);
                if (std::hypot(p.at.x, p.at.z) > 0.05f) CHECK_MSG(std::fabs(middle.x * p.at.z - middle.z * p.at.x) < 2e-4f, "%s: it goes around him", p.name);
            }
    CHECK(touch > 400 && stand_in_him > 200);
    // The one on his back is beside his neck. His head is 15 cm thick and begins 25 cm above the middle of his torso.
    const Measures ball{{}, shapes[0], {}};
    const Pocket& shoulder = kPockets[std::size(kPockets) - 1];
    const Vec3 at = shoulder.at + to_his_clothes(ball, {shoulder.at, {}}, local::kShoulder);
    CHECK_MSG(std::hypot(at.x, at.z) - 0.075f > 0.17f && at.x > 0.2f && at.z < 0 && at.y < 0.3f && at.y > 0.2f, "%.3f %.3f %.3f", double(at.x), double(at.y), double(at.z));
}

/// Something is put into the pocket, and a moment later taken out again.
TEST(Hanging_ACircleGlidesToItsPlace) {
    constexpr float kFrame = 1.0f / 72;
    Gliding g;
    const Vec3 empty{0, 0, -0.04f}, full{0.03f, 0, 0.08f};
    // It is there at once when it is seen for the first time, and then nothing has to be moved any more.
    CHECK(g.step(kFrame, empty, false));
    CHECK(g.moved() == empty && g.size() == 1);
    // Far from the middle of the world the same place is never quite the same number.
    for (int i = 0; i < 50; i++) CHECK(!g.step(kFrame, empty + Vec3{0.0004f, -0.0003f, 0.0004f} * (i & 1 ? 1.0f : -1.0f), false));
    CHECK(g.moved() == empty);
    const auto way = [&](Vec3 from, Vec3 to, int frames) {
        for (int i = 1; i <= frames; i++) {
            CHECK_EQ(g.step(kFrame, to, false), i <= 15);
            const float share = std::min(float(i) * kFrame / 0.2f, 1.0f);
            CHECK_MSG(distance(g.moved(), from + (to - from) * share) < 1e-5f, "after %d frames it is %.1f cm beside its way", i, double(distance(g.moved(), from + (to - from) * share)) * 100);
        }
    };
    way(empty, full, 20);
    CHECK(g.moved() == full);
    // Back, and he changes his mind on the way: it turns round where it is.
    way(full, empty, 7);
    way(g.moved(), full, 20);
    CHECK(g.moved() == full);
    // It drifts away slowly: it follows.
    for (int i = 1; i <= 100; i++) {
        g.step(kFrame, full + Vec3{0.0004f, 0, 0} * float(i), false);
        CHECK(distance(g.moved(), full + Vec3{0.0004f, 0, 0} * float(i)) < 0.008f);
    }
}

TEST(Hanging_ACircleGrowsForAHand) {
    constexpr float kFrame = 1.0f / 72;
    CHECK(Gliding::grown(0) == 1 && std::fabs(Gliding::grown(1) - 1.2f) < 1e-6f);
    Gliding g;
    g.step(kFrame, {}, false);
    float most = 1;
    for (int i = 1; i <= 20; i++) {
        CHECK_EQ(g.step(kFrame, {}, true), i <= 15);
        most = std::max(most, g.size());
        if (i < 14) CHECK_MSG(std::fabs(g.size() - Gliding::grown(float(i) * kFrame / 0.2f)) < 1e-5f, "after %d frames %.3f", i, double(g.size()));
    }
    CHECK_MSG(std::fabs(g.size() - 1.2f) < 1e-6f && most > 1.21f && most < 1.25f, "%.3f, at most %.3f", double(g.size()), double(most));  // a little too large on the way, as in the game
    for (int i = 1; i <= 20; i++) CHECK_EQ(g.step(kFrame, {}, false), i <= 15);
    CHECK(g.size() == 1);
}

TEST(Hanging_ThePaintOfAPocket) {
    CHECK(paint(false, false) == Paint::Plain);
    CHECK(paint(true, false) == Paint::Copies);
    CHECK(paint(false, true) == Paint::Locked);
    CHECK(paint(true, true) == Paint::Copies);  // the game asks for this first
}

TEST(Hanging_WithAllThatIsJoinedToIt) {
    // A sight on the side of the gun that is towards him: that touches him, and not the gun.
    const Pocket& holster = kPockets[0];
    Measures gun, sight{{}, {0.02f, 0.02f, 0.02f}, {}};
    const Hung h = hung(kThings[0], holster, 90, gun);  // flat on his side
    const Vec3 inside = normalized(Vec3{-holster.at.x, 0, -holster.at.z});
    const Hung both[] = {h, {&sight, {h.at.point(gun.middle) + inside * 0.05f, {}}, 1}};
    const Vec3 move = to_his_clothes(both, local::kBelt);
    CHECK(nearest(both[1], move) - clothes(local::kBelt) > 0 && nearest(both[1], move) - clothes(local::kBelt) < 0.006f);
    CHECK(nearest(both[0], move) - clothes(local::kBelt) > 0.01f);
    // Nobody knows yet how large the sight is.
    const Hung first[] = {h, {nullptr, both[1].at, 1}};
    CHECK(length(to_his_clothes(first, local::kBelt) - to_his_clothes({&h, 1}, local::kBelt)) < 1e-6f);
}

TEST(Hanging_SmallerThanItIs) {
    // The game makes some things smaller to fit a pocket.
    for (const float scale : {0.5f, 1.0f, 1.6f}) {
        Measures m;
        Hung h = hung(kThings[6], kPockets[6], 0, m);
        h.scale = scale;
        const float gap = nearest(h, to_his_clothes({&h, 1}, local::kChest)) - clothes(local::kChest);
        CHECK_MSG(gap > 0 && gap < 0.006f, "%.1f times as large: %.1f cm from his clothes", double(scale), double(gap * 100));
    }
}

TEST(Hanging_NothingIsKnown) {
    CHECK(to_his_clothes({}, local::kBelt) == Vec3{});
    const Hung nothing{nullptr, {{0.2f, 0, 0}, {}}, 1};
    CHECK(to_his_clothes({&nothing, 1}, local::kBelt) == Vec3{});
    const Measures odd{{NAN, 0, 0}, {0.1f, 0.1f, 0.1f}, {}};
    const Hung broken{&odd, {{0.2f, 0, 0}, {}}, 1};
    CHECK(to_his_clothes({&broken, 1}, local::kBelt) == Vec3{});
    // Exactly in his axis: in front of him, or on his back.
    const Measures small{{}, {0.02f, 0.02f, 0.02f}, {}};
    const Hung inside{&small, {}, 1};
    CHECK(to_his_clothes({&inside, 1}, local::kChest).z > 0.19f && to_his_clothes({&inside, 1}, local::kShoulder).z < -0.19f);
    // Far beside him nothing of him is in the way, and nothing pulls it in: it only has to pass him.
    const Measures wide{{}, {0.5f, 0.02f, 0.02f}, {}};
    const Hung plank{&wide, {{0, 0, 0.6f}, {}}, 1};
    CHECK(std::fabs(to_his_clothes({&plank, 1}, local::kBelt).z + (0.6f - 0.02f - 0.181f)) < 1e-3f);
}
