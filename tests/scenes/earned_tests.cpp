// What somebody has earned in a level, what he has sent off by tube and his score, when he is taken out of it before its end. And the time that stands in
// everybody's results.
#include "party.hpp"

using namespace made_up;

namespace {

run::Exit to_level(int stage) { return {.to_hub = false, .stage = {0, stage}}; }
constexpr run::Exit kToHub{.to_hub = true};
constexpr const char* kHome = "What you have sent off by tube is in your stash.";

void into_a_level(Party& p, bool campaign = true) {
    p.open_with_everybody();
    REQUIRE_MSG(p.until(20, [&] { return p.all_ready(); }), "in the hub:%s", p.describe().c_str());
    p.host().game.start_run(new_run(p.random, campaign));
    p.run(2);
    REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }), "in the level:%s", p.describe().c_str());
}
void to_the_scoreboard(Party& p, const run::Exit& exit) {
    for (auto& m : p.all)
        if (m->in_session() && m->game.level == LevelState::Playing) m->game.walk_to_exit();
    p.run(0.3);
    p.host().game.pull_exit(exit);
    REQUIRE_MSG(p.until(30, [&] { return p.host().game.kind() == Kind::Scoreboard && p.all_together(); }), "to the scoreboard:%s", p.describe().c_str());
}
/// He strikes somebody down and sends something off.
void earns(Party& p, int who, int thing, int points) {
    Game& g = p[who].game;
    g.scores(points);
    g.pick_up(thing);
    g.put_into_tube(thing);
    g.pull_tube_lever();
    REQUIRE(p.until(5, [&] { return g.earned && g.earned->loot.count(thing); }));
}
/// His network is gone, and the mod looks for the way back.
void is_cut_off(Party& p, int who, double seconds = 5) {
    p[who].game.coming_back = true;
    p.net.lose(rep::PeerId(who));
    p.run(seconds);
    REQUIRE(!p[who].in_session() && p[who].game.kind() == Kind::Facility);
}
void is_back(Party& p, int who) {
    p[who].game.coming_back = false;
    p.join(who);
}
bool at_home(Party& p, int who) { return p[who].game.scene == kHub && p[who].game.in_control(); }
int times(const Game& g, const char* text) { return int(std::count(g.said.begin(), g.said.end(), text)); }
const Results& results(Machine& m, int stage = 0) { return m.game.run->results.at({0, stage}); }

}  // namespace

TEST(Earned_BackInTheSameLevel) {
    // Twice: what he had brought along the first time comes along the second time too.
    Party p(2, 71);
    into_a_level(p);
    Game& g = p[1].game;
    earns(p, 1, 20, 30);
    for (int i = 0; i < 2; i++) {
        const u32 visit = g.visit;
        is_cut_off(p, 1);
        is_back(p, 1);
        REQUIRE_MSG(p.until(60, [&] { return g.visit > visit && p.all_ready(); }), "%s", p.describe().c_str());
        CHECK_MSG(g.earned->loot == std::set<int>{20} && g.earned->points == 30 + 5 * i, "he goes on with %d things and %d points", int(g.earned->loot.size()), g.earned->points);
        CHECK(g.stash.empty() && g.points == 0);
        g.scores(5);
    }
    earns(p, 1, 21, 0);  // the new level has a tube of its own
    to_the_scoreboard(p, to_level(1));
    CHECK_EQ(results(p[1]).earned->points, 40);
    CHECK(g.stash == (std::set<int>{20, 21}));
    CHECK_EQ(g.points, 40);
    CHECK_EQ(times(g, kHome), 0);
    p.check_no_mistakes();
}

