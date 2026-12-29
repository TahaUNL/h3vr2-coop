// Levels that fit the number of players: for how many a level is, at every moment and on every machine; and what must hold for the
// numbers in run/size.hpp whatever they are, so that one of them can be moved without a thought.
#include <algorithm>

#include "game/run/size.hpp"
#include "party.hpp"

using namespace made_up;

namespace {

run::Exit to_level(int stage) { return {.to_hub = false, .stage = {0, stage}}; }

/// The host plays in a level, with everybody who is in his game.
bool in_the_level(Party& p) {
    Machine& host = p.host();
    return host.game.level == LevelState::Playing && host.game.in_control() && (!host.in_session() || p.all_ready());
}
void into_a_level(Party& p) {
    p.host().game.start_run(new_run(p.random, true));
    p.run(2);
    REQUIRE_MSG(p.until(60, [&] { return in_the_level(p); }), "in the level:%s", p.describe().c_str());
}
/// Out through the exit, past the results and into this level.
void on_to(Party& p, int stage) {
    for (auto& m : p.all)
        if (m->game.level == LevelState::Playing) m->game.walk_to_exit();
    p.run(0.3);
    p.host().game.pull_exit(to_level(stage));
    REQUIRE_MSG(p.until(30, [&] { return p.host().game.kind() == Kind::Scoreboard && (!p.host().in_session() || p.all_together()); }), "at the results:%s", p.describe().c_str());
    p.run(1);
    p.host().game.press(Game::Button::Continue);
    REQUIRE_MSG(p.until(60, [&] { return in_the_level(p); }), "in the next level:%s", p.describe().c_str());
    CHECK_EQ(p.host().game.run->info.stage.stage, stage);
}
/// Everybody who is in the session stands in the same level, and it was made for so many.
void check_level(Party& p, int players, const char* file, int line) {
    for (auto& m : p.all) {
        if (m->number > 0 && !m->in_session()) continue;
        if (m->game.made_for != players || m->core.level_is_for() != players || m->game.layout != p.host().game.layout)
            testing::report_failure(file, line, "for how many", testing::format("player %d has a level for %d (says %d) and not for %d%s", m->number, m->game.made_for, m->core.level_is_for(), players, m->game.layout == p.host().game.layout ? "" : ", another one than the host's"));
    }
}
#define CHECK_LEVEL(p, players) check_level(p, players, __FILE__, __LINE__)

}  // namespace

// ---- for how many

TEST(Size_AloneItIsForOne) {
    for (const bool open : {false, true}) {
        Party p(1, 301);
        if (open) p.open_session();
        into_a_level(p);
        CHECK_LEVEL(p, 1);
        on_to(p, 1);
        CHECK_LEVEL(p, 1);
        p.check_no_mistakes();
    }
}

TEST(Size_EverybodyWhoIsThere) {
    for (int players = 2; players <= 4; players++) {
        Party p(players, u64(302 + players));
        p.open_with_everybody();
        REQUIRE(p.until(20, [&] { return p.all_ready(); }));
        into_a_level(p);
        CHECK_LEVEL(p, players);
        on_to(p, 1);
        CHECK_LEVEL(p, players);
        p.check_no_mistakes();
    }
}

TEST(Size_WhoComesLaterGetsTheSameLevel) {
    Party p(3, 311);
    p.open_session();
    p.join(1);
    REQUIRE(p.until(20, [&] { return p.together(1) && p[1].game.in_control(); }));
    into_a_level(p);
    const u64 layout = p.host().game.layout;
    p.join(2);
    REQUIRE_MSG(p.until(40, [&] { return p.together(2) && p.all_ready(); }), "%s", p.describe().c_str());
    CHECK_LEVEL(p, 2);
    CHECK_EQ(p.host().game.layout, layout);
    on_to(p, 1);
    CHECK_LEVEL(p, 3);
    p.check_no_mistakes();
}

