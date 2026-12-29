// How often everybody has died in a level, how long it takes until he is back, and when the dead get up.
#include <algorithm>
#include <map>

#include "party.hpp"
#include "real_party.hpp"
#include "game/panel/text.hpp"
#include "game/run/deaths.hpp"
#include "game/scene/sign.hpp"

using namespace made_up;
using run::Phase;
using run::Respawns;
using Step = scene::Journey::Step;

namespace {

run::Exit to_level(int stage) { return {.to_hub = false, .stage = {0, stage}}; }

/// `rules`: what the host has chosen before.
void into_a_level(Party& p, Respawns rules = Respawns::Relaxed) {
    p.host().game.rules.respawns = rules;
    p.open_with_everybody();
    REQUIRE_MSG(p.until(20, [&] { return p.all_ready(); }), "in the hub:%s", p.describe().c_str());
    p.host().game.start_run(new_run(p.random, true));
    p.run(2);
    REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }), "in the level:%s", p.describe().c_str());
}
void into_the_next_level(Party& p, int stage) {
    for (int i = 0; i < p.size(); i++)
        if (p[i].in_session() && !p[i].game.dead) p[i].game.walk_to_exit();
    p.run(0.3);
    for (int i = 0; i < p.size(); i++)
        if (p[i].in_session() && !p[i].game.dead) {
            p[i].game.pull_exit(to_level(stage));
            break;
        }
    REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() == Kind::Scoreboard && p.all_together(); }), "at the results:%s", p.describe().c_str());
    p.run(1);
    p.host().game.press(Game::Button::Continue);
    REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }), "in the next level:%s", p.describe().c_str());
}
/// He dies, and is back after so many seconds.
void dies_for(Party& p, int who, double seconds) {
    p[who].game.die();
    const double died = p.net.now;
    REQUIRE_MSG(p.until(seconds + 5, [&] { return !p[who].game.dead; }), "%d does not come back:%s", who, p.describe().c_str());
    CHECK_IN_RANGE(p.net.now - died, seconds - 0.05, seconds + 0.2);
    CHECK(p.until(4, [&] { return p[who].game.in_control(); }));
}
run::Fate fate(Party& p, int who) {
    const auto fates = run::decode_fates([&] {
        Bytes bytes;
        p.host().registry->each(coop::game::kRun, [&](rep::Entity& e) { bytes = e.state(coop::game::run_state::kDeaths); });
        return bytes;
    }());
    return fates ? fates->of(rep::PeerId(who)) : run::Fate{.peer = rep::PeerId(who)};
}
void is_out(Party& p, int who, const std::string& until = "until the next level") {
    for (int i = 0; i < p.size(); i++)
        if (p[i].in_world()) CHECK_MSG(p[i].core.watching(rep::PeerId(who)), "%d does not know that %d is out", i, who);
    CHECK(p[who].game.dead && p[who].core.death().out);
    CHECK_EQ(std::string(p[who].core.status()), "You are out " + until);
}

}  // namespace

TEST(Count_TheTable) {
    const auto row = [](Respawns r) {
        std::vector<double> all;
        for (int death = 1; death <= 5; death++) all.push_back(run::wait_after(r, death));
        return all;
    };
    constexpr double never = run::kNever;
    CHECK((row(Respawns::None) == std::vector<double>{never, never, never, never, never}));
    CHECK((row(Respawns::Strict) == std::vector<double>{10, never, never, never, never}));
    CHECK((row(Respawns::Relaxed) == std::vector<double>{10, 20, 30, never, never}));
    for (const Respawns r : {Respawns::None, Respawns::Strict, Respawns::Relaxed}) CHECK_EQ(run::wait_after(r, 0), 10.0);  // nobody counts there
    // 500; 500 + 1000; and so on.
    CHECK_EQ(run::price_of(0), 0);
    CHECK_EQ(run::price_of(1), 1);
    CHECK_EQ(run::price_of(2), 3);
    CHECK_EQ(run::price_of(3), 6);
    CHECK_EQ(run::price_of(4), 10);
}

TEST(Count_OnTheWire) {
    run::Fates fates{.visit = 200, .all = {}};
    for (rep::PeerId p = 0; p < rep::kMaxPeers; p++) fates.all.add({p, u8(p * 3 + 1), u8(p)});
    std::vector<u8> bytes;
    encode(fates, bytes);
    CHECK_EQ(bytes.size(), size_t(14));
    CHECK(run::decode_fates(bytes) == fates);
    for (size_t cut = 0; cut < bytes.size(); cut++) CHECK(!run::decode_fates(Bytes(bytes.data(), cut)));
    bytes[2] = rep::kMaxPeers;  // nobody
    CHECK(!run::decode_fates(bytes));
    bytes[2] = 1;  // twice
    CHECK(!run::decode_fates(bytes));
    net::Random random(7);
    for (int i = 0; i < 20000; i++) {
        std::vector<u8> any(size_t(random.below(20)));
        for (u8& b : any) b = u8(random.below(random.chance(0.5) ? 5 : 256));
        if (const auto read = run::decode_fates(any)) {
            std::vector<u8> again;
            encode(*read, again);
            CHECK(again == any);
        }
    }
}

TEST(Count_TenTwentyThirtyOut) {
    Party p(3, 201);
    into_a_level(p);
    Game& g = p[1].game;
    for (int death = 1; death <= 3; death++) {
        g.die();
        const double died = p.net.now;
        p.run(0.4);
        const run::Death now = p[1].core.death();
        CHECK(now.dead && !now.out && now.number == death && now.of == 3);
        CHECK_IN_RANGE(now.back_in, death * 10 - 0.5, death * 10 - 0.3);
        CHECK_EQ(int(fate(p, 1).deaths), death);
        REQUIRE(p.until(40, [&] { return !g.dead; }));
        CHECK_IN_RANGE(p.net.now - died, death * 10 - 0.05, death * 10 + 0.2);
        REQUIRE(p.until(3, [&] { return g.in_control(); }));
        p.run(0.5);
    }
    CHECK(!p[1].core.watching(1) && !p[0].core.watching(1));
    const size_t tubes = g.tubes.size();
    g.die();
    p.run(1);
    is_out(p, 1);
    for (const int other : {0, 2}) CHECK(p[other].game.titles.back() == "Out until the next level" && p[other].game.said.back() == "Player 1");
    CHECK(p[1].game.said.empty());
    p.run(300);
    is_out(p, 1);
    CHECK(g.tubes.size() == tubes && g.revivals == 3 && p.host().core.run_view().phase == Phase::Playing);
    CHECK_EQ(p[1].core.deaths(), 4);
    // The others count for themselves.
    dies_for(p, 2, 10);
    CHECK_EQ(p[0].core.deaths(), 0);
    p.check_no_mistakes();
}

