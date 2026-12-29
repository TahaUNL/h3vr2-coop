// Everybody goes where the host goes: the plain cases, and everything that can come in between.
#include "party.hpp"

using namespace made_up;
using Step = scene::Journey::Step;

namespace {

run::Exit to_level(int stage) { return {.to_hub = false, .stage = {0, stage}}; }
run::Exit to_hub() { return {.to_hub = true}; }

/// Everybody in the host's hub, on their feet.
void into_the_hub(Party& p) {
    p.open_with_everybody();
    REQUIRE_MSG(p.until(20, [&] { return p.all_ready(); }), "in the hub:%s", p.describe().c_str());
}
/// Everybody in the first level of a new run.
void into_a_level(Party& p, bool campaign = true) {
    into_the_hub(p);
    p.host().game.start_run(new_run(p.random, campaign));
    p.run(2);
    REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }), "in the level:%s", p.describe().c_str());
}
/// The host leaves the level with everybody who is at the exit.
void to_the_scoreboard(Party& p, const run::Exit& exit) {
    for (auto& m : p.all)
        if (m->in_session() && m->game.level == LevelState::Playing && !m->asleep) m->game.walk_to_exit();
    p.run(0.3);
    p.host().game.pull_exit(exit);
    REQUIRE_MSG(p.until(30, [&] { return p.host().game.kind() == Kind::Scoreboard; }), "to the scoreboard:%s", p.describe().c_str());
}
bool said(const Game& g, const char* text) {
    for (const std::string& s : g.said)
        if (s.find(text) != std::string::npos) return true;
    return false;
}

}  // namespace

TEST(Follow_JoinInTheHubAndGoToASandbox) {
    Party p(3, 1);
    into_the_hub(p);
    CHECK_EQ(p[1].game.visit, 2u);  // the hub was loaded again: it is the host's now
    CHECK_EQ(p.host().game.visit, 1u);
    p.host().game.pull_lever(kHangar, Keep::Nothing);
    p.run(2);
    REQUIRE_MSG(p.until(20, [&] { return p.host().game.scene == kHangar && p.all_ready(); }), "%s", p.describe().c_str());
    p.check_no_mistakes();
}

TEST(Follow_AllAreGroundTogether) {
    Party p(3, 2);
    into_the_hub(p);
    p.host().game.pull_lever(kHangar, Keep::Nothing);
    p.run(0.2);
    for (int i = 0; i < 3; i++) CHECK(p[i].game.grinding() && p[i].core.life() == Life::Leaving);
    CHECK(p[1].core.show_of(0).grinds() && p[1].core.show_of(2).grinds());
    CHECK(!p[1].core.hides_body(2));
    p.run(0.95);
    // Nobody has gone before the host: they wait for him in the dark, a moment only.
    for (int i = 1; i < 3; i++) CHECK(p[i].game.loading() || p[i].core.dark());
    p.run(0.2);
    for (int i = 0; i < 3; i++) CHECK(p[i].game.loading());
    p.check_no_mistakes();
}

TEST(Follow_TheWholeCampaign) {
    Party p(4, 2);
    into_a_level(p);
    for (int stage = 0; stage < 6; stage++) {
        CHECK_EQ(p.host().core.run_view().stage.stage, stage);
        for (int i = 0; i < 4; i++) {
            CHECK_EQ(p[i].game.layout, p.host().game.layout);
            CHECK(p[i].core.run_view().phase == run::Phase::Playing);
            CHECK(p[i].core.run_view().level == "extref://footlong.base/FLevel_" + std::to_string(stage + 1));
            CHECK_EQ(p[i].core.blocks_spawns(), i > 0);
            p[i].game.pick_up(100 * stage + i);
            p[i].game.pick_up(1000 + 100 * stage + i);
            p[i].game.put_into_tube(1000 + 100 * stage + i);
            if (i % 2) p[i].game.pull_tube_lever();  // the others forget it
            p[i].game.walk_to_exit();
        }
        p.run(0.5);
        const int puller = stage % 4;
        p[puller].game.pull_exit(stage < 5 ? to_level(stage + 1) : to_hub());
        REQUIRE_MSG(p.until(30, [&] { return p.host().game.kind() == Kind::Scoreboard && p.all_together(); }), "stage %d:%s", stage, p.describe().c_str());
        for (int i = 0; i < 4; i++) CHECK_EQ(p[i].game.xp, stage + 1);
        p.run(1);
        p.host().game.press(Game::Button::Continue);
        p.run(1);
        REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() != Kind::Scoreboard && p.all_ready(); }), "after stage %d:%s", stage, p.describe().c_str());
    }
    CHECK(p.host().game.kind() == Kind::Hub);
    for (int i = 0; i < 4; i++) {
        CHECK_EQ(p[i].game.carried.size(), size_t(6));  // no gate on the way from level to level, and none in the last one
        CHECK_EQ(p[i].game.gate_took.size(), size_t(0));
        CHECK_EQ(p[i].game.stash.size(), size_t(6));  // what he has put into the tubes, each only his own
        CHECK(p[i].game.losses.empty());
        CHECK_EQ(p[i].game.paid.size(), size_t(i == 0 ? 0 : 1));
    }
    p.check_no_mistakes();
}

TEST(Follow_ThreeScenesInARow) {
    Party p(2, 3);
    into_the_hub(p);
    p.host().game.pace = {.load = 0.3, .load_spread = 0};
    p[1].game.pace = {.load = 9, .load_spread = 0};
    const u32 visit = p[1].game.visit;
    for (const std::string& to : {kDuney, kHangar, kRange, kDuney}) {
        p.host().game.press_menu(to);
        p.run(1.5);
    }
    REQUIRE_MSG(p.until(60, [&] { return p.host().game.scene == kDuney && p.all_ready(); }), "%s", p.describe().c_str());
    CHECK_EQ(p[1].game.visit, visit + 1);  // the first load has led to the last place, too
    p.check_no_mistakes();
}

TEST(Follow_SomewhereElseWhileHeLoads) {
    Party p(2, 4);
    into_the_hub(p);
    p.host().game.pace = {.load = 0.3, .load_spread = 0};
    p[1].game.pace = {.load = 5, .load_spread = 0};
    p.host().game.press_menu(kDuney);
    p.run(3);
    p.host().game.press_menu(kHangar);
    REQUIRE(p.until(60, [&] { return p.host().game.scene == kHangar && p.all_ready(); }));
    CHECK_EQ(p[1].game.scenes_seen, 4);
    // He has only passed through: no tube, no grinder, nothing to be seen.
    for (const auto& tube : p[1].game.tubes) CHECK(tube.visit != p[1].game.visit - 1);
    p.check_no_mistakes();
}

TEST(Follow_ADroppedTransitionIsRepeated) {
    Party p(2, 5);
    into_the_hub(p);
    p[1].game.drops_next = true;
    p.host().game.press_menu(kDuney);
    REQUIRE(p.until(20, [&] { return p.host().game.scene == kDuney && p.all_ready(); }));
    CHECK_EQ(p[1].game.dropped, 1);

    // The same at the end of a level, on both sides.
    p.host().game.press_menu(kHub);
    REQUIRE(p.until(20, [&] { return p.host().game.scene == kHub && p.all_ready(); }));
    p.host().game.start_run(new_run(p.random, true));
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
    p.host().game.drops_next = p[1].game.drops_next = true;
    to_the_scoreboard(p, to_level(1));
    REQUIRE(p.until(20, [&] { return p.all_together(); }));
    CHECK_EQ(p[1].game.xp, 1);
    p.check_no_mistakes();
}

TEST(Follow_HeIsLoadingSomethingElseAlready) {
    Party p(2, 6);
    p.open_session();
    p[1].game.pace = {.load = 4, .load_spread = 0};
    p[1].game.press_menu(kDuney);
    p.run(0.5);
    p.join(1);
    REQUIRE(p.until(30, [&] { return p.all_ready(); }));
    CHECK(p[1].game.scene == kHub);
    p.check_no_mistakes();
}

TEST(Follow_DeadOnTheWay) {
    // The game would take a dead player along without his things.
    for (const bool to_a_run : {false, true}) {
        Party p(2, 7);
        into_the_hub(p);
        p[1].game.pick_up(5);
        p[1].game.die();
        p.run(3);
        CHECK(p[1].game.dead);
        if (to_a_run)
            p.host().game.start_run(new_run(p.random, true));
        else
            p.host().game.pull_lever(kDuney, Keep::Player);
        p.run(2);
        REQUIRE(p.until(60, [&] { return p.host().game.kind() != Kind::Hub && p.all_ready(); }));
        CHECK((to_a_run ? p[1].game.carried : p[1].game.hub_things).count(5));
        CHECK(p[1].game.losses.empty());
        p.check_no_mistakes();
    }
}

TEST(Follow_WhatTheHostKeepsEverybodyKeeps) {
    for (const Keep keep : {Keep::Nothing, Keep::Player}) {
        Party p(2, 8);
        into_the_hub(p);
        p.host().game.press_menu(kDuney);
        REQUIRE(p.until(20, [&] { return p.host().game.scene == kDuney && p.all_ready(); }));
        p[0].game.pick_up(1);
        p[1].game.pick_up(2);
        p.host().game.pull_lever(kHangar, keep);
        REQUIRE(p.until(20, [&] { return p.host().game.scene == kHangar && p.all_ready(); }));
        for (int i = 0; i < 2; i++) CHECK_EQ(p[i].game.carried.size(), size_t(keep == Keep::Player));
    }
}

