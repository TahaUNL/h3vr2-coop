// The vending machines: one screen for all, a way back for each, and lid and tray that move everywhere at once.
#include "party.hpp"

using namespace world_test;

namespace {

/// A host and some others, each before the first vending machine of the level. `hub`: where everybody has his own savings.
struct Machines : Warnings, Party {
    int m = -1;

    explicit Machines(int guests = 1, bool hub = false, double way = 0.04, u32 seed = 7) : Party(seed, {.latency = way, .jitter = way / 4}) {
        host().hub = hub;
        host().go_to(seed);
        for (int i = 1; i <= guests; i++) join(i).hub = hub;
        REQUIRE(everybody_plays());
        REQUIRE(calm());
        m = host().level.all(Class::VendingMachine).front();
        each([&](Machine& p) { p.level.stand_before(m); });
        run(1);
        REQUIRE(calm());
    }
    Thing& at_machine(int player) { return at(player).level.things[size_t(m)]; }
    Screen& screen(int player) { return at_machine(player).screen; }
    int app(int player) { return screen(player).page().app; }
    void press(int player, int app, int what = 0) { at(player).level.press_app(m, app, what); }
    void walks_away(int player) { at(player).level.stand_before(-1); }
    void comes(int player) { at(player).level.stand_before(m); }
    bool all_show(int app) {
        bool all = true;
        each([&](Machine& p) {
            const Screen& s = p.level.things[size_t(m)].screen;
            all &= !s.on || s.page().app == app;
        });
        return all;
    }
    bool lids(bool open) {
        bool all = true;
        each([&](Machine& p) { all &= p.level.things[size_t(m)].lid.open == open; });
        return all;
    }
    bool trays(bool out) {
        bool all = true;
        each([&](Machine& p) { all &= p.level.things[size_t(m)].tray.open == out; });
        return all;
    }
    /// It lies there on every machine that shows it.
    void lay(bool tray, u64 thing) {
        each([&](Machine& p) { (tray ? p.level.things[size_t(m)].tray : p.level.things[size_t(m)].lid).in_it.insert(thing); });
    }
    void take(u64 thing) {
        each([&](Machine& p) {
            p.level.things[size_t(m)].tray.in_it.erase(thing);
            p.level.things[size_t(m)].lid.in_it.erase(thing);
        });
    }
    void quiet(const char* when) {
        CHECK_MSG(calm(), "%s: something is under way for ever", when);
        compare(when);
    }
};

}  // namespace

// ---- the app

TEST(World_Vendo_WhoOpensAnAppOpensItForAll) {
    for (bool hub : {false, true})
        for (int guests = 1; guests <= 3; guests++)
            for (double way : {0.04, 0.12}) {
                Machines v(guests, hub, way);
                int app = 1;
                for (int p = 0; p <= guests; p++) {
                    v.press(p, app);
                    CHECK_MSG(v.until([&] { return v.all_show(app); }, 2 * way + way + 0.1), "%s, %d guests: what player %d opens does not come to all", hub ? "hub" : "level", guests, p);
                    v.quiet("after an app was opened");
                    CHECK_EQ(v.screen(p).changed, p == 0 ? 0 : p);  // his own press was his own
                    app++;
                }
                v.at(guests).level.press_home(v.m);
                CHECK(v.until([&] { return v.all_show(Screen::kHome); }, 0.5));
                v.quiet("after going home");
            }
}

TEST(World_Vendo_TwoAtOnce_TheLaterOneCounts) {
    Machines v(2);
    v.press(1, 3);
    v.press(2, 4);
    v.quiet("after two opened something in the same moment");
    CHECK(v.app(0) == 3 || v.app(0) == 4);
    // Who has lost sees his screen change once more, whoever has won not at all.
    CHECK_EQ(v.screen(v.app(0) == 3 ? 1 : 2).changed, 0);
    CHECK_EQ(v.screen(v.app(0) == 3 ? 2 : 1).changed, 1);
    // The same against the host.
    v.press(0, 5);
    v.press(1, 6);
    v.quiet("after a guest and the host opened something in the same moment");
    CHECK_EQ(v.app(2), 6);
}

TEST(World_Vendo_TheHostIsBusy_TheOthersDoNotWait) {
    Machines v(2);
    v.press(0, Screen::kUpgradR);
    v.quiet("before");
    v.screen(0).busy = v.host().level.clock() + 0.5;
    v.press(1, 3);
    CHECK(v.until([&] { return v.app(2) == 3; }, 0.25));
    CHECK_EQ(v.app(0), Screen::kUpgradR);
    CHECK(v.until([&] { return v.app(0) == 3; }, 1.2));
    v.quiet("after the host was busy");
    CHECK_EQ(v.screen(1).changed, 1);
}

TEST(World_Vendo_AGuestIsBusy_ThenHeFollows) {
    Machines v(1);
    v.press(1, Screen::kUpgradR);
    v.quiet("before");
    v.screen(1).busy = v.at(1).level.clock() + 0.5;
    v.press(0, 2);
    v.run(0.3);
    CHECK_EQ(v.app(1), Screen::kUpgradR);
    CHECK(v.until([&] { return v.app(1) == 2; }, 1));
    v.quiet("after a guest was busy");
}

TEST(World_Vendo_PlayingWithTheIcons_EndsSomewhere) {
    Machines v(1);
    for (int i = 0; i < 40; i++) {
        v.press(1, 1 + i % 5);
        v.run(0.05);
    }
    CHECK(v.at(1).world.props().counters().hot > 0);
    v.run(6);
    v.quiet("after somebody has played with the icons");
    CHECK_EQ(v.app(0), v.app(1));
}

/// The host has changed it so often that his last pages were not passed on. What somebody else opens after that counts, also when the host
/// cannot follow.
TEST(World_Vendo_TheHostHasPlayedWithTheIcons_AnotherGoesOn) {
    for (const bool walks_away : {true, false})
        for (const double later : {0.3, 2.0}) {
            Machines v(2);
            for (int i = 0; i < 16; i++) {
                v.press(0, 1 + i % 5);
                v.run(0.05);
            }
            CHECK(v.host().world.props().counters().hot > 0);
            CHECK(v.app(1) != v.app(0));
            if (walks_away) v.walks_away(0);
            v.run(later);
            if (!walks_away) v.screen(0).busy = v.host().level.clock() + 0.6;
            v.press(1, Screen::kUpgradR);
            for (const double after : {0.5, 6.0}) {
                v.run(after);
                CHECK_MSG(v.app(1) == Screen::kUpgradR && v.app(2) == Screen::kUpgradR, "walks away %d, %.1f s later: guest 1 sees app %d, and guest 2 app %d", walks_away, later, v.app(1), v.app(2));
            }
            if (!walks_away) CHECK_EQ(v.app(0), Screen::kUpgradR);
            v.quiet("after the host has played with the icons");
        }
}

