// Where and when everybody comes out of a tube.
#include <algorithm>

#include "party.hpp"

using namespace made_up;
using scene::find_place;
using scene::PlacePlan;
using Guest = scene::PlacePlan::Guest;

namespace {

const Pose kHubTube{{0, 2.5f, 5}, {}};

/// All tubes of this visit, the way they were used.
std::vector<Game::TubeUse> tubes_here(const Game& g) {
    std::vector<Game::TubeUse> found;
    for (const auto& use : g.tubes)
        if (use.visit == g.visit) found.push_back(use);
    return found;
}

void into_a_level(Party& p, bool campaign = true) {
    REQUIRE_MSG(p.until(20, [&] { return p.all_ready(); }), "in the hub:%s", p.describe().c_str());
    p.host().game.start_run(new_run(p.random, campaign));
    p.run(2);
    REQUIRE_MSG(p.until(80, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }), "in the level:%s", p.describe().c_str());
}

}  // namespace

TEST(Places_BesideTheHostWhereThereIsRoom) {
    struct Case {
        std::string scene;
        Pose tube;
        std::vector<Vec3> expected;
    };
    const Quat left = axis_angle({0, 1, 0}, -kPi / 2), back = axis_angle({0, 1, 0}, kPi);
    for (const Case& c : std::vector<Case>{
             {kHub, kHubTube, {{3.22f, 2.5f, 5}, {-3.22f, 2.5f, 5}, {4.83f, 2.5f, 5}}},  // pillars stand right beside it
             {kHub, {{12.99f, 7, -17.29f}, left}, {{12.99f, 7, -15.68f}, {12.99f, 7, -18.90f}, {12.99f, 7, -20.51f}}},
             {kHub, {{43.37f, 4, -40.18f}, left}, {{43.37f, 4, -38.57f}, {43.37f, 4, -41.79f}}},
             {kFacility, {{3, 4.5f, -11}, {}}, {{4.4f, 4.5f, -11}, {1.6f, 4.5f, -11}}},
             {kRange, {{0, 2.5f, 1.63f}, {}}, {}},
             {"extref://footlong.base/Scene/Sandbox_IndoorRange", {{2, 2.5f, 3.25f}, back}, {{0.39f, 2.5f, 3.25f}, {3.61f, 2.5f, 3.25f}, {5.22f, 2.5f, 3.25f}}},
             {"extref://footlong.base/Scene/ChallengesRangeLarge", {{-57, 21.5f, -152.94f}, {}}, {{-55.39f, 21.5f, -152.94f}, {-58.61f, 21.5f, -152.94f}, {-53.5f, 21.5f, -150.3f}}},
             {"extref://new.one/Scene", {{0, 2.5f, 0}, {}}, {{1.61f, 2.5f, 0}, {-1.61f, 2.5f, 0}, {3.22f, 2.5f, 0}}},
         }) {
        Game game(0, 1);
        PlacePlan plan;
        plan.new_world(c.scene);
        const Guest guests[] = {{1, true}, {2, true}, {3, true}};
        CHECK(!plan.assign(guests, 10, game));  // the host has not come out yet
        plan.anchor(c.tube, 10);
        CHECK(plan.assign(guests, 11, game));
        CHECK(!plan.assign(guests, 12, game));
        REQUIRE(plan.places().count == 3);
        for (size_t i = 0; i < 3; i++) {
            const run::Place& place = plan.places().items[i];
            CHECK_EQ(place.peer, rep::PeerId(i + 1));
            CHECK_EQ(place.shared, i >= c.expected.size());
            const Vec3 expected = i < c.expected.size() ? c.expected[i] : c.tube.p;
            CHECK_MSG(distance(place.exit.p, expected) < 0.03f, "%s, client %d: (%.2f %.2f %.2f)", c.scene.c_str(), int(i) + 1, place.exit.p.x, place.exit.p.y, place.exit.p.z);
            CHECK(angle_between(place.exit.q, c.tube.q) < 0.01f);
        }
    }
}

TEST(Places_TheGameHasTheLastWord) {
    Game game(0, 1);
    game.room = [](const Pose& exit) { return exit.p.x > 0; };  // a crate lies on the left side
    PlacePlan plan;
    plan.new_world(kDuney);
    plan.anchor({{5.25f, 2.5f, -0.75f}, {}}, 10);
    game.room = [](const Pose& exit) { return exit.p.x > 6; };
    const Guest guests[] = {{1, true}, {2, true}, {3, true}};
    plan.assign(guests, 11, game);
    CHECK(distance(plan.places().items[0].exit.p, {6.86f, 2.5f, -0.75f}) < 0.01f);
    CHECK(distance(plan.places().items[1].exit.p, {8.47f, 2.5f, -0.75f}) < 0.01f);
    CHECK(plan.places().items[2].shared);
}

TEST(Places_WhoSharesATubeWaitsForHisTurnAndComesBackElsewhere) {
    Game game(0, 1);
    game.room = [](const Pose&) { return false; };
    for (const std::string& scene : {kHub, kRange, kHangar}) {
        PlacePlan plan;
        plan.new_world(scene);
        plan.anchor(kHubTube, 100);
        const Guest one[] = {{1, true}, {2, false}, {3, true}};
        CHECK(plan.assign(one, 100.5, game));
        CHECK_EQ(plan.places().count, size_t(2));  // the second does not stand there yet
        const Guest all[] = {{1, true}, {2, true}, {3, true}};
        CHECK(plan.assign(all, 104, game));
        REQUIRE(plan.places().count == 3);
        const run::Place *a = find_place(plan.places(), 1), *b = find_place(plan.places(), 3), *late = find_place(plan.places(), 2);
        CHECK_EQ(a->from, 101.2);
        CHECK_EQ(b->from, 102.4);
        CHECK_EQ(late->from, 104.0);
        for (const run::Place* x : {a, b, late}) {
            CHECK(x->shared && x->exit == kHubTube);
            if (scene == kHub) CHECK_IN_RANGE(distance(x->back.p, {0, 0, 5}), 0.6, 2.2);
            for (const run::Place* y : {a, b, late})
                if (x != y) CHECK(distance(x->back.p, y->back.p) >= 0.6f);
        }
        // He has to load the scene once more before it was his turn: that one is over when he stands there again.
        const Guest gone[] = {{1, true}, {2, false}, {3, true}};
        CHECK(plan.assign(gone, 104.1, game) && !find_place(plan.places(), 2) && !plan.assign(gone, 130, game));
        CHECK(plan.assign(all, 140, game) && find_place(plan.places(), 2)->from == 140);
        CHECK(find_place(plan.places(), 1)->from == 101.2 && find_place(plan.places(), 3)->from == 102.4);
    }
}