TEST(Count_TheHostsChoice) {
    for (const Respawns rules : {Respawns::None, Respawns::Strict}) {
        for (const int who : {0, 1}) {
            Party p(2, 202);
            into_a_level(p, rules);
            p.run(0.5);
            for (int i = 0; i < 2; i++) CHECK(p[i].game.read_of_respawns == std::vector<std::string>{run::word_for(rules)});
            if (rules == Respawns::Strict) {
                dies_for(p, who, 10);
                p.run(2);
                REQUIRE(p[who].game.in_control());
            }
            // What he chooses now is for the next level: whoever is here has what he had.
            p.host().game.rules.respawns = Respawns::Relaxed;
            p.run(0.5);
            p[who].game.die();
            p.run(120);
            is_out(p, who);
            CHECK_EQ(p[who].core.death().number, rules == Respawns::Strict ? 2 : 1);
            into_the_next_level(p, 1);
            p.run(0.5);
            CHECK(!p[who].game.dead && p[who].core.deaths() == 0);
            for (int i = 0; i < 2; i++) CHECK((p[i].game.read_of_respawns == std::vector<std::string>{run::word_for(rules), "relaxed"}));
            dies_for(p, who, 10);
            CHECK_EQ(p[who].core.death().number, 1);
            p.check_no_mistakes();
        }
    }
}

TEST(Count_OutsideOfLevelsAlwaysTen) {
    for (const std::string& where : {kHub, kDuney, kRange}) {
        Party p(2, 203);
        p.host().game.rules.respawns = Respawns::None;
        p.open_with_everybody();
        REQUIRE(p.until(20, [&] { return p.all_ready(); }));
        p.host().game.press_menu(where);
        p.run(1);
        REQUIRE(p.until(20, [&] { return p.host().game.scene == where && p.all_ready(); }));
        for (int death = 0; death < 5; death++) {
            dies_for(p, death % 2, 10);
            CHECK(p[death % 2].core.deaths() == 0 && p[death % 2].core.death().number == 0);
            REQUIRE(p.until(3, [&] { return p.all_ready(); }));
        }
        CHECK(p[1].game.read_of_respawns.empty());
        p.check_no_mistakes();
    }
}

/// He has joined out of a level of his own while the host is at the results, and waits there for the next one. That level is none of the host's: nobody counts
/// what happens in it, and nobody is there whom he could watch.
TEST(Count_WhoWaitsInALevelOfHisOwn) {
    for (const Respawns rules : {Respawns::None, Respawns::Strict, Respawns::Relaxed})
        for (const bool was_with_him : {false, true}) {
            Party p(3, 212);
            if (was_with_him) {
                // How the last level of the host's went for him says nothing about this one.
                into_a_level(p, rules);
                p[1].game.die();
                p.run(1);
                p.leave(1);
                p.host().game.walk_to_exit(), p[2].game.walk_to_exit();
                p.run(0.3);
                p.host().game.pull_exit(to_level(1));
            } else {
                p.host().game.rules.respawns = rules;
                p.open_session();
                p.join(2);
                REQUIRE(p.until(20, [&] { return p[2].in_world(); }));
                p.host().game.start_run(new_run(p.random, true));
                p.run(2);
                REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.host().game.in_control() && p[2].in_world() && p[2].game.in_control(); }));
                p.host().game.walk_to_exit(), p[2].game.walk_to_exit();
                p.run(0.3);
                p.host().game.pull_exit(to_level(1));
            }
            REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Scoreboard && p[1].game.in_control(); }));
            p[1].game.start_run(new_run(p.random, true));
            REQUIRE(p.until(60, [&] { return p[1].game.kind() == Kind::Facility && p[1].game.in_control(); }));
            p.join(1);
            REQUIRE(p.until(10, [&] { return p[1].core.step() == Step::Wait; }));
            for (int death = 0; death < 5; death++) {
                dies_for(p, 1, 10);
                CHECK(p[1].core.deaths() == 0 && p[1].core.death().number == 0);
            }
            CHECK(p[1].game.kind() == Kind::Facility && p[1].core.step() == Step::Wait);
            p.host().game.press(Game::Button::Continue);
            REQUIRE_MSG(p.until(90, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }), "%s", p.describe().c_str());
            CHECK(!p[1].game.dead && p[1].core.deaths() == 0 && fate(p, 1).deaths == 0);
            p.check_no_mistakes();
        }
}

/// He is out, his connection is gone, and meanwhile the others are two levels further. When he is back the host is at the results: nobody is left in the level in
/// which he lies there, and he gets up in it and waits for the next one like whoever was alive when he was cut off.
TEST(Back_OutInALevelThatIsLongOver) {
    for (const Respawns rules : {Respawns::None, Respawns::Strict}) {
        Party p(3, 213);
        into_a_level(p, rules);
        if (rules == Respawns::Strict) dies_for(p, 1, 10);
        p[1].game.die();
        p.run(8);
        p.lose(1, 0.1, true);
        p.run(1);
        REQUIRE(p[1].core.death().out);
        for (int level = 1; level <= 2; level++) {
            p.host().game.walk_to_exit(), p[2].game.walk_to_exit();
            p.run(0.3);
            p.host().game.pull_exit(to_level(level));
            REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Scoreboard && p[2].game.kind() == Kind::Scoreboard && p[2].in_world(); }));
            p.run(1);
            if (level == 2) break;
            p.host().game.press(Game::Button::Continue);
            REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.host().game.in_control() && p[2].in_world() && p[2].game.in_control(); }));
        }
        CHECK(p[1].core.death().out);  // as long as he waits for his host he watches
        p.join(1);
        REQUIRE(p.until(10, [&] { return p[1].core.step() == Step::Wait; }));
        REQUIRE_MSG(p.until(6, [&] { return p[1].game.in_control(); }), "%s", p.describe().c_str());
        CHECK(p[1].game.said.back() == "The level is over. You are up again.");
        dies_for(p, 1, 10);
        p.host().game.press(Game::Button::Continue);
        REQUIRE_MSG(p.until(90, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }), "%s", p.describe().c_str());
        CHECK(!p[1].game.dead && p[1].core.deaths() == 0 && fate(p, 1).deaths == 0);
        p.check_no_mistakes();
    }
}

