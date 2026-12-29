// Levers and lids: who holds one moves it for everybody.
#include "party.hpp"

using namespace world_test;

namespace {

int lever(Played& l, int n = 0) { return l.host().level.all(Class::Lever)[size_t(n)]; }

/// The handle of the crate `n` on this machine, and the thing it stands for.
const Moved::Handle& crate(Machine& m, Machine& host, int n) {
    const int at_host = host.level.number_of(host.level.all(Class::Crate)[size_t(n)]);
    const rep::EntityId id = host.world.moved().find(at_host)->entity;
    for (const Moved::Handle& h : m.world.moved().handles())
        if (h.entity == id) return h;
    REQUIRE(false);
    return m.world.moved().handles()[0];
}
Thing& lid(Machine& m, Machine& host, int n) { return m.level.numbered(crate(m, host, n).number); }

}  // namespace

TEST(World_LeverMovesForTheOthers_AndActsForThePullerOnly) {
    Played l;
    const int i = lever(l);
    l.at(1).level.things[size_t(i)].pull = 1;
    CHECK(l.until([&] { return l.at(2).level.things[size_t(i)].where > 0.5f && l.host().level.things[size_t(i)].where > 0.5f; }, 1));
    l.run(0.5);
    CHECK_EQ(l.at(1).level.things[size_t(i)].pulled, 1);
    CHECK(l.at(2).level.things[size_t(i)].where > 0.98f);
    l.at(1).level.things[size_t(i)].pull = -1;
    l.still_as_the_host("after the lever was let go");
    CHECK_EQ(l.at(1).level.things[size_t(i)].where, 0.0f);
    CHECK_EQ(l.at(2).level.things[size_t(i)].pulled + l.host().level.things[size_t(i)].pulled, 0);
    CHECK(!l.at(2).level.things[size_t(i)].driven);
    CHECK(!l.host().level.things[size_t(i)].driven);
}

TEST(World_LeverMovesEvenly) {
    Played l(2, {.latency = 0.05, .jitter = 0.02, .loss = 0.05});
    const int i = lever(l);
    l.at(1).level.things[size_t(i)].pull = 1;
    float last = 0, largest = 0;
    for (int f = 0; f < 80; f++) {
        l.frame();
        const float at = l.at(2).level.things[size_t(i)].where;
        CHECK(at >= last - 0.002f);
        largest = std::max(largest, at - last);
        last = at;
    }
    CHECK(last > 0.98f);
    CHECK_MSG(largest < 0.12f, "a jump of %.3f", double(largest));  // 0.042 is the hand's own speed
}

TEST(World_TwoHandsAtOneLever_OneGetsIt) {
    Played l;
    const int i = lever(l);
    l.at(1).level.things[size_t(i)].pull = 0.6f;
    l.at(2).level.things[size_t(i)].pull = 0.3f;
    l.run(1);
    const int opened = l.at(1).level.hands_opened + l.at(2).level.hands_opened;
    CHECK_EQ(opened, 1);
    const int winner = l.at(1).level.hands_opened ? 2 : 1;
    CHECK(l.at(winner).level.things[size_t(i)].pull >= 0);
    for (int m = 0; m < 3; m++) CHECK(std::fabs(l.at(m).level.things[size_t(i)].where - l.at(winner).level.things[size_t(i)].where) < 0.01f);
    l.at(winner).level.things[size_t(i)].pull = -1;
    l.still_as_the_host("after two hands");
}

TEST(World_NobodyTakesALeverOutOfAHand) {
    Played l;
    const int i = lever(l);
    l.at(1).level.things[size_t(i)].pull = 0.6f;
    l.run(1);
    for (int n = 0; n < 5; n++) {
        l.at(2).level.things[size_t(i)].pull = 0.2f;
        l.host().level.things[size_t(i)].pull = 0.9f;
        l.run(0.4);
    }
    CHECK(l.at(1).level.things[size_t(i)].pull > 0);
    CHECK_EQ(l.at(1).level.hands_opened, 0);
    CHECK(std::fabs(l.at(2).level.things[size_t(i)].where - 0.6f) < 0.01f);
    CHECK_EQ(l.at(2).level.things[size_t(i)].pull, -1.0f);
    l.each([&](Machine& m) { m.level.things[size_t(i)].pull = -1; });
    l.still_as_the_host("after the tug of war");
}

TEST(World_OwnerGrabsAgain_TheOtherIsTooLate) {
    // It is his already, so he does not have to ask. The other one's claim reaches the host after his hand.
    Played l(2, {.latency = 0.08});
    const int i = lever(l);
    l.at(1).level.things[size_t(i)].pull = 0.5f;
    l.run(1);
    l.at(1).level.things[size_t(i)].pull = -1;
    REQUIRE(l.calm());
    l.at(1).level.things[size_t(i)].pull = 0.8f;
    l.run(0.03);
    l.at(2).level.things[size_t(i)].pull = 0.4f;
    l.run(1);
    CHECK_EQ(l.at(1).level.hands_opened, 0);
    CHECK_EQ(l.at(2).level.hands_opened, 1);
    CHECK(std::fabs(l.at(2).level.things[size_t(i)].where - 0.8f) < 0.01f);
    l.at(1).level.things[size_t(i)].pull = -1;
    l.still_as_the_host("after both hands");
}

