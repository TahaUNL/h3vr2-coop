// A run together: leaving a level, dying, losing, paying. And one time for all.
#include <algorithm>

#include "real_party.hpp"

using namespace made_up;
using Step = scene::Journey::Step;
using run::Phase;

namespace {

run::Exit to_level(int stage) { return {.to_hub = false, .stage = {0, stage}}; }
constexpr run::Exit kToHub{.to_hub = true};

/// Everybody in the first level of a new campaign.
void into_a_level(Party& p, bool campaign = true) {
    p.open_with_everybody();
    REQUIRE_MSG(p.until(20, [&] { return p.all_ready(); }), "in the hub:%s", p.describe().c_str());
    p.host().game.start_run(new_run(p.random, campaign));
    p.run(2);
    REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }), "in the level:%s", p.describe().c_str());
}
bool on_the_scoreboard(Party& p) { return p.host().game.kind() == Kind::Scoreboard && p.all_together(); }
const Results& results(Machine& m, int stage = 0) { return m.game.run->results.at({0, stage}); }

}  // namespace

// ---- leaving a level

TEST(Exit_TheOthersAreFetchedAfterHalfAMinute) {
    Party p(3, 41);
    into_a_level(p);
    for (int i = 0; i < 3; i++) p[i].game.pick_up(10 + i);
    p[2].game.pick_up(20);
    p[2].game.put_into_tube(20);
    p[1].game.walk_to_exit(true);
    p.run(0.3);
    const double began = p.net.now;
    p[1].game.pull_exit(kToHub);
    CHECK(!p[1].game.grinding());  // he stands there free
    p.run(1);
    for (int i = 0; i < 3; i++) {
        const run::Countdown& c = p[i].core.run_view().countdown;
        CHECK(c.running && c.who == 1 && c.exit == kToHub);
        CHECK_IN_RANGE(c.left, 28.7, 29.3);
        CHECK(p[i].game.in_control());
    }
    REQUIRE(p.until(40, [&] { return p.host().game.grinding(); }));
    CHECK_IN_RANGE(p.net.now - began, 29.9, 30.4);
    CHECK(!p[1].core.run_view().countdown.running || p[1].core.run_view().countdown.left < 0.2);
    REQUIRE(p.until(20, [&] { return on_the_scoreboard(p); }));
    for (int i = 0; i < 3; i++)  // everybody stands in the same spot here
        for (int k = 0; k < 3; k++) CHECK_EQ(p[i].core.hides_body(rep::PeerId(k)), k != i);
    for (int i = 0; i < 3; i++) {
        CHECK(results(p[i]).exit == kToHub && !results(p[i]).lost);
        CHECK(p[i].game.gate_took.count(10 + i));  // as if he had gone through the gate
        CHECK(p[i].game.losses.empty());
    }
    CHECK_EQ(p[2].game.hands_opened, 1);
    CHECK_EQ(p[1].game.hands_opened, 0);
    CHECK(p[2].game.stash.count(20));  // and what was in his tube has been sent off
    p.check_no_mistakes();
}

TEST(Exit_TheGateIsOnTheWayToTheHub) {
    Party p(3, 59);
    into_a_level(p);
    for (int i = 0; i < 3; i++) p[i].game.pick_up(10 + i);
    p[1].game.walk_to_exit();
    p.run(0.3);
    p[1].game.pull_exit(to_level(1));
    REQUIRE(p.until(50, [&] { return on_the_scoreboard(p); }));
    p.run(1);
    p.host().game.press(Game::Button::Continue);
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
    for (int i = 0; i < 3; i++) {
        CHECK(p[i].game.gate_took.empty() && p[i].game.carried.count(10 + i));
        CHECK_EQ(p[i].game.hands_opened, 0);
    }
    p.check_no_mistakes();
}

TEST(Exit_EndsAtOnceWhenAllAreThere) {
    Party p(3, 42);
    into_a_level(p);
    p[2].game.walk_to_exit();
    p[2].game.pull_exit(to_level(2));
    p.run(3);
    p[0].game.walk_to_exit();
    p.run(3);
    CHECK(p.host().core.run_view().phase == Phase::Playing);
    p[1].game.walk_to_exit();
    REQUIRE(p.until(1, [&] { return p.host().core.run_view().phase == Phase::Over; }));
    REQUIRE(p.until(20, [&] { return on_the_scoreboard(p); }));
    for (int i = 0; i < 3; i++) CHECK(results(p[i]).exit == to_level(2));
    p.host().game.press(Game::Button::Continue);
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
    for (int i = 0; i < 3; i++) CHECK_EQ(p[i].core.run_view().stage.stage, 2);
    p.check_no_mistakes();
}