TEST(Earned_NotBackInTheSameLevel) {
    enum Case { HostIsLost, HostLeaves, HeLeaves, HostGoesHome, HostIsFurtherOn, HostBeginsAnew };
    for (const Case when : {HostIsLost, HostLeaves, HeLeaves, HostGoesHome, HostIsFurtherOn, HostBeginsAnew}) {
        Party p(3, 72);
        into_a_level(p);
        Game& g = p[1].game;
        earns(p, 1, 20, 30);
        p.host().game.scores(100);
        const auto further = [&] {
            p.host().game.walk_to_exit(), p[2].game.walk_to_exit();
            p.run(0.3);
            p.host().game.pull_exit(to_level(1));
            REQUIRE(p.until(30, [&] { return p.host().game.kind() == Kind::Scoreboard && p.all_together(); }));
            p.host().game.press(when == HostIsFurtherOn ? Game::Button::Continue : Game::Button::Restart);
            REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
        };
        switch (when) {
            case HostIsLost:
                is_cut_off(p, 1);
                CHECK(g.stash.empty());  // it is not said yet that he does not get back in
                p.give_up(1);
                break;
            case HostLeaves: p.leave(0); break;
            case HeLeaves: p.leave(1); break;
            case HostGoesHome: p.host().game.press_menu(kHub); break;
            case HostIsFurtherOn:
            case HostBeginsAnew:
                is_cut_off(p, 1);
                further();
                is_back(p, 1);
                break;
        }
        const auto there = [&] { return when >= HostIsFurtherOn ? p.together(1) && g.in_control() : at_home(p, 1); };
        REQUIRE_MSG(p.until(60, there), "%d:%s", int(when), p.describe().c_str());
        p.run(3);
        CHECK_MSG(g.stash == std::set<int>{20} && g.points == 30, "%d: %d things in his stash, %d points", int(when), int(g.stash.size()), g.points);
        CHECK_EQ(times(g, kHome), 1);
        if (when >= HostIsFurtherOn) CHECK(g.earned->loot.empty() && g.earned->points == 0);  // that is another level
        // The host has his own: he has chosen himself to go home, or plays on.
        if (when < HostIsFurtherOn) CHECK(p.host().game.points == 0 && p.host().game.stash.empty());
        if (when == HeLeaves) {
            // He comes back into the level out of which he has gone home. It is his already, and he begins with nothing.
            p.join(1);
            REQUIRE_MSG(p.until(60, [&] { return p.all_ready(); }), "%s", p.describe().c_str());
            CHECK(g.kind() == Kind::Facility && g.earned->loot.empty() && g.earned->points == 0);
            to_the_scoreboard(p, to_level(1));
            CHECK(g.stash == std::set<int>{20} && g.points == 30);
        }
        p.check_no_mistakes();
    }
}

TEST(Earned_WhatIsStillInHisTube) {
    // Nobody has asked him whether he wants to go. What is in the tube is sent off, and what is on its way arrives.
    for (const bool pulled : {false, true})
        for (const bool home : {false, true}) {
            Party p(2, 73);
            into_a_level(p);
            Game& g = p[1].game;
            g.pick_up(20);
            g.put_into_tube(20);
            p.run(0.2);
            is_cut_off(p, 1);
            if (pulled) g.pull_tube_lever();
            const u32 visit = g.visit;
            home ? p.give_up(1) : is_back(p, 1);
            REQUIRE_MSG(p.until(60, [&] { return home ? at_home(p, 1) : g.visit > visit && p.all_ready(); }), "%s", p.describe().c_str());
            p.run(1);
            CHECK_MSG((home ? g.stash : g.earned->loot) == std::set<int>{20}, "%s, %s: it is gone", pulled ? "on its way" : "in the tube", home ? "home" : "back");
            p.check_no_mistakes();
        }
}

TEST(Earned_HeDoesNotWaitForAHostWhoIsLookedFor) {
    // He goes home by his own menu. To the main menu it is as alone.
    for (const bool to_the_hub : {false, true}) {
        Party p(2, 74);
        into_a_level(p);
        Game& g = p[1].game;
        earns(p, 1, 20, 30);
        is_cut_off(p, 1);
        g.press_menu(to_the_hub ? kHub : kStart);
        REQUIRE(p.until(10, [&] { return g.scene == (to_the_hub ? kHub : kStart) && !g.loading(); }));
        p.run(3);
        CHECK_EQ(g.stash.count(20), size_t(to_the_hub));
        CHECK_EQ(g.points, to_the_hub ? 30 : 0);
        p.check_no_mistakes();
    }
}