/// Whatever two to four players do with their screens over a real network, also away from them, silent for a while or with this feature
/// switched off: when it is quiet all screens that are on show the same app, and nothing is on anybody's way where he has not been.
TEST(World_Vendo_Model_Screens) {
    int deeds = 0;
    for (u32 seed = 1; seed <= (kSlowBuild ? 5u : 60u); seed++) {
        std::mt19937 random(seed);
        const auto pick = [&](int n) { return int(random() % u32(n)); };
        const auto real = [&](double lo, double hi) { return lo + (hi - lo) * std::uniform_real_distribution<double>(0, 1)(random); };
        const int guests = 1 + pick(3), before = testing::failures();
        Machines v(guests, pick(2) == 0, real(0.02, 0.15));
        std::vector<std::set<int>> own(size_t(guests + 1));
        const auto learn = [&] {
            for (int p = 0; p <= guests; p++)
                if (const Screen& s = v.screen(p); s.now >= 0 && s.now != s.by_mod) own[size_t(p)].insert(s.now);
        };
        learn();
        for (int n = 0; n < 60; n++) {
            const int p = pick(guests + 1);
            Machine& he = v.at(p);
            Screen& s = v.screen(p);
            const int from = s.now;
            const bool can = s.on && s.started;
            deeds++;
            switch (pick(12)) {
                case 0: v.walks_away(p); break;
                case 1:
                case 2: v.comes(p); break;
                case 3:
                    if (can) he.level.press_home(v.m);
                    break;
                case 4:
                case 5:
                    if (can) he.level.press_way(v.m, false);
                    break;
                case 6:
                    if (can) he.level.press_way(v.m, true);
                    break;
                case 7:
                    if (p && pick(3) == 0) v.net.outage(PeerId(p), real(0.2, 5));
                    break;
                case 8:
                    if (pick(3) == 0) he.asleep ? he.switch_on() : he.switch_off();
                    break;
                case 9:
                    if (can) s.busy = he.level.clock() + 0.4;
                    break;
                default:
                    if (can) v.press(p, pick(Screen::kApps));
            }
            // Who goes on from a page has been there, whoever has opened it.
            if (can && !s.back.empty() && s.back.back() == from) own[size_t(p)].insert(from);
            for (int k = int(real(0.02, pick(4) ? 0.4 : 3) / Party::kFrame); k > 0; k--) learn(), v.frame();
            learn();
        }
        v.each([](Machine& m) {
            if (m.asleep) m.switch_on();
        });
        v.run(8);
        REQUIRE(v.everybody_plays());
        v.quiet("at the end");
        const u64 app = v.host().world.props().thing(v.host().number(v.m)).values[vending_machine::kApp].truth;
        for (int p = 0; p <= guests; p++) {
            const Screen& s = v.screen(p);
            CHECK_MSG(!s.on || u64(s.page().app) == app, "player %d sees app %d, and the host says %d", p, s.page().app, int(app));
            for (int page : s.back) CHECK_MSG(own[size_t(p)].contains(page), "on the way back of player %d is a page where he has not been", p);
        }
        if (testing::failures() == before) continue;
        std::printf("    seed %u\n", seed);
        return;
    }
    std::printf("    %d deeds\n", deeds);
}

// ---- the way back

TEST(World_Vendo_BackLeadsToWhereIWasMyself) {
    Machines v(1);
    v.press(1, Screen::kShop, 42);  // from home
    v.quiet("the page of an item");
    v.host().level.press_home(v.m);
    v.quiet("a friend goes home");
    CHECK_EQ(v.app(1), Screen::kHome);
    v.at(1).level.press_way(v.m, false);
    v.quiet("back");
    CHECK_EQ(v.app(1), Screen::kShop);
    CHECK_EQ(v.screen(1).page().what, 42);
    CHECK_EQ(v.app(0), Screen::kShop);  // and it is open for all again
    // Whatever he opens one after the other, one step back is enough.
    for (int app : {5, 3, 0, 6}) {
        v.press(0, app);
        v.quiet("a friend opens one after the other");
    }
    CHECK_EQ(v.screen(1).back.size(), size_t(2));
    v.at(1).level.press_way(v.m, false);
    CHECK_EQ(v.screen(1).page().what, 42);
    v.quiet("back again");
    // He comes to where I was: that is my page, not a new one.
    v.press(0, 2);
    v.quiet("away");
    v.press(0, Screen::kShop);
    v.quiet("and there");
    CHECK_EQ(v.screen(1).page().what, 42);
    CHECK_EQ(v.screen(1).back.size(), size_t(1));
    CHECK(v.screen(1).forward.empty());
}

/// Two screens without a network: each follows the other at once. After every deed of a friend one step back leads to where
/// I was myself, and nothing is on my way that I have not opened.
TEST(World_Vendo_TenThousandWalks) {
    std::mt19937 random(5);
    const auto pick = [&](int n) { return int(random() % u32(n)); };
    int returned = 0, instead = 0;
    for (int walk = 0; walk < (kSlowBuild ? 1000 : 10000); walk++) {
        MadeUp level[2];
        int m = -1, mine[2] = {}, number = -1;
        std::set<int> own[2];
        for (MadeUp& l : level) {
            l.build(3, 4, false);
            (void)l.survey();
            m = l.all(Class::VendingMachine).front();
            number = l.number_of(m);
            l.stand_before(m);
            l.play(0.01);
            l.play(0.01);
        }
        for (int i : {0, 1}) own[i] = {mine[i] = level[i].things[size_t(m)].screen.now};
        for (int step = 0; step < 14; step++) {
            const int i = pick(2);
            Screen &me = level[i].things[size_t(m)].screen, &he = level[1 - i].things[size_t(m)].screen;
            const int from = me.now;
            switch (pick(5)) {
                case 0: level[i].press_home(m); break;
                case 1: level[i].press_way(m, false); break;
                case 2: level[i].press_way(m, true); break;
                default: level[i].press_app(m, pick(Screen::kApps), step + 1);
            }
            // Who goes on from a page has been there, whoever has opened it.
            if (!me.back.empty() && me.back.back() == from) own[i].insert(from);
            if (me.now != me.by_mod) own[i].insert(mine[i] = me.now);
            if (he.page().app == me.page().app) continue;
            const coop::game::Applying applying;
            CHECK(level[1 - i].apply(number, vending_machine::kApp, u64(me.page().app), {}) == Applied::Done);
            CHECK_EQ(he.page().app, me.page().app);
            if (he.now == mine[1 - i]) {
                returned++;
            } else {
                REQUIRE(!he.back.empty());
                CHECK_EQ(he.back.back(), mine[1 - i]);
                instead += he.back.size() > 1;
            }
            CHECK(he.forward.empty());
            for (int page : he.back) CHECK(own[1 - i].contains(page));
        }
        for (MadeUp& l : level)
            for (const std::string& p : l.problems) CHECK_MSG(false, "%s", p.c_str());
        if (testing::failures()) return;
    }
    CHECK(returned > 1000 / (kSlowBuild ? 10 : 1) && instead > 1000 / (kSlowBuild ? 10 : 1));
}

