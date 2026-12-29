// One stock of meat, metal and mustard for all players, and the metal of the ammunition terminals.
#include <cstdlib>
#include <deque>

#include "party.hpp"

using namespace world_test;

namespace {

Units operator+(const Units& a, const Units& b) { return {a.meat + b.meat, a.metal + b.metal, a.mustard + b.mustard}; }
Units operator-(const Units& a, const Units& b) { return {a.meat - b.meat, a.metal - b.metal, a.mustard - b.mustard}; }
Units kept(const Units& u) {
    const auto one = [](i32 n) { return std::clamp(n, 0, MadeUp::kMostUnits); };
    return {one(u.meat), one(u.metal), one(u.mustard)};
}
std::string text(const Units& u) { return testing::format("%d/%d/%d", u.meat, u.metal, u.mustard); }

bool everywhere(Party& p, const Units& u) {
    bool all = true;
    p.each([&](Machine& m) { all &= m.level.till == u; });
    return all;
}
void check_all(Party& p, const Units& u, const char* when) {
    p.each([&](Machine& m) { CHECK_MSG(m.level.till == u, "%s: machine %d has %s, not %s", when, int(m.id), text(m.level.till).c_str(), text(u).c_str()); });
}

/// Everybody works with this much.
struct Shop : Played {
    explicit Shop(int guests, const Units& stock, Quality quality = {.latency = 0.04, .jitter = 0.01}) : Played(guests, quality) {
        host().level.recycle(stock);
        REQUIRE(calm());
        check_all(*this, stock, "to begin with");
    }
    MadeUp& level(int i) { return at(i).level; }
};

}  // namespace

TEST(World_Stock_WhatOneThrowsInTheOtherBuysWith) {
    Played l(2);
    MadeUp &me = l.at(1).level, &friend_of_mine = l.at(2).level;
    me.recycle({300, 200, 100});
    // In no frame does it jump back for the one who has done it.
    for (int i = 0; i < 72; i++) {
        l.frame();
        CHECK(me.till == Units(300, 200, 100));
    }
    CHECK(everywhere(l, {300, 200, 100}));
    CHECK_EQ(me.stocks_set, 0);
    friend_of_mine.buy({50, 200, 0});
    CHECK(l.until([&] { return everywhere(l, {250, 0, 100}); }, 0.5));
    l.host().level.buy({250, 0, 0});
    CHECK(l.until([&] { return everywhere(l, {0, 0, 100}); }, 0.5));
    l.still_as_the_host("after three have used it");
    CHECK_EQ(friend_of_mine.stocks_set, 2);  // what I threw in, what the host has bought: each once
    CHECK_EQ(me.stocks_set, 2);
}

TEST(World_Stock_TwoWhoSpendTheLastOfItBothHaveIt) {
    for (const int first : {0, 1}) {
        Shop l(2, {100, 40, 0});
        l.level(first).buy({100, 0, 0});
        l.level(2).buy({80, 40, 0});
        CHECK_EQ(l.level(first).bought + l.level(2).bought, 2);
        for (int i = 0; i < 72; i++) {
            l.frame();
            l.each([&](Machine& m) { CHECK(m.level.till.meat >= 0 && m.level.till.metal >= 0); });
        }
        check_all(l, {0, 0, 0}, "after both have bought");
        // Nobody owes anything.
        l.level(1).recycle({10, 10, 10});
        l.still_as_the_host("and it goes on");
        check_all(l, {10, 10, 10}, "and it goes on");
    }
}

/// Each buys with what he sees. Nobody has got more out of it than that, and nobody owes anything afterwards.
TEST(World_Stock_BothSpendAllOfItWithoutTheNetwork) {
    Shop l(2, {1000, 0, 0});
    l.net.outage(1, 8);
    l.level(1).buy({1000, 0, 0});
    for (int i = 0; i < 5; i++) l.host().level.buy({200, 0, 0}), l.run(0.5);
    CHECK(l.level(1).till == Units{} && l.host().level.till == Units{});
    l.run(6);
    check_all(l, {}, "after the silence");
    l.level(1).recycle({500, 0, 0});
    l.still_as_the_host("and it goes on");
    check_all(l, {500, 0, 0}, "and it goes on");
}

