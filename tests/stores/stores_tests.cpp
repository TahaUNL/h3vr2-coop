// The stores of the hub for two to four players: whose goods stand there, who writes what down, when the own ones come back, and who pays.
#include <algorithm>

#include "base/log.hpp"
#include "game/schema.hpp"
#include "hub.hpp"
#include "testing.hpp"

namespace coop::stores {

namespace {

using Is = Core::Is;

struct Hub {
    Stores all;
    Party party;
    /// `found[i]`: whom player i has found, a letter for each store: y or n.
    explicit Hub(std::vector<std::string> found, items::Rules r = {}, int goods = 3) : all(with(found, goods)), party(rules(r, int(found.size()), &all)) {
        all.party = &party;
        REQUIRE_MSG(until(20, [&] { return party.everybody_in(); }), "not everybody has come into the hub");
        for (int i = 1; i < int(found.size()); i++) world(i).release(0);
        run(1.5);
    }
    static Stores with(const std::vector<std::string>& found, int goods) {
        Stores s;
        s.goods_of_each = goods;
        for (size_t i = 0; i < found.size(); i++)
            for (int n = 1; n <= 3; n++) s.saves[i].flag[n] = found[i][size_t(n - 1)] == 'y' ? 2 : 1;
        return s;
    }
    static items::Rules rules(items::Rules r, int players, Stores* beside) {
        r.players = players;
        r.hub = true;
        r.loose = r.keyed = r.enemies = 0;
        r.beside = beside;
        if (r.way.latency == rep::Way{}.latency) r.way = {.latency = 0.04};
        return r;
    }
    World& world(int i) { return *party.at(i).world; }
    Shelves& at(int i) { return *all.of[i]; }
    Save& save(int i) { return all.saves[i]; }
    void run(double seconds) { party.run(seconds); }
    void tick() { party.tick(); }
    template <class F>
    bool until(double seconds, F&& f) {
        return party.until(seconds, f);
    }
    void fine(const char* when) { REQUIRE_MSG(party.ok(), "%s:%s", when, party.report().c_str()); }
    /// Nothing moves, and all is as it should be.
    void order(const char* when) {
        party.settle(3.5);
        party.check_quiet();
        fine(when);
        for (int i = 0; i < 4; i++) {
            if (!party.machines[i] || !party.at(i).playing()) continue;
            for (int n = 1; n <= at(i).stores; n++) {
                if (at(i).core.is(n) == Is::Common || i == 0) CHECK_MSG(at(i).listed(n) == stands(i, n), "%s: the list of store %d of player %d is not what stands there", when, n, i);
                if (i == 0 && at(0).core.common(n) && !at(0).at[n].dead) CHECK_MSG(saved(0, n) == stands(0, n), "%s: %d boxes of store %d are written down, %d are for sale", when, int(saved(0, n).size()), n, int(stands(0, n).size()));
            }
        }
    }
    /// Unpaid, of this store, whatever stands for them there.
    std::vector<Soul> stands(int i, int n) {
        std::set<Soul> all_of_it;
        for (auto& [t, o] : world(i).objects())
            if (!o->doomed && o->store == n && !o->paid) all_of_it.insert(o->soul);
        return {all_of_it.begin(), all_of_it.end()};
    }
    std::vector<Soul> saved(int i, int n) {
        std::vector<Soul> s;
        for (const Saved& one : save(i).stock[n]) s.push_back(one.soul);
        std::sort(s.begin(), s.end());
        return s;
    }
    /// Where it is while nothing of it is in any scene is no question of the items.
    Soul only_in_a_save() {
        const Soul s = party.ledger.create("written down before");
        party.ledger.fate[s] = items::Ledger::Fate::Open;
        return s;
    }
    bool listed_is(int i, int n) { return at(i).listed(n) == stands(i, n); }
    Thing thing(int i, Soul s) { return party.thing(i, s); }
    bool holds(int i, Soul s) {
        for (int h = 0; h < 2; h++)
            for (Thing t : world(i).in_hand(h))
                if (world(i).find(t)->soul == s) return true;
        return false;
    }
    void takes(int i, Soul s) {
        REQUIRE(world(i).grab(0, thing(i, s)) || world(i).grab_handle(0, party.entity(s)));
        REQUIRE_MSG(until(3, [&] { return holds(i, s); }), "player %d does not get it", i);
        run(0.4);
    }
    /// He holds the code into the beam.
    void brings(int i, Soul s) { at(i).at[store_of(i, s)].counter.near.insert(thing(i, s)); }
    int store_of(int i, Soul s) { return world(i).find_soul(s)->store; }
    int sold(int i) {
        int n = 0;
        for (auto& s : at(i).at) n += s.counter.sold;
        return n;
    }
    int errors(int i) {
        int n = 0;
        for (auto& s : at(i).at) n += s.counter.errors;
        return n;
    }
};

struct Untouched {
    Save was;
    explicit Untouched(const Save& s) : was(s) {}
    void check(const Save& is, const char* when) const {
        CHECK_MSG(was.stock == is.stock && was.file == is.file && was.writes == is.writes, "%s: his save of the stores has changed", when);
        CHECK_MSG(std::equal(std::begin(was.flag), std::end(was.flag), std::begin(is.flag)), "%s: a merchant has come or gone in his save", when);
    }
};

}  // namespace

TEST(Stores_WhoseGoodsStandThere) {
    // Store 1 both have found, 2 the host alone, 3 only she.
    Hub g({"yyn", "yny"});
    CHECK(g.at(0).core.common(1) && g.at(0).core.common(2) && !g.at(0).core.common(3));
    CHECK(g.at(1).core.is(1) == Is::Common && g.at(1).core.is(2) == Is::Shut && g.at(1).core.is(3) == Is::Own);
    g.order("in the beginning");
    CHECK(g.stands(1, 1) == g.stands(0, 1) && g.stands(0, 1).size() == 3);
    CHECK(g.stands(1, 2).empty() && g.stands(0, 2).size() == 3 && !g.at(1).at[2].open);
    CHECK(g.stands(1, 3).size() == 3 && g.stands(0, 3).empty());
    // Of hers the game has not even drawn any for store 1.
    CHECK(!g.save(1).stock.count(1) && !g.save(1).stock.count(2) && g.save(1).writes == 1);
    CHECK(g.at(1).at[1].called && !g.at(1).at[1].started && !g.at(1).at[2].called);
    CHECK(g.at(1).core.shut(2) && !g.at(1).core.shut(1) && !g.at(0).core.shut(1));
}

TEST(Stores_HerOwnComeBackWhenItIsOver) {
    for (const bool home_alive : {false, true}) {
        // She has been in her hub before: something is written down.
        Hub g({"yyy", "yyy"});
        Save& hers = g.save(1);
        for (int n = 1; n <= 3; n++)
            for (int i = 0; i < 3; i++) hers.stock[n].push_back({g.only_in_a_save(), 50 + i});
        hers.file = hers.stock;
        if (home_alive) hers.stock.clear();
        g.party.change_scene();
        REQUIRE(g.until(20, [&] { return g.party.everybody_in(); }));
        g.run(2);
        for (int n = 1; n <= 3; n++) CHECK(g.at(1).core.is(n) == Is::Common);
        const Save before = hers;
        if (home_alive) CHECK(hers.file.empty());  // or she would get the old ones once more when she closes her game now
        g.order("they stand in the host's hub");
        g.party.close_the_game();
        REQUIRE(g.until(3, [&] { return !g.party.at(1).there(); }));
        for (int n = 1; n <= 3; n++) CHECK(g.at(1).listed(n).empty() && !g.at(1).core.common(n));
        const double over = g.party.now;
        REQUIRE(g.until(5, [&] { return g.at(1).core.is(1) == Is::Own && g.at(1).core.is(2) == Is::Own && g.at(1).core.is(3) == Is::Own; }));
        CHECK(g.party.now - over > 0.4 && g.party.now - over < 1.5);
        g.run(1);
        g.fine("it is over");
        for (int n = 1; n <= 3; n++) {
            CHECK_EQ(g.stands(1, n).size(), size_t(3));
            CHECK(g.stands(1, n) == g.saved(1, n) && g.listed_is(1, n));
        }
        if (home_alive) CHECK_EQ(hers.writes, before.writes + 3);  // once for each store, when all of it stood there
        else CHECK(hers.stock == before.stock && hers.writes == before.writes);
        // The host has his, whoever had one in the hand.
        for (int n = 1; n <= 3; n++) CHECK(g.stands(0, n).size() == 3 && g.stands(0, n) == g.saved(0, n) && g.listed_is(0, n));
    }
}

/// She has bought one of the host's. When her own come out again the shelf is too small for one of them, as it can be alone: it stays written down.
TEST(Stores_WhatFindsNoPlaceIsNotLost) {
    Hub g({"yyy", "yyy"});
    Save& hers = g.save(1);
    for (int n = 1; n <= 3; n++)
        for (int i = 0; i < 3; i++) hers.stock[n].push_back({g.only_in_a_save(), 50 + i});
    hers.file = hers.stock;
    g.party.change_scene();
    REQUIRE(g.until(20, [&] { return g.party.everybody_in(); }));
    g.run(2);
    const Untouched before(hers);
    g.at(1).scan(1, g.thing(1, g.stands(1, 1)[0]), g.party.now);
    g.run(1);
    CHECK_EQ(g.sold(1), 1);
    before.check(hers, "she has bought something of the host's");
    g.at(1).no_place_for = 1;
    g.party.at(1).vanish();
    g.run(3);
    CHECK(g.at(1).core.is(1) == Is::Own && g.stands(1, 1).size() == 2);
    before.check(hers, "her own stand there again");
    // From now on it is as alone: what she buys the game writes down, and with it what stands there.
    g.at(1).scan(1, g.thing(1, g.stands(1, 1)[0]), g.party.now);
    g.run(1);
    CHECK(g.sold(1) == 2 && hers.stock[1].size() == 1);
}

TEST(Stores_WhoPaysAndWhatIsWrittenDown) {
    for (const double way : {0.0025, 0.02, 0.06, 0.12})
        for (int who = 0; who < 3; who++)
            for (const bool on_the_shelf : {false, true}) {
                Hub g({"yyn", "yyy", "yyn"}, {.way = {.latency = way + 1e-6}});
                const Untouched anna(g.save(1)), ben(g.save(2));
                const Soul box = g.stands(0, 1)[1];
                const int price = g.world(0).find_soul(box)->price;
                if (!on_the_shelf) g.takes(who, box);
                const int writes = g.save(0).writes;
                // With the scanner in his hand he aims at it where it stands.
                if (on_the_shelf) g.at(who).scan(1, g.thing(who, box), g.party.now);
                else g.brings(who, box);
                g.run(1.5);
                g.order("it is paid for");
                for (int i = 0; i < 3; i++) {
                    CHECK_EQ(g.save(i).money, 1000 - (i == who ? price : 0));
                    CHECK_EQ(g.save(i).bought, i == who ? 1 : 0);
                }
                anna.check(g.save(1), "bought in the host's store");
                ben.check(g.save(2), "bought in the host's store");
                const std::vector<Soul> left = g.saved(0, 1);
                CHECK(left.size() == 2 && std::count(left.begin(), left.end(), box) == 0);
                CHECK(g.save(0).writes > writes && g.save(0).writes <= writes + 2);
                CHECK_EQ(g.saved(0, 2).size(), size_t(3));
            }
}

TEST(Stores_TwoScanTheSameBox) {
    // With the longest way the beam has gone out before the host can have answered.
    for (const double way : {0.0025, 0.06, 0.15})
        for (int offset = 0; offset < 24; offset += 2) {
            Hub g({"yyy", "yyy", "yyy"}, {.way = {.latency = way}});
            const Soul box = g.stands(0, 1)[0];
            g.at(1).scan(1, g.thing(1, box), g.party.now);
            for (int i = 0; i < offset; i++) g.tick();
            if (const Thing t = g.thing(2, box); t && !g.world(2).find(t)->paid) g.at(2).scan(1, t, g.party.now);
            else continue;
            g.run(2.5);
            CHECK_EQ(g.sold(1) + g.sold(2), 1);
            CHECK_EQ(g.errors(1) + g.errors(2), 1);
            CHECK_EQ(g.save(1).money + g.save(2).money, 2000 - g.world(0).find_soul(box)->price);
            g.order("one has it");
        }
}

TEST(Stores_WhoHasNoMoney) {
    Hub g({"yyy", "yyy"});
    g.save(1).money = 5;
    const Soul box = g.stands(0, 1)[0];
    g.takes(1, box);
    g.brings(1, box);
    g.run(1);
    CHECK(g.errors(1) == 1 && g.save(1).money == 5 && g.holds(1, box));
    g.order("she could not pay");
    CHECK_EQ(g.stands(0, 1).size(), size_t(3));
    // She leaves it in the beam and goes. It is the host's now, and he does not pay for it, wherever he is; nor when he brushes against it. Only when it is brought there.
    g.world(1).release(0);
    g.run(1);
    g.party.at(1).vanish();
    g.brings(0, box);  // the engine tells a counter again of a body that is let go
    g.run(4);
    REQUIRE(g.party.host().core->entity_of(g.thing(0, box)) != 0);
    CHECK_EQ(g.save(0).money, 1000);
    REQUIRE(g.world(0).grab(0, g.thing(0, box)));
    g.run(1);
    CHECK_EQ(g.save(0).money, 1000);
    g.at(0).at[1].counter.near.erase(g.thing(0, box));  // he pulls it back
    g.run(0.1);
    g.brings(0, box);
    g.run(1);
    CHECK_EQ(g.save(0).money, 1000 - g.world(0).find_soul(box)->price);
}

TEST(Stores_TheBeamIsForWhoBringsIt) {
    // A box lies in the beam and nobody has paid for it. Whoever takes it, pushes it or gets it out of a friend's hand there does not pay for it.
    for (int how = 0; how < 3; how++) {
        Hub g({"yyy", "yyy", "yyy"});
        const Soul box = g.stands(0, 1)[0];
        g.save(1).money = 5;
        g.takes(1, box);
        for (int i = 0; i < 3; i++) g.brings(i, box);
        g.run(1);
        if (how < 2) g.world(1).release(0), g.run(1);
        g.at(2).at[1].counter.near.insert(g.thing(2, box));
        if (how == 0) g.takes(2, box);
        if (how == 1) REQUIRE(g.party.at(2).core->wake(g.thing(2, box)));
        if (how == 2) g.takes(2, box);
        g.at(2).at[1].counter.near.insert(g.thing(2, box));
        g.run(1.5);
        CHECK_MSG(g.save(2).money == 1000 && g.sold(2) == 0, "%d: ben has paid for what anna has left there", how);
        CHECK_EQ(g.save(0).money, 1000);
        g.at(2).at[1].counter.near.erase(g.thing(2, box));
        g.tick();
        g.at(2).at[1].counter.near.insert(g.thing(2, box));
        g.run(1);
        CHECK_MSG(g.sold(2) == 1, "%d: ben has brought it there, and it is not scanned: %d errors, noted %d, %s", how, g.errors(2), g.at(2).tills.noted(g.thing(2, box)), g.party.at(2).core->describe(g.party.entity(box)).c_str());
    }
}

/// A friend leaves a box in the beam, and then it is over: he goes first or stands there still, the host ends his game or switches his stores or his items off. The box is the host's from then on and goes on
/// lying there. He pays when he has pulled it back and brings it, and not before.
TEST(Stores_WhatLiesInTheBeamOutlivesTheSession) {
    for (const bool gone_before : {false, true})
        for (int how = 0; how < 3; how++) {
            Hub g({"yyy", "yyy"});
            const Soul box = g.stands(0, 1)[0];
            g.takes(1, box);
            g.world(1).release(0);
            g.run(1);
            if (gone_before) {
                g.party.at(1).vanish();
                REQUIRE(g.until(5, [&] { return g.party.host().core->mine(g.thing(0, box)); }));
                g.brings(0, box);
                g.run(3);
            }
            if (how == 0) g.party.close_the_game();
            if (how == 1) g.all.switch_off(0);
            if (how == 2) g.party.at(0).switch_off();
            g.tick();
            // The engine tells a counter again of a body that is let go.
            g.brings(0, box);
            g.run(4);
            CHECK_MSG(g.save(0).money == 1000 && g.sold(0) == 0, "%d, gone before %d: the host has paid for what his friend has left there", how, gone_before);
            REQUIRE(g.world(0).grab(0, g.thing(0, box)));
            g.run(1);
            CHECK_EQ(g.save(0).money, 1000);
            g.at(0).at[1].counter.near.erase(g.thing(0, box));
            g.run(0.1);
            g.brings(0, box);
            g.run(1);
            CHECK_MSG(g.sold(0) == 1, "%d, gone before %d: he has brought it, and it is not scanned", how, gone_before);
        }
}

/// She holds it above the counter and is gone. It is the host's, falls out of her hand and through the beam, or stays lying there. That takes as long as it takes.
TEST(Stores_WhatFallsOutOfAHandThatIsGone) {
    for (const bool ends : {false, true})
        for (const double falls : {0.02, 0.2, 0.32, 0.45}) {
            Hub g({"yyy", "yyy"});
            const Soul box = g.stands(0, 1)[0];
            g.takes(1, box);
            int came = 0;
            const auto hears = g.world(0).came;
            g.world(0).came = [&](Thing t, bool by_itself) {
                hears(t, by_itself);
                came += by_itself;
            };
            if (ends) g.party.close_the_game();
            else g.party.at(1).vanish();
            REQUIRE(g.until(5, [&] { return came > 0; }));
            Object& o = *g.world(0).find(g.thing(0, box));
            o.moves_until = g.party.now + falls + 0.1;
            g.run(falls);
            g.brings(0, box);
            g.run(3);
            CHECK_MSG(g.save(0).money == 1000 && g.sold(0) == 0, "ends %d, %.2f s: the host has paid for what has fallen out of the hand of a friend who is gone", ends, falls);
            // Beside the counter it is as on a shelf: what pushes it into the beam from now on is his own.
            g.at(0).at[1].counter.near.erase(g.thing(0, box));
            g.run(1);
            g.brings(0, box);
            g.run(1);
            CHECK_EQ(g.sold(0), 1);
        }
}

/// Of a counter in a long frame: how long it has been his is not asked, but whether it has been out of the beam.
TEST(Stores_TheBeamInALongFrame) {
    Tills tills;
    Tills::Look look{.lies = true, .in_the_beam = true};
    const auto reads = [&](double now) {
        tills.update(now, [&](u32) { return look; });
        return tills.counter_reads({7, true, true}) == Tills::Answer::AsTheGame;
    };
    tills.comes(7, false, 10);
    CHECK(!reads(12) && !reads(30));
    look.in_the_beam = false;
    CHECK(reads(30.1) && tills.empty());
    look.in_the_beam = true;
    CHECK(reads(30.2));
    // In the moment in which it is let go it does not move yet.
    look = {.lies = true};
    tills.comes(8, true, 40);
    CHECK(!reads(40) || tills.noted(8));
    look = {};
    reads(40.4);
    look = {.lies = true, .in_the_beam = true};
    reads(41);
    reads(43);
    CHECK(tills.noted(8));
    look.gone = true;
    reads(44);
    CHECK(tills.empty());
}

TEST(Stores_WhatTheHostWritesDown) {
    // In the frame in which he opens his game he sells one himself: everything else is for sale still, although nobody has been told of it.
    for (int wait = 0; wait < 12; wait++) {
        Stores all = Hub::with({"yyy"}, 6);
        Party p(Hub::rules({.seed = u64(wait + 1)}, 1, &all));
        all.party = &p;
        REQUIRE(p.until(5, [&] { return !all.of[0]->at[1].list.empty(); }));
        for (int i = 0; i < wait; i++) p.tick();
        const Thing t = all.of[0]->at[1].list[2];
        all.of[0]->scan(1, t, p.now - 0.3);
        p.run(1);
        CHECK_EQ(all.of[0]->at[1].counter.sold, 1);
        CHECK_EQ(all.saves[0].stock[1].size(), size_t(5));
        CHECK_EQ(all.saves[0].stock[2].size(), size_t(6));
        CHECK_MSG(p.ok(), "%s", p.report().c_str());
    }
    // One is in a guest's hand while another one is sold, by anybody: both hands count.
    for (const int who : {0, 2}) {
        Hub g({"yyy", "yyy", "yyy"});
        const Soul held = g.stands(0, 1)[0], box = g.stands(0, 1)[1];
        g.takes(1, held);
        g.at(who).scan(1, g.thing(who, box), g.party.now);
        g.run(1.5);
        const std::vector<Soul> left = g.saved(0, 1);
        CHECK(left.size() == 2 && std::count(left.begin(), left.end(), held) == 1 && std::count(left.begin(), left.end(), box) == 0);
        // The host ends it while she has it: it is for sale again, and what he sells next leaves the rest.
        g.party.close_the_game();
        g.run(0.5);
        CHECK(g.listed_is(0, 1) && g.stands(0, 1).size() == 2);
        g.at(0).scan(1, g.thing(0, held), g.party.now);
        g.run(1);
        CHECK_EQ(g.saved(0, 1).size(), size_t(1));
        CHECK(g.saved(0, 1) == g.stands(0, 1));
    }
    // Something is sold in the last frame before he ends it, goes on or shuts his store.
    for (int how = 0; how < 3; how++)
        for (int late = 0; late < 10; late++) {
            Hub g({"yyy", "yyy"}, {.seed = u64(late + 1), .way = {.latency = 0.02}});
            const Soul box = g.stands(0, 1)[0];
            g.takes(1, box);
            g.brings(1, box);
            REQUIRE(g.until(2, [&] { return g.sold(1) == 1; }));
            for (int i = 0; i < late; i++) g.tick();
            bool heard = false;
            for (rep::Entity* e : g.party.host().around) {
                items::Place place;
                read(e->state(game::item_state::kPlace), place);
                heard |= g.party.soul_of[e->id] == box && place.unpaid == 0;
            }
            const Save before = g.save(0);
            if (how == 0) g.party.close_the_game();
            if (how == 1) g.party.change_scene();
            if (how == 2) g.all.switch_off(0);
            g.run(how == 1 ? 0.02 : 0.5);
            const std::vector<Soul> left = g.saved(0, 1);
            CHECK_MSG(left.size() == (heard ? 2u : 3u) || left.size() == 2, "%d, %d frames later: the host has heard %d, and %d are written down", how, late, heard, int(left.size()));
        }
}

TEST(Stores_ABoxThatTheHostCannotShow) {
    // Something has destroyed his object of a box that she has in her hand. What is sold meanwhile is written down when he has another one, and not before: the box in her hand would be missing.
    for (const bool ends : {false, true}) {
        Hub g({"yyy", "yyy", "yyy"});
        const Soul held = g.stands(0, 1)[0], box = g.stands(0, 1)[1];
        g.takes(1, held);
        std::erase(g.at(0).at[1].list, g.thing(0, held));
        g.world(0).destroy(g.thing(0, held));
        g.at(2).scan(1, g.thing(2, box), g.party.now);
        g.run(1.5);
        CHECK_EQ(g.sold(2), 1);
        CHECK_MSG(g.saved(0, 1).size() == 3, "%d are written down while one of them is nowhere", int(g.saved(0, 1).size()));
        if (ends) {
            g.party.close_the_game();
            g.run(0.5);
            CHECK(g.listed_is(0, 1) && g.stands(0, 1).size() == 2);
        } else {
            g.world(1).release(0);
            g.order("she has put it down");
        }
        const std::vector<Soul> left = g.saved(0, 1);
        CHECK_MSG(left.size() == 2 && std::count(left.begin(), left.end(), held) == 1, "ends %d: %d are written down", ends, int(left.size()));
    }
}

TEST(Stores_TheFieldIsLateOrNeverThere) {
    // The host's stores are switched off: each has his own. She waits three seconds for a word, and her shelves are empty for so long.
    {
        Hub g({"yyy", "yyy"});
        g.all.switch_off(0);
        g.run(2);
        CHECK(g.at(1).core.is(1) == Is::Own && g.stands(1, 1).size() == 3 && g.stands(0, 1).size() == 3 && g.stands(1, 1) != g.stands(0, 1));
        // The next hub, in which nobody says a word.
        g.party.change_scene();
        REQUIRE(g.until(20, [&] { return g.party.at(1).playing() && g.party.at(1).registry->world() == g.party.host().registry->world(); }));
        CHECK(g.at(1).core.is(1) == Is::Held && g.stands(1, 1).empty());
        const double since = g.party.now;
        REQUIRE(g.until(5, [&] { return g.at(1).core.is(1) == Is::Own; }));
        CHECK(g.party.now - since > 2.5 && g.party.now - since < 3.5);
        g.run(1);
        CHECK(g.stands(1, 1) == g.saved(1, 1));
        // He has it on again: not before his next hub.
        g.all.switch_on(0);
        g.run(3);
        CHECK(!g.at(0).core.common(1) && g.at(1).core.is(1) == Is::Own);
        g.party.change_scene();
        REQUIRE(g.until(20, [&] { return g.party.everybody_in(); }));
        g.run(2);
        CHECK(g.at(0).core.common(1) && g.at(1).core.is(1) == Is::Common);
        g.order("they are common again");
    }
    // He takes his goods back while she has one in her hand and another one is being scanned.
    for (const bool items : {false, true}) {
        Hub g({"yyy", "yyy"});
        const Soul held = g.stands(0, 1)[0], scanned = g.stands(0, 1)[1];
        g.takes(1, held);
        g.at(1).scan(1, g.thing(1, scanned), g.party.now);
        const Save hers = g.save(1);
        if (items) g.party.at(0).switch_off();
        else g.all.switch_off(0);
        g.run(2.5);
        CHECK(!g.holds(1, held) && g.world(0).find_soul(held) && g.world(0).live(*g.world(0).find_soul(held)));
        CHECK_MSG(g.listed_is(0, 1), "items %d: the host's list of store 1 is not what stands there", items);
        CHECK_EQ(g.save(1).money + int(g.sold(1)) * 50, 1000);
        CHECK(g.at(1).core.is(1) == Is::Own && g.stands(1, 1) == g.saved(1, 1) && g.stands(1, 1).size() == 3);
        CHECK_EQ(g.stands(0, 1).size(), size_t(3));
        if (items) g.party.at(0).switch_on();
        else g.all.switch_on(0);
        g.run(2);
        CHECK(!g.at(0).core.common(1));
        CHECK_EQ(hers.bought, g.save(1).bought);
    }
}

TEST(Stores_OffAndOnAtHers) {
    // The items: her own goods come, as in a hub in which nobody shares anything. The stores: what is not opened yet opens at once, and what was common stays empty until her next hub.
    {
        Hub g({"yyy", "yyy"});
        const Soul held = g.stands(0, 1)[0];
        g.takes(1, held);
        g.party.at(1).switch_off();
        g.run(1.5);
        CHECK(g.at(1).core.is(1) == Is::Own && g.stands(1, 1) == g.saved(1, 1) && g.stands(1, 1).size() == 3);
        CHECK(g.stands(0, 1).size() == 3 && g.saved(0, 1).size() == 3);
        g.party.at(1).switch_on();
        g.order("the items are on again");
        CHECK(g.at(1).core.is(1) == Is::Own && g.world(1).find_soul(held) == nullptr);
    }
    {
        Hub g({"yyy", "yyy"});
        const Soul held = g.stands(0, 1)[0], scanned = g.stands(0, 1)[1];
        g.takes(1, held);
        const Untouched hers(g.save(1));
        g.at(1).scan(1, g.thing(1, scanned), g.party.now);
        g.all.switch_off(1);
        CHECK(g.at(1).listed(1).empty() && !g.at(1).at[1].counter.scan);
        g.run(3);
        CHECK(!g.holds(1, held) && g.stands(1, 1).empty() && g.save(1).money == 1000);
        hers.check(g.save(1), "her stores are off");
        g.all.switch_on(1);
        g.order("they are on again");
        CHECK(g.at(1).core.is(1) == Is::Own && g.stands(1, 1).empty());
        g.party.change_scene();
        REQUIRE(g.until(20, [&] { return g.party.everybody_in(); }));
        g.run(1);
        CHECK(g.at(1).core.is(1) == Is::Common);
        hers.check(g.save(1), "the next hub");
    }
    // Before she is in the host's world.
    Hub g({"yyy", "yyy"}, {.way = {.latency = 0.12}});
    g.party.change_scene();
    REQUIRE(g.until(5, [&] { return g.at(1).core.is(1) == Is::Held; }));
    g.all.switch_off(1);
    CHECK(g.at(1).at[1].started && g.at(1).listed(1).size() == 3 && g.save(1).writes == 3);
}

/// Her own goods come out one after the other when she switches the stores off. No later frame comes for the rest: they come at once, and what she buys then leaves the others in her save.
TEST(Stores_OffWhileHerGoodsComeOut) {
    for (const bool goes_on : {false, true})
        for (const double wait : {0.0, 0.3, 0.7}) {
            Hub g({"yyy", "yyy"});
            for (int i = 0; i < 5; i++) g.save(1).stock[1].push_back({g.only_in_a_save(), 50});
            g.save(1).file = g.save(1).stock;
            g.at(1).loads_for = 8;
            // The host takes his goods back and plays on, or she loses him.
            if (goes_on) g.all.switch_off(0);
            else g.party.at(1).vanish();
            REQUIRE(g.until(5, [&] { return g.at(1).core.is(1) == Is::Empty; }));
            g.run(wait);
            CHECK(g.at(1).core.is(1) != Is::Own);
            g.all.switch_off(1);
            CHECK_MSG(g.stands(1, 1).size() == 5, "%.1f s, plays on %d: %d of 5 stand there", wait, goes_on, int(g.stands(1, 1).size()));
            g.run(1);
            g.at(1).scan(1, g.at(1).at[1].list[0], g.party.now);
            g.run(1);
            CHECK_EQ(g.sold(1), 1);
            CHECK_MSG(g.save(1).stock[1].size() == 4 && g.saved(1, 1) == g.stands(1, 1), "she has bought one of five, and %d are written down", int(g.save(1).stock[1].size()));
        }
    // The host was lost before hers had opened, and the mod tries to get back to him.
    Hub g({"yyy", "yyy"});
    g.party.change_scene();
    REQUIRE(g.until(5, [&] { return g.at(1).core.is(1) == Is::Held; }));
    g.all.coming_back[1] = true;
    g.party.at(1).vanish();
    g.run(1);
    CHECK(g.at(1).core.is(1) == Is::Held);
    g.all.switch_off(1);
    CHECK(g.at(1).at[1].started && g.at(1).listed(1).size() == 3);
}

TEST(Stores_NothingComesWhileTheModTriesToGetBack) {
    Hub g({"yyy", "yyy"});
    const Untouched hers(g.save(1));
    g.all.coming_back[1] = true;
    g.party.at(1).vanish();
    g.run(6);
    for (int n = 1; n <= 3; n++) CHECK(g.at(1).core.is(n) == Is::Empty && g.stands(1, n).empty());
    hers.check(g.save(1), "on the way back");
    // There is no way back.
    g.all.coming_back[1] = false;
    g.run(1);
    for (int n = 1; n <= 3; n++) CHECK(g.at(1).core.is(n) == Is::Own && g.stands(1, n).size() == 3 && g.stands(1, n) == g.saved(1, n));
    // It breaks off while her stores have not even opened.
    Hub h({"yyy", "yyy"});
    h.party.change_scene();
    REQUIRE(h.until(5, [&] { return h.at(1).core.is(1) == Is::Held; }));
    h.all.coming_back[1] = true;
    h.party.at(1).vanish();
    h.run(2);
    CHECK(h.at(1).core.is(1) == Is::Held && !h.at(1).at[1].started);
    h.all.coming_back[1] = false;
    h.run(0.2);
    CHECK(h.at(1).core.is(1) == Is::Own && h.at(1).at[1].started && h.at(1).at[1].hears);
}

TEST(Stores_SheHostsBeforeHerGoodsAreThere) {
    for (int wait = 0; wait < 60; wait += 3) {
        Hub g({"yyy", "yyy"}, {.seed = u64(wait + 1)});
        g.at(1).loads_for = 4;
        g.party.at(1).vanish();
        for (int i = 0; i < wait; i++) g.tick();
        // As the mod does it: a registry of her own, a world for the scene in which she stands, and nobody can enter before this frame is over.
        Shelves& s = g.at(1);
        rep::MemoryNet net(5);
        struct Nobody final : rep::Listener {
        } nobody;
        const rep::KindRules kinds[] = {items::Core::rules(), {.kind = game::kRun, .name = "run"}};
        const auto link = net.host();
        const auto registry = rep::Replicator::create(*link, nobody, kinds);
        s.core.session_started(*registry, true);
        const rep::WorldId world = registry->open_world({});
        registry->spawn(game::kRun, {});
        s.core.world_opened();
        s.core.update({.now = g.party.now, .built = true, .here = world, .in_world = false, .items = true});
        for (int n = 1; n <= 3; n++) CHECK_MSG(s.core.is(n) == Is::Own && s.core.common(n) && s.listed(n).size() == 3 && s.listed(n) == g.saved(1, n), "%d frames: store %d is %s, common %d, %d listed, %d saved", wait, n, Core::name_of(s.core.is(n)), s.core.common(n), int(s.listed(n).size()), int(g.saved(1, n).size()));
        s.core.session_ended(false);
    }
}

TEST(Stores_AStepThatFails) {
    for (const bool written : {true, false})
        for (int at = 0; at < 3; at++) {
            Hub g({"yyy", "yyy"});
            if (written) {
                for (int i = 0; i < 3; i++) g.save(1).stock[1].push_back({g.only_in_a_save(), 50});
                g.save(1).file = g.save(1).stock;
            }
            const Untouched hers(g.save(1));
            g.party.quiet_log = true;
            g.at(1).breaks_at = at;
            g.party.at(1).vanish();
            g.run(2);
            CHECK(g.at(1).core.is(1) == Is::Half && g.stands(1, 1).size() == size_t(at));
            hers.check(g.save(1), "half of it could not be made");
            // What she buys there is paid for, and what is written down stays whole.
            if (at) g.at(1).scan(1, g.at(1).at[1].list[0], g.party.now), g.run(1), CHECK_EQ(g.sold(1), 1);
            hers.check(g.save(1), "she has bought something of the half");
        }
}

TEST(Stores_AMerchantDies) {
    // The common one: the host's business. The feature of the people is off: each has his own, and he costs what he costs alone. And her own, whom the mod has called, after the game with the others.
    Hub g({"yyy", "yyy"});
    g.at(1).he_dies(1);
    g.run(1);
    CHECK(g.at(1).at[1].mourned == 0 && g.save(1).flag[1] == 2);
    // His body goes, and is for a moment nobody's but hers.
    g.at(1).people_are_common = false;
    g.run(0.5);
    g.at(1).people_are_common = true;
    g.run(0.5);
    CHECK(g.at(1).at[1].mourned == 0 && g.save(1).flag[1] == 2);
    g.at(0).he_dies(1);
    g.run(1);
    CHECK(g.at(0).at[1].mourned == 1 && g.save(0).flag[1] == 1 && !g.save(0).stock.count(1));
    // Nobody can pay there, and nothing of it is written down again.
    const Soul box = g.stands(0, 2)[0];
    g.at(1).scan(1, g.thing(1, g.stands(0, 1)[0]), g.party.now);
    g.at(1).scan(2, g.thing(1, box), g.party.now);
    g.run(1.5);
    CHECK(g.errors(1) == 1 && g.sold(1) == 1 && !g.save(0).stock.count(1) && g.saved(0, 2).size() == 2);
    // Somebody has paid before he has heard of the death.
    g.at(1).at[1].dead = false;
    g.at(1).scan(1, g.thing(1, g.stands(0, 1)[0]), g.party.now);
    g.run(1.5);
    CHECK(g.sold(1) == 2 && !g.save(0).stock.count(1));

    Hub h({"yyy", "yyy"});
    h.at(1).people_are_common = false;
    h.save(1).stock[1] = {{h.only_in_a_save(), 5}};
    h.at(1).he_dies(1);
    h.run(1);
    CHECK(h.at(1).at[1].mourned == 1 && h.save(1).flag[1] == 1 && !h.save(1).stock.count(1));
    CHECK(h.at(1).core.is(1) == Is::Common && h.stands(1, 1).size() == 3);
    h.party.at(1).vanish();
    h.run(2);
    CHECK(h.at(1).core.is(1) == Is::Empty && h.stands(1, 1).empty());  // she has given up his goods
    CHECK(h.at(1).core.is(2) == Is::Own);
    h.at(1).he_dies(2);
    h.run(0.5);
    CHECK(h.at(1).at[2].mourned == 1 && h.save(1).flag[2] == 1);
    // One whom the game has called itself it mourns itself.
    Hub k({"yyn", "yyy"});
    k.at(1).he_dies(3);
    k.run(1);
    CHECK_EQ(k.at(1).at[3].mourned, 1);
}

TEST(Stores_NewGoodsWithTheHostsNextHub) {
    Hub g({"yyy", "yyy"});
    const std::vector<Soul> first = g.stands(0, 1);
    g.party.change_scene();
    REQUIRE(g.until(20, [&] { return g.party.everybody_in(); }));
    g.order("he has loaded his hub again");
    CHECK(g.stands(0, 1) == first && g.stands(1, 1) == first);
    g.at(0).come_home_alive();
    g.party.change_scene();
    REQUIRE(g.until(20, [&] { return g.party.everybody_in(); }));
    g.order("he has come home alive");
    CHECK(g.stands(0, 1) != first && g.stands(0, 1).size() == 3 && g.stands(1, 1) == g.stands(0, 1));
}

namespace {

/// Everybody shops, comes, goes, loses his connection and switches things off; the host goes on, dies and comes home. What must hold at any time, and at the end. `ends`: some go by themselves, merchants
/// die, and the host closes his game whatever anybody has in his hands or before a scanner. Else they put everything down and all is looked at.
void an_evening(u64 seed, bool ends, bool tells) {
    items::Random dice(items::Random(ends ? seed * 79 + 5 : seed * 77 + 1).next());
    const int players = 2 + dice.below(3);
    std::vector<std::string> found;
    for (int i = 0; i < players; i++) found.push_back({dice.chance(0.8) ? 'y' : 'n', dice.chance(0.6) ? 'y' : 'n', dice.chance(0.5) ? 'y' : 'n'});
    Hub g(found, {.seed = seed, .way = {.latency = dice.between(0.005, 0.1), .jitter = dice.chance(0.3) ? 0.02 : 0.0}, .trace = tells}, 2 + dice.below(5));
    g.party.quiet_log = true;
    std::vector<Save> before;
    for (int i = 0; i < 4; i++) before.push_back(g.save(i));
    double next[4] = {};
    bool leaving[4] = {};
    // The counter stands at the same place for all of them. Who has not heard yet that he has taken it still sees it on its shelf.
    const auto before_the_counter = [&](int who, Soul box, int store) {
        for (int k = 0; k < players; k++)
            if (g.party.at(k).world)
                if (const Object* o = g.world(k).find_soul(box); o && (k == who || !g.party.at(k).core->mine(o->id))) g.at(k).at[store].counter.near.insert(o->id);
    };
    std::map<Soul, std::set<int>> has_had;  // in his hand, or in the beam of the scanner in his hand
    for (const double end = g.party.now + 25; g.party.now < end && g.party.ok();) {
        g.tick();
        for (int i = 0; i < players; i++) {
            Machine& m = g.party.at(i);
            if (leaving[i]) {
                if (m.there() && m.playing() && m.say_goodbye()) m.leave();
                leaving[i] = m.there() && m.playing();
                continue;
            }
            if (g.party.now < next[i] || !m.world) continue;
            next[i] = g.party.now + dice.between(0, 0.4);
            World& w = g.world(i);
            Shelves& s = g.at(i);
            const int what = dice.below(100), h = dice.below(2);
            std::vector<Thing> boxes;
            for (Thing t : w.in_reach())
                if (w.for_sale(*w.find(t))) boxes.push_back(t);
            const Thing any = boxes.empty() ? 0 : boxes[size_t(dice.below(int(boxes.size())))];
            if (w.holds(h)) {
                const Thing t = w.in_hand(h).front();
                const Object& o = *w.find(t);
                if (what < 30) w.release(h, dice.chance(0.3));
                else if (what < 45) w.carry_out(t);
                else if (what < 85 && o.store && !o.paid) before_the_counter(i, o.soul, o.store);
                else if (o.paid) w.store(h, dice.below(3));
            } else if (what < 25 && !w.handles_in_reach().empty()) {
                const auto all = w.handles_in_reach();
                w.grab_handle(h, all[size_t(dice.below(int(all.size())))]);
            } else if (what < 60 && any) {
                w.grab(h, any);
            } else if (what < 75 && any) {
                has_had[w.find(any)->soul].insert(i);
                s.scan(w.find(any)->store, any, g.party.now);
            } else if (what < 78 && any && m.playing()) {
                m.core->wake(any);
            } else if (what < 79) {
                g.save(i).money = dice.chance(0.5) ? 20 : 1000;
            } else if (what < 80 && i && m.playing() && !m.off() && !g.all.off[i]) {
                g.party.note("the stores are off at %d", i);
                g.all.switch_off(i);
            } else if (what < 82 && g.all.off[i]) {
                g.party.note("the stores are on at %d", i);
                g.all.switch_on(i);
            } else if (what < 83 && m.playing() && !m.off()) {
                g.party.note("the items are off at %d", i);
                m.switch_off();
            } else if (what < 86 && m.off()) {
                g.party.note("the items are on at %d", i);
                m.switch_on();
            } else if (what < 87 && i && m.playing() && !m.off()) {
                g.party.note("%d has lost his connection", i);
                g.all.coming_back[i] = dice.chance(0.5);
                m.vanish();
            } else if (what < 90 && i && !m.there()) {
                g.party.note("%d comes back", i);
                g.all.coming_back[i] = false;
                m.come_back();
            } else if (what < 91 && i == 0 && m.playing()) {
                g.party.note("the host goes on");
                if (dice.chance(0.5)) g.at(0).come_home_alive();
                g.party.change_scene();
            } else if (ends && what >= 91 && what < 93 && i && m.playing() && !m.off() && !g.all.off[i]) {
                g.party.note("%d goes by himself", i);
                leaving[i] = true;
            } else if (ends && what == 93 && i == 0 && dice.chance(0.3)) {
                const int n = 1 + dice.below(3);
                if (g.at(0).at[n].open && !g.at(0).at[n].dead && g.save(0).flag[n] == 2) {
                    g.party.note("the merchant of store %d is dead", n);
                    g.at(0).he_dies(n);
                    for (int k = 1; k < players; k++) g.at(k).at[n].dead |= g.at(k).core.is(n) == Is::Common;
                }
            }
            // Their near boxes move away again.
            for (int n = 1; n <= 3; n++)
                if (dice.chance(0.2))
                    for (int k = 0; k < players; k++) g.at(k).at[n].counter.near.clear();
        }
        for (int i = 0; i < players; i++)
            for (int h = 0; h < 2 && g.party.at(i).world; h++)
                for (Thing t : g.world(i).in_hand(h)) has_had[g.world(i).find(t)->soul].insert(i);
        // The save of a guest changes only by what he does in a store of his own.
        for (int i = 1; i < players; i++)
            for (int n = 1; n <= 3; n++) {
                Save& is = g.save(i);
                const bool own = g.at(i).core.is(n) == Is::Own || g.at(i).core.is(n) == Is::Unknown || g.all.off[i];
                if (!own && is.stock[n] != before[size_t(i)].stock[n]) g.party.fail(testing::format("the goods of store %d in the save of player %d have changed, and it is %s", n, i, Core::name_of(g.at(i).core.is(n))));
                before[size_t(i)].stock[n] = is.stock[n];
                if (found[size_t(i)][size_t(n - 1)] == 'n' && g.at(i).at[n].called) g.party.fail(testing::format("player %d has got the merchant of store %d for nothing", i, n));
            }
    }
    const auto who_has_paid = [&] {
        for (const auto& [box, who] : g.party.buyers)
            for (const int i : who) CHECK_MSG(has_had[box].count(i), "player %d has paid for box %u, and has never had it in his hand", i, unsigned(box));
    };
    who_has_paid();
    if (!g.party.ok()) return;
    if (ends) {
        for (int i = 0; i < players; i++) g.all.coming_back[i] = false;
        REQUIRE(g.until(20, [&] {
            for (int i = 0; i < players; i++)
                if (g.party.at(i).there() && !g.party.at(i).playing()) return false;
            return true;
        }));
        g.party.close_the_game();
        g.run(6);
        g.fine("at the end");
        who_has_paid();
        for (int i = 0; i < players; i++) {
            int paid = 0;
            for (int n = 1; n <= 3; n++) {
                const Is is = g.at(i).core.is(n);
                CHECK_MSG(is == Is::Own || is == Is::Shut || is == Is::Empty || g.all.off[i], "store %d of player %d is %s", n, i, Core::name_of(is));
                CHECK_MSG(is != Is::Empty || g.save(i).flag[n] < 2 || g.all.off[i], "store %d of player %d stays empty", n, i);
                if (is != Is::Own || g.at(i).at[n].dead || g.all.off[i]) continue;
                // Whoever has had his stores off in the middle of it has an empty shelf until his next hub, and his save is as it was.
                const bool empty = i && g.stands(i, n).empty();
                CHECK_MSG(empty || g.saved(i, n) == g.stands(i, n), "store %d of player %d: %d are written down, and %d stand there", n, i, int(g.saved(i, n).size()), int(g.stands(i, n).size()));
                CHECK_MSG(g.listed_is(i, n), "store %d of player %d: the list is not what stands there", n, i);
            }
            for (const auto& [box, who] : g.party.buyers) paid += int(std::count(who.begin(), who.end(), i));
            CHECK_MSG(paid == g.save(i).bought, "player %d has paid for %d and has bought %d", i, paid, g.save(i).bought);
        }
        for (const auto& [box, who] : g.party.buyers) CHECK_MSG(who.size() == 1 || g.party.ledger.torn.count(box), "a box is paid for %d times", int(who.size()));
        return;
    }
    for (int i = 0; i < players; i++) {
        if (g.all.off[i]) g.all.switch_on(i);
        g.party.at(i).switch_on();
        g.all.coming_back[i] = false;
        for (int n = 1; n <= 3; n++) g.at(i).at[n].counter = {};
        for (int h = 0; h < 2; h++) g.world(i).release(h);
    }
    REQUIRE(g.until(20, [&] { return g.party.everybody_in(); }));
    g.order("at the end of the evening");
    for (int i = 0; i < players; i++) {
        if (g.party.at(i).there() && !g.party.at(i).playing()) continue;
        for (int n = 1; n <= 3; n++) {
            const Is is = g.at(i).core.is(n);
            if (is != Is::Own || g.at(i).at[n].dead) continue;
            CHECK_MSG(g.saved(i, n) == g.stands(i, n), "store %d of player %d: %d are written down, and %d stand there", n, i, int(g.saved(i, n).size()), int(g.stands(i, n).size()));
        }
    }
}

}  // namespace

TEST(Stores_WholeEvenings) {
    const u64 first = std::strtoull(testing::option("first", "1"), nullptr, 10);
    const int count = std::atoi(testing::option("seeds", items::kSlowBuild ? "20" : "150"));
    for (u64 seed = first; seed < first + u64(count); seed++)
        for (const bool ends : {false, true}) {
            try {
                an_evening(seed, ends, count == 1);
            } catch (const testing::Stop&) {
                CHECK_MSG(false, "seed %d, the host %s", int(seed), ends ? "ends it" : "plays on");
                if (count == 1) throw;
            }
        }
}

}  // namespace coop::stores