// ---- a screen that is off

TEST(World_Vendo_SleepingScreensAreLeftAlone) {
    for (int sleeper : {0, 1}) {
        Machines v(2);
        v.walks_away(sleeper);
        v.run(0.5);
        const int touched = v.at(sleeper).level.touched;
        const int page = v.screen(sleeper).now;
        v.press(2, Screen::kShop, 7);
        CHECK(v.until([&] { return v.app(1 - sleeper) == Screen::kShop; }, 0.4));
        CHECK(v.until([&] { return v.trays(true); }, 0.4));  // also at who does not stand there
        v.quiet("nobody waits for a screen that is off");
        CHECK_EQ(v.at(sleeper).level.touched, touched);
        CHECK_EQ(v.screen(sleeper).now, page);
        v.comes(sleeper);
        CHECK(v.until([&] { return v.screen(sleeper).on && v.app(sleeper) == Screen::kShop; }, 0.1));
        v.quiet("he is back");
        CHECK_EQ(v.screen(sleeper).back.back(), page);
    }
}

TEST(World_Vendo_WhoHasNeverBeenThere) {
    Machines v(1);
    const int other = v.host().level.all(Class::VendingMachine).back();
    REQUIRE(other != v.m);
    v.at(1).level.stand_before(other);
    v.run(0.5);
    v.at(1).level.press_app(other, Screen::kShop);
    CHECK(v.until([&] { return v.host().level.things[size_t(other)].tray.open; }, 0.4));
    CHECK(!v.host().level.things[size_t(other)].screen.started);
    v.quiet("the host has never stood there");
    v.host().level.stand_before(other);
    CHECK(v.until([&] { const Screen& s = v.host().level.things[size_t(other)].screen; return s.on && s.started && s.page().app == Screen::kShop; }, 0.3));
    v.quiet("now he does");
    v.host().level.press_way(other, false);
    CHECK_EQ(v.host().level.things[size_t(other)].screen.page().app, Screen::kHome);
}

// ---- lid and tray

TEST(World_Vendo_LidAndTrayMoveForAll) {
    Machines v(2);
    v.press(1, Screen::kRecycler);
    CHECK(v.until([&] { return v.lids(true); }, 0.4));
    v.quiet("the recycler is open");
    CHECK(v.trays(false));
    v.press(2, Screen::kShop);
    CHECK(v.until([&] { return v.trays(true) && v.lids(false); }, 0.8));
    v.quiet("the shop is open");
    v.host().level.press_home(v.m);
    CHECK(v.until([&] { return v.trays(false); }, 0.8));
    v.quiet("home");
    v.each([&](Machine& p) {
        CHECK_EQ(p.level.things[size_t(v.m)].lid.moves, 2);
        CHECK_EQ(p.level.things[size_t(v.m)].tray.moves, 2);
    });
}

TEST(World_Vendo_WhatLiesInItKeepsItOpen) {
    Machines v(2);
    v.press(1, Screen::kShop);
    REQUIRE(v.until([&] { return v.trays(true); }, 0.5));
    v.run(0.6);
    // It lies there for one of them only: the others do not have it yet.
    v.at_machine(2).tray.in_it.insert(77);
    v.run(0.3);
    v.host().level.press_home(v.m);
    v.run(3);
    CHECK(v.trays(true));
    v.quiet("something lies on the tray");
    v.at_machine(2).tray.in_it.clear();
    CHECK(v.until([&] { return v.trays(false); }, 1.2));
    v.quiet("it was taken");
    // What lies where the tray would be, while it is in, is no reason to put it out.
    v.lay(true, 78);
    v.run(2);
    CHECK(v.trays(false));
    v.quiet("something lies where the tray is not");
}

TEST(World_Vendo_AFriendWhoStandsThereHoldsNothingOpen) {
    Machines v(1);
    v.at_machine(0).figure = v.at_machine(1).figure = true;
    v.press(0, Screen::kShop);
    REQUIRE(v.until([&] { return v.trays(true); }, 0.5));
    v.run(0.6);
    v.press(1, Screen::kRecycler);
    CHECK(v.until([&] { return v.trays(false) && v.lids(true); }, 0.8));
    v.host().level.press_home(v.m);
    CHECK(v.until([&] { return v.lids(false); }, 1.2));
    v.quiet("both stand right before the screen");
}

TEST(World_Vendo_NobodyStandsThere_ItCloses) {
    Machines v(1);
    v.press(1, Screen::kShop);
    REQUIRE(v.until([&] { return v.trays(true); }, 0.5));
    v.walks_away(0);
    v.run(2);
    CHECK(v.trays(true));  // the other one is still there
    v.walks_away(1);
    CHECK(v.until([&] { return v.trays(false); }, 1.2));
    v.quiet("everybody has gone");
    v.comes(0);
    CHECK(v.until([&] { return v.trays(true); }, 0.4));
    CHECK_EQ(v.app(0), Screen::kShop);
}

// What goes into the log when they move. It has to say on every machine whose word it goes by, or nobody can tell afterwards which one was missing.
TEST(World_Vendo_TheLogSaysByWhatTheyGo) {
    Machines v(1);
    const auto says = [&](int player) { return v.at(player).world.why_there(v.at(player).number(v.m)); };
    v.press(1, Screen::kShop);
    v.quiet("before");
    for (int p : {0, 1}) CHECK_EQ(says(p), "app 1 (here 1), there: 0 1, lid needed by: nobody, tray needed by: nobody, seen here: 0 in the lid, 0 on the tray");
    // The host goes away. What the guest opens then his own screen does not show.
    v.walks_away(0);
    v.run(1);
    v.press(1, Screen::kRecycler);
    v.lay(false, 7);
    v.run(1);
    CHECK_EQ(says(0), "app 5 (here 1 asleep), there: 1, lid needed by: 0 1, tray needed by: nobody, seen here: 1 in the lid, 0 on the tray");
    CHECK_EQ(says(1), "app 5 (here 5), there: 1, lid needed by: 0 1, tray needed by: nobody, seen here: 1 in the lid, 0 on the tray");
    v.take(7);
    v.walks_away(1);
    v.run(2);
    for (int p : {0, 1}) CHECK(says(p).find("there: nobody, lid needed by: nobody, tray needed by: nobody") != std::string::npos);
    CHECK_EQ(v.at(0).world.why_there(-1), "no machine of this level");
}