TEST(Follow_FromASandboxOfHisOwnIntoARun) {
    // What he owns waits for him in the hub, so he fetches it on his way. What the sandbox has given him stays there.
    Party p(2, 46);
    p.open_session();
    p.host().game.start_run(new_run(p.random, true));
    REQUIRE(p.until(30, [&] { return p.host().game.level == LevelState::Playing && p.host().game.in_control(); }));
    p[1].game.pick_up(1);
    p[1].game.press_menu(kDuney);
    REQUIRE(p.until(20, [&] { return p[1].game.scene == kDuney && p[1].game.in_control(); }));
    p[1].game.pick_up(2);
    const int scenes = p[1].game.scenes_seen;
    p.join(1);
    REQUIRE_MSG(p.until(60, [&] { return p.all_ready(); }), "%s", p.describe().c_str());
    CHECK(p[1].game.carried == std::set<int>{1});
    CHECK_EQ(p[1].game.scenes_seen, scenes + 2);
    CHECK(p[1].game.losses.empty());
    p.check_no_mistakes();
}

TEST(Follow_PastTheHubIntoASandbox) {
    // He is still on the scoreboard when the host has been in the hub and is somewhere else already.
    for (const bool into_a_free_level : {false, true}) {
        Party p(2, 47);
        into_a_level(p);
        p[1].game.pick_up(1);
        p.host().game.pace = {.load = 0.3, .load_spread = 0, .build = 1};
        to_the_scoreboard(p, to_level(1));  // no gate on this way
        REQUIRE(p.until(20, [&] { return p.all_together(); }));
        p[1].asleep = true;
        p.net.outage(1, 20);
        p.host().game.press(Game::Button::ExitToHub);
        REQUIRE(p.until(10, [&] { return p.host().game.scene == kHub && p.host().game.in_control(); }));
        if (into_a_free_level)
            p.host().game.start_run(new_run(p.random, false));
        else
            p.host().game.pull_lever(kDuney, Keep::Nothing);
        REQUIRE(p.until(10, [&] { return p.host().game.kind() == (into_a_free_level ? Kind::Facility : Kind::Sandbox); }));
        p.run(20);
        p[1].asleep = false;
        REQUIRE_MSG(p.until(60, [&] { return p.all_ready(); }), "%s", p.describe().c_str());
        CHECK(p[1].game.carried.empty() && p[1].game.hub_things == std::set<int>{1});
        CHECK(p[1].game.losses.empty());
        p.check_no_mistakes();
    }
}

TEST(Follow_HomeFromAFreeLevel) {
    // Nobody can keep what he has found there, whether the host goes home or is gone.
    for (const bool host_goes : {false, true}) {
        Party p(2, 48);
        into_the_hub(p);
        p[1].game.pick_up(1);
        p.host().game.start_run(new_run(p.random, false));
        REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
        CHECK(p[1].game.carried.empty());
        p[1].game.pick_up(2);
        if (host_goes)
            p.host().game.press_menu(kHub);
        else
            p.leave(0);
        REQUIRE(p.until(20, [&] { return p[1].game.scene == kHub && p[1].game.in_control(); }));
        CHECK(p[1].game.carried == std::set<int>{1});
        p.check_no_mistakes();
    }
}

namespace {
/// He has read that what he carried is lost, and has nothing any more, neither on him nor at home.
bool has_lost_it(Machine& m) {
    const auto& said = m.game.said;
    return m.game.carried.empty() && m.game.hub_things.empty() && std::count(said.begin(), said.end(), std::string("The host went back to the hub. What you carried is lost.")) == 1;
}
/// It has come up when he saw something again, and has stayed for as long as it takes to look there and to read it.
bool had_the_time_for_it(Machine& m) {
    const auto& read = m.game.read_that_it_is_lost;
    return !read.empty() && read.back().done - read.back().up >= panel::Toasts::kRead;
}
std::string tell(const Machine& m) {
    std::string text;
    for (const auto& [name, things] : {std::pair{"carries", m.game.carried}, {"at home", m.game.hub_things}}) {
        text += std::string(name) + ":";
        for (const int thing : things) text += " " + std::to_string(thing);
        text += "; ";
    }
    for (const Game::Loss& loss : m.game.losses) text += "lost " + std::to_string(loss.things.size()) + " to " + loss.to + "; ";
    for (const std::string& line : m.game.said) text += "\"" + line + "\" ";
    return text;
}
bool keeps(Machine& m, int thing) { return m.game.carried == std::set<int>{thing} && m.game.losses.empty() && !said(m.game, "is lost"); }
void home_by_the_menu(Party& p) {
    p.host().game.press_menu(kHub);
    REQUIRE_MSG(p.until(20, [&] { return p.host().game.scene == kHub && p.host().game.in_control(); }), "%s", p.describe().c_str());
}
void starts_a_run(Party& p, int who = 0, int stage = 0) {
    scene::RunInfo run = new_run(p.random, true);
    run.stage = {0, stage};
    p[who].game.start_run(run);
    REQUIRE_MSG(p.until(40, [&] { return p[who].game.level == LevelState::Playing && p[who].game.in_control(); }), "%s", p.describe().c_str());
}
}  // namespace

TEST(Follow_TheHostGoesHomeByHisMenu) {
    // The game has asked him whether he wants to lose what he carries, and it costs everybody the same: in the level, and while it is still being built.
    Party p(4, 56);
    p.open_session();
    p.join(1);
    p.join(2);
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    for (int i = 0; i < 4; i++) p[i].game.pick_up(i);
    p[2].game.pace.build = 40;
    p.host().game.start_run(new_run(p.random, true));
    p[3].game.start_run(new_run(p.random, true));  // alone
    REQUIRE(p.until(40, [&] { return p.host().game.in_control() && p[1].game.in_control() && p[1].game.level == LevelState::Playing && p[3].game.in_control() && p[3].game.level == LevelState::Playing; }));
    CHECK(p[2].game.level == LevelState::Building);
    p.host().game.press_menu(kHub);
    REQUIRE_MSG(p.until(60, [&] { return p.host().game.scene == kHub && p.all_ready(); }), "%s", p.describe().c_str());
    CHECK(p.host().game.carried.empty() && p.host().game.said.empty());
    CHECK(has_lost_it(p[1]));
    CHECK(has_lost_it(p[2]) && p[2].game.times_spawned == 0);  // he has never been in it
    p.run(8);
    CHECK(had_the_time_for_it(p[1]) && had_the_time_for_it(p[2]) && p[1].game.read_that_it_is_lost.size() == 1 && p[1].game.read_that_it_is_lost[0].where == kHub);
    // Later somebody comes to him, out of a level of his own.
    p.join(3);
    REQUIRE_MSG(p.until(20, [&] { return p.all_ready(); }), "%s", p.describe().c_str());
    CHECK(p.together(3) && has_lost_it(p[3]));
    // Who comes out of his own hub brings what he has there, and nobody loses anything twice.
    p.leave(1);
    p[1].game.pick_up(7);
    p.join(1);
    REQUIRE_MSG(p.until(20, [&] { return p.all_ready(); }), "%s", p.describe().c_str());
    CHECK(p[1].game.carried == std::set<int>{7});
    p.host().game.press_menu(kHub);  // the same scene once more
    p.run(2);
    REQUIRE_MSG(p.until(20, [&] { return p.all_ready(); }), "%s", p.describe().c_str());
    CHECK(p[1].game.carried == std::set<int>{7});
    p.check_no_mistakes();
}

TEST(Follow_TheHostGoesHomeByHisMenuWhileSomebodyIsStillAtTheResults) {
    // His headset lay on the table when the host went on. What he carries lies between two scenes, and a copy of it in his own save.
    Party p(2, 57);
    into_a_level(p);
    p[1].game.pick_up(1);
    to_the_scoreboard(p, to_level(1));
    REQUIRE(p.until(20, [&] { return p.all_together(); }));
    p.run(1);
    CHECK(p[1].game.hub_things == std::set<int>{1});
    p[1].asleep = true;
    p.host().game.press(Game::Button::Continue);
    REQUIRE(p.until(40, [&] { return p.host().game.level == LevelState::Playing && p.host().game.in_control(); }));
    p.host().game.press_menu(kHub);
    REQUIRE(p.until(20, [&] { return p.host().game.scene == kHub && p.host().game.in_control(); }));
    p[1].asleep = false;
    REQUIRE_MSG(p.until(60, [&] { return p.all_ready(); }), "%s", p.describe().c_str());
    CHECK(has_lost_it(p[1]));
    p.check_no_mistakes();
}