TEST(Places_ANewTurnForWhoeverIsBackFromTheDead) {
    Game game(0, 1);
    game.room = [](const Pose&) { return false; };
    PlacePlan plan;
    plan.new_world(kHangar);
    plan.anchor(kHubTube, 100);
    const auto say = [&](Life one, Life two, double now) {
        const Guest guests[] = {{1, true, one}, {2, true, two}};
        return plan.assign(guests, now, game);
    };
    const auto turn = [&](rep::PeerId p) { return find_place(plan.places(), p)->from; };
    CHECK(say(Life::Waiting, Life::Waiting, 101));
    CHECK(turn(1) == 101.2 && turn(2) == 102.4);
    // He waits for the one that he has, and uses it.
    CHECK(!say(Life::Waiting, Life::Waiting, 101.1) && !say(Life::Arriving, Life::Waiting, 101.3) && !say(Life::Alive, Life::Arriving, 102.5));
    CHECK(!say(Life::Alive, Life::Alive, 104) && !say(Life::Dead, Life::Dead, 110));
    // The host is back, and in the same moment both of them.
    CHECK_EQ(plan.take_turn(120), 120.0);
    CHECK(say(Life::Waiting, Life::Waiting, 120.1));
    CHECK(turn(1) == 121.2 && turn(2) == 122.4);
    // The tube is theirs from the host's turn on until all of them are out, also when that takes longer.
    CHECK(plan.somebody_comes(120.1) && plan.somebody_comes(130));
    CHECK(!say(Life::Waiting, Life::Waiting, 120.2) && !say(Life::Alive, Life::Waiting, 122.3) && !say(Life::Alive, Life::Arriving, 124) && plan.somebody_comes(124));
    CHECK(!say(Life::Alive, Life::Alive, 123.5) && plan.somebody_comes(123.5) && !plan.somebody_comes(123.7));
    // Nobody waits for somebody who is not heard any more.
    CHECK(!say(Life::Alive, Life::None, 125) && !plan.somebody_comes(125));
    const double once_more = plan.take_turn(123);  // the host is dead again already
    CHECK_IN_RANGE(once_more, 123.59, 123.61);
    // An enemy is in it.
    game.tube_busy_until = game.real + 1;
    CHECK(!say(Life::Waiting, Life::Alive, 130));
    game.tube_busy_until = 0;
    CHECK(say(Life::Waiting, Life::Alive, 131));
    CHECK(turn(1) == 131 && turn(2) == 122.4);
    // Whoever has a tube of his own needs none.
    game.room = [](const Pose&) { return true; };
    PlacePlan wide;
    wide.new_world(kDuney);
    wide.anchor(kHubTube, 100);
    for (const Life life : {Life::Waiting, Life::Alive, Life::Dead, Life::Waiting}) {
        const Guest one[] = {{1, true, life}};
        wide.assign(one, 101, game);
        CHECK(!wide.places().items[0].shared && wide.places().items[0].from == 0 && !wide.somebody_comes(101));
    }
}

TEST(Places_RoomIsLookedForOnce) {
    // Each look asks the physics of the game several times, and somebody can be loading for a minute.
    Game game(0, 1);
    int asked = 0;
    game.room = [&](const Pose&) { return ++asked < 0; };
    PlacePlan plan;
    plan.new_world(kDuney);
    plan.anchor({{5.25f, 2.5f, -0.75f}, {}}, 0);
    const Guest loading[] = {{1, false}, {2, false}}, one[] = {{1, false}};
    for (int i = 0; i < 100; i++) plan.assign(loading, i, game);
    CHECK_EQ(asked, 10);
    game.room = [](const Pose&) { return true; };
    CHECK(!plan.assign(loading, 100, game));
    CHECK(!plan.assign(one, 101, game));  // the second had no place that he could leave to somebody
    const Guest there[] = {{1, true}, {2, false}, {3, false}};
    CHECK(plan.assign(there, 102, game));
    CHECK(find_place(plan.places(), 1)->shared && !find_place(plan.places(), 3)->shared);
    const Guest others[] = {{1, true}, {2, false}};
    CHECK(plan.assign(others, 103, game));  // the third has gone: there is something to look for again
    CHECK(!find_place(plan.places(), 2)->shared);
}

TEST(Places_AFreePlaceIsUsedAgain) {
    Game game(0, 1);
    PlacePlan plan;
    plan.new_world(kDuney);
    plan.anchor({{5.25f, 2.5f, -0.75f}, {}}, 0);
    const Guest all[] = {{1, true}, {2, true}, {3, true}}, two[] = {{1, true}, {3, true}};
    plan.assign(all, 1, game);
    const Pose first = find_place(plan.places(), 1)->exit, second = find_place(plan.places(), 2)->exit, third = find_place(plan.places(), 3)->exit;
    CHECK(plan.assign(two, 2, game));
    CHECK(!find_place(plan.places(), 2));
    CHECK(find_place(plan.places(), 3)->exit == third);  // nobody has to move
    CHECK(plan.assign(all, 3, game));
    CHECK(find_place(plan.places(), 2)->exit == second);
    CHECK(find_place(plan.places(), 1)->exit == first);
}

TEST(Arrival_EveryoneComesOutOfHisOwnTubeWhenTheWorldIsOpen) {
    Party p(4, 5);
    p.open_with_everybody();
    std::array<bool, 4> dark{};
    p.each_frame = [&] {
        for (int i = 1; i < 4; i++) {
            // Not before he can see the others.
            if (p[i].game.visit == 2 && p[i].game.in_tube()) CHECK(p[i].in_world());
            dark[size_t(i)] |= p[i].game.visit == 2 && p[i].core.dark();
        }
    };
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    p.run(0.2);
    for (int i = 1; i < 4; i++) {
        const auto tubes = tubes_here(p[i].game);
        REQUIRE(tubes.size() == 1);
        CHECK(tubes[0].own);
        CHECK(dark[size_t(i)]);
        for (int k = 1; k < i; k++) CHECK(distance(tubes[0].exit.p, tubes_here(p[k].game)[0].exit.p) > 1.2f);
    }
    for (int i = 0; i < 4; i++)
        for (int k = 1; k < 4; k++) CHECK(p[i].game.life_of(rep::PeerId(k)) == Life::Alive);
}

/// Whoever is in the scene sees it, wherever he who comes out stands: the opening is that of the tube that he is really in.
TEST(Arrival_TheOthersSeeItsTubeLetHimOut) {
    for (const bool room : {true, false}) {
        Party p(3, 15);
        if (!room)
            for (auto& m : p.all) m->game.room = [](const Pose&) { return false; };
        p.open_session();
        p.join(1);
        REQUIRE(p.until(20, [&] { return p.all_ready(); }));
        p.run(1);
        struct Seen {
            int births = 0;
            double began = 0, took = 0;
            float last = 0;
            bool on = false;
        };
        std::array<std::array<Seen, 3>, 3> seen{};  // by whom, whose
        double died = -100;
        p.each_frame = [&] {
            for (int by = 0; by < 3; by++)
                for (int who = 0; who < 3; who++) {
                    if (by == who || !p[by].in_session() || !p[who].in_session()) continue;
                    Seen& s = seen[size_t(by)][size_t(who)];
                    const auto birth = p[by].core.birth(rep::PeerId(who));
                    const Game& his = p[who].game;
                    if (birth && !s.on) s.births++, s.began = p.net.now, s.last = 0;
                    if (birth) {
                        CHECK(!p[by].core.hides_body(rep::PeerId(who)) && birth->out >= s.last);
                        if (his.in_tube()) CHECK(distance(birth->exit.p, his.tubes.back().exit.p) < 0.01f);
                        s.last = birth->out;
                        s.took = p.net.now - s.began;
                    }
                    s.on = birth.has_value();
                    // In his tube he is on his way out of it, or hidden.
                    if (his.in_tube() && his.real - his.tubes.back().at > 0.2) CHECK(birth || p[by].core.hides_body(rep::PeerId(who)) || !p[by].core.world_here());
                    // Who is dead begins to come when he is about to be back, and not before that.
                    if (his.dead && birth) CHECK_MSG(p.net.now - died > 8.5, "%.2f s after his death", p.net.now - died);
                }
        };
        const auto once = [&](int by, int who, double seconds, const char* when) {
            const Seen& s = seen[size_t(by)][size_t(who)];
            CHECK_MSG(s.births == 1 && s.took > seconds - 0.15 && s.took < seconds + 0.2 && s.last > 0.9f, "%s: %d sees %d come out %d times, the last time for %.2f s and %.2f of him", when, by, who, s.births, s.took, s.last);
        };
        p.join(2);
        REQUIRE(p.until(20, [&] { return p.all_ready(); }));
        p.run(1);
        for (const int by : {0, 1}) once(by, 2, 0.8, "he joins");
        CHECK_EQ(p[2].game.tubes.back().own, room);
        // The host dies, and later one of the others.
        seen = {};
        died = p.net.now;
        p.host().game.die();
        p.run(12);
        for (const int by : {1, 2}) once(by, 0, 2, "the host is back");
        seen = {};
        died = p.net.now;
        p[1].game.die();
        p.run(12);
        for (const int by : {0, 2}) once(by, 1, 2, "a guest is back");
        // All of them at once. From a tube that they share nobody comes before he says so: another one can be in it.
        seen = {};
        died = p.net.now;
        for (auto& m : p.all) m->game.die();
        p.run(15);
        for (int by = 0; by < 3; by++)
            for (int who = 0; who < 3; who++)
                if (by != who) once(by, who, room ? 2 : 0.8, "all are back");
        p.check_no_mistakes();
    }
}

