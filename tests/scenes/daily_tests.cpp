// The daily run together: the host begins it, everybody else is taken along into the level of his day and has had his own run of it from then on. What the game
// keeps beside the run, the day, comes along. And the lever for a host who has had his run already (run/daily.hpp).
#include <algorithm>

#include "game/run/daily.hpp"
#include "real_party.hpp"

using namespace made_up;
using run::Phase;

namespace {

int reads(const Game& g) { return int(g.read_that_it_costs.size()); }
int reads_none(const Game& g) { return int(g.read_that_it_brings_nothing.size()); }

void into_the_hub(Party& p) {
    p.open_with_everybody();
    REQUIRE_MSG(p.until(20, [&] { return p.all_ready(); }), "in the hub:%s", p.describe().c_str());
}
void into_the_day(Party& p, i32 day) {
    p.host().game.start_run(new_daily(p.random, day));
    p.run(2);
    REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }), "in the level of the day:%s", p.describe().c_str());
}
void to_the_results(Party& p) {
    for (int i = 0; i < p.size(); i++)
        if (p[i].in_session()) p[i].game.walk_to_exit(true);
    p.run(0.3);
    p.host().game.pull_exit({.to_hub = true});
    REQUIRE_MSG(p.until(40, [&] { return p.host().game.kind() == Kind::Scoreboard && p.all_together(); }), "at the results:%s", p.describe().c_str());
    p.run(1);
}
void home(Party& p) {
    const bool lost = p.host().game.run->results.at({0, 0}).lost;
    p.host().game.press(lost ? Game::Button::ExitToHub : Game::Button::Continue);  // it has only one of them
    REQUIRE_MSG(p.until(40, [&] { return p.host().game.kind() == Kind::Hub && p.all_ready(); }), "at home:%s", p.describe().c_str());
}

}  // namespace

// Three of them. The two who come along have pages of their own in their hubs, and one has pulled his lever for another day.
TEST(Daily_EverybodyIsInIt) {
    Party p(3, 901);
    into_the_hub(p);
    for (int i = 0; i < 3; i++) p[i].game.pick_up(10 + i);
    p[1].game.start_run(new_daily(p.random, 4700));
    CHECK(!p[1].game.grinding() && p[1].game.day_here == 4700 && p[1].game.said.size() == 1);
    into_the_day(p, 4741);
    for (int i = 0; i < 3; i++) {
        const Game& g = p[i].game;
        CHECK(is_daily(g.run->info) && g.day_here == 4741 && g.made_for == 3 && g.layout == p.host().game.layout);
        CHECK(g.carried.empty() && g.hub_things == std::set<int>{10 + i});  // he takes nothing along, and it waits for him at home
        CHECK_EQ(reads(g), i == 0 ? 0 : 1);
        CHECK(reads_none(g) == 0 && g.without_experience.empty());
        CHECK_EQ(g.marked.size(), size_t(i == 0));  // nobody says anything to the makers' server for the others
        CHECK(g.cash == 1000 && !g.note_);
    }
    p[2].game.die();
    p.run(1);
    CHECK(p[2].core.death().dead && p[2].core.death().last);
    REQUIRE(p.until(20, [&] { return p[2].game.in_control(); }));
    CHECK(p.host().core.run_view().phase == Phase::Playing);
    to_the_results(p);
    for (int i = 0; i < 3; i++) CHECK(p[i].game.day_here == 4741 && !p[i].game.run->results.at({0, 0}).lost);
    home(p);
    for (int i = 0; i < 3; i++) CHECK(p[i].game.carried == std::set<int>{10 + i} && p[i].game.losses.empty() && !p[i].game.note_);
    p.check_no_mistakes();
}

