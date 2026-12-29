// The courses of the practical range for several players: the host is judged by the game, the others shoot along in what is his.
#include <set>

#include "party.hpp"

using namespace range_test;
using Phase = Course::Phase;

namespace {

constexpr const char* kHouse = "house";  // 4 sheets, 2 that must not be hit, 2 steels, 2 posts; a kit
constexpr const char* kTable = "table";  // 2 sheets, 1 steel; an empty kit, 3 things laid out
constexpr const char* kWheel = "wheel";  // 3 sheets, 1 that must not be hit, 3 steels, 4 plates; a kit, 2 things laid out
constexpr rep::Way kLine{.latency = 0.03, .jitter = 0.01};

int with(const std::vector<std::string>& said, const char* part) {
    return int(std::count_if(said.begin(), said.end(), [&](const std::string& s) { return s.find(part) != std::string::npos; }));
}

/// Everybody is up in the lobby, with things of his own.
struct Practical : In {
    std::vector<std::multiset<std::string>> before;

    explicit Practical(int count = 3, bool armed = true, rep::Way way = kLine, u64 seed = 5) : In(Scene::Practical, count, way, seed) {
        for (auto& m : machines) dress(m->range, armed);
        for (auto& m : machines) before.push_back(on_him(m->range));
    }
    void choose(const char* id, int mode = 1) {
        at(0).choose(id, mode);
        run(1.5);
    }
    /// The host has let go of the panel.
    void begins(const char* id = kHouse, int mode = 1) {
        choose(id, mode);
        at(0).start_course();
        run(0.5);
    }
    bool stands(int i) { return at(i).stood.on; }
    float from(int i, int j) { return distance(at(i).feet_at, at(j).feet_at); }
    void nothing_wrong(const char* when) {
        for (auto& m : machines) {
            for (const std::string& p : m->range.problems) CHECK_MSG(false, "%s: machine %d: %s", when, m->number, p.c_str());
            CHECK_MSG(!m->range.dark, "%s: machine %d is in the dark", when, m->number);
            CHECK_MSG(m->number == 0 || m->range.course_results.empty(), "%s: machine %d has a result of its own", when, m->number);
        }
        for (const std::string& line : lines) CHECK_MSG(false, "%s: %s", when, line.c_str());
    }
    /// Everybody has the host's course, with his targets as they are.
    void the_same(const char* when) {
        CHECK_MSG(calm(), "%s: something is under way for ever", when);
        nothing_wrong(when);
        const Range& a = at(0);
        for (int i = 1; i < count(); i++) {
            const Range& b = at(i);
            if (!machines[size_t(i)]->registry) continue;
            CHECK_MSG(b.stood.on == a.stood.on, "%s: machine %d has %s", when, i, b.stood.on ? "a course and the host none" : "no course and the host one");
            if (a.stood.on && b.stood.on) same_course(a, b, when, i);
        }
    }
    /// The button at the end. The host's game gives it a moment for what is on its way.
    void press_end(int i = 0) {
        at(i).press_end();
        run(0.4);
    }
    /// How many things of a course lie where nobody has taken them.
    int lies(int i = 0) { return int(std::count_if(at(i).things.begin(), at(i).things.end(), [](const auto& t) { return t.second.loose; })); }
    void home_with_everything(const char* when) {
        for (int i = 0; i < count(); i++) {
            const Range& r = at(i);
            CHECK_MSG(!r.stood.on, "%s: the course of machine %d still stands", when, i);
            CHECK_MSG(distance(r.feet_at, Range::kUp.p) < 5, "%s: player %d is not in the lobby", when, i);
            CHECK_MSG(on_him(r) == before[size_t(i)], "%s: player %d has not what he had before", when, i);
            CHECK_MSG(!r.kept && !r.open_carry, "%s: something of player %d is still written down", when, i);
            CHECK_MSG(i == 0 || !r.in_the_menu, "%s: the pause menu of player %d still speaks of a course", when, i);
            for (const auto& [id, t] : r.things) CHECK_MSG(t.carried || t.taken, "%s: %s of player %d lies about", when, t.name.c_str(), i);
        }
    }
    void ends(const char* when = "after a course") {
        the_same(when);
        at(0).put_card_away();
        run(2);
        nothing_wrong(when);
        at(0).open_carry.reset();  // the game leaves its own
        home_with_everything(when);
    }
};

}  // namespace

// ---- beginning

TEST(Course_TheOthersGetItWithGunsAndAPlace) {
    Practical p(4);
    p.at(0).choose(kHouse, 1);
    CHECK(p.until([&] { return p.stands(1) && p.stands(2) && p.stands(3) && !p.at(1).dark; }, 1.2));
    p.the_same("in the start room");
    for (int i = 0; i < 4; i++) {
        Range& r = p.at(i);
        CHECK_EQ(r.course_results.size(), size_t(0));
        CHECK((on_him(r) == std::multiset<std::string>{"kit gun", "kit magazine"}));
        CHECK(r.stood.barrier && !r.stood.running);
        for (int k = 0; k < i; k++) CHECK(p.from(i, k) > 1.3f);
        CHECK(distance(r.feet_at, p.at(0).feet_at) < 1.7f);
        if (i) CHECK_EQ(with(r.said, "house: Shoot along, every hit counts."), 1);
        if (i) CHECK_EQ(r.set_ups, 1);
        if (i) CHECK(r.in_the_menu);  // "Restart Challenge", "Return To Menu"
    }
    CHECK(!p.at(1).stood.judged);  // no clock and no judge of his own
}

TEST(Course_WhatIsLaidOutLiesThereForEverybody) {
    for (const int count : {1, 2, 4}) {
        Practical p(count);
        p.choose(kTable);
        CHECK_EQ(p.lies(), 3 * count);             // the host's machine makes all of it
        for (int i = 1; i < count; i++) CHECK_EQ(p.lies(i), 0);
        p.at(0).choose_again();
        p.run(1.5);
        CHECK_EQ(p.lies(), 3 * count);
    }
    // One more set for who comes in the middle; and none twice.
    Practical p(3);
    p[2].leave();
    p.run(0.5);
    p.begins(kTable);
    CHECK_EQ(p.lies(), 6);
    p[2].join();
    REQUIRE(p.everybody_plays());
    p.run(2);
    CHECK_EQ(p.lies(), 9);
}

TEST(Course_WhoComesBackFindsAGunAgain) {
    // In some courses the only guns are those on the tables. He has taken his, and his connection goes.
    Practical p;
    p.begins(kTable);
    CHECK_EQ(p.lies(), 9);
    int taken = 0;
    for (auto it = p.at(0).things.begin(); it != p.at(0).things.end() && taken < 3;) it = it->second.loose ? taken++, p.at(0).things.erase(it) : std::next(it);
    p[1].leave();
    p.run(2);
    CHECK_EQ(p.lies(), 6);
    p[1].join();
    REQUIRE(p.everybody_plays());
    p.run(3);
    CHECK(p.stands(1));
    CHECK_EQ(p.lies(), 9);
}

TEST(Course_OnlyTheHostStartsIt) {
    Practical p;
    p.at(1).choose(kHouse, 1);
    p.run(1);
    CHECK(!p.stands(1) && !p.stands(0));
    CHECK_EQ(with(p.at(1).said, "The host starts the challenges."), 1);
    p.choose(kHouse);
    p.at(1).start_course();  // both hands on the panel
    p.run(1);
    CHECK(p.at(0).stood.barrier && p.at(1).stood.barrier && !p.at(0).stood.running);
    p.at(0).start_course();
    p.run(0.3);
    CHECK(!p.at(1).stood.barrier && !p.at(2).stood.barrier);
    p.the_same("while it runs");
}

TEST(Course_TheBarrierGoesForAll) {
    Practical p(4);
    p.choose(kHouse);
    p.at(0).start_course();
    CHECK(p.until([&] { return !p.at(1).stood.barrier && !p.at(2).stood.barrier && !p.at(3).stood.barrier; }, 0.2));
}

