// How much one machine tells, and when two sounds are one.
#include "game/sound/limits.hpp"

#include <map>

#include "made_up_table.hpp"
#include "net/random.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::sound;

namespace {

Sound noise(int event, rep::EntityId from, Vec3 at = {}) {
    Sound s;
    s.event = made_up(event);
    s.from = from;
    s.at = at;
    return s;
}
Sound clash(rep::EntityId thing, rep::EntityId with = rep::kNoEntity, int event = kClack) {
    Sound s = noise(event, thing);
    s.clash = true;
    s.impact.with = with;
    return s;
}

constexpr double kFrame = 1.0 / 72;

}  // namespace

TEST(Limits_TheSameFromTheSameThingOnceInThirtyMilliseconds) {
    Limits l;
    std::vector<Sound> s{noise(kBolt, 1), noise(kBolt, 1), noise(kBolt, 2), noise(kGrip, 1)};
    s[3].part = 16;
    Sound other_hand = s[3];
    other_hand.part = 17;
    s.push_back(other_hand);
    CHECK_EQ(l.thin_out(s, 10), size_t(1));
    CHECK_EQ(s.size(), size_t(4));
    s = {noise(kBolt, 1)};
    CHECK_EQ(l.thin_out(s, 10.02), size_t(1));
    s = {noise(kBolt, 1)};
    CHECK_EQ(l.thin_out(s, 10.031), size_t(0));
    // What has only a place is the same when that is the same.
    s = {noise(kCoin, 0, {1, 0, 0}), noise(kCoin, 0, {1.1f, 0, 0}), noise(kCoin, 0, {2, 0, 0})};
    CHECK_EQ(l.thin_out(s, 11), size_t(1));
}

TEST(Limits_AutomaticFireOfOneGunIsToldInFull) {
    // 15 shots a second with the five sounds that a shot makes, and a few cases that fall: nothing of it is too much.
    Limits l;
    int told = 0;
    for (int frame = 0; frame < 72 * 20; frame++) {
        std::vector<Sound> s;
        if (frame % 5 == 0)
            for (int k = 0; k < 5; k++) s.push_back(noise(k, 7));
        if (frame % 24 == 0) s.push_back(clash(20 + u32(frame / 24 % 5)));
        CHECK_EQ(l.thin_out(s, 1 + frame * kFrame), size_t(0));
        told += int(s.size());
    }
    CHECK_IN_RANGE(told, 72 * 5 * 4, 72 * 6 * 4);
}

TEST(Limits_AHundredSoundsASecondFromEverywhere) {
    // Of clashes only so many are told; of the rest everything, as long as it does not come all at once.
    net::Random r(4);
    Limits l;
    std::map<rep::EntityId, int> clashes;
    int others = 0, others_told = 0, clashes_told = 0;
    constexpr int kSeconds = 60;
    double now = 5;
    for (int frame = 0; frame < 72 * kSeconds; frame++, now += kFrame) {
        std::vector<Sound> s;
        while (r.chance(0.6)) {
            if (r.chance(0.5)) {
                s.push_back(clash(1 + u32(r.below(8))));
            } else {
                s.push_back(noise(kBolt, 100 + u32(others)));
                others++;
            }
        }
        l.thin_out(s, now);
        for (const Sound& x : s) {
            if (x.clash) clashes[x.from]++, clashes_told++;
            else others_told++;
        }
    }
    CHECK(others > 50 * kSeconds);
    CHECK_EQ(others_told, others);
    CHECK_IN_RANGE(clashes_told, 20 * kSeconds, int(kClashesOfAll) * (kSeconds + 1));
    for (const auto& [thing, n] : clashes) CHECK_MSG(n <= int(kClashesOfOne) * (kSeconds + 1), "thing %u was heard %d times", thing, n);
}

TEST(Limits_WhenItIsTooMuchTheOldestGo) {
    Limits l;
    std::vector<Sound> s;
    for (u32 i = 0; i < 60; i++) s.push_back(noise(kBolt, 1 + i));
    CHECK_EQ(l.thin_out(s, 3), size_t(20));
    REQUIRE(s.size() == kMostAtOnce);
    CHECK_EQ(s.front().from, 21u);
    CHECK_EQ(s.back().from, 60u);
    // A tenth of a second later there is room again, not earlier.
    s = {noise(kGrip, 1)};
    CHECK_EQ(l.thin_out(s, 3.05), size_t(1));
    s = {noise(kGrip, 1)};
    CHECK_EQ(l.thin_out(s, 3.101), size_t(0));
}