// The host breaks a run off by her menu and begins the run of the day at once: he has two things to read, one after the other.
TEST(Daily_HeReadsFirstWhatHeHasLost) {
    Party p(2, 903);
    into_the_hub(p);
    Game& g = p[1].game;
    p.host().game.start_run(new_run(p.random, true));
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
    g.pick_up(1);
    p.host().game.press_menu(kHub);
    REQUIRE(p.until(20, [&] { return p.host().game.scene == kHub && p.host().game.in_control(); }));
    p.host().game.start_run(new_daily(p.random, 4741));
    REQUIRE_MSG(p.until(90, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }), "%s", p.describe().c_str());
    CHECK(g.carried.count(1) == 0 && g.hub_things.empty());
    REQUIRE(g.read_that_it_is_lost.size() == 1 && reads(g) == 1);
    const auto &lost = g.read_that_it_is_lost[0], &costs = g.read_that_it_costs[0];
    CHECK_MSG(lost.done - lost.up >= panel::Toasts::kRead && costs.up >= lost.done && costs.done - costs.up >= panel::Toasts::kRead && costs.where == kHub, "%.1f to %.1f, then %.1f to %.1f in %s", lost.up, lost.done,
              costs.up, costs.done, costs.where.c_str());
    p.check_no_mistakes();
}

// Before anybody takes him along he reads what it costs him, and until then he can leave: from where he stands when the host pulls her lever, when he comes later, and
// also when he is still on his way home at that moment. Once for every daily run, and for no other run.
TEST(Daily_HeReadsBeforeWhatItCostsHim) {
    Party p(3, 902);
    into_the_hub(p);
    Game &g = p[1].game, &late = p[2].game;
    p.leave(2);
    p.run(1);
    const u32 hub = g.visit;
    const size_t tubes = g.tubes.size();
    p.host().game.start_run(new_daily(p.random, 4741));
    REQUIRE(p.until(5, [&] { return p.host().game.loading(); }));
    p.run(3);
    // Nobody has ground him together with the host, and he can still leave.
    CHECK(g.tubes.size() == tubes && g.visit == hub && !g.dark() && !g.grinding() && p[1].core.step() == scene::Journey::Step::Read && reads(g) == 1 && g.read_that_it_costs[0].where == kHub && g.day_here == -1);
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
    const double waited = g.read_that_it_costs[0].done - g.read_that_it_costs[0].up;
    CHECK(waited >= panel::Toasts::kRead && waited < panel::Toasts::kRead + 0.1 && g.days_had == std::set<i32>{4741} && reads(p.host().game) == 0);
    p.join(2);
    REQUIRE(p.until(60, [&] { return p.all_ready(); }));
    CHECK(reads(late) == 1 && late.read_that_it_costs[0].where == kHub && late.day_here == 4741);
    // His connection is gone and he is back, and then his feature is switched off and on.
    p.lose(1, 0.5, true);
    p.run(3);
    p.join(1);
    REQUIRE(p.until(60, [&] { return p.all_ready(); }));
    p.switch_off(1);
    p.run(1);
    p.switch_on(1);
    REQUIRE(p.until(60, [&] { return p.all_ready(); }));
    // It is still his first run of that day: it brings him what it brings everybody.
    CHECK(reads(g) == 1 && reads_none(g) == 0 && g.without_experience.empty());
    to_the_results(p);
    // She begins the next one while he is still loading his hub: he comes out of his tube there, reads it and goes.
    g.pace.load = 6;
    p.host().game.press(Game::Button::Continue);
    REQUIRE(p.until(40, [&] { return p.host().game.kind() == Kind::Hub && p.host().game.in_control(); }));
    CHECK(g.loading() && reads(g) == 1);
    into_the_day(p, 4742);
    CHECK(reads(g) == 2 && g.read_that_it_costs[1].where == kHub && g.days_had == std::set<i32>({4741, 4742}));
    // The same day once more: there is nothing left to use up. That it brings him no experience he reads where he stands, and nobody waits for longer than a message takes.
    to_the_results(p), home(p);
    CHECK_EQ(reads_none(g), 0);
    const double pulled = p.net.now;
    p.host().game.start_run(new_daily(p.random, 4742));
    REQUIRE(p.until(5, [&] { return g.grinding(); }));
    CHECK_MSG(reads_none(g) == 1 && g.read_that_it_brings_nothing[0].where == kHub && g.read_that_it_brings_nothing[0].done > 0, "after %.1f", p.net.now - pulled);
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
    CHECK(reads(g) == 2 && g.read_that_it_brings_nothing[0].done - g.read_that_it_brings_nothing[0].up < panel::Toasts::kUp + 0.1);
    CHECK(g.without_experience.size() == 1 && late.without_experience.size() == 1);
    // Lost and back in it: he knows it.
    p.lose(1, 0.5, true);
    p.run(3);
    p.join(1);
    REQUIRE(p.until(60, [&] { return p.all_ready(); }));
    CHECK_EQ(reads_none(g), 1);
    to_the_results(p), home(p);
    p.host().game.start_run(new_run(p.random, false));
    p.run(2);
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
    CHECK(reads(g) == 2 && reads_none(g) == 1);
    p.check_no_mistakes();
}

