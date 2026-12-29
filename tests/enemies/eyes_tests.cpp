// How much an enemy sees of somebody who is how far away: the game's formula with the game's numbers, and with ours.
#include "game/enemies/eyes.hpp"
#include "testing.hpp"

using namespace coop::enemies;

namespace {

/// What all its sosigs have, by the files of the game.
constexpr Fall kGame{0.5f, 0.5f, 0.1f};

/// Of seconds in which he has somebody before his eyes so many are left; without end when he never notices him. The game counts the last two
/// seconds, and wants so many of them by how well he sees: 0.8 of the worst, 0.48 of a Greydog, 0.3 of an ordinary guard.
double notices_after(const Fall& fall, float at, float wants) {
    const double seconds = wants / share_seen(fall, at);
    return seconds <= 2 ? seconds : 1e9;
}

}  // namespace

TEST(Eyes_TheGameHasAHoleInTheMiddle) {
    CHECK_IN_RANGE(share_seen(kGame, 0.49f), 1.0f, 1.0f);
    CHECK_IN_RANGE(share_seen(kGame, 0.5f), 0.1f, 0.1001f);
    CHECK_IN_RANGE(share_seen(kGame, 0.75f), 0.549f, 0.551f);
    CHECK_IN_RANGE(share_seen(kGame, 0.999f), 0.99f, 1.0f);
    CHECK_IN_RANGE(share_seen(kGame, 1.0f), 0.0999f, 0.1001f);
    CHECK(notices_after(kGame, 0.45f, 0.482f) < 1 && notices_after(kGame, 0.55f, 0.482f) > 1000 && notices_after(kGame, 0.95f, 0.482f) < 1);
}

TEST(Eyes_WithoutAHoleEverybodyIsNoticed) {
    const Fall ours = without_a_hole(kGame);
    double games = 0, mine = 0;
    for (int i = 0; i < 1000; i++) {
        const float at = (float(i) + 0.5f) / 1000;
        for (const float wants : {0.802f, 0.482f, 0.3f}) {
            CHECK_MSG(notices_after(ours, at, wants) < 1.5, "at %.2f of his sight", double(at));
            // Whoever comes towards him from afar walks through the outer half first.
            CHECK_MSG(notices_after(ours, at, wants) <= notices_after(kGame, at, wants), "later than alone at %.2f of his sight", double(at));
        }
        if (at < 0.5f) CHECK(share_seen(ours, at) == share_seen(kGame, at));
        else games += share_seen(kGame, at), mine += share_seen(ours, at);
        // At the edge, where the game does not need it, nothing is given.
        if (at > 0.95f) CHECK(share_seen(ours, at) - share_seen(kGame, at) < 0.05f);
    }
    CHECK_IN_RANGE(mine / games, 1.4, 1.42);
}

TEST(Eyes_WhoHasNoHoleKeepsHis) {
    // Drones and mines see everything everywhere in their sight.
    for (const Fall& fall : {Fall{1, 0, 1}, Fall{1, 0, 0.1f}, Fall{0.5f, 0.5f, 1}, Fall{0.5f, 0, 0.55f}, Fall{0.5f, 0.5f, 0.6f}}) CHECK(without_a_hole(fall) == fall);
    CHECK(without_a_hole(without_a_hole(kGame)) == without_a_hole(kGame));
}