/// The host has given him up, and his machine is just being let in again when he dies. His network can come and go in that moment. The run of the others does not end for him, and he gets up
/// as after any other death; if he does not get back in he comes home like whoever is alive.
TEST(Back_WhoDiesBetweenTwoSessions) {
    for (const Respawns rules : {Respawns::Relaxed, Respawns::None})
        for (const double gone_again : {0.0, 0.6, 3.0, 20.0, 90.0}) {
            RealParty p(3, 219);
            into_a_level(p, rules);
            p.run(2);
            p.lose(1, 0.1, true);
            REQUIRE(p.until(90, [&] { return p.state(1) == mod::session::State::Reconnecting; }));
            if (gone_again > 0) p.outage(1, gone_again);
            p[1].game.die();
            bool results = false;
            p.each_frame = [&] { results |= p[1].game.kind() == Kind::Scoreboard; };
            if (gone_again > 60) {
                REQUIRE_MSG(p.until(90, [&] { return p[1].game.kind() == Kind::Hub && p[1].game.in_control(); }), "he does not come home:%s", p.describe().c_str());
                CHECK_MSG(!results, "%d, %.1f s: he is at the results", int(rules), gone_again);
                p.each_frame = nullptr;
                continue;
            }
            // He comes into the level anew, and the death counts there.
            REQUIRE_MSG(p.until(60, [&] { return results || (p[1].in_world() && fate(p, 1).deaths == 1 && !p[1].game.loading()); }), "%d, %.1f s: nobody has heard of it:%s", int(rules), gone_again, p.describe().c_str());
            CHECK_MSG(!results, "%d, %.1f s: he is at the results", int(rules), gone_again);
            if (rules == Respawns::None) {
                p.run(2);
                is_out(p, 1);
            } else {
                REQUIRE_MSG(p.until(30, [&] { return p[1].game.in_control() && p[1].in_world(); }), "%.1f s: he does not get up:%s", gone_again, p.describe().c_str());
            }
            CHECK(!results);
            p.each_frame = nullptr;
            p.check_no_mistakes();
        }
}

/// He joins out of a level of his own and dies in it before he has heard where the host is. That it is none of the host's he knows by himself.
TEST(Count_BeforeHeHearsWhereTheHostIs) {
    for (const Respawns rules : {Respawns::None, Respawns::Relaxed}) {
        Party p(3, 214);
        p.set_line(1, 0.12, 0, 0);
        into_a_level(p, rules);
        p.leave(1);
        REQUIRE(p.until(60, [&] { return p[1].game.kind() == Kind::Hub && p[1].game.in_control(); }));
        p[1].game.start_run(new_run(p.random, true));
        REQUIRE(p.until(60, [&] { return p[1].game.kind() == Kind::Facility && p[1].game.in_control(); }));
        p.host().game.walk_to_exit(), p[2].game.walk_to_exit();
        p.run(0.3);
        p.host().game.pull_exit(to_level(1));
        REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Scoreboard && !p.host().game.loading(); }));
        p.join(1);
        p.run(0.03);
        REQUIRE(p[1].in_session() && p[1].registry->world() == 0);
        const size_t read = p[1].game.said.size();
        dies_for(p, 1, 10);
        p.run(1);
        CHECK(p[1].core.step() == Step::Wait && p[1].core.deaths() == 0 && p[1].core.death().number == 0);
        CHECK_MSG(p[1].game.said.size() == read, "he reads: %s", p[1].game.said.empty() ? "-" : p[1].game.said.back().c_str());
        p.check_no_mistakes();
    }
}

/// He has died for the third time and lies there for thirty seconds, his connection is gone, and when he is back the host is at the results of a later level: nobody
/// lies for longer than ten seconds in a level that is over.
TEST(Back_HisThirtySecondsInALevelThatIsOver) {
    Party p(3, 215);
    into_a_level(p, Respawns::Relaxed);
    for (const double wait : {10.0, 20.0}) {
        dies_for(p, 1, wait);
        REQUIRE(p.until(3, [&] { return p[1].game.in_control(); }));
    }
    p[1].game.die();
    const double died = p.net.now;
    p.run(0.5);
    REQUIRE(p[1].core.death().number == 3 && !p[1].core.death().out);
    p.lose(1, 0.1, true);
    for (int level = 1; level <= 2; level++) {
        p.host().game.walk_to_exit(), p[2].game.walk_to_exit();
        p.run(0.3);
        p.host().game.pull_exit(to_level(level));
        REQUIRE(p.until(20, [&] { return p.host().game.kind() == Kind::Scoreboard && p[2].game.kind() == Kind::Scoreboard && p[2].in_world(); }));
        if (level == 2) break;
        p.run(1);
        p.host().game.press(Game::Button::Continue);
        REQUIRE(p.until(20, [&] { return p.host().game.kind() == Kind::Facility && p.host().game.in_control() && p[2].in_world() && p[2].game.in_control(); }));
    }
    p.join(1);
    REQUIRE(p.until(10, [&] { return p[1].core.step() == Step::Wait; }));
    CHECK_IN_RANGE(p.net.now - died, 11, 28);
    REQUIRE(p.until(1, [&] { return !p[1].game.dead; }));
    p.run(1);
    CHECK(p[1].game.kind() == Kind::Facility && p[1].core.step() == Step::Wait);
    p.check_no_mistakes();
}