TEST(World_Vendo_CubesAndPurchasesFallOnTheTray) {
    for (int who : {0, 1}) {
        Machines v(1);
        v.press(who, Screen::kShop);
        REQUIRE(v.until([&] { return v.at_machine(who).tray.at == 1; }, 1));
        v.at(who).level.purchase(v.m, 5);
        v.run(0.1);
        v.press(1 - who, Screen::kHome);
        CHECK(v.until([&] { return v.at(who).level.landed + v.at(who).level.fell > 0; }, 6));
        CHECK_EQ(v.at(who).level.fell, 0);
        CHECK(v.until([&] { return v.trays(false); }, 1.5));
        v.quiet("after a purchase");
        // Cubes, with home open: the tray comes out for them, at both.
        v.at_machine(who).cubes = 20;
        CHECK(v.until([&] { return v.trays(true); }, 0.5));
        v.press(1 - who, 3);
        CHECK(v.until([&] { return v.at_machine(who).cubes == 0; }, 4));
        CHECK_EQ(v.at(who).level.fell, 0);
        CHECK(v.until([&] { return v.trays(false); }, 1.5));
        // A loading that fails makes no sound, and does not hold it out for ever. In slow motion everything takes longer.
        v.at(who).level.came_hook = nullptr;
        v.at(who).level.purchase(v.m, 1);
        CHECK(v.until([&] { return v.trays(true); }, 0.9));  // it was on its way in
        v.run(8);
        CHECK(v.trays(true));
        CHECK(v.until([&] { return v.trays(false); }, 4));
        v.quiet("after cubes");
    }
}

TEST(World_Vendo_SlowMotion_WhatIsBoughtFallsForLonger) {
    Machines v(1);
    v.press(1, Screen::kShop);
    REQUIRE(v.until([&] { return v.at_machine(1).tray.at == 1; }, 1));
    v.each([](Machine& p) { p.level.speed = 0.1; });
    v.at(1).level.purchase(v.m, 0.01);
    v.run(0.2);
    v.host().level.press_home(v.m);
    CHECK(v.until([&] { return v.at(1).level.landed + v.at(1).level.fell > 0; }, 8));
    CHECK_EQ(v.at(1).level.fell, 0);
    v.each([](Machine& p) { p.level.speed = 1; });
    v.quiet("after slow motion");
}

/// Whatever two to four players do with one machine: soon after the last deed lid and tray are the same for all, and open
/// only for a reason.
TEST(World_Vendo_Model_LidAndTray) {
    int deeds = 0, checks = 0;
    for (u32 seed = 1; seed <= (kSlowBuild ? 4u : 30u); seed++) {
        std::mt19937 random(seed);
        const auto pick = [&](int n) { return int(random() % u32(n)); };
        const auto real = [&](double lo, double hi) { return lo + (hi - lo) * std::uniform_real_distribution<double>(0, 1)(random); };
        const double way = real(0.02, 0.12);
        const int guests = 1 + pick(3);
        Machines v(guests, pick(2) == 0, way, seed);
        struct Later {
            double at;
            std::function<void()> what;
        };
        std::vector<Later> later;
        std::vector<std::pair<bool, u64>> lying;
        double last = 0, cooled = 0;
        u32 hot[4] = {};
        u64 next = 100;
        const auto everywhere = [&](std::function<void(Thing&)> f) {
            for (int p = 0; p <= guests; p++) later.push_back({v.net.now + (p == 0 ? 0 : real(way, 2 * way + 0.05)), [&v, p, f] { f(v.at_machine(p)); }});
        };
        for (int n = 0; n < 60; n++) {
            const int p = pick(guests + 1);
            Thing& t = v.at_machine(p);
            MadeUp& level = v.at(p).level;
            deeds++;
            switch (pick(9)) {
                case 0: v.walks_away(p); break;
                case 1:
                case 2: v.comes(p); break;
                case 3:
                case 4:
                case 5:
                    if (t.screen.on && t.screen.started) level.press_app(v.m, pick(3) ? (pick(2) ? Screen::kShop : Screen::kRecycler) : pick(Screen::kApps));
                    break;
                case 6: {
                    const bool tray = pick(2) == 0;
                    if (!(tray ? t.tray : t.lid).open) break;
                    lying.push_back({tray, ++next});
                    everywhere([tray, next](Thing& all) { (tray ? all.tray : all.lid).in_it.insert(next); });
                    break;
                }
                case 7:
                    if (pick(3) == 0) t.cubes += 1 + pick(20);
                    else if (t.tray.at == 1 && t.screen.on && t.screen.page().app == Screen::kShop) level.purchase(v.m, real(0.05, 3));
                    break;
                default: t.figure = !t.figure;
            }
            if (!lying.empty() && pick(3) == 0) {
                const auto [tray, id] = lying.back();
                lying.pop_back();
                // It gets there before it is taken away again.
                for (int q = 0; q <= guests; q++)
                    later.push_back({v.net.now + 0.4, [&v, q, tray = tray, id = id] { (tray ? v.at_machine(q).tray : v.at_machine(q).lid).in_it.erase(id); }});
            }
            last = v.net.now;
            for (int k = int(real(0.05, pick(5) ? 0.7 : 4) / Party::kFrame); k > 0; k--) {
                bool busy = !later.empty();
                std::vector<Later> due;
                std::erase_if(later, [&](const Later& l) {
                    if (v.net.now < l.at) return false;
                    due.push_back(l);
                    return true;
                });
                for (const Later& l : due) l.what();
                v.each([&](Machine& all) {
                    const Thing& one = all.level.things[size_t(v.m)];
                    busy |= one.cubes > 0 || !one.loading.empty() || !one.falling.empty() || (one.screen.on && !one.screen.started);
                    if (all.world.props().counters().hot > hot[all.id]) {
                        hot[all.id] = all.world.props().counters().hot;
                        cooled = v.net.now + 7;
                    }
                    CHECK_EQ(all.level.fell, 0);
                });
                v.frame();
                if (busy) last = v.net.now;
                // The quiet that a need waits for, two ways, and a flap that turns round in the middle of its way.
                if (v.net.now < cooled || v.net.now - last < 0.5 + 3 * way + 1.1) continue;
                checks++;
                bool here = false;
                v.each([&](Machine& all) { here |= all.level.things[size_t(v.m)].screen.on; });
                const Thing& his = v.at_machine(0);
                const u64 app = v.host().world.props().thing(v.host().number(v.m)).values[vending_machine::kApp].truth;
                CHECK_MSG(v.trays(his.tray.open) && v.lids(his.lid.open), "seed %u, deed %d: lid or tray are not alike", seed, n);
                if (here && app == Screen::kShop) CHECK(his.tray.open);
                else if (his.tray.in_it.empty()) CHECK(!his.tray.open);
                if (here && app == Screen::kRecycler) CHECK(his.lid.open);
                else if (his.lid.in_it.empty()) CHECK(!his.lid.open);
            }
            if (testing::failures()) return;
        }
        for (const Later& l : later) l.what();
        v.run(3);
        v.quiet("at the end");
        if (testing::failures()) {
            std::printf("    seed %u\n", seed);
            return;
        }
    }
    std::printf("    %d deeds, looked at in %d quiet frames\n", deeds, checks);
    CHECK(checks > 300);
}

