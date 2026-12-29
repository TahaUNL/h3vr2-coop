// The steps of a figure that is only shown: as often and as loud as the game's own walker with the same speed.
#include <cmath>
#include <vector>

#include "game/sound/sound.hpp"
#include "net/random.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::sound;

namespace {

/// The law of map 10, 3.3, fed with the speed itself instead of with places.
struct Game {
    float phase = 0, average = 0;
    int ticks = 0;
    bool tick(float speed, float dt, float& intensity, float& pitch) {
        const float bob = clamp(std::pow(speed, 0.33f) - 0.05f, 0, 2);
        if (bob >= 0.05f) {
            ticks++;
            average += (bob - average) * clamp01(1.0f / float(ticks));
        }
        phase += bob * dt * 2.5f;
        if (phase < 1) return false;
        intensity = clamp01(average * 0.5f);
        pitch = std::max(intensity, 0.0f) * 4 - 2;
        average = 0;
        ticks = 0;
        phase = 0;
        return true;
    }
};

struct Walk {
    int steps = 0;
    float intensity = 0, pitch = 0;
};

/// `noise`: metres that the shown legs tremble.
Walk walk(float speed, double seconds, int fps, float noise = 0) {
    net::Random r(3);
    Steps s;
    Walk w;
    const float dt = 1.0f / float(fps);
    for (int i = 0; i < int(seconds * fps); i++) {
        const auto tremble = [&] { return float(r.between(-noise, noise)); };
        const Vec3 legs{speed * float(i) * dt * 0.6f + tremble(), 0.4f + 0.05f * std::sin(float(i)), speed * float(i) * dt * 0.8f + tremble()};
        w.steps += s.next(legs, dt, w.intensity, w.pitch);
    }
    return w;
}

}  // namespace

TEST(Steps_AsOftenAndAsLoudAsInTheGame) {
    for (int fps : {36, 72, 120})
        for (float speed : {0.5f, 1.2f, 2.0f, 3.5f, 5.0f}) {
            Game g;
            int steps = 0;
            float intensity = 0, pitch = 0;
            for (int i = 0; i < 60 * fps; i++) steps += g.tick(speed, 1.0f / float(fps), intensity, pitch);
            const Walk w = walk(speed, 60, fps, 0.001f);
            CHECK_MSG(std::abs(w.steps - steps) <= 2 + steps / 25, "%.1f m/s at %d frames: %d steps, %d in the game", double(speed), fps, w.steps, steps);
            CHECK_MSG(std::fabs(w.intensity - intensity) < 0.03f, "%.1f m/s: %f, %f in the game", double(speed), double(w.intensity), double(intensity));
            CHECK(std::fabs(w.pitch - (w.intensity * 4 - 2)) < 1e-5f);
        }
}

TEST(Steps_WhoStandsMakesNone) {
    CHECK_EQ(walk(0, 120, 72, 0.0005f).steps, 0);
    CHECK_EQ(walk(0.05f, 120, 72).steps, 0);
}

TEST(Steps_WhoIsPutSomewhereElseMakesNone) {
    Steps s;
    float i = 0, p = 0;
    int steps = 0;
    Vec3 at{0, 0, 0};
    for (int k = 0; k < 720; k++) {
        if (k % 20 == 0) at.x += 30;
        steps += s.next(at, 1.0f / 72, i, p);
    }
    CHECK_EQ(steps, 0);
    // Up and down is no way.
    s.stop();
    for (int k = 0; k < 720; k++) steps += s.next({at.x, float(k % 2) * 0.3f, 0}, 1.0f / 72, i, p);
    CHECK_EQ(steps, 0);
    CHECK(!s.next(at, 0, i, p));
    CHECK(!s.next({std::nanf(""), 0, 0}, 1.0f / 72, i, p));
    CHECK(!s.next(at, 1.0f / 72, i, p));
}

// ---- players: only their heads are known

