// Whoever is out until the next level: how he comes back into the level, and how he goes about near somebody who lives.
#include <algorithm>
#include <cmath>

#include "party.hpp"

using namespace made_up;
using run::Phase;
using run::Respawns;

namespace {

run::Exit to_level(int stage) { return {.to_hub = false, .stage = {0, stage}}; }

/// Nobody in it has more than one life.
void into_a_level(Party& p) {
    p.host().game.rules.respawns = Respawns::None;
    p.open_with_everybody();
    REQUIRE_MSG(p.until(20, [&] { return p.all_ready(); }), "in the hub:%s", p.describe().c_str());
    p.host().game.start_run(new_run(p.random, true));
    p.run(2);
    REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }), "in the level:%s", p.describe().c_str());
    p.run(1);
}
Vec3 at(Party& p, int who) { return p[who].game.stands_at.value_or(Vec3{}); }
float apart(Party& p, int a, int b) { return distance(at(p, a), at(p, b)); }
bool haunts(Party& p, int who) { return p[who].game.haunted_at >= p[who].game.real - 0.1; }

/// He dies, and watches.
void watches(Party& p, int who) {
    p[who].game.die();
    REQUIRE(p.until(5, [&] { return p[who].core.haunts(); }));
}

}  // namespace

TEST(Watch_BeginsAfterThreeSeconds) {
    for (const int who : {0, 1}) {
        Party p(2, 301);
        into_a_level(p);
        Game& g = p[who].game;
        g.stands_at = Vec3{3, 0, 0};
        p[1 - who].game.stands_at = Vec3{40, 0, 0};
        g.die();
        const double died = p.net.now;
        p.run(0.3);
        CHECK_EQ(g.cards_left, 1);
        REQUIRE(p.until(5, [&] { return haunts(p, who); }));
        CHECK_IN_RANGE(p.net.now - died, 2.95, 3.1);
        p.run(0.5);
        // He stands beside the other one, and it was dark once.
        REQUIRE(g.carries.size() == 1);
        CHECK_MSG(apart(p, 0, 1) < 3, "%.1f m apart", apart(p, 0, 1));
        CHECK_EQ(int(p[who].core.watched()), 1 - who);
        p.run(60);
        CHECK(g.carries.size() == 1 && haunts(p, who));
        CHECK_EQ(g.revivals, 0);
        // It is over when the level is.
        p[1 - who].game.walk_to_exit();
        p.run(0.2);
        p[1 - who].game.pull_exit(to_level(1));
        REQUIRE(p.until(20, [&] { return p.host().game.kind() == Kind::Scoreboard && p.all_together(); }));
        CHECK(!p[who].core.haunts() && p[who].core.watched() == rep::kNoPeer);
        p.check_no_mistakes();
    }
}

/// He sees somebody near him already: nothing moves, and it does not go dark.
TEST(Watch_NothingMovesWhenHeIsThere) {
    Party p(2, 302);
    into_a_level(p);
    p[1].game.stands_at = Vec3{3, 0, 0};
    p[0].game.stands_at = Vec3{12, 0, 0};
    watches(p, 1);
    p.run(30);
    CHECK(p[1].game.carries.empty() && p[1].core.watched() == 0);
    p.check_no_mistakes();
}

TEST(Watch_WhenHeIsBroughtAlong) {
    Party p(2, 303);
    into_a_level(p);
    Game &me = p[1].game, &he = p[0].game;
    me.stands_at = he.stands_at = Vec3{5, 0, 0};
    watches(p, 1);
    const auto after = [&](double most) {
        const size_t before = me.carries.size();
        const double since = p.net.now;
        return p.until(most, [&] { return me.carries.size() > before; }) ? p.net.now - since : 1e9;
    };
    // Too far away: at once.
    p.run(3);
    he.stands_at = Vec3{21, 0, 0};
    double took = after(2);
    CHECK_MSG(took < 0.3, "%.2f s", took);
    CHECK(apart(p, 0, 1) < 3);
    // On another floor: after five seconds, and not when he is back before.
    p.run(3);
    he.stands_at = Vec3{21, 3, 0};
    p.run(4);
    CHECK_EQ(me.carries.size(), size_t(1));
    he.stands_at = Vec3{21, 0, 0};
    p.run(1);
    he.stands_at = Vec3{21, 3, 0};
    took = after(8);
    CHECK_IN_RANGE(took, 4.8, 5.3);
    // Behind a wall: the same, but not while he is beside him.
    p.run(3);
    bool wall = true;
    me.in_sight = [&](Vec3, Vec3) { return !wall; };
    p.run(10);
    CHECK_EQ(me.carries.size(), size_t(2));
    he.stands_at = *he.stands_at + Vec3{8, 0, 0};
    took = after(8);
    CHECK_IN_RANGE(took, 4.8, 5.5);
    // He asks that only now and then.
    const int looks = me.looks;
    p.run(10);
    CHECK_IN_RANGE(me.looks - looks, 20, 42);
    p.check_no_mistakes();
}