TEST(World_Stock_HoldsNoMoreThanAMachineDoes) {
    Shop l(2, {4900, 0, 0});
    for (int i : {1, 2}) l.level(i).recycle({90, 0, 0});
    REQUIRE(l.calm());
    check_all(l, {5000, 0, 0}, "after both have thrown something in");
}

TEST(World_Stock_ManyActsBeforeTheFirstAnswer) {
    Shop l(1, {1000, 1000, 1000}, {.latency = 0.4, .jitter = 0.05});
    MadeUp& me = l.level(1);
    Units should = me.till;
    bool his = false;
    for (int i = 0; i < 120; i++) {
        const Units u{i % 7, 0, 3};
        if (i % 3) me.buy(u), should = should - u;
        else me.recycle(u), should = should + u;
        l.frame();
        if (i == 50) l.host().level.buy({500, 0, 0});
        if (i > 50 && !his && me.till.meat == should.meat - 500) his = true, should.meat -= 500;
        CHECK_MSG(me.till == should, "after act %d: %s, not %s", i, text(me.till).c_str(), text(should).c_str());
    }
    CHECK(his);
    REQUIRE(l.calm());
    check_all(l, should, "after many acts");
    CHECK_EQ(me.stocks_set, 2);  // what was there at the beginning, and the host's one purchase
}

TEST(World_Stock_HostBringsWhatHeHasGatheredAlone) {
    Warnings warnings;
    Party p(3);
    p.host().go_to(3);
    REQUIRE(p.until([&] { return p.host().playing(); }));
    p.host().level.recycle({700, 0, 20});
    p.run(1);
    // Who comes has none of his own to bring, whatever stands on his screen by then.
    p.join(1).after_build = [](MadeUp& level) { level.recycle({900, 900, 900}); };
    REQUIRE(p.everybody_plays());
    REQUIRE(p.calm());
    check_all(p, {700, 0, 20}, "after somebody has joined");
    p.at(1).level.buy({100, 0, 0});
    REQUIRE(p.calm());
    p.join(2);
    REQUIRE(p.everybody_plays());
    REQUIRE(p.calm());
    check_all(p, {600, 0, 20}, "for who comes later");
    p.compare("for who comes later");
}

TEST(World_Stock_HostingBeginsInTheMiddleOfALevel) {
    Warnings warnings;
    Party p(3);
    Machine& h = p.host();
    h.world.session_ended();
    h.go_to(11);
    REQUIRE(p.until([&] { return h.level.standing() && h.world.ready(); }));
    h.level.recycle({40, 50, 60});
    p.run(1);
    CHECK_EQ(h.level.stocks_asked, 0);  // alone nothing of ours looks at it
    h.world.session_started(*h.registry);
    p.join(1);
    REQUIRE(p.everybody_plays());
    REQUIRE(p.calm());
    check_all(p, {40, 50, 60}, "after somebody has joined");
}

TEST(World_Stock_TheNextLevelBeginsEmpty) {
    Shop l(3, {500, 500, 500});
    l.level(1).recycle({1, 2, 3});
    l.host().go_to(99);
    l.level(2).buy({100, 0, 0});  // in the old one
    REQUIRE(l.everybody_plays());
    l.run(0.5);
    check_all(l, {}, "in the next level");
    l.level(3).recycle({7, 0, 0});
    l.still_as_the_host("in the next level");
    check_all(l, {7, 0, 0}, "in the next level");
}

/// The game empties the stock when it finds that the level is another one. Nobody has bought anything then.
TEST(World_Stock_EmptiedByTheGame_IsNobodysPurchase) {
    Shop l(2, {500, 400, 300});
    l.level(1).forget_the_level();
    REQUIRE(l.level(1).till == Units{});
    l.run(0.5);
    check_all(l, {500, 400, 300}, "after a guest's game has emptied it");
    // The host's game has the last word.
    l.host().level.forget_the_level();
    l.run(0.5);
    check_all(l, {}, "after the host's game has emptied it");
    l.level(2).recycle({5, 5, 5});
    l.still_as_the_host("and it goes on");
    check_all(l, {5, 5, 5}, "and it goes on");
}

