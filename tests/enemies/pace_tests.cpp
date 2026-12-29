// How often who is sent.
#include <cstdio>

#include "air.hpp"
#include "game/enemies/pace.hpp"
#include "testing.hpp"

using namespace enemies_test;
using namespace coop::enemies;

TEST(Pace_ByDistance) {
    CHECK(wanted(3, false) == Pace::Fast);
    CHECK(wanted(15, false) == Pace::Fast);
    CHECK(wanted(20, false) == Pace::Medium);
    CHECK(wanted(20, true) == Pace::Fast);
    CHECK(wanted(80, true) == Pace::Medium);
    CHECK(wanted(80, false) == Pace::Slow);
    CHECK_IN_RANGE(1 / seconds(Pace::Fast), 17, 21);
    CHECK_IN_RANGE(1 / seconds(Pace::Medium), 8, 11);
    CHECK_IN_RANGE(1 / seconds(Pace::Slow), 2.5, 3.5);
}

TEST(Pace_NeverMoreThanTheBudget) {
    Random r(1);
    for (int i = 0; i < 2000; i++) {
        std::vector<Mover> movers(1 + r.below(100));
        for (Mover& m : movers) m.distance = r.f(0, r.chance(0.5) ? 14.0f : 90.0f), m.busy = r.chance(0.5);
        std::vector<Mover*> list;
        for (Mover& m : movers) list.push_back(&m);
        const float budget = r.f(9, 30);
        share_out(list, budget);
        float all = 0;
        bool less = false;
        for (const Mover& m : movers) {
            all += 1.0f / float(ticks(m.pace));
            less |= m.pace > wanted(m.distance, m.busy);
            CHECK(m.pace >= wanted(m.distance, m.busy));
        }
        CHECK_MSG(all <= budget + 0.001f, "%zu movers get %g samples per tick, there are %g", movers.size(), double(all), double(budget));
        if (!less) continue;
        // Nobody who is farther away and does the same gets more than somebody near.
        for (const Mover& a : movers)
            for (const Mover& b : movers)
                if (a.busy == b.busy && a.distance < b.distance) CHECK(a.pace <= b.pace);
    }
}

TEST(Pace_WhoIsNearComesFirst) {
    CHECK(priority(2, false) > priority(30, false));
    CHECK(priority(30, true) > priority(30, false));
    CHECK(priority(1000, false) > 0);
}
