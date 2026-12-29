// The gate in front of the exit with more than one player.
#include "party.hpp"

using namespace world_test;

namespace {

struct Gate : Played {
    int gate, front, back;
    explicit Gate(int guests = 3, Quality quality = {.latency = 0.05, .jitter = 0.01}) : Played(guests, quality) {
        gate = host().level.all(Class::Airlock)[0];
        front = host().level.things[size_t(gate)].front;
        back = host().level.things[size_t(gate)].back;
        each([&](Machine& m) { m.level.head_at = m.level.things[size_t(gate)].found.at; });
        run(0.3);
    }
    Thing& door(int machine, int d) { return at(machine).level.things[size_t(d)]; }
    bool is_open(int machine, int d) { return door(machine, d).v[door::kOpen] != 0; }
    /// The button beside the front door: the hook asks first, then the game does it.
    bool press_front(int machine) {
        Machine& m = at(machine);
        return m.world.may_open_airlock(m.number(gate)) && m.level.press_airlock(gate);
    }
    void walk_in(int machine) { at(machine).level.walk_into(gate); }
    void walk_out(int machine) { at(machine).level.walk_out(); }
    int cleaned(int machine) { return at(machine).level.cleaned; }
};

}  // namespace

TEST(World_Airlock_OnePlayer) {
    Gate g(1);
    REQUIRE(g.press_front(1));
    CHECK(g.until([&] { return g.is_open(0, g.front); }, 1));
    g.walk_in(1);
    CHECK(g.until([&] { return !g.is_open(0, g.front) && !g.is_open(1, g.front); }, 1));
    CHECK(g.until([&] { return g.is_open(1, g.back) && g.is_open(0, g.back); }, 3));
    CHECK_EQ(g.cleaned(1), 1);
    CHECK_EQ(g.cleaned(0), 0);
    CHECK_EQ(g.host().level.shows, 1);  // the others see it work
    g.walk_out(1);
    g.still_as_the_host("after one has gone through");
}

TEST(World_Airlock_NobodyOpensItWhileSomebodyIsCleaned) {
    Gate g;
    REQUIRE(g.press_front(1));
    g.run(0.5);
    g.walk_in(1);
    g.run(0.5);
    CHECK(!g.press_front(2));
    CHECK(!g.press_front(0));
    g.run(2);  // clean, and on his way out
    CHECK(g.is_open(2, g.back));
    CHECK(!g.press_front(2));
    g.walk_out(1);
    g.run(0.3);
    CHECK(g.press_front(2));
    g.run(0.3);
    CHECK(g.is_open(1, g.front));
    CHECK(!g.is_open(1, g.back));
    g.still_as_the_host("after the next one has opened it");
}

TEST(World_Airlock_WhoIsTooFastIsRefusedByTheHost) {
    // One opens the door and is inside before the other has heard of it. He presses the button too.
    Gate g(2, {.latency = 0.12});
    REQUIRE(g.press_front(1));
    g.run(0.05);
    g.walk_in(1);
    g.run(0.05);
    REQUIRE(!g.is_open(1, g.front));
    REQUIRE(g.press_front(2));
    CHECK(g.is_open(2, g.front));
    g.run(0.6);
    for (int m = 0; m < 3; m++) CHECK(!g.is_open(m, g.front));
    CHECK(g.until([&] { return g.is_open(0, g.back) && g.is_open(1, g.back) && g.is_open(2, g.back); }, 3));
    CHECK_EQ(g.cleaned(1), 1);
    g.walk_out(1);
    g.still_as_the_host("after the race");
}

TEST(World_Airlock_TogetherInside_EverybodyIsCleaned) {
    Gate g;
    REQUIRE(g.press_front(3));
    g.run(0.5);
    g.walk_in(1);
    g.run(0.02);
    g.walk_in(2);
    g.run(0.15);  // for the third the door is closing already; his game does not notice him any more
    g.walk_in(3);
    CHECK(g.until([&] { return g.cleaned(1) == 1 && g.cleaned(2) == 1 && g.cleaned(3) == 1; }, 4));
    CHECK(g.until([&] { return g.is_open(1, g.back) && g.is_open(2, g.back) && g.is_open(3, g.back); }, 3));
    for (int m = 1; m <= 3; m++) g.walk_out(m);
    g.still_as_the_host("after three together");
}

TEST(World_Airlock_WhoStandsAroundDoesNotLockOutTheOthers) {
    Gate g(2);
    REQUIRE(g.press_front(1));
    g.run(0.5);
    g.walk_in(1);
    g.run(3);
    REQUIRE(g.is_open(2, g.back));
    CHECK(!g.press_front(2));
    // He has gone to fetch a coffee.
    CHECK(g.until([&] { return g.press_front(2); }, 8));
    g.run(1);
    CHECK(g.is_open(2, g.front));  // his machine leaves it open for the one who comes in
    g.walk_in(2);
    CHECK(g.until([&] { return g.cleaned(2) == 1; }, 3));
    CHECK(g.until([&] { return g.is_open(2, g.back) && g.is_open(1, g.back); }, 4));
    // Both doors were closed around him once more, so he was cleaned once more.
    CHECK_EQ(g.cleaned(1), 2);
    g.walk_out(1);
    g.walk_out(2);
    g.still_as_the_host("after the coffee");
}

TEST(World_Airlock_NobodyIsLeftBehindClosedDoors) {
    Gate g(1);
    g.walk_in(1);  // whatever has brought him there
    CHECK(g.until([&] { return g.is_open(1, g.back); }, 4));
    CHECK_EQ(g.cleaned(1), 1);
}

TEST(World_Airlock_WhoLeavesTheGameInsideIsForgotten) {
    Gate g(2);
    REQUIRE(g.press_front(1));
    g.run(0.5);
    g.walk_in(1);
    g.run(0.4);
    CHECK(!g.press_front(2));
    g.leave(1);
    g.run(2);  // until the picture of it has ended here
    CHECK(g.press_front(2));
    g.still_as_the_host("after he has left");
}

TEST(World_Airlock_WhoIsSilentInsideIsForgotten_AndRememberedWhenHeIsBack) {
    Gate g(2);
    REQUIRE(g.press_front(1));
    g.run(0.5);
    g.walk_in(1);
    g.run(0.4);
    CHECK(!g.press_front(2));
    g.net.outage(1, 10);
    g.run(4);
    CHECK(g.press_front(2));
    g.run(7);
    const Props& p = g.host().world.props();
    CHECK((p.thing(g.host().number(g.gate)).values[0].truth & part_of(1, airlock::kBits)) != 0);
    g.walk_out(1);
    g.still_as_the_host("after he is back");
    CHECK((p.thing(g.host().number(g.gate)).values[0].truth & part_of(1, airlock::kBits)) == 0);
}

TEST(World_Airlock_AllFourOneAfterTheOther) {
    Gate g(3, {.latency = 0.08, .jitter = 0.03, .loss = 0.05});
    for (int m = 0; m < 4; m++) {
        REQUIRE_MSG(g.until([&] { return g.press_front(m); }, 10), "player %d cannot open the door", m);
        REQUIRE(g.until([&] { return g.is_open(m, g.front); }, 2));
        g.run(0.7);
        g.walk_in(m);
        REQUIRE_MSG(g.until([&] { return g.cleaned(m) == 1 && g.is_open(m, g.back); }, 5), "player %d is stuck", m);
        g.run(1);
        g.walk_out(m);
    }
    g.still_as_the_host("after all four");
}