TEST(World_Stock_AfterALongSilence_EverythingCountsOnce) {
    Shop l(2, {1000, 1000, 1000});
    l.net.outage(1, 9);
    Units sum = l.host().level.till;
    for (int i = 0; i < 8; i++) {
        l.level(1).buy({10, 0, 1});
        l.level(2).recycle({0, 5, 0});
        l.host().level.buy({0, 0, 2});
        sum = sum - Units{10, 0, 1} + Units{0, 5, 0} - Units{0, 0, 2};
        l.run(1);
        CHECK_EQ(l.level(1).till.meat, 1000 - 10 * (i + 1));  // for him it goes on
    }
    CHECK_EQ(l.host().level.till.meat, 1000);
    l.still_as_the_host("after the silence");
    check_all(l, sum, "after the silence");
}

TEST(World_Stock_WhatIsLostInARepairIsSaidAgain) {
    Shop l(1, {100, 100, 100});
    l.host().deaf = true;
    l.level(1).buy({30, 0, 0});
    l.run(0.3);
    REQUIRE(l.host().missed == 1);
    CHECK_EQ(l.host().level.till.meat, 100);
    l.host().deaf = false;
    l.at(1).world.resynced();
    l.run(0.5);
    check_all(l, {70, 100, 100}, "after the repair");
    l.still_as_the_host("after the repair");
}

TEST(World_Stock_WhatIsSaidTwiceCountsOnce) {
    Shop l(1, {100, 100, 100});
    l.level(1).buy({30, 0, 0});
    // The host has counted it, and his word about that is still on its way.
    REQUIRE(l.until([&] { return l.host().level.till.meat == 70; }, 1));
    l.at(1).world.resynced();
    l.run(0.5);
    check_all(l, {70, 100, 100}, "after he has said it twice");
    l.level(1).buy({30, 0, 0});
    l.still_as_the_host("and it goes on");
    check_all(l, {40, 100, 100}, "and it goes on");
}

TEST(World_Stock_ARepairInTheMiddleOfManyActs) {
    for (const double latency : {0.02, 0.1, 0.3}) {
        Shop l(2, {4000, 4000, 4000}, {.latency = latency, .jitter = 0.02});
        Units sum = l.host().level.till;
        const int terminal = l.host().level.all(Class::AmmoTerminal)[0];
        int rounds = 0;
        l.at(1).damage();
        for (int i = 0; i < 72 * 8; i++) {
            if (i % 3 == 0) l.level(1).buy({1, 0, 0}), sum = sum - Units{1, 0, 0};
            if (i % 5 == 0) l.level(2).recycle({0, 1, 0}), sum = sum + Units{0, 1, 0};
            if (i % 7 == 0) l.host().level.buy({0, 0, 1}), sum = sum - Units{0, 0, 1};
            if (i % 24 == 0) rounds += l.level(1).load_round(terminal);
            l.frame();
        }
        CHECK_EQ(l.at(1).registry->stats().resyncs, 1u);
        REQUIRE(l.calm());
        check_all(l, sum, "after a repair");
        l.each([&](Machine& m) { CHECK_EQ(m.level.things[size_t(terminal)].metal, 30 - rounds); });
        for (const std::string& p : l.level(1).problems) CHECK_MSG(false, "%s", p.c_str());
    }
}

/// The same game, whose acts have numbers already: into its old place, and into one where the host remembers somebody else's.
TEST(World_Stock_WhoIsThrownOutComesBackToTheHosts) {
    for (const int place : {1, 3}) {
        Shop l(2, {1000, 1000, 1000}, {.latency = 0.1});
        l.join(3);
        REQUIRE(l.everybody_plays());
        for (int i = 0; i < 20; i++) l.level(3).buy({1, 0, 0}), l.run(0.05);
        REQUIRE(l.calm());
        l.leave(3);
        l.run(0.5);

        l.level(1).buy({100, 0, 0});  // the host hears of it
        l.run(0.3);
        l.level(1).buy({10, 0, 0});  // not of this
        l.frame();
        l.throw_out(1);
        l.level(1).buy({300, 0, 0});  // nor of what he does without the others
        l.run(0.5);
        CHECK_EQ(l.level(1).till.meat, 980 - 100 - 10 - 300);
        l.comes_back(1, place);
        REQUIRE(l.everybody_plays());
        REQUIRE(l.calm());
        check_all(l, {880, 1000, 1000}, "after he has come back");
        for (int i = 0; i < 3; i++) {
            l.level(place).buy({0, 7, 0});
            l.run(0.2);
        }
        l.still_as_the_host("after he has bought something again");
        check_all(l, {880, 979, 1000}, "after he has bought something again");
    }
}