/// He is put into his tube in the frame in which he comes into the world, and nobody has heard anything of him before. Whoever is there sees him come;
/// whoever comes there himself while he is in it does not.
TEST(Arrival_HisFirstWordIsThatHeIsInHisTube) {
    for (const double settle : {0.0, 0.02, 0.05}) {
        Party p(3, 17);
        for (auto& m : p.all) m->game.pace.settle = settle;
        p.open_session();
        p.join(1);
        REQUIRE(p.until(20, [&] { return p.all_ready(); }));
        p.run(1);
        double seen[2] = {};
        Life first = Life::None;
        p.each_frame = [&] {
            for (const int by : {0, 1}) seen[by] += p[by].core.birth(2) ? p.frame : 0;
            if (first == Life::None) first = p.host().game.life_of(2);
        };
        p.join(2);
        REQUIRE(p.until(20, [&] { return p.all_ready(); }));
        p.run(1);
        p.each_frame = nullptr;
        if (settle == 0) CHECK(first == Life::Arriving);
        CHECK_MSG(std::fabs(seen[0] - 0.8) < 0.15 && std::fabs(seen[1] - 0.8) < 0.15, "%.2f s after he is in the world: the host sees %.2f s of it, the other one %.2f", settle, seen[0], seen[1]);
        p.check_no_mistakes();
    }
}

/// The one who looks on has a frame that takes two seconds, while the other one lies there. He comes when he comes.
TEST(Arrival_ItsTubeBeginsInTimeAfterAFrameThatHangs) {
    Party p(2, 16);
    p.open_with_everybody();
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    p.run(1);
    const double died = p.net.now;
    p[1].game.die();
    p.run(4);
    p.host().asleep = true;
    p.run(2);
    p.host().asleep = false;
    REQUIRE(p.until(6, [&] { return p.host().core.birth(1).has_value(); }));
    CHECK_IN_RANGE(p.net.now - died, 8.7, 9.0);
}

TEST(Arrival_TheHostIsStillLoading) {
    Party p(3, 6);
    p.open_with_everybody();
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    p.host().game.pace = {.load = 15, .load_spread = 0};
    p[1].game.pace = p[2].game.pace = {.load = 1, .load_spread = 0};
    p.host().game.pull_lever(kDuney, Keep::Nothing);
    p.run(8);
    for (int i = 1; i < 3; i++) {
        CHECK(p[i].game.scene == kDuney && p[i].core.dark() && tubes_here(p[i].game).empty());
        CHECK(p[i].core.status() == "Waiting for the host");
    }
    REQUIRE(p.until(20, [&] { return p.host().game.scene == kDuney && p.all_ready(); }));
    for (int i = 1; i < 3; i++) CHECK(tubes_here(p[i].game).size() == 1 && tubes_here(p[i].game)[0].own);
}

/// He has come out of his tube and is dead before the scene is open for the others: where he came out is known all the same.
TEST(Arrival_TheHostIsDeadBeforeTheyMayCome) {
    for (const bool room : {true, false}) {
        Party p(3, 41);
        for (auto& m : p.all) m->game.room = [room](const Pose&) { return room; };
        p.open_with_everybody();
        REQUIRE(p.until(20, [&] { return p.all_ready(); }));
        p.host().game.pace = {.load = 1, .load_spread = 0, .take_in = 2};
        p[1].game.pace = p[2].game.pace = {.load = 1, .load_spread = 0};
        p.host().game.pull_lever(kDuney, Keep::Nothing);
        REQUIRE(p.until(10, [&] { return p.host().game.scene == kDuney && !tubes_here(p.host().game).empty() && p.host().game.in_control(); }));
        p.host().game.die();
        CHECK(!p.host().core.places().count);
        int most = 0;
        double open = -1, last = -1;
        p.each_frame = [&] {
            if (open < 0 && p[1].in_world() && p[2].in_world() && p[1].game.scene == kDuney) open = p.net.now;
            most = std::max(most, p[1].game.in_tube() + p[2].game.in_tube());
            if (p[1].game.in_tube() || p[2].game.in_tube()) last = p.net.now;
        };
        REQUIRE_MSG(p.until(8, [&] { return p[1].game.in_control() && p[2].game.in_control() && p[1].game.scene == kDuney && p[2].game.scene == kDuney; }), "%s", p.describe().c_str());
        CHECK_EQ(most, room ? 2 : 1);
        CHECK_MSG(open > 0 && last - open < (room ? 1.2 : 3.4), "the last one is out %.2f s after the scene is open", last - open);
        for (int i = 1; i < 3; i++) CHECK_EQ(tubes_here(p[i].game).back().own, room);
        p.each_frame = nullptr;
        p.check_no_mistakes();
    }
}

TEST(Arrival_NobodyWaitsInTheDarkForEver) {
    // The host does not come at all.
    Party p(2, 7);
    p.open_with_everybody();
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    p.host().game.pace = {.load = 70, .load_spread = 0};
    p.host().game.pull_lever(kDuney, Keep::Nothing);
    REQUIRE(p.until(10, [&] { return p[1].game.scene == kDuney; }));
    CHECK(!p.until(28, [&] { return p[1].game.in_tube(); }));
    CHECK(p.until(4, [&] { return p[1].game.in_tube(); }));
    CHECK(!tubes_here(p[1].game)[0].own);
    REQUIRE(p.until(60, [&] { return p.all_together(); }));
    CHECK_EQ(tubes_here(p[1].game).size(), size_t(1));

    // The host has no tube to show.
    Party q(2, 7);
    q.host().game.start_scene_for_test("extref://new.one/SceneWithoutTubes");
    q.host().game.hides_tube = true;
    q.open_with_everybody();
    REQUIRE(q.until(10, [&] { return q.together(1); }));
    CHECK(!q.until(4.5, [&] { return q[1].game.in_tube(); }));
    CHECK(q.until(1, [&] { return q[1].game.in_tube(); }));
}