namespace {

constexpr Vec3 kX{1, 0, 0}, kY{0, 1, 0};
Quat turned(float degrees) { return axis_angle(kY, degrees * kDegToRad); }
Quat bent(float degrees) { return axis_angle(kX, degrees * kDegToRad); }

/// Somebody with a headset on. His feet are where they are; the rest is above them.
struct Person {
    Vec3 feet;            // the ground below his neck while he stands upright
    Vec3 leans;           // his neck, from there
    float faces = 0, nods = 0, lower = 0;  // degrees; metres
    /// Six tenths of a nod are in the lower neck, the rest below the skull: his eyes come forward and down.
    Pose eyes() const {
        const Quat round = turned(faces), low = bent(nods * 0.6f), all = bent(nods);
        return {feet + leans + Vec3{0, 1.35f - lower, 0} + round * (low * Vec3{0, 0.13f, 0.02f} + all * Vec3{0, 0.12f, 0.09f}), round * all};
    }
};

struct Heard {
    int steps = 0;
    float intensity = 0, pitch = 0, loudest = 0;  // of the last one
    double last = -9, closest = 9;                // seconds between two
};

/// Plays `how(person, seconds)` in every frame and listens.
template <class F>
Heard listen(F&& how, double seconds, int fps = 72, float trembles = 0.0004f) {
    net::Random r(9);
    Person he;
    PlayerSteps steps;
    Heard h;
    for (int i = 0; i < int(seconds * fps); i++) {
        const double t = double(i) / fps;
        how(he, float(t));
        Pose eyes = he.eyes();
        eyes.p += Vec3{float(r.between(-trembles, trembles)), float(r.between(-trembles, trembles)), float(r.between(-trembles, trembles))};
        if (!steps.next(eyes, 1.0f / float(fps), h.intensity, h.pitch)) continue;
        h.steps++;
        h.loudest = std::max(h.loudest, h.intensity);
        h.closest = std::min(h.closest, t - h.last);
        h.last = t;
    }
    return h;
}

/// From 0 to 1 and back within `seconds`, softly.
float there_and_back(float t, float seconds) { return 0.5f - 0.5f * std::cos(std::fmod(t, seconds) / seconds * 2 * kPi); }
/// One at a time: 1, 2, 3 ... Each takes `moves` seconds, and then he waits.
float one_by_one(float t, float moves, float waits) {
    const float n = std::floor(t / (moves + waits)), u = clamp01((t - n * (moves + waits)) / moves);
    return n + u * u * (3 - 2 * u);
}

}  // namespace

/// Walking (2.5 m/s) and running (4.5) with the stick, and slower: in the rhythm of the game's own steps, and by that rhythm faster and louder.
TEST(PlayerSteps_FasterIsQuickerAndLouder) {
    const Heard creeps = listen([](Person& he, float t) { he.feet = {0.35f * t, 0, 0}; }, 40);
    CHECK_MSG(creeps.steps > 35 && creeps.steps < 48, "he creeps: %d steps for 14 metres", creeps.steps);
    int before = creeps.steps;
    float louder = creeps.intensity;
    for (const float speed : {0.8f, 1.5f, 2.5f, 4.5f}) {
        Game g;
        int steps = 0;
        float intensity = 0, pitch = 0;
        for (int i = 0; i < 40 * 72; i++) steps += g.tick(speed, 1.0f / 72, intensity, pitch);
        for (const int fps : {36, 72, 120}) {
            const Heard h = listen([&](Person& he, float t) { he.feet = {speed * t * 0.6f, 0, speed * t * 0.8f}; }, 40, fps);
            CHECK_MSG(std::abs(h.steps - steps) <= 3 + steps / 20, "%.1f m/s at %d frames: %d steps, %d by the law", double(speed), fps, h.steps, steps);
            CHECK_MSG(std::fabs(h.intensity - 0.8f * intensity) < 0.03f && std::fabs(h.pitch - (pitch - 3)) < 0.1f, "%.1f m/s: %.2f %.2f, the game %.2f %.2f", double(speed), double(h.intensity), double(h.pitch), double(intensity), double(pitch));
            if (fps != 72) continue;
            CHECK(h.steps > before && h.intensity > louder);
            before = h.steps, louder = h.intensity;
        }
    }
}

/// The game moves the pitch of a step up or down by a semitone by chance. Whatever it does, at the same speed that of a friend is the lower one.
TEST(PlayerSteps_AFriendIsNoEnemy) {
    for (float speed = 0.2f; speed < 6; speed += 0.2f) {
        const Walk enemy = walk(speed, 30, 72);
        const Heard h = listen([&](Person& he, float t) { he.feet = {speed * t, 0, 0}; }, 30, 72, 0);
        REQUIRE(enemy.steps > 5 && h.steps > 5);
        CHECK(h.steps <= enemy.steps + 1);  // he is heard as soon as he sets out
        CHECK_MSG(h.pitch + 1 < enemy.pitch - 1 && h.intensity < 0.9f * enemy.intensity, "%.1f m/s: %.2f %.2f, an enemy %.2f %.2f", double(speed), double(h.intensity), double(h.pitch), double(enemy.intensity), double(enemy.pitch));
        CHECK(h.pitch > -12);  // as low as the game's step can be made
    }
}