TEST(Earned_TheLevelEndsWhileHeIsAway) {
    // He still stands in it, so he goes through its end himself, and the game gives him what is his: also when the run was lost.
    for (const bool lost : {false, true}) {
        Party p(2, 75);
        into_a_level(p);
        Game& g = p[1].game;
        earns(p, 1, 20, 30);
        is_cut_off(p, 1);
        if (lost) p.host().game.die();
        else p.host().game.walk_to_exit(), p.host().game.pull_exit(to_level(1));
        REQUIRE(p.until(20, [&] { return p.host().game.kind() == Kind::Scoreboard && !p.host().game.loading(); }));
        is_back(p, 1);
        REQUIRE_MSG(p.until(60, [&] { return p.all_together(); }), "%s", p.describe().c_str());
        p.run(3);
        CHECK(results(p[1]).lost == lost && results(p[1]).time == results(p.host()).time && !results(p[1]).alarm);
        CHECK(g.stash == std::set<int>{20} && g.points == 30);
        CHECK_EQ(times(g, kHome), 0);
        p.check_no_mistakes();
    }
}

TEST(Earned_SomethingComesInBetween) {
    // On the way back into his level: the host is lost again, for good; the game drops the way; the feature is switched off and on.
    enum Case { LostAgain, Dropped, SwitchedOff };
    for (const Case what : {LostAgain, Dropped, SwitchedOff})
        for (const double later : {0.0, 0.5, 2.0, 4.0}) {
            Party p(2, 76);
            into_a_level(p);
            Game& g = p[1].game;
            earns(p, 1, 20, 30);
            is_cut_off(p, 1);
            const u32 visit = g.visit;
            g.drops_next = what == Dropped;
            is_back(p, 1);
            REQUIRE(p.until(20, [&] { return what == Dropped ? g.dropped > 0 : g.loading(); }));
            p.run(later);
            if (what == LostAgain) p.leave(0);
            if (what == SwitchedOff) p.switch_off(1), p.run(0.3), p.switch_on(1);
            const auto back = [&] { return what == LostAgain ? at_home(p, 1) : g.visit > visit && p.all_ready(); };
            REQUIRE_MSG(p.until(60, back), "%d, %.1f s:%s", int(what), later, p.describe().c_str());
            p.run(3);
            const bool his = g.stash.count(20) != 0;
            CHECK_MSG(his != (g.earned && g.earned->loot.count(20)), "%d, %.1f s: his thing is %s", int(what), later, his ? "there twice" : "nowhere");
            CHECK_EQ(g.points + (g.earned ? g.earned->points : 0), 30);
            if (what != SwitchedOff) CHECK_EQ(his, what == LostAgain);
            p.check_no_mistakes();
        }
}

/// The feature is off while the host goes somewhere else, and on again when he is there. He is still in the host's level: what he has earned comes along, once, also when the
/// game drops the way, and so does what is in his tube.
TEST(Earned_SwitchedOffWhileTheHostGoesOn) {
    for (const bool drops : {false, true})
        for (const bool in_the_tube : {false, true}) {
            Party p(2, 78);
            into_a_level(p);
            Game& g = p[1].game;
            if (in_the_tube) g.scores(30), g.pick_up(20), g.put_into_tube(20), p.run(0.2);
            else earns(p, 1, 20, 30);
            p.switch_off(1);
            p.run(0.5);
            p.host().game.press_menu(kHub);
            REQUIRE(p.until(30, [&] { return at_home(p, 0); }));
            g.drops_next = drops;
            p.switch_on(1);
            REQUIRE_MSG(p.until(60, [&] { return at_home(p, 1); }), "%s", p.describe().c_str());
            p.run(3);
            CHECK_EQ(g.dropped, int(drops));
            CHECK_MSG(g.stash == std::set<int>{20} && g.points == 30, "dropped %d, in the tube %d: %d things in his stash, %d points", drops, in_the_tube, int(g.stash.size()), g.points);
            CHECK_EQ(times(g, kHome), 1);
            p.check_no_mistakes();
        }
}

namespace {

/// In how many places it is, and how many points he has: in the level where he stands, and for good.
int places(const Game& g, int thing) { return int(g.stash.count(thing)) + (g.kind() == Kind::Facility && g.earned ? int(g.earned->loot.count(thing)) : 0); }
int points(const Game& g) { return g.points + (g.kind() == Kind::Facility && g.earned ? g.earned->points : 0); }

}  // namespace

