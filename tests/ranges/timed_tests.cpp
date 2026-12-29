// Timed challenges for several players: the host is judged, the others shoot along.
#include <set>

#include "party.hpp"

using namespace range_test;

namespace {

constexpr const char* kEasy = "easy";  // four targets
constexpr const char* kMany = "many";  // thirty, four of which must not be hit

/// A challenge runs at the host, and everybody stands at the firing line.
struct Running4 : In {
    explicit Running4(const char* challenge = kEasy, int count = 3, rep::Way way = {.latency = 0.03, .jitter = 0.01}) : In(Scene::Challenges, count, way) {
        at(0).start(challenge);
        REQUIRE(calm());
        run(1);
    }
    bool everybody_has(int bull, bool down) {
        for (auto& m : machines)
            if (bull >= int(m->range.bulls.size()) || m->range.bulls[size_t(bull)].completed != down) return false;
        return true;
    }
};

int with(const std::vector<std::string>& said, const char* part) {
    return int(std::count_if(said.begin(), said.end(), [&](const std::string& s) { return s.find(part) != std::string::npos; }));
}

}  // namespace

TEST(Timed_TheOthersGetTargetsGunsAndAPlace) {
    Running4 p(kEasy, 4);
    std::set<std::pair<float, float>> tables;
    for (int i = 0; i < 4; i++) {
        Range& r = p.at(i);
        CHECK_EQ(r.bulls.size(), size_t(4));
        CHECK_EQ(r.challenge_runs, i == 0);  // no clock, no score, no end of their own
        REQUIRE(r.things.size() == 1);
        tables.insert({r.things.begin()->second.at.x, r.things.begin()->second.at.z});
        CHECK(!r.dark);
        CHECK(std::fabs(r.feet_at.y + 6) < 0.01f);  // down at the firing line
        if (i == 0) continue;
        CHECK_EQ(r.jumps, 1);
        CHECK_EQ(with(r.said, "Shoot along"), 1);
        CHECK(std::fabs(r.shown_clock - p.at(0).clock) < 0.2f);
    }
    CHECK_EQ(tables.size(), size_t(4));
    for (int a = 0; a < 4; a++)
        for (int b = 0; b < a; b++) CHECK(distance(p.at(a).feet_at, p.at(b).feet_at) > 1.5f);
    p.same_as_the_host("while it runs");
}

TEST(Timed_AGuestHits_ItCountsForTheHost) {
    Running4 p;
    p.at(1).hit_bull(2, {0, 0.1f, 0});
    p.frame();
    CHECK(p.at(1).bulls[2].completed);
    CHECK(!p.at(0).bulls[2].completed);
    CHECK(p.until([&] { return p.everybody_has(2, true); }, 0.3));
    CHECK_EQ(p.at(0).score, 90.0f);  // by where he has hit it
    CHECK_EQ(p.at(1).heard, 0);
    CHECK_EQ(p.at(2).heard, 1);
    p.at(0).hit_bull(0);
    CHECK(p.until([&] { return p.everybody_has(0, true); }, 0.3));
    p.same_as_the_host("after two hits");
    CHECK_EQ(p[0].heard_from_guests, 1);
}

TEST(Timed_TheLastHitIsAGuests_EverybodyReadsTheResult) {
    Running4 p;
    p.at(0).hit_bull(0);
    p.at(1).hit_bull(1);
    p.at(2).hit_bull(2);
    p.run(0.5);
    p.at(2).hit_bull(3);
    p.same_as_the_host("after the last hit");
    REQUIRE(p.at(0).results.size() == 1);  // the host's game keeps it
    CHECK(p.at(0).results[0].completed);
    CHECK(p.at(0).results[0].points > 4 * 95);
    for (int i = 1; i < 3; i++) {
        Range& r = p.at(i);
        CHECK(r.results.empty());
        CHECK(r.bulls.empty());
        CHECK(r.things.empty());  // what it has given out is gone
        REQUIRE(r.said.size() == 2);
        CHECK(r.said[1].find("Silver") != std::string::npos);
        CHECK(r.said[1].find(std::to_string(p.at(0).results[0].points)) != std::string::npos);
        CHECK_EQ(r.jumps, 1);  // he stays down there for the next one
    }
}

TEST(Timed_TwoHitTheSameTarget_ItCountsOnce) {
    Running4 p(kEasy, 4);
    for (int i = 0; i < 4; i++) p.at(i).hit_bull(1, {0.01f * float(i), 0, 0});
    p.same_as_the_host("after four hits on one target");
    CHECK_EQ(p.at(0).score, 100.0f);
    CHECK_EQ(p.at(0).strikes, 0);
}

