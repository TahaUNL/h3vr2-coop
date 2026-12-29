// What is sent: descriptions of worlds, the fields of the run entity, the events. Everything comes back as it was,
// and nothing that is cut off or made up is believed.
#include <algorithm>
#include <cmath>
#include <limits>

#include "base/bytes.hpp"
#include "game/run/run_state.hpp"
#include "game/scene/core.hpp"
#include "game/time.hpp"
#include "made_up_game.hpp"
#include "net/handshake.hpp"

using namespace made_up;
using scene::Reason;
using scene::WorldInfo;

namespace {

std::string word(net::Random& random, size_t most = 40) {
    std::string text;
    for (int i = random.below(int(most)); i >= 0; i--) text.push_back(char('!' + random.below(90)));
    return text;
}

run::Difficulty difficulty(net::Random& random) { return {random.below(3), random.below(3), random.below(3)}; }

run::FreedRuns some_freed(net::Random& random) {
    run::FreedRuns freed;
    for (int i = random.below(6); i > 0; i--) freed.add({u32(random.next()) | 1, u8(random.below(32))});
    return freed;
}

WorldInfo some_world(net::Random& random) {
    static const std::string places[] = {kHub, kHangar, kFacility, kScoreboard, "extref://somewhere/else"};
    WorldInfo w;
    w.scene = places[random.below(5)];
    w.reason = Reason(random.below(int(Reason::Again) + 1));
    w.things = random.chance(0.5);
    w.health = random.chance(0.5);
    w.difficulty = difficulty(random);
    w.exit = {random.chance(0.5), {random.below(3), random.below(6)}};
    w.freed = some_freed(random);
    if (w.ends_level())
        for (int i = random.below(133); i > 0; i--) w.explored.push_back(u8(random.next()));
    w.time = random.chance(0.3) ? -1 : float(random.below(100000)) / 7;
    w.alarm = random.chance(0.5);
    if (w.kind() != Kind::Facility && w.kind() != Kind::Scoreboard) return w;
    scene::RunInfo run = new_run(random, random.chance(0.7));
    if (run.campaign_run) run.stage.stage = random.below(6);
    run.wanted_seed = int(random.next());
    run.seed = -5;
    run.spawn_locking = random.chance(0.5);
    run.players = u8(1 + random.below(4));
    for (int i = random.below(4); i > 0; i--) run.flags.push_back({word(random), random.below(5) - 2});
    if (random.chance(0.3)) run.day = random.below(1'000'001);
    for (auto& biome : run.biomes)
        for (auto& level : biome.levels) level.played = random.chance(0.5);
    w.run = run;
    return w;
}

/// The value comes back, and no part of it is taken for the whole.
template <class T, class D>
void check_words(const T& value, D&& decode) {
    std::vector<u8> bytes;
    encode(value, bytes);
    const auto back = decode(Bytes(bytes));
    REQUIRE(back.has_value());
    CHECK(*back == value);
    for (size_t n = 0; n < bytes.size(); n++) CHECK(!decode(Bytes(bytes).first(n)));
    bytes.push_back(0);
    CHECK(!decode(Bytes(bytes)));
}

}  // namespace

TEST(Words_WorldsComeBack) {
    net::Random random(1);
    size_t longest = 0;
    for (int i = 0; i < 400; i++) {
        const WorldInfo world = some_world(random);
        check_words(world, scene::decode_world);
        std::vector<u8> bytes;
        encode(world, bytes);
        longest = std::max(longest, bytes.size());
    }
    CHECK_IN_RANGE(longest, 300, 1500);
}