/// Whose shapes the Chinese signs of a name have is said beside it, and that comes along into every sentence with a name in it: who is out, and who stands at the exit.
TEST(Exit_NamesHaveTheirShapes) {
    using letters::Shapes;
    Party p(4, 45);
    p.host().game.rules.respawns = run::Respawns::None;
    into_a_level(p);
    const std::map<rep::PeerId, letters::Name> called{{0, {"田中直樹", Shapes::Japan}}, {1, {"直樹", Shapes::Taiwan}}, {2, {"樹", Shapes::Unsaid}}};
    for (int i = 0; i < 4; i++) p[i].game.called = called;
    p[2].game.die();
    p.run(1);
    for (int i = 0; i < 2; i++) CHECK(p[i].game.titles.back() == "Out until the next level" && p[i].game.said.back() == letters::alone("樹"));
    p[1].game.walk_to_exit(), p[0].game.walk_to_exit();
    p.run(0.3);
    p[1].game.pull_exit(to_level(1));
    p.run(0.5);
    p[0].game.pull_exit({.to_hub = true});
    CHECK_EQ(p[0].game.said.back(), letters::alone("直樹", Shapes::Taiwan) + " is already at another exit.");
    p.check_no_mistakes();
}

TEST(Exit_HeSteppedBack) {
    Party p(2, 43);
    into_a_level(p);
    p[1].game.walk_to_exit();
    p[1].game.pull_exit(to_level(1));
    p.run(5);
    CHECK(p[0].core.run_view().countdown.running);
    p[1].game.at_the_exit = false;
    p.run(2);
    for (int i = 0; i < 2; i++) CHECK(!p[i].core.run_view().countdown.running);
    p.run(40);
    CHECK(p.host().core.run_view().phase == Phase::Playing);
    p.check_no_mistakes();
}

TEST(Exit_OnlyOneExitAtATime) {
    Party p(3, 44);
    into_a_level(p);
    p[1].game.walk_to_exit();
    p[0].game.walk_to_exit();
    p.run(0.3);
    p[1].game.pull_exit(to_level(1));
    p.run(0.5);
    p[0].game.pull_exit({.to_hub = true});
    CHECK(p[0].game.said.size() == 1 && p[0].game.said[0] == "Player 1 is already at another exit.");
    p[2].game.walk_to_exit();
    REQUIRE(p.until(20, [&] { return on_the_scoreboard(p); }));
    for (int i = 0; i < 3; i++) CHECK(results(p[i]).exit == to_level(1));
}

TEST(Exit_ThatDoesNotExist) {
    Party p(2, 45);
    into_a_level(p);
    for (int i = 0; i < 2; i++) p[i].game.walk_to_exit();
    p.run(0.3);
    p[1].game.pull_exit({.to_hub = false, .stage = {0, 9}});
    p[1].game.pull_exit({.to_hub = false, .stage = {3, 0}});
    p.run(3);
    CHECK(p.host().core.run_view().phase == Phase::Playing && !p.host().core.run_view().countdown.running);
}

TEST(Exit_TheDeadAreWokenUp) {
    // In the last level there is no gate: he keeps what he has.
    Party p(2, 46);
    p.open_with_everybody();
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    scene::RunInfo info = new_run(p.random, true);
    info.stage.stage = 5;
    p.host().game.start_run(info);
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
    p[1].game.pick_up(5);
    p[1].game.die();
    p.run(4);
    p.host().game.walk_to_exit();
    p.host().game.pull_exit({.to_hub = true});  // everybody who is alive is there
    REQUIRE(p.until(10, [&] { return on_the_scoreboard(p); }));
    CHECK(!results(p[1], 5).lost && p[1].game.xp == 1);
    p.run(1);
    p.host().game.press(Game::Button::Continue);
    REQUIRE(p.until(20, [&] { return p.host().game.scene == kHub && p.all_ready(); }));
    CHECK(p[1].game.carried.count(5));
    CHECK_EQ(p[1].game.revivals, 1);
    p.check_no_mistakes();
}

TEST(Exit_TheHostIsDead) {
    Party p(2, 47);
    into_a_level(p);
    p.host().game.die();
    p.run(2);
    p[1].game.walk_to_exit();
    p.run(0.2);
    p[1].game.pull_exit(to_level(1));
    REQUIRE(p.until(10, [&] { return on_the_scoreboard(p); }));
    CHECK(!results(p[0]).lost && !results(p[1]).lost);
    p.check_no_mistakes();
}

TEST(Exit_AContainerThatIsStillOnItsWay) {
    Party p(2, 48);
    into_a_level(p);
    for (int i = 0; i < 2; i++) {
        p[i].game.pick_up(30 + i);
        p[i].game.put_into_tube(30 + i);
        p[i].game.walk_to_exit();
        p[i].game.pull_tube_lever();  // takes three seconds
    }
    p.run(0.2);
    p[1].game.pull_exit(to_level(1));
    REQUIRE(p.until(15, [&] { return on_the_scoreboard(p); }));
    for (int i = 0; i < 2; i++) CHECK(p[i].game.stash.count(30 + i));
    p.check_no_mistakes();
}

TEST(Exit_InSlowMotion) {
    // Everything that the game does takes four times as long, and everybody waits for it.
    Party p(3, 50);
    into_a_level(p);
    p[2].game.crush_capsule(0.25f, 60);
    for (int i = 0; i < 3; i++) {
        p[i].game.pick_up(30 + i);
        p[i].game.put_into_tube(30 + i);
        p[i].game.walk_to_exit();
    }
    p.run(0.2);
    p[1].game.pull_exit(to_level(1));
    REQUIRE(p.until(30, [&] { return on_the_scoreboard(p); }));
    for (int i = 0; i < 3; i++) {
        CHECK(p[i].game.stash.count(30 + i));
        CHECK_EQ(p[i].game.tubes.back().visit, p[i].game.visit - 1);
        CHECK(p[i].game.tubes.back().first);  // nobody was sent back into the level in between
    }
    p.check_no_mistakes();
}