TEST(Size_WhoLeavesChangesOnlyTheNextOne) {
    Party p(3, 312);
    p.open_with_everybody();
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    into_a_level(p);
    p.leave(2);
    p.run(2);
    CHECK_LEVEL(p, 3);
    // He is back in the same level, and there is no other one for him.
    p.join(2);
    REQUIRE_MSG(p.until(60, [&] { return p.together(2) && p.all_ready(); }), "%s", p.describe().c_str());
    CHECK_LEVEL(p, 3);
    p.leave(2);
    on_to(p, 1);
    CHECK_LEVEL(p, 2);
    p.leave(1);
    p.run(1);
    CHECK_LEVEL(p, 2);
    on_to(p, 2);
    CHECK_LEVEL(p, 1);
}

TEST(Size_WhoIsStillLoadingCounts) {
    // He has just joined, and the host does not wait for him.
    Party p(2, 313);
    p[1].game.pace = {.load = 6, .load_spread = 0};
    p.open_session();
    p.join(1);
    p.run(1);
    CHECK(!p.together(1));
    into_a_level(p);
    CHECK_LEVEL(p, 2);
    p.check_no_mistakes();
}

TEST(Size_IsDecidedWhenTheHostSetsOut) {
    // Somebody comes while the host is on his way, and somebody else goes.
    Party p(3, 314);
    p.open_session();
    p.join(1);
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    p.host().game.pace = {.load = 4, .load_spread = 0};
    p.host().game.start_run(new_run(p.random, true));
    REQUIRE(p.until(3, [&] { return p.host().game.loading(); }));
    p.join(2);
    REQUIRE(p.until(60, [&] { return p.host().game.level == LevelState::Playing && p.all_ready(); }));
    CHECK_LEVEL(p, 2);
    on_to(p, 1);
    CHECK_LEVEL(p, 3);
    p.check_no_mistakes();
}

TEST(Size_ATransitionThatTheGameDrops) {
    // He sets out alone, and nothing comes of it. Before it is repeated he is not alone any more: it is the same level that he sets out for.
    Party p(2, 315);
    p.open_session();
    into_a_level(p);
    p.host().game.walk_to_exit();
    p.host().game.pull_exit(to_level(1));
    REQUIRE(p.until(30, [&] { return p.host().game.kind() == Kind::Scoreboard; }));
    p.run(1);
    p.host().game.drops_next = true;
    p.host().game.press(Game::Button::Continue);
    CHECK(!p.host().game.loading());
    p.join(1);
    REQUIRE_MSG(p.until(60, [&] { return in_the_level(p); }), "%s", p.describe().c_str());
    CHECK_LEVEL(p, 1);
    on_to(p, 2);
    CHECK_LEVEL(p, 2);
}

TEST(Size_AnUnusedLevelForAnotherNumber) {
    // The friend has the level for one ready when he hears that it is one for two: the same rooms would not do.
    Party p(2, 316);
    p.open_session();
    into_a_level(p);
    p[1].game.pace = {.load = 0.5, .load_spread = 0, .build = 1, .build_spread = 0, .loot = 30};  // it stands, and he is not in it
    p.join(1);
    REQUIRE(p.until(20, [&] { return p[1].game.level == LevelState::Built; }));
    CHECK_EQ(p[1].game.made_for, 1);
    scene::WorldInfo larger = *p.host().core.destination();
    larger.run->players = 2;
    std::vector<u8> bytes;
    encode(larger, bytes);
    const u32 visit = p[1].game.visit;
    p.host().registry->open_world(bytes);
    REQUIRE(p.until(20, [&] { return p[1].game.visit != visit && p[1].game.level != LevelState::None; }));
    CHECK_EQ(p[1].game.made_for, 2);
}

TEST(Size_ASessionThatIsOpenedInALevel) {
    Party p(2, 317);
    into_a_level(p);
    p.open_session();
    p.join(1);
    REQUIRE_MSG(p.until(60, [&] { return p.all_ready(); }), "%s", p.describe().c_str());
    CHECK_LEVEL(p, 1);
    on_to(p, 1);
    CHECK_LEVEL(p, 2);
    p.check_no_mistakes();
}