TEST(Course_WithHisOwnGuns) {
    Practical p;
    p.choose(kHouse, 0);
    p.the_same("with own guns");
    for (int i = 0; i < 3; i++) CHECK_MSG(on_him(p.at(i)) == p.before[size_t(i)], "player %d has not his own things", i);
    p.at(0).start_course();
    p.run(0.3);
    // Once more: his own again, once.
    p.at(0).choose_again();
    p.run(1.5);
    for (int i = 0; i < 3; i++) CHECK_MSG(on_him(p.at(i)) == p.before[size_t(i)], "player %d has not his own things after a retry", i);
    p.at(0).start_course();
    p.run(0.2);
    p.press_end();
    p.ends();
}

TEST(Course_WithoutAGunHeGetsTheKit) {
    Practical p(3, false);
    p.at(2).add_thing({.carried = true, .name = "own gun"});
    p.before[2] = on_him(p.at(2));
    p.at(0).add_thing({.carried = true, .name = "own gun"});
    p.before[0] = on_him(p.at(0));
    p.choose(kHouse, 0);
    CHECK(on_him(p.at(1)).contains("kit gun"));
    CHECK(on_him(p.at(2)) == p.before[2]);
    // The gun of the kit is none of his own when it begins anew.
    p.at(0).choose_again();
    p.run(1.5);
    CHECK((on_him(p.at(1)) == std::multiset<std::string>{"kit gun", "kit magazine"}));
    p.at(0).start_course();
    p.run(0.2);
    p.at(0).press_end();
    p.ends();
}

// ---- shooting

TEST(Course_ManyShootersCountLikeOne) {
    // The same shots at the same times: fired by one alone, or by four.
    struct Shot {
        double at;
        int mark, letter;
        bool outside;
    };
    const Shot shots[] = {{0.3, 0, 1, false}, {0.6, 0, 2, false}, {0.9, 1, 1, false}, {1.2, 0, 1, false}, {1.5, 6, 1, false}, {1.8, 7, 1, false}, {2.1, 2, 2, false},
                          {2.4, 2, 1, false}, {2.7, 3, 1, false}, {3.0, 3, 1, false}, {3.3, 1, 2, false}, {3.6, 5, 1, false}, {4.0, -1, 1, true}};
    const auto played = [&](int shooters) {
        Practical p(4);
        p.choose(kHouse);
        p.at(0).start_course();
        const double from = p.net.now;
        int n = 0;
        for (const Shot& s : shots) {
            while (p.net.now - from < s.at) p.frame();
            p.at(n++ % shooters).fire(s.mark, s.letter, s.outside);
        }
        p.run(1);
        p.the_same("after the last shot");
        p.press_end();
        REQUIRE(p.at(0).course_results.size() == 1);
        CHECK_EQ(p.at(0).stood.shots, int(std::size(shots)));
        return p.at(0).course_results[0];
    };
    const Course one = played(1);
    CHECK(one.points > 0);
    for (const int shooters : {2, 4}) {
        const Course many = played(shooters);
        CHECK_EQ(many.points, one.points);
        CHECK_MSG(std::fabs(many.elapsed - one.elapsed) < 0.02f, "%.3f seconds with %d shooters, %.3f with one", double(many.elapsed), shooters, double(one.elapsed));
        CHECK_EQ(int(many.medal), int(one.medal));
    }
}

TEST(Course_OnlyGuestsShoot) {
    Practical p;
    for (const bool again : {false, true}) {
        if (again) p.at(0).choose_again(), p.run(1.5);
        else p.choose(kHouse);
        p.at(0).start_course();
        p.run(2);
        p.at(1).fire(0, 1);
        p.at(2).fire(0, 1);
        const float when = p.at(0).stood.clock;
        p.run(1);
        CHECK_EQ(p.at(0).stood.shots, 2);
        CHECK_MSG(std::fabs(p.at(0).stood.last_shot - when) < 0.02f, "the last shot was at %.2f, the host has it at %.2f", double(when), double(p.at(0).stood.last_shot));
        p.run(again ? 0 : 5);  // the first attempt takes longer, and its time must not stand in the second
        if (!again) p.at(1).fire(-1), p.run(0.5);
    }
    p.press_end();
    CHECK(p.at(0).course_results.back().elapsed < 2.5f);
    p.ends();
}

TEST(Course_NobodyShoots) {
    Practical p;
    p.begins();
    p.run(3);
    p.press_end();
    REQUIRE(p.at(0).course_results.size() == 1);
    const Course& result = p.at(0).course_results.back();
    CHECK(std::isfinite(result.elapsed) && result.elapsed > 2);
    p.the_same("nobody has shot");
    CHECK_EQ(with(p.at(1).said, "hit factor 0.00."), 1);
}

TEST(Course_OutsideCostsWhoeverShoots) {
    Practical p;
    p.begins();
    p.at(1).fire(-1, 1, true);
    p.at(2).fire(-1, 1, true);
    p.at(2).fire(-1, 1, false);
    p.at(0).fire(-1, 1, true);
    p.run(0.5);
    CHECK_EQ(p.at(0).stood.shots, 4);
    CHECK_EQ(p.at(0).stood.outside, 3);
}

TEST(Course_ShotsInTheLobbyAreFree) {
    Practical p;
    p.begins();
    p.at(1).feet_at = Range::kUp.p;  // where his tube is, after a death
    p.run(0.5);
    CHECK(!p.at(1).stood.running);
    p.at(1).fire(-1, 1, true);
    p.run(0.5);
    CHECK_EQ(p.at(0).stood.shots, 0);
    CHECK_EQ(p.at(0).stood.outside, 0);
    CHECK(p.at(0).stood.running);
}

TEST(Course_ForbiddenCountsEveryHit) {
    Practical p;
    p.begins();
    p.at(1).fire(4);
    p.at(1).fire(4);
    p.at(2).fire(4);
    p.at(0).fire(4);
    p.at(2).fire(5);
    p.the_same("after hits on what must not be hit");
    CHECK_EQ(p.at(0).stood.marks[4].struck, 4);
    CHECK_EQ(p.at(0).stood.marks[5].struck, 1);
}

TEST(Course_ZonesOfAllCount) {
    Practical p;
    p.begins();
    p.at(1).fire(0, 3);
    p.at(2).fire(0, 2);
    p.the_same("after two hits at once");
    CHECK((p.at(0).stood.marks[0].best == std::vector<int>{2, 3}));
    p.at(2).fire(0, 1);
    p.the_same("after a better one");
    CHECK((p.at(0).stood.marks[0].best == std::vector<int>{1, 2}));
}

TEST(Course_SteelFallsOnce) {
    Practical p(4);
    p.begins(kWheel);
    for (int i = 0; i < 4; i++) p.at(i).fire(5);
    p.the_same("four at the same steel");
    CHECK(p.at(0).stood.marks[5].down);
    CHECK_EQ(p.at(0).stood.marks[5].falls, 1);
    CHECK_EQ(p.at(0).stood.shots, 4);
}

TEST(Course_SteelThatStandsWasHitAllTheSame) {
    // The card says how many shots have missed: those that nothing has counted.
    Practical p;
    p.begins(kWheel);
    p.at(1).graze(4);
    p.at(2).graze(5);
    p.at(1).graze(4);
    p.at(0).graze(4);
    p.run(0.3);
    p.at(1).fire(4);
    p.at(2).fire(7);  // a plate
    p.the_same("steel was hit too low");
    CHECK_EQ(p.at(0).stood.shots, 6);
    CHECK_EQ(p.at(0).struck(), 6);
    // Told once, also to somebody who sees it fall.
    p.at(0).fire(6);
    p.the_same("the host has hit one more");
    CHECK_EQ(p.at(0).struck(), 7);
}

