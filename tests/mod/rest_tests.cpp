// When the mod sleeps for somebody who plays alone, and what may go to a leaderboard: the rule (mod/rest.hpp), scene by
// scene, and against a slow one that keeps everything that has happened.
#include <random>
#include <vector>

#include "mod/rest.hpp"
#include "testing.hpp"

using coop::mod::Rest;
using Does = Rest::Does;
using Why = Rest::Why;

namespace {

/// He stands in a hub, a level or a range, and nothing keeps the mod awake.
struct Bench {
    Rest rest;
    Rest::Now now;
    bool can_rest = true;

    explicit Bench(bool off) {
        now.off = off;
        rest.begins(now);
    }
    Does frame() {
        now.can_rest = can_rest;
        return rest.look(now);
    }
    Does scene(bool board = false, bool in_time = true, bool results = false) {
        const Does does = rest.scene_over(now, {results, board, can_rest, in_time});
        return does;
    }
    Does results() { return scene(false, true, true); }
    void session(bool others) {
        rest.session_begins();
        now.session = true;
        now.others = others;
        frame();
    }
    void session_over() {
        now.session = now.others = false;
        frame();
    }
};

}  // namespace

TEST(Rest_FromTheStart) {
    Rest rest;
    CHECK(!rest.asleep() && !rest.clean() && rest.why() == Why::Mod);
    CHECK(rest.begins({.off = true}) == Does::Sleep);
    CHECK(rest.asleep() && rest.clean() && rest.next_is_clean());
    Bench b(true);
    CHECK(b.frame() == Does::Nothing && b.rest.clean());
    CHECK(b.scene(true) == Does::Nothing && b.rest.clean() && b.rest.attempt());
    // It slept already: then it does not matter when the end of the old scene was noticed.
    CHECK(b.scene(true, false) == Does::Nothing && b.rest.clean());
    Bench on(false);
    CHECK(!on.rest.asleep() && on.frame() == Does::Nothing && on.scene(true) == Does::Nothing);
    CHECK(!on.rest.clean() && !on.rest.attempt() && !on.rest.next_is_clean() && on.rest.why() == Why::Mod);
}

TEST(Rest_AtOnceWhenAllCanRest) {
    Bench b(false);
    b.scene();
    b.frame();
    b.now.off = true;
    CHECK(b.frame() == Does::Sleep && b.rest.asleep());
    CHECK(!b.rest.clean() && b.rest.next_is_clean());  // this scene has begun with the mod
    CHECK(b.frame() == Does::Nothing);
    b.now.off = false;
    CHECK(b.frame() == Does::Wake && !b.rest.asleep() && !b.rest.next_is_clean());
}

TEST(Rest_WaitsForTheTube) {
    Bench b(false);
    b.scene();
    b.now.off = true;
    b.can_rest = false;
    for (int i = 0; i < 5; i++) CHECK(b.frame() == Does::Nothing && !b.rest.asleep());
    CHECK(b.scene() == Does::Nothing && !b.rest.clean());  // the run of the host is still there: not between two scenes either
    b.can_rest = true;
    CHECK(b.frame() == Does::Sleep && !b.rest.clean());
}

TEST(Rest_ATouchedSceneStaysAwake) {
    Bench b(true);
    b.scene();
    b.session(true);
    CHECK(!b.rest.asleep() && b.rest.why() == Why::Others);
    b.session_over();
    for (int i = 0; i < 5; i++) CHECK(b.frame() == Does::Nothing && !b.rest.asleep());
    CHECK(b.rest.why() == Why::Others && b.rest.next_is_clean());  // the last friend has gone, and it was not played alone all the same
    CHECK(b.scene(true) == Does::Sleep && b.rest.clean() && b.rest.attempt());
}