TEST(Arrival_OneTubeForAll) {
    Party p(4, 8);
    for (auto& m : p.all) m->game.room = [](const Pose&) { return false; };
    p.open_with_everybody();
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    p.host().game.pull_lever(kDuney, Keep::Nothing);
    p.run(2);
    REQUIRE(p.until(20, [&] { return p.host().game.scene == kDuney && p.all_ready(); }));
    p.run(0.2);
    std::vector<double> times;
    for (int i = 0; i < 4; i++) {
        const auto tubes = tubes_here(p[i].game);
        REQUIRE(tubes.size() == 1);
        CHECK(!tubes[0].own);
        times.push_back(tubes[0].at);
        if (i) CHECK(p[i].game.return_point.has_value());
    }
    std::sort(times.begin(), times.end());
    for (int i = 1; i < 4; i++) CHECK(times[size_t(i)] - times[size_t(i - 1)] >= 1.0);
    CHECK_EQ(p.inside_each_other(), std::string());  // the host has not gone away from it

    // Whoever dies comes out of it again: the host at once, the others after him, and nobody while somebody else is in it.
    for (int round = 0; round < 3; round++) {
        // His turn can be there before he is on his feet.
        for (auto& m : p.all) m->game.reset_takes = round == 1 ? 12 : 3;
        const double died = p.net.now;
        for (int i = 0; i < 4; i++) p[i].game.die();
        p.run(9.5);
        for (int i = 0; i < 4; i++) CHECK(p[i].game.dead);
        int most = 0;
        p.each_frame = [&] {
            int inside = 0;
            for (auto& m : p.all) inside += m->game.in_tube();
            most = std::max(most, inside);
        };
        REQUIRE_MSG(p.until(6, [&] { return p.all_ready(); }), "%s", p.describe().c_str());
        CHECK_EQ(most, 1);
        std::vector<double> back;
        for (int i = 0; i < 4; i++) {
            const auto tubes = tubes_here(p[i].game);
            REQUIRE(tubes.size() == size_t(round + 2));
            CHECK(!tubes.back().own);
            back.push_back(p.net.now - (p[i].game.real - tubes.back().at) - died);
            CHECK(p[i].core.places().count == 3);
        }
        CHECK_MSG(back[0] < (round == 1 ? 10.3 : 10.1), "the host is in his tube %.2f s after his death", back[0]);
        std::sort(back.begin(), back.end());
        for (int i = 1; i < 4; i++) CHECK_MSG(back[size_t(i)] - back[size_t(i - 1)] > 1.0 && back[size_t(i)] - back[size_t(i - 1)] < 1.4, "%.2f s after the last one", back[size_t(i)] - back[size_t(i - 1)]);
        p.run(0.2);
        CHECK_EQ(p.inside_each_other(), std::string());
        // The next time a guest is back first, and the host has to wait for him.
        p[2].game.die();
        p.run(0.4);
        p.host().game.die();
        REQUIRE(p.until(10, [&] { return p[2].game.in_tube(); }));
        p.run(round == 1 ? 0.9 : 1.05);
        CHECK(p.host().core.dark() && !p.host().game.in_tube());
        REQUIRE(p.until(0.3, [&] { return p.host().game.in_tube(); }));
        CHECK(!p[2].game.in_tube());
        p.each_frame = nullptr;
        p.run(2);
        for (auto& m : p.all) m->game.tubes.resize(size_t(round + 2) + m->game.tubes.size() - tubes_here(m->game).size());
    }
    p.check_no_mistakes();
}

TEST(Arrival_HisPlaceIsToldLate) {
    // He has come out of the stock tube without waiting any longer, and only then hears that it is not his.
    Game game(1, 1);
    scene::Arrival arrival;
    scene::Clock clock;
    double now = 1;
    run::Place place{.peer = 1, .exit = kHubTube, .shared = true, .from = 0, .back = {{1, 0, 7}, {}}};
    scene::Arrival::Situation s{.stay = scene::Arrival::Stay::World, .in_world = true};
    const auto frames = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60) {
            clock.advance(now, 1);
            s.host_time = now;
            arrival.judge(clock, s);
            arrival.act(game.look(), game);
            game.tick(1.0 / 60);
        }
    };
    scene::Core core(game);
    game.core = &core;
    frames(0.5);
    CHECK(arrival.asked() == scene::Arrival::Tube::Wait);
    frames(4);
    CHECK(!game.in_tube());
    frames(1);
    CHECK(game.in_tube() && !game.return_point);
    s.place = &place;
    frames(0.5);
    CHECK(game.return_point && *game.return_point == place.back);
    // A grinder has taken him for nothing. The turn that he knows is the one of his first time.
    arrival.once_more();
    frames(1);
    CHECK(arrival.dark() && arrival.busy() && game.tubes.size() == 1);
    place.from = now + 0.5;
    frames(0.45);
    CHECK_EQ(game.tubes.size(), size_t(1));
    frames(0.1);
    CHECK(game.in_tube() && !arrival.dark() && game.tubes.size() == 2);
    frames(1);
    CHECK(game.stands_at && *game.stands_at == place.back.p && *game.return_point == place.back);
    // And again, and the host says nothing.
    arrival.once_more();
    frames(2.9);
    CHECK_EQ(game.tubes.size(), size_t(2));
    frames(0.2);
    CHECK_EQ(game.tubes.size(), size_t(3));
    frames(1);
    // He says something that makes no sense.
    arrival.once_more();
    place.from = 1e9;
    frames(5.9);
    CHECK_EQ(game.tubes.size(), size_t(3));
    frames(0.2);
    CHECK_EQ(game.tubes.size(), size_t(4));
    CHECK(game.mistakes.empty());
}

TEST(Arrival_WaitsForAnEnemyInTheTube) {
    Party p(2, 9);
    p.open_with_everybody();
    into_a_level(p);
    // One, and several of them one after the other: how long they have been at it is no matter, he has only begun to wait.
    for (const double before : {0.0, 6.0}) {
        p.host().game.die();
        p.run((before > 0 ? 19.8 : 9.8) - before);  // the second time in this level he waits longer
        p.host().game.tube_busy_until = p.host().game.real + before + 2;
        p.run(before + 1.5);
        CHECK(!p.host().game.in_tube() && p.host().core.dark());
        CHECK(p.until(1, [&] { return p.host().game.in_tube(); }));
        p.run(2);
    }
    p[1].game.die();  // he has a tube of his own: nobody else comes out of it
    p.run(9.8);
    p[1].game.tube_busy_until = p[1].game.real + 5;
    CHECK(p.until(1, [&] { return p[1].game.in_tube(); }));
    p.check_no_mistakes();
}

namespace {

/// Everybody comes out of the tube of the scene, and at the host's enemies do too. Writes down when two were in it, and when somebody has seen it let out
/// two at once.
struct OneTube {
    Party& p;
    std::array<double, 4> in{-1, -1, -1, -1};  // when he was in it for the last time
    std::array<bool, 4> was{};
    double enemy = -1;                          // when one of them began to come for the last time
    bool enemy_was = false;
    std::string met;
    std::array<double, 4> both{};  // by him, for so many seconds of the game's time
    double longest = 0;
    bool in_vain = false;  // somebody has waited for a turn for too long, and comes without one

