// Where my torso faces while I look around, and when I look at my own feet and past them.
#include "helpers.hpp"

#include <limits>

#include "game/bodies/shapes.hpp"
#include "game/puppet/figure.hpp"
#include "game/puppet/torso.hpp"

using namespace coop;
using namespace coop::bodies;
using puppet::Links;

namespace {

constexpr float kFrame = 1.0f / 72;

/// The game's torso: Player.Update_TorsoTransform, a child of the room.
struct Game {
    float own = 0;
    float follow(Quat head, float room) {
        own += std::remainder(euler_yaw(head) - room - own, 2 * kPi) * 2 * kFrame;
        return room + own;
    }
};

/// A head that is never quite still. Degrees: it is turned to the side, bent down, tilted.
struct Head {
    float phase = 0;
    Quat at(double t, float body, float side, float down, float tilt, float trembles) const {
        const auto wave = [&](float a, float b) { return trembles * 0.5f * (std::sin(float(t) * a + phase) + std::sin(float(t) * b + 2 * phase)); };
        return turn(kY, body * kRadToDeg + side + wave(3.1f, 7.7f)) * turn(kX, down + wave(2.3f, 9.1f)) * turn(kZ, tilt + wave(1.7f, 6.1f));
    }
};

float degrees(float a, float b) { return std::fabs(std::remainder(a - b, 2 * kPi)) * kRadToDeg; }

/// Goes down to `down` within a second and stays there for four. How far the torso turns from where he stands, and how far the lowest joint of
/// his body goes in one frame, both at worst.
struct Seen {
    float turned = 0, step = 0;
};
template <class Law>
Seen looks_down(Law&& law, float down, float side, float tilt, float trembles, float phase) {
    const Head head{phase};
    puppet::Swing swing;
    Seen seen;
    Vec3 before;
    for (int i = 0; i < 72 * 6; i++) {
        const double t = i * double(kFrame);
        const float bend = clamp01(float(t) - 1), way = bend * bend * (3 - 2 * bend);
        const Quat q = head.at(t, 0, side * way, down * way, tilt * way, trembles);
        // His neck is behind and below the eyes, and they go forward and down.
        const Vec3 eyes = Vec3{0, 1.4f, -0.09f} + turn(kX, down * way * 0.6f) * Vec3{0, 0.2f, 0.09f};
        const float yaw = law(q);
        Links links = puppet::body_links({{eyes, q}, 0, yaw});
        swing.apply(links, kFrame, i == 0);
        if (i > 72) {
            seen.turned = std::max(seen.turned, degrees(yaw, 0));
            seen.step = std::max(seen.step, distance(puppet::lower_joint(links[0]), before));
        }
        before = puppet::lower_joint(links[0]);
    }
    return seen;
}

}  // namespace

TEST(Torso_IsThatOfTheGameWhileHeLooksAround) {
    Game game;
    puppet::Torso mine;
    mine.start(0, 0);
    float room = 0, worst = 0;
    const Head head;
    for (int i = 0; i < 72 * 30; i++) {
        const double t = i * double(kFrame);
        if (i % 200 == 150) room += 0.7f;  // a snap turn: his room goes round, and all in it
        const Quat q = head.at(t, room + float(t) * 0.4f, 60 * std::sin(float(t)), 20 + 34 * std::sin(float(t) * 0.7f), 15 * std::sin(float(t) * 1.3f), 2);
        worst = std::max(worst, degrees(game.follow(q, room), mine.follow(q, room, 2 * kFrame)));
    }
    CHECK_MSG(worst < 0.1f, "%.2f degrees beside that of the game, on which his belt hangs", worst);
}

TEST(Torso_StaysWhereItIsWhenHeLooksAtHisFeet) {
    Seen game, mine;
    for (float down : {70.0f, 80.0f, 85.0f, 90.0f, 95.0f, 100.0f, 110.0f, -75.0f, -90.0f, -100.0f})
        for (float tilt : {-15.0f, 0.0f, 15.0f})
            for (float phase : {0.0f, 1.0f, 2.5f, 4.0f}) {
                Game his;
                puppet::Torso torso;
                torso.start(0, 0);
                const Seen a = looks_down([&](Quat q) { return his.follow(q, 0); }, down, 0, tilt, 4, phase);
                const Seen b = looks_down([&](Quat q) { return torso.follow(q, 0, 2 * kFrame); }, down, 0, tilt, 4, phase);
                game.turned = std::max(game.turned, a.turned), game.step = std::max(game.step, a.step);
                mine.turned = std::max(mine.turned, b.turned), mine.step = std::max(mine.step, b.step);
            }
    CHECK(game.turned > 120 && game.step > 0.2f);  // that is what it is about
    // Who looks straight down with a tilted head cannot be told from one who has turned by as much.
    CHECK_MSG(mine.turned < 30, "%.0f degrees", mine.turned);
    CHECK_MSG(mine.step < 0.02f, "%.1f cm in one frame", mine.step * 100);
}

TEST(Torso_FollowsWhoTurnsOnTheSpotLookingDown) {
    const Head head;
    for (float down : {0.0f, 60.0f, 80.0f, 90.0f, 100.0f, 110.0f, -95.0f}) {
        puppet::Torso torso;
        torso.start(0, 0);
        float body = 0, yaw = 0, worst = 0;
        for (int i = 0; i < 72 * 9; i++) {
            const double t = i * double(kFrame);
            if (t > 1 && t < 6) body += 1.5f * kFrame;  // 86 degrees per second
            yaw = torso.follow(head.at(t, body, 0, down, 0, 4), 0, 2 * kFrame);
            worst = std::max(worst, degrees(yaw, body));
        }
        CHECK_MSG(worst < 55, "%.0f down: %.0f degrees behind him", down, worst);  // half a second behind, as in the game
        CHECK_MSG(degrees(yaw, body) < 8, "%.0f down: %.0f degrees beside him at the end", down, degrees(yaw, body));
    }
}

TEST(Torso_StartsWhereTheGameHasIt) {
    puppet::Torso torso;
    torso.start(2.5f, 1);
    CHECK(degrees(torso.follow(turn(kY, 2.5f * kRadToDeg), 1, 0.03f), 2.5f) < 0.01f);
    // One frame of nonsense from the headset is forgotten.
    const float nan = std::nanf("");
    for (const Quat q : {Quat{nan, nan, nan, nan}, Quat{0, 0, 0, 0}, Quat{0, std::numeric_limits<float>::infinity(), 0, 1}}) torso.follow(q, 1, 0.03f);
    torso.follow(turn(kY, 2.5f * kRadToDeg), nan, 0.03f);
    for (int i = 0; i < 400; i++) torso.follow(turn(kY, 2.5f * kRadToDeg), 1, 0.03f);
    CHECK(degrees(torso.follow(turn(kY, 2.5f * kRadToDeg), 1, 0.03f), 2.5f) < 0.1f);
    // His room turns, and he with it; and once round.
    CHECK(degrees(torso.follow(turn(kY, 4.5f * kRadToDeg), 3, 0.03f), 4.5f) < 0.01f);
    CHECK(degrees(torso.follow(turn(kY, 0.5f * kRadToDeg), 3, 1), 0.5f) < 0.01f);
}