TEST(Exit_TheHostIsAway) {
    Party p(2, 57);
    into_a_level(p);
    p[1].game.walk_to_exit();
    p.host().asleep = true;
    p.net.outage(1, 20);
    p.run(8);
    CHECK(p[1].core.status() == "The host is away");
    p[1].game.pull_exit(to_level(1));
    CHECK(p[1].game.said.size() == 1 && p[1].game.said[0] == "The host is away. Wait until the host is back.");
    CHECK(!p[1].game.grinding());
    // It is he himself who is cut off.
    p[1].game.no_network = true;
    p.run(1.5);
    CHECK(p[1].core.status() == "You have no network");
    p[1].game.pull_exit(to_level(1));
    CHECK_EQ(p[1].game.said.back(), std::string("You have no network. Wait until it is back."));
    p.run(1.5);
    p[1].game.press_menu(kHub);
    CHECK_EQ(p[1].game.said.back(), std::string("You have no network. In the co-op panel you can stop waiting."));
    p[1].game.no_network = false;
    p.host().asleep = false;
    p.run(20);
    CHECK(p.host().core.run_view().phase == Phase::Playing && !p.host().core.run_view().countdown.running);
}

TEST(Exit_TheOtherLeavesAndTheHostPullsAgain) {
    // The countdown ends because nobody else is left, and in the same moment the game's own grinder takes him.
    Party p(2, 58);
    into_a_level(p);
    p.host().game.walk_to_exit();
    p.run(0.2);
    p.host().game.pull_exit(to_level(1));
    p.run(2);
    CHECK(p.host().core.run_view().countdown.running);
    p.leave(1);
    p.step(p.frame);
    CHECK(p.host().core.run_view().phase == Phase::Over);
    p.host().game.pull_exit(to_level(1));
    CHECK(p.host().game.grinding());
    REQUIRE(p.until(10, [&] { return p.host().game.kind() == Kind::Scoreboard; }));
    p.run(2);
    CHECK_EQ(p.host().game.ended_levels, 1);
    p.check_no_mistakes();
}

TEST(Exit_SomebodyComesWhileTheHostIsGroundAlone) {
    // Also when he has opened his session there just before, and his machine is not done with the level yet.
    for (const bool just_opened : {false, true}) {
        Party p(2, 49);
        p.host().game.pace.take_in = 1.5;
        if (!just_opened) p.open_session();
        p.host().game.start_run(new_run(p.random, true));
        REQUIRE(p.until(30, [&] { return p.host().game.level == LevelState::Playing && p.host().game.in_control(); }));
        p.host().game.walk_to_exit();
        if (just_opened) p.open_session(), p.run(0.1);
        p.host().game.pull_exit(to_level(1));  // the stock grinder: he is alone
        CHECK(p.host().game.grinding());
        p.run(0.5);
        CHECK(p.host().core.run_view().phase == (just_opened ? Phase::Building : Phase::Playing));
        p.join(1);
        REQUIRE_MSG(p.until(10, [&] { return p.host().game.kind() == Kind::Scoreboard; }), "session opened just before: %d:%s", just_opened, p.describe().c_str());
        CHECK_EQ(p.host().game.ended_levels, 1);
        p.run(8);
        p.host().game.press(Game::Button::Continue);
        REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
        p.check_no_mistakes();
    }
}

// ---- death

TEST(Death_TenSecondsAndOutOfHisTube) {
    Party p(3, 51);
    into_a_level(p);
    Game& g = p[1].game;
    g.pick_up(1);
    const size_t tubes = g.tubes.size();
    g.die();
    const double died = p.net.now;
    p.run(0.3);
    CHECK_EQ(g.hands_opened, 1);
    for (int i = 0; i < 3; i++) CHECK(p[i].game.life_of(1) == Life::Dead);
    run::Death death = p[1].core.death();
    CHECK(death.dead && !death.stock);
    CHECK_IN_RANGE(death.back_in, 9.5, 9.8);
    REQUIRE(p.until(12, [&] { return !g.dead; }));
    CHECK_IN_RANGE(p.net.now - died, 9.95, 10.2);
    REQUIRE(p.until(0.2, [&] { return g.in_tube(); }));
    CHECK(!p[1].core.death().dead && p[1].core.life() != Life::Dead);
    REQUIRE(p.until(2, [&] { return g.in_control(); }));
    p.run(0.2);
    CHECK_EQ(g.tubes.size(), tubes + 1);
    CHECK(g.tubes.back().own && g.tubes.back().exit == g.tubes[tubes - 1].exit);
    CHECK(g.carried.count(1));
    CHECK_EQ(g.revivals, 1);
    for (int i = 0; i < 3; i++) CHECK(p[i].game.life_of(1) == Life::Alive);
    CHECK(p.host().core.run_view().phase == Phase::Playing);
    CHECK_EQ(p[1].core.deaths(), 1);
    g.die();
    p.run(22);
    CHECK_EQ(p[1].core.deaths(), 2);
    CHECK_EQ(g.revivals, 2);
    CHECK_EQ(p[0].core.deaths(), 0);
    p.check_no_mistakes();
}