TEST(Course_SteelThatSwingsStaysDown) {
    Practical p;
    p.begins(kWheel);
    p.at(1).fire(4);
    REQUIRE(p.until([&] { return p.at(0).stood.marks[4].down; }, 0.3));
    // It swings already when the next one hits it, who has not seen it fall.
    p.at(0).stood.marks[4].swings = true;
    p.at(2).fire(4);
    p.run(0.3);
    CHECK_EQ(p.at(0).stood.marks[4].falls, 1);
    p.at(0).stood.marks[4].swings = false;
    p.the_same("one is down");
    const int shows = p.at(1).shows + p.at(2).shows;
    for (int i = 0; i < 20; i++) {
        p.at(i % 3).stood.marks[4].swings = i % 2 == 0;
        p.run(0.1);
    }
    for (auto& m : p.machines) m->range.stood.marks[4].swings = false;
    p.the_same("it has swung");
    CHECK_EQ(p.at(1).shows + p.at(2).shows, shows);
}

TEST(Course_AHitThatDoesNotCountIsTakenBack) {
    Practical p;
    p.choose(kHouse);
    p.at(1).fire(0);  // over the barrier, before the start
    p.at(1).fire(7);
    p.the_same("before the start");
    CHECK(p.at(1).stood.marks[0].best.empty() && !p.at(1).stood.marks[7].down);
}

// ---- posts

TEST(Course_PostsOfAnyHand) {
    Practical p;
    p.begins();
    const auto all = [&](int post, bool open) { return p.until([&] { return p.at(0).stood.open[post] == open && p.at(1).stood.open[post] == open && p.at(2).stood.open[post] == open; }, 0.3); };
    p.at(1).hand(0, true);
    CHECK(all(0, true));
    CHECK(!p.at(0).stood.open[1]);
    p.at(0).hand(0, true);
    p.run(0.3);
    p.at(1).hand(0, false);  // the game shuts it for him, but the host's hand is there
    CHECK(all(0, true));
    p.run(0.3);
    CHECK(p.at(1).stood.open[0]);
    p.at(0).hand(0, false);
    CHECK(all(0, false));
    // A hand that is forced open is no longer there, although the game forgets to shut.
    p.at(2).hand(1, true);
    CHECK(all(1, true));
    p.at(2).hand_forced_open(1);
    CHECK(all(1, false));
    // And it is shut when it begins anew.
    p.at(1).hand(1, true);
    CHECK(all(1, true));
    p.at(1).hand_forced_open(1);
    p.at(0).choose_again();
    p.run(1.5);
    CHECK(all(1, false));
    p.nothing_wrong("posts");
}

TEST(Course_ThePostOfALeaver) {
    Practical p;
    p.begins();
    p.at(1).hand(0, true);
    p.at(2).hand(1, true);
    CHECK(p.until([&] { return p.at(0).stood.open[0] && p.at(0).stood.open[1]; }, 0.3));
    p[1].leave();
    CHECK(p.until([&] { return !p.at(0).stood.open[0] && !p.at(2).stood.open[0]; }, 1));
    p.run(2);
    p[1].join();
    REQUIRE(p.everybody_plays());
    p.run(2);
    CHECK(p.stands(1));
    CHECK(!p.at(0).stood.open[0] && !p.at(2).stood.open[0]);  // his hand is not there any more
    p[2].frozen = true;  // his headset is off
    p.net.outage(2, 8);
    CHECK(p.until([&] { return !p.at(0).stood.open[1]; }, 7));
    p[2].frozen = false;
    p.run(3);
}

TEST(Course_ADeadHandHoldsNothing) {
    // The game leaves it shut until he is back on his feet.
    for (const int who : {1, 0}) {
        Practical p;
        p.begins();
        p.at(who).hand(0, true);
        CHECK(p.until([&] { return p.at(0).stood.open[0] && p.at(2).stood.open[0]; }, 0.3));
        p.at(who).state = Body::Dead;
        CHECK_MSG(p.until([&] { return !p.at(0).stood.open[0] && !p.at(1).stood.open[0] && !p.at(2).stood.open[0]; }, 0.3), "player %d is dead, and his hand holds the shutter open", who);
        // Somebody else's holds it; and when the dead hand goes at last, the game shuts it for him.
        p.at(2).hand(0, true);
        p.run(0.3);
        p.at(who).hand(0, false);
        p.run(0.3);
        CHECK(p.at(0).stood.open[0] && p.at(1).stood.open[0] && p.at(2).stood.open[0]);
        p.nothing_wrong("a dead hand");
    }
}

// ---- when a shot was fired

TEST(Course_TheTimeOfAShotOverALongLine) {
    // The clock of the game loses a little with every long frame. What counts is what it has shown when somebody has fired.
    for (const double latency : {0.03, 0.12, 0.2}) {
        Practical p(2, true, {.latency = latency, .jitter = 0});
        p.begins();
        p.run(3);
        p.at(0).stood.clock -= 0.28f;
        p.run(1);
        for (int i = 0; i < 3; i++) {
            p.at(1).fire(0, 1);
            const float when = p.at(0).stood.clock;
            p.run(0.7);
            CHECK_MSG(std::fabs(p.at(0).stood.last_shot - when) < 0.02f, "%.2f s away: fired at %.3f, the host has it at %.3f", latency, double(when), double(p.at(0).stood.last_shot));
            p.at(0).speed = 0.96f;  // it goes on losing
        }
        p.nothing_wrong("a long line");
    }
}

TEST(Course_TheHostsHeadsetWasOff) {
    // His clock stands still meanwhile, and the others go on shooting. That takes them as long as it does when he looks on.
    Practical p;
    p.begins();
    p.run(1);
    p.at(1).fire(1);
    p.run(0.5);
    p[0].frozen = true;
    const float stood = p.at(0).stood.clock;
    const double from = p.net.now;
    const auto since = [&] { return stood + float(p.net.now - from); };
    p.run(3);
    p.at(1).fire(0, 1);
    p.run(5);
    p.at(2).fire(6);
    const float last = since();
    p.run(4);
    p[0].frozen = false;
    p.run(1);
    CHECK_EQ(p.at(0).stood.shots, 3);
    CHECK_MSG(std::fabs(p.at(0).stood.last_shot - last) < 0.05f, "the last one after %.2f s, the host has it at %.2f", double(last), double(p.at(0).stood.last_shot));
    // It goes on from there, and not from when he has put it on again: nobody has shot any more.
    CHECK_MSG(std::fabs(p.at(0).stood.clock - last - 1) < 0.1f, "the clock is at %.2f a second later", double(p.at(0).stood.clock));
    p.at(1).fire(2, 1);
    const float then = p.at(0).stood.clock;
    p.run(0.5);
    CHECK(std::fabs(p.at(0).stood.last_shot - then) < 0.05f);
    p.the_same("he has put it on again");
    // The button too, pressed while nobody was there.
    p[0].frozen = true;
    p.run(2);
    p.at(2).fire(3, 1);
    p.at(2).press_end();
    p.run(2);
    p[0].frozen = false;
    p.run(1);
    REQUIRE(p.at(0).course_results.size() == 1);
    CHECK_EQ(p.at(0).stood.shots, 5);
    CHECK(p.at(0).course_results[0].elapsed > last + 2);
    p.ends("his headset was off");
}

TEST(Course_NobodyShotWhileTheHeadsetWasOff) {
    // Then it goes on where it stood, as alone.
    Practical p;
    p.begins();
    p.run(1);
    p[0].frozen = true;
    const float stood = p.at(0).stood.clock;
    p.run(8);
    p[0].frozen = false;
    p.run(1);
    CHECK_MSG(std::fabs(p.at(0).stood.clock - stood - 1) < 0.05f, "it stood at %.2f and is at %.2f a second later", double(stood), double(p.at(0).stood.clock));
    p.at(1).fire(0);
    p.run(0.3);
    CHECK(p.at(0).stood.last_shot < stood + 1.2f);
}