TEST(Size_ClosedAndOpenedAgainInALevel) {
    Party p(2, 318);
    p.open_with_everybody();
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    into_a_level(p);
    p.leave(0);
    p.run(12);
    CHECK_EQ(p.host().core.level_is_for(), 2);
    p.open_session();
    p.join(1);
    REQUIRE_MSG(p.until(60, [&] { return p.all_ready(); }), "%s", p.describe().c_str());
    CHECK_LEVEL(p, 2);
}

TEST(Size_LoadedAgain) {
    // The game does it by itself, past everything. A third one has come meanwhile, and it is still the level that it was.
    Party p(3, 319);
    p.open_session();
    p.join(1);
    REQUIRE(p.until(20, [&] { return p.together(1) && p[1].game.in_control(); }));
    into_a_level(p);
    p.join(2);
    REQUIRE(p.until(60, [&] { return p.together(2) && p.all_ready(); }));
    const u64 layout = p.host().game.layout;
    p.host().game.raw_reload();
    p.run(1);
    REQUIRE_MSG(p.until(60, [&] { return p.host().game.level == LevelState::Playing && p.all_ready(); }), "%s", p.describe().c_str());
    CHECK_LEVEL(p, 2);
    CHECK_EQ(p.host().game.layout, layout);
    on_to(p, 1);
    CHECK_LEVEL(p, 3);
}

TEST(Size_TheSameLevelOnceMore) {
    // Through the front door this time: the same run, the same stage.
    Party p(2, 320);
    p.open_session();
    into_a_level(p);
    p.join(1);
    REQUIRE(p.until(60, [&] { return p.all_ready(); }));
    CHECK_LEVEL(p, 1);
    p.host().game.transition(kFacility, Keep::Player, true);
    p.run(1);
    REQUIRE_MSG(p.until(60, [&] { return p.host().game.level == LevelState::Playing && p.all_ready(); }), "%s", p.describe().c_str());
    CHECK_LEVEL(p, 1);
}

TEST(Size_TheFeatureIsSwitchedOffAndOnAgain) {
    Party p(2, 321);
    p.open_with_everybody();
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    into_a_level(p);
    for (const int who : {1, 0}) {
        p.switch_off(who);
        p.run(1);
        p.switch_on(who);
        p.run(1);
        REQUIRE_MSG(p.until(60, [&] { return p.all_ready(); }), "%s", p.describe().c_str());
        CHECK_LEVEL(p, 2);
    }
    // It is off while his level is made: that is the stock one then, and the others have to hear of it.
    p.switch_off(0);
    p.host().game.start_run(new_run(p.random, true));
    REQUIRE(p.until(30, [&] { return p.host().game.level == LevelState::Built; }));
    p.switch_on(0);
    REQUIRE_MSG(p.until(60, [&] { return p.host().game.level == LevelState::Playing && p.all_ready(); }), "%s", p.describe().c_str());
    CHECK_LEVEL(p, 1);
}

TEST(Size_AGeneratorThatDoesNotAsk) {
    // "run" is switched off at the host: his levels are those of the game, and he says so before anybody has built another one.
    Party p(2, 322);
    p.host().game.stock_levels = true;
    p.open_with_everybody();
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    into_a_level(p);
    CHECK_LEVEL(p, 1);
    CHECK_EQ(p[1].game.entries.size(), size_t(1));
}