/// He goes on from the hub at once, to a sandbox or with a new run. Whoever was slower than the others, or away with a lost connection, comes to him there, and it has cost him the same.
TEST(Follow_TheHostGoesHomeByHisMenuAndOnAtOnce) {
    enum Who { StillLoading, Away, AtTheResults };
    enum Then { Stays, ASandbox, ANewRun, GoesAway };
    for (const Who who : {StillLoading, Away, AtTheResults})
        for (const Then then : {Stays, ASandbox, ANewRun, GoesAway}) {
            if (who == Away && then == GoesAway) continue;  // he never hears of it
            const std::string where = testing::format("%d, %d", int(who), int(then));
            Party p(2, 71 + u64(who) * 4 + u64(then));
            if (who == StillLoading) {
                into_the_hub(p);
                p[1].game.pace.build = 40;
                p[1].game.pick_up(1);
                starts_a_run(p);
                REQUIRE_MSG(p.until(20, [&] { return p[1].game.level == LevelState::Building; }), "%s:%s", where.c_str(), p.describe().c_str());
            } else {
                into_a_level(p);
                p[1].game.pick_up(1);
            }
            if (who == AtTheResults) {
                to_the_scoreboard(p, to_level(1));
                REQUIRE(p.until(20, [&] { return p.all_together(); }));
                p.run(1);
                p[1].asleep = true;
                p.host().game.press(Game::Button::Continue);
                REQUIRE(p.until(40, [&] { return p.host().game.level == LevelState::Playing && p.host().game.in_control(); }));
            }
            if (who == Away) p.lose(1, 1, true), p.run(3);
            home_by_the_menu(p);
            if (then == ASandbox) p.host().game.press_menu(kDuney), p.run(4);
            if (then == ANewRun) starts_a_run(p);
            p[1].asleep = false;
            if (then == GoesAway) {
                if (who == AtTheResults) p.run(0.2);  // he has to hear of it
                p.leave(0);
                REQUIRE_MSG(p.until(120, [&] { return p[1].game.scene == kHub; }), "%s:%s", where.c_str(), p.describe().c_str());
                CHECK(p[1].core.owes_him());  // he is alone now, and the mod may be one that sleeps then: not before he has read it
                REQUIRE_MSG(p.until(20, [&] { return p[1].game.in_control(); }), "%s:%s", where.c_str(), p.describe().c_str());
            } else {
                if (who == Away) p[1].game.coming_back = false, p.join(1);
                REQUIRE_MSG(p.until(200, [&] { return p.all_ready(); }), "%s:%s", where.c_str(), p.describe().c_str());
            }
            p.run(8);
            CHECK(!p[1].core.owes_him());
            CHECK_MSG(has_lost_it(p[1]) && had_the_time_for_it(p[1]), "%s: %s", where.c_str(), tell(p[1]).c_str());
            p.check_no_mistakes();
        }
}

/// What the end of a run has brought home, his own or the host's, belongs to nobody's broken run, and nobody loses what is of a later one.
TEST(Follow_WhatIsBroughtHomeStaysHis) {
    // He has joined out of a level of his own, and has pulled the lever of its exit before he was in: he stands at his own results.
    for (const bool by_the_menu : {false, true}) {
        Party p(2, 84);
        p.open_session();
        REQUIRE(p.until(20, [&] { return p.all_ready(); }));
        if (by_the_menu) starts_a_run(p), home_by_the_menu(p);
        starts_a_run(p, 1);
        p[1].game.pick_up(3);
        p[1].game.pull_exit(to_level(1));
        REQUIRE(p.until(40, [&] { return p[1].game.kind() == Kind::Scoreboard && !p[1].game.loading(); }));
        p.run(2);
        p.join(1);
        REQUIRE_MSG(p.until(60, [&] { return p.all_ready(); }), "%s", p.describe().c_str());
        CHECK_MSG(keeps(p[1], 3), "at his own results, %d: %s", int(by_the_menu), tell(p[1]).c_str());
        p.check_no_mistakes();
    }
    // His headset lies on the table at the results of the host's run, which has ended there. It is the next one that the host breaks off.
    {
        Party p(2, 85);
        into_the_hub(p);
        starts_a_run(p, 0, 2);  // no gate takes anything there
        REQUIRE(p.until(40, [&] { return p.all_ready(); }));
        p[1].game.pick_up(1);
        to_the_scoreboard(p, to_hub());
        REQUIRE(p.until(20, [&] { return p.all_together(); }));
        p.run(1);
        p[1].asleep = true;
        p.host().game.press(Game::Button::ExitToHub);
        REQUIRE(p.until(40, [&] { return p.host().game.scene == kHub && p.host().game.in_control(); }));
        starts_a_run(p), home_by_the_menu(p);
        p[1].asleep = false;
        REQUIRE_MSG(p.until(60, [&] { return p.all_ready(); }), "%s", p.describe().c_str());
        CHECK_MSG(keeps(p[1], 1), "at the results of a run that has ended: %s", tell(p[1]).c_str());
        p.check_no_mistakes();
    }
    // One run is broken off, and he is with the host in the next one: whatever happens there, that was another one.
    {
        Party p(2, 86);
        into_the_hub(p);
        starts_a_run(p);
        REQUIRE(p.until(40, [&] { return p.all_ready(); }));
        home_by_the_menu(p);
        REQUIRE(p.until(40, [&] { return p.all_ready(); }));
        p[1].game.pick_up(5);
        p[1].game.said.clear();
        starts_a_run(p);
        REQUIRE(p.until(40, [&] { return p.all_ready(); }));
        p.lose(1, 1, true);
        p.run(3);
        p[1].game.coming_back = false;
        p.join(1);
        REQUIRE(p.until(60, [&] { return p.all_ready(); }));
        CHECK_MSG(keeps(p[1], 5), "%s", tell(p[1]).c_str());
        to_the_scoreboard(p, to_level(2));
        p.host().game.press(Game::Button::Continue);
        p.run(2);
        REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }), "%s", p.describe().c_str());
        CHECK_MSG(keeps(p[1], 5), "%s", tell(p[1]).c_str());
        to_the_scoreboard(p, to_hub());
        p.host().game.press(Game::Button::ExitToHub);
        p.run(2);
        REQUIRE_MSG(p.until(60, [&] { return p.host().game.scene == kHub && p.all_ready(); }), "%s", p.describe().c_str());
        CHECK_MSG(keeps(p[1], 5), "%s", tell(p[1]).c_str());
        p.check_no_mistakes();
    }
}

/// His game drops the way home once, or he lies dead at that moment.
TEST(Follow_TheHostGoesHomeByHisMenuAtABadMoment) {
    for (const bool dead : {false, true}) {
        Party p(2, 88);
        into_a_level(p);
        p[1].game.pick_up(1);
        if (dead) p[1].game.die(), p.run(1);
        else p[1].game.drops_next = true;
        p.host().game.press_menu(kHub);
        REQUIRE_MSG(p.until(60, [&] { return p.host().game.scene == kHub && p.all_ready(); }), "%s", p.describe().c_str());
        p.run(8);
        CHECK_MSG(has_lost_it(p[1]) && had_the_time_for_it(p[1]), "%s: %s", dead ? "dead" : "dropped", tell(p[1]).c_str());
        for (const auto& read : p[1].game.read_that_it_is_lost) CHECK(read.where == kHub);  // not before it is true
        p.check_no_mistakes();
    }
}

TEST(Follow_EveryOtherWayHomeCostsHimNothing) {
    // The host has gone, is lost, or has come home from the results: nobody has chosen that for him. And what a sandbox had given him was never his.
    enum Way { HasGone, IsLost, FromTheResults, OutOfASandbox };
    for (const Way way : {HasGone, IsLost, FromTheResults, OutOfASandbox}) {
        Party p(2, 58 + u64(way));
        if (way == OutOfASandbox) {
            into_the_hub(p);
            p[1].game.pick_up(1);
            p.host().game.press_menu(kDuney);
            REQUIRE(p.until(20, [&] { return p.host().game.scene == kDuney && p.all_ready(); }));
            p[1].game.pick_up(2);
            p.host().game.press_menu(kHub);
        } else {
            into_a_level(p);
            p[1].game.pick_up(1);
            if (way == HasGone) p.leave(0);
            if (way == IsLost) p.net.lose(1);
            if (way == FromTheResults) {
                to_the_scoreboard(p, to_level(1));
                REQUIRE(p.until(20, [&] { return p.all_together(); }));
                p.host().game.press(Game::Button::ExitToHub);
            }
        }
        REQUIRE_MSG(p.until(120, [&] { return p[1].game.scene == kHub && p[1].game.in_control(); }), "%d:%s", int(way), p.describe().c_str());
        CHECK_MSG(p[1].game.carried == std::set<int>{1} && p[1].game.losses.empty(), "%d", int(way));
        for (const std::string& text : p[1].game.said) CHECK_MSG(text.find("is lost") == std::string::npos, "%d: he reads \"%s\"", int(way), text.c_str());
        p.check_no_mistakes();
    }
}

TEST(Follow_IntoARunThatTheHostBeginsWithNothing) {
    // He has lost everything and starts again. Whoever comes to him brings what he has, from the hub or out of a level
    // of his own.
    Party p(4, 49);
    p[3].game.pick_up(4);
    p[3].game.start_run(new_run(p.random, true));
    p.open_session();
    p.join(1);
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    p.host().game.start_run(new_run(p.random, true));
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
    for (int i = 0; i < 2; i++) p[i].game.die();
    REQUIRE(p.until(10, [&] { return p.host().game.kind() == Kind::Scoreboard && p.all_together(); }));
    p[2].game.pick_up(3);
    p.join(2);
    p.run(2);
    CHECK(p[2].core.step() == Step::Wait);
    p.host().game.press(Game::Button::Restart);
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
    CHECK(p[2].game.carried == std::set<int>{3} && p[1].game.carried.empty());
    CHECK(p[3].game.kind() == Kind::Facility && p[3].game.in_control());
    p.join(3);
    REQUIRE_MSG(p.until(60, [&] { return p.all_ready(); }), "%s", p.describe().c_str());
    CHECK(p.together(3) && p[3].game.carried == std::set<int>{4});
    p.check_no_mistakes();
}

TEST(Follow_IntoARunningLevel) {
    Party p(3, 9);
    p.open_session();
    p.join(1);
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    p.host().game.flags[kMerchant] = 1;
    p[2].game.flags[kMerchant] = 2;
    p.host().game.start_run(new_run(p.random, true));
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
    p.host().game.flags[kMerchant] = 2;  // he has freed the merchant; the level was built with him
    p[2].game.pick_up(9);
    p.join(2);
    REQUIRE_MSG(p.until(60, [&] { return p.all_ready(); }), "%s", p.describe().c_str());
    CHECK(p.together(2));
    CHECK_EQ(p[2].game.layout, p.host().game.layout);
    CHECK_EQ(p[2].game.flags[kMerchant], 2);
    CHECK(p[2].game.carried.count(9));
    CHECK(p[2].game.paid.empty());  // he was not there when it began
    CHECK_EQ(p[1].game.paid.size(), size_t(1));
    p.check_no_mistakes();
}