TEST(World_Stock_SomebodyElseComesInHisPlace) {
    Shop l(2, {1000, 0, 0});
    for (int i = 0; i < 5; i++) {
        l.level(1).buy({10, 0, 0});
        l.run(0.1);
    }
    REQUIRE(l.calm());
    l.leave(1);
    l.run(1);
    l.join(1);
    REQUIRE(l.everybody_plays());
    check_all(l, {950, 0, 0}, "for the new one");
    l.level(1).buy({50, 0, 0});
    l.still_as_the_host("after his first purchase");
    check_all(l, {900, 0, 0}, "after his first purchase");
}

TEST(World_Stock_WhoLeavesKeepsWhatHeSees) {
    Shop l(2, {800, 0, 0});
    l.at(1).world.session_ended();
    l.host().level.buy({300, 0, 0});
    l.run(0.5);
    CHECK_EQ(l.level(1).till.meat, 800);
    l.level(1).buy({100, 0, 0});
    l.run(0.5);
    CHECK_EQ(l.level(1).till.meat, 700);
    CHECK_EQ(l.host().level.till.meat, 500);
    CHECK_EQ(l.level(2).till.meat, 500);
}

TEST(World_Stock_SwitchedOffAtAGuest_HisIsHisOwn) {
    Shop l(2, {800, 0, 0});
    l.level(1).buy({1, 0, 0});  // still on its way
    l.frame();
    l.at(1).switch_off();
    l.level(1).buy({100, 0, 0});
    l.level(2).buy({50, 0, 0});
    l.run(1);
    CHECK_EQ(l.level(1).till.meat, 699);
    CHECK_EQ(l.host().level.till.meat, 749);
    CHECK_EQ(l.level(2).till.meat, 749);
    l.at(1).switch_on();
    l.run(0.5);
    check_all(l, {749, 0, 0}, "after it is on again");
    // Off and on in one moment, with something on its way.
    l.level(1).buy({9, 0, 0});
    l.frame();
    l.at(1).switch_off();
    l.at(1).switch_on();
    l.frame();
    l.level(1).buy({40, 0, 0});
    l.still_as_the_host("after a moment without");
    check_all(l, {700, 0, 0}, "after a moment without");
}

TEST(World_Stock_SwitchedOffAtTheHost_EverybodyHasHisOwn) {
    Shop l(2, {800, 0, 0});
    l.host().switch_off();
    l.run(0.5);
    l.level(1).buy({100, 0, 0});
    l.level(2).recycle({200, 0, 0});
    l.host().level.buy({400, 0, 0});
    l.run(1);
    CHECK_EQ(l.level(1).till.meat, 700);
    CHECK_EQ(l.level(2).till.meat, 1000);
    CHECK_EQ(l.host().level.till.meat, 400);
    l.host().switch_on();
    l.run(0.5);
    check_all(l, {400, 0, 0}, "after it is on again");
    l.level(1).buy({100, 0, 0});
    l.still_as_the_host("and it goes on");
    check_all(l, {300, 0, 0}, "and it goes on");
}

/// The game's side of one of them has failed too often, and this part of the feature is off until the next scene.
TEST(World_Stock_GivenUpAtOneOfThem_TheOthersGoOnWithTheirs) {
    for (const int who : {0, 1}) {
        Shop l(3, {800, 0, 0});
        l.level(who).machines = false;
        l.level(who).buy({100, 0, 0});
        l.level(2).buy({50, 0, 0});
        l.level(3).recycle({0, 7, 0});
        l.run(1);
        for (int i = 0; i < 4; i++) {
            const Units should = i == who ? Units{700, 0, 0} : Units{750, 7, 0};
            CHECK_MSG(l.level(i).till == should, "given up at %d: machine %d has %s, not %s", who, i, text(l.level(i).till).c_str(), text(should).c_str());
        }
    }
}

TEST(World_Stock_InTheHubEverybodyHasHisOwn) {
    Warnings warnings;
    Party p(3);
    p.host().hub = true;
    p.host().go_to(3);
    p.join(1).hub = true;
    REQUIRE(p.everybody_plays());
    p.host().level.recycle({500, 0, 0});
    p.at(1).level.recycle({70, 0, 0});
    p.run(1);
    CHECK_EQ(p.host().level.till.meat, 500);
    CHECK_EQ(p.at(1).level.till.meat, 70);
    CHECK_EQ(p.host().level.stocks_set + p.at(1).level.stocks_set, 0);
    CHECK(p.host().world.stocks().vending() == nullptr);
}