TEST(Death_TheSameEverywhere) {
    // In the hub the game would load the scene again, in a sandbox it would put him on his feet at once.
    for (const std::string& where : {kHub, kDuney, kRange}) {
        Party p(2, 52);
        p.open_with_everybody();
        REQUIRE(p.until(20, [&] { return p.all_ready(); }));
        p.host().game.press_menu(where);
        p.run(1);
        REQUIRE(p.until(20, [&] { return p.host().game.scene == where && p.all_ready(); }));
        for (int i = 0; i < 2; i++) {
            const u32 visit = p[i].game.visit;
            p[i].game.die();
            p.run(9.5);
            CHECK(p[i].game.dead && p[i].game.visit == visit);
            p.run(2);
            CHECK(p[i].game.in_control() && p[i].game.visit == visit);
        }
        CHECK(p.together(1));
        p.check_no_mistakes();
    }
}

TEST(Death_SomebodyComesInTheMomentOfIt) {
    // Alone he dies the stock way; that is called off when somebody is there before the game does something.
    for (const bool in_a_run : {false, true}) {
        Party p(2, 53);
        p.open_session();
        if (in_a_run) p.host().game.start_run(new_run(p.random, true));
        REQUIRE(p.until(30, [&] { return p.host().game.in_control() && (!in_a_run || p.host().game.level == LevelState::Playing); }));
        p.host().game.die();
        p.run(0.2);
        p.join(1);
        p.run(15);
        CHECK(p.host().game.in_control());
        CHECK_EQ(p.host().game.lost_runs, 0);
        CHECK_EQ(p.host().game.revivals, 1);
        REQUIRE(p.until(30, [&] { return p.all_ready(); }));
        p.check_no_mistakes();
    }
}

TEST(Death_AsleepUntilTheOthersAreGone) {
    // The game comes to it only when the headset is on again. By then he is alone, and his ten seconds are over.
    Party p(2, 55);
    into_a_level(p);
    p.host().game.die();
    p.run(0.7);
    p.host().asleep = true;
    p.net.outage(1, 12);
    p.run(12);
    p.leave(1);
    p.host().asleep = false;
    REQUIRE_MSG(p.until(5, [&] { return p.host().game.in_control(); }), "%s", p.describe().c_str());
    CHECK_EQ(p.host().game.lost_runs, 0);
    p.check_no_mistakes();
}

TEST(Death_TheGameDoesNotListenAtFirst) {
    Party p(2, 56);
    into_a_level(p);
    p[1].game.deaf = true;
    p[1].game.die();
    p.run(15);
    CHECK(p[1].game.dead);
    CHECK_EQ(p[1].game.revivals, 3);  // at 10, 12 and 14 seconds, and not in every frame
    CHECK(p.host().game.life_of(1) == Life::Dead || p[1].core.life() == Life::Waiting);
    p[1].game.deaf = false;
    REQUIRE(p.until(4, [&] { return p[1].game.in_control() && p[1].game.tubes.back().at > p[1].game.real - 2; }));
}

TEST(Death_SlowMotionDoesNotMakeItLonger) {
    Party p(2, 54);
    into_a_level(p);
    p.host().game.crush_capsule(0.1f, 30);
    p.run(1);
    p[1].game.die();
    p.run(9.7);
    CHECK(p[1].game.dead);
    p.run(0.6);
    CHECK(!p[1].game.dead);
}

// ---- a lost run

TEST(Lost_OnlyWhenNobodyIsLeft) {
    Party p(3, 61);
    into_a_level(p);
    p[1].game.pick_up(2);
    p[0].game.die();
    p.run(4);
    p[1].game.die();
    p.run(5);
    CHECK(p.host().core.run_view().phase == Phase::Playing);
    p.run(1.5);  // the host is up again
    CHECK(!p[0].game.dead && p[1].game.dead);
    p[2].game.die();
    p.run(3);
    CHECK(p.host().core.run_view().phase == Phase::Playing);
    p[0].game.die();
    REQUIRE(p.until(1, [&] { return p.host().core.run_view().phase == Phase::Over || p.host().game.loading(); }));
    REQUIRE(p.until(10, [&] { return on_the_scoreboard(p); }));
    for (int i = 0; i < 3; i++) {
        CHECK(results(p[i]).lost);
        CHECK_EQ(p[i].game.lost_runs, 1);
    }
    CHECK(!p[1].game.between);  // everything he had is gone, as always
    p.run(1);
    p.host().game.press(Game::Button::ExitToHub);
    REQUIRE(p.until(20, [&] { return p.host().game.scene == kHub && p.all_ready(); }));
    CHECK(p[1].game.carried.empty());
    p.check_no_mistakes();
}

TEST(Lost_ALoadingPlayerKeepsItAlive) {
    Party p(2, 62);
    p.open_session();
    p.host().game.start_run(new_run(p.random, true));
    REQUIRE(p.until(30, [&] { return p.host().game.level == LevelState::Playing && p.host().game.in_control(); }));
    p[1].game.pace = {.load = 5, .load_spread = 0, .build = 12};
    p.join(1);
    p.run(3);
    p.host().game.die();
    REQUIRE(p.until(12, [&] { return p.host().game.in_control(); }));
    CHECK_EQ(p.host().game.lost_runs, 0);
    REQUIRE(p.until(30, [&] { return p.all_ready(); }));
    p.check_no_mistakes();
}