TEST(Count_TheNextLevelFromNothing) {
    Party p(2, 204);
    into_a_level(p);
    for (int level = 1; level <= 2; level++) {
        for (int death = 1; death <= 2; death++) {
            dies_for(p, 1, death * 10);
            REQUIRE(p.until(3, [&] { return p.all_ready(); }));
            CHECK_EQ(p[1].core.deaths(), death);
        }
        CHECK_EQ(int(fate(p, 1).deaths), 2);
        into_the_next_level(p, level);
        p.run(0.5);
        CHECK(p[1].core.deaths() == 0 && fate(p, 1).deaths == 0);
        CHECK_EQ(p[1].game.read_of_respawns.size(), size_t(1));  // it is the same as in the last one
    }
    p.check_no_mistakes();
}

/// The next level opens so late for him that he has come out of a tube before, and dies before he is in the host's world. It is his first death there, and not one
/// more of the last level.
TEST(Count_BeforeTheWorldIsOpen) {
    for (const Respawns rules : {Respawns::Strict, Respawns::Relaxed}) {
        Party p(3, 213);
        into_a_level(p, rules);
        const int first = rules == Respawns::Strict ? 1 : 3;
        for (int death = 1; death <= first; death++) {
            dies_for(p, 1, death * 10);
            REQUIRE(p.until(3, [&] { return p.all_ready(); }));
        }
        CHECK_EQ(p[1].core.deaths(), first);
        // On to the next level.
        for (int i = 0; i < 3; i++) p[i].game.walk_to_exit();
        p.run(0.3);
        p[0].game.pull_exit(to_level(1));
        REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Scoreboard && p.all_together(); }));
        p.run(1);
        p[1].game.pace.load = 0.5;
        p.host().game.press(Game::Button::Continue);
        REQUIRE(p.until(60, [&] { return p[1].game.kind() == Kind::Facility && p[1].game.level == LevelState::Built; }));
        p.net.outage(1, 45);
        REQUIRE_MSG(p.until(50, [&] { return p[1].game.level == LevelState::Playing && p[1].game.in_control(); }), "%s", p.describe().c_str());
        p[1].game.die();
        p.run(1);
        CHECK_EQ(p[1].core.death().number, 1);
        CHECK(!p[1].core.death().out);
        p.run(60);
        CHECK(!p[1].game.dead);
    }
}

/// In a run of a single level, and in the last one of the campaign, there is no next level that he could wait for.
TEST(Count_NoNextLevel) {
    const std::string over = "until the run ends";
    for (const int stage : {-1, 5, 4}) {  // -1: a single one
        Party p(3, 212);
        p.host().game.rules.respawns = Respawns::None;
        p.open_with_everybody();
        REQUIRE(p.until(20, [&] { return p.all_ready(); }));
        scene::RunInfo run = new_run(p.random, stage >= 0);
        run.stage.stage = std::max(stage, 0);
        p.host().game.start_run(run);
        p.run(2);
        REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }), "%s", p.describe().c_str());
        p.run(0.5);
        const std::string until = stage == 4 ? "until the next level" : over;
        for (int i = 0; i < 3; i++) CHECK_EQ(p[i].game.told_of_respawns, "Whoever dies is out " + until + ".");
        p[1].game.die();
        p.run(1);
        is_out(p, 1, until);
        CHECK_EQ(p[0].game.titles.back(), "Out " + until);
        p[0].game.die();
        p.run(1);
        is_out(p, 0, until);
        CHECK_EQ(p[2].game.titles.back(), "Out " + until);
        for (int i = 0; i < 2; i++) {
            const std::string sign = scene::Sign{.death = p[i].core.death()}.text();
            CHECK_MSG(sign.find(until) != std::string::npos && sign.find(until == over ? "next level" : over) == std::string::npos, "%s", sign.c_str());
        }
        p.check_no_mistakes();
    }
}

/// Also a level that the same run comes to twice, because it begins anew.
TEST(Count_TheSameLevelOnceMore) {
    Party p(2, 205);
    into_a_level(p, Respawns::Strict);
    dies_for(p, 1, 10);
    REQUIRE(p.until(3, [&] { return p.all_ready(); }));
    for (int i = 0; i < 2; i++) p[i].game.die();
    REQUIRE(p.until(30, [&] { return p.host().game.kind() == Kind::Scoreboard && p.all_together(); }));
    p.run(1);
    p.host().game.press(Game::Button::Restart);
    REQUIRE(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
    CHECK_EQ(p[1].core.deaths(), 0);
    dies_for(p, 1, 10);
    // And the game loads it again by itself, with everybody in it.
    p.run(3);
    p.host().game.raw_reload();
    p.run(1);
    REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }), "%s", p.describe().c_str());
    CHECK_EQ(p[1].core.deaths(), 0);
    dies_for(p, 1, 10);
}