TEST(Timed_AWrongTarget_FailsForAll) {
    Running4 p(kMany);
    CHECK_EQ(p.at(1).bulls.size(), size_t(30));
    p.at(1).hit_bull(27);
    p.same_as_the_host("after the wrong target");
    REQUIRE(p.at(0).results.size() == 1);
    CHECK(!p.at(0).results[0].completed);
    for (int i = 1; i < 3; i++) CHECK_EQ(with(p.at(i).said, "Failed"), 1);
}

TEST(Timed_Retry_StartsItOnceForTheOthers) {
    Running4 p;
    p.at(1).hit_bull(0);
    p.run(0.5);
    const int before = p.at(1).sets_up;
    p.at(0).retry();  // the game starts it twice in one frame
    p.same_as_the_host("after the retry");
    for (int i = 1; i < 3; i++) {
        CHECK_EQ(p.at(i).sets_up, before + 1);
        CHECK_EQ(p.at(i).bulls.size(), size_t(4));
        CHECK_EQ(p.at(i).things.size(), size_t(1));
        CHECK_EQ(p.at(i).jumps, 1);
        CHECK(p.at(i).results.empty());
    }
    CHECK(p.everybody_has(0, false));
}

TEST(Timed_EndAndNextStartArriveTogether) {
    Running4 p;
    p.net.outage(1, 5);
    for (int i = 0; i < 4; i++) p.at(0).hit_bull(i);
    p.run(1);
    p.at(0).start(kEasy);
    p.run(5);
    p.same_as_the_host("after the outage");
    CHECK_EQ(with(p.at(1).said, "Silver"), 1);
    CHECK_EQ(with(p.at(1).said, "Shoot along"), 2);
    CHECK_EQ(p.at(1).bulls.size(), size_t(4));
}

TEST(Timed_AHitFromBeforeTheRetryDoesNotCount) {
    Running4 p(kEasy, 2, {.latency = 0.2});
    p.at(1).hit_bull(0);
    p.frame();
    p.at(0).retry();
    p.same_as_the_host("after hit and retry at once");
    CHECK_EQ(p.at(0).score, 0.0f);
    CHECK(p.everybody_has(0, false));
}

TEST(Timed_HeComesInTheMiddle) {
    Party p(3);
    p[0].open_session();
    p[1].join();
    p[0].go_to(Scene::Challenges);
    REQUIRE(p.everybody_plays());
    p.at(0).start(kMany);
    p.run(1);
    p.at(1).hit_bull(3);
    p.at(0).hit_bull(4);
    p.run(1);
    p.at(2).state = Body::Busy;  // in his tube
    p[2].join();
    REQUIRE(p.everybody_plays());
    p.run(1);
    CHECK(p.at(2).bulls.empty());
    p.at(2).state = Body::Free;
    p.run(1);
    REQUIRE(p.at(2).bulls.size() == 30);
    CHECK(p.at(2).bulls[3].completed && p.at(2).bulls[4].completed);
    CHECK_EQ(p.at(2).heard, 0);  // that was before he came
    CHECK_EQ(p.at(2).jumps, 1);
    CHECK(std::fabs(p.at(2).shown_clock - p.at(0).clock) < 0.3f);
    p.at(2).hit_bull(5);
    p.same_as_the_host("after he has shot along");
    CHECK(p.at(0).bulls[5].completed);
}

TEST(Timed_ItRunsAlreadyWhenTheSessionBegins) {
    Party p(2);
    p[0].alone_in(Scene::Challenges);
    p.at(0).start(kEasy);
    p.at(0).hit_bull(1);
    p.run(1);
    p[0].open_session();
    p[0].go_to(Scene::Challenges, true);
    p[1].join();
    REQUIRE(p.everybody_plays());
    p.same_as_the_host("after he has come");
    CHECK(p.at(1).bulls.size() == 4 && p.at(1).bulls[1].completed);
    CHECK(p.at(0).challenge_runs);
    CHECK_EQ(p.at(0).own_ended, 0);
}

TEST(Timed_AGuestsOwnChallengeEndsWhenHeComes) {
    Party p(2);
    p[1].alone_in(Scene::Challenges);
    p.at(1).start(kEasy);
    p.run(0.5);
    p[0].open_session();
    p[0].go_to(Scene::Challenges);
    p[1].join();
    REQUIRE(p.everybody_plays());
    CHECK(p.calm());
    CHECK(!p.at(1).challenge_runs);
    CHECK_EQ(p.at(1).own_ended, 1);
    CHECK(p.at(1).results.empty());
}

