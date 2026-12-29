// Sliding beams: at the same place for everybody, with nothing but the clock of the host.
#include <algorithm>
#include <cmath>
#include <vector>

#include "game/world/beams.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::world;

namespace {

constexpr float kSpeed = 0.25f;  // ways per second. The slower ones of the game have 0.15
constexpr u64 kRow = 4711;

/// One machine: its frames have a length of their own, and its game time goes slower in slow motion.
struct Machine {
    double frame, shift = 0;  // seconds; how far its idea of the host's time is off
    float at = -1;            // -1: it has not begun
    double next = 0;
    float fastest = 0;        // against what the game does, over all frames

    void play(double until, double (*speed)(double)) {
        for (; next < until; next += frame) {
            const float way = kSpeed * float(frame * speed(next)), to = beam_at(kRow, 0, kSpeed, next + shift);
            const float before = at;
            at = before < 0 ? to : slide(before, to, way);
            if (before >= 0 && way > 0) fastest = std::max(fastest, std::fabs(at - before) / way);
        }
    }
};
double normal(double) { return 1; }
/// From second 10 to 25 everything goes at a quarter of its speed.
double slow_for_a_while(double t) { return t >= 10 && t < 25 ? 0.25 : 1; }

}  // namespace

TEST(World_Beam_GoesThereAndBackAtItsOwnSpeed) {
    float low = 1, high = 0, last = beam_at(kRow, 0, kSpeed, 100);
    int turns = 0, before = 0;
    for (double t = 100; t < 180; t += 1.0 / 72) {
        const float at = beam_at(kRow, 0, kSpeed, t);
        CHECK_IN_RANGE(at, 0.0f, 1.0f);
        CHECK(std::fabs(at - last) < kSpeed / 72 * 1.01f);
        const int way = at > last ? 1 : at < last ? -1 : before;
        turns += before != 0 && way != before;
        before = way, last = at, low = std::min(low, at), high = std::max(high, at);
    }
    CHECK_IN_RANGE(turns, 19, 21);  // four seconds for one way
    CHECK(low < 0.01f && high > 0.99f);
    // Those of one row, and of other rows, are not all at the same place.
    float least = 1, most = 0;
    for (int i = 0; i < 3; i++)
        for (u64 row = 1; row < 5; row++) least = std::min(least, beam_at(row, i, kSpeed, 100)), most = std::max(most, beam_at(row, i, kSpeed, 100));
    CHECK(most - least > 0.5f);
    // Hours later as exact as at the start.
    CHECK(std::fabs(beam_at(kRow, 0, kSpeed, 40000.5) - beam_at(kRow, 0, kSpeed, 40000)) < 0.126f);
}

TEST(World_Beam_IsAtTheSamePlaceForEverybody_AlsoInSlowMotion) {
    for (double (*speed)(double) : {normal, slow_for_a_while}) {
        // One comes in the middle, one in the slow motion itself, one at the moment in which it ends.
        std::vector<Machine> all = {{1.0 / 72}, {1.0 / 36, 0.004}, {1.0 / 90, -0.004}, {1.0 / 72, 0.002, -1, 14}, {1.0 / 72, 0, -1, 25}};
        const bool slow = speed(15) < 1;
        for (double t = 0.1; t < 60; t += 0.1) {
            float low = 1, high = 0;
            for (size_t i = 0; i < all.size(); i++) {
                Machine& m = all[i];
                m.play(t, speed);
                // Who comes while the others are behind the clock sees them behind at last when they have caught up.
                if (m.at < 0 || (slow && i >= 3 && t < 35)) continue;
                low = std::min(low, m.at), high = std::max(high, m.at);
            }
            CHECK_MSG(high - low < 0.02f, "slow %d, after %.1f s: from %.3f to %.3f", slow, t, double(low), double(high));
            // Behind the clock only for a while after the slow motion.
            if (t < 10 || t > 32 || !slow) CHECK_MSG(std::fabs(all[0].at - beam_at(kRow, 0, kSpeed, all[0].next)) < 0.02f, "slow %d, after %.1f s: not where the clock says", slow, t);
        }
        for (const Machine& m : all) CHECK_MSG(m.fastest < 1.21f, "slow %d: %.2f times as fast as the game", slow, double(m.fastest));
    }
}

/// The host opens his game while he stands before one: it leaves its place and goes to where it belongs, and nothing jumps.
TEST(World_Beam_IsTakenOverWhereItIs) {
    for (float from = 0; from <= 1; from += 0.125f)
        for (double begin = 0; begin < 8; begin += 0.5) {
            Machine m{1.0 / 72, 0, from, begin};
            m.play(begin + 0.8 / kSpeed + 0.3, normal);
            CHECK_MSG(std::fabs(m.at - beam_at(kRow, 0, kSpeed, m.next)) < 0.01f, "from %.2f at %.1f s: not there yet", double(from), begin);
            CHECK(m.fastest < 1.21f);
        }
}