TEST(World_JoinerWhoHasHeardNothingNew_StillSeesTheLastPlace) {
    // A lid moves while nothing gets through to him: what he is told afterwards is old, and nobody moves
    // anything any more that would start his clock for that player.
    Played l(1);
    Thing& his = lid(l.at(1), l.host(), 1);
    his.pull = 0.3f;
    l.run(1);
    Machine& late = l.join(2);
    late.travel_time = 0.05;
    REQUIRE(l.until([&] { return late.registry->in_world(); }));
    l.net.outage(2, 1.6);
    his.pull = 0.8f;
    l.run(0.4);
    his.pull = -1;
    l.run(5);
    l.still_as_the_host("after the outage");
    CHECK(std::fabs(lid(late, l.host(), 1).where - 0.8f) < 0.01f);
    CHECK(std::fabs(his.where - 0.8f) < 0.01f);
}

TEST(World_WhoHeldALeverLeaves) {
    Played l;
    const int i = lever(l);
    l.at(1).level.things[size_t(i)].pull = 0.7f;
    l.run(0.7);
    CHECK(l.at(2).level.things[size_t(i)].where > 0.6f);
    l.leave(1);
    l.still_as_the_host("after he has left");
    CHECK_EQ(l.host().level.things[size_t(i)].where, 0.0f);
    // And the next one can have it.
    l.at(2).level.things[size_t(i)].pull = 1;
    l.run(1);
    CHECK_EQ(l.at(2).level.things[size_t(i)].pulled, 1);
    l.at(2).level.things[size_t(i)].pull = -1;
    l.still_as_the_host("after the next hand");
}

TEST(World_JoinWhileALeverIsHeld) {
    Played l(1);
    const int i = lever(l);
    l.at(1).level.things[size_t(i)].pull = 0.7f;
    l.run(1);
    l.join(2);
    REQUIRE(l.everybody_plays());
    l.run(0.5);
    CHECK(std::fabs(l.at(2).level.things[size_t(i)].where - 0.7f) < 0.01f);
    l.at(1).level.things[size_t(i)].pull = -1;
    l.still_as_the_host("after the join");
}

TEST(World_CratesAreBuiltForGuests) {
    Played l;
    const std::vector<int> crates = l.host().level.all(Class::Crate);
    REQUIRE(crates.size() == 12);
    for (int i : l.at(1).level.all(Class::Crate)) CHECK(l.at(1).level.things[size_t(i)].there);
    CHECK_EQ(l.at(1).level.all(Class::Crate).size(), crates.size());
    for (size_t n = 0; n < crates.size(); n++) {
        const int number = l.host().number(crates[n]);
        CHECK(distance(lid(l.at(2), l.host(), int(n)).found.at, l.host().level.crate(number).at.p) < 0.001f);
    }
}

TEST(World_GuestOpensACrate_LootAppearsAtTheHostOnce) {
    Played l;
    Thing& mine = lid(l.at(1), l.host(), 1);  // without latches
    mine.pull = 0.9f;
    l.run(1);
    CHECK(lid(l.host(), l.host(), 1).loot_out);
    CHECK(!lid(l.host(), l.host(), 2).loot_out);
    mine.pull = -1;
    l.still_as_the_host("after the lid");
    CHECK(std::fabs(lid(l.at(2), l.host(), 1).where - 0.9f) < 0.01f);
    CHECK(!mine.loot_out);
}

TEST(World_LatchesFirst_ThenTheLid) {
    Played l;
    Thing& mine = lid(l.at(1), l.host(), 0);
    mine.all_latches = 3;
    mine.latches = 1;
    CHECK(l.until([&] { return lid(l.at(2), l.host(), 0).latches == 1 && lid(l.host(), l.host(), 0).latches == 1; }, 1));
    // Another player opens the second one.
    Thing& his = lid(l.at(2), l.host(), 0);
    his.all_latches = 3;
    his.latches |= 2;
    CHECK(l.until([&] { return mine.latches == 3 && lid(l.host(), l.host(), 0).latches == 3; }, 1));
    his.pull = 0.5f;
    l.run(1);
    his.pull = -1;
    l.still_as_the_host("after the case is open");
    CHECK(std::fabs(mine.where - 0.5f) < 0.01f);
    CHECK(lid(l.host(), l.host(), 0).loot_out);
}