TEST(World_Stock_NoVendingMachine_NothingToShare) {
    Warnings warnings;
    Party p(3);
    p.host().level.machines = false;
    p.host().go_to(3);
    p.join(1);
    REQUIRE(p.everybody_plays());
    p.at(1).level.recycle({70, 0, 0});
    p.run(1);
    CHECK_EQ(p.at(1).level.till.meat, 70);
    REQUIRE(p.calm());
}

TEST(World_Terminal_ItsMetalIsThereOnce) {
    Played l(2);
    const std::vector<int> all = l.host().level.all(Class::AmmoTerminal);
    REQUIRE(all.size() >= 3);
    const int a = all[0], b = all[1];
    const auto left = [&](int machine, int terminal) { return l.at(machine).level.things[size_t(terminal)].metal; };
    // Two at the same one, one at another, each with his lever down.
    for (int i = 0; i < 8; i++) {
        l.at(1).level.load_round(a);
        l.at(2).level.load_round(a);
        l.host().level.load_round(b);
        l.run(0.25);
    }
    l.still_as_the_host("after eight rounds for each");
    for (int m : {0, 1, 2}) {
        CHECK_EQ(left(m, a), 30 - 16);
        CHECK_EQ(left(m, b), 30 - 8);
        CHECK_EQ(left(m, all[2]), 30);
    }
    // The last of it: whoever sees that it is empty stops.
    int rounds = 0;
    for (int i = 0; i < 20; i++) {
        for (int m : {0, 1, 2}) rounds += l.at(m).level.load_round(a);
        l.run(0.25);
    }
    l.still_as_the_host("after it is empty");
    CHECK_IN_RANGE(rounds, 14, 16);
    CHECK_EQ(left(0, a), 0);
    CHECK(everywhere(l, {}));  // it has nothing to do with the vending machines
    l.join(3);
    REQUIRE(l.everybody_plays());
    l.still_as_the_host("for who comes later");
    CHECK_EQ(left(3, a), 0);
    CHECK_EQ(left(3, b), 22);
    // Off and on again at the host: what is gone is gone.
    l.host().switch_off();
    l.run(0.5);
    l.host().switch_on();
    l.run(0.5);
    l.still_as_the_host("after it is on again");
    CHECK_EQ(left(3, a), 0);
}

/// A level has ten of them and more, and my player stands before one of them at most.
TEST(World_Terminal_IsLeftAloneWhereNobodyStands) {
    Played l(1);
    const std::vector<int> all = l.host().level.all(Class::AmmoTerminal);
    l.each([](Machine& m) { m.level.head_at = {0, 0, 900}; });
    l.run(0.5);
    l.each([](Machine& m) { m.level.stocks_asked = 0; });
    constexpr int kFrames = 160;
    for (int i = 0; i < kFrames; i++) l.frame();
    l.each([&](Machine& m) {
        const int asked = m.level.stocks_asked - 2 * kFrames;  // that was about the vending machines
        CHECK_MSG(asked <= int(all.size()) * kFrames / 8, "machine %d has looked %d times in %d frames at %d terminals where nobody stands", int(m.id), asked, kFrames, int(all.size()));
    });
    // Whoever stands before one says it in the same frame, and the other hears of it at once, wherever he is.
    for (int i = 0; i < 24; i++) {
        const int a = i % 2, before = l.at(a).level.things[size_t(all[0])].metal;
        l.at(1 - a).level.head_at = {0, 0, 900};
        REQUIRE(l.at(a).level.load_round(all[0]));
        CHECK_MSG(l.until([&] { return l.at(1 - a).level.things[size_t(all[0])].metal == before - 1; }, 0.08), "round %d: he has not heard of it yet", i);
        l.run(0.2 + i * Party::kFrame);
    }
    l.still_as_the_host("after 24 rounds");
}

// ---- everybody at once