TEST(Limits_ALoopThatHasGoneWildIsHeldBack) {
    Limits l;
    int told = 0;
    for (int frame = 0; frame < 72 * 10; frame++) {
        std::vector<Sound> s;
        for (u32 i = 0; i < 200; i++) s.push_back(noise(int(i % 20), 1 + i));
        l.thin_out(s, 1 + frame * kFrame);
        told += int(s.size());
    }
    CHECK_MSG(told <= 10 * 10 * int(kMostAtOnce) + int(kMostAtOnce), "%d told in ten seconds", told);
}

// ---- Memory

TEST(Memory_TwoOwnersHearOneCollision) {
    Memory m{made_up_table()};
    m.note(clash(7, 9, kClack), 10, 1);
    CHECK(m.knows(clash(9, 7, kClonk), 10.2, 2));   // the other thing, by its own sound
    CHECK(m.knows(clash(7, 9, kClack), 9.7, 2));
    CHECK(!m.knows(clash(9, 7, kClonk), 10.2, 1));  // the same machine: it bounces
    CHECK(!m.knows(clash(9, 7, kClonk), 10.5, 2));  // later: they have met again
    CHECK(!m.knows(clash(9, 8, kClonk), 10.2, 2));
    Sound far = clash(9, 0, kClonk);
    far.at = {5, 0, 0};
    CHECK(!m.knows(far, 10.2, 2));                  // against the ground
}

TEST(Memory_TheSameFromTheSamePlace) {
    Memory m{made_up_table()};
    m.note(noise(kButton, 0, {1, 1, 1}), 10, 0);
    CHECK(m.knows(noise(kButton, 0, {1.1f, 1, 1}), 10.3, 2));
    CHECK(!m.knows(noise(kButton, 0, {1.4f, 1, 1}), 10.3, 2));
    CHECK(!m.knows(noise(kCoin, 0, {1, 1, 1}), 10.3, 2));
    CHECK(!m.knows(noise(kButton, 0, {1, 1, 1}), 10.3, 0));
    CHECK(!m.knows(noise(kButton, 0, {1, 1, 1}), 10.45, 2));
    m.clear();
    CHECK(!m.knows(noise(kButton, 0, {1, 1, 1}), 10, 2));
}

TEST(Memory_TwoWhoStrikeAtOnceAreTwo) {
    Memory m{made_up_table()};
    for (int event : {kStab, kGrip, kBolt, kHorn, kSelect, kStrange}) {  // a drone hoots too, but so can both of them
        m.note(noise(event, 5, {1, 1, 1}), 10, 0);
        CHECK(!m.knows(noise(event, 5, {1, 1, 1}), 10.1, 2));
    }
    // Two things that fall beside each other.
    m.note(clash(7), 10, 0);
    CHECK(!m.knows(clash(8), 10.1, 2));
}

TEST(Memory_ABulletThatHitsAPlayerIsHeardWhereItIsSeen) {
    Memory m{made_up_table()};
    m.note(noise(kArmour, 0, {1, 1, 1}), 10, 0);                  // on his picture here
    CHECK(m.knows(noise(kArmour, 5, {1.6f, 1, 1}), 10.2, 2));     // his own game says so too, and he has run on
    CHECK(!m.knows(noise(kArmour, 5, {2.1f, 1, 1}), 10.2, 2));
    CHECK(!m.knows(noise(kArmour, 5, {1.6f, 1, 1}), 10.5, 2));
    CHECK(!m.knows(noise(kStab, 5, {1, 1, 1}), 10.2, 2));
}

TEST(Memory_StaysSmall) {
    Memory m{made_up_table()};
    size_t most = 0;
    for (int i = 0; i < 100000; i++) {
        m.note(noise(i % 20, u32(i)), i * 0.004, 1);
        most = std::max(most, m.size());
    }
    CHECK_IN_RANGE(most, 100, 250);
    m.note(noise(kButton, 0), 400.1, 1);
    CHECK(m.knows(noise(kButton, 0), 400.2, 2));
}