TEST(World_PushedLidIsPassedOn) {
    // Something on one machine has moved the lid without a hand: he himself, or a bullet from far away.
    for (const bool far : {false, true})
        for (int moment = 0; moment < 20; moment++) {
            Played l;
            REQUIRE(l.calm());
            l.run(3);
            Thing& mine = lid(l.at(1), l.host(), 4);
            l.at(1).level.head_at = mine.found.at;
            if (far) l.at(1).level.head_at.x += 200;
            for (int f = 0; f < moment; f++) l.frame();
            for (int f = 0; f < 5; f++) {
                l.at(1).on_late = [&] { mine.where += 0.06f; };
                l.frame();
            }
            l.at(1).on_late = nullptr;
            l.still_as_the_host("after the push");
            for (int m = 0; m < 3; m++) CHECK_MSG(std::fabs(lid(l.at(m), l.host(), 4).where - 0.3f) < 0.01f, "far %d, moment %d, machine %d: at %.2f", far, moment, m, double(lid(l.at(m), l.host(), 4).where));
        }
}

TEST(World_LidStaysWhereItWasLetGo_InEveryFrame) {
    for (const double latency : {0.003, 0.04, 0.12})
        for (int opener = 0; opener < 3; opener++) {
            Played l(2, {.latency = latency, .jitter = latency / 4});
            Thing& his = lid(l.at(opener), l.host(), 1);
            his.pull = 0.9f;
            l.run(1);
            his.pull = -1;
            float lowest = 1;
            for (int f = 0; f < 3 * 72; f++) {
                l.frame();
                for (int m = 0; m < 3; m++) lowest = std::min(lowest, lid(l.at(m), l.host(), 1).where);
            }
            CHECK_MSG(lowest > 0.89f, "latency %.3f, opened by %d: for somebody it was at %.2f", latency, opener, double(lowest));
            l.still_as_the_host("after the lid");
        }
}

TEST(World_TwoAtOneLid_EndAtTheSamePlace) {
    // One of them throws it open. Before the other one has heard of that he takes hold of it, does not move it, and lets go: he has it then,
    // and his is shut.
    for (const int opener : {0, 1})
        for (int wait = 0; wait < 10; wait++) {
            Played l(2, {.latency = 0.06});
            REQUIRE(l.calm());
            const int other = opener == 0 ? 2 : 0;
            Thing &thrown = lid(l.at(opener), l.host(), 1), &held = lid(l.at(other), l.host(), 1);
            for (int f = 0; f < 3; f++) {
                l.at(opener).on_late = [&] { thrown.where += 0.3f; };
                l.frame();
            }
            l.at(opener).on_late = nullptr;
            for (int f = 0; f < wait; f++) l.frame();
            held.pull = held.where;
            for (int f = 0; f < 3; f++) l.frame();
            held.pull = -1;
            l.still_as_the_host("after both of them");
            const float at = lid(l.host(), l.host(), 1).where;
            for (int m = 0; m < 3; m++) CHECK_MSG(std::fabs(lid(l.at(m), l.host(), 1).where - at) < 0.01f, "opened by %d, %d frames: machine %d has it at %.2f, the host at %.2f", opener, wait, m, double(lid(l.at(m), l.host(), 1).where), double(at));
        }
}

TEST(World_SinkingLidStaysWithWhoHasOpenedIt) {
    // It falls slowly on its hinge, some time after he has let go. Nobody else has pushed it.
    for (const float speed : {0.02f, 0.05f, 0.1f, 0.3f, 1.0f})
        for (int opener = 0; opener < 3; opener++) {
            Played l;
            Thing& his = lid(l.at(opener), l.host(), 1);
            const rep::EntityId id = crate(l.at(opener), l.host(), 1).entity;
            his.pull = 0.9f;
            l.run(1);
            his.pull = -1;
            l.run(0.5);
            l.at(opener).on_late = [&] { his.where = std::max(his.where - speed / 72, 0.2f); };
            std::array<float, 3> last{1, 1, 1};
            float up = 0;
            int changes = 0;
            for (int f = 0; f < int((0.7f / speed + 3) * 72); f++) {
                l.frame();
                for (int m = 0; m < 3; m++) {
                    const float at = lid(l.at(m), l.host(), 1).where;
                    up = std::max(up, at - last[size_t(m)]);
                    last[size_t(m)] = at;
                    changes += l.at(m).registry->find(id)->owner != opener;
                }
            }
            CHECK_MSG(up < 0.002f && changes == 0, "%.2f a second, opened by %d: it went up by %.2f, and was somebody else's for %d frames", double(speed), opener, double(up), changes);
            l.at(opener).on_late = nullptr;
            l.still_as_the_host("after it has sunk");
            CHECK(std::fabs(his.where - 0.2f) < 0.01f);
        }
}

TEST(World_JoinerFindsOpenCrates) {
    Played l(1);
    Thing& mine = lid(l.at(1), l.host(), 1);
    mine.pull = 0.8f;
    l.run(1);
    mine.pull = -1;
    REQUIRE(l.calm());
    l.join(2);
    REQUIRE(l.everybody_plays());
    l.still_as_the_host("after the join");
    CHECK(std::fabs(lid(l.at(2), l.host(), 1).where - 0.8f) < 0.01f);
}