/// Whoever leaves and comes back goes on where he was: by the number of his headset, and not by the one that the session gives him.
TEST(Count_HeComesBack) {
    std::map<int, u64> headsets{{1, 101}, {2, 102}};
    Party p(3, 206);
    p.host().game.knows_headset = [&](rep::PeerId peer) { return peer == 0 ? u64(100) : headsets[peer]; };
    into_a_level(p);
    for (int death = 1; death <= 2; death++) {
        dies_for(p, 1, death * 10);
        REQUIRE(p.until(3, [&] { return p.all_ready(); }));
    }
    // He leaves, and starts his game anew: only the host still knows of it. After more than five minutes, too.
    p.leave(1);
    p.run(400);
    p.restart(1);
    p[1].game.continue_game();
    REQUIRE(p.until(20, [&] { return p[1].game.in_control(); }));
    p.join(1);
    REQUIRE_MSG(p.until(60, [&] { return p[1].in_session() && p.all_ready(); }), "%s", p.describe().c_str());
    p.run(0.5);
    CHECK_EQ(p[1].core.deaths(), 2);
    dies_for(p, 1, 30);
    CHECK_EQ(p[1].core.death().number, 3);
    REQUIRE(p.until(3, [&] { return p.all_ready(); }));
    // Somebody else gets his number. He has not died here.
    p.leave(1);
    p.run(5);
    headsets[1] = 777;
    p.restart(1);
    p[1].game.continue_game();
    REQUIRE(p.until(20, [&] { return p[1].game.in_control(); }));
    p.join(1);
    REQUIRE(p.until(60, [&] { return p[1].in_session() && p.all_ready(); }));
    p.run(0.5);
    CHECK_EQ(p[1].core.deaths(), 0);
    dies_for(p, 1, 10);
    // And he himself comes back with another number.
    p.leave(1), p.leave(2);
    p.run(3);
    std::swap(headsets[1], headsets[2]);
    headsets[2] = 101;
    p.restart(2);
    p[2].game.continue_game();
    REQUIRE(p.until(20, [&] { return p[2].game.in_control(); }));
    p.join(2);
    REQUIRE(p.until(60, [&] { return p[2].in_session() && p.all_ready(); }));
    p.run(0.5);
    CHECK_EQ(p[2].core.deaths(), 3);
    p.check_no_mistakes();
}

/// He dies while nothing gets out of his headset any more, and is up again before he is back in the game.
TEST(Count_ADeathThatTheHostNeverHeardOf) {
    Party p(2, 207);
    into_a_level(p);
    dies_for(p, 1, 10);
    REQUIRE(p.until(3, [&] { return p.all_ready(); }));
    p.run(1);
    p.net.outage(1, 40);
    p[1].game.die();
    p.run(25);
    CHECK(p[1].game.in_control() && p[1].core.deaths() == 2);
    CHECK_EQ(int(fate(p, 1).deaths), 1);
    p.lose(1, 0.1, true);
    p.run(3);
    CHECK_EQ(p[1].core.deaths(), 2);
    p.join(1);
    REQUIRE_MSG(p.until(60, [&] { return p[1].in_session() && p.all_ready(); }), "%s", p.describe().c_str());
    p.run(0.5);
    CHECK(p[1].core.deaths() == 2 && fate(p, 1).deaths == 2);  // the host knows now too
    dies_for(p, 1, 30);
    p.check_no_mistakes();
}

/// A friend has put a card into his open bag in the moment in which he died. It reaches him when his have fallen, and the others need it too: so he is looked through again and
/// again for as long as he is out, and not for a moment longer.
TEST(Cards_ThatComeAfterwards) {
    for (const int who : {0, 1}) {
        Party p(3, 212);
        into_a_level(p, Respawns::None);
        Game& g = p[who].game;
        p.run(3);
        CHECK_EQ(g.cards_left, 0);
        g.die();
        REQUIRE(p.until(5, [&] { return g.cards_left == 1; }));
        CHECK(p.until(1.2, [&] { return g.cards_left == 2; }));
        p.run(10);
        CHECK_IN_RANGE(g.cards_left, 10, 13);
        CHECK(p[who].core.haunts());
        // The level is over: what he has on him in the next one is his.
        p[2].game.walk_to_exit();
        p.run(0.2);
        p[2].game.pull_exit(to_level(1));
        REQUIRE(p.until(60, [&] { return !p[who].core.death().out && g.kind() == Kind::Scoreboard; }));
        const int fallen = g.cards_left;
        p.run(5);
        CHECK_EQ(g.cards_left, fallen);
    }
}

/// He is out by a death in a gap of the network. If his cards fell in it, they would lie on his machine alone, and be gone for everybody when the connection is
/// lost before the gap ends. He stays where he has died until they can fall: a closed door would let him through, and they would lie behind it.
TEST(Cards_NotInAGap) {
    for (const bool lost : {false, true})
        for (const double latency : {0.03, 0.1}) {
            Party p(3, 210);
            p.set_line(1, latency, 0.02, 0.05);
            into_a_level(p, Respawns::Strict);
            dies_for(p, 1, 10);
            REQUIRE(p.until(3, [&] { return p.all_ready(); }));
            p.run(1);
            Game& g = p[1].game;
            CHECK_EQ(g.cards_left, 0);
            p.net.outage(1, lost ? 90 : 20);
            g.die();
            p.run(15);
            CHECK(p[1].core.death().out && fate(p, 1).deaths == 1);
            CHECK_MSG(g.cards_left == 0, "his cards have fallen where nobody hears of it");
            CHECK(!p[1].core.haunts());
            if (!lost) {
                REQUIRE_MSG(p.until(10, [&] { return g.cards_left > 0; }), "%s", p.describe().c_str());
                CHECK_EQ(int(fate(p, 1).deaths), 2);
                p.run(1);
            } else {
                p.lose(1, 0.1, true);
                p.run(3);
                CHECK(p[1].core.death().out && p[1].core.haunts() && g.cards_left == 0);  // without a game he may walk about, and keeps them
                p.join(1);
                REQUIRE_MSG(p.until(60, [&] { return p[1].in_world() && p[1].core.haunts() && g.laid_down == 1; }), "%s", p.describe().c_str());
                p.run(1);
                CHECK_EQ(int(fate(p, 1).deaths), 2);
            }
            CHECK(p[1].core.haunts() && p.host().core.watching(1));
            CHECK(g.cards_left > 0);
            p.check_no_mistakes();
        }
}

/// The host has never heard of the death that has put him out. He knows it himself, and does not come out of a tube first to be laid down a moment later.
TEST(Back_OutByADeathThatTheHostNeverHeardOf) {
    for (double latency = 0.01; latency < 0.3; latency += 0.02) {
        Party p(3, 211);
        p.set_line(1, latency, 0.02, 0.05);
        into_a_level(p, Respawns::None);
        p.run(1);
        Game& g = p[1].game;
        p.net.outage(1, 90);
        g.die();
        p.run(5);
        p.lose(1, 0.1, true);
        p.run(3);
        p.join(1);
        int alive = 0;
        p.each_frame = [&] {
            for (const int i : {0, 2})
                if (const Life seen = p[i].game.life_of(1); seen == Life::Arriving || seen == Life::Alive) alive++;
        };
        REQUIRE_MSG(p.until(60, [&] { return p[1].in_world() && p[1].core.haunts() && g.laid_down == 1; }), "%s", p.describe().c_str());
        p.run(2);
        p.each_frame = {};
        CHECK_MSG(std::none_of(g.tubes.begin(), g.tubes.end(), [&](const auto& use) { return use.visit == g.visit; }), "%.2f s away: he has come out of a tube", latency);
        CHECK_MSG(alive == 0, "%.2f s away: he was seen alive for %d frames", latency, alive);
        CHECK(p.host().core.watching(1) && fate(p, 1).deaths == 1);
        p.check_no_mistakes();
    }
}