TEST(Follow_TheSameMerchantsForBothInEveryLevel) {
    // Each level has its own, and asks for them in the first moment of its scene. One of the two has freed them all, and the other one nobody.
    for (const int lacks : {0, 1})
        for (const char* comes : {"from the hub", "out of a level of his own", "back from a lost connection"}) {
            Party p(2, 55);
            for (auto& [who, value] : p[lacks].game.flags) value = 1;
            for (auto& [who, value] : p[1 - lacks].game.flags) value = 2;
            const auto together_in = [&](int stage) {
                const int right = lacks == 1 && stage == 0 ? 2 : 1;  // that one was made before he came
                REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_together(); }), "%s, level %d:%s", comes, stage, p.describe().c_str());
                CHECK_EQ(p[1].core.run_view().stage.stage, stage);
                for (const auto& [who, value] : p[1].game.told) CHECK_MSG(value == right, "%s, level %d: he was told %d of %s", comes, stage, value, who.c_str());
                CHECK(p[1].game.told == p.host().game.told);
                REQUIRE(p.until(10, [&] { return p.all_ready(); }));
            };
            if (comes == std::string("back from a lost connection")) {
                into_a_level(p);
                p[1].game.coming_back = true;
                p.net.lose(1);
                p.host().game.press_menu(kHub);
                REQUIRE(p.until(20, [&] { return p.host().game.scene == kHub && p.host().game.in_control(); }));
            } else {
                p.open_session();
            }
            if (comes == std::string("out of a level of his own")) {
                p[1].game.start_run(new_run(p.random, true));
                REQUIRE(p.until(30, [&] { return p[1].game.level == LevelState::Playing && p[1].game.in_control(); }));
            }
            p.host().game.start_run(new_run(p.random, true));
            REQUIRE(p.until(30, [&] { return p.host().game.level == LevelState::Playing && p.host().game.in_control(); }));
            p.host().game.free_the_merchants();  // the level stays as it was built
            p[1].game.coming_back = false;
            p.join(1);
            together_in(0);
            for (int stage = 1; stage < 6; stage++) {
                to_the_scoreboard(p, to_level(stage));
                REQUIRE(p.until(20, [&] { return p.all_together(); }));
                p.host().game.press(Game::Button::Continue);
                together_in(stage);
            }
            for (const auto& [who, value] : p[1].game.flags) CHECK_EQ(value, 2 - lacks);  // his save knows nothing of it
            p.check_no_mistakes();
        }
}

TEST(Follow_TheHostOpensInTheMiddleOfARun) {
    Party p(2, 10);
    p.host().game.start_run(new_run(p.random, true));
    REQUIRE(p.until(30, [&] { return p.host().game.level == LevelState::Playing; }));
    p.open_session();
    p.join(1);
    REQUIRE(p.until(60, [&] { return p.all_ready(); }));
    CHECK(p.together(1) && p[1].game.kind() == Kind::Facility);
    CHECK(p.host().core.run_view().phase == run::Phase::Playing);
    CHECK_EQ(p.host().game.scenes_seen, 2);
    p.check_no_mistakes();
}

TEST(Follow_WhoComesToTheResultsWaitsForTheNextLevel) {
    Party p(2, 11);
    p.open_session();
    p.host().game.start_run(new_run(p.random, true));
    REQUIRE(p.until(30, [&] { return p.host().game.level == LevelState::Playing && p.host().game.in_control(); }));
    to_the_scoreboard(p, to_level(1));
    p.join(1);
    p.run(10);
    CHECK(p[1].core.step() == Step::Wait);
    CHECK(p[1].core.status().find("next level") != std::string::npos);
    CHECK(p[1].game.scene == kHub && p[1].game.in_control());  // he can look around at home meanwhile
    CHECK_EQ(p[1].game.scenes_seen, 1);
    p.host().game.press(Game::Button::Continue);
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
    CHECK_EQ(p[1].core.run_view().stage.stage, 1);
    p.check_no_mistakes();
}

TEST(Follow_WhoWasGroundForNothingComesBack) {
    // He joins while the host is still in the level; when he is ground the host is on the scoreboard.
    Party p(2, 12);
    p.open_session();
    p.host().game.start_run(new_run(p.random, true));
    REQUIRE(p.until(30, [&] { return p.host().game.level == LevelState::Playing && p.host().game.in_control(); }));
    p.host().game.walk_to_exit();
    p.host().game.pull_exit(to_level(1));
    p.run(0.6);
    p.join(1);
    REQUIRE(p.until(3, [&] { return p[1].core.step() == Step::Show; }));
    REQUIRE(p.until(5, [&] { return p.host().game.kind() == Kind::Scoreboard && p[1].core.step() == Step::Wait; }));
    REQUIRE(p.until(3, [&] { return p[1].game.in_control(); }));
    CHECK_EQ(p[1].game.scenes_seen, 1);
    CHECK_EQ(p[1].game.tubes.size(), size_t(1));  // out of a tube again, in his own hub
    p.check_no_mistakes();
}

TEST(Follow_TheHostDoesNotLeaveAfterAll) {
    Party p(2, 13);
    into_the_hub(p);
    p.host().game.drops_next = true;  // the game has lost it: the host stands there, ground
    p.host().game.pull_lever(kDuney, Keep::Nothing);
    REQUIRE_MSG(p.until(30, [&] { return p.host().game.scene == kDuney && p.all_ready(); }), "%s", p.describe().c_str());

    // A lever without an end: a grinder that leads nowhere.
    p.host().core.on_terminal();
    REQUIRE(p.until(2, [&] { return p[1].game.sunk(); }));
    p.run(0.1);
    CHECK(p[1].core.dark());
    REQUIRE_MSG(p.until(10, [&] { return p[1].game.in_control(); }), "%s", p.describe().c_str());
    p.run(10);
    CHECK_EQ(p[1].game.tubes.back().visit, p[1].game.visit);
    CHECK(p.together(1) && p[1].game.in_control());
    p.check_no_mistakes();
}

TEST(Follow_AsleepThroughTheEndOfALevel) {
    Party p(2, 14);
    into_a_level(p);
    p[1].game.pick_up(3);
    p[1].game.put_into_tube(3);
    p[1].asleep = true;
    p.net.outage(1, 45);
    p.run(5);
    p.host().game.walk_to_exit();
    p.host().game.pull_exit(to_level(1));
    REQUIRE(p.until(10, [&] { return p.host().game.kind() == Kind::Scoreboard; }));
    p.run(2);
    p.host().game.press(Game::Button::Continue);
    REQUIRE(p.until(30, [&] { return p.host().game.kind() == Kind::Facility && p.host().game.in_control(); }));
    CHECK(p[1].game.kind() == Kind::Facility && p[1].core.run_view().stage.stage == 0);
    REQUIRE(p.until(45, [&] { return p.net.now > 1000; }));
    p.run(10);
    p[1].asleep = false;
    REQUIRE_MSG(p.until(60, [&] { return p.all_ready(); }), "%s", p.describe().c_str());
    CHECK_EQ(p[1].game.xp, 1);  // he has gone past the scoreboard and taken what was his
    CHECK(p[1].game.stash.count(3));
    CHECK_EQ(p[1].core.run_view().stage.stage, 1);
    p.check_no_mistakes();
}

TEST(Follow_TheEndOfALevelThatHeIsStillLoading) {
    Party p(2, 15);
    into_the_hub(p);
    p[1].game.pace.build = 35;
    p[1].game.pick_up(4);
    p.host().game.start_run(new_run(p.random, true));
    REQUIRE(p.until(60, [&] { return p.host().game.level == LevelState::Playing && p.host().game.in_control(); }));
    to_the_scoreboard(p, to_level(1));
    REQUIRE_MSG(p.until(40, [&] { return p.all_together(); }), "%s", p.describe().c_str());
    CHECK_EQ(p[1].game.xp, 1);
    CHECK_EQ(p[1].game.times_spawned, 0);
    CHECK(p[1].game.between && p[1].game.between->count(4));  // the gate has not taken anything from him
    p[1].game.pace.build = 3;
    p.host().game.press(Game::Button::Continue);
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
    CHECK(p[1].game.carried.count(4));
    p.check_no_mistakes();
}

/// What was open on the map when the level ended reaches everybody who goes through its end later than the host, and before his game reckons his results: he
/// was away, was still loading it, or comes back after a lost connection.
TEST(Follow_WhatWasExploredWhenTheLevelEnded) {
    for (const bool lost : {false, true}) {
        Party p(lost ? 3 : 4, 17);
        into_the_hub(p);
        if (!lost) p[3].game.pace.build = 45;
        p.host().game.start_run(new_run(p.random, true));
        REQUIRE(p.until(60, [&] { return p.host().game.in_control() && p[1].game.in_control() && p[2].game.in_control() && p[2].game.level == LevelState::Playing; }));
        const run::LevelId level{p.host().game.run->info.id, {0, 0}};
        CHECK(p.host().core.level_here() == level && p[1].core.level_here() == level);
        CHECK_EQ(p[1].core.last_end().level.run, 0u);
        // Who is only silent is up, and nothing is lost as long as he is. So he has died before.
        if (lost) p[1].game.die(), p.run(0.5);
        p[1].asleep = true;
        p.net.outage(1, 26);
        p[2].game.coming_back = true;
        p.net.lose(2);
        p.run(12);
        CHECK(p[2].core.level_here() == level);  // without a session too
        p.host().game.open_here = {1, 2, 3, 4, 200};
        if (lost) p.host().game.die();
        else p.host().game.walk_to_exit(), p.host().game.pull_exit(to_level(1));
        REQUIRE_MSG(p.until(20, [&] { return p.host().game.kind() == Kind::Scoreboard; }), "%s", p.describe().c_str());
        CHECK(p.host().game.knew_at_the_end.explored.empty());  // he has all of it himself
        p.host().game.open_here = {9};
        p[2].game.coming_back = false;
        p.join(2);
        REQUIRE_MSG(p.until(20, [&] { return p.together(2); }), "%s", p.describe().c_str());
        p.run(5);
        p[1].asleep = false;
        REQUIRE_MSG(p.until(60, [&] { return p.all_together(); }), "%s", p.describe().c_str());
        for (int i = 1; i < p.size(); i++) {
            const run::Ended& knew = p[i].game.knew_at_the_end;
            CHECK_MSG(knew.level == level && knew.explored == std::vector<u8>({1, 2, 3, 4, 200}), "%d has gone through the end of the level with %d bytes about it", i, int(knew.explored.size()));
            CHECK_EQ(p[i].game.xp, 1);
        }
        p.check_no_mistakes();
    }
}