    explicit OneTube(Party& p) : p(p) {
        for (auto& m : p.all) m->game.room = [](const Pose&) { return false; };
        p.each_frame = [this] { look(); };
    }
    ~OneTube() { p.each_frame = nullptr; }
    std::array<std::string, 4> traced;
    void look() {
        if (testing::option("trace"))
            for (int i = 0; i < p.size(); i++) {
                const Game& g = p[i].game;
                const run::Place* place = p[i].registry ? scene::find_place(p[i].core.places(), p[i].registry->self()) : nullptr;
                const std::string s = testing::format("%s%s%s%s speed %.2f%s, turn %.2f", g.dead ? "dead " : "", g.in_tube() ? "TUBE " : "", p[i].core.dark() ? "dark " : "", i == 0 && p.host().core.tube_is_promised() ? "promised " : "", g.speed(), g.enemy_in_tube() ? ", an enemy in it" : "",
                                                      place && place->shared ? place->from - (p[i].registry->host_time() - p.net.now) : 0.0);
                if (s != traced[size_t(i)]) std::printf("  %9.3f  %d  %s\n", p.net.now, i, s.c_str());
                traced[size_t(i)] = s;
            }
        const auto is_in = [&](int i) { return p[i].in_world() && p[i].registry->world() == p.host().registry->world() && p[i].game.in_tube() && !p[i].game.tubes.back().own; };
        const bool enemy_now = p.host().game.enemy_in_tube();
        if (enemy_now && !enemy_was) enemy = p.net.now;
        enemy_was = enemy_now;
        for (int i = 0; i < p.size(); i++) {
            const bool now = is_in(i);
            if (now && !was[size_t(i)]) in[size_t(i)] = p.net.now, in_vain |= i && !scene::find_place(p[i].core.places(), rep::PeerId(i));
            was[size_t(i)] = now;
            if (!now || !met.empty()) continue;
            if (enemy_now) met = testing::format("%d and an enemy", i);
            for (int k = i + 1; k < p.size(); k++)
                if (is_in(k)) met = testing::format("%d and %d", i, k);
            if (!met.empty()) met += testing::format(" at %.2f", p.net.now);
        }
        for (int by = 0; by < p.size(); by++) {
            int births = by == 0 && enemy_now;  // (The others see him as late as everything else.)
            // The next one can begin while the picture of the last one is still falling out.
            for (rep::PeerId who = 0; who < 4; who++)
                if (const auto birth = p[by].core.birth(who); birth && birth->out > 0.1f && birth->out < 0.9f && distance(birth->exit.p, p.host().game.own_tube().value_or(Pose{}).p) < 0.1f) births++;
            both[size_t(by)] = births > 1 ? both[size_t(by)] + p.frame * double(p.host().game.speed()) : 0;
            longest = std::max(longest, both[size_t(by)]);
        }
    }
};

}  // namespace

/// Seconds of the clock on the wall say whose turn it is, and the tube takes four times as long.
TEST(Arrival_OneTubeInSlowMotion) {
    struct Case {
        double begins, lasts;  // after they have died
    };
    for (const int players : {2, 3, 4})
        for (const auto& [begins, lasts] : {Case{8, 30}, Case{10.3, 30}, Case{8, 4.6}, Case{8, 6}}) {
            Party p(players, 32);
            OneTube tube(p);
            p.open_with_everybody();
            REQUIRE(p.until(20, [&] { return p.all_ready(); }));
            p.run(1);
            for (int i = 1; i < players; i++) p.set_line(i, 0.03, 0.01, 0);
            const double died = p.net.now;
            for (auto& m : p.all) m->game.die();
            p.run(begins);
            p.host().game.crush_capsule(0.25f, float(lasts));
            REQUIRE_MSG(p.until(30, [&] { return p.net.now > died + 10.5 && p.all_ready(); }), "%s", p.describe().c_str());
            CHECK_MSG(tube.met.empty(), "%d players, slow from %.1f s on for %.1f s: %s", players, begins, lasts, tube.met.c_str());
            // And nobody waits longer than it takes.
            std::vector<double> in(tube.in.begin(), tube.in.begin() + players);
            std::sort(in.begin(), in.end());
            for (size_t i = 1; i < in.size(); i++) CHECK_MSG(in[i] - in[i - 1] < 3.5, "%d players, slow from %.1f s on for %.1f s: the next one comes %.2f s after the last", players, begins, lasts, in[i] - in[i - 1]);
            p.check_no_mistakes();
        }
}

/// A frame hangs on one of the machines, just when it is his turn. The next one sees him come late, and waits.
TEST(Arrival_SomebodyIsLateForHisTurn) {
    for (const int who : {1, 2})
        for (double hangs = 0.1; hangs < 1.5; hangs += 0.2) {
            Party p(4, 33);
            OneTube tube(p);
            p.open_with_everybody();
            REQUIRE(p.until(20, [&] { return p.all_ready(); }));
            p.run(1);
            const double died = p.net.now;
            for (auto& m : p.all) m->game.die();
            REQUIRE(p.until(12, [&] { return p.host().game.in_tube(); }));
            REQUIRE(p.until(4, [&] { return scene::find_place(p.host().core.places(), rep::PeerId(who))->from < p.host().registry->host_time() + 0.01; }));
            p[who].asleep = true;
            p.run(hangs);
            p[who].asleep = false;
            REQUIRE_MSG(p.until(30, [&] { return p.net.now > died + 10.5 && p.all_ready(); }), "%s", p.describe().c_str());
            CHECK_MSG(tube.met.empty(), "%d hangs for %.1f s: %s", who, hangs, tube.met.c_str());
            p.check_no_mistakes();
        }
}

/// The host's tube lets out enemies too. One that is ordered waits until everybody is out, and nobody comes before one that is in it is out.
TEST(Arrival_AnEnemyOutOfTheSameTube) {
    for (const double latency : {0.003, 0.08})
        for (const float speed : {1.0f, 0.4f})
            for (const double later : {0.0, 0.3, -0.3})
                for (double ordered = 5.9; ordered < 13; ordered += 0.37) {
                    Party p(3, 37);
                    OneTube tube(p);
                    p.open_with_everybody();
                    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
                    for (int i = 1; i < 3; i++) p.set_line(i, latency, latency / 4, 0);
                    p.run(1);
                    // The host first, or his guests.
                    const double died = p.net.now;
                    std::array<bool, 3> dead{};
                    bool told = false;
                    if (speed < 1) p.host().game.crush_capsule(speed, 40);
                    REQUIRE_MSG(p.until(40, [&] {
                        const double since = p.net.now - died;
                        for (int i = 0; i < 3; i++)
                            if (!dead[size_t(i)] && since >= 0.3 + (i ? later : 0)) p[i].game.die(), dead[size_t(i)] = true;
                        if (since >= ordered && !told) p.host().game.order_an_enemy(), told = true;
                        return since > 13.5 && p.all_ready() && !p.host().game.enemy_in_tube() && p.host().game.enemies_ordered() == 0;
                    }), "%s", p.describe().c_str());
                    const std::string when = testing::format("a line of %.3f s, speed %.1f, the guests die %.1f s later, an enemy after %.2f s", latency, speed, later, ordered);
                    CHECK_MSG(tube.met.empty(), "%s: %s", when.c_str(), tube.met.c_str());
                    CHECK_MSG(tube.enemy >= died + ordered, "%s: it never came", when.c_str());
                    p.check_no_mistakes();
                }
}

