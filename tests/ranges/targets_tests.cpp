// Targets that belong to a scene: what a hit does to them, who has done it, who follows.
#include "party.hpp"

using namespace range_test;

namespace {

constexpr int kPaper = 12;  // on the sniper range: twelve of steel, then the sheet

Look after(Class cls, const Look& from, const Look& to) {
    std::vector<Act> acts;
    difference(cls, from, to, acts);
    Look look = from;
    for (const Act& a : acts) CHECK(apply(cls, 200, a, look));
    return look;
}

}  // namespace

// ---- one target

TEST(Difference_LeadsFromOneLookToTheOther) {
    net::Random r(11);
    const auto hole = [&] { return Hole::of({float(r.between(-0.5, 0.5)), float(r.between(-0.5, 0.5))}, 0, float(r.unit()), 1); };
    for (int i = 0; i < 20000; i++) {
        Look a, b;
        a.place = u8(1 + r.below(10));
        for (int k = r.below(16); k > 0; k--) a.add(hole());
        // What a player can do between two looks: shoot on, wipe and shoot on, send it away.
        b = a;
        if (r.chance(0.3)) b.count = 0;
        for (int k = r.below(13); k > 0; k--) b.add(hole());
        if (r.chance(0.3)) b.place = u8(1 + r.below(10));
        CHECK(after(Class::Paper, a, b) == b);
        a.count = b.count = 0;
        CHECK(after(Class::Steel, a, b) == b);
    }
    // Hits on zones only ever make it better.
    for (int first = 0; first < 4; first++)
        for (int second = first; second < 4; second++)
            for (int hit = 1; hit < 4; hit++) {
                Range range(0);
                range.build(Scene::Practical);
                if (first) range.hit_zones(5, {first});
                if (second) range.hit_zones(5, {second});
                const Look before = range.look_of(5);
                range.hit_zones(5, {hit});
                CHECK(after(Class::Scored, before, range.look_of(5)) == range.look_of(5));
            }
}

TEST(Difference_SaysOnlyWhatWasDone) {
    Look a, b;
    for (int i = 0; i < 10; i++) a.add(Hole::of({0.01f * float(i), 0}, 0, 1, 1));
    b = a;
    b.add(Hole::of({0.3f, 0.3f}, 0, 1, 1));  // the first one has gone for it
    std::vector<Act> acts;
    difference(Class::Paper, a, b, acts);
    REQUIRE(acts.size() == 1);
    CHECK_EQ(acts[0].what, Act::What::Hole);
    acts.clear();
    difference(Class::Paper, a, Look{}, acts);
    REQUIRE(acts.size() == 1);
    CHECK_EQ(acts[0].what, Act::What::Clear);
    acts.clear();
    difference(Class::Paper, a, a, acts);
    difference(Class::Steel, a, a, acts);
    difference(Class::Scored, a, a, acts);
    CHECK(acts.empty());
}

TEST(Apply_WhatComesTooLateOrMakesNoSenseChangesNothing) {
    Look look;
    look.place = 2;
    CHECK(!apply(Class::Steel, 3, {.what = Act::What::Step, .from = 1, .to = 3}, look));  // somebody was quicker
    CHECK(!apply(Class::Steel, 3, {.what = Act::What::Step, .from = 0, .to = 2}, look));
    CHECK(!apply(Class::Steel, 3, {.what = Act::What::Step, .from = 2, .to = 4}, look));
    CHECK(!apply(Class::Steel, 3, {.what = Act::What::Step, .from = 2, .to = 0}, look));
    CHECK(!apply(Class::Steel, 3, {.what = Act::What::Clear}, look));
    CHECK(!apply(Class::Steel, 3, {.what = Act::What::Timed}, look));
    CHECK(!apply(Class::Paper, 9, {.what = Act::What::Rail, .to = 10}, look));
    CHECK(!apply(Class::Paper, 9, {.what = Act::What::Rail, .to = 2}, look));  // there already
    CHECK(!apply(Class::Paper, 9, {.what = Act::What::Clear}, look));
    CHECK(!apply(Class::Scored, 15, {.what = Act::What::Zones, .to = 16}, look));
    CHECK_EQ(int(look.place), 2);
    CHECK(apply(Class::Steel, 3, {.what = Act::What::Step, .from = 2, .to = 3}, look));
    CHECK_EQ(int(look.place), 3);
}