TEST(Timed_HisOwnRunsWhileTheHostsDoes) {
    // The end of his own takes him up to the lobby. The host's begins after that, or it would take him away again.
    Party p(2);
    p[1].alone_in(Scene::Challenges);
    p[0].open_session();
    p[0].go_to(Scene::Challenges);
    p[1].join();
    REQUIRE(p.everybody_plays());
    REQUIRE(p.calm());
    p.at(1).start(kEasy);  // from before; it begins by itself after the scene was loaded
    p.at(0).start(kEasy);
    p.same_as_the_host("after both had one");
    CHECK_EQ(p.at(1).own_ended, 1);
    CHECK_EQ(p.at(1).sets_up, 1);
    CHECK(!p.at(1).challenge_runs);
    CHECK_EQ(p.at(1).bulls.size(), size_t(4));
}

TEST(Timed_HeDies_AndIsBroughtBack) {
    Running4 p;
    p.at(1).state = Body::Dead;
    p.run(10);
    CHECK_EQ(p.at(1).jumps, 1);
    p.at(1).feet_at = Range::kLobby;  // revived where he came in
    p.at(1).state = Body::Free;
    p.run(1);
    CHECK_EQ(p.at(1).jumps, 2);
    CHECK(!p.at(1).dark);
    // Who goes up by himself is left alone.
    p.at(1).feet_at = Range::kLobby;
    p.run(2);
    CHECK_EQ(p.at(1).jumps, 2);
    p.same_as_the_host("after his death");
}

TEST(Timed_TheHostGoesElsewhere) {
    Running4 p;
    p.at(1).hit_bull(0);
    p[0].go_to(Scene::Sniper);
    REQUIRE(p.everybody_plays());
    p.same_as_the_host("in the next scene");
    for (int i = 1; i < 3; i++) {
        CHECK_EQ(with(p.at(i).said, "Failed"), 0);
        CHECK(p.at(i).things.empty());
        CHECK(!p.at(i).dark);
    }
    p[0].go_to(Scene::Challenges);
    REQUIRE(p.everybody_plays());
    p.at(0).start(kEasy);
    p.same_as_the_host("back again");
    CHECK_EQ(p.at(1).bulls.size(), size_t(4));
}

TEST(Timed_ItIsDroppedWithoutAResult) {
    Running4 p;
    p.at(0).take_down();
    p.same_as_the_host("after it was called off");
    CHECK(p.at(1).bulls.empty());
    CHECK_EQ(p.at(1).said.size(), size_t(1));
}

TEST(Timed_TheSessionEndsInTheMiddle) {
    Running4 p;
    p.at(1).state = Body::Dead;
    p.run(0.1);
    p.at(1).state = Body::Free;
    p.at(1).feet_at = Range::kLobby;
    p.frame();
    p.frame();
    CHECK(p.at(1).dark);  // on his way down
    p[1].leave();
    CHECK(!p.at(1).dark);
    CHECK(p.at(1).bulls.empty() && p.at(1).things.empty());
    p.at(1).start(kEasy);  // for himself
    p.at(1).hit_bull(0);
    p.run(1);
    CHECK(p.at(1).challenge_runs);
    p.at(2).hit_bull(3);
    p.same_as_the_host("without him");
    CHECK_EQ(p.at(0).score, 95.0f);
}

TEST(Timed_TheFeatureWasOffForAWhile) {
    Running4 p;
    p[1].off_and_on([] {});
    p.same_as_the_host("after a guest has it on again");
    CHECK_EQ(p.at(1).bulls.size(), size_t(4));
    p[0].off_and_on([&] { p.at(0).hit_bull(0); });
    p.run(0.5);
    p.at(1).hit_bull(1);
    p.same_as_the_host("after the host has it on again");
    CHECK(p.everybody_has(1, true) && p.at(1).bulls[0].completed);
    // It ends while nobody watches.
    p[0].off_and_on([&] { p.at(0).take_down(); });
    p.same_as_the_host("after its end was missed");
    CHECK(p.at(1).bulls.empty() && p.at(2).bulls.empty());
}

TEST(Timed_WithoutTheHostThereIsNone) {
    // He has switched this feature off and goes on alone: nobody would count the hits of the others.
    Running4 p;
    p.at(1).hit_bull(2);
    p.same_as_the_host("before");
    p[0].switch_off();
    p.run(1);
    for (int m : {1, 2}) {
        CHECK(p.at(m).bulls.empty());
        CHECK(p.at(m).things.empty());
        CHECK_EQ(with(p.at(m).said, "Failed"), 0);
        CHECK(!p.at(m).dark);
    }
    CHECK(p.at(0).challenge_runs);
    p.at(0).hit_bull(0);
    p.run(8);
    p[0].switch_on();
    p.same_as_the_host("after he has it on again");
    for (int m : {1, 2}) {
        REQUIRE(p.at(m).bulls.size() == 4);
        CHECK(p.at(m).bulls[0].completed && p.at(m).bulls[2].completed);
        CHECK_EQ(p.at(m).things.size(), size_t(1));
        CHECK(std::fabs(p.at(m).shown_clock - p.at(0).clock) < 0.2f);
    }
    for (int i : {1, 3}) p.at(i == 1 ? 1 : 2).hit_bull(i);
    p.same_as_the_host("after the last hit");
    REQUIRE(p.at(0).results.size() == 1);
    CHECK(p.at(0).results[0].completed);
}