TEST(Rest_TheResultsBelongToTheirLevel) {
    Bench b(true);
    b.scene();
    b.session(true);
    b.session_over();
    CHECK(b.results() == Does::Nothing && !b.rest.asleep());  // the deaths of that level are in the score
    CHECK(b.frame() == Does::Nothing && !b.rest.clean());
    CHECK(b.scene() == Does::Sleep && b.rest.clean());
    // The other way round: what was clean is so at the results, where the game sends the total.
    b.scene(true);
    CHECK(b.rest.attempt());
    CHECK(b.results() == Does::Nothing && b.rest.clean() && b.rest.asleep() && !b.rest.attempt());
}

TEST(Rest_AnOpenGameTouches) {
    Bench b(true);
    b.scene(true);
    b.session(false);
    CHECK(!b.rest.clean() && b.rest.why() == Why::Open && b.rest.next_why() == Why::Open);
    CHECK(b.scene(true) == Does::Nothing && !b.rest.asleep() && !b.rest.clean() && b.rest.why() == Why::Open);
    b.session_over();
    CHECK(b.frame() == Does::Nothing && b.scene(true) == Does::Sleep && b.rest.clean());
}

TEST(Rest_CleanOnlyFromTheBeginning) {
    Bench b(false);
    b.scene(true);
    b.frame();
    b.now.off = true;
    b.frame();
    CHECK(b.rest.asleep() && !b.rest.clean() && !b.rest.attempt());
    for (int i = 0; i < 100; i++) b.frame();
    CHECK(!b.rest.clean());
    b.scene(true);
    CHECK(b.rest.clean());
}

/// Another player stood there already when the end of the old scene was noticed: the scripts of the new one have run with the mod.
TEST(Rest_TooLateIsNotClean) {
    Bench b(false);
    b.scene();
    b.frame();
    b.rest.without_it();
    CHECK(b.scene(true, false) == Does::Sleep && b.rest.asleep() && !b.rest.clean());
}

/// What he has pressed at one door does not go with him to another one, but it lasts through the doors that are in the range to which it has
/// led him.
TEST(Rest_AtAnotherDoor) {
    Bench b(false);
    b.scene();
    b.frame();
    CHECK(b.rest.clean_without_it());
    b.rest.without_it();
    b.rest.at_a_door();
    CHECK(!b.rest.for_this_time() && !b.rest.next_is_clean() && b.rest.clean_without_it());
    b.rest.without_it();
    b.scene(true);
    b.rest.at_a_door();
    CHECK(b.rest.for_this_time() && b.rest.next_is_clean());
    b.session(false);
    CHECK(!b.rest.clean_without_it());
    b.session(true);
    CHECK(!b.rest.clean_without_it());
}

TEST(Rest_ForThisTime) {
    Bench b(false);
    b.scene();
    b.frame();
    CHECK(!b.rest.next_is_clean());
    b.rest.without_it();
    CHECK(b.rest.next_is_clean());
    CHECK(b.frame() == Does::Nothing && !b.rest.asleep());  // in the hub nothing happens: he may not get away after all
    CHECK(b.scene(true) == Does::Sleep && b.rest.attempt() && b.rest.for_this_time());
    CHECK(b.frame() == Does::Nothing && b.rest.asleep());
    CHECK(b.results() == Does::Nothing && b.rest.asleep() && b.rest.clean());
    CHECK(b.scene() == Does::Wake && !b.rest.for_this_time() && !b.rest.clean());  // at home it is back by itself
    // A range, begun once more; then he goes somewhere else.
    b.rest.without_it();
    b.scene(true);
    CHECK(b.scene(true) == Does::Nothing && b.rest.clean());
    CHECK(b.scene() == Does::Wake);
    // He goes to a level for which there is no board: it was not asked for that.
    b.rest.without_it();
    CHECK(b.scene() == Does::Nothing && !b.rest.asleep() && !b.rest.for_this_time());
    // He wants it back in the middle.
    b.rest.without_it();
    b.scene(true);
    b.rest.with_it();
    CHECK(b.frame() == Does::Wake && !b.rest.clean());
    // He has pressed it, and then opens his game.
    b.rest.without_it();
    b.session(false);
    b.session_over();
    CHECK(!b.rest.for_this_time() && b.scene(true) == Does::Nothing && !b.rest.clean());
}