// ---- steel

TEST(Steel_AGuestHits_EverybodySeesItMove) {
    In p(Scene::Sniper);
    p.at(1).hit_steel(3);
    p.frame();
    CHECK_EQ(int(p.at(1).look_of(3).place), 2);  // for him at once
    CHECK_EQ(int(p.at(0).look_of(3).place), 0);
    CHECK(p.until([&] { return p.at(0).look_of(3).place == 2 && p.at(2).look_of(3).place == 2; }, 0.3));
    CHECK(p.until([&] { return p[1].core.at_rest(); }, 0.3));  // he has his answer
    p.same_as_the_host("after one hit");
    // One hit, and everybody has heard it once.
    for (int i = 0; i < 3; i++) {
        CHECK_EQ(p.at(i).targets[3].hits, 1);
        CHECK_EQ(p.at(i).targets[3].steps, 1);
    }
    CHECK_EQ(p.at(1).shows, 0);  // the mod has not touched his own
    CHECK_EQ(p[0].heard_from_guests, 1);
}

TEST(Steel_TheHostHits_NobodyEchoes) {
    In p(Scene::Sniper);
    for (int k = 0; k < 5; k++) {
        p.at(0).hit_steel(7);
        p.run(0.5);
    }
    p.same_as_the_host("after five hits");
    CHECK_EQ(int(p.at(2).look_of(7).place), 3);  // 2, 3, 1, 2, 3
    for (int i = 1; i < 3; i++) CHECK_EQ(p.at(i).targets[7].hits, 5);
    CHECK_EQ(p[0].heard_from_guests, 0);
}

TEST(Steel_TwoHitTheSameOneAtTheSameMoment_ItMovesOnce) {
    In p(Scene::Sniper, 4);
    for (int i = 1; i < 4; i++) p.at(i).hit_steel(0);
    p.same_as_the_host("after three hits at once");
    CHECK_EQ(int(p.at(0).look_of(0).place), 2);
    CHECK_EQ(p.at(0).targets[0].steps, 1);
    CHECK_EQ(p[0].core.counts().heard, 3u);
    CHECK_EQ(p[0].core.counts().counted, 1u);
}

TEST(Steel_AGuestHitsFasterThanTheAnswerComes) {
    In p(Scene::Sniper, 3, {.latency = 0.3});
    p.at(1).hit_steel(4);
    for (int k = 0; k < 3; k++) {
        REQUIRE(p.until([&] { return p.at(1).stands(4); }, 1));
        p.at(1).hit_steel(4);
    }
    p.same_as_the_host("after four hits in a row");
    CHECK_EQ(int(p.at(0).look_of(4).place), 2);  // 2, 3, 1, 2
    CHECK_EQ(p.at(1).targets[4].steps, 4);
    CHECK_EQ(p.at(1).shows, 0);  // it never jumped back for him
}

TEST(Steel_WhoComesLaterFindsItWhereItIs) {
    Party p(3);
    p[0].open_session();
    p[1].join();
    p[0].go_to(Scene::Sniper);
    REQUIRE(p.everybody_plays());
    p.at(1).hit_steel(2);
    p.run(1);
    p.at(0).hit_steel(2);
    p.at(0).hit_steel(9);
    p.run(1);
    p[2].join();
    REQUIRE(p.everybody_plays());
    p.same_as_the_host("after somebody has joined");
    CHECK_EQ(int(p.at(2).look_of(2).place), 3);
    CHECK_EQ(p.at(2).targets[2].hits + p.at(2).targets[9].hits, 0);  // without a sound: it was so before he came
    CHECK_EQ(p.at(2).shows, 2);
}

