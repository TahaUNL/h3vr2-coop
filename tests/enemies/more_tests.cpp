// Who is added to a level that was made for more than one player: in which order, how many, and where it stops. The numbers themselves are
// a matter of taste (run/size.hpp); what they must keep to is tested in tests/scenes/size_tests.cpp.
#include <map>
#include <set>

#include "air.hpp"
#include "game/enemies/more.hpp"
#include "game/run/size.hpp"
#include "testing.hpp"

using namespace enemies_test;
using namespace coop::enemies;

namespace {

More level_with(int halls) {
    More more;
    for (int i = 0; i < halls; i++) more.hall();
    return more;
}
/// All that would be added if nobody ever came of it.
std::vector<More::Patrol> all_patrols(More more, const More::Level& level) {
    std::vector<More::Patrol> all;
    while (const auto one = more.next(level, {})) {
        all.push_back(*one);
        REQUIRE(all.size() < 1000);
    }
    for (int i = 0; i < 5; i++) CHECK(!more.next(level, {}));
    return all;
}

}  // namespace

TEST(More_OneInEveryHallThenASecondOne) {
    std::set<int> first;
    for (i32 seed = 0; seed < 200; seed++) {
        const auto all = all_patrols(level_with(7), {.stage = 1, .players = 2 + seed % 3, .seed = seed});
        REQUIRE(all.size() == 7 + 7);
        for (int round = 0; round < 2; round++) {
            std::multiset<int> halls;
            for (int i = 0; i < 7; i++) halls.insert(all[size_t(round * 7 + i)].hall);
            CHECK(halls == (std::multiset<int>{0, 1, 2, 3, 4, 5, 6}));
        }
        first.insert(all[0].hall);
    }
    CHECK_EQ(first.size(), size_t(7));
}

TEST(More_EveryOneHasLuckOfHisOwn) {
    for (const i32 seed : {0, 1, -1, 4711, i32(0x80000000)}) {
        const More::Level level{.stage = 2, .players = 3, .seed = seed};
        const auto all = all_patrols(level_with(9), level);
        std::set<i32> seeds{seed};
        for (const auto& one : all) CHECK_MSG(seeds.insert(one.seed).second, "%d comes twice", one.seed);
        // On the same level it is always the same.
        CHECK(all_patrols(level_with(9), level) == all);
    }
    // Two levels whose seeds are neighbours have nothing in common.
    CHECK(all_patrols(level_with(9), {.stage = 2, .players = 3, .seed = 5}) != all_patrols(level_with(9), {.stage = 2, .players = 3, .seed = 6}));
}

TEST(More_EveryHallHasLuckOfItsOwn) {
    std::set<i32> seeds;
    for (const i32 of_the_level : {0, 1, -5, 4711}) {
        More more;
        for (int hall = 0; hall < 50; hall++) {
            const i32 seed = more.luck_of_next_hall(of_the_level);
            CHECK_EQ(more.luck_of_next_hall(of_the_level), seed);  // asked twice for the same hall
            CHECK_MSG(seeds.insert(seed).second, "%d comes twice", seed);
            more.hall();
        }
    }
}

TEST(More_NobodyForOneAndNobodyInOtherLevels) {
    for (int stage = -1; stage < 7; stage++)
        for (int players = 0; players <= 4; players++) {
            const bool grows = players >= 2 && stage >= 0 && stage < 5;
            CHECK_EQ(all_patrols(level_with(5), {.stage = stage, .players = players, .seed = 3}).empty(), !grows);
        }
    CHECK(all_patrols(level_with(0), {.stage = 0, .players = 4, .seed = 3}).empty());
}

TEST(More_UntilThereAreEnough) {
    const run::ForPlayers<int>* const numbers = run::kFighters;
    for (int stage = 0; stage < run::kGrowing; stage++)
        for (int players = 2; players <= 4; players++) {
            const int number = run::of(numbers[stage], players);
            double sum = 0;
            float least = 1e9f, most = 0;
            for (i32 seed = 0; seed < 500; seed++) {
                const More::Level level{.stage = stage, .players = players, .seed = seed * 7919};
                const float wanted = More::wanted(level);
                least = std::min(least, wanted), most = std::max(most, wanted), sum += double(wanted);
                // Whoever comes with a patrol counts. It ends with the first that is enough, and nobody goes.
                More more = level_with(40);
                Census now{.fighters = 3};
                while (more.next(level, now)) now.fighters++;
                CHECK_MSG(float(now.fighters) >= wanted && float(now.fighters) < wanted + 1, "%d and not %.1f", now.fighters, double(wanted));
                // What the game has sent is enough, or more than that: nobody is added, and nobody is taken away.
                CHECK(!level_with(40).next(level, {.fighters = int(std::ceil(wanted))}));
            }
            CHECK_IN_RANGE(least, float(number) * 0.849f, float(number) * 0.87f);
            CHECK_IN_RANGE(most, float(number) * 1.13f, float(number) * 1.151f);
            CHECK_IN_RANGE(sum / 500, number * 0.98, number * 1.02);
        }
}

TEST(More_StopsBeforeItIsTooMuch) {
    // Civilians think too, and drones cost as much.
    for (int players = 2; players <= 4; players++) {
        const More::Level level{.stage = 1, .players = players, .seed = 12};
        const int most = run::of(run::kMostAlive, players);
        const auto adds = [&](const Census& now) { return level_with(5).next(level, now).has_value(); };
        CHECK(adds({.fighters = 2, .civilians = most - 3}));
        CHECK(!adds({.fighters = 2, .civilians = most - 2}));
        CHECK(!adds({.fighters = 2, .civilians = most + 20}));
        // When some of them have gone meanwhile it goes on where it was.
        More more = level_with(3);
        const auto first = more.next(level, {});
        CHECK(!more.next(level, {.civilians = most}));
        const auto second = more.next(level, {});
        REQUIRE(first && second);
        CHECK(second->hall != first->hall);
    }
}

TEST(More_NoMoreDronesThanEnough) {
    const More::Level level{.stage = 3, .players = 3, .seed = 12};
    // The rooms of a level can have enough of them. Patrols that bring none go on.
    for (const int drones : {run::kMostDrones - 1, run::kMostDrones, run::kMostDrones + 5}) {
        More more = level_with(2);
        for (int i = 0; i < 4; i++) CHECK(more.next(level, {.fighters = 5, .drones = drones}));
        CHECK(!more.next(level, {.fighters = 5, .drones = drones}));
    }
    // One that brings some was the last one.
    More more = level_with(4);
    CHECK(more.next(level, {.drones = run::kMostDrones - 1}));
    CHECK(more.next(level, {.drones = run::kMostDrones + 1}));
    CHECK(more.next(level, {.drones = run::kMostDrones + 1}));
    CHECK(!more.next(level, {.drones = run::kMostDrones + 3}));
}