TEST(Words_ImpossibleWorldsAreRefused) {
    net::Random random(2);
    const auto refused = [](const WorldInfo& world) {
        std::vector<u8> bytes;
        encode(world, bytes);
        return !scene::decode_world(bytes);
    };
    WorldInfo world;
    CHECK(refused(world));  // nowhere
    world.scene = kFacility;
    CHECK(refused(world));  // a level without a run
    world.run = new_run(random, true);
    CHECK(!refused(world));
    world.run->stage.stage = 6;
    CHECK(refused(world));  // the game would throw
    world.run->stage = {1, 0};
    CHECK(refused(world));
    world.run->stage = {0, -1};
    CHECK(refused(world));
    world.run->stage = {};
    world.run->id = 0;
    CHECK(refused(world));
    world.run->id = 7;
    for (int players = 0; players < 256; players++) {
        world.run->players = u8(players);
        CHECK_EQ(refused(world), players < 1 || players > 4);
    }
    for (const auto& [day, sense] : {std::pair(-2, false), {-1, true}, {0, true}, {4741, true}, {1'000'000, true}, {1'000'001, false}, {std::numeric_limits<i32>::min(), false}, {std::numeric_limits<i32>::max(), false}}) {
        world.run->players = 2;
        world.run->day = day;
        CHECK_MSG(refused(world) != sense, "day %d", day);
    }
    for (int i = 0; i < 20000; i++) {
        std::vector<u8> bytes;
        encode(some_world(random), bytes);
        for (int k = random.below(4); k >= 0; k--) bytes[size_t(random.below(int(bytes.size())))] = u8(random.next());
        if (const auto read = scene::decode_world(bytes); read && read->run) CHECK(read->run->level() != nullptr && read->run->players >= 1 && read->run->players <= 4);
    }
}

TEST(Words_FieldsOfTheRunComeBack) {
    net::Random random(3);
    for (int i = 0; i < 300; i++) {
        run::PhaseState phase{run::Phase(random.below(5)), random.chance(0.5), random.chance(0.5)};
        if (phase.leaving) phase.day = random.chance(0.5) ? run::kNoDay : random.below(1'000'001);
        check_words(phase, run::decode_phase);
        const run::Exit exit{random.chance(0.5), {random.below(3), random.below(6)}};
        check_words(exit, run::decode_exit);
        check_words(run::CountdownState{exit, rep::PeerId(random.below(4)), random.between(-10, 1e6)}, run::decode_countdown);
        check_words(difficulty(random), run::decode_difficulty);
        check_words(run::Rules{random.chance(0.5), run::Respawns(random.below(3)), run::Respawns(random.below(3))}, run::decode_rules);
        check_words(some_freed(random), run::decode_freed);
        run::Slowdowns slow;
        for (int k = random.below(9); k > 0; k--)
            slow.add({u32(random.below(1000)), float(random.between(0.01, 1)), 10, float(random.between(0, 5)), float(random.between(0, 5)), random.between(0, 1e5)});
        check_words(slow, run::decode_slowdowns);
        run::Places places;
        for (int k = random.below(4); k > 0; k--) {
            const auto spot = [&] {
                return Pose{{float(random.between(-90, 90)), float(random.between(-90, 90)), 1}, unpack_quat48(pack_quat48(axis_angle({0, 1, 0}, float(random.between(-3, 3)))))};
            };
            run::Place place{.peer = rep::PeerId(k), .exit = spot(), .shared = random.chance(0.5)};
            if (place.shared) place.from = random.between(0, 1e5), place.back = spot();
            places.add(place);
        }
        check_words(places, run::decode_places);
        for (int n = 0; n < 20; n++) {  // made-up bytes: whatever is believed can be used
            u8 bytes[60];
            for (u8& b : bytes) b = u8(random.next());
            const Bytes some(bytes, size_t(random.below(60)));
            if (const auto s = run::decode_slowdowns(some))
                for (const run::Slowdown& one : *s) CHECK(run::sensible(one));
            if (const auto s = run::decode_places(some))
                for (const run::Place& one : *s) CHECK(finite(one.exit) && one.peer < 4);
            if (const auto c = run::decode_countdown(some)) CHECK(c->who < 4);
        }
    }
}