TEST(Course_ByChanceTheSameAsOne) {
    // Whoever has fired what, over whatever line: it is worth what one alone would have got for it.
    for (u64 seed = 1; seed <= 60; seed++) {
        Practical p(3, true, {.latency = 0.02 + 0.01 * double(seed % 12), .jitter = 0.01, .loss = seed % 3 ? 0.0 : 0.05}, seed);
        net::Random dice(seed);
        const char* const names[] = {kHouse, kTable, kWheel};
        p.begins(names[seed % 3]);
        const size_t marks = p.at(0).stood.marks.size();
        std::vector<std::vector<int>> letters(marks);
        std::vector<int> struck(marks);
        int shots = 0, outside = 0;
        float last = 0;
        for (int i = 0; i < 60; i++) {
            const int mark = int(dice.below(u32(marks + 3))) - 3, letter = 1 + int(dice.below(3));
            const bool out = dice.below(6) == 0;
            p.at(int(dice.below(3))).fire(std::max(mark, -1), letter, out);
            shots++, outside += out, last = p.at(0).stood.clock;
            if (mark >= 0) letters[size_t(mark)].push_back(letter), struck[size_t(mark)]++;
            for (int f = int(dice.below(12)); f > 0; f--) p.frame();
        }
        p.run(1.5);
        CHECK_EQ(p.at(0).stood.shots, shots);
        CHECK_EQ(p.at(0).stood.outside, outside);
        CHECK_MSG(std::fabs(p.at(0).stood.last_shot - last) < 0.02f, "seed %d: the last shot at %.3f, the host has it at %.3f", int(seed), double(last), double(p.at(0).stood.last_shot));
        int on_steel = 0;
        for (size_t n = 0; n < marks; n++) {
            const Range::Mark& m = p.at(0).stood.marks[n];
            std::vector<int> best = letters[n];
            std::sort(best.begin(), best.end());
            if (best.size() > 2) best.resize(2);
            CHECK_MSG(m.cls == Class::Scored ? m.best == best : m.cls == Class::Forbidden ? m.struck == struck[n] : m.down == (struck[n] > 0), "seed %d: target %d", int(seed), int(n));
            if (m.cls == Class::Falls) on_steel += struck[n];
        }
        CHECK_EQ(p.at(0).struck(), on_steel);
        if (testing::failures()) return;
    }
}

// ---- ends

TEST(Course_WhatIsOnItsWayWhenTheButtonIsPressed) {
    // It lies at the guest's already.
    for (const int who : {0, 2}) {
        Practical p(3, true, {.latency = 0.06, .jitter = 0.01});
        p.begins();
        p.run(1);
        p.at(1).fire(6);
        p.at(1).fire(0, 1);
        p.run(0.03);
        p.at(who).press_end();
        p.run(0.03);
        CHECK(p.at(0).course_results.empty());
        p.at(1).fire(7);  // and he does not know of it yet
        p.run(1);
        REQUIRE(p.at(0).course_results.size() == 1);
        CHECK_EQ(p.at(0).stood.shots, 3);
        for (const int mark : {6, 7}) CHECK_MSG(p.at(0).stood.marks[size_t(mark)].down && p.at(1).stood.marks[size_t(mark)].down, "player %d has pressed it: steel %d stands", who, mark);
        CHECK_EQ(p.at(1).stood.marks[6].falls, 1);
        p.at(1).fire(1, 1);  // that is over
        p.run(1);
        CHECK_EQ(p.at(0).stood.shots, 3);
        CHECK(p.at(0).stood.marks[1].best.empty());
        p.ends("somebody has hit something just then");
    }
}

TEST(Course_TheHostEndsItAndStopsAtOnce) {
    // The result does not wait for others who are not there any more, and is not lost when the host leaves or switches this off.
    for (const int way : {0, 1, 2}) {
        Practical p;
        p.begins();
        p.at(1).fire(0);
        p.run(0.3);
        if (way == 0) p[1].leave(), p[2].leave(), p.run(1);
        p.at(0).press_end();
        CHECK_EQ(p.at(0).course_results.size(), size_t(way == 0));
        if (way == 1) p[0].leave();
        if (way == 2) p[0].switch_off();
        CHECK_MSG(p.at(0).course_results.size() == 1, "way %d: no result", way);
        CHECK_EQ(p.at(0).course_results[0].points, p.at(0).points());
    }
}

TEST(Course_AnybodyEndsIt) {
    Practical p;
    p.begins();
    p.at(0).fire(0, 1);
    p.run(0.4);
    p.at(1).fire(1, 1);
    p.at(2).fire(6);
    p.run(0.3);
    p.at(1).fire(2, 1);
    p.at(1).press_end();  // in the same frame as his last shot
    REQUIRE(p.until([&] { return !p.at(0).course_results.empty(); }, 0.6));
    CHECK_EQ(p.at(0).course_results.size(), size_t(1));
    CHECK(!p.at(0).stood.marks[2].best.empty());
    CHECK_EQ(p.at(0).stood.shots, 4);
    p.the_same("the guest has pressed the button");
    char points[32];
    std::snprintf(points, sizeof points, ": %d points in ", int(p.at(0).course_results[0].points));
    for (int i = 1; i < 3; i++) {
        CHECK_EQ(with(p.at(i).said, points), 1);
        CHECK_EQ(with(p.at(i).said, "hit factor"), 1);
        CHECK_EQ(p.at(i).judged_here, 1);  // the points above every target
        CHECK(p.stands(i));                // until the host has put his card away
    }
    p.ends();
}

TEST(Course_TwoEndIt) {
    Practical p;
    p.begins();
    p.at(0).fire(0);
    p.at(1).press_end();
    p.at(2).press_end();
    p.run(1);
    CHECK_EQ(p.at(0).course_results.size(), size_t(1));
    p.the_same("two have pressed");
    p.at(1).press_end();
    p.run(0.5);
    CHECK_EQ(p.at(0).course_results.size(), size_t(1));
    CHECK_EQ(with(p.at(1).said, "hit factor"), 1);
    p.ends();
}

TEST(Course_TheHostDies) {
    Practical p;
    p.begins();
    p.at(0).fail_course();
    p.the_same("the host is dead");
    CHECK_EQ(with(p.at(1).said, "house: Failed."), 1);
    CHECK_EQ(p.at(1).judged_here, 0);
    p.ends();
}

TEST(Course_TheGameCallsItOff) {
    Practical p;
    p.begins();
    p.at(0).stood.judged = false;
    p.run(2);
    CHECK(!p.stands(1) && !p.stands(2));
    CHECK_EQ(with(p.at(1).said, "Failed") + with(p.at(1).said, "hit factor"), 0);
    CHECK_EQ(with(p.at(1).said, "house: Called off."), 1);
    CHECK(on_him(p.at(1)) == p.before[1]);
    CHECK(p.stands(0));  // his own game stays as it is
    p.nothing_wrong("called off");
}

TEST(Course_TheHostGoesUpBeforeTheStart) {
    Practical p;
    p.choose(kHouse);
    p.at(0).feet_at = Range::kUp.p;
    p.run(3);
    CHECK(p.stands(1));  // he may only have been brought there for a moment
    p.run(5);
    CHECK(!p.stands(1) && !p.stands(2));
    CHECK(on_him(p.at(2)) == p.before[2]);
    CHECK_EQ(with(p.at(1).said, "house: Called off."), 1);
    // While it runs he may: the others go on, and can end it.
    p.at(0).choose(kHouse, 1);
    p.run(1.5);
    p.at(0).start_course();
    p.at(0).feet_at = Range::kUp.p;
    p.run(10);
    CHECK(p.stands(1) && p.at(1).stood.running);
    p.at(1).press_end();
    p.run(0.5);
    CHECK_EQ(p.at(0).course_results.size(), size_t(1));
    CHECK_EQ(with(p.at(1).said, "Called off."), 1);
    p.nothing_wrong("the host was up");
}