TEST(Follow_TheHostTurnsBackWhileHisLevelIsBuilt) {
    Party p(2, 35);
    into_the_hub(p);
    p[1].game.pace.build = 12;
    p[1].game.pick_up(4);
    p.host().game.start_run(new_run(p.random, true));
    REQUIRE(p.until(30, [&] { return p.host().core.run_view().phase == run::Phase::Gathering; }));
    p.host().game.press_menu(kHub);
    REQUIRE(p.until(40, [&] { return p.host().game.scene == kHub && p.all_ready(); }));
    CHECK_EQ(p[1].game.times_spawned, 0);
    CHECK(has_lost_it(p[1]));
    p.check_no_mistakes();  // among others: nobody goes away from a generator that works
}

TEST(Follow_GroundAndThenNothingIsHeard) {
    Party p(2, 36);
    into_the_hub(p);
    p.host().core.on_terminal();
    REQUIRE(p.until(2, [&] { return p[1].game.grinding(); }));
    p.net.outage(1, 20);
    REQUIRE(p.until(8, [&] { return p[1].game.in_control(); }));
    CHECK_EQ(p[1].game.scenes_seen, 2);
}

TEST(Follow_ALevelThatHeHasMissedCompletely) {
    Party p(2, 16);
    into_the_hub(p);
    p[1].game.pace.build = 40;
    p.host().game.start_run(new_run(p.random, true));
    REQUIRE(p.until(60, [&] { return p.host().game.level == LevelState::Playing && p.host().game.in_control(); }));
    to_the_scoreboard(p, to_level(1));
    p.host().game.press(Game::Button::Continue);
    REQUIRE(p.until(30, [&] { return p.host().game.kind() == Kind::Facility && p.host().game.in_control(); }));
    CHECK(p[1].game.level == LevelState::Building && p[1].core.run_view().stage.stage == 1);
    p[1].game.pace.build = 3;
    REQUIRE_MSG(p.until(60, [&] { return p.all_ready(); }), "%s", p.describe().c_str());
    CHECK_EQ(p[1].game.xp, 0);  // straight on to the next one
    p.check_no_mistakes();
}

TEST(Follow_AGeneratorThatNeverEnds) {
    Party p(3, 17);
    into_the_hub(p);
    p[1].game.never_builds = true;
    p[1].game.pick_up(6);
    p.host().game.start_run(new_run(p.random, true));
    REQUIRE(p.until(60, [&] { return p.host().game.level == LevelState::Playing; }));
    CHECK(p.net.now - 1000 < 60);  // nobody has waited for him longer than twenty seconds
    REQUIRE(p.until(90, [&] { return !p[1].in_session(); }));
    CHECK(p[1].left_because.back().find("could not be built") != std::string::npos);
    p[1].game.never_builds = false;
    REQUIRE(p.until(20, [&] { return p[1].game.scene == kHub && p[1].game.in_control(); }));
    p.run(0.1);
    CHECK(p[1].game.carried.count(6) && !p[1].game.run);
    CHECK(p.together(2) && p.host().game.kind() == Kind::Facility);

    // The host's own: then everybody goes home.
    Party q(2, 18);
    into_the_hub(q);
    for (int i = 0; i < 2; i++) q[i].game.pick_up(i);
    q.host().game.never_builds = true;
    q.host().game.start_run(new_run(q.random, true));
    REQUIRE(q.until(100, [&] { return said(q.host().game, "Everybody goes back to the hub") && q.host().game.loading(); }));
    q.host().game.never_builds = false;
    REQUIRE(q.until(30, [&] { return q.host().game.scene == kHub && q.all_ready(); }));
    for (int i = 0; i < 2; i++) CHECK(q[i].game.carried == std::set<int>{i});
    q.check_no_mistakes();
}

TEST(Follow_LevelsThatAreNotTheSame) {
    Party p(3, 19);
    into_the_hub(p);
    p[2].game.other_level = true;
    p[2].game.pick_up(6);
    p.host().game.start_run(new_run(p.random, true));
    REQUIRE_MSG(p.until(60, [&] { return !p[2].in_session(); }), "%s", p.describe().c_str());
    CHECK(p[2].left_because.back().find("differs from the host's") != std::string::npos);
    CHECK_EQ(p[2].game.times_spawned, 0);  // he has never stood in it
    REQUIRE(p.until(20, [&] { return p[2].game.scene == kHub && p[2].game.in_control(); }));
    CHECK(p[2].game.carried.count(6));
    // The others play.
    REQUIRE(p.until(20, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
    CHECK(p.together(1) && p.host().game.said.empty());
    p.check_no_mistakes();
}

TEST(Follow_ASceneThatDoesNotGetReady) {
    // A client: he leaves, and nobody waits for him.
    Party p(3, 43);
    into_the_hub(p);
    p[1].game.never_ready = true;
    p.host().game.press_menu(kDuney);
    REQUIRE(p.until(20, [&] { return p.host().game.scene == kDuney && p.together(2) && p[2].game.in_control(); }));
    REQUIRE(p.until(70, [&] { return !p[1].in_session(); }));
    CHECK(p[1].left_because.back().find("could not be made ready") != std::string::npos);
    p.run(3);
    CHECK(p[1].game.scene == kDuney && p[1].game.in_control());
    p.check_no_mistakes();

    // The host: the session is over, and he goes on alone where he is.
    for (const bool in_a_level : {false, true}) {
        Party q(2, 44);
        into_the_hub(q);
        q.host().game.never_ready = true;
        if (in_a_level)
            q.host().game.start_run(new_run(q.random, true));
        else
            q.host().game.press_menu(kDuney);
        REQUIRE(q.until(90, [&] { return !q.host().in_session(); }));
        q.run(20);
        CHECK(q.host().game.kind() == (in_a_level ? Kind::Facility : Kind::Sandbox) && q.host().game.in_control());
        CHECK(!q[1].in_session() && q[1].game.in_control() && q[1].game.kind() != Kind::Facility);
        CHECK_EQ(q.host().left_because.size(), size_t(1));
        q.check_no_mistakes();
    }
}

TEST(Follow_AnOldSceneIsOpened) {
    // He has been there for a while, and what lies there gets its entities only now.
    for (const bool in_a_level : {false, true}) {
        Party p(2, 51);
        if (in_a_level) p.host().game.start_run(new_run(p.random, true));
        p.run(100);
        CHECK(p.host().game.in_control());
        p.host().game.pace.take_in = 2;
        const u32 visit = p.host().game.visit;
        p.open_with_everybody();
        REQUIRE_MSG(p.until(30, [&] { return p.all_ready(); }), "%s", p.describe().c_str());
        CHECK(p.host().in_session() && p.host().left_because.empty() && p.host().game.visit == visit);
        p.check_no_mistakes();
    }
}

TEST(Follow_WhatAppearsLaterIsNobodysBusiness) {
    // A case that is ejected has no entity in the frame in which it is born. The scene is open all the same.
    for (const bool in_a_level : {false, true}) {
        Party p(3, 52);
        in_a_level ? into_a_level(p) : into_the_hub(p);
        p.run(1);
        int frames = 0, hidden = 0, away = 0, grinders = 0, tubes = 0;
        p.each_frame = [&] {
            frames++;
            p.host().game.something_new();
            for (int i = 0; i < 3; i++) away += p[i].core.step() != Step::There;
            for (int i = 1; i < 3; i++) hidden += p.host().core.hides_body(rep::PeerId(i));
            grinders += p.host().core.show_of(1).grinds();
            tubes += p.host().core.show_of(1).take_tube();
        };
        p.run(70);
        CHECK_MSG(frames > 4000 && !hidden && !away, "%d frames: %d times a friend was not to be seen, %d times somebody was not there", frames, hidden, away);
        for (auto& m : p.all) CHECK(m->in_session() && m->left_because.empty());

        // A friend is ground for nothing, and the host sees all of it.
        tubes = 0;
        p[1].game.grind_past_the_mod(kDuney);
        p.run(5);
        CHECK_MSG(grinders > 40 && tubes == 1, "%d frames of a grinder, %d tubes", grinders, tubes);
        p.check_no_mistakes();
    }
}

TEST(Follow_AFeatureLooksAtTheSceneAnew) {
    // It was switched off and on again. That takes a while, and the world is open meanwhile.
    Party p(3, 53);
    into_the_hub(p);
    p.run(70);
    p.host().game.never_ready = p[1].game.never_ready = true;
    p.run(3);
    CHECK(p.all_ready() && p.host().left_because.empty() && p[1].left_because.empty());
    p.check_no_mistakes();
}

TEST(Follow_SwitchedOffAndOnAgain) {
    // He is in the world all the time, and his scene is the one that stands. Nothing has to be loaded again: what the
    // others have in it would be gone for him.
    for (const bool in_a_level : {false, true}) {
        Party p(3, 54);
        in_a_level ? into_a_level(p) : into_the_hub(p);
        p[1].game.pick_up(5);
        const u32 visit = p[1].game.visit;
        p.switch_off(1);
        p.run(3);
        CHECK(p[1].in_world() && p[1].core.world_here() == 0);
        p.switch_on(1);
        p.run(0.2);
        CHECK_MSG(p.together(1) && p[1].game.in_control(), "%s", p.describe().c_str());
        p.run(1);
        CHECK(p[1].game.visit == visit && !p[1].core.hides_body(0) && !p[1].core.hides_body(2) && !p.host().core.hides_body(1));
        CHECK(p[1].core.world_here() == p.host().core.world_here());
        CHECK(p[1].core.blocks_spawns() == in_a_level && p[1].core.saves_run() != in_a_level);
        // From here on everything is as it was.
        p[1].game.die();
        p.run(5);
        CHECK(p[1].game.dead);
        REQUIRE(p.until(10, [&] { return p[1].game.in_control(); }));
        if (in_a_level) {
            to_the_scoreboard(p, to_level(1));
            REQUIRE_MSG(p.until(20, [&] { return p.all_together(); }), "%s", p.describe().c_str());
            p.host().game.press(Game::Button::Continue);
        } else {
            p.host().game.start_run(new_run(p.random, true));
        }
        p.run(2);
        REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }), "%s", p.describe().c_str());
        CHECK(p[1].game.carried == std::set<int>{5});
        p.check_no_mistakes();
    }
}