/// An enemy would have been out long before them, and then the world gets slow. All of them wait for it, and then for each other.
TEST(Arrival_TheWorldGetsSlowWhileAnEnemyComes) {
    for (const double latency : {0.003, 0.03, 0.08})
        for (const double later : {0.0, 0.2, -0.2}) {
            Party p(3, 39);
            OneTube tube(p);
            p.open_with_everybody();
            REQUIRE(p.until(20, [&] { return p.all_ready(); }));
            for (int i = 1; i < 3; i++) p.set_line(i, latency, latency / 4, 0);
            p.run(1);
            const double died = p.net.now;
            for (const bool host : {later >= 0, later < 0}) {
                if (host) p.host().game.die();
                else p[1].game.die(), p[2].game.die();
                p.run(host == (later >= 0) ? std::fabs(later) : 0);
            }
            p.run(died + 6.6 - p.net.now);
            p.host().game.order_an_enemy();
            p.run(0.4);
            CHECK(p.host().game.enemy_in_tube());
            p.host().game.crush_capsule(0.25f, 40);
            REQUIRE_MSG(p.until(30, [&] { return p.net.now > died + 11 && p.all_ready(); }), "%s", p.describe().c_str());
            CHECK_MSG(tube.met.empty(), "a line of %.3f s, the guests die %.1f s later: %s", latency, later, tube.met.c_str());
            // It takes until 13.4 s after their death, and each of them 3.2.
            std::vector<double> in(tube.in.begin(), tube.in.begin() + 3);
            std::sort(in.begin(), in.end());
            CHECK_MSG(in[0] - died > 13.3 && in[2] - died < 22, "in the tube %.2f, %.2f and %.2f s after their death", in[0] - died, in[1] - died, in[2] - died);
            p.check_no_mistakes();
        }
}

/// One of them is dead, and the others see the tube begin to let him out before he is in it himself. An enemy that would still be in it then waits.
TEST(Arrival_NoEnemyWhileTheOthersSeeHimCome) {
    for (const float speed : {1.0f, 0.4f})
        for (const auto& [who, room] : {std::pair{0, true}, {0, false}, {1, false}})
            for (double ordered = 0.1; ordered < 12; ordered += 0.47) {
                Party p(3, 40);
                for (auto& m : p.all) m->game.room = [room](const Pose&) { return room; };
                p.open_with_everybody();
                REQUIRE(p.until(20, [&] { return p.all_ready(); }));
                p.run(1);
                if (speed < 1) p.host().game.crush_capsule(speed, 40);
                const double died = p.net.now;
                p[who].game.die();
                double met = 0, in = -1, came = -1;
                bool told = false;
                std::array<int, 3> births{};
                std::array<bool, 3> on{};
                p.each_frame = [&] {
                    const bool enemy = p.host().game.enemy_in_tube();
                    if (enemy && came < 0) came = p.net.now - died;
                    if (p[who].game.in_tube() && in < 0) in = p.net.now - died;
                    for (int by = 0; by < 3; by++) {
                        const bool now = by != who && p[by].core.birth(rep::PeerId(who));
                        births[size_t(by)] += now && !on[size_t(by)];
                        on[size_t(by)] = now;
                        if (now && enemy) met += p.frame;
                    }
                };
                REQUIRE(p.until(40, [&] {
                    if (p.net.now - died >= ordered && !told) p.host().game.order_an_enemy(), told = true;
                    return p.net.now > died + 12.5 && came > 0 && !p.host().game.enemy_in_tube() && p.all_ready();
                }));
                p.each_frame = nullptr;
                const std::string when = testing::format("speed %.1f, %d dies, an enemy is ordered after %.2f s", speed, who, ordered);
                // (When it comes right after him the last of him is still to be seen, and nothing of it yet.)
                CHECK_MSG(met < 0.25, "%s: for %.2f s two of them see both", when.c_str(), met);
                CHECK_MSG(in < 10.3, "%s: he is in the tube after %.2f s", when.c_str(), in);
                CHECK_MSG(came < ordered + 0.1 || (came < 10.1 + 1.3 / speed && came > 10), "%s: it comes after %.2f s", when.c_str(), came);
                for (int by = 0; by < 3; by++)
                    if (by != who) CHECK_MSG(births[size_t(by)] == 1, "%s: %d sees him come %d times", when.c_str(), by, births[size_t(by)]);
            }
}

/// An enemy would have been out long before him, and then the world gets slow. The host sees it in the tube, and not him before it is out.
TEST(Arrival_NobodyIsSeenToComeWhileAnEnemyDoes) {
    Party p(3, 41);
    OneTube tube(p);
    p.open_with_everybody();
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    p.run(1);
    p[1].game.die();
    p.run(6.5);
    p.host().game.order_an_enemy();
    p.run(0.4);
    CHECK(p.host().game.enemy_in_tube());
    p.host().game.crush_capsule(0.25f, 40);
    REQUIRE(p.until(40, [&] { return !p[1].game.dead && p.all_ready(); }));
    CHECK_MSG(tube.met.empty(), "%s", tube.met.c_str());
    CHECK_MSG(tube.longest < 0.2, "the tube is seen to let out two for %.2f s", tube.longest);
    p.check_no_mistakes();
}

/// Somebody comes for the first time, and an enemy is in the tube already.
TEST(Arrival_WhoJoinsWaitsForAnEnemyInTheTube) {
    for (const double begun : {0.1, 1.0, 1.9}) {
        Party p(2, 38);
        OneTube tube(p);
        p.open_session();
        REQUIRE(p.until(5, [&] { return p.host().in_world() && p.host().game.in_control(); }));
        p.run(1);
        p.join(1);
        REQUIRE(p.until(20, [&] { return p[1].game.loading(); }));
        // So that one has been in it for so long when he is in the scene.
        REQUIRE(p.until(20, [&] {
            p.host().game.tube_busy_until = p.host().game.real + 2 - begun;
            return p[1].in_world();
        }));
        const double out = p.net.now + 2 - begun;
        REQUIRE_MSG(p.until(6, [&] { return p.all_ready(); }), "%s", p.describe().c_str());
        CHECK_MSG(tube.met.empty(), "%s", tube.met.c_str());
        CHECK_MSG(tube.in[1] >= out - 0.02 && tube.in[1] < out + 0.6, "he is in the tube %.2f s after it is out", tube.in[1] - out);
        p.check_no_mistakes();
    }
}

/// Somebody comes for the first time just when the others are back from the dead. He waits until the host can see him come. So nobody may wait for his
/// turn before that, and nobody loses his patience.
TEST(Arrival_WhoJoinsWhenTheHostIsBackFromTheDead) {
    // Two others, who die before him by so many seconds, or do not.
    for (const double before : {-1.0, 0.0, 2.1, 2.4})
        for (double at = -2.6; at < 0.8; at += 0.06) {
            Party p(4, 39);
            OneTube tube(p);
            p[3].game.pace.load_spread = 0;
            p.open_session();
            for (const int i : {1, 2}) p.join(i);
            REQUIRE(p.until(20, [&] { return p.all_ready(); }));
            for (int i = 1; i < 4; i++) p.set_line(i, 0.08, 0.02, 0);
            p.run(1);
            for (const int i : {1, 2})
                if (before >= 0) p[i].game.die();
            p.run(std::max(before, 0.0));
            const double died = p.net.now;
            p.host().game.die();
            p.run(7.3 + at);
            p.join(3);
            double came = 0;
            REQUIRE_MSG(p.until(30, [&] {
                if (!came && p[3].in_world()) came = p.net.now;
                return p.net.now > died + 10.5 && p[3].in_session() && p.all_ready();
            }), "%s", p.describe().c_str());
            const std::string when = testing::format("he is in the world %.2f s after the host has died, the others %.1f s before him", came - died, before);
            if (testing::option("look")) std::printf("  %s: host %.2f, 1 %.2f, 2 %.2f, he %.2f %s\n", when.c_str(), tube.in[0] - died, tube.in[1] - died, tube.in[2] - died, tube.in[3] - died, tube.met.c_str());
            CHECK_MSG(tube.met.empty(), "%s: %s", when.c_str(), tube.met.c_str());
            CHECK_MSG(tube.longest < 0.2, "%s: the tube is seen to let out two for %.2f s", when.c_str(), tube.longest);
            for (int i = 0; i < 4; i++) CHECK_MSG(tube.in[size_t(i)] - died < (before == 0 ? 14 : 13), "%s: %d is in the tube after %.2f s", when.c_str(), i, tube.in[size_t(i)] - died);
            p.check_no_mistakes();
        }
}