TEST(Count_NobodyCountsTwice) {
    for (const double latency : {0.02, 0.06}) {
        Party p(3, 208);
        for (int i = 1; i < 3; i++) p.set_line(i, latency, 0.02, 0.1);
        into_a_level(p);
        int most[3] = {};
        p.each_frame = [&] {
            for (int who = 0; who < 3; who++)
                for (int i = 0; i < 3; i++) {
                    const int now = who == i ? p[i].core.deaths() : int(fate(p, who).deaths);
                    CHECK_MSG(now <= most[who], "%d has died %d times, and %d of them are known to %d", who, most[who], now, i);
                }
        };
        for (int round = 1; round <= 3; round++) {
            for (const int who : {1, 0}) {  // the third one stays up
                most[who]++;
                p[who].game.die();
                p.run(2.5);
            }
            REQUIRE_MSG(p.until(40, [&] { return p.all_ready(); }), "round %d: %s", round, p.describe().c_str());
            p.run(0.5);
            for (int who = 0; who < 3; who++) CHECK_EQ(int(fate(p, who).deaths), who < 2 ? round : 0);
        }
        p.check_no_mistakes();
    }
}

/// "scene" is switched off and on again, and the host closes his game and opens it again: it is still the same level.
TEST(Count_TheSameLevelInANewWorld) {
    Party p(2, 209);
    into_a_level(p);
    for (const int who : {0, 1}) {
        dies_for(p, who, 10);
        REQUIRE(p.until(3, [&] { return p.all_ready(); }));
    }
    for (const int who : {1, 0}) {
        p.switch_off(who);
        p.run(1);
        p.switch_on(who);
        REQUIRE(p.until(60, [&] { return p.all_ready(); }));
        p.run(0.5);
        for (int i = 0; i < 2; i++) CHECK_MSG(p[i].core.deaths() == 1 && fate(p, i).deaths == 1, "after %d had it off, %d has %d", who, i, p[i].core.deaths());
    }
    p.leave(0);
    p.run(1);
    p.open_session();
    p.join(1);
    REQUIRE(p.until(60, [&] { return p[1].in_session() && p.all_ready() && p.host().game.kind() == Kind::Facility; }));
    p.run(0.5);
    for (int i = 0; i < 2; i++) CHECK(p[i].core.deaths() == 1 && fate(p, i).deaths == 1);
    dies_for(p, 0, 20);
}

/// It hangs before his head, so he cannot turn to what stands beside it. The game breaks no line of it.
TEST(Sign_FitsOnItsBoard) {
    using scene::Sign;
    const std::vector<std::string> names[] = {{"Anna"}, {"Anna", "Ben", "Cem"}, {std::string(32, 'W')}, {std::string(32, 'n'), "Ben"}, {"محمد 7", "佐藤 さくら", "Дмитрий Александрович Жуков"}, {"မေသူ မြတ်"}};
    const auto look = [](const Sign& sign) {
        const std::string text = sign.text();
        float height = 0;
        for (const Sign::Line& line : sign.lines()) {
            const float width = panel::width(line.text, line.size) + panel::width(line.aside, Sign::kFine);
            CHECK_MSG(width <= 202, "%.0f units wide: %s %s", double(width), line.text.c_str(), line.aside.c_str());
            CHECK_MSG(line.size >= 12.7f, "%s", line.text.c_str());
            CHECK(!line.text.empty() && text.find(line.text) != std::string::npos);
            height += 1.3f * line.size;
        }
        CHECK_IN_RANGE(sign.height(), height, height + 0.1f);
        CHECK_MSG(height < 125, "%.0f units high:\n%s", double(height), text.c_str());
    };
    for (const std::vector<std::string>& up : names)
        for (const bool host : {false, true}) {
            for (int number = 0; number <= 3; number++) {
                Sign sign{.death = {.dead = true, .back_in = 29.5, .number = number, .of = 3}, .price = -500 * number, .up = up, .watched = {}, .host = host};
                look(sign);
                sign.death.back_in = 0;
                sign.up.clear();
                look(sign);
            }
            for (const bool last : {false, true}) {
                Sign sign{.death = {.dead = true, .back_in = run::kNever, .number = 7, .of = 3, .out = true, .last = last}, .price = -3500, .up = {}, .watched = up[0], .host = host};
                look(sign);
                CHECK(sign.text().find(up[0].substr(0, 4)) != std::string::npos);
            }
        }
}