TEST(Steel_HeWasThereAlone_AndHasShotAtThem) {
    // Both stand in the same scene when they meet. Nothing is loaded again; the guest's own hits count for nobody.
    Party p(2);
    p[0].alone_in(Scene::Sniper);
    p[1].alone_in(Scene::Sniper);
    p.at(0).hit_steel(1);
    p.at(1).hit_steel(1);
    p.at(1).hit_steel(5);
    p.at(1).shoot_paper(kPaper, 0.1f, 0.1f);
    p.run(1);
    p.at(1).hit_steel(1);
    p.run(1);
    p[0].open_session();
    p[0].go_to(Scene::Sniper, true);
    p.run(0.5);
    p[1].join();
    REQUIRE(p.everybody_plays());
    p.same_as_the_host("after they have met");
    CHECK_EQ(int(p.at(1).look_of(1).place), 2);
    CHECK_EQ(int(p.at(1).look_of(5).place), 0);
    CHECK_EQ(p[0].heard_from_guests, 0);
}

// ---- the sheet

TEST(Paper_EveryHoleOfEverybodyIsThere) {
    In p(Scene::Indoor, 4);
    for (int i = 0; i < 4; i++) p.at(i).shoot_paper(0, 0.1f * float(i), -0.2f, 0.05f, 9);
    p.frame();
    CHECK_EQ(p.at(2).holes(0).size(), size_t(1));
    p.same_as_the_host("after a hole from each");
    CHECK_EQ(p.at(0).holes(0).size(), size_t(4));
    CHECK(p.at(3).holes(0).back() == p.at(0).holes(0).back());
    CHECK_EQ(int(p.at(1).holes(0)[0].bullets), 9);
}

TEST(Paper_ALongBurstOfTwo) {
    In p(Scene::Indoor, 3, {.latency = 0.08, .jitter = 0.03, .loss = 0.05});
    for (int k = 0; k < 40; k++) {
        p.at(1).shoot_paper(0, 0.01f * float(k), 0.1f);
        if (k % 2) p.at(2).shoot_paper(0, -0.01f * float(k), 0.1f);
        p.run(0.07);
    }
    p.same_as_the_host("after two bursts");
    CHECK_EQ(p.at(0).targets[0].added, 60);  // none was lost, none counted twice
    CHECK_EQ(p[1].core.counts().sent + p[2].core.counts().sent, 60u);
    CHECK_EQ(p[0].core.counts().heard, 60u);
    CHECK_EQ(p[0].core.counts().counted, 60u);
    CHECK_EQ(p.at(0).holes(0).size(), size_t(10));
}

TEST(Paper_ButtonsOfEverybody) {
    In p(Scene::Sniper);
    p.at(1).rail(kPaper, 1);
    p.run(0.3);
    p.at(2).rail(kPaper, 1);
    p.run(0.3);
    p.at(0).rail(kPaper, 1);
    p.at(1).shoot_paper(kPaper, 0, 0);
    p.same_as_the_host("after three steps on the rail");
    CHECK_EQ(int(p.at(1).look_of(kPaper).place), 3);
    CHECK_EQ(p.at(2).holes(kPaper).size(), size_t(1));
    p.at(2).wipe(kPaper);
    p.same_as_the_host("after it was wiped");
    CHECK(p.at(0).holes(kPaper).empty());
    CHECK_EQ(int(p.at(0).look_of(kPaper).place), 3);
    // Back to where the scene had it: nothing is left to tell a late joiner.
    for (int k = 0; k < 3; k++) p.at(1).rail(kPaper, -1);
    p.same_as_the_host("after it was sent back");
    const rep::Entity* board = nullptr;
    p[1].registry->each(game::kRun, [&](rep::Entity& e) { board = &e; });
    REQUIRE(board != nullptr);
    board->each_state([](rep::FieldId f, Bytes) { CHECK_EQ(f, kTimedField); });
}