TEST(Rest_WhatTheDoorHasSaidHolds) {
    Bench b(true);
    b.scene();
    b.session(true);
    CHECK(b.rest.next_why() == Why::Others);
    b.rest.goes_in();
    b.session_over();  // while the grinder has him
    CHECK(b.scene(true) == Does::Sleep && b.rest.asleep() && !b.rest.clean() && b.rest.why() == Why::Others);
    CHECK(!b.rest.attempt());
    CHECK(b.scene(true) == Does::Nothing && b.rest.clean());  // it was about that one
    // The grinder lets him go again, the friend leaves, and at the second try there is nothing to say.
    b.scene();
    b.session(false);
    b.rest.goes_in();
    b.session_over();
    b.rest.goes_in();
    CHECK(b.scene(true) == Does::Sleep && b.rest.clean());
}

/// Only a mod that is awake opens a run with others again.
TEST(Rest_TheNotedRun) {
    Rest rest;
    CHECK(rest.begins({.off = true, .noted = true}) == Does::Nothing && !rest.asleep());
    CHECK(rest.look({.off = true, .noted = true, .can_rest = true}) == Does::Nothing && !rest.asleep());
    CHECK(!rest.wants_to({.off = true, .noted = true}) && rest.wants_to({.off = true}));
    CHECK(rest.scene_over({.off = true, .noted = true}, {.can_rest = true, .in_time = true}) == Does::Nothing);
    CHECK(rest.look({.off = true, .can_rest = true}) == Does::Sleep);
    CHECK(rest.look({.off = true, .noted = true}) == Does::Wake);  // back at the start screen
}

/// By chance, against somebody who writes down everything: a scene counts when nobody was there and the mod did not run in any
/// moment since before it began, and when he was not told that it would not.
TEST(Rest_ASecondIsEnough) {
    std::mt19937 random(17);
    const auto chance = [&](double p) { return std::uniform_real_distribution<double>(0, 1)(random) < p; };
    int clean = 0, spoiled = 0, asleep = 0;
    for (int life = 0; life < 400; life++) {
        Bench b(chance(0.5));
        std::vector<bool> spoils;  // each moment of this scene
        bool slept = b.now.off, told = false, touched = false;
        const auto moment = [&](bool awake) {
            spoils.push_back(awake || b.now.session);
            touched |= b.now.session;
        };
        moment(!b.rest.asleep());
        for (int step = 0; step < 60; step++) {
            b.can_rest = chance(0.8);
            if (chance(0.15)) b.now.off = !b.now.off;
            if (chance(0.1)) {
                if (b.now.session) {
                    b.now.session = b.now.others = false;
                } else {
                    b.rest.session_begins();
                    b.now.session = true;
                    b.now.others = chance(0.5);
                }
            } else if (b.now.session && chance(0.3)) {
                b.now.others = !b.now.others;
            }
            if (chance(0.1)) b.rest.goes_in(), told = b.rest.next_why() != Why::Nothing;
            if (chance(0.3)) {
                const bool results = chance(0.2), in_time = chance(0.8);
                b.scene(true, in_time, results);
                if (!results) {
                    spoils.clear();
                    moment(!b.rest.asleep() || (!slept && !in_time) || told);
                    touched = b.now.session;
                    told = false;
                }
            }
            b.frame();
            moment(!b.rest.asleep());
            slept = b.rest.asleep();
            // What must never be: asleep with others, or in a scene that was theirs too.
            CHECK(!(b.rest.asleep() && (b.now.session || touched)));
            CHECK(!b.rest.asleep() || b.now.off);
            const bool counts = std::find(spoils.begin(), spoils.end(), true) == spoils.end();
            CHECK_MSG(b.rest.clean() == counts, "life %d, step %d: %s", life, step, counts ? "it should count" : "it should not");
            CHECK(b.rest.clean() == (b.rest.why() == Why::Nothing));
            (counts ? clean : spoiled)++;
            asleep += b.rest.asleep();
        }
    }
    CHECK(clean > 2000 && spoiled > 2000 && asleep > 4000);
}