/// Three bytes, and five for every run that has freed somebody. What makes no sense says nothing at all, and no value is one that a save cannot have.
TEST(Words_WhatAGuestSaysAboutHimself) {
    net::Random random(5);
    for (int i = 0; i < 2000; i++) {
        run::About about{.said = random.chance(0.9)};
        for (u8& value : about.values) value = about.said ? u8(random.below(3)) : u8(0);
        about.freed = some_freed(random);
        std::vector<u8> bytes;
        encode(about, bytes);
        CHECK(bytes.size() <= 3 + 5 * about.freed.count && bytes.size() <= net::handshake::kMostAbout);
        CHECK(run::decode_about(bytes) == about);
        for (size_t n = 0; n < bytes.size(); n++) CHECK(run::decode_about(Bytes(bytes).first(n)) == run::About{});
        bytes.push_back(0);
        CHECK(run::decode_about(bytes) == run::About{});
        u8 made_up[14];
        for (u8& b : made_up) b = u8(random.next() >> random.below(8));
        const run::About read = run::decode_about(Bytes(made_up, size_t(random.below(14))));
        for (const u8 value : read.values) CHECK(value <= 2 && (value == 0 || read.said));
        for (const run::Freed& one : read.freed) CHECK(one.who < 32 && one.run != 0);
    }
    std::vector<u8> bytes;
    encode(run::About{.said = true, .values = {9, 0, 0, 0, 0}}, bytes);
    CHECK_EQ(int(run::decode_about(bytes).values[0]), 2);
}

TEST(Words_FieldsOfTheRunAreShortEnough) {
    const run::Slowdown slow{.number = 0xffffffff, .speed = 0.5f, .duration = 5, .start = 1e9};
    const run::Place place{.peer = 3, .shared = true, .from = 1e9};
    run::Slowdowns slowdowns;
    run::Places places;
    while (slowdowns.add(slow)) {}
    while (places.add(place)) {}
    std::vector<u8> bytes;
    encode(slowdowns, bytes);
    CHECK_IN_RANGE(bytes.size(), 100, run::kRunRules.max_state);
    bytes.clear();
    encode(places, bytes);
    CHECK_IN_RANGE(bytes.size(), 100, run::kRunRules.max_state);
}

TEST(Words_SlowMotionHasSensibleNumbers) {
    const auto good = [](float speed, float duration, float in, float out) {
        const run::Slowdown slow = run::trimmed({.speed = speed, .duration = duration, .ease_in = in, .ease_out = out});
        std::vector<u8> bytes;
        encode(slow, bytes);
        CHECK_EQ(run::decode_slow_ask(bytes).has_value(), run::sensible(slow));
        return run::sensible(slow);
    };
    const float nan = std::nanf(""), inf = INFINITY;
    CHECK(good(0.3f, 10, 0.25f, 0.25f));
    CHECK(good(0.3f, 0.1f, 0.25f, 0.25f));  // the game trims the easing too
    CHECK(good(1, 1, 0, 0));
    CHECK(!good(0, 10, 0, 0));
    CHECK(!good(1.5f, 10, 0, 0));
    CHECK(!good(0.5f, 0, 0, 0));
    CHECK(!good(0.5f, -1, 0, 0));
    CHECK(!good(0.5f, 100, 0, 0));
    CHECK(!good(nan, 10, 0, 0));
    CHECK(!good(0.5f, nan, 0, 0));
    CHECK(!good(0.5f, inf, 0, 0));
}

TEST(Words_EverySceneHasAKind) {
    using scene::kind_of;
    CHECK(kind_of("") == Kind::None);
    CHECK(kind_of(kHub) == Kind::Hub && kind_of(kFacility) == Kind::Facility && kind_of(kScoreboard) == Kind::Scoreboard && kind_of(kStart) == Kind::Start);
    for (const char* range : {"SceneDef_ChallengesRange", "Scene/ChallengesRangeLarge", "SceneDef_CertificationRange"})
        CHECK(kind_of(std::string("extref://footlong.base/") + range) == Kind::Range);
    for (const char* sandbox : {"SceneDef_ProvingGrounds", "Scene/Sandbox_Duney", "SceneDef_Sandbox_Hangar", "Scene/Sandbox_IndoorRange", "Scene/Sandbox_SniperRange",
                                "SceneDef_Sandbox_DevScene", "SomethingNew"})
        CHECK(kind_of(std::string("extref://footlong.base/") + sandbox) == Kind::Sandbox);
}