/// The headset of the only one who lives is on his forehead, or his network has a gap: nobody loses the run for that.
TEST(Lost_NotByAGap) {
    for (const double silence : {6.0, 40.0}) {
        Party p(2, 63);
        into_a_level(p);
        p[1].asleep = true;
        p.net.outage(1, silence);
        p.run(1);
        if (silence > 10) p.run(12);
        p.host().game.die();
        p.run(12);
        CHECK_EQ(p.host().game.lost_runs, 0);
        CHECK(p.host().game.in_control());
        p[1].asleep = false;
        REQUIRE(p.until(40, [&] { return p.all_ready(); }));
        p.check_no_mistakes();
    }
}

TEST(Lost_HeardOfWhenHisTenSecondsAreOver) {
    // He took the headset off when he had died. In his first frame afterwards both come together.
    Party p(2, 67);
    into_a_level(p);
    p[1].game.die();
    p.run(1);
    p[1].asleep = true;
    p.net.outage(1, 20);
    p.host().game.die();
    REQUIRE(p.until(5, [&] { return p.host().game.kind() == Kind::Scoreboard; }));
    p.run(20);
    p[1].asleep = false;
    p.step(p.frame);
    CHECK(p[1].game.loading());
    CHECK_EQ(p[1].game.revivals, 0);
    REQUIRE(p.until(10, [&] { return on_the_scoreboard(p); }));
    CHECK(results(p[1]).lost);
    p.check_no_mistakes();
}

TEST(Lost_HeardOfTogetherWithTheEndOfTheSession) {
    // The same for longer than the host waits for him: in one frame he hears that the run is lost, that the session is
    // over, and he would have to get up. The way to the scoreboard has begun by then.
    RealParty p(2, 68);
    p.open_session();
    p.run(0.5);
    p.join(1);
    REQUIRE(p.until(20, [&] { return p.together(1) && p.all_ready(); }));
    p.host().game.start_run(new_run(p.random, true));
    p.run(2);
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.together(1) && p.all_ready(); }));
    p[1].game.die();
    p.run(1);
    p.put_to_sleep(1, 0);
    p.host().game.die();
    REQUIRE(p.until(5, [&] { return p.host().game.kind() == Kind::Scoreboard; }));
    p.run(70);
    CHECK(p.host().registry->phase(1) == rep::PeerPhase::Absent);
    p[1].asleep = false;
    p.step(p.frame);
    CHECK(!p[1].in_session() && p[1].game.loading());
    CHECK_EQ(p[1].game.revivals, 0);
    REQUIRE(p.until(10, [&] { return p[1].game.kind() == Kind::Scoreboard; }));
    CHECK(results(p[1]).lost);
    p.check_no_mistakes();
}

TEST(Lost_NotWhileTheLevelEnds) {
    Party p(2, 65);
    into_a_level(p);
    for (int i = 0; i < 2; i++) p[i].game.walk_to_exit();
    p.run(0.2);
    p[1].game.pull_exit(to_level(1));
    REQUIRE(p.until(1, [&] { return p.host().core.run_view().phase == Phase::Over; }));
    REQUIRE(p.until(10, [&] { return on_the_scoreboard(p); }));
    CHECK_EQ(p.host().game.lost_runs + p[1].game.lost_runs, 0);
}

TEST(Lost_AndAgain) {
    Party p(2, 66);
    into_a_level(p);
    for (int i = 0; i < 2; i++) p[i].game.die();
    REQUIRE(p.until(10, [&] { return on_the_scoreboard(p); }));
    p.run(1);
    const u64 before = p.host().core.run_view().id;
    p.host().game.press(Game::Button::Restart);
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
    CHECK(p[1].core.run_view().id != before && p[1].core.run_view().id == p.host().core.run_view().id);
    CHECK_EQ(p[1].game.layout, p.host().game.layout);
    CHECK_EQ(p[1].game.paid.size(), size_t(2));  // a new start has its price
    CHECK_EQ(p[1].game.cash, 800);
    p.check_no_mistakes();
}

// ---- the price

TEST(Price_WhoHasTheMoneyPaysOnce) {
    Party p(4, 71);
    p[1].game.cash = 100;
    p[2].game.cash = 99;
    p[3].game.cash = 500;
    p[3].game.drops_next = false;
    into_a_level(p);
    CHECK_EQ(p[1].game.cash, 0);
    CHECK_EQ(p[2].game.cash, 99);  // he gets the loadout all the same
    CHECK_EQ(p[3].game.cash, 400);
    CHECK_EQ(p[0].game.paid.size(), size_t(0));  // the stock game takes it from the host
    for (auto& m : p.all) m->game.walk_to_exit();
    p.run(0.2);
    p.host().game.pull_exit(to_level(1));
    REQUIRE(p.until(20, [&] { return on_the_scoreboard(p); }));
    p.host().game.press(Game::Button::Continue);
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
    CHECK_EQ(p[3].game.cash, 400);
}