TEST(Size_AGuestWhoseGeneratorDoesNotAsk) {
    // It would make another level than the host's. He is told before he goes anywhere.
    Party p(3, 324);
    p[1].game.stock_levels = true;
    p.open_with_everybody();
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    p.host().game.start_run(new_run(p.random, true));
    p.run(2);
    REQUIRE_MSG(p.until(60, [&] { return in_the_level(p); }), "%s", p.describe().c_str());
    CHECK(!p[1].in_session() && p[1].game.scene == kHub && p[1].game.entries.empty());
    REQUIRE(p[1].left_because.size() == 1);
    CHECK_MSG(p[1].left_because[0].find("\"run\"") != std::string::npos, "%s", p[1].left_because[0].c_str());
    CHECK(p[2].in_session());
    for (const int i : {0, 2}) CHECK_EQ(p[i].game.made_for, 3);
    p.check_no_mistakes();
    // Into a level for one he can come.
    Party q(2, 325);
    q[1].game.stock_levels = true;
    q[1].game.flags = q.host().game.flags;  // it goes by his own save, also about who is locked up
    q.open_session();
    into_a_level(q);
    q.join(1);
    REQUIRE_MSG(q.until(60, [&] { return q.all_ready(); }), "%s", q.describe().c_str());
    CHECK_LEVEL(q, 1);
}

TEST(Size_InTheLevelOfALostHost) {
    // Whoever hosts on in it says for how many it was made, and not how many are there.
    Party p(3, 323);
    p.open_with_everybody();
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    into_a_level(p);
    CHECK_LEVEL(p, 3);
    p.leave(0);
    p.step(p.frame);
    p.open_session_of(1);
    p.run(2);
    CHECK(p[1].game.kind() == Kind::Facility);
    const scene::WorldInfo* here = p[1].core.destination();
    REQUIRE(here != nullptr && here->run.has_value());
    CHECK_EQ(int(here->run->players), 3);
    CHECK_EQ(p[1].core.level_is_for(), 3);
}

// ---- the table

TEST(SizeTable_NothingForOne) {
    for (int stage = -1; stage <= run::kStages; stage++) {
        CHECK(run::more_rooms(stage, 1) == run::Rooms{} && run::more_rooms(stage, 0) == run::Rooms{});
        CHECK_EQ(run::fighters(stage, 1), 0);
        for (int stock = 0; stock < 5; stock++) CHECK_EQ(run::responders(stage, 1, stock, 0), stock);
    }
    CHECK(run::more_loot(1).money == 1 && run::more_loot(1).places == 1 && run::more_loot(1).terminals == 1);
    // The bridge, and levels that are none of the campaign.
    for (int players = 2; players <= 4; players++)
        for (const int stage : {5, -1, 6}) CHECK(run::more_rooms(stage, players) == run::Rooms{} && run::fighters(stage, players) == 0);
}

/// Rooms of one kind in a level of the campaign, and how many there are in the game: one more is one that is there already.
TEST(SizeTable_WhatTheGameHas) {
    for (int players = 2; players <= 4; players++) {
        const run::Rooms a = run::more_rooms(0, players), b = run::more_rooms(1, players), c = run::more_rooms(2, players), d = run::more_rooms(3, players), e = run::more_rooms(4, players);
        CHECK(1 + a.left.fights <= 3);
        CHECK(1 + a.left.checkpoints <= 4);
        CHECK(3 + b.ring <= run::kLongestRing && 3 + b.ring <= 8);
        CHECK(2 + c.warehouses <= 3);                    // pits
        CHECK(1 + c.stairs <= 2 + c.warehouses);         // else the level never gets ready
        CHECK(d.first_quarters + d.last_quarters <= 4);  // each a second time, and none a third time
        for (const run::Rooms& r : {a, b, c, d, e}) CHECK(r.supply >= 0 && r.supply <= 4 && r.store >= 0 && r.store <= 2);
        CHECK(d.store == 0 && e.store == 0);  // these stages have no such rooms
        // Each stage has numbers of its own, and those of another one would do nothing.
        CHECK((a == run::Rooms{.supply = a.supply, .store = a.store, .left = a.left}));
        CHECK((b == run::Rooms{.supply = b.supply, .store = b.store, .ring = b.ring}));
        CHECK((c == run::Rooms{.supply = c.supply, .store = c.store, .warehouses = c.warehouses, .stairs = c.stairs}));
        CHECK((d == run::Rooms{.supply = d.supply, .first_quarters = d.first_quarters, .last_quarters = d.last_quarters}));
        CHECK((e == run::Rooms{.supply = e.supply, .first_checkpoint = e.first_checkpoint, .checkpoint_supply = e.checkpoint_supply}));
    }
}