TEST(Watch_NotMoreOftenThan) {
    Party p(2, 304);
    into_a_level(p);
    Game &me = p[1].game, &he = p[0].game;
    watches(p, 1);
    const size_t before = me.carries.size();
    p.each_frame = [&] { he.stands_at = *he.stands_at + Vec3{0.5f, 0, 0}; };  // 30 m/s
    p.run(20);
    const size_t times = me.carries.size() - before;
    CHECK_MSG(times >= 8 && times <= 11, "%d times in 20 seconds", int(times));
    p.check_no_mistakes();
}

/// No place beside him: nothing happens, and it does not go dark. The same when the only place is where he stands himself.
TEST(Watch_NoDarkWithoutAPlace) {
    for (const bool none : {true, false}) {
        Party p(2, 305);
        into_a_level(p);
        Game &me = p[1].game, &he = p[0].game;
        int asked = 0;
        me.finds_place = [&](Vec3, Vec3) -> std::optional<Pose> {
            asked++;
            return none ? std::nullopt : std::optional(Pose{*me.stands_at + Vec3{1, 0, 0}, {}});
        };
        he.stands_at = Vec3{40, 0, 0};
        watches(p, 1);
        p.run(20);
        CHECK(me.carries.empty());
        CHECK_MSG(asked > 20 && asked < 60, "asked %d times", asked);
        // As soon as there is one he is there.
        me.finds_place = [](Vec3 feet, Vec3) { return Pose{feet + Vec3{0, 0, 2}, {}}; };
        CHECK(p.until(3, [&] { return me.carries.size() == 1; }));
        p.check_no_mistakes();
    }
}

/// Of three who live: first the nearest one, and with the button the next one by his number. When he dies or goes, after a moment the nearest.
TEST(Watch_NextFriend) {
    Party p(4, 306);
    into_a_level(p);
    Game& me = p[1].game;
    me.stands_at = Vec3{0, 0, 0.5f};
    p[0].game.stands_at = Vec3{30, 0, 0};
    p[2].game.stands_at = Vec3{12, 0, 0};
    p[3].game.stands_at = Vec3{60, 0, 0};
    watches(p, 1);
    p.run(1);
    CHECK_EQ(int(p[1].core.watched()), 2);
    CHECK(me.carries.empty());
    const auto press = [&](int expected) {
        p.run(2.2);
        const size_t before = me.carries.size();
        me.presses_next = true;
        p.run(0.5);
        CHECK_EQ(int(p[1].core.watched()), expected);
        CHECK(me.carries.size() == before + 1 && apart(p, 1, expected) < 3);
    };
    press(3), press(0), press(2);
    // He is with him and has walked a little: the button brings him to the next one, and when there is only one, to him.
    p[2].game.die();
    p.run(1);
    CHECK_EQ(int(p[1].core.watched()), 2);  // for a moment he sees him lie there
    p.run(2);
    CHECK_EQ(int(p[1].core.watched()), 0);
    CHECK(apart(p, 1, 0) < 3);
    p.leave(3);
    p.run(3);
    me.stands_at = *me.stands_at + Vec3{6, 0, 0};
    press(0);
    // Nobody hears anything of him for a while: he stays where he is.
    const size_t before = me.carries.size();
    p.net.outage(1, 20);
    p.run(18);
    CHECK_EQ(me.carries.size(), before);
    p.run(6);
    // A press in the pause menu waits until that is closed.
    me.menu_is_open = true;
    me.stands_at = *me.stands_at + Vec3{30, 0, 0};
    p.run(5);
    CHECK_EQ(me.carries.size(), before);
    me.menu_is_open = false;
    p.run(1);
    CHECK_EQ(me.carries.size(), before + 1);
    p.check_no_mistakes();
}

/// He walks off an edge, or into a pit. Beside the other one is best, else where he stood last.
TEST(Watch_Falls) {
    Party p(2, 307);
    into_a_level(p);
    Game &me = p[1].game, &he = p[0].game;
    watches(p, 1);
    p.run(4);
    const Vec3 stood = *me.stands_at;
    me.in_the_air = true;
    p.run(1.0);
    CHECK_EQ(me.carries.size(), size_t(0));  // a jump
    p.run(0.4);
    CHECK(me.carries.size() == 1 && apart(p, 0, 1) < 3);
    me.finds_place = [](Vec3, Vec3) { return std::nullopt; };
    p.run(1);  // sooner than two seconds after the last time
    const Vec3 last = *me.stands_at;
    me.in_the_air = true;
    me.stands_at = last - Vec3{0, 6, 0};
    p.run(1.4);
    CHECK(me.carries.size() == 2 && distance(*me.stands_at, last) < 0.01f);
    (void)stood;
    // In slow motion a jump takes longer.
    he.crush_capsule(0.2f, 30);
    p.run(1);
    me.in_the_air = true;
    p.run(4);
    CHECK_EQ(me.carries.size(), size_t(2));
    p.check_no_mistakes();
}