// ---- exactly at the edge

/// One walks away in the moment in which another one steps up, or before the quarter of a second is over for which the game alone keeps them. On the machine of the first the
/// word of the second is still on its way: nothing moves all the same, and what lies there and is seen by no sensor stays where it is.
TEST(World_Vendo_OneGoesAsAnotherOneComes) {
    for (const bool tray : {true, false})
        for (const int goes : {0, 1, 2})
            for (const double way : {0.05, 0.09})
                for (const double later : {-0.1, 0.0, 0.1, 0.2}) {
                    Machines v(2, false, way);
                    const int comes = (goes + 1) % 3;
                    v.press(goes, tray ? Screen::kShop : Screen::kRecycler);
                    for (int p : {0, 1, 2})
                        if (p != goes) v.walks_away(p);
                    v.run(2);
                    v.each([&](Machine& p) { (tray ? p.level.things[size_t(v.m)].tray : p.level.things[size_t(v.m)].lid).moves = 0; });
                    v.run(0.5);
                    if (later < 0) v.comes(comes), v.run(-later), v.walks_away(goes);
                    else v.walks_away(goes), v.run(later), v.comes(comes);
                    v.run(2);
                    v.each([&](Machine& p) {
                        const Flap& it = tray ? p.level.things[size_t(v.m)].tray : p.level.things[size_t(v.m)].lid;
                        CHECK_MSG(it.moves == 0 && it.open, "player %d goes, and %.1f s later player %d is there: the %s of player %d has moved %d times", goes, later, comes, tray ? "tray" : "lid", int(p.id), it.moves);
                    });
                    v.walks_away(comes);
                    CHECK(v.until([&] { return tray ? v.trays(false) : v.lids(false); }, 1.3));
                    v.quiet("nobody is there");
                }
}

/// The same over a bad connection, and he comes to the other edge, that of the hub: his head is still further than 10 m from the machine when his feet are nearer.
TEST(World_Vendo_OneGoesAsAnotherOneComes_LostPackets) {
    int moved = 0, all = 0;
    for (u32 seed = 1; seed <= u32(std::atoi(testing::option("seeds", kSlowBuild ? "2" : "12"))); seed++) {
        std::mt19937 random(seed);
        Machines v(2, true, 0.09, seed);
        v.net.quality.loss = 0.02;
        v.press(0, Screen::kShop);
        v.run(2);
        for (int n = 0; n < 40; n++) {
            const int goes = int(random() % 3), comes = (goes + 1 + int(random() % 2)) % 3;
            for (int p : {0, 1, 2}) {
                v.at(p).level.stand_before(p == goes ? v.m : -1);
                v.at(p).level.head_at = v.at_machine(p).found.at + Vec3{0, 0, p == goes ? 1.0f : 10.13f};
            }
            v.run(1.6 + 0.01 * double(random() % 40));
            CHECK(v.trays(true));
            int before = 0, after = 0;
            for (int p : {0, 1, 2}) before += v.at_machine(p).tray.moves;
            v.walks_away(goes);
            v.run(0.05 * double(random() % 5));
            v.comes(comes);
            v.run(2.5);
            for (int p : {0, 1, 2}) after += v.at_machine(p).tray.moves;
            moved += after != before, all++;
        }
    }
    std::printf("    a tray has moved %d of %d times\n", moved, all);
    CHECK(moved <= all / 100);  // his word can be lost twice
}

/// Things that are far from my player are looked at only now and then. What he says of himself goes out at once all the same.
TEST(World_Vendo_WhoStandsThereIsHeardAtOnce_HoweverFarHisHeadIs) {
    for (const int who : {0, 1})
        for (const float far : {1.0f, 10.13f}) {
            Machines v(2, true, 0.05);
            const int other = 2;
            v.walks_away(0), v.walks_away(1), v.walks_away(other);
            v.at(who).level.head_at = v.at_machine(who).found.at + Vec3{0, 0, far};
            for (int n = 0; n < 24; n++) {
                v.run(1.5 + n / 72.0);
                v.comes(who);
                const double from = v.net.now;
                const u64 his = part_of(PeerId(who), vending_machine::kBits);
                CHECK(v.until([&] { return (v.at(other).world.props().thing(v.at(other).number(v.m)).values[vending_machine::kNeeds].truth & his) != 0; }, 1));
                // One way to the host, one from him, and the frames in between.
                CHECK_MSG(v.net.now - from < (who ? 2 : 1) * 0.0625 + 0.06, "player %d stands there with his head %.1f m away, and player 2 hears of it after %.2f s", who, double(far), v.net.now - from);
                v.walks_away(who);
            }
        }
}

/// Alone the game keeps them for a quarter of a second by its own clock, which is longer in slow motion. With others there comes half a second for the word of somebody who steps up
/// in that time.
TEST(World_Vendo_SlowMotion_TheyStayNoShorterThanAlone) {
    for (const double speed : {1.0, 0.5, 0.25, 0.1})
        for (const int who : {0, 1}) {
            Machines v(1, true, 0.05);
            v.press(0, Screen::kShop);
            v.run(2);
            v.each([&](Machine& p) { p.level.speed = speed; });
            v.walks_away(1 - who);
            v.run(2);
            v.walks_away(who);
            const double from = v.net.now, alone = 0.25 / speed;
            CHECK(v.until([&] { return !v.at_machine(who).tray.open; }, alone + 1));
            CHECK_MSG(v.net.now - from > alone + 0.45 && v.net.now - from < alone + 0.6, "at speed %.2f the tray of player %d goes in after %.2f s, alone after %.2f", speed, who, v.net.now - from, alone);
        }
}

namespace {

/// The box before the machine in which the game switches the screen on, and off again when the head is a metre outside of it (UIVolume). Here only the way straight away
/// from the machine: its far side is 3.22 m before it.
struct ScreensBox {
    static constexpr double kFarSide = 3.22, kSlack = 1;
    bool on = false;
    bool head(double before_it) { return on = on ? before_it < kFarSide + kSlack : before_it <= kFarSide; }
};

/// How somebody's head moves about a place: to and fro, or by itself like that of somebody who stands.
struct Head {
    double about = 1, by = 0, period = 1, phase = 0;
    bool wanders = false;
    double off = 0;
    double where(double now, std::mt19937& random) {
        if (!wanders) return about + by * std::sin(6.2832 * (now / period + phase));
        off += std::normal_distribution<double>(0, by / 12)(random) - off / 200;
        return about + off;
    }
};

}  // namespace