/// He dies again as soon as he can. Each time somebody sees him come once.
TEST(Arrival_HeDiesAgainAtOnce) {
    for (const double after : {0.0, 0.02, 0.1, 0.3, 1.0}) {
        Party p(3, 35);
        p.open_with_everybody();
        REQUIRE(p.until(20, [&] { return p.all_ready(); }));
        p.run(1);
        std::array<int, 3> births{};
        std::array<bool, 3> on{};
        p.each_frame = [&] {
            for (const int by : {0, 2}) {
                const bool now = p[by].core.birth(1).has_value();
                births[size_t(by)] += now && !on[size_t(by)];
                on[size_t(by)] = now;
            }
        };
        p[1].game.die();
        for (int round = 0; round < 3; round++) {
            const size_t tubes = p[1].game.tubes.size();
            REQUIRE(p.until(14, [&] { return p[1].game.tubes.size() > tubes && !p[1].game.in_tube(); }));
            p.run(after);
            p[1].game.die();
        }
        p.run(14);
        CHECK_MSG(births[0] == 4 && births[2] == 4, "he dies again after %.2f s: they see him come %d and %d times instead of 4", after, births[0], births[2]);
        CHECK(p.all_ready());
        p.each_frame = nullptr;
        p.check_no_mistakes();
    }
}

/// The host goes on or closes the session, this feature goes off, a headset is taken off, at any moment around two births. Nobody stays in the dark for
/// that, and nobody comes out of a tube for ever.
TEST(Arrival_SomethingEndsAroundABirth) {
    enum class What { HostTravels, HostLeaves, SwitchedOffThere, SwitchedOffHere, OnlookerSleeps, HeSleeps };
    for (const What what : {What::HostTravels, What::HostLeaves, What::SwitchedOffThere, What::SwitchedOffHere, What::OnlookerSleeps, What::HeSleeps})
        for (const bool room : {true, false})
            for (double at = 8.6; at < 12.4; at += 0.27) {
                Party p(3, 36);
                for (auto& m : p.all) m->game.room = [room](const Pose&) { return room; };
                p.open_with_everybody();
                REQUIRE(p.until(20, [&] { return p.all_ready(); }));
                p.run(1);
                p[1].game.die();
                p.host().game.die();
                p.run(at);
                switch (what) {
                    case What::HostTravels: p.host().game.press_menu(kDuney); break;
                    case What::HostLeaves: p.leave(0); break;
                    case What::SwitchedOffThere: p.switch_off(1); break;
                    case What::SwitchedOffHere: p.switch_off(0); break;
                    case What::OnlookerSleeps: p.put_to_sleep(2, 3); break;
                    case What::HeSleeps: p.put_to_sleep(1, 3); break;
                }
                // Without this feature the bodies say themselves how he is.
                p.each_frame = [&] {
                    for (auto& m : p.all)
                        if (m->off) m->game.life = m->game.dead ? Life::Dead : Life::Alive;
                };
                p.run(3);
                p[1].asleep = p[2].asleep = false;
                p.run(14);
                const std::string when = testing::format("case %d, room %d, %.2f s after their death", int(what), room, at);
                for (auto& m : p.all) {
                    if (m->off) continue;
                    CHECK_MSG(!m->core.dark() && !m->game.dead && !m->game.in_tube(), "%s: %d is still in the dark:%s", when.c_str(), m->number, p.describe().c_str());
                    for (rep::PeerId who = 0; who < 3; who++) CHECK_MSG(!m->core.birth(who), "%s: %d sees %d come out for ever", when.c_str(), m->number, int(who));
                    for (const std::string& mistake : m->game.mistakes) CHECK_MSG(false, "%s: %s", when.c_str(), mistake.c_str());
                }
                p.each_frame = nullptr;
            }
}

/// Who dies when, who leaves and joins again, how the world changes its pace meanwhile, and when enemies are ordered, is a matter of chance. Nobody meets
/// anybody in a tube, and each birth is seen once, by everybody, and does not stand still.
TEST(Arrival_WhateverTheWorldDoes) {
    const u64 count = u64(std::atoi(testing::option("seeds", "50")));
    const char* only = testing::option("seed");
    for (u64 seed = only ? u64(std::atoll(only)) : 1; seed <= (only ? u64(std::atoll(only)) : count) && !testing::failures(); seed++) {
        net::Random dice(seed * 91 + 7);
        Party p(2 + int(seed % 3), seed);
        OneTube tube(p);
        const bool room = dice.chance(0.3);
        for (auto& m : p.all) m->game.room = [room](const Pose& exit) { return room && exit.p.x > 0; };  // two of them beside the host's
        p.open_with_everybody();
        REQUIRE(p.until(20, [&] { return p.all_ready(); }));
        for (int i = 1; i < p.size(); i++) p.set_line(i, dice.between(0.003, 0.1), dice.between(0, 0.02), 0.002);
        p.frame = 1 / dice.between(15, 72);
        p.run(1);
        struct Seen {
            int births = 0;
            bool on = false;
            float last = 0;
            double rests = 0, longest = 0;
        };
        for (int round = 0; round < 4 && !testing::failures(); round++) {
            const double begins = p.net.now;
            const int newcomer = p.size() > 2 && dice.chance(0.4) ? p.size() - 1 : 0;
            double joins = newcomer ? dice.between(0.5, 11) : 1e9;
            if (newcomer) p.leave(newcomer);
            std::array<double, 4> dies{};
            for (int i = 0; i < p.size(); i++) dies[size_t(i)] = dice.chance(0.75) && !(i && i == newcomer) ? dice.between(0, dice.chance(0.5) ? 0.3 : 6) : 1e9;
            std::vector<double> enemies;
            for (int i = dice.below(3); i > 0; i--) enemies.push_back(dice.between(0, 16));
            struct Slow {
                double at;
                float speed, lasts;
            };
            std::vector<Slow> slow;
            for (int i = dice.below(3); i > 0; i--) slow.push_back({dice.between(0, 15), float(dice.between(0.25, 0.7)), float(dice.between(1, 12))});
            std::array<std::array<Seen, 4>, 4> seen{};
            const auto tubes = p.each_frame;
            p.each_frame = [&] {
                tubes();
                for (int by = 0; by < p.size(); by++)
                    for (int who = 0; who < p.size(); who++) {
                        Seen& s = seen[size_t(by)][size_t(who)];
                        const auto birth = by == who ? std::nullopt : p[by].core.birth(rep::PeerId(who));
                        if (birth && !s.on) s.births++, s.last = -1, s.rests = 0;
                        s.on = birth.has_value();
                        if (!birth) continue;
                        // (An enemy whom slow motion has caught in there: they wait for it.)
                        s.rests = birth->out > s.last || p.host().game.enemy_in_tube() ? 0 : s.rests + p.frame;
                        s.longest = std::max(s.longest, s.rests);
                        s.last = birth->out;
                    }
            };
            const auto due = [&](double& at) { return p.net.now - begins >= at && std::exchange(at, 1e9) < 1e9; };
            REQUIRE_MSG(p.until(90, [&] {
                for (int i = 0; i < p.size(); i++)
                    if (due(dies[size_t(i)])) p[i].game.die();
                if (due(joins)) p.join(newcomer);
                for (double& at : enemies)
                    if (due(at)) p.host().game.order_an_enemy();
                for (Slow& s : slow)
                    if (due(s.at)) p.host().game.crush_capsule(s.speed, s.lasts);
                return p.net.now - begins > 17.5 && p.all_ready() && !p.host().game.enemy_in_tube() && p.host().game.enemies_ordered() == 0 && p.host().game.speed() == 1;
            }), "seed %llu, round %d:%s", static_cast<unsigned long long>(seed), round, p.describe().c_str());
            p.run(0.5);
            p.each_frame = tubes;
            if (!tube.in_vain) CHECK_MSG(tube.met.empty(), "seed %llu, round %d: %s", static_cast<unsigned long long>(seed), round, tube.met.c_str());
            if (!tube.in_vain) CHECK_MSG(tube.longest < 0.2, "seed %llu, round %d: the tube is seen to let out two for %.2f s", static_cast<unsigned long long>(seed), round, tube.longest);
            tube.met.clear(), tube.longest = 0, tube.in_vain = false;
            for (int by = 0; by < p.size(); by++)
                for (int who = 0; who < p.size(); who++) {
                    if (by == who || (newcomer && by == newcomer)) continue;
                    const Seen& s = seen[size_t(by)][size_t(who)];
                    const int births = p[who].game.revivals + (newcomer && who == newcomer);
                    CHECK_MSG(s.births == births && s.longest < 0.5, "seed %llu, round %d: %d sees %d come %d times instead of %d, and rest for %.2f s", static_cast<unsigned long long>(seed), round, by, who, s.births, births, s.longest);
                }
            for (auto& m : p.all) m->game.revivals = 0;
        }
        p.check_no_mistakes();
    }
}