TEST(SizeTable_NeverLessForMorePlayers) {
    const auto sum = [](const run::Rooms& r) {
        return r.supply + r.store + r.left.checkpoints + r.left.fights + r.ring + r.warehouses + r.stairs + r.first_quarters + r.last_quarters + r.first_checkpoint + r.checkpoint_supply;
    };
    for (int players = 2; players <= 4; players++) {
        for (int stage = 0; stage < run::kGrowing; stage++) {
            CHECK(sum(run::more_rooms(stage, players)) >= sum(run::more_rooms(stage, players - 1)));
            CHECK(sum(run::more_rooms(stage, players)) > 0);
            CHECK(run::fighters(stage, players) > run::fighters(stage, players - 1));
        }
        const run::Loot more = run::more_loot(players), less = run::more_loot(players - 1);
        CHECK(more.money > less.money && more.places >= less.places && more.terminals > less.terminals);
        for (int stage = 0; stage < run::kStages; stage++) CHECK(run::responders(stage, players, 1, 0) >= run::responders(stage, players - 1, 1, 0));
    }
}

/// With more rooms a level for four has up to 34,000 objects, and the largest of the game itself 24,000. This holds until somebody has seen on
/// the headset that it carries more than a level for three.
TEST(SizeTable_FourGetTheRoomsOfThree) {
    for (int stage = 0; stage < run::kGrowing; stage++) CHECK_MSG(run::more_rooms(stage, 4) == run::more_rooms(stage, 3), "stage %d", stage);
}

TEST(SizeTable_NobodyIsFlooded) {
    constexpr int kStock[] = {5, 19, 21, 33, 16}, kTubes[] = {4, 6, 6, 3, 6, 2}, kWave[] = {2, 1, 2, 3, 3, 1};
    for (int players = 2; players <= 4; players++) {
        const int most = run::of(run::kMostAlive, players);
        CHECK(most < run::kMostLiving);
        for (int stage = 0; stage < run::kGrowing; stage++) {
            const int fighters = run::fighters(stage, players);
            CHECK(fighters > kStock[stage]);
            CHECK(fighters < kStock[stage] * players);  // one shot calls them all
            CHECK(float(fighters) * (1 + run::kFightersSpread) < float(most));
        }
        for (int stage = 0; stage < run::kStages; stage++) {
            const int wave = run::responders(stage, players, kWave[stage], 0);
            CHECK(wave >= kWave[stage] && wave <= kTubes[stage]);
            for (int living = 0; living < 100; living++) {
                const int now = run::responders(stage, players, kWave[stage], living);
                CHECK(now >= kWave[stage] && now <= wave);
                CHECK(now == kWave[stage] || living + now <= run::kMostLiving);
            }
        }
        CHECK_EQ(run::responders(-1, players, 3, 0), 3);
    }
}

TEST(SizeTable_WhichStageALevelIs) {
    const std::string at = "extref://footlong.base/";
    const char* const levels[] = {"FLevel_Bunker1_UpperReach", "FLevel_Bunker2_Offices", "FLevel_Bunker3_Warehouses", "FacilityLevel/FLevel_Bunker4_Habs", "FacilityLevel/FLevel_Bunker5_Stilts", "FacilityLevel/FLevel_Bunker6_Bridge"};
    for (int i = 0; i < 6; i++) CHECK_EQ(run::stage_of(at + levels[i]), i);
    for (const char* other : {"", "/", "FacilityLevel/", "FacilityLevel/FLevel_Bunker2_Offices withHallVariation", "FacilityLevel/FLevel_Bunker3_Warehouses_NoEnemies", "FLevel_Wishlist"}) CHECK_EQ(run::stage_of(at + other), -1);
    CHECK_EQ(run::stage_of(""), -1);
}