TEST(Sign_WhatHeReads) {
    scene::Sign sign;
    CHECK(!sign.there());
    sign.death = {.dead = true, .back_in = 19.2, .stock = false, .number = 2, .of = 3, .out = false};
    sign.up = {"An<b>na", "Ben"};
    sign.price = -1000;
    CHECK_EQ(sign.text(), "YOU DIED <size=40%>(2 of 3)</size>\n<size=50%>Back in 20   -1000 points</size>\n<size=50%>Still up: An‹b>na, Ben</size>");
    sign.death.number = 3;
    CHECK_EQ(sign.text(), "YOU DIED <size=40%>(3 of 3)</size>\n<size=50%>Back in 20   -1000 points</size>\n<size=50%>The next time you are out</size>");
    const scene::Sign before = sign;
    sign.death.back_in = 19.0;
    CHECK(!(sign == before) && sign.seconds() == 19);
    sign.death = {.dead = true, .back_in = 4, .stock = false, .number = 0, .of = 3, .out = false};  // in the hub
    sign.price = 0;
    CHECK_EQ(sign.text(), "YOU DIED\n<size=50%>Back in 4</size>\n<size=50%>Still up: An‹b>na, Ben</size>");
    sign.up = {"\u05D0\u05D1", "Ben"};  // one from the right keeps to itself, and the list begins with him
    CHECK_EQ(sign.text(), "YOU DIED\n<size=50%>Back in 4</size>\n<size=50%>Still up: \u2068\u05D0\u05D1\u2069, Ben</size>");
    sign.up.clear();
    sign.death.back_in = 0;
    CHECK_EQ(sign.text(), "YOU DIED\n<size=50%>Up you get</size>\n<size=50%>The others are on their way</size>");
    sign.death = {.dead = true, .back_in = run::kNever, .stock = false, .number = 4, .of = 3, .out = true};
    sign.price = -2000;
    CHECK_EQ(sign.text(), "YOU ARE OUT\n<size=40%>until the next level   -2000 points</size>");
    sign.watched = "Anna";
    CHECK_EQ(sign.text(), "YOU ARE OUT\n<size=40%>until the next level   -2000 points</size>\n<size=50%>You watch Anna</size>\n<size=40%>B or Y: the next player</size>");
    sign.host = true;
    CHECK(sign.text().ends_with("\n<size=40%>You host: keep your headset on</size>"));
    sign.death.stock = true;
    CHECK(!sign.there());
}

// ---- lost, or everybody gets up

/// The last one who lives leaves, or is lost: whoever is dead gets up at once, and the run goes on.
TEST(Relief_TheLastOneGoes) {
    for (const bool lost : {false, true}) {
        Party p(3, 211);
        into_a_level(p, Respawns::Strict);
        dies_for(p, 1, 10);
        REQUIRE(p.until(3, [&] { return p.all_ready(); }));
        p[1].game.die();   // out
        p.host().game.die();  // back in ten seconds
        p.run(4);
        is_out(p, 1);
        if (lost) p.lose(2, 4, false);
        else p.leave(2);
        p.run(lost ? 3 : 0.02);
        CHECK(p.host().game.dead && p[1].game.dead);
        const double gone = p.net.now;
        REQUIRE(p.until(3, [&] { return !p.host().game.dead && !p[1].game.dead; }));
        CHECK(p.net.now - gone < (lost ? 1.5 : 0.5));
        REQUIRE(p.until(3, [&] { return p.host().game.in_control() && p[1].game.in_control(); }));
        for (int i = 0; i < 2; i++) CHECK(p[i].game.said.back() == "The last living player is gone. You are up again.");
        CHECK(!p[0].core.watching(1) && !p[1].core.watching(1) && p.host().core.run_view().phase == Phase::Playing);
        p.run(70);
        CHECK(p.host().game.lost_runs == 0 && p.host().core.run_view().phase == Phase::Playing);
        // The counts stay: his next death puts him out again.
        CHECK_EQ(p[1].core.deaths(), 2);
        p[1].game.die();
        p.run(60);
        is_out(p, 1);
        CHECK_EQ(p[1].core.death().number, 3);
        // And when the last one dies now it is lost.
        p.host().game.die();
        REQUIRE(p.until(5, [&] { return p.host().game.kind() == Kind::Scoreboard || p.host().game.loading(); }));
        CHECK_EQ(p.host().game.lost_runs, 1);
        p.check_no_mistakes();
    }
}

/// Whoever gets up again counts as up, also when the game does not listen at the first try.
TEST(Relief_TheSparedCountAsUp) {
    Party p(3, 212);
    into_a_level(p, Respawns::None);
    p[0].game.deaf = p[1].game.deaf = true;
    p[0].game.die(), p[1].game.die();
    p.run(3);
    p.leave(2);
    p.run(5);
    CHECK(p[0].game.dead && p[1].game.dead && p.host().core.run_view().phase == Phase::Playing);
    p[0].game.deaf = p[1].game.deaf = false;
    REQUIRE(p.until(5, [&] { return p[0].game.in_control() && p[1].game.in_control(); }));
    CHECK_EQ(p.host().game.lost_runs, 0);
}

/// With two players the host is alone then, and his next death is that of the game.
TEST(Relief_TheHostIsAloneThen) {
    Party p(2, 213);
    into_a_level(p, Respawns::None);
    p.host().game.die();
    p.run(3);
    p.leave(1);
    REQUIRE(p.until(5, [&] { return p.host().game.in_control(); }));
    p.run(5);
    CHECK_EQ(p.host().game.lost_runs, 0);
    CHECK_EQ(p.host().core.deaths(), 1);
    p.host().game.die();
    REQUIRE(p.until(5, [&] { return p.host().game.kind() == Kind::Scoreboard; }));
    CHECK_EQ(p.host().game.lost_runs, 1);
    p.check_no_mistakes();
}

/// He watches, and closes his game: there is nobody left whom he could watch.
TEST(Relief_TheHostEndsTheSession) {
    Party p(2, 219);
    into_a_level(p, Respawns::None);
    p.host().game.die();
    p.run(5);
    is_out(p, 0);
    p.leave(0);
    REQUIRE(p.until(3, [&] { return p.host().game.in_control(); }));
    CHECK(p.host().game.kind() == Kind::Facility && p.host().game.lost_runs == 0);
    p.check_no_mistakes();
}

TEST(Relief_NotWhenHeHasDied) {
    // The host has heard of his death, and then he goes.
    Party p(2, 214);
    into_a_level(p, Respawns::None);
    p.host().game.die();
    p.run(3);
    p[1].game.die();
    p.run(0.3);
    p.leave(1);
    REQUIRE(p.until(5, [&] { return p.host().game.kind() == Kind::Scoreboard; }));
    CHECK_EQ(p.host().game.lost_runs, 1);
}