namespace {

struct Totals {
    int acts = 0, short_of = 0, joins = 0, leaves = 0, returns = 0, repairs = 0, emptied = 0, outages = 0, levels = 0, off = 0, quiet = 0, exact = 0, rounds = 0;
};

/// Up to four players who buy and recycle whatever they like over a bad line, while people come and go, are thrown out and come back. The
/// test keeps books of its own: what each of them has done, and what the host has been told, in which order.
class Evening : Warnings {
public:
    Evening(u32 seed, Totals& totals) : random_(seed), totals_(totals), party_(seed, {.latency = real(0.003, 0.15), .jitter = real(0, 0.05), .loss = chance(0.4) ? 0 : real(0, 0.12)}) {}

    void run() {
        go_on();
        for (int i = 1 + pick(3); i > 0; i--) join(i);
        const int before = testing::failures();
        for (int period = 0; period < 6 && testing::failures() == before; period++) {
            // Sometimes there is hardly anything, sometimes hardly any room.
            generous_ = chance(0.5) ? 0.35 : 0.6;
            for (int n = int(real(3, 10) / Party::kFrame); n > 0; n--) frame(true);
            frame(false);
            for (int i = 1; i < rep::kMaxPeers; i++)
                if (lost_[size_t(i)]) comes_back(i);
            party_.each([](Machine& m) {
                if (m.asleep) m.switch_on();
            });
            CHECK_MSG(party_.calm(60), "period %d: something is under way for ever", period);
            party_.compare(testing::format("period %d", period).c_str());
            check_the_books(period);
            totals_.quiet++;
        }
    }

private:
    struct Deed {
        rep::WorldId world;
        Units by;
    };

    int pick(int n) { return int(random_() % u32(n)); }
    double real(double lo, double hi) { return lo + (hi - lo) * std::uniform_real_distribution<double>(0, 1)(random_); }
    bool chance(double p) { return real(0, 1) < p; }

    void go_on() {
        Machine& h = party_.host();
        h.go_to(random_(), 6);
        h.on_event = [this](rep::EventKind kind, Bytes bytes, PeerId from) {
            if (StockUse use; kind == coop::game::kStockUse && read(bytes, use) && !use.key) {
                heard_[from].push_back({party_.host().registry->world(), use.by});
                sum_ = kept(sum_ + use.by);
            }
        };
        sum_ = {};
        exact_ = true;
        party_.each([&](Machine& m) { exact_ &= !m.asleep; });
        for (auto& list : heard_) list.clear();
    }
    void join(int i) {
        party_.join(i).travel_time = real(0.05, 1);
        done_[size_t(i)].clear();
        heard_[size_t(i)].clear();
        totals_.joins++;
    }
    /// What was on its way is lost. What the host has heard before is what he has done, in its order.
    void throw_out(int i) {
        party_.throw_out(i);
        lost_[size_t(i)] = true;
        const std::vector<Units> done = in_this_level(done_[size_t(i)]), heard = in_this_level(heard_[size_t(i)]);
        if (exact_) CHECK_MSG(heard.size() <= done.size() && std::equal(heard.begin(), heard.end(), done.begin()), "the host has heard of %d things from player %d, who has done %d", int(heard.size()), i, int(done.size()));
    }
    void comes_back(int i) {
        std::vector<int> free{i};
        for (int k = 1; k < rep::kMaxPeers; k++)
            if (!party_.has(k)) free.push_back(k);
        const int place = free[size_t(pick(int(free.size())))];
        party_.comes_back(i, place);
        lost_[size_t(i)] = false;
        done_[size_t(place)].clear();
        heard_[size_t(place)].clear();
        totals_.returns++;
    }

    void frame(bool busy) {
        party_.each([&](Machine& m) { m.on_late = busy && m.playing() ? std::function<void()>([this, &m] { play(m); }) : std::function<void()>(); });
        party_.frame();
        if (!busy) return;
        const int i = 1 + pick(3);
        if (lost_[size_t(i)]) {
            if (chance(0.005)) comes_back(i);
            return;
        }
        if (chance(0.002) && party_.has(i)) party_.net.outage(PeerId(i), chance(0.7) ? real(0.1, 1.5) : real(3.5, 6)), totals_.outages++;
        if (chance(0.0015)) {
            if (!party_.has(i)) join(i);
            else if (chance(0.5) || !party_.at(i).playing() || party_.at(i).asleep) party_.leave(i), totals_.leaves++;
            else throw_out(i);
            return;
        }
        if (chance(0.002) && party_.has(i) && party_.at(i).playing()) party_.at(i).damage(), totals_.repairs++;
        if (chance(0.001) && party_.has(i) && party_.at(i).playing()) party_.at(i).level.forget_the_level(), totals_.emptied++;
        if (chance(0.0004)) go_on(), totals_.levels++;
        if (Machine* m = party_.has(i % 4) ? &party_.at(i % 4) : nullptr; m && chance(0.0008)) {
            if (m->asleep) m->switch_on();
            else if (m->playing()) m->switch_off(), totals_.off++;
            exact_ = false;  // what he does meanwhile is his own; the others are still in step
        }
        if (chance(0.0004)) {
            Machine& h = party_.host();
            exact_ = false;
            if (h.asleep) h.switch_on();
            else if (h.playing()) h.switch_off(), totals_.off++;
        }
    }

