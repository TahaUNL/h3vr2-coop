#include "base/mutation.hpp"
#include "game/puppet/blunt.hpp"
#include "game/puppet/crowd.hpp"
#include "game/puppet/wardrobe.hpp"
#include "helpers.hpp"

using namespace coop;
using namespace coop::puppet;

namespace {

/// Crowd only compares and hands out what it was given.
struct Fakes {
    alignas(8) char puppets[4][8];
    int objects[16];
    Puppet& puppet(int i) { return reinterpret_cast<Puppet&>(puppets[i]); }
};

Hit bullet(int link, float amount) {
    Hit h;
    h.link = link;
    h.amount = amount;
    return h;
}

}  // namespace

TEST(CrowdKnowsWhoseAnObjectIs) {
    Fakes f;
    Crowd c;
    CHECK(!c.find(&f.objects[0]));
    const u32 a = c.join(f.puppet(0)), b = c.join(f.puppet(1));
    CHECK(a != 0 && b != 0 && a != b);
    c.know(&f.objects[0], a, -1);
    c.know(&f.objects[1], a, kHead);
    c.know(&f.objects[2], b, kTorso);
    c.know(nullptr, b, kTorso);
    c.know(&f.objects[3], 77, kTorso);  // nobody
    CHECK(c.find(&f.objects[0]).puppet == &f.puppet(0) && c.find(&f.objects[0]).link == -1);
    CHECK(c.find(&f.objects[1]).number == a && c.find(&f.objects[1]).link == kHead);
    CHECK(c.find(&f.objects[2]).puppet == &f.puppet(1));
    CHECK(!c.find(nullptr) && !c.find(&f.objects[3]) && !c.find(&f.objects[4]));
}

TEST(CrowdForgetsWhoLeaves) {
    Fakes f;
    Crowd c;
    const u32 a = c.join(f.puppet(0)), b = c.join(f.puppet(1));
    for (int i = 0; i < 8; i++) c.know(&f.objects[i], i % 2 ? a : b, i % 4);
    c.leave(a);
    for (int i = 0; i < 8; i++) CHECK_EQ(bool(c.find(&f.objects[i])), i % 2 == 0);
    CHECK_EQ(c.size(), size_t(1));
    // What it leaves in the scene is nobody's, though it is still there itself.
    c.forget(b);
    for (int i = 0; i < 8; i++) CHECK(!c.find(&f.objects[i]));
    CHECK_EQ(c.size(), size_t(1));
    // The number never comes back: what was hit before it left is not taken for a hit on the next one.
    CHECK(c.join(f.puppet(2)) > b);
}

TEST(CrowdNamesThoseWhoWereHitInOrderAndOnce) {
    Fakes f;
    Crowd c;
    const u32 a = c.join(f.puppet(0)), b = c.join(f.puppet(1)), d = c.join(f.puppet(2));
    for (const u32 n : {b, a, d, b}) {
        c.hits.begin(n, {.link = kTorso});
        c.hits.add(n, bullet(kTorso, 1));
        c.hits.end();
    }
    CHECK(c.struck() == nullptr);  // not before the end of the frame
    c.hits.publish();
    c.leave(a);
    std::vector<Puppet*> seen;
    // As Hits::each goes on: from the puppet it has, whose number it asks again.
    Puppet* p = c.struck();
    while (p && seen.size() < 9) {
        seen.push_back(p);
        p = c.struck(p == &f.puppet(1) ? b : d);
    }
    REQUIRE(seen.size() == 2);
    CHECK(seen[0] == &f.puppet(1) && seen[1] == &f.puppet(2));
}

TEST(ClothesAreMatchedPieceByPiece) {
    const auto match = [](std::vector<u16> worn, std::vector<u16> wanted) { return match_clothes(worn, wanted); };
    CHECK(match({}, {5, 6}) == (std::vector<int>{-1, -1}));
    CHECK(match({5, 6, 7}, {5, 7}) == (std::vector<int>{0, 2}));
    CHECK(match({5, 5}, {5}) == (std::vector<int>{0}));
    CHECK(match({5}, {5, 5}) == (std::vector<int>{0, -1}));
    CHECK(match({7, 6, 5}, {5, 6, 7, 8}) == (std::vector<int>{2, 1, 0, -1}));
    CHECK(match({5}, {}).empty());
}

TEST(BlowOnALinkThatCannotGiveWayIsWeighedAsIfItCould) {
    const std::array<bool, kLinks> none{};
    // What hangs on a link makes it heavier, as long as it hangs on it.
    CHECK_IN_RANGE(struck_mass(kHead, none, none), 17.5f - 1e-4f, 17.5f + 1e-4f);
    CHECK_IN_RANGE(struck_mass(kTorso, none, none), 35.0f - 1e-4f, 35.0f + 1e-4f);
    CHECK_IN_RANGE(struck_mass(kLowerLegs, none, none), 12.5f - 1e-4f, 12.5f + 1e-4f);
    CHECK_IN_RANGE(struck_mass(kTorso, {false, false, false, true}, none), 32.5f - 1e-4f, 32.5f + 1e-4f);
    CHECK_IN_RANGE(struck_mass(kTorso, none, {false, false, true, true}), 30.0f - 1e-4f, 30.0f + 1e-4f);

    // Two balls: the game would measure this impulse on a link that gives way, and that one on ours.
    for (const float weapon : {0.5f, 2.0f, 4.5f})
        for (const float speed : {1.0f, 4.0f, 12.0f}) {
            const float struck = struck_mass(kHead, none, none), lighter = std::min(weapon, 10.0f);
            const auto strength = [&](float impulse) { return (std::sqrt(impulse / lighter + 0.5f) - 1) * 10 * 1.3f; };
            const float held = weapon * speed, free = held * struck / (weapon + struck);
            if (!(strength(held) > 0)) continue;
            CHECK_IN_RANGE(strength_of_blow(strength(held), held, weapon, 10, struck), std::max(strength(free), 0.0f) - 2e-3f, std::max(strength(free), 0.0f) + 2e-3f);
        }
    // Too weak for the game, had the link given way.
    CHECK_EQ(strength_of_blow(0.1f, 2.1f, 4, 10, 12.5f), 0.0f);
    CHECK_IN_RANGE(push_share(4.5f, 12.5f), 0.735f, 0.736f);
    CHECK_EQ(push_share(0, 12), 1.0f);
    // Nothing to reckon with: as it was.
    CHECK_EQ(strength_of_blow(5, 0, 1, 10, 12), 5.0f);
    CHECK_EQ(strength_of_blow(5, 3, 0, 10, 12), 5.0f);
}