TEST(Paper_WipedByOneWhileTheOtherShoots) {
    In p(Scene::Indoor);
    for (int k = 0; k < 6; k++) p.at(1).shoot_paper(0, 0.05f * float(k), 0);
    REQUIRE(p.calm());
    const Hole last = p.at(1).shoot_paper(0, 0.4f, 0.4f);
    p.at(2).wipe(0);
    p.same_as_the_host("after both at once");
    // Which of them the host has heard first is open, but it is one of the two.
    const size_t left = p.at(0).holes(0).size();
    CHECK(left == 0 || (left == 1 && p.at(0).holes(0)[0] == last));
}

// ---- the scored ones

TEST(Scored_TheBestTwoOfAllCount) {
    In p(Scene::Practical, 4);
    p.at(1).hit_zones(4, {2});
    p.at(2).hit_zones(4, {3});
    p.at(3).hit_zones(4, {1});
    p.same_as_the_host("after three hits");
    CHECK_EQ(int(p.at(0).look_of(4).place), int(zones(1, 2)));
    p.at(1).hit_zones(4, {1, 1, 3});
    p.same_as_the_host("after a load of shot");
    CHECK_EQ(int(p.at(2).look_of(4).place), int(zones(1, 1)));
    // Two targets of the same name: told apart by where they stand.
    p.at(2).hit_zones(1, {1});
    p.same_as_the_host("after one that must not be hit");
    CHECK(p.at(0).targets[1].struck && !p.at(0).targets[0].struck);
    const int shows = p.at(0).shows;
    p.at(1).hit_zones(0, {1});
    p.at(2).hit_zones(0, {1});
    p.same_as_the_host("after two at the same time");
    CHECK_EQ(p.at(0).shows, shows + 1);
}

// ---- when something goes wrong

TEST(Targets_TheHostHasTakenHisHeadsetOff) {
    In p(Scene::Sniper, 2);
    p.at(0).hit_steel(0);
    p.run(0.5);
    p[0].frozen = true;
    p.net.outage(1, 20);
    p.at(1).hit_steel(0);
    p.run(20);
    CHECK_EQ(int(p.at(1).look_of(0).place), 3);  // his own hit stays
    CHECK_EQ(p.at(1).shows, 1);
    p[0].frozen = false;
    p.same_as_the_host("after the host is back");
    CHECK_EQ(int(p.at(0).look_of(0).place), 3);
}

TEST(Targets_AHostWhoNeverAnswers) {
    In p(Scene::Sniper, 2);
    p[0].deaf = true;
    p.at(1).hit_steel(0);
    p.run(3);
    CHECK_EQ(int(p.at(1).look_of(0).place), 2);
    p.run(4);
    CHECK_EQ(int(p.at(1).look_of(0).place), 0);  // what the host has is what counts
    p.same_as_the_host("after his patience has ended");
}

TEST(Targets_NothingIsHeardForAWhile) {
    In p(Scene::Sniper, 3);
    p.net.outage(1, 8);
    p.at(1).hit_steel(0);
    p.at(1).shoot_paper(kPaper, 0.2f, 0.2f);
    p.at(2).hit_steel(0);
    p.at(2).hit_steel(6);
    p.run(9);
    p.same_as_the_host("after the outage");
    CHECK_EQ(p.at(0).targets[0].steps, 1);
    CHECK_EQ(p.at(1).holes(kPaper).size(), size_t(1));
}

TEST(Targets_WhatWasUnderWayAtARepairIsGone) {
    In p(Scene::Sniper, 2);
    p[0].deaf = true;
    p.at(1).hit_steel(0);
    p.run(0.5);
    p[0].deaf = false;
    p[1].core.resynced();
    p.run(0.2);
    CHECK_EQ(int(p.at(1).look_of(0).place), 0);
    p.at(1).hit_steel(0);
    p.same_as_the_host("after the repair");
    CHECK_EQ(int(p.at(0).look_of(0).place), 2);
}