TEST(Words_WhichSceneWillDoForAnother) {
    net::Random random(4);
    WorldInfo a, b;
    a.scene = b.scene = kHub;
    b.reason = Reason::Travel;
    b.things = true;
    CHECK(scene::same_place(a, b));
    b.scene = kHangar;
    CHECK(!scene::same_place(a, b));
    a.scene = b.scene = kFacility;
    a.run = b.run = new_run(random, true);
    CHECK(scene::same_place(a, b));
    b.run->stage.stage = 1;
    CHECK(!scene::same_place(a, b));
    // The same level for three is another one than for one. What stands on the scoreboard is the same.
    b.run->stage = a.run->stage;
    b.run->players = 3;
    CHECK(!scene::same_place(a, b));
    b.run->players = 1;
    a.run->flags = {{kPocket, 1}, {kFashion, 2}};
    b.run->flags = {{kPocket, 1}, {kFashion, 1}};  // and one with another cell
    CHECK(!scene::same_place(a, b));
    a.scene = b.scene = kScoreboard;
    CHECK(scene::same_place(a, b));
    a.scene = b.scene = kFacility;
    b.run = new_run(random, true);
    CHECK(!scene::same_place(a, b));
}

TEST(Words_WhenNobodyCanHostOrJoin) {
    using scene::why_no_session;
    CHECK(!why_no_session(Kind::Hub, false, true));
    CHECK(!why_no_session(Kind::Facility, false, true));
    CHECK(!why_no_session(Kind::Sandbox, false, true));
    CHECK(why_no_session(Kind::Hub, true, true));
    CHECK(why_no_session(Kind::Hub, false, false));
    for (const Kind kind : {Kind::None, Kind::Start}) CHECK(why_no_session(kind, false, true));
    // There is no panel among the results, but the way back after a lost connection asks too.
    CHECK(!why_no_session(Kind::Scoreboard, false, true));
}

TEST(Words_AnotherPlayersGrinderAndTube) {
    scene::Show show;
    show.update(Life::Alive, 0);
    CHECK(!show.hides_body() && !show.grinder() && !show.take_tube());
    show.update(Life::Leaving, 0.01);
    CHECK(show.grinder() && show.grinds() && !show.hides_body());
    CHECK_EQ(show.grinder_height(), -0.5f);
    show.update(Life::Leaving, 0.15);
    CHECK_EQ(show.grinder_height(), 0.0f);
    show.update(Life::Leaving, 0.80);
    CHECK(show.grinds() && !show.hides_body());  // he is still sinking
    show.update(Life::Leaving, 0.10);
    CHECK(!show.grinds() && show.grinder() && show.hides_body());
    show.update(Life::Leaving, 0.45);
    CHECK_IN_RANGE(show.grinder_height(), -0.3, -0.2);
    show.update(Life::Leaving, 1);
    CHECK(!show.grinder() && show.hides_body());
    show.update(Life::Waiting, 0.01);
    CHECK(show.hides_body() && !show.in_a_tube() && !show.take_tube());
    // He is in a tube, and it is not known yet of which one he will come.
    show.update(Life::Arriving, 0.01);
    CHECK(show.hides_body() && show.in_a_tube() && !show.birth() && !show.take_tube());
    show.update(Life::Arriving, 0.09);
    const Pose exit{{3, 2.5f, 1}, axis_angle({0, 1, 0}, 1)};
    show.comes_out_of(exit);
    CHECK(!show.hides_body() && !show.in_a_tube() && show.take_tube() && !show.take_tube());
    REQUIRE(show.birth().has_value());
    CHECK(show.birth()->exit == exit && show.birth()->out == 0);
    show.update(Life::Arriving, 0.4);
    CHECK_IN_RANGE(show.birth()->out, 0.49, 0.51);
    // His machine says that he falls a little before he is seen to.
    show.update(Life::Arriving, 0.32);
    show.update(Life::Alive, 0.02);
    CHECK(!show.hides_body() && show.birth() && !show.take_tube());
    show.update(Life::Alive, 0.08);
    CHECK(!show.birth() && !show.hides_body());
    show.update(Life::Dead, 1);
    CHECK(!show.hides_body() && !show.birth());  // the bodies feature makes a corpse of it

    // Somebody who is like this when we come is just like this.
    for (const Life life : {Life::Leaving, Life::Arriving}) {
        show.forget();
        show.update(life, 0);
        CHECK(show.hides_body() && !show.grinder() && !show.in_a_tube() && !show.take_tube());
    }
}