TEST(Price_NotTwiceForOneWay) {
    Party p(2, 72);
    p.open_with_everybody();
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    p[1].game.drops_next = true;
    p.host().game.start_run(new_run(p.random, true));
    REQUIRE(p.until(8, [&] { return p[1].game.kind() == Kind::Facility; }));
    p.net.lose(1);  // and back again, before the level stands
    p.run(0.5);
    p.join(1);
    REQUIRE(p.until(60, [&] { return p.all_ready(); }));
    CHECK_EQ(p[1].game.paid.size(), size_t(1));
    CHECK_EQ(p[1].game.cash, 900);
}

TEST(Price_FreePlayIsFree) {
    Party p(2, 73);
    into_a_level(p, false);
    CHECK_EQ(p[1].game.cash, 1000);
    CHECK(!p[1].core.run_view().campaign);
}

// ---- one time for all

TEST(Time_SlowMotionIsForEverybody) {
    for (const int who : {0, 1}) {
        Party p(3, 81);
        into_a_level(p);
        p[who].game.crush_capsule(0.25f, 8);
        p.run(0.3);
        for (auto& m : p.all) {
            CHECK_EQ(m->game.speed(), 0.25f);
            CHECK_EQ(m->game.slow_downs, 1);
        }
        p.run(7.4);
        for (auto& m : p.all) CHECK_EQ(m->game.speed(), 0.25f);
        p.run(0.6);
        for (auto& m : p.all) CHECK_EQ(m->game.speed(), 1.0f);
        p.check_no_mistakes();
    }
}

TEST(Time_WhoComesLaterIsInTheMiddleOfIt) {
    Party p(3, 82);
    p.open_session();
    p.join(1);
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    p[2].game.pace = {.load = 1, .load_spread = 0};
    p.join(2);
    p.run(1);
    p[1].game.crush_capsule(0.5f, 20);
    REQUIRE(p.until(10, [&] { return p.together(2); }));
    p.run(0.1);
    CHECK_EQ(p[2].game.speed(), 0.5f);
    CHECK(p.until(25, [&] { return p.host().game.speed() == 1.0f; }));
    p.run(0.1);
    CHECK_EQ(p[2].game.speed(), 1.0f);
    CHECK_EQ(p[1].game.speed(), 1.0f);
}

TEST(Time_SeveralAtOnce) {
    Party p(2, 83);
    into_a_level(p);
    p[0].game.crush_capsule(0.5f, 10);
    p.run(2);
    p[1].game.crush_capsule(0.2f, 3);
    p.run(1);
    for (auto& m : p.all) CHECK_EQ(m->game.speed(), 0.2f);
    p.run(3);
    for (auto& m : p.all) CHECK_EQ(m->game.speed(), 0.5f);
    p[1].game.crush_capsule(std::nanf(""), 5);
    p[1].game.crush_capsule(0.5f, 1000);
    p[0].game.crush_capsule(-1, 5);
    p.run(5);
    for (auto& m : p.all) CHECK(m->game.speed() == 1.0f && m->game.slow_downs == 2);
    for (int i = 0; i < 30; i++) p[1].game.crush_capsule(0.5f, 5);
    p.run(1);
    CHECK_EQ(p[1].game.slow_downs, 2 + 8);  // more than anybody can use
}

TEST(Run_TheTargetsOfASceneFitOnItsEntity) {
    // The ranges write them there: one field for the timed challenge and one for each of 64 targets.
    Party p(3, 86);
    p.open_session();
    p.join(1);
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    std::vector<u8> look(run::kRunRules.max_state);
    for (size_t i = 0; i < look.size(); i++) look[i] = u8(i * 7);
    rep::Replicator& host = *p.host().registry;
    const rep::EntityId id = p.host().core.run_entity();
    std::vector<rep::FieldId> fields{coop::game::run_state::kTimed};
    for (int n = 0; n < coop::game::run_state::kMostTargets; n++) fields.push_back(rep::FieldId(coop::game::run_state::kTarget + n));
    for (const rep::FieldId field : fields) host.set_state(id, field, look);
    p.join(2);  // and for him who comes later
    REQUIRE(p.until(30, [&] { return p.all_ready(); }));
    p[1].game.crush_capsule(0.5f, 20);
    p.run(1);
    for (auto& m : p.all) {
        CHECK_EQ(m->core.run_entity(), id);
        const rep::Entity* run = m->registry->find(id);
        REQUIRE(run != nullptr);
        for (const rep::FieldId field : fields) {
            const Bytes there = run->state(field);
            CHECK(std::equal(there.begin(), there.end(), look.begin(), look.end()));
        }
        CHECK_EQ(m->game.speed(), 0.5f);  // our own fields go on beside them
    }
    p.check_no_mistakes();
}

TEST(Time_AMenuDoesNotStopTheWorld) {
    Party p(2, 84);
    p.open_session();
    CHECK(p.host().core.stops_time());  // alone it does
    p.join(1);
    p.run(0.2);
    CHECK(!p.host().core.stops_time() && !p[1].core.stops_time());
    p.leave(1);
    p.run(0.2);
    CHECK(p.host().core.stops_time() && p[1].core.stops_time());
}