/// He has been away, and is out in the level that he comes back into: no tube lets him out. He lies at once where his tube would have let him out, and watches. Nobody sees
/// him, and it stays dark until he is beside somebody.
TEST(Back_LaidDownBelowHisTube) {
    for (const bool shares : {false, true}) {
        Party p(3, 308);
        if (shares) p.host().game.room = [](const Pose&) { return false; };
        into_a_level(p);
        Game& g = p[1].game;
        g.pick_up(8);
        g.die();
        p.run(4);
        p.lose(1, 0.5, true);
        p.run(3);
        CHECK(haunts(p, 1) && p[1].core.death().out);  // he may walk about while the mod tries to get back in
        const size_t tubes = g.tubes.size();
        const int cries = g.hands_opened;
        p[0].game.stands_at = Vec3{30, 0, 0};
        p[2].game.stands_at = Vec3{50, 0, 0};
        bool seen = false, light = false;
        const size_t carries = g.carries.size();
        p.each_frame = [&] {
            if (!p[1].in_world()) return;
            const Life life = p.host().game.life_of(1);
            seen |= life == Life::Alive || life == Life::Arriving;
            light |= g.level == LevelState::Playing && !p[1].core.dark() && g.carries.size() == carries;
        };
        p.join(1);
        REQUIRE_MSG(p.until(60, [&] { return p[1].in_world() && p[1].core.haunts(); }), "%s", p.describe().c_str());
        p.run(1);
        CHECK(!seen && !light);
        CHECK_EQ(g.laid_down, 1);
        CHECK_EQ(g.tubes.size(), tubes);
        CHECK(g.dead && p[1].core.death().out && p[1].core.deaths() == 1);
        CHECK(g.return_point && length(g.return_point->p) > 0.5f);
        CHECK(g.carries.size() == carries + 1 && apart(p, 1, 0) < 3);
        CHECK(g.hands_opened == cries + 1 && g.carried.count(8));  // what he wore is with him
        for (int i = 0; i < 3; i++) CHECK(p[i].core.watching(1));
        CHECK(p[2].game.titles.empty() || std::count(p[2].game.titles.begin(), p[2].game.titles.end(), "Out until the next level") == 1);  // he has read it once
        // In the next level he is like everybody, and has his things.
        p.each_frame = nullptr;
        for (const int i : {0, 2}) p[i].game.walk_to_exit();
        p.run(0.3);
        p[0].game.pull_exit(to_level(1));
        REQUIRE(p.until(30, [&] { return p.host().game.kind() == Kind::Scoreboard && p.all_together(); }));
        p.run(1);
        p.host().game.press(Game::Button::Continue);
        REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
        CHECK(g.carried.count(8) && p[1].core.deaths() == 0);
        p.check_no_mistakes();
    }
}

/// The world is so late that he has come out of a tube before: he lies down where he stands.
TEST(Back_BeforeTheWorldWasOpen) {
    Party p(3, 309);
    into_a_level(p);
    Game& g = p[1].game;
    g.die();
    p.run(4);
    p.leave(1);
    REQUIRE(p.until(30, [&] { return g.kind() == Kind::Hub && g.in_control(); }));
    p.set_line(1, 0.05, 0, 0);
    g.pace.load = 0.5;
    p.join(1);
    REQUIRE(p.until(30, [&] { return g.kind() == Kind::Facility && g.level == LevelState::Built; }));
    // His word that he is ready does not get through for longer than anybody waits in the dark.
    p.net.outage(1, 45);
    REQUIRE_MSG(p.until(50, [&] { return g.level == LevelState::Playing && g.in_control(); }), "%s", p.describe().c_str());
    CHECK(!p[1].core.death().dead);
    const Vec3 stands = *g.stands_at;
    p[0].game.stands_at = stands + Vec3{6, 0, 0};
    REQUIRE_MSG(p.until(40, [&] { return p[1].core.haunts(); }), "%s", p.describe().c_str());
    p.run(0.5);
    CHECK(g.laid_down == 1 && distance(*g.stands_at, stands) < 0.1f && g.carries.empty());
    for (int i = 0; i < 3; i++) CHECK(p[i].core.watching(1));
    p.check_no_mistakes();
}