/// The level ends for the host while he loads back into it.
TEST(Earned_TheLevelEndsOnHisWayBack) {
    for (const bool lost : {false, true})
        for (const bool anew : {false, true})
            for (double later = 0; later < 14; later += 2)
                for (const double at_the_results : {0.2, 5.0}) {
                    Party p(2, 500 + u64(later * 10));
                    into_a_level(p);
                    Game &g = p[1].game, &h = p.host().game;
                    earns(p, 1, 20, 30);
                    is_cut_off(p, 1);
                    is_back(p, 1);
                    REQUIRE(p.until(30, [&] { return g.loading(); }));
                    p.run(later);
                    const auto everybody_dies = [&] {
                        for (auto& m : p.all)
                            if (m->in_session() && m->game.level == LevelState::Playing && m->game.in_control()) m->game.die();
                    };
                    if (!lost) {
                        for (auto& m : p.all)
                            if (m->in_session()) m->game.walk_to_exit();
                        p.run(0.3);
                        h.pull_exit(to_level(1));
                    }
                    REQUIRE_MSG(p.until(120, [&] { if (lost) everybody_dies(); return h.kind() == Kind::Scoreboard && !h.loading(); }), "%s", p.describe().c_str());
                    p.run(at_the_results);
                    h.press(anew ? Game::Button::Restart : lost ? Game::Button::ExitToHub : Game::Button::Continue);
                    p.run(60);
                    CHECK_MSG(places(g, 20) == 1 && points(g) == 30, "lost %d, anew %d, %.0f s later, %.1f s at the results: in %d places, %d points%s", lost, anew, later, at_the_results, places(g, 20), points(g),
                              p.describe().c_str());
                    p.check_no_mistakes();
                }
}

/// The connection breaks and comes back, he gives up, he leaves, the feature is switched off and on, and the game drops his way. More of it: --seeds 2000
TEST(Earned_WhateverComesInBetween) {
    const u64 seeds = u64(std::atoi(testing::option("seeds", "60")));
    for (u64 seed = 0; seed < seeds && !testing::failures(); seed++) {
        Party p(3, 7000 + seed);
        net::Random dice(seed * 77 + 5);
        into_a_level(p);
        Game& g = p[1].game;
        earns(p, 1, 20, 30);
        for (int i = 0; i < 6; i++) {
            const bool in = p[1].in_session();
            switch (dice.below(6)) {
                case 0:
                    if (in) g.coming_back = true, p.net.lose(rep::PeerId(1));
                    break;
                case 1:
                    if (!in && !g.loading() && !scene::why_no_session(g.kind(), false, true) && p.host().in_session()) is_back(p, 1);
                    break;
                case 2: p.give_up(1); break;
                case 3: g.drops_next = true; break;
                case 4:
                    if (in) p.switch_off(1), p.run(0.3), p.switch_on(1);
                    break;
                default:
                    if (in) p.leave(1);
                    break;
            }
            p.run(dice.unit() * 6);
        }
        p.give_up(1);
        p.run(30);
        CHECK_MSG(places(g, 20) == 1 && points(g) == 30, "seed %d: in %d places, %d points%s", int(seed), places(g, 20), points(g), p.describe().c_str());
        p.check_no_mistakes();
    }
}

