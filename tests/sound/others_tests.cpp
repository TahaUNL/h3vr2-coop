// What the others hear of a sound that the game has made for the ears of its own player only. Which one stands in for which is a matter of the real
// table: table_tests.cpp, and tools/sounds/check.py.
#include "game/sound/others.hpp"

#include "made_up_table.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::sound;

TEST(Others_WhatStandsInForWhat) {
    const Table& t = made_up_table();
    StandIn s = for_others(t, made_up(kHighFive));
    CHECK(s.event == made_up(kSlap) && s.intensity == 0.3f);
    for (int only_for_him : {kPain, kDying}) CHECK(!for_others(t, made_up(only_for_him)).event);
    // Everything else is heard as it is: what stands in too, or it would be asked about twice.
    for (int i = 0; i < t.size(); i++) {
        if (i == kHighFive || i == kPain || i == kDying) continue;
        s = for_others(t, t[i].event);
        CHECK_MSG(s.event == t[i].event && s.intensity < 0, "%s", t[i].name);
    }
    const Event strange{{1, 2, 3, 4}};
    CHECK(for_others(t, strange).event == strange && for_others(Table{}, strange).event == strange);
    CHECK(!for_others(t, Event{}).event);
}

TEST(Others_ATableThatPointsNowhereIsSilent) {
    // Rather nothing than a shot in my own hand.
    const Row rows[] = {{{{1, 0, 0, 7}}, kShot, false, "event:/bang", 5}, {{{2, 0, 0, 7}}, kShot, false, "event:/far", 0, 0.5f}};
    const Table t{rows};
    CHECK(!for_others(t, rows[0].event).event);
    CHECK(for_others(t, rows[1].event).event == rows[0].event);
}