TEST(Time_TheDifficultyIsTheHosts) {
    Party p(2, 85);
    p.host().game.settings = {2, 0, 1};
    p[1].game.settings = {0, 2, 2};
    p.open_with_everybody();
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    REQUIRE(p[1].core.difficulty() != nullptr);
    CHECK(*p[1].core.difficulty() == p.host().game.settings);
    CHECK(!p.host().core.difficulty());  // his own answer is right
    p.host().game.settings = {1, 1, 0};
    p.run(1.3);
    CHECK(*p[1].core.difficulty() == p.host().game.settings);
    p.leave(1);
    p.run(0.1);
    CHECK(!p[1].core.difficulty());
}

// ---- the host's rules

namespace {

const char* const kOff = "Friendly fire is off.";
const char* const kOn = "Friendly fire is on.";

/// What he has read about it since the last call.
std::vector<std::string> read_of_fire(Machine& m) {
    std::vector<std::string> all;
    std::erase_if(m.game.said, [&](const std::string& text) { return (text == kOff || text == kOn) && (all.push_back(text), true); });
    return all;
}
bool fire(Machine& m) { return m.core.rules().friendly_fire; }
using Texts = std::vector<std::string>;

}  // namespace

TEST(Rules_TheHostSwitchesFriendlyFireOffForAll) {
    Party p(3, 86);
    p[1].game.rules.friendly_fire = false;  // his own switch is for the games that he hosts
    p.run(0.1);
    CHECK(fire(p[0]) && !fire(p[1]) && fire(p[2]));
    p.open_with_everybody();
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    for (int i = 0; i < 3; i++) CHECK(fire(p[i]) && read_of_fire(p[i]).empty());  // as it always was: nobody has to be told
    p.host().game.rules.friendly_fire = false;
    p.run(0.3);
    for (int i = 0; i < 3; i++) CHECK(!fire(p[i]) && read_of_fire(p[i]) == Texts{kOff});
    // What a guest chooses meanwhile changes nothing for anybody.
    p[1].game.rules.friendly_fire = true;
    p[2].game.rules.friendly_fire = false;
    p.run(1);
    for (int i = 0; i < 3; i++) CHECK(!fire(p[i]) && read_of_fire(p[i]).empty());
    p.host().game.rules.friendly_fire = true;
    p.run(0.3);
    for (int i = 0; i < 3; i++) CHECK(fire(p[i]) && read_of_fire(p[i]) == Texts{kOn});
    // Afterwards everybody has his own again, and that is no news.
    p.leave(2);
    p.run(0.2);
    CHECK(!fire(p[2]) && read_of_fire(p[2]).empty() && fire(p[1]));
    p.check_no_mistakes();
}

TEST(Rules_WhoComesWhileItIsOffReadsIt) {
    Party p(3, 87);
    p.host().game.rules.friendly_fire = false;
    p.open_session();
    p.run(1);
    CHECK(!fire(p[0]) && read_of_fire(p[0]).empty());  // he has chosen it himself, and nobody else is there
    p.join(1);
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    CHECK(!fire(p[1]) && read_of_fire(p[1]) == Texts{kOff} && read_of_fire(p[0]).empty());
    // In another scene it is as it was, from the first moment in which he can be hit, and nobody reads it again.
    p.each_frame = [&] { if (p[1].in_world()) CHECK(!fire(p[1])); };
    p.host().game.press_menu(kHangar);
    p.run(1);
    REQUIRE(p.until(30, [&] { return p.host().game.scene == kHangar && p.all_ready(); }));
    CHECK(!fire(p[1]) && read_of_fire(p[1]).empty());
    // Somebody who comes to the running game, and one whose connection was lost.
    p.join(2);
    REQUIRE(p.until(30, [&] { return p.all_ready(); }));
    CHECK(read_of_fire(p[2]) == Texts{kOff} && read_of_fire(p[0]).empty() && read_of_fire(p[1]).empty());
    p.lose(1, 0.5, true);
    p.run(2);
    CHECK(fire(p[1]));
    p.each_frame = nullptr;
    p.join(1);
    REQUIRE(p.until(30, [&] { return p.all_ready(); }));
    CHECK(!fire(p[1]) && read_of_fire(p[1]) == Texts{kOff});
    p.check_no_mistakes();
}

// He turns the switch while a guest is on his way to the next scene, and back again while that one is not there yet.
TEST(Rules_TurnedWhileSomebodyLoads) {
    Party p(2, 88);
    p.open_with_everybody();
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    p[1].game.pace.load = 6;
    p.host().game.press_menu(kHangar);
    REQUIRE(p.until(20, [&] { return p.host().game.scene == kHangar && p.host().game.in_control(); }));
    CHECK(p[1].game.loading());
    p.host().game.rules.friendly_fire = false;
    p.run(0.5);
    REQUIRE(p.until(30, [&] { return p.all_ready(); }));
    CHECK(!fire(p[1]) && read_of_fire(p[1]) == Texts{kOff} && read_of_fire(p[0]) == Texts{kOff});
    // The feature is switched off for a while, on one side and on the other.
    for (const int who : {1, 0}) {
        p.switch_off(who);
        p.run(1);
        p.switch_on(who);
        p.run(1);
        CHECK(!fire(p[0]) && !fire(p[1]));
        CHECK(read_of_fire(p[0]).empty());
        read_of_fire(p[1]);
    }
    p.check_no_mistakes();
}