    void play(Machine& m) {
        if (!m.playing()) return;  // the host has gone on in this very frame
        MadeUp& level = m.level;
        if (chance(0.02)) {
            const std::vector<int> all = level.all(Class::AmmoTerminal);
            totals_.rounds += level.load_round(all[size_t(pick(int(all.size())))]);
        }
        if (!chance(0.05)) return;
        const Units before = level.till;
        const auto some = [&](int most) { return chance(0.4) ? 0 : pick(most); };
        const Units u{some(400), some(400), some(400)};
        if (chance(generous_)) level.recycle(u);
        else level.buy(u);
        const Units by = level.till - before;
        if (by == Units{}) return void(totals_.short_of++);
        totals_.acts++;
        if (m.host()) sum_ = kept(sum_ + by);
        else if (!m.asleep && !lost_[m.id]) done_[m.id].push_back({m.registry->world(), by});
    }

    std::vector<Units> in_this_level(const std::vector<Deed>& deeds) {
        std::vector<Units> all;
        for (const Deed& d : deeds)
            if (d.world == party_.host().registry->world()) all.push_back(d.by);
        return all;
    }
    void check_the_books(int period) {
        if (!exact_) return;
        totals_.exact++;
        const Machine& h = party_.host();
        CHECK_MSG(h.level.till == sum_, "period %d: the host has %s, but was told %s", period, text(h.level.till).c_str(), text(sum_).c_str());
        // Each act of those who are here has come once, in its order.
        for (int i = 1; i < rep::kMaxPeers; i++) {
            if (!party_.has(i)) continue;
            const std::vector<Units> done = in_this_level(done_[size_t(i)]), heard = in_this_level(heard_[size_t(i)]);
            CHECK_MSG(done == heard, "period %d: player %d has done %d things, and the host has heard of %d", period, i, int(done.size()), int(heard.size()));
        }
    }

    std::mt19937 random_;
    Totals& totals_;
    Party party_;
    double generous_ = 0.5;
    bool exact_ = true;
    Units sum_;
    std::array<std::vector<Deed>, size_t(rep::kMaxPeers)> done_, heard_;
    std::array<bool, size_t(rep::kMaxPeers)> lost_{};  // thrown out, and not back yet
};

}  // namespace

TEST(World_Stock_Model_EverybodyAtOnce) {
    const int seeds = std::atoi(testing::option("seeds", kSlowBuild ? "15" : "80")), first = std::atoi(testing::option("first", "1"));
    Totals t;
    for (int s = first; s < first + seeds; s++) {
        const int before = testing::failures();
        Evening(u32(s), t).run();
        if (testing::failures() != before) {
            std::printf("    seed %d\n", s);
            break;
        }
    }
    std::printf("    %d seeds: %d times bought or recycled, %d times nothing came of it, %d rounds, %d joins, %d leaves, %d thrown out and back, %d repairs, %d times emptied by the game,\n", seeds, t.acts,
                t.short_of, t.rounds, t.joins, t.leaves, t.returns, t.repairs, t.emptied);
    std::printf("    %d outages, %d levels, %d times switched off,\n", t.outages, t.levels, t.off);
    std::printf("    %d quiet moments with everything equal, in %d of them the books are exact\n", t.quiet, t.exact);
    if (seeds >= 80) CHECK(t.acts > 10000 && t.leaves > 30 && t.returns > 30 && t.repairs > 50 && t.outages > 50 && t.levels > 10 && t.off > 20 && t.exact > 150);
}