TEST(Follow_SwitchedOnAgainSomewhereElse) {
    // While the feature was off he could go where he liked, and so could the host.
    enum Case { HeWentHome, HeCameBack, TheHostWentOn };
    for (const Case when : {HeWentHome, HeCameBack, TheHostWentOn}) {
        Party p(2, 59);
        into_the_hub(p);
        p.host().game.press_menu(kDuney);
        REQUIRE(p.until(20, [&] { return p.host().game.scene == kDuney && p.all_ready(); }));
        p.switch_off(1);
        if (when == TheHostWentOn) {
            p.host().game.press_menu(kHangar);
            p.run(6);
            CHECK(p[1].game.scene == kDuney && p[1].game.in_control());
        } else {
            p[1].game.press_menu(kHub);
            REQUIRE(p.until(10, [&] { return p[1].game.scene == kHub && !p[1].game.loading(); }));
            if (when == HeCameBack) {  // the same place, but another visit
                p[1].game.press_menu(kDuney);
                REQUIRE(p.until(10, [&] { return p[1].game.scene == kDuney && !p[1].game.loading(); }));
            }
            CHECK(p[1].in_world());
        }
        const u32 visit = p[1].game.visit;
        p.switch_on(1);
        REQUIRE_MSG(p.until(20, [&] { return p.all_ready(); }), "%d:%s", int(when), p.describe().c_str());
        CHECK_EQ(p[1].game.visit, visit + 1);
        CHECK(p[1].longest_dark < 3);
        p.run(1);
        CHECK(!p[1].core.hides_body(0));
        p.check_no_mistakes();
    }
}

TEST(Follow_WhichWorldTheSceneBelongsTo) {
    // The other features write what they see in the scene into the world, and the other way round. They must never do
    // that with the wrong one of two that follow each other.
    Party p(3, 45);
    p[2].game.pace = {.load = 3, .load_spread = 0};
    std::map<std::pair<int, rep::WorldId>, u32> visits;
    int answers = 0;
    p.each_frame = [&] {
        for (auto& m : p.all) {
            const rep::WorldId world = m->core.world_here();
            if (m->core.step() == Step::There) CHECK(world == m->registry->world() || m->game.loading());
            if (world == 0) continue;
            answers++;
            CHECK(m->in_session() && world == m->registry->world() && !m->game.loading());
            const auto info = scene::decode_world(m->registry->world_description());
            CHECK(info && info->scene == m->game.scene);
            if (m->game.level == LevelState::Built || m->game.level == LevelState::Playing) CHECK(info->run->level()->level.back() == char('1' + m->game.run->info.stage.stage));
            const auto [at, first] = visits.try_emplace({m->number, world}, m->game.visit);
            CHECK_EQ(at->second, m->game.visit);  // one world is one visit
        }
    };
    CHECK_EQ(p.host().core.world_here(), rep::WorldId(0));
    into_the_hub(p);
    for (const std::string& to : {kDuney, kDuney, kHangar}) {
        p.host().game.press_menu(to);
        const rep::WorldId next = p.host().registry->world();
        CHECK(next != 0 && p.host().core.world_here() == 0);  // the old scene still stands, the new world is open
        p.run(2);
        REQUIRE(p.until(20, [&] { return p.host().game.scene == to && p.all_ready(); }));
        CHECK_EQ(p[2].core.world_here(), next);
    }
    p.host().game.raw_reload();
    p.run(1);
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    p.host().game.press_menu(kHub);
    REQUIRE(p.until(20, [&] { return p.host().game.scene == kHub && p.all_ready(); }));
    p.host().game.start_run(new_run(p.random, true));
    p.run(2);
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
    to_the_scoreboard(p, to_level(1));
    REQUIRE(p.until(20, [&] { return p.all_together(); }));
    p.host().game.press(Game::Button::Continue);
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
    CHECK(answers > 1000);
    p.leave(0);
    p.step(p.frame);
    for (auto& m : p.all) CHECK_EQ(m->core.world_here(), rep::WorldId(0));
}

TEST(Follow_SomethingThatHisGameDoesNotHave) {
    Party p(3, 20);
    into_the_hub(p);
    p[1].game.lacks = kDuney;
    p.host().game.press_menu(kDuney);
    REQUIRE(p.until(20, [&] { return p.host().game.scene == kDuney && p.all_ready(); }));
    CHECK(!p[1].in_session() && p[1].game.scene == kHub && p[1].game.in_control());
    CHECK(p[1].left_because.back().find("Sandbox_Duney") != std::string::npos);
    CHECK(p[1].left_because.back().find("the same version") != std::string::npos);
    CHECK(p.together(2));

    Party q(2, 21);
    into_the_hub(q);
    q[1].game.lacks = "extref://footlong.base/FLevel_1";
    q.host().game.start_run(new_run(q.random, true));
    REQUIRE(q.until(20, [&] { return !q[1].in_session(); }));
    REQUIRE(q.until(5, [&] { return q[1].game.in_control(); }));
    CHECK(q[1].game.scene == kHub && q[1].game.cash == 1000 && !q[1].game.run);
    q.check_no_mistakes();

    // The host has it out of a pack beside the game. Then no other version helps.
    Party r(2, 23);
    into_the_hub(r);
    r[1].game.lacks = kDuney;
    r[1].game.lacks_as = "extref://footlong.preorder_meta/SceneDef_Yard";
    r.host().game.press_menu(kDuney);
    REQUIRE(r.until(20, [&] { return !r[1].in_session(); }));
    CHECK_MSG(r[1].left_because.back() == "This comes from a pack that you do not have. (SceneDef_Yard)", "%s", r[1].left_because.back().c_str());
}

TEST(Follow_WordsHeDoesNotUnderstand) {
    Party p(2, 22);
    into_the_hub(p);
    const u8 nonsense[] = {99, 1, 2, 3};
    p.host().registry->open_world(nonsense);
    REQUIRE(p.until(5, [&] { return !p[1].in_session(); }));
    CHECK(!p[1].left_because.back().empty());
    CHECK(p[1].game.scene == kHub && p[1].game.in_control());
}

TEST(Follow_TheHostIsGoneInARun) {
    for (const bool dies : {false, true}) {
        Party p(3, 23);
        into_a_level(p);
        p[1].game.pick_up(7);
        if (dies) p[1].game.die();
        p.run(1);
        p.leave(0);
        REQUIRE_MSG(p.until(20, [&] { return p[1].game.scene == kHub && p[2].game.scene == kHub && p[1].game.in_control(); }), "%s", p.describe().c_str());
        p.run(0.1);
        CHECK(p[1].game.carried.count(7));
        CHECK(!p[1].game.run && !p[2].game.run);
        CHECK(!p[1].game.custom_death);
        // The host plays on alone.
        CHECK(p.host().game.kind() == Kind::Facility && p.host().game.in_control());
        p.check_no_mistakes();
    }
}

TEST(Follow_TheHostIsGoneFromASandbox) {
    Party p(2, 24);
    into_the_hub(p);
    p.host().game.press_menu(kDuney);
    REQUIRE(p.until(20, [&] { return p.host().game.scene == kDuney && p.all_ready(); }));
    p.leave(0);
    p.run(10);
    CHECK(p[1].game.scene == kDuney && p[1].game.in_control());
    CHECK_EQ(p[1].game.scenes_seen, 3);
    // Now he can go where he likes.
    p[1].game.pull_lever(kHub, Keep::Nothing);
    CHECK(p.until(10, [&] { return p[1].game.scene == kHub; }));
    CHECK(p[1].game.said.empty());
    p.check_no_mistakes();
}

TEST(Follow_TheHostIsGoneOnTheScoreboard) {
    Party p(2, 25);
    into_a_level(p);
    to_the_scoreboard(p, to_level(1));
    REQUIRE(p.until(10, [&] { return p.all_together(); }));
    p.leave(0);
    REQUIRE(p.until(20, [&] { return p[1].game.scene == kHub && p[1].game.in_control(); }));
    p.run(0.1);
    CHECK(!p[1].game.run);
    p.check_no_mistakes();
}