// He is out in a level, or lies there for thirty seconds, his connection is gone, and when he is back she has begun the daily run. Nobody is left in the level in which he lies, and whoever lies there
// cannot read: he gets up in it, reads what it costs him, and comes along.
TEST(Daily_WhoLiesInALevelThatIsLongOverReadsIt) {
    for (const run::Respawns rules : {run::Respawns::None, run::Respawns::Relaxed}) {
        Party p(3, 909);
        p.host().game.rules.respawns = rules;
        into_the_hub(p);
        p.host().game.start_run(new_run(p.random, true));
        p.run(2);
        REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
        Game& g = p[1].game;
        for (int n = 1; n < (rules == run::Respawns::None ? 1 : 3); n++) {
            g.die();
            REQUIRE(p.until(40, [&] { return g.in_control(); }));
        }
        g.die();
        const double died = p.net.now;
        p.run(1);
        p.lose(1, 0.1, true);
        p.host().game.walk_to_exit(), p[2].game.walk_to_exit();
        p.run(0.3);
        p.host().game.pull_exit({.to_hub = true});
        REQUIRE(p.until(20, [&] { return p.host().game.kind() == Kind::Scoreboard && !p.host().game.loading() && p[2].in_world(); }));
        p.run(0.5);
        p.host().game.press(Game::Button::Continue);
        REQUIRE(p.until(20, [&] { return p.host().game.kind() == Kind::Hub && p.host().game.in_control(); }));
        p.host().game.start_run(new_daily(p.random, 4741));
        REQUIRE(p.until(10, [&] { return p.host().game.loading(); }));
        p.run(3);
        REQUIRE(g.dead);
        p.join(1);
        REQUIRE(p.until(5, [&] { return p[1].core.step() == scene::Journey::Step::Read; }));
        const double back = p.net.now;
        REQUIRE_MSG(p.until(6, [&] { return !g.dead; }), "%.1f s after his death:%s", p.net.now - died, p.describe().c_str());
        CHECK(p.net.now - back < 1 || p.net.now - died < 10.5);
        REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }), "%s", p.describe().c_str());
        CHECK(reads(g) >= 1 && g.read_that_it_costs.back().done > 0 && g.read_that_it_costs.back().where == kFacility && g.days_had == std::set<i32>{4741});
        CHECK(p[1].core.deaths() == 0);
        p.check_no_mistakes();
    }
}

// He joins her in her hub, and in the second in which he is ground for that she pulls the lever. He is let out where he was, reads it, and is taken along.
TEST(Daily_GroundForTheHub) {
    for (const double after : {0.1, 0.5, 0.9}) {
        Party p(2, 950);
        p.open_session();
        p.run(2);
        Game &host = p.host().game, &g = p[1].game;
        host.start_run(new_daily(p.random, 4741));
        REQUIRE(p.until(3, [&] { return host.grinding(); }));
        p.run(1 - after);
        p.join(1);
        REQUIRE(p.until(3, [&] { return g.grinding(); }));
        REQUIRE(p.until(60, [&] { return host.kind() == Kind::Facility && p.all_ready(); }));
        CHECK_MSG(reads(g) == 1 && g.read_that_it_costs[0].where == kHub && g.days_had == std::set<i32>{4741}, "%.1f s: %d", after, reads(g));
        p.check_no_mistakes();
    }
}

// He has read it, and his connection goes while he loads the level. He is back before he is let out: that level stands here already, and he must not come out into it to read the
// same once more.
TEST(Daily_LostOnTheWayThere) {
    for (const double after : {0.5, 3.0, 6.0}) {
        Party p(2, 940);
        into_the_hub(p);
        Game& g = p[1].game;
        p.host().game.start_run(new_daily(p.random, 4741));
        REQUIRE(p.until(20, [&] { return reads(g) == 1 && g.read_that_it_costs[0].done > 0 && g.loading(); }));
        p.run(after);
        REQUIRE(g.days_had.empty());
        p.lose(1, 0.2, true);
        p.run(1);
        p.join(1);
        REQUIRE(p.until(60, [&] { return p.all_ready(); }));
        CHECK_MSG(reads(g) == 1 && g.days_had == std::set<i32>{4741}, "%.1f s: %d", after, reads(g));
        p.check_no_mistakes();
    }
}