// ---- again

TEST(Course_RetryWhileItRuns_TheBarrierIsUp) {
    Practical p;
    p.begins();
    p.at(1).fire(6);
    p.at(2).feet_at = p.at(2).feet_at + Vec3{0, 0, 20};
    p.run(0.5);
    p.at(0).choose_again();  // the judge still goes on with the attempt before
    p.run(1.5);
    p.the_same("begun anew");
    for (int i = 0; i < 3; i++) {
        CHECK(p.at(i).stood.barrier && !p.at(i).stood.running && !p.at(i).stood.marks[6].down);
        CHECK(p.from(i, 0) < 2);
        if (i) CHECK_EQ(p.at(i).set_ups, 2);  // twice in one frame at the host, once for the others
        CHECK((on_him(p.at(i)) == std::multiset<std::string>{"kit gun", "kit magazine"}));
    }
    p.run(3);
    CHECK(p.at(1).stood.barrier);
    p.at(0).start_course();
    p.run(0.5);
    CHECK(!p.at(1).stood.barrier);
    p.press_end();
    p.ends("after a retry");
}

TEST(Course_AnActOfTheLastOneDoesNothing) {
    Practical p(3, true, {.latency = 0.12, .jitter = 0});
    p.begins();
    p.run(0.5);
    p.at(1).fire(6);
    p.at(1).fire(4);
    p.at(1).press_end();
    p.frame();
    p.at(0).choose_again();
    p.at(0).start_course();  // so fast that it runs again when they arrive
    p.run(1);
    CHECK_EQ(p.at(0).stood.shots, 0);
    CHECK_EQ(p.at(0).stood.marks[4].struck, 0);
    CHECK(!p.at(0).stood.marks[6].down);
    CHECK(p.at(0).course_results.empty());
    p.the_same("late acts");
}

TEST(Course_AnotherOneRightAfter) {
    Practical p;
    p.begins(kHouse);
    p.at(0).fire(0);
    p.press_end();
    p.at(0).choose(kWheel, 1);  // "Retry" is not the only way: the card goes when the next one begins
    p.run(2);
    p.the_same("the next one");
    for (int i = 1; i < 3; i++) {
        CHECK_EQ(with(p.at(i).said, "house: "), 2);  // its beginning and its result
        CHECK_EQ(with(p.at(i).said, "wheel: "), 1);
        CHECK(p.from(i, 0) < 2);
    }
    p.at(0).start_course();
    p.run(0.2);
    p.press_end();
    p.ends("after two courses");  // what each had before the first one
}

// ---- who comes late, dies, goes up

TEST(Course_HeComesInTheMiddle) {
    Practical p;
    p[2].leave();
    p.begins(kWheel);
    p.at(0).fire(0, 2);
    p.at(1).fire(5);
    p.at(1).fire(7);  // a plate
    p.run(2);
    p.at(2).state = Body::Busy;  // in his tube
    p[2].join();
    REQUIRE(p.everybody_plays());
    p.run(1);
    CHECK(!p.stands(2));
    p.at(2).state = Body::Free;
    CHECK(p.until([&] { return p.stands(2) && !p.at(2).dark; }, 1.5));
    p.the_same("he has come");
    CHECK(!p.at(2).stood.barrier && p.at(2).stood.running);
    CHECK(p.from(2, 0) < 2);
    CHECK(on_him(p.at(2)).contains("kit gun"));
    p.at(2).fire(0, 1);
    p.run(0.5);
    CHECK((p.at(0).stood.marks[0].best == std::vector<int>{1, 2}));
}

TEST(Course_HeComesToTheResult) {
    Practical p;
    p[2].leave();
    p.begins();
    p.press_end();
    p[2].join();
    REQUIRE(p.everybody_plays());
    p.run(2);
    CHECK(!p.stands(2));
    CHECK_EQ(with(p.at(2).said, "house"), 0);
    // The next one is his too.
    p.at(0).choose_again();
    p.run(2);
    CHECK(p.stands(2));
    p.the_same("the next attempt");
}

TEST(Course_ItWasSetUpBeforeTheSession) {
    for (const int stage : {0, 1, 2}) {
        Party p(2);
        p[0].alone_in(Scene::Practical);
        p.at(0).choose(kHouse, 1);
        p.run(0.5);
        if (stage) p.at(0).start_course(), p.run(1), p.at(0).fire(6), p.run(1);
        if (stage == 2) p.at(0).press_end();
        const float last = p.at(0).stood.last_shot;
        p[0].open_session();
        p[1].join();
        p[0].go_to(Scene::Practical, true);
        REQUIRE(p.everybody_plays());
        p.run(2);
        CHECK_EQ(p.at(1).stood.on, stage < 2);
        CHECK_EQ(p.at(0).stood.last_shot, last);  // nothing of the attempt is lost
        if (stage != 1) continue;
        CHECK(p.at(1).stood.marks[6].down && !p.at(1).stood.barrier);
        p.at(1).fire(0);
        p.run(0.5);
        CHECK_EQ(p.at(0).stood.shots, 2);
        for (const std::string& line : p.at(1).problems) CHECK_MSG(false, "%s", line.c_str());
    }
}

TEST(Course_HeDies) {
    Practical p;
    p.begins();
    p.at(1).feet_at = p.at(1).feet_at + Vec3{0, 0, 15};
    p.run(0.2);
    p.at(1).state = Body::Dead;
    p.run(3);
    p.at(1).feet_at = Range::kUp.p;  // his tube
    p.at(1).state = Body::Busy;
    p.run(2);
    CHECK(!p.at(1).stood.running);
    p.at(1).state = Body::Free;
    p.run(1);
    CHECK(p.from(1, 0) < 2);
    CHECK_EQ(p.at(1).set_ups, 1);  // with what he wears
    CHECK(p.at(1).stood.running);
    p.the_same("he is back");
    p.press_end();
    p.ends();
}

TEST(Course_HeHasGoneUp) {
    // "Return To Menu": what he had before is on him at once, as alone.
    for (const int mode : {1, 0}) {
        Practical p;
        p.begins(kHouse, mode);
        p.at(1).hand(0, true);
        p.run(0.3);
        CHECK(p.at(0).stood.open[0]);
        p.at(1).add_thing({.carried = true, .in_hand = true, .name = "a gun of the course"});
        p.at(1).return_to_menu();
        const auto has_his_own = [&](const char* when) {
            CHECK_MSG(on_him(p.at(1)) == p.before[1], "mode %d, %s: he does not have what is his", mode, when);
            CHECK_MSG(distance(p.at(1).feet_at, Range::kUp.p) < 1 && !p.at(1).dark && !p.at(1).in_the_menu, "mode %d, %s: somebody has moved him", mode, when);
        };
        has_his_own("in the same moment");
        const ThingId his = p.at(1).things.rbegin()->first;  // and it is not made anew later on
        p.run(5);
        has_his_own("later");
        CHECK(!p.stands(1) && p.stands(0) && p.stands(2) && !p.at(0).stood.open[0]);
        // He dies up there: nobody brings him down against his will. And what he shoots there is no shot of the course.
        p.at(1).state = Body::Dead;
        p.run(1);
        p.at(1).state = Body::Free;
        p.at(1).fire();
        p.run(2);
        has_his_own("after a death");
        CHECK_EQ(p.at(0).stood.shots, 0);
        p.at(2).fire(0, 1);
        p.press_end(2);
        CHECK_EQ(with(p.at(1).said, "hit factor"), 1);  // he reads how it has ended
        p.at(0).put_card_away();
        p.run(2);
        has_his_own("when it is over for all");
        CHECK(p.at(1).things.contains(his));
        // The next one is his too, and gives him back the same.
        p.choose(kHouse, 1);
        CHECK(p.stands(1) && p.from(1, 0) < 2 && on_him(p.at(1)).contains("kit gun"));
        p.at(0).start_course();
        p.run(0.2);
        p.press_end();
        p.ends("he was up");
    }
    // At any moment of the way in, before the start, and when the next one begins just then.
    for (int frames = 0; frames < 60; frames += 2)
        for (const bool next : {false, true}) {
            Practical p(2);
            if (next) p.begins();
            next ? p.at(0).choose_again() : p.at(0).choose(kHouse, 1);
            for (int i = 0; i < frames; i++) p.frame();
            p.at(1).return_to_menu();
            p.run(3);
            for (const std::string& s : p.at(1).problems) CHECK_MSG(false, "%d frames: %s", frames, s.c_str());
            CHECK_MSG(!p.at(1).dark, "%d frames: he is in the dark", frames);
            if (!p.stands(1)) CHECK_MSG(on_him(p.at(1)) == p.before[1] && !p.at(1).kept, "%d frames: he does not have what is his", frames);
            p.at(0).start_course();
            p.run(0.3);
            p.press_end();
            p.at(0).put_card_away();
            p.run(2);
            CHECK_MSG(on_him(p.at(1)) == p.before[1], "%d frames: he does not have what is his at the end", frames);
            if (testing::failures()) return;
        }
}