/// He leans out of his cover and back, nods, ducks, turns round on the spot, aims, and all of that at once.
TEST(PlayerSteps_WhoOnlyMovesHisHeadMakesNone) {
    const struct {
        const char* what;
        void (*how)(Person&, float);
    } all[] = {
        {"stands", [](Person&, float) {}},
        {"leans to the side, slowly", [](Person& he, float t) { he.leans = Vec3{0.4f, -0.05f, 0} * there_and_back(t, 4); }},
        {"leans to the side, quickly", [](Person& he, float t) { he.leans = Vec3{0.4f, -0.05f, 0} * there_and_back(t, 1.4f); }},
        {"peeks: out, waits, back, waits", [](Person& he, float t) { const float u = std::fmod(t, 4.0f); he.leans = Vec3{-0.45f, -0.06f, 0.1f} * (u < 0.6f ? u / 0.6f : u < 2 ? 1.0f : u < 2.6f ? (2.6f - u) / 0.6f : 0.0f); }},
        {"bends forward to look into a box", [](Person& he, float t) { he.leans = Vec3{0, -0.25f, 0.42f} * there_and_back(t, 3), he.nods = 70 * there_and_back(t, 3); }},
        {"nods", [](Person& he, float t) { he.nods = 85 * std::sin(t * 4); }},
        {"looks at his belt, turning about", [](Person& he, float t) { he.nods = 65, he.faces = 80 * std::sin(t * 2.5f); }},
        {"turns round on the spot", [](Person& he, float t) { he.faces = 200 * t, he.leans = turned(he.faces) * Vec3{0.02f, 0, 0.05f}; }},
        {"ducks", [](Person& he, float t) { const float d = there_and_back(t, 1.6f); he.lower = 0.7f * d, he.leans = Vec3{0, 0, 0.3f} * d, he.nods = 20 * d; }},
        {"sways while he aims", [](Person& he, float t) { he.leans = {0.05f * std::sin(t * 1.3f), 0, 0.04f * std::sin(t * 1.9f)}, he.nods = 5 * std::sin(t); }},
        {"picks things up from the floor before him", [](Person& he, float t) { const float d = there_and_back(t, 1.6f); he.lower = 0.8f * d, he.leans = Vec3{0, 0, 0.55f} * d, he.nods = 75 * d; }},
        {"picks things up, slowly", [](Person& he, float t) { const float d = there_and_back(t, 3); he.lower = 0.8f * d, he.leans = Vec3{0, 0, 0.55f} * d, he.nods = 75 * d; }},
        {"lies down and gets up again", [](Person& he, float t) { const float d = there_and_back(t, 5); he.lower = 1.2f * d, he.leans = Vec3{0, 0, 0.5f} * d, he.nods = 60 * d; }},
        {"moves up a little to the edge of his cover, and leans out from there a second later", [](Person& he, float t) { const float u = std::fmod(t, 8.0f); he.feet = {0.24f * (one_by_one(std::min(u, 4.0f), 0.4f, 9) - one_by_one(std::max(u - 6, 0.0f), 0.4f, 9)), 0, 0}, he.leans = Vec3{u > 1.4f && u < 2.8f ? 0.42f * there_and_back(u - 1.4f, 1.4f) : 0, 0, 0}; }},
        {"shuffles along, a hand's length at a time", [](Person& he, float t) { he.feet = {0.24f * one_by_one(t, 0.4f, 1), 0, 0}; }},
        {"dances about", [](Person& he, float t) { he.leans = {0.2f * std::sin(t * 3.1f), 0, 0.15f * std::sin(t * 2.3f)}, he.nods = 40 * std::sin(t * 1.7f), he.faces = 60 * std::sin(t * 0.9f), he.lower = 0.2f + 0.2f * std::sin(t); }},
    };
    for (const auto& [what, how] : all) {
        const Heard h = listen(how, 60);
        CHECK_MSG(h.steps == 0, "he %s, and one hears %d steps in a minute", what, h.steps);
    }
}

/// In his real room he goes a few steps, with a head that goes up and down and to the sides as he walks.
TEST(PlayerSteps_WhoWalksThroughHisRoomIsHeard) {
    for (const float speed : {0.6f, 0.9f, 1.3f}) {
        constexpr float kFar = 2.2f;
        const float on_the_way = kFar / speed;
        const Heard h = listen([&](Person& he, float t) {
            const float gone = std::min(t * speed, kFar), foot = gone / 0.65f * kPi;
            he.feet = {0, 0, gone};
            if (t < on_the_way) he.leans = {0.03f * std::sin(foot), 0.02f * std::cos(2 * foot), 0.02f * std::sin(2 * foot)};
        }, on_the_way + 20);
        CHECK_MSG(h.steps >= 2 && h.steps <= 9, "%.1f m/s: %d steps for %.1f metres", double(speed), h.steps, double(kFar));
        CHECK_MSG(h.last < on_the_way + 0.3, "%.1f m/s: a step %.1f seconds after he has stopped", double(speed), h.last - on_the_way);
    }
}