// He has read what it costs him, loses her on the way, and plays that day at home alone. When he joins her again it is a further run for him, and that he has not read yet.
TEST(Daily_HadMeanwhileAlone) {
    Party p(2, 948);
    into_the_hub(p);
    Game& g = p[1].game;
    p.host().game.start_run(new_daily(p.random, 4741));
    REQUIRE(p.until(20, [&] { return reads(g) == 1 && g.read_that_it_costs[0].done > 0; }));
    p.leave(1);
    REQUIRE(p.until(60, [&] { return g.kind() == Kind::Hub && g.in_control() && !g.grinding(); }));
    CHECK(g.days_begun.empty() && g.days_had.empty());
    g.days_begun = {4741};
    p.join(1);
    REQUIRE(p.until(60, [&] { return p.all_ready() && g.kind() == Kind::Facility; }));
    CHECK_MSG(reads(g) == 1 && reads_none(g) == 1 && g.without_experience.size() == 1, "%d", reads_none(g));
    p.check_no_mistakes();
}

// The host goes home by the menu while he is still loading that level, and begins the same day once more before he has got out of it. When it is another day by then that one costs him another run
// of his: he has not read that yet, so he is let out where he is and reads it.
TEST(Daily_BegunAnewWhileHeLoads) {
    for (const i32 next : {4741, 4742}) {
        Party p(2, 945);
        into_the_hub(p);
        Game &host = p.host().game, &g = p[1].game;
        g.pace.build = 25;
        host.start_run(new_daily(p.random, 4741));
        REQUIRE(p.until(40, [&] { return host.level == LevelState::Playing && host.in_control() && g.level == LevelState::Building; }));
        host.press_menu(kHub);
        REQUIRE(p.until(20, [&] { return host.kind() == Kind::Hub && host.in_control(); }));
        const u32 first = g.visit;
        CHECK(g.level == LevelState::Building);
        host.start_run(new_daily(p.random, next));
        REQUIRE(p.until(90, [&] { return host.kind() == Kind::Facility && host.in_control() && p.all_ready(); }));
        CHECK(g.days_had.count(next) && g.visit != first && g.day_here == next);
        const bool let_out = std::any_of(g.tubes.begin(), g.tubes.end(), [&](const Game::TubeUse& t) { return t.visit == first; });
        if (next == 4741) CHECK(reads(g) == 1 && !let_out);
        else CHECK_MSG(reads(g) >= 2 && let_out && g.read_that_it_costs.back().done > 0, "%d: he has not read what the next day costs him", reads(g));
        p.check_no_mistakes();
    }
}

// He reads it and does not want that: he stands where he stood, and his run of today is his.
TEST(Daily_HeReadsItAndLeaves) {
    Party p(2, 911);
    into_the_hub(p);
    const u32 hub = p[1].game.visit;
    p.host().game.start_run(new_daily(p.random, 4741));
    REQUIRE(p.until(10, [&] { return reads(p[1].game) == 1; }));
    p.run(panel::Toasts::kRead - 1);
    p.leave(1);
    p.run(10);
    CHECK(p[1].game.visit == hub && p[1].game.in_control() && p[1].game.days_had.empty() && p[1].game.day_here == -1 && !p[1].game.run);
    p.check_no_mistakes();
}