/// What holds stands on the run of the world. There it is read as long as this feature is off: on a guest's machine what the host does meanwhile, on
/// the host's what everybody has heard last.
TEST(Rules_StandInTheWorldWhileTheFeatureIsOff) {
    Party p(2, 89);
    const auto stands = [&](int who) { return run::rules_of(*p[who].registry); };
    p.host().game.rules.friendly_fire = false;
    p.open_session();
    p.run(1);
    p.join(1);
    CHECK(stands(0) == run::Rules{.friendly_fire = false} && !stands(1));  // he has not come in yet
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    p.switch_off(1);
    for (const bool on : {false, true, false}) {
        p.host().game.rules.friendly_fire = on;
        p.run(0.3);
        CHECK(stands(0) == run::Rules{.friendly_fire = on} && stands(1) == stands(0));
    }
    p.switch_off(0);
    p.host().game.rules.friendly_fire = true;
    p.run(1);
    CHECK(stands(0) == run::Rules{.friendly_fire = false} && stands(1) == stands(0));
    // It works again, and he has chosen something else meanwhile.
    p.switch_on(0), p.switch_on(1);
    p.run(1);
    REQUIRE(p.until(30, [&] { return p.all_ready(); }));
    CHECK(stands(0) == run::Rules{.friendly_fire = true} && stands(1) == stands(0) && fire(p[0]) && fire(p[1]));
    p.check_no_mistakes();
}

/// How one comes back after a death. What the host chooses in the middle of a level is known to everybody, and counts for the next one: also after
/// "scene" was off for a while, after he has closed his game and opened it again there, and for who comes late.
TEST(Rules_RespawnsCountForTheNextLevel) {
    using run::Respawns;
    Party p(3, 90);
    const auto all = [&](int players, Respawns chosen, Respawns here, const char* when) {
        p.run(0.3);
        for (int i = 0; i < players; i++) {
            const run::Rules& r = p[i].core.rules();
            CHECK_MSG(r.respawns == chosen && r.respawns_here == here, "%s, player %d: %s, and here %s", when, i, run::word_for(r.respawns), run::word_for(r.respawns_here));
        }
    };
    p[1].game.rules.respawns = Respawns::None;  // for the games that he hosts
    p.open_session();
    p.join(1);
    REQUIRE(p.until(20, [&] { return p.all_together(); }));
    all(2, Respawns::Relaxed, Respawns::Relaxed, "at first");
    p.host().game.rules.respawns = Respawns::Strict;
    all(2, Respawns::Strict, Respawns::Strict, "in the hub it counts at once");
    p.host().game.start_run(new_run(p.random, true));
    p.run(2);
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
    all(2, Respawns::Strict, Respawns::Strict, "in the level");
    p.host().game.rules.respawns = Respawns::None;
    all(2, Respawns::None, Respawns::Strict, "changed in the level");
    p.join(2);
    REQUIRE(p.until(60, [&] { return p.all_ready(); }));
    all(3, Respawns::None, Respawns::Strict, "who comes late");
    p.switch_off(0);
    p.run(1);
    p.switch_on(0);
    REQUIRE(p.until(60, [&] { return p.all_ready(); }));
    all(3, Respawns::None, Respawns::Strict, "off and on");
    p.leave(0);
    p.run(1);
    CHECK(p.host().game.kind() == Kind::Facility);
    p.open_session();
    p.join(2);
    REQUIRE(p.until(60, [&] { return p[2].in_world() && p[2].game.in_control() && p.together(2); }));
    p.run(0.3);
    CHECK(p[2].core.rules().respawns_here == Respawns::Strict && p[2].core.rules().respawns == Respawns::None);
    p[2].game.walk_to_exit();
    p.host().game.walk_to_exit();
    p.run(0.3);
    p.host().game.pull_exit(to_level(1));
    REQUIRE(p.until(60, [&] { return on_the_scoreboard(p); }));
    p.run(1);
    p.host().game.press(Game::Button::Continue);
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p[2].in_world() && p.together(2); }));
    p.run(0.3);
    for (const int i : {0, 2}) CHECK(p[i].core.rules().respawns == Respawns::None && p[i].core.rules().respawns_here == Respawns::None);
    for (int i = 0; i < 3; i++) CHECK(read_of_fire(p[i]).empty());
    p.check_no_mistakes();
}

/// Alone in a level nobody waits for anything: until he opens his game there it is what he has chosen.
TEST(Rules_RespawnsOfALevelBeforeItIsOpen) {
    using run::Respawns;
    Party p(2, 91);
    p.host().game.start_run(new_run(p.random, true));
    p.run(2);
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.host().game.in_control(); }));
    p.host().game.rules.respawns = Respawns::None;
    p.run(0.3);
    CHECK(p.host().core.rules().respawns_here == Respawns::None);
    p.open_session();
    p.run(1);
    p.host().game.rules.respawns = Respawns::Relaxed;
    p.run(0.3);
    CHECK(p.host().core.rules().respawns_here == Respawns::None);
    p.check_no_mistakes();
}