/// Down a staircase and up again one hears him all the way, although his neck goes with it.
TEST(PlayerSteps_OnStairs) {
    for (const float up : {-0.6f, 0.6f}) {
        const Heard h = listen([&](Person& he, float t) { const float gone = 1.5f * std::max(t - 1, 0.0f); he.feet = {gone, up * gone, 0}; }, 5);
        CHECK_MSG(h.steps >= 9 && h.steps <= 12, "%d steps for six metres of stairs", h.steps);
    }
}

/// Carefully one goes step by step, and stands still after each, in the real room as with the stick. From half a metre on one hears each of them,
/// for nobody leans so far; and whoever sets out is heard with his first step.
TEST(PlayerSteps_WhoGoesStepByStepIsHeard) {
    for (const float moves : {0.4f, 0.6f})
        for (const float waits : {0.5f, 1.0f, 2.0f}) {
            const Heard h = listen([&](Person& he, float t) { he.feet = {0, 0, 0.5f * one_by_one(t, moves, waits)}; }, 20 * double(moves + waits));
            CHECK_MSG(h.steps == 20, "he goes ten metres in twenty steps of %.1f s and rests for %.1f, and one hears %d of them", double(moves), double(waits), h.steps);
            CHECK_IN_RANGE(h.loudest, 0.2f, 0.55f);
        }
    for (const float speed : {2.5f, 4.5f}) {
        // The game's mover gets faster and slower by 20 m/s in a second.
        float v = 0, before = 0;
        Vec3 at;
        const Heard h = listen([&](Person& he, float t) {
            const float dt = t - before, wanted = std::fmod(t, 1.2f) < 0.2f ? speed : 0;
            before = t;
            v = wanted > v ? std::min(v + 20 * dt, wanted) : std::max(v - 20 * dt, wanted);
            at.z += v * dt;
            he.feet = at;
        }, 24);
        CHECK_MSG(h.steps == 20, "%.1f m/s: he pushes the stick twenty times for a moment, goes %.0f m, and one hears %d steps", double(speed), double(at.z), h.steps);
        const Heard goes = listen([&](Person& he, float t) { he.feet = {0, 0, speed * std::max(t - 1, 0.0f)}; }, 1 + 0.6 / speed);
        CHECK_MSG(goes.steps == 1, "%.1f m/s: %d steps in the first 60 cm", double(speed), goes.steps);
    }
}

TEST(PlayerSteps_WhoIsPutSomewhereElseMakesOneAtMost) {
    // By teleport, every second to another place.
    CHECK_EQ(listen([](Person& he, float t) { he.feet = {std::floor(t) * 4, 0, 0}; }, 60).steps, 0);
    // With a dash: six metres in a fifth of a second.
    const Heard dash = listen([](Person& he, float t) { he.feet = {(std::floor(t) + std::min(std::fmod(t, 1.0f) / 0.2f, 1.0f)) * 6, 0, 0}; }, 60);
    CHECK_MSG(dash.steps <= 60, "%d steps for 60 places", dash.steps);
    PlayerSteps s;
    float i = 0, p = 0;
    CHECK(!s.next({{0, 1.6f, 0}, {}}, 0, i, p));
    CHECK(!s.next({{std::nanf(""), 0, 0}, {}}, 1.0f / 72, i, p));
    CHECK(!s.next({{0, 1.6f, 0}, {std::nanf(""), 0, 0, 1}}, 1.0f / 72, i, p));
    int steps = 0;
    for (int k = 0; k < 72 * 4; k++) steps += s.next({{0, 1.6f, float(k) * 2.5f / 72}, {}}, 1.0f / 72, i, p);
    CHECK_IN_RANGE(steps, 8, 14);  // and it is forgotten
}

/// He runs, and every second the network stops for a quarter of one. He stands here then, and catches up three times as fast.
TEST(PlayerSteps_CatchingUpIsNoDrumRoll) {
    const Heard even = listen([](Person& he, float t) { he.feet = {4.5f * t, 0, 0}; }, 60);
    const Heard h = listen([](Person& he, float t) {
        const float second = std::floor(t), u = t - second, stops = 0.6f;
        const float shown = u < stops ? u : u < stops + 0.25f ? stops : std::min(stops + (u - stops - 0.25f) * 3, u);
        he.feet = {4.5f * (second + shown), 0, 0};
    }, 60);
    CHECK_MSG(h.steps <= even.steps, "%d steps instead of %d", h.steps, even.steps);
    CHECK_MSG(h.closest > 0.19, "two steps within %.2f s", h.closest);
    CHECK_MSG(h.loudest < even.loudest * 1.15f, "%.2f, and %.2f without pauses", double(h.loudest), double(even.loudest));
}