// Out of a sandbox and out of a level of his own he comes along too, and reads it there: his things wait for him in his hub, so he goes through that one, and nobody
// keeps him waiting there again. Also out of one that is still being built when he comes: he is let out into it, and reads it there.
TEST(Daily_HeReadsItWhereverHeIs) {
    for (int where = 0; where < 3; where++) {
        Party p(2, 912 + u64(where));
        p.open_session();
        p.run(2);
        into_the_day(p, 4741);
        Game& g = p[1].game;
        if (where == 0) g.pull_lever(kDuney, Keep::Nothing);
        else g.start_run(new_run(p.random, true));
        if (where == 2) g.pace.build = 9;
        REQUIRE(p.until(60, [&] { return g.scene == (where ? kFacility : kDuney) && (where == 2 ? g.level == LevelState::Building : g.in_control()); }));
        p.join(1);
        REQUIRE(p.until(90, [&] { return p.all_ready(); }));
        // (In the last one it is up for a moment before his tube takes him, and again when that has let him go.)
        CHECK_MSG(reads(g) == (where == 2 ? 2 : 1) && g.read_that_it_costs.back().where == (where ? kFacility : kDuney) && g.read_that_it_costs.back().done > 0, "case %d: %d", where, reads(g));
        CHECK_EQ(g.days_had, std::set<i32>{4741});
        p.check_no_mistakes();
    }
}

// She goes home by the menu a few seconds after everybody was let out, or her game is gone, and then they begin the same day once more. He has seen no end of the first one and has got
// nothing for it, and it was not his doing: he has nothing to read, and the next one brings him all of its experience. For her it is a further one, as the menu has told her.
TEST(Daily_BrokenOffByTheHost) {
    for (const bool menu : {true, false}) {
        Party p(2, 924);
        into_the_hub(p);
        Game &host = p.host().game, &g = p[1].game;
        into_the_day(p, 4741);
        p.run(5);
        if (menu) {
            host.press_menu(kHub);
        } else {
            p.restart(0);
            p.run(0.5);
            host.continue_game();
            REQUIRE(p.until(60, [&] { return host.kind() == Kind::Hub && host.in_control() && g.kind() == Kind::Hub && g.in_control(); }));
            p.open_with_everybody();
        }
        REQUIRE_MSG(p.until(60, [&] { return host.kind() == Kind::Hub && p.all_ready(); }), "at home:%s", p.describe().c_str());
        CHECK(g.experience_from.empty() && g.days_had == std::set<i32>{4741} && g.days_ended.empty());
        into_the_day(p, 4741);
        CHECK_MSG(reads(g) == 1 && reads_none(g) == 0, "%d and %d", reads(g), reads_none(g));
        to_the_results(p), home(p);
        CHECK(g.experience_from.size() == 1 && g.without_experience.empty() && host.experience_from.empty() && host.without_experience.size() == 1);
        // Now he has had it.
        into_the_day(p, 4741);
        CHECK(reads_none(g) == 1 && g.without_experience.size() == 1);
        to_the_results(p);
        CHECK_EQ(g.experience_from.size(), size_t(1));
        p.check_no_mistakes();
    }
}

// In his first run of the day his connection goes. While the mod looks for the way back he walks to the exit and goes home, and has his results. Then he is taken back into the same
// level, and everybody goes home: its experience comes once, and he reads that before.
TEST(Daily_HomeAloneAndBackInTheSameRun) {
    Party p(2, 7001);
    into_the_hub(p);
    Game& g = p[1].game;
    into_the_day(p, 4741);
    p.lose(1, 0.5, true);
    p.run(1);
    g.walk_to_exit(true);
    p.run(0.3);
    g.pull_exit({.to_hub = true});
    REQUIRE(p.until(20, [&] { return g.kind() == Kind::Scoreboard; }));
    CHECK(g.experience_from.size() == 1 && reads_none(g) == 0);
    p.run(3);
    p.join(1);
    REQUIRE(p.until(60, [&] { return p.all_ready() && g.kind() == Kind::Facility; }));
    CHECK(reads(g) == 1 && reads_none(g) == 1);
    to_the_results(p);
    CHECK(g.ended_levels == 2 && g.experience_from.size() == 1 && g.without_experience.size() == 1 && p.host().game.experience_from.size() == 1);
    p.check_no_mistakes();
}