/// Somebody stands at the machine and does what he likes there. The others stand exactly where the game switches the screen on, or off, or where this machine begins to look at
/// it seldom (10 m); their heads sway, or they walk to and fro over all of it. Lid and tray are out for all of them as long as they are for him, in every single frame.
TEST(World_Vendo_Model_OnTheEdge_WhoeverStandsThereHasThemOutForAll) {
    int frames = 0, switched = 0;
    for (u32 seed = 1; seed <= u32(std::atoi(testing::option("seeds", kSlowBuild ? "4" : "120"))); seed++) {
        std::mt19937 random(seed);
        const auto pick = [&](int n) { return int(random() % u32(n)); };
        const auto real = [&](double lo, double hi) { return lo + (hi - lo) * std::uniform_real_distribution<double>(0, 1)(random); };
        const int guests = 1 + pick(3), stays = pick(guests + 1);
        const double way = pick(3) ? 0.05 : 0.09;
        Machines v(guests, pick(2) == 0, way, seed);
        v.net.quality.loss = pick(2) ? 0.02 : 0;
        const int beside = v.host().level.all(Class::VendingMachine).back();
        const Vec3 at = v.at_machine(0).found.at;
        std::array<ScreensBox, 4> box;
        std::array<Head, 4> heads;
        std::array<double, 4> flips{};
        const auto moves = [&](int p) {
            Head& h = heads[size_t(p)];
            h = {.about = std::array{3.22, 4.22, 3.72, 10.0, 3.22}[size_t(pick(5))], .by = std::array{0.01, 0.03, 0.1, 0.3, 1.2}[size_t(pick(5))], .period = std::exp(real(std::log(0.05), std::log(5.0))), .phase = real(0, 1), .wanders = pick(3) == 0};
            // More than any head can do: at whatever rhythm, without the metre between on and off.
            flips[size_t(p)] = pick(4) ? 0 : std::exp(real(std::log(0.05), std::log(5.0)));
        };
        for (int p = 0; p <= guests; p++) moves(p);
        int app = pick(2) ? Screen::kShop : Screen::kRecycler;
        v.press(stays, app);
        v.run(1.5);
        double steady_since = v.net.now;
        for (int n = 0; n < 12; n++) {
            const int p = pick(guests + 1);
            if (p != stays) moves(p);
            if (pick(3) == 0) {
                app = app == Screen::kShop ? Screen::kRecycler : Screen::kShop;
                v.press(stays, app);
                steady_since = v.net.now;
            }
            if (pick(4) == 0) v.lay(true, u64(n) + 50);
            else if (pick(3) == 0) v.each([&](Machine& all) { all.level.things[size_t(v.m)].tray.in_it.clear(); });
            for (int k = int(real(0.5, 8) / Party::kFrame); k > 0; k--) {
                for (int q = 0; q <= guests; q++) {
                    if (q == stays) continue;
                    MadeUp& level = v.at(q).level;
                    const double d = heads[size_t(q)].where(v.net.now, random);
                    const bool before = box[size_t(q)].on, on = box[size_t(q)].head(d);
                    const double f = flips[size_t(q)];
                    const bool is = f > 0 ? std::fmod(v.net.now, f) < f / 2 : on;
                    level.head_at = at + Vec3{0, 0, float(d)};
                    level.stands_at = is ? v.m : -1;
                    level.also_at = is && seed % 3 == 0 ? beside : -1;
                    switched += before != on;
                }
                v.frame();
                frames++;
                // His word is on its way, a packet can be lost, and they take half a second to move, twice when they have to turn round.
                if (v.net.now - steady_since < 2.4) continue;
                const bool tray = app == Screen::kShop;
                v.each([&](Machine& all) {
                    const Thing& one = all.level.things[size_t(v.m)];
                    CHECK_MSG((tray ? one.tray.open && one.tray.at == 1 : one.lid.open && one.lid.at == 1), "seed %u, deed %d: player %d stands there and has the %s out, and for player %d it is not. %s", seed, n,
                              stays, tray ? "tray" : "lid", int(all.id), all.world.why_there(all.number(v.m)).c_str());
                });
                if (testing::failures()) return;
            }
        }
    }
    std::printf("    %.0f minutes, %d times a screen went on or off by where a head was\n", frames / 72.0 / 60, switched);
}

/// All of them on the edge, in step or not, and nobody else there: how long are lid and tray not alike? In a third of the evenings it is the edge of the hub, where the game asks
/// ten times a second how far the feet are, and the heads are further than 10 m from the machine.
TEST(World_Vendo_Model_OnTheEdge_AllOfThem) {
    std::map<std::string, std::pair<double, u32>> longest;
    int frames = 0;
    for (u32 seed = 1; seed <= u32(std::atoi(testing::option("seeds", kSlowBuild ? "4" : "120"))); seed++) {
        std::mt19937 random(seed);
        const auto pick = [&](int n) { return int(random() % u32(n)); };
        const auto real = [&](double lo, double hi) { return lo + (hi - lo) * std::uniform_real_distribution<double>(0, 1)(random); };
        const int guests = 1 + pick(3);
        const double way = pick(3) ? 0.05 : 0.09;
        const bool ten = seed % 3 == 0;
        Machines v(guests, ten || pick(2) == 0, way, seed);
        v.net.quality.loss = pick(2) ? 0.02 : 0;
        const Vec3 at = v.at_machine(0).found.at;
        const bool any_rhythm = ten || pick(2) == 0;  // without the metre between on and off
        std::array<ScreensBox, 4> box;
        std::array<Head, 4> heads;
        std::array<double, 4> flips{}, share{};
        v.press(pick(guests + 1), pick(2) ? Screen::kShop : Screen::kRecycler);
        v.run(2);
        for (int n = 0; n < 6; n++) {
            const double together = std::exp(real(std::log(0.05), std::log(5.0)));
            double fastest = 9;
            for (int p = 0; p <= guests; p++) {
                const double period = pick(2) ? together : std::exp(real(std::log(0.05), std::log(ten ? 8.0 : 5.0)));
                heads[size_t(p)] = {.about = 3.72, .by = std::array{0.3, 0.6, 1.2}[size_t(pick(3))], .period = std::max(period, 0.6), .phase = pick(2) ? 0 : real(0, 1), .wanders = pick(5) == 0};
                flips[size_t(p)] = period, share[size_t(p)] = ten ? real(0.1, 0.8) : 0.5;
                fastest = std::min(fastest, any_rhythm ? period : heads[size_t(p)].period);
            }
            double since = -1;
            for (int k = int(real(3, 12) / Party::kFrame); k > 0; k--) {
                for (int q = 0; q <= guests; q++) {
                    const double d = heads[size_t(q)].where(v.net.now, random), f = flips[size_t(q)];
                    const bool on = box[size_t(q)].head(d);
                    v.at(q).level.head_at = at + Vec3{0, 0, ten ? 10.13f : float(d)};
                    if (ten && k % 7 != q) continue;
                    v.at(q).level.stands_at = (any_rhythm ? std::fmod(v.net.now + heads[size_t(q)].phase * f, f) < f * share[size_t(q)] : on) ? v.m : -1;
                }
                v.frame();
                frames++;
                const Thing& his = v.at_machine(0);
                if (v.trays(his.tray.open) && v.lids(his.lid.open)) since = -1;
                else if (since < 0) since = v.net.now;
                else {
                    auto& [most, by] = longest[std::string(ten ? "at 10 m" : any_rhythm ? "any rhythm" : "by where a head is") + (fastest < 0.25 ? ", below 0.25 s" : fastest < 0.5 ? ", 0.25 to 0.5 s" : fastest < 1 ? ", 0.5 to 1 s" : ", above 1 s")];
                    if (v.net.now - since > most) most = v.net.now - since, by = seed;
                }
            }
            // Then they stand still, and it is alike.
            for (int q = 0; q <= guests; q++) v.at(q).level.stands_at = pick(2) ? v.m : -1;
            v.run(1.5);
            v.quiet("they stand still");
            if (testing::failures()) return void(std::printf("    seed %u\n", seed));
        }
    }
    for (const auto& [how, most] : longest) {
        std::printf("    %s: not alike for %.2f s at most (seed %u)\n", how.c_str(), most.first, most.second);
        CHECK(most.first < 0.8);  // the way of a word, and half a second in which they move
    }
    std::printf("    %.0f minutes\n", frames / 72.0 / 60);
}