/// The picture of a birth takes as long as the game keeps him, and never holds him back.
TEST(Words_ABirthEndsWhenHeCanWalk) {
    const auto begin = [](scene::Show& show) {
        show.forget();
        show.update(Life::Waiting, 0);
        show.update(Life::Arriving, 0.01);
        show.comes_out_of({{0, 2.5f, 0}, {}});
    };
    scene::Show show;
    // Heard of much too late, or it does not get on here: from the moment on that he can walk he is where he is within a blink.
    for (const double held : {0.0, 0.1, 0.5, 0.7}) {
        begin(show);
        show.update(Life::Arriving, held);
        double after = 0;
        for (float before = show.birth()->out; show.birth(); after += 0.01) {
            CHECK(show.birth()->out >= before);
            before = show.birth()->out;
            show.update(Life::Alive, 0.01);
            REQUIRE(after < 1);
        }
        CHECK_MSG(after <= scene::Show::kDrops + 0.02, "%.2f s after he has let go, when %.1f s had been seen", after, held);
    }
    // His frames take their time: he hangs there with all of him until he falls.
    begin(show);
    for (int i = 0; i < 200; i++) show.update(Life::Arriving, 0.01);
    CHECK(show.birth() && show.birth()->out == 1 && !show.hides_body());
    show.update(Life::Alive, 0.01);
    CHECK(!show.birth() && !show.hides_body());
    // It comes to nothing.
    for (const Life life : {Life::Waiting, Life::Leaving, Life::Dead, Life::None}) {
        begin(show);
        show.update(Life::Arriving, 0.3);
        show.update(life, 0.01);
        CHECK(!show.birth());
    }
    // It has not begun when he falls already: then he is simply there.
    show.forget();
    show.update(Life::Waiting, 0);
    show.update(Life::Arriving, 0.01);
    show.update(Life::Alive, 0.8);
    CHECK(!show.in_a_tube() && !show.birth() && !show.hides_body());
}

/// The others know when he is back from the dead. So his tube begins before he is in it, takes as long as for an enemy, and is done when he falls.
TEST(Words_AfterADeathTheTubeTakesItsTime) {
    constexpr double kFrame = 1.0 / 72;
    const Pose exit{{3, 2.5f, 1}, {}}, another{{-3, 2.5f, 1}, {}};
    scene::Show show;
    double real = 0;
    const auto frame = [&](Life life, double speed) {
        show.update(life, kFrame * speed, kFrame);
        real += kFrame;
        if (show.back_soon(speed)) show.comes_out_of(exit);
    };
    const auto dies = [&] {
        show.forget();
        show.update(Life::Alive, 0);
        show.update(Life::Dead, 0);
        real = 0;
    };
    for (const double speed : {1.0, 0.25}) {
        dies();
        double began = 0;
        while (real < run::kRespawn) {
            const bool before = show.birth().has_value();
            frame(Life::Dead, speed);
            if (!before && show.birth()) {
                began = real;
                CHECK(show.take_tube());
            }
            CHECK(!show.hides_body());  // the dead are for the bodies feature, and what comes is seen
        }
        CHECK_MSG(std::fabs(began - (run::kRespawn + 0.05 - 1.2 / speed)) < 0.03, "at speed %.2f his tube begins after %.2f s", speed, began);
        for (int i = 0; i < 4; i++) {
            frame(Life::Waiting, speed);
            CHECK(show.birth() && !show.hides_body());
        }
        CHECK_IN_RANGE(show.birth()->out, 0.55, 0.601);
        frame(Life::Arriving, speed);
        CHECK(show.in_a_tube() && show.birth() && !show.hides_body());
        show.comes_out_of(exit);  // it is that one
        CHECK(!show.in_a_tube() && !show.take_tube() && show.birth()->out > 0.55f);
        const double in = real;
        while ((real - in) * speed < 0.8 - 2 * kFrame) {
            const float before = show.birth()->out;
            frame(Life::Arriving, speed);
            CHECK(show.birth()->out > before && show.birth()->out - before < 0.02f);
        }
        CHECK_IN_RANGE(show.birth()->out, 0.95, 1.0);
        for (int i = 0; i < 12; i++) frame(Life::Alive, speed);
        CHECK(!show.birth() && !show.hides_body());
        CHECK_IN_RANGE((real - began) * speed, 1.9, 2.3);
    }
    // He does not come: nothing hangs out of a tube for ever. When he comes after all it begins anew.
    dies();
    while (real < 12) frame(Life::Dead, 1);
    CHECK(show.birth() && show.birth()->out <= 0.601f);
    while (real < 14) frame(Life::Dead, 1);
    CHECK(!show.birth() && !show.back_soon(1));
    frame(Life::Arriving, 1);
    CHECK(show.in_a_tube() && show.hides_body());
    show.comes_out_of(exit);
    CHECK(show.birth() && show.birth()->out == 0 && show.take_tube());
    // He goes somewhere else.
    for (const Life life : {Life::Leaving, Life::None}) {
        dies();
        while (real < 9.5) frame(Life::Dead, 1);
        CHECK(show.birth());
        show.update(life, kFrame);
        CHECK(!show.birth());
    }
    // He is in it, and nothing is heard of him any more: the tube does not work until he is back.
    for (const double speed : {1.0, 0.25}) {
        dies();
        while (real < run::kRespawn) frame(Life::Dead, speed);
        frame(Life::Arriving, speed);
        show.comes_out_of(exit);
        double whole = 0;
        for (double in = real; show.birth() && real - in < 60; frame(Life::Arriving, speed))
            if (show.birth()->out >= 1) whole += kFrame * speed;
        CHECK_MSG(!show.birth() && show.hides_body() && !show.in_a_tube(), "he hangs there for %.2f s", whole);
        CHECK_IN_RANGE(whole, 2.9, 3.1);
        frame(Life::Alive, speed);
        CHECK(!show.birth() && !show.hides_body());
    }
    // It is another tube than everybody thought.
    dies();
    while (real < 10) frame(Life::Dead, 1);
    CHECK(show.take_tube());
    frame(Life::Arriving, 1);
    show.comes_out_of(another);
    CHECK(show.birth()->exit == another && show.birth()->out == 0 && show.take_tube());
    // Nobody saw him die here: when he will be back nobody knows.
    show.forget();
    for (real = 0; real < 11;) {
        frame(Life::Dead, 1);
        CHECK(!show.birth());
    }
}