// He goes home in the middle of his first run of the day: he has given her up while the connection was gone, or has left by the panel. Nothing is given for his points there, as alone. But
// that level still stands, and when he comes back into it he goes on with them, and with the death that they have to pay for: at its results he has all of it. Also when he has been in a run
// of his own meanwhile, or this feature was switched off and on. If he does not come back the next run of that day is his first one.
TEST(Daily_HisPointsWaitForHim) {
    enum Case { GivesUp, Leaves, Elsewhere, Unheard, OffAndOn, NextRun, kCases };
    for (int c = 0; c < kCases; c++) {
        Party p(3, 960 + u64(c));
        p.host().game.knows_headset = [](rep::PeerId peer) { return u64(100 + peer); };
        into_the_hub(p);
        Game& g = p[1].game;
        into_the_day(p, 4741);
        g.scores(30);
        if (c == Unheard) p.outage(1, 60), p.run(0.2);  // nobody hears of it but he
        g.die();
        p.run(1);
        REQUIRE(p.until(25, [&] { return c == Unheard ? g.in_control() : p.all_ready(); }));
        if (c == GivesUp) p.lose(1, 0.5, true), p.run(3), p.give_up(1);
        else p.leave(1);
        REQUIRE_MSG(p.until(60, [&] { return g.kind() == Kind::Hub && g.in_control(); }), "%d:%s", c, p.describe().c_str());
        p.run(1);
        CHECK_MSG(g.points == 0 && g.paid_for == 0 && g.experience_from.empty() && g.days_ended.empty(), "%d: %d points, %d paid", c, g.points, g.paid_for);
        if (c == Elsewhere || c == Unheard) {
            g.start_run(new_run(p.random, true));
            REQUIRE(p.until(60, [&] { return g.kind() == Kind::Facility && g.in_control(); }));
            CHECK(g.earned->points == 0 && p[1].core.bill() == run::Bill{});
            g.press_menu(kHub);
            REQUIRE(p.until(60, [&] { return g.kind() == Kind::Hub && g.in_control(); }));
        }
        if (c == OffAndOn) p.switch_off(1), p.run(0.5), p.switch_on(1);
        if (c == NextRun) {
            to_the_results(p);
            p.host().game.press(Game::Button::Continue);
            REQUIRE(p.until(40, [&] { return p.host().game.kind() == Kind::Hub && p.host().game.in_control(); }));
        }
        p.join(1);
        REQUIRE_MSG(p.until(90, [&] { return p.all_ready(); }), "%d:%s", c, p.describe().c_str());
        if (c == NextRun) into_the_day(p, 4741);
        REQUIRE(g.kind() == Kind::Facility);
        CHECK_MSG(g.earned->points == (c == NextRun ? 0 : 30) && p[1].core.bill() == (c == NextRun ? run::Bill{} : run::Bill{0, 1}), "%d: %d points, %d deaths, %d of them before", c, g.earned->points,
                  p[1].core.bill().deaths, p[1].core.bill().before);
        CHECK_MSG(reads(g) == 1 && reads_none(g) == 0, "%d: %d and %d", c, reads(g), reads_none(g));
        if (c == NextRun) g.scores(5);
        to_the_results(p);
        CHECK_MSG(g.points == (c == NextRun ? 5 : 30) && g.paid_for == int(c != NextRun) && g.experience_from.size() == 1 && g.without_experience.empty(), "%d: %d points, %d paid", c, g.points, g.paid_for);
        p.check_no_mistakes();
    }
}