TEST(Follow_TheHostIsGoneWhileTheLevelEnds) {
    Party p(2, 26);
    into_a_level(p);
    p[1].game.pick_up(8);
    p[1].game.put_into_tube(8);
    p.host().game.walk_to_exit();
    p[1].game.at_the_exit = true;
    p.run(0.3);
    p.host().game.pull_exit(to_level(1));
    REQUIRE(p.until(10, [&] { return p.host().game.loading(); }));
    REQUIRE(p.until(1, [&] { return p[1].worlds == 3; }));
    p.leave(0);
    REQUIRE(p.until(20, [&] { return p[1].game.scene == kHub && p[1].game.in_control(); }));
    CHECK_EQ(p[1].game.xp, 1);  // what he had earned he has
    CHECK(p[1].game.stash.count(8));
    p.check_no_mistakes();
}

TEST(Follow_BackWhileHisLevelEnds) {
    // The game has dropped the way to the results. Before it is tried again he is in a new session, and the host is in
    // the next level already.
    Party p(2, 42);
    into_a_level(p);
    p[1].game.pick_up(8);
    p[1].game.put_into_tube(8);
    p.host().game.walk_to_exit();
    p[1].game.at_the_exit = true;
    p[1].game.drops_next = true;
    p.host().game.pace = {.load = 0.05, .load_spread = 0};
    p.run(0.3);
    p.host().game.pull_exit(to_level(1));
    REQUIRE(p.until(15, [&] { return p[1].game.level == LevelState::Finished; }));
    REQUIRE(p.until(0.5, [&] { return p.host().game.kind() == Kind::Scoreboard; }));
    p.host().game.press(Game::Button::Continue);
    p[1].game.coming_back = true;
    p.net.lose(1);
    p[1].game.drops_next = true;  // the end of the session is a reason to try at once
    p.run(0.1);
    p[1].game.coming_back = false;
    CHECK(p[1].game.level == LevelState::Finished && !p[1].game.loading());
    p.join(1);
    REQUIRE(p.until(40, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
    CHECK_EQ(p[1].game.xp, 1);  // he has been to the results on his way
    CHECK(p[1].game.stash.count(8));
    p.check_no_mistakes();
}

TEST(Follow_BackAfterALostConnection) {
    Party p(2, 27);
    into_a_level(p);
    p[1].game.pick_up(9);
    p[1].game.coming_back = true;
    p.net.lose(1);
    p.run(15);
    CHECK(!p[1].in_session() && p[1].game.kind() == Kind::Facility);  // he waits there
    p[1].game.coming_back = false;
    p.join(1);
    REQUIRE(p.until(60, [&] { return p.all_ready(); }));
    CHECK(p.together(1) && p[1].game.carried.count(9));
    CHECK_EQ(p[1].game.paid.size(), size_t(1));

    p[1].game.coming_back = true;
    p.net.lose(1);
    p.run(15);
    p[1].game.coming_back = false;  // in vain
    REQUIRE(p.until(20, [&] { return p[1].game.scene == kHub && p[1].game.in_control(); }));
    CHECK(p[1].game.carried.count(9));
    p.check_no_mistakes();
}

TEST(Follow_WhoseRunItIs) {
    // Whoever stands in the middle of one of his own is asked before he joins somebody.
    Party p(2, 57);
    Game& g = p[1].game;
    const scene::Core& core = p[1].core;
    CHECK(!core.in_own_run());
    g.start_run(new_run(p.random, true));
    REQUIRE(p.until(30, [&] { return g.level == LevelState::Playing && g.in_control(); }));
    CHECK(core.in_own_run() && core.saves_run());
    g.walk_to_exit();
    g.pull_exit(to_level(1));
    REQUIRE(p.until(10, [&] { return g.kind() == Kind::Scoreboard; }));
    p.run(1);
    CHECK(core.in_own_run() && core.saves_run());
    g.press(Game::Button::ExitToHub);
    REQUIRE(p.until(10, [&] { return g.scene == kHub && g.in_control(); }));
    p.run(0.1);
    CHECK(!core.in_own_run());

    into_a_level(p);
    CHECK(!core.in_own_run() && !core.saves_run());  // he is a guest
    g.coming_back = true;
    p.net.lose(1);
    p.run(1);
    CHECK(!p[1].in_session() && g.kind() == Kind::Facility && !core.in_own_run() && !core.saves_run());  // it is still the host's
    // He goes home and begins one of his own. Nobody takes him out of it unasked.
    g.press_menu(kHub);
    REQUIRE(p.until(10, [&] { return g.scene == kHub && g.in_control(); }));
    p.run(0.1);
    CHECK(g.coming_back && g.left_because.empty());
    g.start_run(new_run(p.random, true));
    REQUIRE(p.until(30, [&] { return g.level == LevelState::Playing && g.in_control(); }));
    CHECK(!g.coming_back && g.left_because == "You have begun a run of your own.");
    p.run(5);
    CHECK(core.in_own_run() && core.saves_run() && g.kind() == Kind::Facility);
    p.check_no_mistakes();
}

TEST(Follow_TheHostLoadsAgainWithoutAWord) {
    Party p(2, 28);
    into_the_hub(p);
    p.host().game.raw_reload();  // SceneManager.LoadScene, past everything
    p.run(2);
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    CHECK_EQ(p[1].worlds, 2);
    CHECK_EQ(p[1].game.visit, 3u);
    p.check_no_mistakes();
}

TEST(Follow_TheMainMenuEndsTheSession) {
    Party p(3, 29);
    into_the_hub(p);
    p[2].game.press_menu(kStart);  // the pause menu of a client: he wants out
    REQUIRE(p.until(20, [&] { return p[2].game.kind() == Kind::Start; }));
    CHECK(!p[2].in_session() && p.together(1));
    p.host().game.press_menu(kStart);
    REQUIRE(p.until(20, [&] { return p.host().game.kind() == Kind::Start; }));
    p.run(5);
    CHECK(!p.host().in_session() && !p[1].in_session());
    CHECK(p[1].game.scene == kHub && p[1].game.in_control());
    CHECK(p[2].game.kind() == Kind::Start);
    p.check_no_mistakes();
}

TEST(Follow_NobodyIsFetchedFromTheMainMenu) {
    // The session takes a moment to end, and the menu is loaded faster than that.
    for (const int who : {0, 1}) {
        Party p(2, 37);
        into_the_hub(p);
        p[who].leaves_in = 4;
        p[who].game.pace = {.load = 0.3, .load_spread = 0};
        p[who].game.press_menu(kStart);
        p.run(3.5);
        CHECK(p[who].in_session() && p[who].game.kind() == Kind::Start && !p[who].game.loading());
        p.run(10);
        CHECK(!p[who].in_session() && p[who].game.kind() == Kind::Start && !p[who].game.loading());
        CHECK_EQ(p[who].left_because.size(), size_t(1));
        p.check_no_mistakes();
    }
}

TEST(Follow_WhoIsInTheMainMenuDoesNotPlay) {
    // The mod tries to get back in, and he goes to the main menu instead.
    Party p(2, 39);
    into_a_level(p);
    p[1].game.coming_back = true;
    p.net.lose(1);
    REQUIRE(p.until(2, [&] { return !p[1].in_session(); }));
    p[1].game.press_menu(kStart);
    CHECK(!p[1].game.coming_back);
    REQUIRE(p.until(10, [&] { return p[1].game.kind() == Kind::Start; }));
    p.run(5);
    CHECK(p[1].game.kind() == Kind::Start && !p[1].game.loading());

    // He was let in while the main menu was loading.
    Party q(2, 40);
    q.open_session();
    q[1].leaves_in = 1;
    q[1].game.press_menu(kStart);
    q.run(0.3);
    q.join(1);
    REQUIRE(q.until(10, [&] { return q[1].game.kind() == Kind::Start; }));
    REQUIRE(q.until(2, [&] { return !q[1].in_session(); }));
    q.run(5);
    CHECK(q[1].game.kind() == Kind::Start && !q[1].game.loading());
    CHECK_EQ(q[1].left_because.size(), size_t(1));
    q.check_no_mistakes();
}

TEST(Follow_HeGoesHomeByHimself) {
    for (const bool in_vain : {false, true}) {
        Party p(2, 38);
        into_a_level(p);
        p[1].game.pick_up(5);
        p[1].game.coming_back = in_vain;  // the mod tries to get back in, and he does not want to wait for that
        p.net.lose(1);
        REQUIRE(p.until(2, [&] { return !p[1].in_session(); }));
        const int scenes = p[1].game.scenes_seen;
        p[1].game.transition(kHub, Keep::Player, false);
        CHECK(p[1].game.loading());
        REQUIRE(p.until(10, [&] { return p[1].game.scene == kHub && p[1].game.in_control(); }));
        p.run(2);
        p[1].game.coming_back = false;
        p.run(10);
        CHECK_EQ(p[1].game.scenes_seen, scenes + 1);
        CHECK(!p[1].game.run && p[1].game.carried.count(5));
        p.check_no_mistakes();
    }
}

TEST(Follow_WhoQuitsAtTheResultsGoesHome) {
    // The run cannot be saved for him, and on the way to the main menu he would lose what he carries.
    enum Case { InTheSession, HostIsLost, HostHasGone, HostsOnHimself };
    for (const Case when : {InTheSession, HostIsLost, HostHasGone, HostsOnHimself}) {
        Party p(3, 30);
        into_a_level(p);
        for (int i = 0; i < 3; i++) p[i].game.pick_up(10 + i);
        if (when == HostsOnHimself) {
            // The host has gone, and he opens a session of his own before he is fetched home.
            p.leave(0);
            p.run(0.5);
            REQUIRE(p[1].game.kind() == Kind::Facility && !p[1].game.loading());
            p.open_session_of(1);
            REQUIRE_MSG(p.until(20, [&] { return p[1].in_world() && p[1].game.in_control(); }), "%s", p.describe().c_str());
            p[1].game.walk_to_exit();
            p[1].game.pull_exit(to_level(1));
            REQUIRE_MSG(p.until(20, [&] { return p[1].game.kind() == Kind::Scoreboard && p[1].in_world(); }), "%s", p.describe().c_str());
        } else {
            to_the_scoreboard(p, to_level(1));
            REQUIRE(p.until(10, [&] { return p.all_together(); }));
        }
        if (when == HostIsLost) {
            p[1].game.coming_back = true;
            p.net.lose(1);
            p.run(5);
            CHECK(!p[1].in_session() && p[1].game.kind() == Kind::Scoreboard);
        }
        if (when == HostHasGone) p.leave(0);
        p[1].game.quit_from_scoreboard();
        REQUIRE_MSG(p.until(20, [&] { return p[1].game.scene == kHub && p[1].game.in_control(); }), "%d:%s", int(when), p.describe().c_str());
        p.run(3);
        CHECK(!p[1].in_session() && p[1].game.scene == kHub);
        CHECK_MSG(p[1].game.carried == std::set<int>{11}, "%d: he has %d things", int(when), int(p[1].game.carried.size()));
        CHECK_EQ(p[1].game.saved_run, 0u);
        CHECK(p[1].game.losses.empty() && !p[1].game.run);
        if (when == InTheSession) {
            CHECK_EQ(p[1].left_because.back(), std::string("Saved. You can come back when the host goes on."));
            CHECK(p.together(2));
            p.host().game.quit_from_scoreboard();
            p.run(20);
            CHECK(p.host().game.kind() == Kind::Start && p.host().game.saved_run != 0);
        }
        p.check_no_mistakes();
    }
}

TEST(Follow_TheRunOfALostHostIsForgotten) {
    // As soon as he begins one of his own nothing is borrowed any more, and that one is saved.
    enum Case { HostsOnInTheLevel, TriesAgainAtTheResults, TheHostIsGivenUpWhileItLoads };
    for (const Case when : {HostsOnInTheLevel, TriesAgainAtTheResults, TheHostIsGivenUpWhileItLoads}) {
        Party p(2, 58);
        into_a_level(p);
        Game& g = p[1].game;
        const scene::Core& core = p[1].core;
        const u64 hosts = g.run->info.id;
        if (when == HostsOnInTheLevel) {
            p.leave(0);
            p.run(0.5);
            p.open_session_of(1);  // before he is fetched home
            REQUIRE_MSG(p.until(20, [&] { return p[1].in_world() && g.in_control(); }), "%s", p.describe().c_str());
            CHECK(!core.saves_run() && g.run->info.id == hosts);
            g.press_menu(kHub);
            REQUIRE(p.until(20, [&] { return g.scene == kHub && p[1].in_world() && g.in_control(); }));
            g.start_run(new_run(p.random, true));
        } else {
            to_the_scoreboard(p, to_level(1));
            REQUIRE(p.until(10, [&] { return p.all_together(); }));
            g.coming_back = true;
            p.net.lose(1);
            p.run(2);
            CHECK(!core.saves_run());
            g.press(Game::Button::Restart);
            if (when == TheHostIsGivenUpWhileItLoads) p.run(0.1), g.coming_back = false;  // nobody takes him home out of what is his
        }
        REQUIRE_MSG(p.until(40, [&] { return g.level == LevelState::Playing && g.in_control() && g.run->info.id != hosts; }), "%d:%s", int(when), p.describe().c_str());
        CHECK_MSG(core.saves_run(), "%d", int(when));
        g.coming_back = false;  // nobody comes back any more, and nobody fetches him out of it
        p.run(20);
        CHECK_MSG(g.kind() == Kind::Facility && g.in_control(), "%d:%s", int(when), p.describe().c_str());
        g.walk_to_exit();
        g.pull_exit(to_level(1));
        REQUIRE_MSG(p.until(20, [&] { return g.kind() == Kind::Scoreboard && (!p[1].in_session() || p[1].in_world()); }), "%d:%s", int(when), p.describe().c_str());
        p.run(1);
        const u64 own = g.run->info.id;
        g.quit_from_scoreboard();
        REQUIRE_MSG(p.until(20, [&] { return g.kind() == Kind::Start; }), "%d:%s", int(when), p.describe().c_str());
        CHECK_EQ(g.saved_run, own);
        p.check_no_mistakes();
    }
}

TEST(Follow_AClientDoesNothingByHimself) {
    Party p(2, 31);
    into_the_hub(p);
    Game& g = p[1].game;
    const u32 visit = g.visit;
    g.pull_lever(kDuney, Keep::Player);
    CHECK(!g.grinding() && g.said.size() == 1);  // stopped at the lever, and told why
    CHECK(said(g, "The host leads the way"));
    p.run(1.5);
    g.press_menu(kDuney);
    p.run(1.5);
    g.start_run(new_run(p.random, true));
    p.run(1.5);
    CHECK_EQ(g.said.size(), size_t(3));
    CHECK(!p[1].core.on_panel());
    p.run(5);
    CHECK(g.visit == visit && !g.loading() && !g.run && g.cash == 1000);
    CHECK(!p[1].core.stops_time());

    // The host may.
    CHECK(p.host().core.on_panel());
    CHECK(p.host().core.saves_run() && !p.host().core.stops_time());

    p.host().game.start_run(new_run(p.random, true));
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
    CHECK(!p[1].core.saves_run());
    g.press_menu(kHub);  // "return to hub" of the pause menu
    p.run(3);
    CHECK(p.together(1) && g.in_control());
    to_the_scoreboard(p, to_level(1));
    REQUIRE(p.until(10, [&] { return p.all_together(); }));
    p.run(2);
    for (const auto button : {Game::Button::Continue, Game::Button::ExitToHub, Game::Button::Restart}) g.press(button);
    CHECK(said(g, "The host decides"));
    p.run(3);
    CHECK(p.together(1) && p[1].game.run->info.stage.stage == 0);
    p.check_no_mistakes();
}

TEST(Follow_AGrinderThatNobodyHasStopped) {
    Party p(2, 32);
    into_the_hub(p);
    p[1].game.grind_past_the_mod(kDuney);
    p.run(2);
    CHECK(said(p[1].game, "The host leads the way"));
    REQUIRE_MSG(p.until(3, [&] { return p[1].game.in_control(); }), "%s", p.describe().c_str());
    CHECK(p.together(1));
    p.check_no_mistakes();
}

TEST(Follow_FetchedFromAGrinderOfTheScene) {
    // He stands on the one that leads to the hub when the host goes somewhere else.
    Party p(2, 50);
    into_the_hub(p);
    p.host().game.press_menu(kDuney);
    REQUIRE(p.until(20, [&] { return p.host().game.scene == kDuney && p.all_ready(); }));
    p[1].game.terminal = kHub;
    p.host().game.pull_lever(kHangar, Keep::Nothing);
    p.run(2);
    REQUIRE(p.until(20, [&] { return p.host().game.scene == kHangar && p.all_ready(); }));
    CHECK(p[1].game.said.empty());
    CHECK_EQ(p[1].game.scenes_seen, 4);
    p.check_no_mistakes();
}

TEST(Follow_WithoutASessionNothingIsDifferent) {
    Party p(1, 33);
    Game& g = p.host().game;
    const scene::Core& core = p.host().core;
    CHECK(!core.blocks_spawns() && !core.dark() && core.stops_time() && core.saves_run());
    CHECK(!core.difficulty() && core.run_entity() == rep::kNoEntity && core.status().empty());
    g.start_run(new_run(p.random, true));
    REQUIRE(p.until(30, [&] { return g.level == LevelState::Playing; }));
    CHECK_IN_RANGE(p.net.now - 1000, 5, 15);
    CHECK(!g.custom_death);
    g.pull_exit(to_level(1));
    REQUIRE(p.until(10, [&] { return g.kind() == Kind::Scoreboard; }));
    g.press(Game::Button::Continue);
    REQUIRE(p.until(30, [&] { return g.level == LevelState::Playing && g.in_control(); }));
    g.die();
    REQUIRE(p.until(10, [&] { return g.kind() == Kind::Scoreboard; }));
    CHECK_EQ(g.lost_runs, 1);
    g.press(Game::Button::ExitToHub);
    REQUIRE(p.until(10, [&] { return g.kind() == Kind::Hub; }));
    g.press_menu(kDuney);
    REQUIRE(p.until(10, [&] { return g.scene == kDuney; }));
    CHECK(g.said.empty() && g.run);
    CHECK_EQ(g.revivals, 0);
}

TEST(Follow_AHostAlonePlaysTheStockGame) {
    Party p(2, 34);
    p.open_session();
    Game& g = p.host().game;
    p.run(1);
    CHECK(!g.custom_death && p.host().core.stops_time());
    g.start_run(new_run(p.random, true));
    REQUIRE(p.until(30, [&] { return g.level == LevelState::Playing && g.in_control(); }));
    g.die();
    REQUIRE(p.until(10, [&] { return g.kind() == Kind::Scoreboard; }));
    CHECK_EQ(g.lost_runs, 1);
    CHECK(!g.run->results.begin()->second.together);  // the game has done it by itself, in its own time
    CHECK_EQ(g.revivals, 0);
    CHECK(g.said.empty());
}