/// "scene" is switched off at him, and he gets up where the game puts him. On again he plays on: he has been let in. His next death puts him out again.
TEST(Back_NotAgainWhenSceneIsOnAgain) {
    for (const int who : {0, 1}) {
        Party p(3, 310);
        into_a_level(p);
        Game& g = p[who].game;
        watches(p, who);
        g.revive();  // Stage::let_go()
        p.switch_off(who);
        p.run(1);
        p.switch_on(who);
        REQUIRE_MSG(p.until(60, [&] { return p.all_ready(); }), "%s", p.describe().c_str());
        p.run(3);
        CHECK(!g.dead && g.laid_down == 0 && g.in_control());
        for (int i = 0; i < 3; i++) CHECK(!p[i].core.watching(rep::PeerId(who)));
        CHECK_EQ(p[who].core.deaths(), 1);
        watches(p, who);
        CHECK(p[who].core.death().out && p[who].core.death().number == 2);
        CHECK_EQ(p.host().game.lost_runs, 0);
    }
}

/// The last one who lives goes while somebody who is out is on his way back in: he comes out of a tube like everybody.
TEST(Back_WhenEverybodyGetsUpMeanwhile) {
    for (double before = 0; before < 14; before += 0.61) {
        Party p(3, 311);
        into_a_level(p);
        p[1].game.die(), p[0].game.die();
        p.run(4);
        p.lose(1, 0.5, true);
        p.run(1);
        p.join(1);
        p.run(before);
        p.leave(2);
        REQUIRE_MSG(p.until(40, [&] { return p[0].game.in_control() && p[1].game.in_control() && p[1].in_world(); }), "%.1f s: %s", before, p.describe().c_str());
        CHECK(!p[1].core.death().dead && !p.host().core.watching(1) && p.host().game.lost_runs == 0);
        p.check_no_mistakes();
    }
}

/// He comes back as one who is out, and the connection is gone again in any moment of that, or the level ends. He is never left in the dark, and the next time he watches.
TEST(Back_CutOffInTheMiddleOfIt) {
    int skipped = 0;
    for (const bool ends : {false, true})
        for (double before = 4; before < 13; before += 0.31) {
            Party p(3, 313);
            p.host().game.room = [](const Pose&) { return false; };
            into_a_level(p);
            p[1].game.pace = {.load = 1, .load_spread = 0, .build = 3, .build_spread = 0};
            p.set_line(1, 0.4, 0, 0);  // what the host says takes its time
            p[1].game.die();
            p.run(4);
            p.lose(1, 0.5, true);
            p.run(1);
            p.host().game.tube_busy_until = p.host().game.real + 30;  // an enemy is in the only tube, so nobody tells him his place
            p.join(1);
            p.run(before);
            skipped += p[1].core.arriving() == false && p[1].core.dark() && p[1].game.level == LevelState::Playing;
            if (ends) {
                for (const int i : {0, 2}) p[i].game.walk_to_exit();
                p.run(0.1);
                p[0].game.pull_exit(to_level(1));
                REQUIRE_MSG(p.until(40, [&] { return p.host().game.kind() == Kind::Scoreboard && (p.all_together() || p[1].core.step() == scene::Journey::Step::Wait); }), "%.1f s: %s", before, p.describe().c_str());
            } else {
                p.lose(1, 0.5, true);
                p[1].longest_dark = p[1].dark_for = 0;
                p.run(12);
                CHECK_MSG(p[1].longest_dark < 7, "%.1f s: in the dark for %.1f s: %s", before, p[1].longest_dark, p.describe().c_str());
                p.join(1);
                REQUIRE_MSG(p.until(60, [&] { return p[1].in_world() && p[1].core.haunts(); }), "%.1f s: %s", before, p.describe().c_str());
                p.run(6);
                CHECK(!p[1].core.dark() && p.host().core.watching(1));
            }
            p.check_no_mistakes();
        }
    CHECK_MSG(skipped > 3, "%d times he stood in the level without a tube", skipped);
}

/// The host watches: his machine goes on, and everybody else sees nothing of him.
TEST(Watch_TheHost) {
    Party p(3, 312);
    into_a_level(p);
    p[1].game.stands_at = Vec3{20, 0, 0};
    p[2].game.stands_at = Vec3{-30, 0, 0};
    watches(p, 0);
    p.run(1);
    CHECK_EQ(int(p[0].core.watched()), 1);
    p[1].game.die();
    p.run(3);
    CHECK_EQ(int(p[0].core.watched()), 2);
    CHECK(p.host().core.run_view().phase == Phase::Playing);
    p[2].game.die();
    REQUIRE(p.until(5, [&] { return p.host().game.kind() == Kind::Scoreboard || p.host().game.loading(); }));
    CHECK_EQ(p.host().game.lost_runs, 1);
    p.check_no_mistakes();
}
