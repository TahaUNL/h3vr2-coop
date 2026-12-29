// The goods of a store that sells to everybody: seen, taken, handed over, carried out, paid for, given back; and who has them when somebody goes, or all of it is
// over. Store 1 and 2 are the host's, store 3 each guest's own.
#include <algorithm>
#include <source_location>

#include "game/schema.hpp"
#include "party.hpp"
#include "testing.hpp"

namespace coop::items {

namespace {

constexpr double kWays[] = {0.0025, 0.02, 0.06, 0.12};

struct Shop : Party {
    explicit Shop(int players = 3, Rules r = {}, u8 shut_for_the_last = 0) : Party(with(r, players)) {
        at(players - 1).shut = shut_for_the_last;
        REQUIRE_MSG(until(20, [&] { return everybody_in(); }), "not everybody has come into the hub");
        for (int p = 1; p < players; p++) world(p).release(0);
        order("in the beginning");
        CHECK_EQ(for_sale().size(), size_t(rules.goods));
        for (auto& [id, o] : world(0).objects())
            if (o->def == kGoods) goods.push_back(o->soul);
    }
    static Rules with(Rules r, int players) {
        r.players = players;
        r.hub = true;
        r.loose = r.keyed = r.enemies = 0;
        if (!r.goods) r.goods = 4;
        if (r.way.latency == rep::Way{}.latency) r.way = {.latency = 0.04};
        return r;
    }
    void step(double seconds) { run(seconds); }
    void order(const char* when) {
        run(3.5);
        check_quiet();
        REQUIRE_MSG(ok(), "%s:%s", when, report().c_str());
    }
    World& world(int i) { return *at(i).world; }
    const rep::Entity* told(int machine, Soul s) {
        for (auto& [e, soul] : soul_of)
            if (const rep::Entity* one = soul == s ? at(machine).registry->find(e) : nullptr) return one;
        return nullptr;
    }
    Place place(Soul s, int machine = 0) {
        Place p;
        if (const rep::Entity* e = told(machine, s)) read(e->state(game::item_state::kPlace), p);
        return p;
    }
    bool holds(int machine, Soul s) {
        for (int h = 0; h < 2; h++)
            for (Thing t : world(machine).in_hand(h))
                if (world(machine).find(t)->soul == s) return true;
        return false;
    }
    bool grab(int machine, Soul s, int hand = 0) { return world(machine).grab(hand, thing(machine, s)); }
    bool reach(int machine, Soul s, int hand = 0) { return world(machine).grab_handle(hand, entity(s)); }
    bool sees(int machine, Soul s) { return world(machine).pictures(s) == 1; }
    bool for_sale_at_the_host(Soul s) {
        const std::vector<Soul> all = for_sale();
        return std::count(all.begin(), all.end(), s) == 1;
    }
    /// He stands outside of the store, and so does what he holds.
    void walks_out(int machine, bool out = true) {
        for (auto& m : machines)
            if (m) m->world->body = [this, machine, out](PeerId p) { return p == machine && out ? Pose{{4, 0, 0}, {}} : body(p, now); };
    }
    std::vector<Soul> goods;
};

/// `machine` holds it, and everybody has heard so.
void takes(Shop& g, int machine, Soul s) {
    REQUIRE(g.grab(machine, s) || g.reach(machine, s));
    REQUIRE_MSG(g.until(3, [&] { return g.holds(machine, s) && g.place(s).who == machine && g.place(s).hands; }), "player %d does not get it", machine);
}

}  // namespace

TEST(Store_TheSameBoxesForEverybody) {
    Shop g(3, {.goods = 6});
    g.join(3);
    REQUIRE(g.until(10, [&] { return g.everybody_in(); }));
    g.order("a third guest has come");
    for (int i = 0; i < 4; i++) {
        int boxes = 0, own = 0;
        for (auto& [id, o] : g.world(i).objects()) boxes += o->def == kGoods && o->store < 3, own += o->store == 3;
        CHECK_EQ(boxes, 6);
        CHECK_EQ(own, i ? 2 : 0);  // of those nobody else hears
    }
    for (Soul s : g.goods) CHECK(g.place(s).unpaid == g.world(0).find_soul(s)->store && g.place(s).kind == Place::Kind::Free);
}

TEST(Store_AGuestsOwnGoodsAreNobodysBusiness) {
    Shop g(3);
    Soul own = 0;
    for (auto& [id, o] : g.world(1).objects())
        if (o->store == 3) own = o->soul;
    REQUIRE(g.grab(1, own));
    g.order("she has a box of her own store in her hand");
    CHECK(g.told(1, own) == nullptr && g.holds(1, own));
    // As soon as she has paid it is a thing like any other.
    REQUIRE(g.pay(1, g.thing(1, own)));
    g.order("she has paid");
    CHECK(g.told(0, own) != nullptr && g.sees(0, own) && g.sees(2, own));
}

TEST(Store_TakenHandedOverAndThrown) {
    for (const double way : kWays) {
        Shop g(3, {.way = {.latency = way}});
        const Soul box = g.goods[0];
        takes(g, 1, box);
        g.order("anna has it");
        CHECK(g.world(2).ghost_shown(g.entity(box)) && g.place(box).unpaid == 1);
        takes(g, 2, box);
        CHECK(!g.holds(1, box));
        g.order("ben has taken it out of her hand");
        takes(g, 0, box);
        g.order("the host has it");
        g.world(0).release(0, true);
        g.order("he has thrown it");
        CHECK(g.place(box).kind == Place::Kind::Free && g.place(box).unpaid == 1);
        // Pushed on the shelf it gives way: it is nobody's own.
        REQUIRE(g.at(1).core->wake(g.thing(1, box)));
        g.world(1).push(g.thing(1, box), {0.5f, 0, 0});
        g.order("anna has pushed it");
        CHECK_EQ(int(g.told(0, box)->owner), 1);
        CHECK_EQ(g.for_sale().size(), size_t(4));
        // It goes nowhere where nobody could see it.
        takes(g, 1, box);
        CHECK(!g.world(1).store(0, 2) && !g.world(1).put_in_stash(0));
    }
}

TEST(Store_CarriedOutItIsBackOnItsShelf) {
    for (int who = 0; who < 3; who++) {
        Shop g(3);
        const Soul box = g.goods[1];
        // She has carried it about before: his object of it was made where she had it.
        takes(g, who ? who % 2 + 1 : 1, box);
        g.world(who ? who % 2 + 1 : 1).release(0);
        g.order("it lies somewhere else");
        const Vec3 home = g.world(0).find_soul(box)->home.p;
        takes(g, who, box);
        g.walks_out(who);
        REQUIRE(g.until(2, [&] { return !g.holds(who, box); }));
        g.walks_out(who, false);
        g.order("it is home");
        for (int i = 0; i < 3; i++) {
            const Object* o = g.world(i).find_soul(box);
            CHECK_MSG(o && distance(o->pose.p, home) < 0.02f, "for player %d it is not on its shelf", i);
            CHECK_EQ(g.world(i).complaints, i == who ? 1 : 0);
        }
        CHECK_EQ(int(g.place(box).unpaid), 2);
    }
}

TEST(Store_PaidForInTheHandAndOnTheShelf) {
    for (const double way : kWays)
        for (const bool on_the_shelf : {false, true})
            for (int who = 0; who < 3; who++) {
                Shop g(3, {.way = {.latency = way}});
                const Soul box = g.goods[2];
                if (!on_the_shelf) takes(g, who, box);
                int tries = 0;
                bool paid = false;
                for (const double end = g.now + 1.5; g.now < end;) {
                    if (!paid) tries++, paid = g.pay(who, g.thing(who, box));
                    g.tick();
                    // That it is his and that it says so come in one word.
                    for (int i = 0; i < 3; i++) {
                        const rep::Entity* e = g.told(i, box);
                        REQUIRE(e != nullptr);
                        Content c;
                        REQUIRE(read(e->state(game::item_state::kContent), e->id, c));
                        CHECK_MSG(World::paid_in(c.payload) == (g.place(box, i).unpaid == 0), "player %d hears it by halves, %.0f ms", i, way * 1e3);
                    }
                }
                CHECK(paid);
                // On the shelf he has to ask first, and his hand is hardly ever faster than the answer.
                const int there_and_back = who ? int(2 * way * 72) : 0;
                CHECK_MSG(tries >= 1 + (on_the_shelf ? there_and_back : 0) && tries < there_and_back + 8, "%d frames for a way of %.0f ms, player %d, shelf %d", tries, way * 1e3, who, on_the_shelf);
                g.order("it is paid for");
                CHECK(g.place(box).unpaid == 0 && !g.for_sale_at_the_host(box) && g.for_sale().size() == 3);
                CHECK_EQ(g.holds(who, box), !on_the_shelf);
                // From now on it is an ordinary thing of his.
                if (on_the_shelf) takes(g, who, box);
                REQUIRE(g.world(who).store(0, 2));
                g.order("he has put it into his holster");
                CHECK(g.place(box).kind == Place::Kind::Slot);
            }
}

TEST(Store_TwoTakeOneAndTwoPayForOne) {
    for (const double way : kWays)
        for (int offset = 0; offset < 12; offset++) {
            Shop g(3, {.way = {.latency = way}});
            const Soul taken = g.goods[0], bought = g.goods[1];
            REQUIRE(g.grab(1, taken));
            for (int i = 0; i < offset; i++) g.tick();
            g.grab(2, taken);
            g.order("both have gripped it");
            CHECK(g.holds(1, taken) != g.holds(2, taken));
            bool paid[3] = {};
            for (int i = 0; i < 100; i++) {
                for (int who = 0; who < 3; who++)
                    if (i >= who * offset && !paid[who]) paid[who] = g.pay(who, g.thing(who, bought));
                g.tick();
            }
            CHECK_EQ(paid[0] + paid[1] + paid[2], 1);
            g.order("all three have scanned it");
            CHECK(!g.for_sale_at_the_host(bought));
        }
}

TEST(Store_WhoGoesLeavesItAndTakesWhatHeHasPaidFor) {
    for (const bool says_goodbye : {true, false})
        for (int wait = 0; wait < 8; wait++) {
            Shop g(3, {.seed = u64(wait + 1)});
            const Soul unpaid = g.goods[0], paid = g.goods[1];
            takes(g, 1, unpaid);
            REQUIRE(g.world(1).grab(1, g.thing(1, paid)));
            REQUIRE(g.until(2, [&] { return g.pay(1, g.thing(1, paid)); }));
            for (int i = 0; i < wait; i++) g.tick();
            if (says_goodbye) {
                REQUIRE(g.until(3, [&] { return g.at(1).say_goodbye(); }));
                CHECK(!g.holds(1, unpaid) && g.holds(1, paid));
                g.at(1).leave();
            } else {
                g.at(1).vanish();
            }
            CHECK(g.world(1).find_soul(unpaid) == nullptr);
            CHECK(g.world(1).find_soul(paid) != nullptr);
            g.order("anna has gone");
            CHECK(g.for_sale_at_the_host(unpaid) && g.sees(2, unpaid) && g.sees(0, unpaid));
            // Whoever has just paid and is gone without a word has it, and it can stand on its shelf as well.
            if (says_goodbye || wait > 5) CHECK(!g.for_sale_at_the_host(paid));
        }
}

TEST(Store_ItEndsAroundThePayment) {
    // The host ends the session, goes on, keeps his goods for himself from now on or switches the items off, a few frames before or after somebody pays. Who has paid has
    // it, the host has what nobody has paid for, and nobody has anything else.
    enum End { Closes, GoesOn, TakesThemBack, ItemsOff, kEnds };
    for (int end = 0; end < kEnds; end++)
        for (const double way : {0.0025, 0.06})
            for (int offset = -14; offset < 14; offset++) {
                Shop g(3, {.seed = u64(offset + 20), .way = {.latency = way}});
                const Soul box = g.goods[0], held = g.goods[1];
                takes(g, 1, box);
                takes(g, 2, held);
                // He plays on and tells of a box that she has paid for before she has heard of it: twice, and never lost.
                if (end == TakesThemBack) g.ledger.torn.insert(box);
                bool paid = false;
                for (int i = -14; i < 14; i++) {
                    if (i == offset) {
                        if (end == Closes) g.close_the_game();
                        if (end == GoesOn) g.change_scene();
                        if (end == TakesThemBack) g.common = 0;
                        if (end == ItemsOff) g.at(0).switch_off();
                    }
                    if (i >= 0 && !paid && g.at(1).free_to_act() && g.world(1).find_soul(box)) paid = g.pay(1, g.thing(1, box));
                    g.tick();
                }
                const std::string when = testing::format("end %d, %d frames, %.0f ms", end, offset, way * 1e3);
                if (offset > 0) CHECK_MSG(paid, "%s: she could not pay", when.c_str());
                if (end == GoesOn) {
                    // The old goods have stayed in the old hub, and what she has paid for is with her.
                    REQUIRE(g.until(20, [&] { return g.everybody_in(); }));
                    g.run(2);
                    CHECK_MSG(paid == (g.world(1).find_soul(box) != nullptr), "%s: paid %d, and she has it %d", when.c_str(), paid, g.world(1).find_soul(box) != nullptr);
                    CHECK_MSG(!g.world(1).find_soul(held) && !g.world(2).find_soul(held) && !g.world(0).find_soul(held), "%s: the other one has come along", when.c_str());
                    CHECK_EQ(g.for_sale().size(), size_t(4));
                    CHECK_MSG(g.ok(), "%s: %s", when.c_str(), g.report().c_str());
                    continue;
                }
                g.run(3);
                const Object* hers = g.world(1).find_soul(box);
                CHECK_MSG(paid == (hers && hers->paid && g.world(1).live(*hers)), "%s: paid %d, and she has %s", when.c_str(), paid, hers ? g.world(1).describe(hers->id).c_str() : "nothing");
                CHECK_MSG(g.for_sale_at_the_host(held), "%s: the host has not got back what ben had", when.c_str());
                CHECK_MSG(!g.world(2).find_soul(held) && !g.holds(2, held), "%s: ben has it still", when.c_str());
                if (!paid) CHECK_MSG(g.for_sale_at_the_host(box), "%s: nobody has it", when.c_str());
                if (paid && offset > 12) CHECK_MSG(!g.for_sale_at_the_host(box) || way > 0.05, "%s: it is there twice", when.c_str());
                CHECK_MSG(g.for_sale().size() == size_t(4 - !g.for_sale_at_the_host(box)), "%s: %d are for sale", when.c_str(), int(g.for_sale().size()));
                CHECK_MSG(g.ok(), "%s: %s", when.c_str(), g.report().c_str());
                if (end == TakesThemBack && g.host().playing()) {
                    // What she has bought is told anew.
                    if (paid) CHECK_MSG(g.told(0, box) && g.place(box).unpaid == 0, "%s: nobody knows of what she has bought", when.c_str());
                    for (Soul s : g.goods)
                        if (s != box) CHECK_MSG(!g.told(0, s), "%s: goods of the host's own store are told to others", when.c_str());
                }
            }
}

TEST(Store_WhatAGuestCannotHaveIsTheHostsAgain) {
    for (const bool vanishes : {true, false}) {
        Shop g(3);
        const Soul box = g.goods[0];
        g.quiet_log = true;
        takes(g, 1, box);
        if (vanishes) {
            // Its object is gone: a script of the game, a pit.
            const Thing t = g.thing(1, box);
            g.world(1).destroy(t);
        } else {
            // Nothing can be made here any more, and what stood there is no more what it was.
            g.world(1).mischief.build_fails = 1;
            g.world(1).destroy(g.thing(1, box));
        }
        REQUIRE(g.until(3, [&] { return g.told(0, box) && g.told(0, box)->owner == 0; }));
        g.world(1).mischief.build_fails = 0;
        g.run(12);
        g.order("it is on sale again");
        CHECK(g.for_sale_at_the_host(box) && g.sees(1, box) && g.sees(2, box));
    }
    // It has been given to him, and he cannot make it: it is not made from its definition either, for that would be an empty box that is paid for.
    Shop g(3);
    const Soul box = g.goods[0];
    takes(g, 1, box);
    g.quiet_log = true;
    g.world(2).mischief.build_fails = 1;
    if (const Thing t = g.thing(2, box)) g.world(2).destroy(t);
    g.run(1);
    if (g.reach(2, box)) g.run(6);
    CHECK(!g.world(2).find_soul(box) || !g.world(2).find_soul(box)->plain);
    g.world(2).mischief.build_fails = 0;
    g.world(1).release(0);
    g.world(2).release(0);
    g.run(20);
    g.order("it could not be made at ben's");
    CHECK(g.for_sale_at_the_host(box));
}

TEST(Store_OfAMerchantWhomHeHasNotFound) {
    // Store 1 is shut for ben. Whatever the others do with a box of it, nothing of it is there for him.
    Shop g(3, {.goods = 4}, 1);
    const Soul box = g.goods[0], other = g.goods[1];
    REQUIRE(g.world(0).find_soul(box)->store == 1 && g.world(0).find_soul(other)->store == 2);
    const EntityId id = g.entity(box);
    const auto nothing = [&](const char* when) {
        g.order(when);
        CHECK_MSG(g.world(2).find_soul(box) == nullptr && !g.world(2).ghost_shown(id) && !g.world(2).has_handle(id), "%s: ben finds it", when);
        CHECK(g.at(2).core->unseen(id) && !g.at(1).core->unseen(id) && !g.at(0).core->unseen(id));
    };
    nothing("on its shelf");
    CHECK(g.sees(2, other) && !g.at(2).core->unseen(g.entity(other)));
    takes(g, 1, box);
    nothing("in anna's hand");
    // Her hand is where it is: that is told relative to the box.
    Pose here, there;
    REQUIRE(g.at(1).core->pose_of(id, here) && g.at(2).core->pose_of(id, there));
    CHECK(distance(here.p, there.p) < 0.1f);
    CHECK(!g.reach(2, box));
    g.world(1).release(0, true);
    nothing("thrown on the floor");
    takes(g, 0, box);
    nothing("in the host's hand");
    // He owns it all the same: it goes back at once and is not made for him.
    REQUIRE(g.host().registry->give({&id, 1}, 2, Bytes()));
    REQUIRE(g.until(2, [&] { return g.told(0, box)->owner == 2; }));
    REQUIRE(g.until(2, [&] { return g.told(0, box)->owner == 0; }));
    CHECK_EQ(g.world(2).find_soul(box) != nullptr, false);
    nothing("given to him by force");
    // As soon as it is paid for he sees it like everybody.
    takes(g, 1, box);
    REQUIRE(g.pay(1, g.thing(1, box)));
    g.order("anna has paid");
    CHECK(g.sees(2, box) && g.world(2).has_handle(id) && !g.at(2).core->unseen(id));
    takes(g, 2, box);
    g.order("ben has it");
}

/// With the scanner in her hand she pays for what stands on a shelf, and leaves it there. Ben sees neither the shelf nor the merchant: for him it would hang in the air. He sees it as soon as it is not where
/// it was any more, in a hand or because something has pushed it down.
TEST(Store_PaidForOnAShelfThatHeDoesNotSee) {
    for (const bool taken : {true, false}) {
        Shop g(3, {.goods = 4}, 1);
        const Soul box = g.goods[0];
        REQUIRE(g.world(0).find_soul(box)->store == 1);
        const Vec3 shelf = g.world(0).find_soul(box)->pose.p;
        g.world(2).shut_at = [&](const Vec3& p) { return distance(p, shelf) < 1; };
        const EntityId id = g.entity(box);
        REQUIRE(g.until(2, [&] { return g.pay(1, g.thing(1, box)); }));
        for (int i = 0; i < 200; i++) {
            g.tick();
            CHECK(!g.sees(2, box) && !g.world(2).ghost_shown(id) && !g.world(2).has_handle(id));
        }
        CHECK(g.at(2).core->unseen(id) && !g.at(0).core->unseen(id) && g.sees(0, box));
        if (taken) takes(g, 1, box);
        else g.world(1).push(g.thing(1, box), {1, 0, 0});
        REQUIRE_MSG(g.until(1, [&] { return g.sees(2, box); }), "taken %d: ben does not see it", taken);
        CHECK(!g.at(2).core->unseen(id));
        // It is an ordinary thing now, also where the shelf is.
        if (taken) g.world(1).release(0);
        g.order("it lies there");
        CHECK(g.sees(2, box));
        takes(g, 2, box);
    }
    // Somebody who comes later finds it as it is, and so does he who hears of a box only now that it is paid for: out of a store that is hers alone.
    Shop g(3, {.goods = 4}, 1);
    const Soul box = g.goods[0];
    const Vec3 shelf = g.world(0).find_soul(box)->pose.p;
    REQUIRE(g.until(2, [&] { return g.pay(1, g.thing(1, box)); }));
    g.run(1);
    g.at(2).vanish();
    g.run(1);
    g.at(2).come_back();
    g.world(2).shut_at = [&](const Vec3& p) { return distance(p, shelf) < 1; };
    REQUIRE(g.until(20, [&] { return g.everybody_in(); }));
    g.run(1);
    CHECK(!g.sees(2, box) && g.at(2).core->unseen(g.entity(box)));
    takes(g, 1, box);
    REQUIRE(g.until(1, [&] { return g.sees(2, box); }));
}

TEST(Store_OpensAndShutsWhileTheyPlay) {
    // At a guest: what he had goes back to the host in that moment, and when the store sells again he sees all of it.
    Shop g(3);
    const Soul held = g.goods[0], lies = g.goods[2];
    takes(g, 2, held);
    REQUIRE(g.grab(1, lies));
    g.order("both have one");
    g.world(1).release(0);
    g.at(2).shut = 1;
    g.tick();
    CHECK(!g.holds(2, held));
    g.order("it has shut for ben");
    CHECK(g.told(0, held)->owner == 0 && g.world(2).find_soul(held) == nullptr && g.sees(1, held));
    g.at(2).shut = 0;
    g.order("and is open again");
    CHECK(g.sees(2, held) && g.sees(2, lies));
    // In the moment in which he asks for one.
    for (int wait = 0; wait < 12; wait++) {
        REQUIRE(g.grab(2, held));
        for (int i = 0; i < wait; i++) g.tick();
        g.at(2).shut = 1;
        g.order("shut while he was asking");
        CHECK(!g.holds(2, held) && g.told(0, held)->owner != 2);
        g.world(2).release(0);
        g.at(2).shut = 0;
        g.order("open");
    }
}

TEST(Store_ItemsOffAndOnAgain) {
    for (int who : {0, 1}) {
        Shop g(3);
        const Soul held = g.goods[0], lies = g.goods[1];
        takes(g, 1, held);
        REQUIRE(g.grab(1, lies, 1));
        g.order("anna holds two");
        g.world(1).release(1);
        g.order("and has put one down");
        if (who == 0) g.common = 0;  // the stores notice it as well
        g.at(who).switch_off();
        g.run(1);
        if (who) {
            CHECK(g.told(0, held)->owner == 0 && g.told(0, lies)->owner == 0 && g.for_sale().size() == 4 && g.sees(2, held));
            CHECK(g.world(1).find_soul(held) == nullptr);
        } else {
            for (Soul s : g.goods) CHECK_MSG(g.for_sale_at_the_host(s) && !g.told(1, s) && !g.world(1).find_soul(s), "the host has not got #%u back", s);
        }
        g.at(who).switch_on();
        g.order("on again");
        for (Soul s : g.goods) CHECK_EQ(g.told(1, s) != nullptr, who != 0);
        CHECK_EQ(g.for_sale().size(), size_t(4));
    }
}

TEST(Store_AGuestHasNoneThatTheHostDoesNotKnow) {
    // Something in his game has put out a box of a store that sells the host's goods. If it told of that there would be more for sale than the host has.
    Shop g(2);
    const Thing t = g.world(1).put_on_sale(1, {0, 1, 0}, 100, g.ledger.create("put out by a guest")).id;
    const Soul s = g.world(1).find(t)->soul;
    g.ledger.fate[s] = Ledger::Fate::Open;
    g.order("he has put one out");
    CHECK(g.world(1).find(t) == nullptr && g.told(0, s) == nullptr);
    CHECK_EQ(g.for_sale().size(), size_t(4));
}

TEST(Store_AnOldObjectOfWhatIsNotForSale) {
    // The host has his goods for himself again, and she grips one before her machine has heard of it, or in the frame in which it does.
    for (int wait = -8; wait < 4; wait++) {
        Shop g(2);
        const Soul box = g.goods[0];
        g.common = 2;
        for (int i = -8; i < wait; i++) g.tick();
        g.at(1).shut = wait >= 0;
        const bool gripped = g.world(1).find_soul(box) && g.grab(1, box);
        g.step(0.5);
        CHECK_MSG(!g.holds(1, box), "%d frames: she has it", wait);
        CHECK(!gripped || !g.told(1, box) || g.told(1, box)->owner == 0);
        g.world(1).release(0);
        g.order("it is his");
        CHECK(g.for_sale_at_the_host(box) && !g.world(1).find_soul(box));
    }
}

TEST(Store_WhatThereIsForSale) {
    // The host writes his stock down by this: whatever stands there, told already or not, wherever it is, and nothing that is sold, also while its old object is still there.
    Shop g(3, {.way = {.latency = 0.02}, .goods = 40});
    const auto counts = [&](int machine) {
        std::map<Soul, int> all;
        int without = 0;
        g.at(machine).core->each_for_sale([&](u8 store, Thing t, EntityId e) {
            const Object* o = g.world(machine).find(t);
            if (o) all[o->soul]++;
            without += !o;
            CHECK(o || e != 0);
            CHECK(store == 1 || store == 2 || (store == 3 && machine && !e));
        });
        for (auto& [s, n] : all) CHECK_EQ(n, 1);
        return std::pair{int(all.size()), without};
    };
    CHECK_EQ(counts(0).first, 40);
    CHECK_EQ(counts(1).first, 42);
    const auto version = [&] { return g.host().core->for_sale_version(); };
    const u64 before = version();
    g.run(2);
    CHECK_EQ(version(), before);
    const Soul box = g.goods[7];
    takes(g, 1, box);
    CHECK_EQ(counts(0).first + counts(0).second, 40);
    for (int i = 0; i < 40; i++) {
        if (i == 5) REQUIRE(g.pay(1, g.thing(1, box)));
        g.tick();
        bool says_paid = g.place(box).unpaid == 0, listed = false;
        g.host().core->each_for_sale([&](u8, Thing t, EntityId) { listed |= g.world(0).find(t) && g.world(0).find(t)->soul == box; });
        CHECK_MSG(!says_paid || !listed, "it is sold, and is listed");
        CHECK_EQ(counts(0).first + counts(0).second, says_paid ? 39 : 40);
    }
    CHECK(version() != before);
    // In the frame in which he opens his game nothing has been told yet, and all of it is for sale.
    Party p({.players = 1, .hub = true, .loose = 0, .keyed = 0, .enemies = 0, .goods = 30});
    size_t least = 1000;
    p.until(20, [&] {
        size_t n = 0;
        if (p.host().core->announced() || !p.host().world->objects().empty()) {
            p.host().core->each_for_sale([&](u8, Thing t, EntityId) { n += t != 0; });
            if (n) least = std::min(least, n);
        }
        return p.everybody_in();
    });
    CHECK_EQ(least, size_t(30));
}

/// The counter has to know whether my player has brought a box: so it is said when one becomes his, and whether he has done anything for it.
TEST(Store_HowItHasBecomeMine) {
    struct Came {
        Soul box;
        bool by_itself;
    };
    std::vector<Came> came[3];
    const auto listen = [&](Shop& g) {
        for (int i = 0; i < 3; i++) {
            came[i].clear();
            g.world(i).came = [&g, &came, i](Thing t, bool by_itself) { came[i].push_back({g.world(i).find(t)->soul, by_itself}); };
        }
    };
    const auto once = [&](int machine, Soul box, bool by_itself) {
        const std::vector<Came> all = std::exchange(came[machine], {});
        CHECK_MSG(all.size() == 1 && all[0].box == box && all[0].by_itself == by_itself, "player %d has heard it %d times%s", machine, int(all.size()), all.size() == 1 && all[0].box == box ? ", the other way round" : "");
    };
    {
        Shop g(3);
        listen(g);
        const Soul box = g.goods[0], pushed = g.goods[1], scanned = g.goods[2];
        takes(g, 1, box);
        once(1, box, false);
        g.run(1);
        // Out of her hand into his: also that is his doing.
        takes(g, 2, box);
        once(2, box, false);
        REQUIRE(g.at(1).core->wake(g.thing(1, pushed)));
        once(1, pushed, false);
        REQUIRE(g.until(2, [&] { return g.pay(1, g.thing(1, scanned)); }));
        once(1, scanned, false);
        g.run(1);
        // Ben is gone: the host has done nothing for it. What is paid for and what lies on the shelf nobody asks about.
        CHECK(came[0].empty());
        g.at(2).vanish();
        REQUIRE(g.until(5, [&] { return !came[0].empty(); }));
        once(0, box, true);
        g.run(1);
        CHECK(came[0].empty());
    }
    // It is over while she has one in her hand, and has put another one down: both are his without his doing.
    Shop g(3);
    listen(g);
    takes(g, 1, g.goods[0]);
    REQUIRE(g.at(1).core->wake(g.thing(1, g.goods[1])));
    g.run(1);
    came[0].clear();
    g.close_the_game();
    g.run(0.1);
    CHECK_EQ(came[0].size(), size_t(2));
    for (const Came& one : came[0]) CHECK(one.by_itself && (one.box == g.goods[0] || one.box == g.goods[1]));
}

}  // namespace coop::items