TEST(Targets_OneThatDoesNotObeyIsLeftAlone) {
    In p(Scene::Sniper, 2);
    p.at(1).broken = 3;
    p.at(0).hit_steel(3);
    p.run(2);
    CHECK_EQ(p.at(1).shows, 1);
    REQUIRE(Warnings::lines.size() == 1);
    CHECK(Warnings::lines[0].find("stays at 0") != std::string::npos);
    Warnings::lines.clear();
    p.at(1).broken = -1;
    p.at(0).hit_steel(3);
    p.same_as_the_host("after the next hit");
}

TEST(Targets_TheFeatureWasOffForAWhile) {
    In p(Scene::Sniper, 3);
    p.at(1).shoot_paper(kPaper, 0.1f, 0);
    p.at(0).hit_steel(2);
    p.same_as_the_host("before");
    p[0].off_and_on([&] {
        p.at(0).wipe(kPaper);
        p.at(0).hit_steel(6);
        p.at(0).play(0.3);
    });
    p.same_as_the_host("after the host has it on again");
    CHECK(p.at(2).holes(kPaper).empty());
    CHECK_EQ(int(p.at(2).look_of(6).place), 2);
    CHECK_EQ(int(p.at(2).look_of(2).place), 2);
    p[1].off_and_on([&] { p.at(1).hit_steel(8); });
    p.same_as_the_host("after a guest has it on again");
    CHECK_EQ(int(p.at(1).look_of(8).place), 0);
}

TEST(Targets_WithoutTheHostEachHasThemForHimself) {
    // He has switched this feature off. Nobody keeps an eye on the targets any more: what somebody does to his stays.
    In p(Scene::Sniper, 3);
    p.at(0).hit_steel(1);
    p.at(1).shoot_paper(kPaper, 0.1f, 0);
    p.same_as_the_host("before");
    p[0].switch_off();
    p.run(1);
    for (int m = 0; m < 3; m++) CHECK_MSG(p.at(m).holes(kPaper).size() == 1 && p.at(m).look_of(1).place == 2, "machine %d: something has changed with it", m);
    p.at(0).hit_steel(4);
    p.at(1).hit_steel(2);
    p.at(1).shoot_paper(kPaper, 0.2f, 0);
    p.at(2).wipe(kPaper);
    p.run(12);
    CHECK_EQ(int(p.at(1).look_of(2).place), 2);
    CHECK_EQ(p.at(1).holes(kPaper).size(), size_t(2));
    CHECK(p.at(2).holes(kPaper).empty());
    CHECK_EQ(int(p.at(2).look_of(4).place), 0);
    p[0].switch_on();
    p.run(0.5);
    p.same_as_the_host("after he has it on again");
    CHECK_EQ(int(p.at(1).look_of(4).place), 2);
    CHECK_EQ(int(p.at(1).look_of(2).place), 0);
    CHECK_EQ(p.at(1).holes(kPaper).size(), size_t(1));
    CHECK_EQ(p.at(2).holes(kPaper).size(), size_t(1));
    p.at(2).hit_steel(7);
    p.same_as_the_host("and they are shared");
}

TEST(Targets_TheHostHasNeverHadIt) {
    In p(Scene::Indoor, 2);
    p[0].switch_off();
    p[0].go_to(Scene::Sniper);
    REQUIRE(p.everybody_plays());
    p.at(1).hit_steel(2);
    p.at(0).hit_steel(5);
    p.run(12);
    CHECK_EQ(int(p.at(1).look_of(2).place), 2);
    p[0].switch_on();
    p.run(0.5);
    p.same_as_the_host("after he has switched it on");
    CHECK_EQ(int(p.at(1).look_of(5).place), 2);
    CHECK_EQ(int(p.at(1).look_of(2).place), 0);
}