// ---- his things

TEST(Course_HisThingsAreBackOnce) {
    // Every way out, at every moment of the way in.
    enum Way { kEnds, kLeaves, kHostLeaves, kSwitchedOff, kHostSwitchedOff, kWays };
    for (int way = 0; way < kWays; way++)
        for (const int mode : {0, 1})
            for (int frames = 0; frames < 60; frames += 3) {
                Practical p(3);
                p.at(0).choose(kHouse, mode);
                for (int i = 0; i < frames; i++) p.frame();
                Range& r = p.at(1);
                switch (way) {
                    case kEnds:
                        p.at(0).start_course();
                        p.frame();
                        p.press_end();
                        p.at(0).put_card_away();
                        break;
                    case kLeaves: p[1].leave(); break;
                    case kHostLeaves:
                        p[0].leave();
                        p.run(1);
                        p[1].leave();  // the session finds out
                        break;
                    case kSwitchedOff: p[1].switch_off(); break;
                    case kHostSwitchedOff: p[0].switch_off(); break;
                }
                p.run(3);
                CHECK_MSG(!r.stood.on && !r.kept && !r.dark, "way %d, mode %d, %d frames: he is not out of it", way, mode, frames);
                CHECK_MSG(on_him(r) == p.before[1], "way %d, mode %d, %d frames: he has not what he had before", way, mode, frames);
                CHECK_MSG(distance(r.feet_at, Range::kUp.p) < 5, "way %d, mode %d, %d frames: he is not in the lobby", way, mode, frames);
                for (const std::string& s : r.problems) CHECK_MSG(false, "way %d, mode %d, %d frames: %s", way, mode, frames, s.c_str());
                if (testing::failures()) return;
            }
}

TEST(Course_WhatHeHoldsHasToBeHis) {
    Practical p;
    p.at(1).not_his_for = 20;
    p.choose(kHouse);
    CHECK(p.at(1).asks > 20);
    CHECK(p.stands(1));
    // It never will be: his hand opens, and everything goes on.
    Practical q;
    const ThingId contested = q.at(1).add_thing({.carried = true, .taken = true, .in_hand = true, .name = "a friend's"});
    q.at(1).not_his_for = 100000;
    q.at(0).choose(kHouse, 1);
    q.run(3);
    CHECK(q.stands(1));
    CHECK(!q.at(1).things[contested].carried);
    q.nothing_wrong("with a friend's thing in his hand");
}

TEST(Course_TheBayIsClear) {
    Practical p;
    p.begins();
    const Vec3 there = p.at(1).feet_at;
    const ThingId dropped = p.at(1).add_thing({.at = there + Vec3{1, 0, 8}, .name = "magazine"});
    const ThingId upstairs = p.at(1).add_thing({.at = Range::kUp.p, .name = "somebody's gun"});
    const ThingId friends = p.at(1).add_thing({.at = there, .taken = true, .name = "a friend's"});
    const ThingId hosts = p.at(0).add_thing({.at = there, .name = "magazine"});
    p.at(0).choose_again();
    p.run(1.5);
    CHECK(!p.at(1).things.contains(dropped) && !p.at(0).things.contains(hosts));
    CHECK(p.at(1).things.contains(upstairs) && p.at(1).things.contains(friends));
    const ThingId last = p.at(1).add_thing({.at = there, .name = "magazine"});
    p.at(0).start_course();
    p.run(0.2);
    p.press_end();
    p.at(0).put_card_away();
    p.run(2);
    CHECK(!p.at(1).things.contains(last));
    CHECK(p.at(1).things.contains(upstairs) && p.at(1).things.contains(friends));
}

TEST(Course_WhatHeHasInHisHandUpstairsGoesToo) {
    // A gun from the table in the hand of somebody who comes out of his tube, just when it is over: his hand is opened there, far from the hall.
    Practical p;
    p.begins();
    p.at(1).add_thing({.carried = true, .in_hand = true, .name = "laid out 0"});
    p.at(1).feet_at = Range::kUp.p;
    p.run(0.5);
    p.press_end();
    p.ends("a gun of the course was upstairs");
}

TEST(Course_HeTakesAlongWhatIsHis) {
    // A change of the scene in the middle of a course, on a way on which the game takes along what everybody has on him.
    const auto everybody = [](Practical& p) {
        for (auto& m : p.machines) m->with_his_things = true;
    };
    for (const int moment : {0, 1, 2, 3}) {
        // The host goes up and chooses a timed challenge.
        Practical p;
        everybody(p);
        p.at(0).choose(kHouse, 1);
        p.run(0.1 + 0.15 * moment);
        if (moment == 3) p.run(1), p.at(0).start_course(), p.run(1);
        p.at(0).return_to_menu();
        p[0].go_to(Scene::Challenges);
        REQUIRE(p.everybody_plays());
        for (int i = 0; i < 3; i++) CHECK_MSG(on_him(p.at(i)) == p.before[size_t(i)], "moment %d: player %d does not have what is his in the other range", moment, i);
        CHECK(!p.at(1).kept && !p.at(1).dark);
        for (const std::string& s : p.at(1).problems) CHECK_MSG(false, "moment %d: %s", moment, s.c_str());
    }
    // He is dead when he loses the game, and is back in it before he is on his feet. The mod does not go anywhere with a dead one.
    Practical p;
    everybody(p);
    p.begins();
    p.at(1).state = Body::Dead;
    p[1].leave();
    p.run(0.5);
    CHECK(p.stands(1) && p.at(1).kept);
    p.at(1).state = Body::Free;
    p[1].join();
    REQUIRE(p.everybody_plays());
    p.run(2);
    CHECK(p.stands(1) && p.at(1).kept);
    p.press_end();
    p.ends("he was dead and away");
}

// ---- the session, the feature

TEST(Course_ButtonAfterTheSession) {
    Practical p;
    p.begins();
    p[0].leave();
    p[1].leave();
    // For half a second he is alone, and what stands here is still the host's.
    Range& r = p.at(1);
    REQUIRE(r.stood.on);
    p.frame();
    r.press_end();
    CHECK(r.course_results.empty());
    CHECK(p[1].core.who() == Who::Guest);
    p.run(2);
    CHECK(r.course_results.empty() && !r.stood.on);
    CHECK(p[1].core.who() == Who::Alone);
    CHECK(on_him(r) == p.before[1]);
    // From now on the game does what it always does.
    r.choose(kHouse, 1);
    CHECK(r.stood.on);
    p.run(0.5);
    r.start_course();
    r.press_end();
    CHECK_EQ(r.course_results.size(), size_t(1));
}