/// Every death is paid for once, with the score that he had when he died: also when he goes home with it, comes back into the same level and dies there again. The next one
/// is still the next one of this level.
TEST(Earned_ADeathIsPaidForOnce) {
    enum Case { Back, BackTwice, LostBeforeTheWorldIsOpen, Home, HomeAndElsewhere, NewStart };
    for (const Case what : {Back, BackTwice, LostBeforeTheWorldIsOpen, Home, HomeAndElsewhere, NewStart}) {
        Party p(3, 79);
        p.host().game.knows_headset = [](rep::PeerId peer) { return u64(100 + peer); };
        into_a_level(p);
        Machine& m = p[1];
        Game& g = m.game;
        const auto dies = [&](double wait) {
            g.die();
            p.run(1);
            REQUIRE_MSG(p.until(wait + 15, [&] { return p.all_ready(); }), "%s", p.describe().c_str());
        };
        const auto comes_back = [&] {
            const u32 visit = g.visit;
            is_back(p, 1);
            REQUIRE_MSG(p.until(60, [&] { return g.visit > visit && p.all_ready(); }), "%d:%s", int(what), p.describe().c_str());
            p.run(1);
        };
        earns(p, 1, 20, 30);
        dies(10), dies(20);
        CHECK(m.core.bill() == (run::Bill{0, 2}));
        int before = 0, paid = 0;
        switch (what) {
            case BackTwice: is_cut_off(p, 1), comes_back(); [[fallthrough]];
            case Back: is_cut_off(p, 1), comes_back(); break;
            case LostBeforeTheWorldIsOpen: {
                is_cut_off(p, 1);
                const u32 visit = g.visit;
                g.coming_back = false;
                p.join(1);
                REQUIRE(p.until(60, [&] { return g.visit > visit && g.earned && g.earned->points == 30; }));
                CHECK(!m.in_world() && m.core.deaths() == 0);  // the host has not told him yet which level it is
                p.leave(1);
                REQUIRE(p.until(60, [&] { return at_home(p, 1); }));
                p.run(1);
                CHECK_EQ(g.paid_for, 3);
                comes_back();
                before = 2, paid = 3;
                break;
            }
            case HomeAndElsewhere:
            case Home:
                p.leave(1);
                REQUIRE(p.until(60, [&] { return at_home(p, 1); }));
                p.run(1);
                CHECK_EQ(g.paid_for, 3);
                if (what == HomeAndElsewhere) {
                    g.start_run(new_run(p.random, true));
                    REQUIRE(p.until(60, [&] { return g.kind() == Kind::Facility && g.in_control(); }));
                    CHECK(m.core.bill() == run::Bill{});
                    g.press_menu(kHub);
                    REQUIRE(p.until(60, [&] { return at_home(p, 1); }));
                }
                comes_back();
                before = 2, paid = 3;
                break;
            case NewStart:  // his points are gone, and with them what they had to pay for
                p.restart(1);
                g.continue_game();
                REQUIRE(p.until(20, [&] { return g.in_control(); }));
                comes_back();
                before = 2;
                break;
        }
        CHECK_MSG(m.core.deaths() == 2 && m.core.bill() == (run::Bill{before, 2}), "%d: %d deaths, %d of them before", int(what), m.core.deaths(), m.core.bill().before);
        dies(30);
        CHECK_MSG(m.core.bill() == (run::Bill{before, 3}), "%d", int(what));
        CHECK_EQ(m.core.bill().price(), before ? 3 : 6);
        to_the_scoreboard(p, to_level(1));
        CHECK_MSG(g.paid_for == paid + (before ? 3 : 6), "%d: %d are paid", int(what), g.paid_for);
        p.check_no_mistakes();
    }
}

TEST(Time_CountsFromTheBeginningOfTheLevelForEverybody) {
    for (const bool lost : {false, true}) {
        Party p(4, 77);
        p.open_session();
        p.join(1), p.join(3);
        REQUIRE(p.until(20, [&] { return p.all_ready(); }));
        p[3].game.pace.build = 15;  // he is late by himself
        p.host().game.start_run(new_run(p.random, false));
        REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }), "%s", p.describe().c_str());
        p.run(40);
        is_cut_off(p, 1);
        is_back(p, 1);
        p.join(2);
        REQUIRE_MSG(p.until(60, [&] { return p.all_ready(); }), "%s", p.describe().c_str());
        p.host().game.crush_capsule(0.5f, 8);  // the game counts its own seconds
        p.run(15);
        CHECK(p[2].game.time < p.host().game.time - 40);
        p.host().game.alarm = p[3].game.alarm = true;  // before the one has come, and while the other was away
        if (lost) {
            for (auto& m : p.all) m->game.die();
            REQUIRE_MSG(p.until(30, [&] { return p.host().game.kind() == Kind::Scoreboard && p.all_together(); }), "%s", p.describe().c_str());
        } else {
            to_the_scoreboard(p, kToHub);
        }
        const float time = results(p.host()).time;
        CHECK(time > 60);
        for (int i = 1; i < 4; i++) CHECK_MSG(results(p[i]).lost == lost && results(p[i]).time == time, "player %d has %.2f s in his results, the host %.2f", i, results(p[i]).time, time);
        for (int i = 0; i < 4; i++) CHECK_MSG(results(p[i]).alarm, "player %d knows of no alarm", i);
        p.check_no_mistakes();
    }
}