TEST(Arrival_TheFirstLevelBeginsForAllTogether) {
    Party p(3, 10);
    p[1].game.pace.build = 14;  // one of them is slow
    p.open_with_everybody();
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    p.host().game.start_run(new_run(p.random, true));
    REQUIRE(p.until(30, [&] { return p.host().core.run_view().phase == run::Phase::Gathering; }));
    CHECK(p.host().core.status() == "Waiting for the others");
    while (p[1].game.level == LevelState::Building || p[1].game.level == LevelState::None) {
        CHECK_EQ(p.host().game.times_spawned + p[2].game.times_spawned, 0);
        REQUIRE(p.net.now < 2000);
        p.step(p.frame);
    }
    REQUIRE(p.until(5, [&] { return p.all_ready(); }));
    // The host first, and the others together, as soon as he can see them.
    const double host = p.host().game.spawned_at;
    for (int i = 1; i < 3; i++) CHECK_MSG(p[i].game.spawned_at - host > 1.0 && p[i].game.spawned_at - host < 1.3, "%d comes %.2f s after the host", i, p[i].game.spawned_at - host);
    for (auto& m : p.all) CHECK_EQ(m->game.times_spawned, 1);
}

/// He is in the dark until his own tube has let him go. Nobody uses that moment to come.
TEST(Arrival_TheHostCanSeeThemCome) {
    Party p(4, 21);
    p.open_with_everybody();
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    p.host().game.pace = {.load = 6, .load_spread = 0};
    p[1].game.pace = p[2].game.pace = {.load = 1, .load_spread = 0};
    p[3].game.pace = {.load = 12, .load_spread = 0};
    double out = -1;  // the host is out of his tube
    std::array<double, 4> in{-1, -1, -1, -1}, there{-1, -1, -1, -1};
    p.each_frame = [&] {
        const Game& host = p.host().game;
        if (host.scene != kDuney || tubes_here(host).empty()) return;
        if (out < 0 && !host.in_tube()) out = p.net.now;
        for (int i = 1; i < 4; i++) {
            if (there[size_t(i)] < 0 && p[i].in_world() && p[i].game.scene == kDuney) there[size_t(i)] = p.net.now;
            if (in[size_t(i)] < 0 && p[i].game.in_tube()) in[size_t(i)] = p.net.now;
        }
    };
    p.host().game.pull_lever(kDuney, Keep::Nothing);
    p.run(3);
    REQUIRE(p.until(20, [&] { return p.all_ready() && p.host().game.scene == kDuney; }));
    REQUIRE(out > 0);
    for (int i : {1, 2}) CHECK_MSG(in[size_t(i)] - out > 0.24 && in[size_t(i)] - out < 0.5, "%d comes %.2f s after the host is out", i, in[size_t(i)] - out);
    CHECK_MSG(there[3] > out + 2 && in[3] - there[3] < 0.2, "who is late waits for %.2f s", in[3] - there[3]);

    // It is not for ever: his headset has gone off while he is in there.
    Game game(1, 1);
    scene::Arrival arrival;
    scene::Clock clock;
    double now = 1;
    const run::Place place{.peer = 1, .exit = kHubTube};
    scene::Arrival::Situation s{.stay = scene::Arrival::Stay::World, .in_world = true, .host_comes = true};
    scene::Core core(game);
    game.core = &core;
    const auto frames = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60) {
            clock.advance(now, 1);
            arrival.judge(clock, s);
            arrival.act(game.look(), game);
            game.tick(1.0 / 60);
        }
    };
    frames(4);
    CHECK(arrival.asked() == scene::Arrival::Tube::Wait);
    s.place = &place;
    frames(2.9);
    CHECK(!game.in_tube() && arrival.dark());
    frames(0.2);
    CHECK(game.in_tube());
}

TEST(Arrival_TheFirstLevelDoesNotWaitForEver) {
    Party p(3, 11);
    p[1].game.pace.build = 40;
    p.open_with_everybody();
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    p.host().game.start_run(new_run(p.random, true));
    REQUIRE(p.until(30, [&] { return p.host().core.run_view().phase == run::Phase::Gathering; }));
    CHECK(!p.until(19.5, [&] { return p.host().game.times_spawned > 0; }));
    CHECK(p.until(1, [&] { return p.host().game.times_spawned > 0; }));
    CHECK(p.until(1.5, [&] { return p[2].game.times_spawned > 0; }));
    CHECK(p[1].game.level == LevelState::Building);
    REQUIRE(p.until(40, [&] { return p.all_ready(); }));  // and he comes later
}

TEST(Arrival_InLaterLevelsNobodyWaits) {
    Party p(2, 12);
    p.open_with_everybody();
    into_a_level(p);
    p[1].game.pace.build = 15;
    for (auto& m : p.all) m->game.walk_to_exit();
    p.run(0.5);
    p.host().game.pull_exit({.to_hub = false, .stage = {0, 1}});
    REQUIRE(p.until(30, [&] { return p.host().game.kind() == Kind::Scoreboard && p.all_together(); }));
    p.host().game.press(Game::Button::Continue);
    REQUIRE(p.until(20, [&] { return p.host().game.kind() == Kind::Facility && p.host().game.in_control(); }));
    CHECK(p[1].game.level != LevelState::Playing);
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
}