TEST(Course_HeIsDeadWhenTheSessionEnds) {
    Practical p;
    p.begins();
    p.at(1).state = Body::Dead;
    p[1].leave();
    p.run(3);
    CHECK(p.stands(1));
    p.at(1).state = Body::Free;
    p.run(1);
    CHECK(!p.stands(1));
    CHECK(on_him(p.at(1)) == p.before[1]);
    p.nothing_wrong("he was dead");
}

TEST(Course_AnotherHostCountsFromTheBeginning) {
    // The same guest in the game of somebody else, whose first course has the same number.
    Practical p(2);
    p.begins();
    p.press_end();
    CHECK_EQ(with(p.at(1).said, "hit factor"), 1);
    p[1].leave();
    p[0].leave();
    p.run(1);
    p.machines[0] = std::make_unique<Machine>(p.net, 0);
    p[0].open_session();
    p[1].join();
    p[0].go_to(Scene::Practical);
    REQUIRE(p.everybody_plays());
    p.begins();
    CHECK(p.stands(1));
    p.press_end();
    CHECK_EQ(with(p.at(1).said, "hit factor"), 2);
}

TEST(Course_TheOneOfTheLastHostIsNotTheNextHosts) {
    // He is dead when that one goes, and with the next one before he is on his feet; and there it is the first course too.
    Practical p(2);
    p.begins();
    p.at(1).fire(6);
    p.run(0.5);
    p.at(1).state = Body::Dead;
    p[1].leave();
    p[0].leave();
    p.run(0.5);
    p.machines[0] = std::make_unique<Machine>(p.net, 0);
    p[0].open_session();
    p[0].go_to(Scene::Practical);
    p.run(1);
    p.begins(kWheel);
    p[1].join();
    p.at(1).state = Body::Free;
    REQUIRE(p.everybody_plays());
    p.run(2);
    CHECK(p.stands(1) && p.at(1).stood.plan == p.at(0).stood.plan);
    p.the_same("the next host");
    p.press_end();
    p.at(0).put_card_away();
    p.run(2);
    CHECK(on_him(p.at(1)) == p.before[1]);
}

TEST(Course_HeOpensHisOwnGameRightAfterwards) {
    // His passage home is on the way, or waits until he is on his feet again, and he is no guest any more. What stands here is none of his own.
    for (const bool dead : {false, true})
        for (const double after : {0.0, 0.1, 0.3, 0.6}) {
            Practical p(2);
            p.begins();
            REQUIRE(p.stands(1));
            Range& r = p.at(1);
            if (dead) r.state = Body::Dead;
            p[0].leave();
            p[1].leave();
            p.run(after);
            rep::MemoryNet his(7);
            his.now = p.net.now;
            p[1].open_his_own(his);
            const auto runs = [&](double seconds) {
                for (int i = 0; i < int(72 * seconds); i++) his.now += Party::kFrame, p.net.now += Party::kFrame, p[1].frame(Party::kFrame);
            };
            runs(2);
            CHECK_EQ(r.stood.on, dead);
            r.state = Body::Free;
            runs(2);
            CHECK_MSG(!r.stood.on && !r.dark, "%.1f s later, dead %d: the course of the last host still stands", after, dead);
            CHECK_MSG(on_him(r) == p.before[1] && !r.kept, "%.1f s later, dead %d: he does not have what he had before", after, dead);
            CHECK(r.problems.empty());
            // It is his game.
            CHECK(p[1].core.course().phase == Phase::None);
            r.choose(kHouse, 1);
            runs(1);
            CHECK_EQ(with(r.said, "The host starts the challenges."), 0);
            r.start_course();
            runs(0.5);
            CHECK(r.stood.on && r.stood.running && p[1].core.course().phase == Phase::Running);
            p[1].leave();
        }
}

TEST(Course_TheHostGoesElsewhere) {
    Practical p;
    p.begins();
    p[0].go_to(Scene::Sniper);
    REQUIRE(p.everybody_plays());
    p.run(1);
    p.same_as_the_host("another range");
    CHECK(!p.stands(1) && !p.at(1).kept);
    p[0].go_to(Scene::Practical);
    REQUIRE(p.everybody_plays());
    p.begins();
    p.the_same("and back");
    CHECK(p.stands(1));
}

TEST(Course_WhatTheOldSceneHadIsNotSaidOfTheNextOne) {
    // The next world is open before the picture is black, and till then the course still stands at the host's.
    for (const bool runs : {false, true}) {
        Practical p;
        if (runs) p.begins();
        else p.choose(kHouse);
        CHECK(p.stands(1));
        p.at(1).fire(0);
        p.the_same("before he sets out");
        p[0].sets_out_for(Scene::Challenges);
        bool said = false;
        REQUIRE(p.until([&] {
            for (auto& m : p.machines)
                if (m->registry->world() == p[0].registry->world())  // the others are in the old one for a moment longer
                    m->registry->each(game::kRun, [&](rep::Entity& e) {
                        said |= !e.state(kCourseField).empty();
                        for (int i = 0; i < kMostTargets; i++) said |= !e.state(rep::FieldId(kCourseTargetField + i)).empty();
                    });
            return std::all_of(p.machines.begin(), p.machines.end(), [](const auto& m) { return m->playing(); });
        }));
        CHECK_MSG(!said, "%s: the course of the old scene is told of the next one", runs ? "it runs" : "in the start room");
        p.run(1);
        p.nothing_wrong("in the other range");
        CHECK(!p.at(1).kept && !p.at(1).stood.on);
    }
}

TEST(Course_TheFeatureWasOffForAWhile) {
    Practical p;
    p.begins();
    p.at(1).fire(6);
    p.run(0.5);
    p[0].switch_off();
    p.run(2);
    CHECK(!p.stands(1) && !p.stands(2));
    CHECK_EQ(with(p.at(1).said, "Failed") + with(p.at(1).said, "hit factor"), 0);
    p.at(0).fire(0);
    p[0].switch_on();
    p.run(2);
    p.the_same("he is back in it");
    CHECK(p.stands(1) && p.at(1).stood.marks[6].down);
    CHECK_EQ(p.at(0).stood.shots, 2);
    // And a guest's.
    p[1].switch_off();
    CHECK(!p.stands(1));
    CHECK(on_him(p.at(1)) == p.before[1]);
    p.run(1);
    p[1].switch_on();
    p.run(2);
    CHECK(p.stands(1));
    p.the_same("and so is the guest");
}

TEST(Course_NothingIsLaidOutTwice) {
    // What the course has laid out for everybody still lies there when this feature is on again.
    Practical p;
    p.begins(kTable);
    CHECK_EQ(p.lies(), 9);
    p[0].switch_off();
    p.run(1);
    p[0].switch_on();
    p.run(3);
    CHECK(p.stands(1) && p.stands(2));
    CHECK_EQ(p.lies(), 9);
    // Begun anew meanwhile: then there is nothing but the game's own.
    p[0].switch_off();
    p.at(0).choose_again();
    CHECK_EQ(p.lies(), 3);
    p[0].switch_on();
    p.run(3);
    CHECK_EQ(p.lies(), 9);
}

TEST(Course_OneOfHisOwnWhileTheFeatureWasOff) {
    Practical p;
    p[1].switch_off();
    p.run(0.5);
    p.at(1).choose(kTable, 1);
    p.run(1);
    REQUIRE(p.stands(1));
    p.choose(kHouse);
    p[1].switch_on();
    p.run(3);
    p.the_same("the host's stands in place of his own");
    p.at(0).start_course();
    p.run(0.5);
    p.press_end();
    p.ends("his own is forgotten");
}

TEST(Course_OneThatThisGameDoesNotHave) {
    Practical p;
    p.at(1).target_error = 1;  // another number of targets
    p.choose(kHouse);
    CHECK(!p.stands(1) && p.stands(2));
    CHECK(on_him(p.at(1)) == p.before[1]);
    CHECK_EQ(p.lines.size(), size_t(1));
    p.at(0).start_course();
    p.run(3);
    CHECK_EQ(p.at(1).set_ups, 1);  // no second try with the same one
    p.at(1).target_error = 0;
    p.at(0).choose_again();
    p.run(1.5);
    CHECK(p.stands(1));
}

