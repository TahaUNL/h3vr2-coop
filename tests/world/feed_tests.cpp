// The machines of one player and the things of all.
#include <set>

#include "game/world/feed.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::world;

namespace {

/// A chute with things in it, and somebody who decides about claims.
struct Chute final : Recycler::Port {
    std::set<u64> in, ours, in_hands;  // what is in the chute; what is ours; what somebody else holds
    std::vector<std::pair<std::vector<u64>, u32>> asked;
    int runs = 0, refusals = 0, paid = 0;
    bool answers_at_once = false;
    Recycler recycler{*this};

    void foreign(std::vector<u64>& out) override {
        for (u64 i : in)
            if (!ours.contains(i)) out.push_back(i);
    }
    void claim(const std::vector<u64>& items, u32 ticket) override {
        asked.push_back({items, ticket});
        if (answers_at_once) answer();
    }
    void run() override {
        runs++;
        for (u64 i : in) CHECK_MSG(ours.contains(i), "somebody else's thing was eaten");
        paid += int(in.size());
        in.clear();
    }
    void refuse() override { refusals++; }
    void answer() {
        const auto [items, ticket] = asked.back();
        asked.pop_back();
        bool all = true;
        for (u64 i : items) all &= !in_hands.contains(i);
        if (all) ours.insert(items.begin(), items.end());
        recycler.answered(ticket, all);
    }
};

}  // namespace

TEST(World_MachinesTakeOnlyWhatIsMine) {
    CHECK(may_take(Whose::Mine));
    CHECK(may_take(Whose::Private));
    CHECK(!may_take(Whose::Others));
}

TEST(World_Recycler_MyOwnThingsGoAtOnce) {
    Chute c;
    c.in = c.ours = {1, 2, 3};
    c.recycler.pressed(1);
    CHECK_EQ(c.runs, 1);
    CHECK_EQ(c.paid, 3);
    CHECK(!c.recycler.busy());
}

TEST(World_Recycler_ClaimsFirst) {
    Chute c;
    c.in = {1, 2, 3};
    c.ours = {2};
    c.recycler.pressed(1);
    CHECK_EQ(c.runs, 0);
    REQUIRE(c.asked.size() == 1);
    CHECK(c.asked[0].first == std::vector<u64>({1, 3}));
    c.recycler.pressed(1.1);  // nothing happens for it
    CHECK_EQ(c.asked.size(), size_t(1));
    c.answer();
    CHECK_EQ(c.runs, 1);
    CHECK_EQ(c.paid, 3);
}

TEST(World_Recycler_SomebodyTakesAThingOut) {
    Chute c;
    c.in = {1, 2};
    c.recycler.pressed(1);
    c.in_hands = {2};
    c.in = {1};
    c.answer();  // refused as a whole: look again, there is one left
    CHECK_EQ(c.runs, 0);
    REQUIRE(c.asked.size() == 1);
    CHECK(c.asked[0].first == std::vector<u64>({1}));
    c.answer();
    CHECK_EQ(c.runs, 1);
    CHECK_EQ(c.paid, 1);
}

TEST(World_Recycler_SomebodyThrowsAThingInMeanwhile) {
    Chute c;
    c.in = {1};
    c.recycler.pressed(1);
    c.in.insert(9);
    c.answer();
    CHECK_EQ(c.runs, 0);
    c.answer();
    CHECK_EQ(c.runs, 1);
    CHECK_EQ(c.paid, 2);
}

TEST(World_Recycler_GivesUp) {
    Chute c;
    c.in = {1};
    c.in_hands = {1};  // held into the chute by somebody
    c.answers_at_once = true;
    c.recycler.pressed(1);
    CHECK_EQ(c.runs, 0);
    CHECK_EQ(c.refusals, 1);
    CHECK(!c.recycler.busy());
    c.answers_at_once = false;
    c.recycler.pressed(2);
    CHECK(c.recycler.busy());
    c.recycler.update(6.9);
    CHECK(c.recycler.busy());
    c.recycler.update(7.1);
    CHECK_EQ(c.refusals, 2);
    // The answer comes after all: it is too late, and the next press is not confused by it.
    c.in_hands.clear();
    c.answer();
    CHECK_EQ(c.runs, 0);
    c.recycler.pressed(8);
    CHECK_EQ(c.runs, 1);
}

TEST(World_OnlyWhatIsMineWorksHere) {
    CHECK(may_take(Whose::Mine));
    CHECK(may_take(Whose::Private));
    CHECK(!may_take(Whose::Others));
    using W = Whose;
    struct Case {
        std::vector<Whose> touching;
        bool presses;
    };
    const Case cases[] = {
        {{}, true},  // the game itself
        {{W::Mine}, true},
        {{W::Private}, true},
        {{W::Others}, false},
        {{W::Others, W::Others}, false},
        {{W::Others, W::Mine}, true},  // my hand on a button on which a friend's thing lies
        {{W::Private, W::Others}, true},
    };
    for (const Case& c : cases) CHECK_EQ(may_press(c.touching), c.presses);
}