TEST(Targets_TheEntityOfTheRunComesLate) {
    Party p(2);
    p[0].open_session();
    p[1].join();
    p[0].go_to(Scene::Sniper, false, false);
    REQUIRE(p.everybody_plays());
    p.at(0).hit_steel(1);
    p.at(1).hit_steel(4);
    p.run(1);
    CHECK_EQ(int(p.at(1).look_of(1).place), 0);
    p[0].registry->spawn(game::kRun, {});
    p.same_as_the_host("after it has come");
    CHECK_EQ(int(p.at(1).look_of(1).place), 2);
    CHECK_EQ(int(p.at(1).look_of(4).place), 2);
}

TEST(Targets_WhatTheHostSaysMakesNoSense) {
    Range r(0);
    r.build(Scene::Sniper);
    Targets targets(r);
    targets.set_scene(r.survey());
    targets.follow(1, false);
    const auto say = [&](int target, Class cls, u8 more) {
        std::vector<u8> bytes{u8(cls), 2, 0};
        for (u8 i = 0; i < more; i++) bytes.push_back(i);
        targets.told(target, bytes);
    };
    Warnings warnings;
    say(3, Class::Scored, 0);  // another kind of target
    say(3, Class::Steel, 1);   // too long
    say(40, Class::Steel, 0);  // there are thirteen
    CHECK_EQ(Warnings::lines.size(), size_t(3));
    targets.follow(2, false);
    CHECK_EQ(r.shows, 0);
    say(3, Class::Steel, 0);
    targets.follow(3, false);
    CHECK_EQ(r.shows, 1);
}

TEST(Targets_AnotherScene_StartsAnew) {
    In p(Scene::Sniper);
    p.at(1).hit_steel(2);
    REQUIRE(p.calm());
    p.at(1).hit_steel(5);  // under way when the host goes
    p[0].go_to(Scene::Indoor);
    REQUIRE(p.everybody_plays());
    p.at(2).shoot_paper(0, 0, 0);
    p.same_as_the_host("in the next scene");
    p[0].go_to(Scene::Sniper);
    REQUIRE(p.everybody_plays());
    p.same_as_the_host("back again");
    CHECK_EQ(int(p.at(0).look_of(2).place), 0);
}

// The next world is open before the picture is black, and what stands there till then belongs to the old one.
TEST(Targets_WhatTheOldSceneHadIsNotSaidOfTheNextOne) {
    In p(Scene::Indoor);
    p.at(1).shoot_paper(0, 0, 0);
    p.at(0).shoot_paper(0, 0.1f, 0);
    p.same_as_the_host("a sheet with two holes");
    p[0].sets_out_for(Scene::Sniper);   // the first one there is of steel
    REQUIRE(p.everybody_plays());
    p.same_as_the_host("in the next scene");
    CHECK(p.board_is_empty());
    p.at(2).hit_steel(0);
    p.same_as_the_host("and a target of the next scene is hit");
    p[0].sets_out_for(Scene::Indoor);   // and there a sheet
    REQUIRE(p.everybody_plays());
    p.same_as_the_host("back again");
    CHECK(p.board_is_empty());
}

TEST(Targets_WithoutASessionNobodyTouchesThem) {
    Party p(2);
    p[1].alone_in(Scene::Sniper);
    p.at(1).hit_steel(2);
    p.at(1).shoot_paper(kPaper, 0, 0);
    p.run(2);
    CHECK_EQ(p.at(1).shows, 0);
    p[0].open_session();
    p[1].join();
    p[0].go_to(Scene::Sniper);
    REQUIRE(p.everybody_plays());
    p.at(0).hit_steel(2);
    REQUIRE(p.calm());
    p[1].leave();
    const int shows = p.at(1).shows;
    p.at(1).hit_steel(2);
    p.at(0).hit_steel(2);
    p.run(2);
    CHECK_EQ(p.at(1).shows, shows);
    CHECK_EQ(int(p.at(1).look_of(2).place), 3);
}