/// Nobody has to come to the exit who only watches, and nobody waits for him.
TEST(Exit_NobodyWaitsForAWatcher) {
    for (const int who : {0, 1}) {
        Party p(2, 215);
        into_a_level(p, Respawns::None);
        p[who].game.pick_up(7);
        p[who].game.die();
        p.run(2);
        is_out(p, who);
        const double before = p.net.now;
        into_the_next_level(p, 1);
        CHECK(p.net.now - before < 25);
        CHECK(p[who].game.carried.count(7) && p[who].game.in_control());  // what he had comes along
        CHECK_EQ(p[who].game.lost_runs, 0);
        p.check_no_mistakes();
    }
}

/// Two to four players die, leave, sleep, lose the connection and come back in any order. Somebody is always up, or on his way, or the run is over; and
/// nobody is ever out longer than the level.
TEST(Relief_ByChance) {
    int lost = 0, reliefs = 0, outs = 0;
    for (u64 seed = 1; seed <= 60; seed++) {
        Party p(2 + int(seed % 3), 3000 + seed);
        const Respawns rules = Respawns(seed % 3 == 0 ? 0 : seed % 3 == 1 ? 1 : 2);
        into_a_level(p, rules);
        std::map<int, double> away, asleep;
        bool over = false;
        double nobody = 0;
        for (int step = 0; step < 40 && !over; step++) {
            const int who = p.random.below(p.size());
            Machine& m = p[who];
            const int what = p.random.below(10);
            if (what < 5 && m.in_world() && m.game.in_control()) {
                m.game.die();
            } else if (what < 7 && who > 0 && m.in_session()) {
                p.random.chance(0.5) ? p.leave(who) : p.lose(who, 3, true);
                away[who] = p.net.now + 2 + p.random.below(20);
            } else if (what == 7 && who > 0 && m.in_session() && !m.asleep) {
                const double nap = 3 + p.random.below(40);
                p.put_to_sleep(who, nap);
                asleep[who] = p.net.now + nap;
            }
            const double until = p.net.now + 0.2 + p.random.unit() * 12;
            while (p.net.now < until && !over) {
                p.step(p.frame);
                for (auto& [i, at] : asleep)
                    if (p[i].asleep && p.net.now >= at) p[i].asleep = false;
                for (auto& [i, at] : away)
                    if (!p[i].in_session() && p.net.now >= at && !p[i].game.loading() && p[i].game.kind() != Kind::Scoreboard && (p[i].game.dead || p[i].game.in_control())) p.join(i);
                over = p.host().core.run_view().phase == Phase::Over || p.host().game.kind() != Kind::Facility || p.host().game.loading();
                bool up = false;
                for (int i = 0; i < p.size(); i++) {
                    // As the host knows it: whose headset goes off in the frame of his death is up for him.
                    const rep::PeerId peer = rep::PeerId(i);
                    up |= i == 0 ? !p[0].game.dead : p.host().registry->phase(peer) != rep::PeerPhase::Absent && p.host().game.life_of(peer) != Life::Dead;
                }
                nobody = up || over ? 0 : nobody + p.frame;
                REQUIRE_MSG(nobody < 1.5, "seed %d, step %d: nobody is up, and nobody says that it is over%s", int(seed), step, p.describe().c_str());
                for (int i = 0; i < p.size(); i++) outs += p[i].core.death().out;
            }
        }
        p.run(1);
        lost += p.host().game.lost_runs;
        for (int i = 0; i < p.size(); i++)
            reliefs += int(std::count(p[i].game.said.begin(), p[i].game.said.end(), "The last living player is gone. You are up again."));
        p.check_no_mistakes();
    }
    CHECK_MSG(lost > 20 && reliefs > 10 && outs > 1000, "%d lost, %d got up again, %d frames of somebody who is out", lost, reliefs, outs);
}

// ---- what the others see

/// The tube of somebody else begins to work in time after 20 and 30 seconds as after 10, and never for one who is out.
TEST(Birth_AfterTwentyAndThirtySeconds) {
    Party p(3, 216);
    into_a_level(p);
    p.run(1);
    for (const int who : {1, 0}) {
        const rep::PeerId peer = rep::PeerId(who);
        Machine& other = p[1 - who];
        for (int death = 1; death <= 3; death++) {
            p[who].game.die();
            const double died = p.net.now;
            REQUIRE(p.until(40, [&] { return other.core.birth(peer).has_value(); }));
            CHECK_IN_RANGE(p.net.now - died, death * 10 - 1.4, death * 10 - 0.9);
            REQUIRE(p.until(5, [&] { return p[who].game.in_control(); }));
            p.run(1);
            CHECK(!other.core.birth(peer));
        }
        if (who == 0) break;
        p[who].game.die();
        bool seen = false;
        p.each_frame = [&] { seen |= other.core.birth(peer).has_value(); };
        p.run(60);
        p.each_frame = nullptr;
        CHECK(!seen);
    }
}

/// Two guests come out of the host's tube, because there is no room for more. One of them is out: the tube works for the other one all the same.
TEST(Birth_OfWhoSharesATubeWithAWatcher) {
    Party p(3, 218);
    p.host().game.room = [](const Pose&) { return false; };
    into_a_level(p, Respawns::Strict);
    p.run(1);
    dies_for(p, 1, 10);
    p.run(1);
    p[1].game.die();
    p.run(1);
    is_out(p, 1);
    p[2].game.die();
    REQUIRE_MSG(p.until(10, [&] { return p.host().core.birth(2).has_value(); }), "nobody sees him come");
    CHECK(p[2].game.dead);
    REQUIRE(p.until(5, [&] { return p[2].game.in_control(); }));
}

/// After a relief nobody knows before when he comes: his tube works when he is in it.
TEST(Birth_AfterARelief) {
    Party p(3, 217);
    into_a_level(p, Respawns::None);
    p[0].game.die(), p[1].game.die();
    p.run(3);
    bool early = false, seen = false;
    p.each_frame = [&] {
        const auto birth = p[0].core.birth(1);
        early |= birth && !p[1].game.in_tube() && birth->out > 0.05f && p[1].game.dead;
        seen |= birth.has_value();
    };
    p.leave(2);
    REQUIRE(p.until(5, [&] { return p[0].game.in_control() && p[1].game.in_control(); }));
    p.run(1);
    CHECK(seen && !early);
}