TEST(Course_ALongLineAndAnOutage) {
    Practical p(3, true, {.latency = 0.15, .jitter = 0.05, .loss = 0.1, .repeat = 0.02});
    p.choose(kWheel);
    p.run(1);
    p.at(0).start_course();
    p.run(1);
    p.net.outage(1, 6);
    for (int i = 0; i < 6; i++) {
        p.at(1).fire(i, 1 + i % 3);
        p.at(2).fire(9 - i, 1);
        p.run(0.7);
    }
    p.run(10);
    p.the_same("after an outage");
    CHECK_EQ(p.at(0).stood.shots, 12);
}

// ---- small ones

TEST(Course_WordsForThePlayers) {
    CHECK_EQ(words(Course{.phase = Phase::Completed, .elapsed = 21.68f, .points = 118, .medal = 2}), "Silver: 118 points in 21.7 seconds, hit factor 5.44.");
    CHECK_EQ(words(Course{.phase = Phase::Completed, .elapsed = 30, .points = -45}), "Completed: -45 points in 30.0 seconds, hit factor 0.00.");
    CHECK_EQ(words(Course{.phase = Phase::Completed, .elapsed = 20, .points = 1}), "Completed: 1 point in 20.0 seconds, hit factor 0.05.");
    CHECK_EQ(words(Course{.phase = Phase::Failed}), "Failed.");
}

TEST(Course_BesideOnTheSameTable) {
    // As the game has them: a table of 0.6 m with a pistol in the middle, a magazine on either side and a frame behind; and a round one
    // seen as a square that stands on its corner. Four sets.
    struct Table {
        TableTop top;
        std::vector<Lying> stock;
        float frame;
    };
    const Table tables[] = {
        {{{{160, 0.8f, -48}, {}}, 0.3f, 0.3f}, {{{159.85f, 0.813f, -48.15f}, -0.03f, 0.03f, -0.06f, 0.06f}, {{160.15f, 0.813f, -48.15f}, -0.03f, 0.03f, -0.06f, 0.06f}, {{160, 0.898f, -48.11f}, -0.014f, 0.014f, -0.13f, 0.11f}}, -47.765f},
        {{{{80, 1, 25.847f}, yaw_towards({1, 0, 1})}, 0.5f, 0.5f}, {{{79.92f, 1.1f, 25.6f}, -0.06f, 0.03f, -0.09f, 0.03f}, {{80.08f, 1.1f, 25.6f}, -0.03f, 0.06f, -0.09f, 0.03f}, {{80, 1.15f, 25.6f}, -0.015f, 0.015f, -0.09f, 0.15f}}, 100},
    };
    for (const Table& t : tables) {
        std::vector<Lying> all = t.stock;
        for (int set = 1; set < 4; set++)
            for (const Lying& s : t.stock) {
                Lying one = s;
                one.at = beside(s, &t.top, all, [&](Vec3 at) { return at.z + s.front < t.frame; });
                CHECK_MSG(one.at.y == s.at.y, "set %d: it lies on another one", set);
                CHECK(one.at.z + s.front < t.frame);
                for (const float x : {one.left, one.right})
                    for (const float z : {one.back, one.front}) {
                        const Vec3 corner = inverse(t.top.middle).point(one.at + Vec3{x, 0, z});
                        CHECK(std::fabs(corner.x) < t.top.half_x + 0.01f && std::fabs(corner.z) < t.top.half_z + 0.01f);
                    }
                for (const Lying& o : all)
                    CHECK_MSG(one.at.x + one.left > o.at.x + o.right || o.at.x + o.left > one.at.x + one.right || one.at.z + one.back > o.at.z + o.front || o.at.z + o.back > one.at.z + one.front, "set %d: two in one place", set);
                all.push_back(one);
            }
    }
    // A long gun on a bench that is hardly longer: beside it, and no further over the edge than the game's own. With room for a hand.
    const TableTop bench{{{0, 1, 0}, yaw_towards({1, 0, 0})}, 0.25f, 0.5f};  // its longer side goes along x of the world
    const Lying rifle{{0, 1.2f, 0.1f}, -0.48f, 0.52f, -0.02f, 0.02f};
    const Vec3 next = beside(rifle, &bench, std::span(&rifle, 1));
    CHECK(std::fabs(next.x) < 0.03f && std::fabs(next.z - 0.1f) > 0.11f && std::fabs(next.z) < 0.24f && next.y == rifle.at.y);
    // No table, or no room on it: above.
    for (const TableTop* none : {static_cast<const TableTop*>(nullptr), &bench}) {
        const Vec3 up = beside(rifle, none, std::span(&rifle, 1), [](Vec3) { return false; });
        CHECK(up.x == rifle.at.x && up.z == rifle.at.z && up.y > rifle.at.y + 0.1f);
    }
}

TEST(Course_ATableIsABoxOnAnySide) {
    // The same slab, 1.0 m along x of the world, 0.5 m along z and 0.125 m thick, made in all the ways in which the scene could have made it.
    const Quat ways[] = {{}, axis_angle({0, 0, 1}, 90 * kDegToRad), axis_angle({0, 0, 1}, -90 * kDegToRad), axis_angle({1, 0, 0}, 90 * kDegToRad),
                         yaw_towards({1, 0, 0}) * axis_angle({0, 0, 1}, 90 * kDegToRad), yaw_towards({1, 0, 0}) * axis_angle({1, 0, 0}, -90 * kDegToRad)};
    for (const Quat& q : ways) {
        // Its size along its own axes.
        const auto along = [&](Vec3 axis) {
            const Vec3 a = q * axis;
            return std::fabs(a.x) * 0.5f + std::fabs(a.y) * 0.0625f + std::fabs(a.z) * 0.25f;
        };
        const auto top = top_of_box({{-78.5f, 1, 101.25f}, q}, {along({1, 0, 0}), along({0, 1, 0}), along({0, 0, 1})});
        REQUIRE(top.has_value());
        CHECK(std::fabs(top->middle.p.y - 1.0625f) < 1e-4f && std::fabs((top->middle.q * Vec3{0, 1, 0}).y - 1) < 1e-4f);
        const auto on_it = [&](Vec3 at) {
            const Vec3 p = inverse(top->middle).point(at);
            return std::fabs(p.x) < top->half_x && std::fabs(p.z) < top->half_z;
        };
        for (const float x : {-1.0f, 1.0f})
            for (const float z : {-1.0f, 1.0f}) {
                CHECK(on_it({-78.5f + 0.49f * x, 1.0625f, 101.25f + 0.24f * z}));
                CHECK(!on_it({-78.5f + 0.51f * x, 1.0625f, 101.25f}) && !on_it({-78.5f, 1.0625f, 101.25f + 0.26f * z}));
            }
    }
    CHECK(!top_of_box({{0, 1, 0}, axis_angle({1, 0, 0}, 20 * kDegToRad)}, {0.5f, 0.1f, 0.5f}));  // a slope is no table
}

TEST(Course_PlacesInTheStartRoom) {
    // 7.0 m wide, 3.8 m deep, the panel 1.7 m before the middle.
    const Pose bay{{80, 0, 20}, yaw_towards({1, 0, 0})};
    for (int i = 0; i < rep::kMaxPeers; i++) {
        const Pose at = course_stand_of(rep::PeerId(i), bay);
        const Vec3 on = inverse(bay).point(at.p);
        CHECK(std::fabs(on.x) < 3.2f && std::fabs(on.z) < 1.6f && std::fabs(on.y) < 1e-4f);
        for (int k = 0; k < i; k++) CHECK(distance(at.p, course_stand_of(rep::PeerId(k), bay).p) > 1.3f);
    }
}