// What it costs is said to nobody whom it costs nothing, or who cannot come along, and none of them is kept waiting. Whoever has had that day, in whatever way, reads that it
// brings him nothing.
TEST(Daily_WhoHasNothingToReadReadsNothing) {
    enum Case { Had, BrokenOff, Sent, BegunAlone, Lacks, WithoutRun, Shows, HadAndShows, kCases };
    for (int c = 0; c < kCases; c++) {
        Party p(2, 915 + u64(c));
        into_the_hub(p);
        Game& g = p[1].game;
        const scene::RunInfo day = new_daily(p.random, 4741);
        if (c == Had || c == HadAndShows) g.days_had = g.days_ended = {4741};
        if (c == BrokenOff) g.days_had = {4741};
        if (c == BegunAlone) g.days_begun = {4741};
        if (c == Sent) g.days_sent = {4741};
        if (c == Lacks) g.lacks = day.single.level;
        if (c == WithoutRun) g.stock_levels = true;
        if (c == Shows || c == HadAndShows) g.shows_nothing = true;  // no message comes up: he is not kept there for ever
        const double pulled = p.net.now;
        p.host().game.start_run(day);
        if (c == Lacks || c == WithoutRun) {
            REQUIRE(p.until(20, [&] { return !p[1].in_session(); }));
            CHECK(g.kind() == Kind::Hub && g.days_had.empty());
        } else {
            REQUIRE(p.until(90, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
            CHECK_MSG((p.net.now - pulled > scene::Journey::kNotRead) == (c == Shows), "case %d after %.1f", c, p.net.now - pulled);
        }
        CHECK_MSG(reads(g) == 0 && reads_none(g) == int(c == Had || c == Sent || c == BegunAlone), "case %d: %d", c, reads_none(g));
        CHECK_MSG(g.without_experience.size() == size_t(c == Had || c == Sent || c == BegunAlone || c == HadAndShows), "case %d", c);
        p.check_no_mistakes();
    }
}

// She goes home by the exit while he is still loading. His game takes him through the level in the dark, because that is the only way to the results, and he has not had his run of
// today. The next time he reads it again.
TEST(Daily_WhoOnlyPassesHasNotHadIt) {
    Party p(2, 921);
    p.open_session();
    p.run(2);
    into_the_day(p, 4741);
    p[1].game.pace.build = 9;
    p.join(1);
    REQUIRE(p.until(40, [&] { return p[1].game.kind() == Kind::Facility; }));
    CHECK(p[1].game.level == LevelState::Building && p[1].game.days_had.empty());
    p.host().game.walk_to_exit(true);
    p.run(0.3);
    p.host().game.pull_exit({.to_hub = true});
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Scoreboard && p.all_together(); }));
    CHECK(p[1].game.ended_levels == 1 && p[1].game.days_had.empty() && p.host().game.days_had == std::set<i32>{4741});
    p.run(1);
    home(p);
    into_the_day(p, 4741);
    CHECK(reads(p[1].game) == 2 && p[1].game.days_had == std::set<i32>{4741});
    p.check_no_mistakes();
}

// Who comes when it is over reads nothing: he has not seen the level, and there is nothing left of it for him.
TEST(Daily_WhoComesToItsResults) {
    Party p(2, 903);
    p.open_session();
    p.run(2);
    into_the_day(p, 4741);
    to_the_results(p);
    p.join(1);
    REQUIRE(p.until(10, [&] { return p[1].core.step() == scene::Journey::Step::Wait; }));
    p.run(3);
    CHECK(reads(p[1].game) == 0 && p[1].game.day_here == -1 && !p[1].game.run);
    home(p);
    CHECK_EQ(reads(p[1].game), 0);
    p.check_no_mistakes();
}

// Lost, given up by the menu, or the host's game is gone: nothing of it goes on, for nobody.
TEST(Daily_ThereIsNoSecondTry) {
    for (int how = 0; how < 3; how++) {
        Party p(2, 904 + u64(how));
        p.lookout = true;
        into_the_hub(p);
        into_the_day(p, 4741);
        if (how == 0) {
            for (int i = 0; i < 2; i++) p[i].game.die();
            REQUIRE(p.until(20, [&] { return p.host().game.kind() == Kind::Scoreboard && p.all_together(); }));
            CHECK(p[1].game.run->results.at({0, 0}).lost && p[1].game.day_here == 4741);
            p.run(1);
            p.host().game.press(Game::Button::Restart);  // it has no such button
            home(p);
        } else if (how == 1) {
            p.host().game.press_menu(kHub);
            REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Hub && p.all_ready(); }));
        } else {
            p.restart(0);
            REQUIRE(p.until(60, [&] { return p[1].game.kind() == Kind::Hub && p[1].game.in_control(); }));
        }
        for (int i = 0; i < 2; i++) CHECK_MSG(!p[i].game.note_ && !p[i].game.saved, "machine %d, case %d", i, how);
        CHECK_EQ(p.host().game.marked, std::vector<i32>{4741});
        CHECK(p[1].game.marked.empty());
        p.check_no_mistakes();
    }
}

TEST(Daily_TheLever) {
    using run::lever_out;
    for (const bool others : {false, true})
        for (const bool again : {false, true}) CHECK(lever_out(false, others, again));  // he has not had it: as in the game
    CHECK(!lever_out(true, false, true) && !lever_out(true, false, false) && !lever_out(true, true, false));
    CHECK(lever_out(true, true, true));
    CHECK(lever_out(true, true));  // decided on 12-25
}