TEST(Timed_AFriendHasTakenTheGun) {
    Running4 p;
    p.at(1).things.begin()->second.taken = true;
    for (int i = 0; i < 4; i++) p.at(0).hit_bull(i);
    p.same_as_the_host("after the end");
    CHECK_EQ(p.at(1).things.size(), size_t(1));
}

TEST(Timed_OneThatThisGameDoesNotHave) {
    In p(Scene::Challenges, 2);
    p.at(0).start("unknown");
    p.run(1);
    REQUIRE(Warnings::lines.size() == 1);
    Warnings::lines.clear();
    CHECK_EQ(p.at(1).jumps, 0);
    CHECK(p.at(1).said.empty());
    p.at(0).start(kEasy);
    p.same_as_the_host("after one that he has");
    CHECK_EQ(p.at(1).bulls.size(), size_t(4));
}

TEST(Timed_WithoutAFiringLineNobodyIsTakenAnywhere) {
    In p(Scene::Challenges, 2);
    p.at(1).bay_is_there = false;
    p.at(0).start(kEasy);
    p.same_as_the_host("without a place to stand");
    CHECK_EQ(p.at(1).jumps, 0);
    CHECK(!p.at(1).dark);
    CHECK_EQ(p.at(1).bulls.size(), size_t(4));
}

TEST(Timed_ALongLineAndAnOutage) {
    Running4 p(kMany, 3, {.latency = 0.12, .jitter = 0.05, .loss = 0.1});
    p.net.outage(1, 6);
    for (int i = 0; i < 13; i++) {
        p.at(1).hit_bull(2 * i);
        p.at(2).hit_bull(2 * i + (i % 3 == 0 ? 0 : 1));
        p.run(0.2);
    }
    p.run(6);
    p.same_as_the_host("after the outage");
    if (p.at(0).challenge_runs)
        for (int i = 0; i < 30; i++) CHECK_EQ(p.at(1).bulls[size_t(i)].completed, p.at(0).bulls[size_t(i)].completed);
}

TEST(Timed_WhatAHitOfAnUnknownPlayerCannotDo) {
    // A message that is damaged, or speaks of a target that does not exist, changes nothing.
    Running4 p(kEasy, 2);
    std::vector<u8> bytes;
    Writer w(bytes);
    w.varint(1);
    write(w, Act{.what = Act::What::Timed, .target = 40, .run = 1});
    write(w, Act{.what = Act::What::Step, .target = 5, .from = 0, .to = 2});
    CHECK(p[1].registry->send_event(rep::kNoEntity, game::kTargetHit, w.bytes(), rep::Audience::host(), rep::Delivery::Ordered));
    p.run(0.5);
    CHECK_EQ(p.at(0).score, 0.0f);
    CHECK_EQ(p.at(0).strikes, 0);
    p.same_as_the_host("after nonsense");
    bytes.push_back(0xEE);
    CHECK(p[1].registry->send_event(rep::kNoEntity, game::kTargetHit, bytes, rep::Audience::host(), rep::Delivery::Ordered));
    p.run(0.5);
    CHECK_EQ(Warnings::lines.size(), size_t(1));
}

TEST(Words_ForThePlayers) {
    CHECK_EQ(words({.phase = Timed::Phase::Completed, .elapsed = 23.44f, .points = 845, .medal = 3}), std::string("Gold: 845 points in 23.4 seconds."));
    CHECK_EQ(words({.phase = Timed::Phase::Completed, .elapsed = 60, .points = 12}), std::string("Completed: 12 points in 60.0 seconds."));
    CHECK_EQ(words({.phase = Timed::Phase::Completed, .elapsed = 60, .points = 1}), std::string("Completed: 1 point in 60.0 seconds."));
    CHECK_EQ(words({.phase = Timed::Phase::Failed}), std::string("Failed."));
}

TEST(Timed_TheClockFollowsSlowMotion) {
    Running4 p;
    p.at(0).speed = 0.2f;
    p.run(3);
    p.at(0).speed = 1;
    p.run(1);
    CHECK(std::fabs(p.at(1).shown_clock - p.at(0).clock) < 0.35f);
    p.same_as_the_host("after slow motion");
}