/// His ten seconds do not stretch with the world. Whatever that does meanwhile, he comes once, without a rest on the way, and never faster than an
/// enemy before he is in the tube himself.
TEST(Words_TheWorldChangesItsPaceWhileHeIsDead) {
    constexpr double kFrame = 1.0 / 72;
    const Pose exit{{3, 2.5f, 1}, {}};
    for (const double slow : {0.25, 0.6, 0.05})
        for (double from = 0; from < 10; from += 0.5)
            for (double to = from + 0.5; to < 12; to += 0.5) {
                scene::Show show;
                show.update(Life::Alive, 0);
                show.update(Life::Dead, 0);
                int births = 0;
                double rests = 0, longest = 0, in = 0;
                float last = 0;
                for (double real = 0; in == 0 || in < 0.8 - kFrame / 2;) {
                    const double speed = real >= from && real < to ? slow : 1;
                    const Life life = real < run::kRespawn ? Life::Dead : real < run::kRespawn + 0.05 ? Life::Waiting : Life::Arriving;
                    show.update(life, kFrame * speed, kFrame);
                    real += kFrame;
                    if (life == Life::Arriving) in += kFrame * speed;
                    if (show.in_a_tube() || show.back_soon(speed)) show.comes_out_of(exit);
                    births += show.take_tube();
                    const float out = show.birth() ? show.birth()->out : 0;
                    if (show.birth()) {
                        rests = out > last ? 0 : rests + kFrame;
                        longest = std::max(longest, rests);
                        if (life != Life::Arriving) CHECK_MSG(out - last < kFrame * speed / 2 + 1e-4, "%.4f of him in one frame", out - last);
                    }
                    last = out;
                }
                CHECK_MSG(births == 1 && longest < 0.2 && last > 0.97f, "at a speed of %.2f from %.1f to %.1f s after his death he comes %d times, and rests for %.2f s; %.2f of him are out when he falls", slow, from, to, births, longest, last);
            }
}
