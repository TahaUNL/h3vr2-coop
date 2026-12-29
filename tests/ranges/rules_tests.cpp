// What may be done when others are there, what a death ends, what the practical range may destroy.
#include <algorithm>

#include "game/ranges/rules.hpp"
#include "party.hpp"

using namespace range_test;

TEST(Rules_AloneEverythingIsAsInTheGame) {
    for (int w = 0; w < kWishes; w++) CHECK(answer(Wish(w), Who::Alone).yes);
}

TEST(Rules_WhatIsRefusedAndWhoIsTold) {
    struct Row {
        Wish wish;
        bool host, guest, told;
    };
    const Row rows[] = {
        {Wish::Timed, true, false, true},     {Wish::Course, true, false, true},     {Wish::SavedScene, true, false, true},
        {Wish::Scenario, true, false, false}, {Wish::Dispense, true, false, false},
    };
    CHECK_EQ(std::size(rows), size_t(kWishes));
    for (const Row& r : rows) {
        CHECK_MSG(answer(r.wish, Who::Host).yes == r.host, "wish %d at the host", int(r.wish));
        const Answer guest = answer(r.wish, Who::Guest);
        CHECK_MSG(guest.yes == r.guest, "wish %d of a guest", int(r.wish));
        // Who has pressed something hears why nothing happens; what the scene does by itself stays silent.
        CHECK_MSG((guest.text != nullptr) == r.told, "text for wish %d", int(r.wish));
    }
}

TEST(Rules_ADeathEndsOnlyWhatRuns) {
    CHECK_EQ(on_death({}), End::Nothing);  // nothing chosen: the case in which the game throws
    CHECK_EQ(on_reset({}), End::Nothing);
    for (bool course : {false, true}) {
        CHECK_EQ(on_death({true, course, false}), End::Nothing);
        CHECK_EQ(on_reset({true, course, false}), End::Nothing);
        CHECK_EQ(on_death({true, course, true}), course ? End::FailCourse : End::FailTimed);
        CHECK_EQ(on_reset({true, course, true}), course ? End::AbandonCourse : End::AbandonTimed);
        CHECK_EQ(on_death({true, course, false, true}), End::Nothing);
        CHECK_EQ(on_reset({true, course, false, true}), End::PutCardAway);
        CHECK_EQ(on_reset({true, course, true, true}), course ? End::AbandonCourse : End::AbandonTimed);  // of the last one
    }
}

TEST(Card_ThatHangsOutOfReachIsPutAway) {
    In p(Scene::Challenges, 2);
    Range& r = p.at(0);
    Core& core = p[0].core;
    const Chosen dead{.any = true, .running = true}, back{.any = true, .card = true};
    CHECK(core.player_died(dead));
    r.card = true;  // the game shows it where he was
    r.state = Body::Dead;
    p.run(10);
    CHECK(!core.player_reset(back));  // the game's own handler would throw or call off what has failed already
    r.state = Body::Busy;             // in his tube
    p.run(1);
    CHECK(r.card);
    r.state = Body::Free;
    p.run(0.1);
    CHECK(!r.card);
    // Once. The next one he can reach himself.
    r.card = true;
    p.run(1);
    CHECK(r.card);
    // Put back without having been dead, while it runs: the game calls it off, as always.
    CHECK(core.player_reset({.any = true, .running = true}));
    CHECK(!core.player_reset({}));
    for (const std::string& problem : r.problems) CHECK_MSG(false, "%s", problem.c_str());
}

TEST(Card_WithoutASessionTheGameDoesItsOwn) {
    Party alone(1);
    alone[0].alone_in(Scene::Challenges);
    alone.at(0).card = true;
    CHECK(!alone[0].core.player_reset({.any = true, .card = true}));
    alone.run(1);
    CHECK(alone.at(0).card);
}

namespace {

/// A range with guns on its tables, a player with guns of his own, and a course.
struct Practical {
    Party p{2};
    Range& r = p.at(0);
    Core& core = p[0].core;
    ThingId lying, belt_gun, hand_gun;