/// All of them on the edge, and each presses what he likes while his screen is on. It comes on with the page that it had: nobody is to take that for a press. What is open for all
/// is what somebody has pressed, for as long as nobody presses anything else, and lid and tray go by it on every machine while one of them stays.
TEST(World_Vendo_Model_OnTheEdge_EverybodyPresses) {
    int presses = 0, looks = 0;
    for (u32 seed = 1; seed <= u32(std::atoi(testing::option("seeds", kSlowBuild ? "3" : "60"))); seed++) {
        std::mt19937 random(seed);
        const auto pick = [&](int n) { return int(random() % u32(n)); };
        const auto real = [&](double lo, double hi) { return lo + (hi - lo) * std::uniform_real_distribution<double>(0, 1)(random); };
        const int guests = 1 + pick(3), stays = pick(guests + 2) - 1;  // -1: nobody
        Machines v(guests, pick(2) == 0, pick(2) ? 0.05 : 0.09, seed);
        v.net.quality.loss = pick(2) ? 0.02 : 0;
        const auto believed = [&](int p) { return int(v.at(p).world.props().believed(v.at(p).number(v.m), vending_machine::kApp)); };
        std::array<double, 4> period{}, phase{}, share{};
        const auto moves = [&](int p) {
            period[size_t(p)] = std::exp(real(std::log(0.05), std::log(6.0))), phase[size_t(p)] = real(0, 1), share[size_t(p)] = real(0.05, 0.95);
            v.at(p).level.head_at = v.at_machine(p).found.at + Vec3{0, 0, std::array{1.0f, 5.0f, 9.99f, 10.13f}[size_t(pick(4))]};
        };
        for (int p = 0; p <= guests; p++) moves(p);
        double last = v.net.now, next = v.net.now + 1;
        std::set<int> pressed{Screen::kHome};
        for (int k = 0; k < 72 * 60; k++) {
            for (int p = 0; p <= guests; p++) v.at(p).level.stand_before(p == stays || std::fmod(v.net.now / period[size_t(p)] + phase[size_t(p)], 1.0) < share[size_t(p)] ? v.m : -1);
            v.frame();
            if (v.net.now >= next) {
                const int p = pick(guests + 1), how = pick(6);
                if (Screen& s = v.screen(p); s.on && s.started) {
                    const int page = s.now, before = s.page().app;
                    if (v.net.now - last > 1.5) pressed.clear();
                    pressed.insert(believed(0));
                    if (how == 0) v.at(p).level.press_home(v.m);
                    else if (how < 3) v.at(p).level.press_way(v.m, how == 2);
                    else v.press(p, pick(2) ? Screen::kShop : Screen::kRecycler);
                    pressed.insert(before), pressed.insert(s.page().app);
                    if (page != s.now) last = v.net.now, presses++;
                }
                next = v.net.now + (pick(3) ? real(0.02, 0.5) : real(1, 7));
                if (pick(3) == 0) moves(pick(guests + 1));
            }
            if (v.net.now - last < 2.4) continue;
            looks++;
            const int app = believed(0);
            CHECK_MSG(pressed.contains(app), "seed %u at %.1f: app %d is open, and nobody has pressed it", seed, v.net.now, app);
            for (int p = 0; p <= guests; p++) {
                const Thing& it = v.at_machine(p);
                CHECK_MSG(believed(p) == app, "seed %u at %.1f: for player %d app %d is open, for the host %d", seed, v.net.now, p, believed(p), app);
                if (stays >= 0) CHECK_MSG(it.tray.open == (app == Screen::kShop) && it.lid.open == (app == Screen::kRecycler), "seed %u at %.1f: player %d stays, and for player %d lid and tray are wrong. %s", seed,
                                          v.net.now, stays, p, v.at(p).world.why_there(v.at(p).number(v.m)).c_str());
            }
            if (testing::failures()) return;
        }
        v.each([&](Machine& p) { p.level.stand_before(pick(2) ? v.m : -1); });
        v.run(2);
        v.quiet("they stand still");
    }
    std::printf("    %d presses, looked at in %d quiet frames\n", presses, looks);
}

// ---- who comes, goes, falls silent, switches this off

TEST(World_Vendo_WhoComesLater) {
    for (bool hub : {false, true}) {
        Machines v(1, hub);
        v.press(1, Screen::kRecycler);
        v.quiet("before");
        v.join(2).hub = hub;
        REQUIRE(v.everybody_plays());
        CHECK(v.at_machine(2).lid.open);
        v.comes(2);
        v.run(0.5);
        v.quiet("somebody has come");
        CHECK_EQ(v.app(2), Screen::kRecycler);
        CHECK_EQ(v.screen(2).last(), Screen::kHome);
    }
}