    explicit Practical(bool with_friend) {
        p[0].open_session();
        if (with_friend) p[1].join();
        p[0].go_to(Scene::Practical);
        REQUIRE(p.everybody_plays());
        lying = r.add_thing({});
        belt_gun = r.add_thing({.carried = true});
        hand_gun = r.add_thing({.carried = true});
    }
    bool there(ThingId id) { return r.things.contains(id); }
    /// PracticalShootingChallenge.Setup. True: the game has swept the whole scene.
    bool set_up() {
        core.course_sets_up(true);
        const bool stock = core.kit_reset();
        core.course_sets_up(false);
        return stock;
    }
    ThingId give() {
        const ThingId id = r.add_thing({.given = true, .carried = true});
        core.kit_given({id});
        return id;
    }
};

}  // namespace

TEST(Kit_TheStartOfTheSceneDestroysNothing) {
    Practical s(true);
    for (int course = 0; course < 15; course++) CHECK(!s.core.kit_reset());
    CHECK(s.there(s.lying) && s.there(s.belt_gun) && s.there(s.hand_gun));
}

TEST(Kit_AGuestsRangeStaysWhole) {
    Practical s(true);
    const ThingId gun = s.p.at(1).add_thing({});
    for (int course = 0; course < 15; course++) CHECK(!s.p[1].core.kit_reset());
    CHECK(s.p.at(1).things.contains(gun));
}

TEST(Kit_AloneTheGameDoesItsOwn) {
    Practical s(false);
    CHECK(s.core.kit_reset());
    CHECK(s.set_up());
    Party alone(1);
    alone[0].alone_in(Scene::Practical);
    CHECK(alone[0].core.kit_reset());
}

TEST(Kit_ACourseTakesWhatThePlayerCarriesAndWhatItHasGiven) {
    Practical s(true);
    CHECK(!s.set_up());
    // Written down before, given back at the end: left in his hand it would be there twice.
    CHECK(!s.there(s.belt_gun) && !s.there(s.hand_gun));
    CHECK(s.there(s.lying));
    const ThingId kit = s.give();
    s.core.kit_reset();
    CHECK(!s.there(kit));
    CHECK(s.there(s.lying));
    CHECK(!s.core.kit_reset());  // the other fourteen courses
}

TEST(Kit_AFriendComesDuringACourse) {
    Practical s(false);
    CHECK(s.set_up());
    const ThingId kit = s.give(), taken = s.r.add_thing({.given = true, .carried = true});
    s.core.kit_given({kit, taken});
    s.p[1].join();
    REQUIRE(s.p.everybody_plays());
    const ThingId brought = s.r.add_thing({});
    s.r.things[taken].taken = true;
    CHECK(!s.core.kit_reset());
    CHECK(!s.there(kit));
    CHECK(s.there(taken));  // in the friend's hand
    CHECK(s.there(brought));
}

TEST(May_TheTextComesOnceForManyTries) {
    In p(Scene::Challenges, 2);
    CHECK(p[0].core.may(Wish::Timed));
    CHECK(!p[1].core.may(Wish::Timed));
    CHECK(!p[1].core.may(Wish::Timed));
    CHECK_EQ(p.at(1).said.size(), size_t(1));
    p.run(2.5);
    CHECK(!p[1].core.may(Wish::Course));
    CHECK_EQ(p.at(1).said.size(), size_t(2));
    CHECK(!p[1].core.may(Wish::Dispense));
    p.run(2.5);
    CHECK(!p[1].core.may(Wish::Scenario));
    CHECK_EQ(p.at(1).said.size(), size_t(2));
    CHECK(p[0].core.may(Wish::Course));
    p[1].leave();
    p.run(0.5);
    CHECK(p[1].core.may(Wish::Timed));   // for himself
    CHECK(p[1].core.may(Wish::Dispense));
}

TEST(Lessons_EndBeforeTheSceneIsLeft) {
    In p(Scene::Lessons, 3);
    p.at(0).lesson = p.at(1).lesson = true;
    p[0].core.before_leaving_scene();
    p[0].core.before_leaving_scene();
    CHECK(!p.at(0).lesson);
    p[0].go_to(Scene::Sniper);
    CHECK(p.until([&] { return !p.at(1).lesson; }, 1));
    REQUIRE(p.everybody_plays());
    p.same_as_the_host("after a lesson was cut short");
    // Nobody is with him: the game's own way.
    Party alone(1);
    alone[0].alone_in(Scene::Lessons);
    alone.at(0).lesson = true;
    alone[0].core.before_leaving_scene();
    CHECK(alone.at(0).lesson);
}