// Nothing is heard of him for a while: a hitch of his game, his network, his headset off. On his own machine it is open, and for everybody else he stands before it.
TEST(World_Vendo_WhoFallsSilentStillStandsThere) {
    for (const bool tray : {true, false})
        for (const int who : {1, 2}) {
            Machines v(2);
            const int other = 3 - who;
            const auto out = [&](int p) { return tray ? v.at_machine(p).tray.open : v.at_machine(p).lid.open; };
            v.press(who, tray ? Screen::kShop : Screen::kRecycler);
            REQUIRE(v.until([&] { return out(0) && out(1) && out(2); }, 0.5));
            v.walks_away(0);
            v.walks_away(other);
            v.run(1);
            v.net.outage(PeerId(who), 7);
            for (int i = 0; i < 80; i++) {
                v.run(0.1);
                CHECK_MSG(out(0) && out(other) && out(who), "%.1f s after player %d fell silent it is %d for the host, %d for the other one and %d for himself", 0.1 * (i + 1), who, out(0), out(other), out(who));
            }
            v.quiet("he is back");
            // The next time he goes away while nobody hears him. That is known when he is heard again.
            v.net.outage(PeerId(who), 5);
            v.run(0.2);
            v.walks_away(who);
            v.run(3.5);
            CHECK(out(0) && out(other));
            CHECK(v.until([&] { return !out(0) && !out(1) && !out(2); }, 4));
            v.quiet("he is back once more");
        }
}

// Something of his lies in it, and nothing is heard of him any more. What the others take away he cannot say: it goes by what they see themselves.
TEST(World_Vendo_WhoIsSilentHoldsNothingThatHasGone) {
    for (const bool tray : {true, false}) {
        Machines v(2);
        const auto out = [&](int p) { return tray ? v.at_machine(p).tray.open : v.at_machine(p).lid.open; };
        v.press(1, tray ? Screen::kShop : Screen::kRecycler);
        REQUIRE(v.until([&] { return out(0) && out(1) && out(2); }, 0.5));
        v.run(0.6);
        v.lay(tray, 9);
        v.run(1);
        v.net.outage(PeerId(1), 40);
        v.run(4);
        v.press(0, Screen::kHome);
        v.walks_away(2);
        v.run(3);
        // It lies there for the others too, so it stays open.
        CHECK(out(0) && out(2));
        for (int p : {0, 2}) (tray ? v.at_machine(p).tray : v.at_machine(p).lid).in_it.clear();
        CHECK_MSG(v.until([&] { return !out(0) && !out(2); }, 1.5), "nothing lies in it, home is open, and the %s is still out for the host (%d) or player 2 (%d)", tray ? "tray" : "lid", out(0), out(2));
        // Whoever opens it again has it open: the silent one still stands there.
        v.press(0, tray ? Screen::kShop : Screen::kRecycler);
        v.run(0.5);
        v.walks_away(0);
        v.run(2);
        CHECK(out(0) && out(2));
        // On his own machine it has lain there all the time. He is heard again, and then he sees that it has gone.
        CHECK(v.until([&] { return !v.host().registry->silent(PeerId(1)); }, 40));
        v.at_machine(1).tray.in_it.clear(), v.at_machine(1).lid.in_it.clear();
        v.quiet("he is heard again");
        CHECK(out(0) && out(1) && out(2));
        v.walks_away(1);
        CHECK(v.until([&] { return !out(0) && !out(1) && !out(2); }, 1.5));
    }
}

TEST(World_Vendo_WhoLeavesNeedsNothing) {
    for (const bool silent_before : {false, true}) {
        Machines v(2);
        v.press(1, Screen::kShop);
        REQUIRE(v.until([&] { return v.trays(true); }, 0.5));
        v.at_machine(1).tray.in_it.insert(5);
        v.run(0.3);
        v.walks_away(0);
        v.walks_away(2);
        v.run(1);
        CHECK(v.at_machine(0).tray.open && v.at_machine(2).tray.open);
        if (silent_before) {
            v.net.outage(1, 60);
            v.run(6);
            CHECK(v.at_machine(0).tray.open && v.at_machine(2).tray.open);
        }
        v.leave(1);
        CHECK(v.until([&] { return v.trays(false); }, 3));
    }
}

TEST(World_Vendo_SwitchedOffAtAGuest) {
    Machines v(2);
    v.press(1, Screen::kShop);
    v.quiet("before");
    v.walks_away(0);
    v.walks_away(2);
    v.run(1);
    CHECK(v.trays(true));
    v.at(1).switch_off();
    CHECK(v.until([&] { return !v.at_machine(0).tray.open && !v.at_machine(2).tray.open; }, 1.2));
    v.comes(0);
    v.comes(2);
    v.run(0.5);
    v.press(2, 3);
    v.run(1);
    CHECK_EQ(v.app(1), Screen::kShop);  // his own now
    v.at(1).level.press_home(v.m);
    v.run(0.5);
    CHECK_EQ(v.app(0), 3);
    v.at(1).switch_on();
    CHECK(v.until([&] { return v.app(1) == 3; }, 2));
    v.quiet("on again");
}

TEST(World_Vendo_SwitchedOffAtTheHost) {
    Machines v(2);
    v.press(1, Screen::kShop);
    v.quiet("before");
    v.host().switch_off();
    v.run(1);
    v.press(1, 3);
    v.press(2, 4);
    v.run(1);
    CHECK_EQ(v.app(1), 3);
    CHECK_EQ(v.app(2), 4);
    CHECK_EQ(v.app(0), Screen::kShop);
    CHECK(!v.at_machine(1).tray.open);
    v.host().switch_on();
    CHECK(v.until([&] { return v.app(1) == Screen::kShop && v.app(2) == Screen::kShop; }, 3));
    v.quiet("on again");
}

TEST(World_Vendo_ComesBackAfterALostConnection) {
    Machines v(2);
    v.press(1, 3);
    v.quiet("before");
    v.throw_out(1);
    v.press(1, Screen::kShop, 42);  // his own by now
    v.press(2, Screen::kRecycler);
    v.run(1);
    CHECK_EQ(v.app(1), Screen::kShop);
    v.comes_back(1, 1);
    REQUIRE(v.everybody_plays());
    v.comes(1);
    v.run(1);
    v.quiet("he is back");
    CHECK_EQ(v.app(1), Screen::kRecycler);
    CHECK(v.lids(true) && v.trays(false));
}

TEST(World_Vendo_TheSessionEnds_EverybodyKeepsHisScreen) {
    Machines v(1);
    v.press(0, Screen::kShop);
    v.quiet("before");
    v.throw_out(1);
    v.run(0.5);
    CHECK_EQ(v.app(1), Screen::kShop);
    CHECK(v.at_machine(1).tray.open);  // the game's own hold is back: his page is open
    v.at(1).level.press_home(v.m);
    v.run(1.5);
    CHECK(!v.at_machine(1).tray.open);
    CHECK_EQ(v.app(0), Screen::kShop);
}
