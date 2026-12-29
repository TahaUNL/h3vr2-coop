// A run that goes on another day: what everybody has then, for how many the level is, who is fetched and who is not, and when it is over.
#include <algorithm>

#include "real_party.hpp"

using namespace made_up;
using Step = scene::Journey::Step;

namespace {

run::Exit to_level(int stage) { return {.to_hub = false, .stage = {0, stage}}; }
constexpr run::Exit kToHub{.to_hub = true};

/// Everybody has his own things, and they have to be in one place at every moment.
struct Days : Party {
    explicit Days(int machines, u64 seed) : Party(machines, seed) {
        lookout = true;
        for (auto& m : all) m->game.gives_sets = true;
        each_frame = [this] {
            for (auto& m : all) judge(*m);
        };
    }
    static void judge(Machine& m) {
        if (m.game.run && m.core.saves_run() && (m.number == 0 || !m.in_session())) m.game.own_runs.insert(m.game.run->info.id);
        const Game& g = m.game;
        const auto both = [](const std::set<int>& a, const std::set<int>& b) { return std::any_of(a.begin(), a.end(), [&](int thing) { return b.count(thing) > 0; }); };
        const std::set<int> none, &in_the_slot = g.saved_things ? *g.saved_things : none;
        if (both(in_the_slot, g.hub_things) || both(in_the_slot, g.carried)) CHECK_MSG(false, "machine %d has a thing in the saved run and somewhere else", m.number);
        if (g.level == LevelState::Playing && !g.loading() && both(g.carried, g.hub_things)) CHECK_MSG(false, "machine %d has a thing on him and in his hub", m.number);
        if (g.saved && g.saved->info.id && !g.own_runs.count(g.saved->info.id)) CHECK_MSG(false, "machine %d has saved the run of somebody else", m.number);
    }
    void into_a_level(bool campaign = true) {
        open_with_everybody();
        REQUIRE_MSG(until(20, [&] { return all_ready(); }), "in the hub:%s", describe().c_str());
        host().game.start_run(new_run(random, campaign));
        run(2);
        in_the_level();
        for (int i = 0; i < size(); i++) (*this)[i].game.pick_up(10 + i);
    }
    void in_the_level() {
        REQUIRE_MSG(until(90, [&] { return host().game.level == LevelState::Playing && host().game.in_control() && all_ready(); }), "in the level:%s", describe().c_str());
    }
    void to_the_results(const run::Exit& exit) {
        for (auto& m : all)
            if (m->in_session() && m->game.level == LevelState::Playing) m->game.walk_to_exit(exit.to_hub);
        run(0.3);
        host().game.pull_exit(exit);
        REQUIRE_MSG(until(40, [&] { return host().game.kind() == Kind::Scoreboard && !host().game.loading() && all_together(); }), "at the results:%s", describe().c_str());
        run(0.2);
    }
    void home(int i) {
        REQUIRE_MSG(until(30, [&] { return (*this)[i].game.scene == kHub && (*this)[i].game.in_control() && !(*this)[i].in_session(); }), "%d is at home:%s", i, describe().c_str());
    }
    /// The app is closed and started again, and he presses Continue.
    void next_day(int i) {
        restart(i);
        run(0.5);
        (*this)[i].game.continue_game();
    }
    /// What he owns is what he had then.
    void has(int i, std::set<int> things, const char* when) {
        const Game& g = (*this)[i].game;
        std::set<int> mine;
        for (const int thing : g.carried)
            if (thing < 100'000) mine.insert(thing);
        std::string text;
        for (const int thing : g.carried) text += " " + std::to_string(thing);
        CHECK_MSG(mine == things && g.losses.empty(), "%s: machine %d has%s", when, i, text.c_str());
    }
    std::string said(int i) {
        const auto& all_of_it = (*this)[i].game.said;
        return all_of_it.empty() ? "" : all_of_it.back();
    }
};

u64 key_of(Machine& m) { return scene::run_key(m.game.run->info); }
bool set_at_home(Machine& m, u64 key) {
    const auto& all = m.core.sets_at_home();
    return std::find(all.begin(), all.end(), key) != all.end();
}

}  // namespace

// ---- the evening ends, and another one begins

TEST(Day_SavedAndOnAgain) {
    enum Case { HostFirst, GuestFirst, ClosedBeforeTheHostHasPressed, AsleepWhenHeSaves, TheSameEvening, OnlyTheHostStartsAnew };
    for (const Case how : {HostFirst, GuestFirst, ClosedBeforeTheHostHasPressed, AsleepWhenHeSaves, TheSameEvening, OnlyTheHostStartsAnew}) {
        Days p(2, 700 + u64(how));
        p.into_a_level();
        const u64 key = key_of(p.host());
        CHECK(p[1].game.note_ && p[1].game.note_->run == key && !p[1].game.note_->hosted && p.host().game.note_->hosted);
        CHECK(p.host().core.plays_the_noted_run() && !p[1].core.plays_the_noted_run());
        p.to_the_results(to_level(1));
        // From here on a guest's things are safe, whatever happens to his headset, and nobody has pressed anything yet.
        CHECK(p[1].game.hub_things.count(11) && p[1].game.settled > 0 && p.host().game.hub_things.empty());
        const int sets = p[1].game.sets;
        if (how == ClosedBeforeTheHostHasPressed) p.restart(1);
        if (how == AsleepWhenHeSaves) p.put_to_sleep(1, 1000);
        p.host().game.quit_from_scoreboard();
        REQUIRE(p.until(10, [&] { return p.host().game.kind() == Kind::Start && !p.host().in_session(); }));
        CHECK_EQ(p.host().left_because.back(), std::string("Saved. The others come along when you go on."));
        CHECK(p.host().game.left_how == mod::session::Leave::Saved && p.host().game.saved_run && p.host().game.settled == 1);
        // What he does from here on is nothing that he does in that run: the mod may fall asleep, and the note stays.
        CHECK(!p.host().core.plays_the_noted_run());
        const mod::Note note = *p.host().game.note_;
        CHECK(note.run == key && note.stage == 1 && note.players == 2 && note.place == "FLevel_2" && note.names == std::vector<std::string>{"Player 1"});
        if (how == TheSameEvening || how == OnlyTheHostStartsAnew || how == HostFirst) p.home(1);
        if (how == HostFirst) p.restart(1);

        if (how == GuestFirst || how == ClosedBeforeTheHostHasPressed) {
            if (how == GuestFirst) p.restart(1);
            p[1].game.continue_game();
            p.home(1);
            p.has(1, {11}, "at home the next day");
            p.run(10);
            CHECK(!p[1].in_session());
        }
        if (how != TheSameEvening) p.restart(0);
        p.run(0.5);
        CHECK(!p.host().in_session());
        p.host().game.continue_game();
        CHECK_EQ(p.host().game.copies, 1);
        // Before the scene of the level is there the session is, and whoever looks for the run finds it.
        p.run(0.1);
        CHECK(p.host().in_session() && p.host().game.loading() && p.host().game.plays_run == key && p.host().core.goes_on());
        if (how == HostFirst || how == AsleepWhenHeSaves) {
            p.run(6);
            if (how == AsleepWhenHeSaves) p.next_day(1);
            else p[1].game.continue_game();
        }
        REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.all_ready(); }), "%d: together again:%s", int(how), p.describe().c_str());
        CHECK(p.host().game.made_for == 2 && p[1].game.made_for == 2 && p.host().core.level_is_for() == 2 && !p.host().core.goes_on());
        CHECK(p.host().game.run->info.stage.stage == 1 && key_of(p.host()) == key && key_of(p[1]) == key);
        p.has(0, {10}, "on again");
        p.has(1, {11}, "on again");
        CHECK(p[1].game.hub_things.empty() && p[1].game.sets == sets && p[1].game.paid.size() == 1);
        p.check_no_mistakes();

        // And it goes on from here like any other.
        p.to_the_results(to_level(2));
        p.host().game.press(Game::Button::Continue);
        p.run(2);
        p.in_the_level();
        CHECK(p.host().game.made_for == 2 && p[1].game.note_->stage == 2 && p.host().game.note_->stage == 2);
        p.has(1, {11}, "a level later");
        p.check_no_mistakes();
    }
}

/// He reads who can come back, in the shapes in which the note about the run has his name.
TEST(Day_WhoCanComeBackHasHisShapes) {
    using letters::Shapes;
    Days p(2, 716);
    p.into_a_level();
    p.to_the_results(to_level(1));
    p.host().game.quit_from_scoreboard();
    p.run(10);
    p.next_day(0);
    p.host().game.note_->names = {"田中直樹"}, p.host().game.note_->shapes = {Shapes::Japan};
    p.run(0.1);
    p.lookout = false;
    REQUIRE(p.until(30, [&] { return p.host().game.in_control() && p.host().game.level == LevelState::Playing; }));
    p.run(1);
    CHECK_EQ(p.said(0), "Your game is open. " + letters::alone("田中直樹", Shapes::Japan) + " can come back into your run.");
}

/// Whoever comes first is waited for in the dark; and when nobody is there the host is told that his game is open.
TEST(Day_TheHostComesOutAlone) {
    Days p(3, 710);
    p.into_a_level();
    p.to_the_results(to_level(1));
    p.host().game.quit_from_scoreboard();
    p.run(10);
    p.next_day(0);
    p.run(0.1);
    p.lookout = false;
    REQUIRE(p.until(30, [&] { return p.host().game.in_control() && p.host().game.level == LevelState::Playing; }));
    p.run(1);
    CHECK_EQ(p.said(0), std::string("Your game is open. The others can come back into your run."));
    CHECK(p.host().game.made_for == 3 && p.host().game.note_->players == 3);  // nobody has come, and it is their level all the same
    // Nobody was with him in this level: the next one is for him, unless they come.
    p.to_the_results(to_level(2));
    CHECK(p.host().game.note_->players == 1 && p.host().game.note_->stage == 2);
    p.host().game.quit_from_scoreboard();
    p.run(5);
    p.lookout = true;
    p.next_day(0);
    REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.together(2) && p.all_ready(); }), "%s", p.describe().c_str());
    CHECK_EQ(p.host().game.made_for, 1);
    p.has(1, {11}, "two days later");
    p.has(2, {12}, "two days later");
    p.check_no_mistakes();
}

TEST(Day_TheHostWaitsForWhoeverIsOnHisWay) {
    Days p(2, 711);
    p.into_a_level();
    p.to_the_results(to_level(1));
    p.host().game.quit_from_scoreboard();
    p.home(1);
    p.run(10);
    p[1].game.pace = {.load = 6, .load_spread = 0, .build = 9, .build_spread = 0};
    p.next_day(0);
    // He knocks before the host's level stands, and is longer at it.
    REQUIRE(p.until(20, [&] { return p[1].in_session(); }));
    REQUIRE(p.until(20, [&] { return p.host().game.level == LevelState::Built; }));
    CHECK(p.host().core.run_view().phase != run::Phase::Playing);
    REQUIRE(p.until(30, [&] { return p.host().game.level == LevelState::Playing; }));
    CHECK(p[1].in_world());
    REQUIRE(p.until(10, [&] { return p.all_ready(); }));
    for (const std::string& text : p.host().game.said) CHECK(text.find("is open") == std::string::npos);
}

/// The one who quits first is gone when the host saves, and he was in the level all the same.
TEST(Day_WhoeverQuitsFirstCounts) {
    Days p(2, 712);
    p.into_a_level();
    p.to_the_results(to_level(1));
    p[1].game.quit_from_scoreboard();
    p.run(0.5);
    CHECK_EQ(p[1].left_because.back(), std::string("Saved. You can come back when the host goes on."));
    CHECK(!p[1].in_session());
    p.host().game.quit_from_scoreboard();
    p.run(5);
    CHECK_EQ(p.host().game.note_->players, 2);
    // He has gone by himself, so nobody fetches him before the next start of his game.
    p.next_day(0);
    p.run(25);
    CHECK(p.host().game.made_for == 2 && !p[1].in_session() && p[1].game.scene == kHub);
    p.next_day(1);
    REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.all_ready(); }), "%s", p.describe().c_str());
    p.has(1, {11}, "the next day");
    p.check_no_mistakes();
}

// ---- somebody is cut off

/// The host's game ends in the middle of a level: at the next start he is in his hub with nothing, as alone. From there the level begins anew, for as many
/// as before, and the others come along. In the first level nobody pays again, and only the host, who has lost it, gets the set again.
TEST(Day_TheHostsGameHasCrashed) {
    for (const auto& [stage, waits_with_him] : {std::pair(0, false), std::pair(1, false), std::pair(0, true)}) {
        Days p(2, 720 + u64(stage));
        p.into_a_level();
        if (stage == 1) {
            p.to_the_results(to_level(1));
            p.host().game.press(Game::Button::Continue);
            p.run(2);
            p.in_the_level();
        }
        const u64 key = key_of(p.host());
        const int sets = p[1].game.sets, hosts_sets = p.host().game.sets, plan = int(p.host().game.layout);
        p.restart(0);
        p.home(1);
        p.has(1, {11}, "at home");
        CHECK(p[1].game.hub_things.empty() || p[1].game.hub_things == p[1].game.carried);
        p.run(0.5);
        p.host().game.continue_game();
        REQUIRE(p.until(20, [&] { return p.host().game.scene == kHub && p.host().game.in_control(); }));
        CHECK(p.host().game.carried.empty() && !p.host().in_session() && p.host().game.note_);
        if (waits_with_him) {
            // The other one is in the host's hub already when he goes on. He is his guest, and does not have to be fetched.
            p.open_session();
            p.join(1);
            REQUIRE(p.until(20, [&] { return p.all_ready(); }));
            CHECK(p[1].game.note_ && p.host().game.note_);  // that he stands in his hub does not end it
        }

        CHECK_EQ(p.host().core.set_out(p.host().game.note_->world), std::string());
        CHECK(!p.host().core.set_out(p.host().game.note_->world).empty());  // he is on his way
        REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.all_ready() && p.host().game.kind() == Kind::Facility; }), "%d:%s", stage, p.describe().c_str());
        CHECK(key_of(p.host()) == key && p.host().game.run->info.stage.stage == stage && p.host().game.made_for == 2 && int(p.host().game.layout) == plan);
        CHECK(p.host().core.saves_run());
        p.has(1, {11}, "back in it");
        CHECK(p[1].game.paid.size() == 1 && p[1].game.sets == sets && p.host().game.sets == hosts_sets + (stage == 0));
        p.check_no_mistakes();
        // The next levels are no news for anybody.
        p.to_the_results(to_level(stage + 1));
        p.host().game.quit_from_scoreboard();
        p.run(5);
        CHECK(p.host().game.saved && p.host().game.note_->stage == stage + 1);
        p.check_no_mistakes();
    }
}

/// The host's game crashes, and he presses "Host" in his hub, as he always does. The others are with him again, by themselves or by hand, and he goes on with the run from
/// there, or from a range to which they have all gone: everybody comes along. Or one of them is not there in that moment: he is fetched.
TEST(Day_TheHostGoesOnWithHisGameOpen) {
    enum From { TheHub, ARange, TheHubWhileOneIsAway };
    for (const From from : {TheHub, ARange, TheHubWhileOneIsAway}) {
        Days p(3, 890 + u64(from));
        p.into_a_level();
        const u64 key = key_of(p.host());
        p.to_the_results(to_level(1));
        p.host().game.press(Game::Button::Continue);
        p.run(2);
        p.in_the_level();
        p.next_day(0);
        p.home(1), p.home(2);
        REQUIRE(p.until(20, [&] { return p.host().game.scene == kHub && p.host().game.in_control(); }));
        p.open_session();
        p.join(1), p.join(2);
        REQUIRE(p.until(20, [&] { return p[1].in_session() && p[2].in_session() && p.all_ready(); }));
        CHECK(p[1].game.note_ && p[1].game.note_->run == key && p.host().game.note_ && !p.host().core.in_own_run());
        if (from == ARange) {
            p.host().game.pull_lever(kDuney, Keep::Nothing);
            p.run(3);
            REQUIRE_MSG(p.until(30, [&] { return p.host().game.scene == kDuney && p.all_ready(); }), "%s", p.describe().c_str());
        }
        if (from == TheHubWhileOneIsAway) p.lose(1, 0, false);
        p.run(0.2);
        CHECK_EQ(p.host().core.set_out(p.host().game.note_->world), std::string());
        REQUIRE_MSG(p.until(90, [&] { return p.host().game.kind() == Kind::Facility && p.together(1) && p.together(2) && p.all_ready(); }), "%d:%s", int(from), p.describe().c_str());
        CHECK(key_of(p.host()) == key && p.host().game.run->info.stage.stage == 1 && p.host().game.made_for == 3 && p.host().core.saves_run() && p.host().core.in_own_run());
        for (int i = 1; i < 3; i++) {
            CHECK_MSG(p[i].game.carried.count(10 + i) && p[i].game.carried.size() == 2 && p[i].game.paid.size() == 1 && p[i].left_because.empty(), "%d: machine %d has %d things", int(from), i, int(p[i].game.carried.size()));
        }
        p.check_no_mistakes();
        // From there it goes on like any other.
        p.to_the_results(to_level(2));
        p.host().game.press(Game::Button::Continue);
        p.run(2);
        p.in_the_level();
        p.check_no_mistakes();
    }
}

/// The game does not take him to his hub, or not from there to the level. He stays where he is, and so do the others.
TEST(Day_TheHostDoesNotGetThere) {
    for (const bool to_the_hub : {true, false}) {
        Days p(2, 895 + u64(to_the_hub));
        p.into_a_level();
        p.next_day(0);
        p.home(1);
        REQUIRE(p.until(20, [&] { return p.host().game.scene == kHub && p.host().game.in_control(); }));
        p.open_session();
        p.join(1);
        REQUIRE(p.until(20, [&] { return p[1].in_session() && p.all_ready(); }));
        p.host().game.pull_lever(kDuney, Keep::Nothing);
        p.run(3);
        REQUIRE_MSG(p.until(30, [&] { return p.host().game.scene == kDuney && p.all_ready(); }), "%s", p.describe().c_str());
        CHECK_EQ(p.host().core.set_out(p.host().game.note_->world), std::string());
        const std::string from = to_the_hub ? kDuney : kHub;
        REQUIRE(p.until(40, [&] {
            if (p.host().game.scene == from) p.host().game.drops_next = true;
            return p.host().game.said.size() > 0 && (p.said(0) == "The game did not go to that level." || p.said(0).ends_with("goes back to the hub."));
        }));
        p.host().game.drops_next = false;
        REQUIRE_MSG(p.until(60, [&] { return p[1].in_session() && p.all_ready(); }), "%d:%s", to_the_hub, p.describe().c_str());
        CHECK(p.host().game.scene == from && p.together(1));
        p.check_no_mistakes();
    }
}

/// He goes on by himself with the run of a host who has gone, out of the panel, and while that level is being loaded he is let into the game of that host again. He comes out in a level that nobody has
/// taken him into: what is in it is as alone, and nothing of it goes home with him as what he had earned with others does.
TEST(Day_OnHisOwnWayHeIsFetched) {
    Days p(2, 897);
    p.into_a_level();
    p.leave(0);
    p.host().game.press_menu(kHub);
    REQUIRE(p.until(60, [&] { return p[1].game.scene == kHub && p[1].game.in_control() && p.host().game.scene == kHub && p.host().game.in_control() && !p[1].core.owes_him(); }));
    p.open_session();
    REQUIRE(p[1].game.note_);
    CHECK_EQ(p[1].core.set_out(p[1].game.note_->world), std::string());
    REQUIRE(p.until(20, [&] { return p[1].game.loading(); }));
    p.join(1);
    bool owed = false, was_there = false;
    p.each_frame = [&] { owed |= p[1].core.owes_him(), was_there |= p[1].game.kind() == Kind::Facility; };
    REQUIRE_MSG(p.until(90, [&] { return p[1].game.scene == kHub && p.together(1) && p.all_ready(); }), "%s", p.describe().c_str());
    CHECK_MSG(was_there && !owed, "his own level counts as one of the host's");
    p.each_frame = nullptr;
    p.check_no_mistakes();
}

/// His own game has crashed in the first level: what he had is lost, as alone, and with it the set. He gets another one, and does not pay for it.
TEST(Day_TheGuestsGameHasCrashedInTheFirstLevel) {
    Days p(2, 730);
    p.into_a_level();
    const int sets = p[1].game.sets;
    CHECK_EQ(sets, 1);
    p.next_day(1);
    REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.all_ready(); }), "%s", p.describe().c_str());
    CHECK(p[1].game.sets == 2 && p[1].game.paid.size() == 1);
    // This time only the connection is lost, for good, and he goes home with what he has; also with his game closed in between.
    p.lose(1, 0, false);
    p.home(1);
    CHECK(set_at_home(p[1], key_of(p.host())));
    p.next_day(1);
    REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.all_ready(); }), "%s", p.describe().c_str());
    CHECK(p[1].game.sets == 2 && p[1].game.carried.size() == 1 && p[1].game.losses.empty());
    p.check_no_mistakes();
}

/// The host's game crashes in the first level, and he goes on with the run while the others still wait for him, or after that. Whoever has taken
/// something of what everybody is given there does not get it again, wherever he has waited; and whoever has not gets it in the new level.
TEST(Day_TheSetComesWithTheLevelOnlyToWhoeverHasNotTakenIt) {
    enum Where { InTheLevel, AtHome, AtHomeInAnotherStart };
    for (const bool taken : {true, false})
        for (const Where where : {InTheLevel, AtHome, AtHomeInAnotherStart}) {
            RealParty p(2, 800 + u64(where) + 10 * u64(taken));
            p.lookout = true;
            for (auto& m : p.all) m->game.gives_sets = true;
            p[1].game.takes_sets = false;
            p.open_with_everybody();
            REQUIRE_MSG(p.until(20, [&] { return p[1].in_session() && p.all_ready(); }), "%s", p.describe().c_str());
            p.host().game.start_run(new_run(p.random, true));
            p.run(2);
            REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }), "%s", p.describe().c_str());
            Game& g = p[1].game;
            REQUIRE(g.sets == 1 && g.set_lies_there && g.paid.size() == 1);
            if (taken) g.take_the_set();
            p.restart(0);
            p.run(0.5);
            p.host().game.continue_game();
            REQUIRE(p.until(20, [&] { return p.host().game.scene == kHub && p.host().game.in_control(); }));
            if (where != InTheLevel) {
                REQUIRE_MSG(p.until(330, [&] { return g.scene == kHub && g.in_control() && !p[1].in_session() && !g.coming_back; }), "%s", p.describe().c_str());
                CHECK(g.note_ && set_at_home(p[1], g.note_->run) == taken);
            }
            if (where == AtHomeInAnotherStart) {
                p.restart(1);
                p.run(0.2);
                g.continue_game();
                p.run(3);
            }
            CHECK_EQ(p.host().core.set_out(p.host().game.note_->world), std::string());
            REQUIRE_MSG(p.until(90, [&] { return p.together(1) && p.all_ready() && p.host().game.kind() == Kind::Facility; }), "%d, %d:%s", taken, int(where), p.describe().c_str());
            CHECK_MSG(g.sets == (taken ? 1 : 2) && g.set_lies_there.has_value() == !taken && g.carried.size() == size_t(taken), "%d, %d: %d sets, %d things", taken, int(where), g.sets, int(g.carried.size()));
            CHECK(g.paid.size() == 1 && p[1].core.sets_at_home().count == 0);  // what is on him is lost with his game
            p.check_no_mistakes();
        }
}

/// He has left the set where it lay, and presses at the results in the very frame in which they stand there, before the mod has looked at them. He does not have it for that.
TEST(Day_HePressesInTheFirstMomentOfTheResults) {
    RealParty p(2, 850);
    p.lookout = true;
    for (auto& m : p.all) m->game.gives_sets = true;
    Game& h = p.host().game;
    h.takes_sets = false;
    p.open_with_everybody();
    REQUIRE_MSG(p.until(20, [&] { return p[1].in_session() && p.all_ready(); }), "%s", p.describe().c_str());
    h.start_run(new_run(p.random, true));
    p.run(2);
    REQUIRE_MSG(p.until(60, [&] { return h.kind() == Kind::Facility && p.all_ready(); }), "%s", p.describe().c_str());
    REQUIRE(h.sets == 1 && h.set_lies_there);
    for (auto& m : p.all) m->game.walk_to_exit();
    p.run(0.3);
    h.pull_exit({.to_hub = false, .stage = {0, 1}});
    REQUIRE_MSG(p.until(30, [&] { return h.kind() == Kind::Scoreboard && !h.loading(); }), "%s", p.describe().c_str());
    CHECK(p.host().core.seen().visit != h.visit);  // nobody has looked yet
    h.press(Game::Button::Continue);
    CHECK(h.loading() && p.host().core.stood().set_of == 0);
    REQUIRE_MSG(p.until(60, [&] { return h.kind() == Kind::Facility && p.all_ready(); }), "%s", p.describe().c_str());
    p.check_no_mistakes();
}

/// The host's game has crashed in the first level, and he opens it again in his hub: the others come along there with what they have. The one who has the set still has it when
/// they go on with the run, also when his own game was closed in between.
TEST(Day_TheSetComesAlongIntoTheHostsHub) {
    for (const bool closed : {false, true}) {
        RealParty p(2, 840 + u64(closed));
        p.lookout = true;
        for (auto& m : p.all) m->game.gives_sets = true;
        p.open_with_everybody();
        REQUIRE_MSG(p.until(20, [&] { return p[1].in_session() && p.all_ready(); }), "%s", p.describe().c_str());
        p.host().game.start_run(new_run(p.random, true));
        p.run(2);
        REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }), "%s", p.describe().c_str());
        Game& g = p[1].game;
        REQUIRE(g.sets == 1 && g.carried.size() == 1);
        p.restart(0);
        p.run(0.5);
        p.host().game.continue_game();
        REQUIRE(p.until(20, [&] { return p.host().game.scene == kHub && p.host().game.in_control(); }));
        p.open_session();
        REQUIRE_MSG(p.until(60, [&] { return p[1].in_session() && p.all_ready() && g.scene == kHub; }), "%s", p.describe().c_str());
        CHECK(g.note_ && set_at_home(p[1], g.note_->run) && g.carried.size() == 1);
        if (closed) {
            p.restart(1);
            p.run(0.2);
            g.continue_game();
            p.run(3);
        }
        CHECK_EQ(p.host().core.set_out(p.host().game.note_->world), std::string());
        REQUIRE_MSG(p.until(90, [&] { return p.together(1) && p.all_ready() && p.host().game.kind() == Kind::Facility; }), "%d:%s", closed, p.describe().c_str());
        CHECK_MSG(g.sets == 1 && g.carried.size() == 1 && p[1].core.sets_at_home().count == 0, "%d: %d sets, %d things", closed, g.sets, int(g.carried.size()));
        p.check_no_mistakes();
    }
}

/// What he has is in his hub again until he is in a level. If his game ends before that he still has it, and after that he does not.
TEST(Day_TheSetWhenHisGameEndsOnTheWayBack) {
    for (const bool in_the_level : {false, true}) {
        Days p(2, 820 + u64(in_the_level));
        p.into_a_level();
        Game& g = p[1].game;
        p.lose(1, 0, false);
        p.home(1);
        CHECK(set_at_home(p[1], g.note_->run) && g.carried.size() == 2);
        REQUIRE(p.until(30, [&] { return p[1].in_session() && p[1].worlds > 0; }));  // he is fetched, and stands in his hub
        CHECK_EQ(g.scene, kHub);
        if (in_the_level) REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.all_ready(); }), "%s", p.describe().c_str());
        p.next_day(1);
        REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.all_ready(); }), "%s", p.describe().c_str());
        CHECK_MSG(g.sets == 1 + in_the_level && g.carried.size() == (in_the_level ? 1u : 2u), "%d: %d sets, %d things", in_the_level, g.sets, int(g.carried.size()));
        p.check_no_mistakes();
    }
}

/// The connection is gone in a level. He is at home with everything, which is written down before he is there, and is fetched as soon as the host answers.
TEST(Day_LostInALevel) {
    Days p(3, 731);
    p.into_a_level();
    p.lose(1, 0, false);
    REQUIRE(p.until(20, [&] { return p[1].game.loading(); }));
    CHECK(p[1].game.hub_things.count(11));
    p.home(1);
    p.has(1, {11}, "at home");
    REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.all_ready(); }), "%s", p.describe().c_str());
    p.has(1, {11}, "back");
    CHECK(p[1].game.sets == 1 && p.host().game.made_for == 3);
    p.check_no_mistakes();
}

/// The session ends while the next level of the host loads. It does not become his: he is taken home out of it, with everything.
TEST(Day_TheHostGoesWhileTheNextLevelLoads) {
    Days p(2, 732);
    p.into_a_level();
    p.to_the_results(to_level(1));
    p.lookout = false;
    p.host().game.press(Game::Button::Continue);
    REQUIRE(p.until(20, [&] { return p[1].game.loading(); }));
    CHECK(p[1].game.hub_things.empty());  // what he has on the way there is not in his hub as well
    p.leave(0);
    p.home(1);
    p.has(1, {11}, "at home");
    CHECK(!p[1].game.run && p[1].game.saved_run == 0);
    p.check_no_mistakes();
}

/// The connection is lost in that moment, and the mod tries to get back in: the level stands without a session, and is the host's all the same.
TEST(Day_LostWhileTheNextLevelLoads) {
    Days p(2, 733);
    p.into_a_level();
    p.to_the_results(to_level(1));
    p.lookout = false;
    p.host().game.press(Game::Button::Continue);
    REQUIRE(p.until(20, [&] { return p[1].game.loading(); }));
    p.lose(1, 0, true);
    REQUIRE(p.until(20, [&] { return p[1].game.level == LevelState::Playing && p[1].game.in_control(); }));
    p.run(3);
    CHECK(p[1].game.coming_back && !p[1].core.saves_run() && !p[1].core.in_own_run() && p[1].left_because.empty());
    p[1].game.coming_back = false;
    p.join(1);
    REQUIRE(p.until(30, [&] { return p.together(1) && p.all_ready(); }));
    p.has(1, {11}, "back in it");
    p.check_no_mistakes();
}

// ---- without the host

TEST(Day_TheGuestGoesOnByHimself) {
    for (const bool closed_in_between : {false, true}) {
        Days p(2, 740 + closed_in_between);
        p.into_a_level();
        const u64 key = key_of(p.host());
        p.to_the_results(to_level(1));
        p.host().game.quit_from_scoreboard();
        p.home(1);
        if (closed_in_between) p.next_day(1), p.home(1);
        p.run(1);
        Game& g = p[1].game;
        CHECK_EQ(p[1].core.set_out(g.note_->world), std::string());
        p[1].stopped = true;
        REQUIRE_MSG(p.until(40, [&] { return g.level == LevelState::Playing && g.in_control(); }), "%s", p.describe().c_str());
        CHECK(!p[1].in_session() && p[1].core.saves_run() && p[1].core.in_own_run() && g.made_for == 1 && key_of(p[1]) == key && g.run->info.stage.stage == 1);
        CHECK(p[1].core.plays_the_noted_run());
        p.has(1, {11}, "in his own run");
        // The host begins it too. Nobody takes him out of his.
        p.next_day(0);
        p[1].stopped = false;
        p.run(30);
        CHECK(p.host().in_session() && p.host().game.in_control() && !p[1].in_session() && p[1].core.in_own_run());
        // He saves it like any other, and from then on it is no common one.
        g.walk_to_exit();
        g.pull_exit(to_level(2));
        REQUIRE(p.until(20, [&] { return g.kind() == Kind::Scoreboard && !g.loading(); }));
        CHECK(g.hub_things.empty());
        g.quit_from_scoreboard();
        p.run(5);
        CHECK(g.saved && g.saved_things && g.saved_things->count(11) && !g.note_ && g.kind() == Kind::Start);
        g.continue_game();
        REQUIRE(p.until(30, [&] { return g.level == LevelState::Playing && g.in_control(); }));
        CHECK(!p[1].in_session() && g.run->info.stage.stage == 2);
        p.has(1, {11}, "the day after");
        p.check_no_mistakes();
    }
}

/// He has gone on with it alone, and loses it: then it is over for him, and the host plays on with his.
TEST(Day_ItIsOverForWhoeverHasLostIt) {
    enum Case { Lost, Home, Restarted };
    for (const Case how : {Lost, Home, Restarted}) {
        Days p(2, 745 + u64(how));
        p.into_a_level();
        p.to_the_results(to_level(1));
        p.host().game.quit_from_scoreboard();
        p.home(1);
        Game& g = p[1].game;
        CHECK_EQ(p[1].core.set_out(g.note_->world), std::string());
        REQUIRE(p.until(40, [&] { return g.level == LevelState::Playing && g.in_control(); }));
        if (how == Home) {
            g.press_menu(kHub);
        } else {
            if (how == Lost) g.die();
            else g.walk_to_exit(), g.pull_exit(to_level(2));
            REQUIRE(p.until(20, [&] { return g.kind() == Kind::Scoreboard && !g.loading(); }));
            CHECK_EQ(g.note_.has_value(), how == Restarted);
            if (how == Restarted) g.press(Game::Button::Restart);
        }
        CHECK_MSG(!g.note_ && p.host().game.note_, "%d", int(how));
    }
}

/// At the results the host is lost, and he presses Continue himself: from there on the run is his own, and nobody is waited for.
TEST(Day_HeContinuesWithoutTheLostHost) {
    Days p(2, 750);
    p.into_a_level();
    p.to_the_results(to_level(1));
    Game& g = p[1].game;
    p.lookout = false;
    p.lose(1, 0, true);
    p.run(3);
    CHECK(!p[1].in_session() && g.kind() == Kind::Scoreboard && g.coming_back && !p[1].core.saves_run() && g.hub_things.count(11));
    g.drops_next = true;
    g.press(Game::Button::Continue);
    CHECK(g.hub_things.empty() && !g.loading());
    p.run(0.1);
    CHECK(g.hub_things.count(11));  // the game has not gone after all
    g.press(Game::Button::Continue);
    REQUIRE(p.until(30, [&] { return g.level == LevelState::Playing && g.in_control(); }));
    CHECK(p[1].core.saves_run() && p[1].core.in_own_run() && !g.coming_back && g.hub_things.empty());
    CHECK(p[1].left_because.empty() && g.left_how == mod::session::Leave::Waits);  // (there was no session to leave any more)
    p.run(20);
    CHECK(g.kind() == Kind::Facility);
    p.has(1, {11}, "in his own run");
    p.check_no_mistakes();
}

/// Whoever hosts on in the run of a host who has gone has it for himself from the next level on.
TEST(Day_HeHostsOnInIt) {
    Days p(2, 751);
    p.into_a_level();
    p.lookout = false;
    p.leave(0);
    p.run(0.5);
    p.open_session_of(1);
    Game& g = p[1].game;
    REQUIRE(p.until(20, [&] { return p[1].in_world() && g.in_control(); }));
    CHECK(!p[1].core.saves_run());  // this level is still the host's
    g.walk_to_exit();
    g.pull_exit(to_level(1));
    REQUIRE(p.until(20, [&] { return g.kind() == Kind::Scoreboard && p[1].in_world(); }));
    p.run(0.2);
    CHECK(g.hub_things.count(11) && !p[1].core.saves_run());
    g.press(Game::Button::Continue);
    REQUIRE(p.until(30, [&] { return g.level == LevelState::Playing && g.in_control(); }));
    CHECK(p[1].core.saves_run() && g.hub_things.empty());
    p.has(1, {11}, "a level later");
    p.check_no_mistakes();
}

/// The same, and he quits at the results. He has been a guest in that run all the time: his things are safe, and when its host goes on with it he comes along.
TEST(Day_HeHostsOnInItAndQuits) {
    for (const bool the_next_day : {true, false}) {
        Days p(3, 752 + u64(the_next_day));
        p.into_a_level();
        const u64 key = key_of(p.host());
        p.lookout = false;
        p.leave(0);
        p.host().asleep = true;
        p.run(0.5);
        p.open_session_of(1);
        Game& g = p[1].game;
        REQUIRE(p.until(20, [&] { return p[1].in_world() && g.in_control(); }));
        CHECK(g.note_ && !g.note_->hosted && g.note_->names == std::vector<std::string>{"Player 0"} && g.note_->addresses[0].address == 1);
        g.walk_to_exit();
        g.pull_exit(to_level(1));
        REQUIRE(p.until(20, [&] { return g.kind() == Kind::Scoreboard && !g.loading() && p[1].in_world(); }));
        p.run(0.3);
        g.quit_from_scoreboard();
        p.run(0.5);
        CHECK_EQ(p[1].left_because.back(), std::string("Saved. You can come back when the host goes on."));
        p.home(1);
        p.has(1, {11}, "at home");
        CHECK(g.note_ && g.note_->run == key && !g.note_->hosted && g.note_->names == std::vector<std::string>{"Player 0"});
        p.host().asleep = false;
        p.next_day(0);
        if (the_next_day) p.next_day(1);
        p.lookout = true;
        REQUIRE(p.until(20, [&] { return p.host().game.scene == kHub && p.host().game.in_control() && g.in_control(); }));
        CHECK_EQ(p.host().core.set_out(p.host().game.note_->world), std::string());
        REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.host().game.in_control() && p.together(2); }), "%s", p.describe().c_str());
        p.run(10);
        CHECK_MSG(p[1].in_session() == the_next_day, "%d", the_next_day);  // who has gone by himself is not fetched before
        if (!the_next_day) continue;
        CHECK(p.together(1) && key_of(p[1]) == key && g.sets == 1);
        p.has(1, {11}, "with the host again");
        p.check_no_mistakes();
    }
}

/// From the next level on it is his, and that is what his note says; also when nobody has joined him, and his game ends in the middle of it.
TEST(Day_HeHostsOnInItForGood) {
    Days p(2, 755);
    p.into_a_level();
    const u64 key = key_of(p.host());
    p.lookout = false;
    p.leave(0);
    p.run(0.5);
    p.open_session_of(1);
    Game& g = p[1].game;
    REQUIRE(p.until(20, [&] { return p[1].in_world() && g.in_control(); }));
    g.walk_to_exit();
    g.pull_exit(to_level(1));
    REQUIRE(p.until(20, [&] { return g.kind() == Kind::Scoreboard && p[1].in_world(); }));
    p.run(0.2);
    g.press(Game::Button::Continue);
    REQUIRE(p.until(30, [&] { return g.level == LevelState::Playing && g.in_control(); }));
    CHECK(g.note_ && g.note_->run == key && g.note_->hosted && g.note_->stage == 1);
    p.next_day(1);
    REQUIRE(p.until(20, [&] { return g.scene == kHub && g.in_control(); }));
    CHECK_EQ(p[1].core.set_out(g.note_->world), std::string());
    REQUIRE(p.until(40, [&] { return g.level == LevelState::Playing && g.in_control(); }));
    CHECK(key_of(p[1]) == key && g.run->info.stage.stage == 1 && p[1].core.saves_run() && p[1].in_session());
}

/// Whoever was gone before the host set out for the level that has just ended does not count for the next one.
TEST(Day_WhoeverWasGoneALevelAgoDoesNotCount) {
    Days p(3, 757);
    p.into_a_level();
    p.lookout = false;
    p.to_the_results(to_level(1));
    p[2].game.quit_from_scoreboard();
    p.run(1);
    CHECK_EQ(p.host().game.note_->players, 3);
    p.host().game.press(Game::Button::Continue);
    p.run(2);
    p.in_the_level();
    p.to_the_results(to_level(2));
    p.host().game.quit_from_scoreboard();
    p.run(3);
    CHECK_EQ(p.host().game.note_->players, 2);
}

/// He has gone on with it by himself, and gives that up for the host, who stands in his hub: the run is over for him, or he would be fetched into it again.
TEST(Day_WhoeverGivesUpHisOwnForSomebodyForgetsIt) {
    Days p(2, 758);
    p.into_a_level();
    const u64 key = key_of(p.host());
    p.to_the_results(to_level(1));
    p.host().game.quit_from_scoreboard();
    p.home(1);
    Game& g = p[1].game;
    CHECK_EQ(p[1].core.set_out(g.note_->world), std::string());
    p[1].stopped = true;
    REQUIRE(p.until(40, [&] { return g.level == LevelState::Playing && g.in_control(); }));
    CHECK(g.note_ && g.note_->run == key && p[1].core.in_own_run());
    p.host().game.saved.reset();
    p.next_day(0);
    REQUIRE(p.until(20, [&] { return p.host().game.scene == kHub && p.host().game.in_control(); }));
    p.open_session();
    p.join(1);
    REQUIRE_MSG(p.until(40, [&] { return p.together(1) && p.all_ready(); }), "%s", p.describe().c_str());
    CHECK(!g.note_);
    p.has(1, {11}, "with the host");
    p.check_no_mistakes();
}

// ---- into nothing else

TEST(Day_IntoThatRunOnly) {
    Days p(2, 760);
    p.into_a_level();
    const u64 key = key_of(p.host());
    p.to_the_results(to_level(1));
    p.host().game.quit_from_scoreboard();
    p.home(1);
    p.next_day(0);
    p.run(0.1);
    p.lookout = false;
    REQUIRE(p.until(40, [&] { return p.host().game.level == LevelState::Playing && p.host().game.in_control(); }));
    // Between the answer and his knock the host has gone home.
    p.host().game.press_menu(kHub);
    REQUIRE(p.until(20, [&] { return p.host().game.scene == kHub && p.host().game.in_control(); }));
    CHECK(!p.host().game.note_ && p.host().game.plays_run == 0);
    p[1].game.joined_run = key;
    const u32 visit = p[1].game.visit;
    p.join(1);
    REQUIRE(p.until(10, [&] { return !p[1].left_because.empty() && !p[1].in_session(); }));
    CHECK_EQ(p[1].left_because.back(), std::string("The host has begun something else."));
    CHECK(p[1].game.left_how == mod::session::Leave::Waits && !p[1].stopped && p[1].game.visit == visit && p[1].game.stays_to_be_read.count("The host has begun something else."));
    CHECK(p[1].game.note_);  // that can still come
    // By hand he goes along into whatever it is, and the next common run takes the place of the old one.
    p.join(1);
    REQUIRE(p.until(20, [&] { return p.together(1); }));
    CHECK(p[1].game.note_ && p[1].game.note_->run == key);
    p.host().game.start_run(new_run(p.random, true));
    REQUIRE(p.until(40, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }));
    CHECK(p[1].game.note_ && p[1].game.note_->run == key_of(p.host()) && key_of(p.host()) != key);
    p.check_no_mistakes();
}

/// Everybody forgets a run that has ended, whichever way.
TEST(Day_OverForAll) {
    enum Case { ThroughTheExit, Lost, ByTheMenu, BegunAnew, ToTheHubFromTheResults };
    for (const Case how : {ThroughTheExit, Lost, ByTheMenu, BegunAnew, ToTheHubFromTheResults}) {
        Days p(2, 765 + u64(how));
        p.into_a_level();
        const u64 key = key_of(p.host());
        CHECK(p.host().game.note_ && p[1].game.note_);
        if (how == ByTheMenu) {
            p.host().game.press_menu(kHub);
        } else if (how == Lost) {
            p.host().game.die();
            p[1].game.die();
        } else {
            p.to_the_results(how == ThroughTheExit ? kToHub : to_level(1));
            if (how == BegunAnew) p.host().game.press(Game::Button::Restart);
            if (how == ToTheHubFromTheResults) p.host().game.press(Game::Button::ExitToHub);
        }
        p.run(3);
        REQUIRE(p.until(60, [&] { return p.all_together(); }));
        if (how == BegunAnew) {
            CHECK(p.host().game.note_->run != key && p[1].game.note_->run == p.host().game.note_->run);
        } else {
            CHECK_MSG(!p.host().game.note_ && !p[1].game.note_ && p.host().game.plays_run == 0, "%d", int(how));
        }
        p.check_no_mistakes();
    }
}

// ---- nobody was with him

TEST(Day_AloneIsAsAlways) {
    for (const bool open : {false, true}) {
        Days p(1, 770 + open);
        if (open) p.open_session();
        Game& g = p.host().game;
        g.start_run(new_run(p.random, true));
        p.run(2);
        REQUIRE(p.until(30, [&] { return g.level == LevelState::Playing && g.in_control(); }));
        g.pick_up(10);
        g.walk_to_exit();
        g.pull_exit(to_level(1));
        REQUIRE(p.until(20, [&] { return g.kind() == Kind::Scoreboard && !g.loading(); }));
        p.run(1);
        CHECK(!g.note_ && g.hub_things.empty());
        g.quit_from_scoreboard();
        p.run(5);
        CHECK(!p.host().in_session() && (!open || p.host().left_because.back() == "You have gone to the main menu."));
        p.next_day(0);
        REQUIRE(p.until(30, [&] { return g.level == LevelState::Playing && g.in_control(); }));
        CHECK(!p.host().in_session() && !g.wants_session && g.copies == 0 && g.made_for == 1 && g.said.empty());
        p.has(0, {10}, "alone");
        p.check_no_mistakes();
    }
}

/// The note is about another run than the one that he has saved, or the run has gone on without it: his game is his own.
TEST(Day_NotEveryRunIsTheCommonOne) {
    for (const bool same_run : {false, true}) {
        Days p(2, 775 + same_run);
        p.into_a_level();
        p.to_the_results(to_level(1));
        p.host().game.quit_from_scoreboard();
        p.home(1);
        Game& g = p.host().game;
        if (same_run) g.saved->info.stage.stage = 3;
        else g.saved = RunObject{new_run(p.random, true), {}}, g.saved->info.stage.stage = 1;
        p.next_day(0);
        REQUIRE(p.until(30, [&] { return g.level == LevelState::Playing && g.in_control(); }));
        CHECK(!p.host().in_session() && g.made_for == 1 && g.copies == int(same_run) && g.note_.has_value() == !same_run && !p.host().core.goes_on());
        p.run(20);
        CHECK(!p[1].in_session());
        p.check_no_mistakes();
    }
}

/// He closes his game to the others and saves the run alone: from then on it is his. A guest's note stays, for he can open it again.
TEST(Day_SavedWithoutTheOthers) {
    Days p(2, 777);
    p.into_a_level();
    p.lookout = false;
    p.leave(0);
    Game& g = p.host().game;
    p.run(1);
    g.walk_to_exit();
    g.pull_exit(to_level(1));
    REQUIRE(p.until(20, [&] { return g.kind() == Kind::Scoreboard && !g.loading(); }));
    g.quit_from_scoreboard();
    p.run(5);
    CHECK(g.saved && !g.note_ && p[1].game.note_);
    p.next_day(0);
    REQUIRE(p.until(30, [&] { return g.level == LevelState::Playing && g.in_control(); }));
    CHECK(!p.host().in_session());
    p.lookout = true;
    p.open_session();
    REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.all_ready(); }), "%s", p.describe().c_str());
    p.has(1, {11}, "in it again");
    CHECK(g.note_ && g.note_->run == p[1].game.note_->run);
    p.check_no_mistakes();
}

/// What is lent, in free play and on the ranges, is in nobody's save, and such a run does not go on another day.
TEST(Day_FreePlayLeavesNothing) {
    Days p(2, 780);
    p.into_a_level(false);
    p.host().game.walk_to_exit();
    p[1].game.walk_to_exit();
    p.run(0.3);
    p.host().game.pull_exit(kToHub);
    REQUIRE(p.until(40, [&] { return p.host().game.kind() == Kind::Scoreboard && p.all_together(); }));
    p.run(1);
    CHECK(!p.host().game.note_ && !p[1].game.note_ && !p[1].core.gets_the_set() == false);
    CHECK(p[1].game.hub_things.empty());
    p[1].game.quit_from_scoreboard();
    p.run(1);
    CHECK_EQ(p[1].left_because.back(), std::string("You have left the game."));
    p.check_no_mistakes();
}

// ---- without one of the features

/// While he is at the results "scene" or "run" goes off on his machine. Then his game does what it does alone: it would put the run and what he carries into
/// its slot, so that must not wait in his hub as well.
TEST(Day_AFeatureGoesAtTheResults) {
    for (const bool scene_too : {false, true}) {
        Days p(2, 785 + scene_too);
        p.into_a_level();
        p.to_the_results(to_level(1));
        CHECK(!p[1].game.hub_things.empty());
        p[1].game.stock_levels = true;
        if (scene_too) p.switch_off(1);
        p.run(0.1);
        CHECK(p[1].game.hub_things.empty());
        p.run(1);
        CHECK(p[1].game.hub_things.empty());
        p.check_no_mistakes();
    }
}

/// Without "run" the host's generator makes only levels for one: his run opens, and a guest finds one that he can build too.
TEST(Day_TheHostWithoutLevelsThatGrow) {
    Days p(2, 788);
    p.into_a_level();
    p.to_the_results(to_level(1));
    p.host().game.quit_from_scoreboard();
    p.home(1);
    p.restart(0);
    p.host().game.stock_levels = true;
    p.run(0.5);
    p.host().game.continue_game();
    REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.all_ready(); }), "%s", p.describe().c_str());
    CHECK(p.host().game.made_for == 1 && p[1].game.made_for == 1);
    p.check_no_mistakes();
}

/// The session cannot be opened: the level is one for him alone, and nothing is waited for.
TEST(Day_NoSessionAfterAll) {
    struct Silent final : public Party {
        using Party::Party;
        void open_the_session_of(Machine&) override {}
    };
    Days first(2, 789);
    first.into_a_level();
    first.to_the_results(to_level(1));
    first.host().game.quit_from_scoreboard();
    first.run(5);
    Silent p(1, 789);
    p.host().game.note_ = first.host().game.note_;
    p.host().game.saved = first.host().game.saved;
    p.host().game.saved_things = first.host().game.saved_things;
    p.restart(0);
    p.run(0.5);
    p.host().game.continue_game();
    CHECK(p.host().core.goes_on());
    REQUIRE(p.until(30, [&] { return p.host().game.level == LevelState::Playing && p.host().game.in_control(); }));
    CHECK(!p.host().core.goes_on() && p.host().game.made_for == 1 && p.host().game.said.empty());
}

/// It is looked up by this number for as long as there are notes, on machines with other versions of the mod: it never changes.
TEST(Day_TheNumberOfARunStaysTheSame) {
    scene::RunInfo r;
    r.campaign_run = true;
    r.seed = -123456;
    r.biomes = {{"b", {{"l1", 1, false}, {"l2", -2, false}}}, {"c", {{"l3", 2147483647, false}}}};
    const u64 key = scene::run_key(r);
    CHECK_EQ(key, 0xCBED00F256A98FFFu);
    // What a machine says about the way it is played does not count, and neither do names, which another version of the game may have changed.
    scene::RunInfo other = r;
    other.id = 7, other.mode = "m", other.campaign = "c", other.stage = {1, 0}, other.players = 3;
    other.biomes[0].biome = "x", other.biomes[0].levels[0].level = "y", other.biomes[0].levels[1].played = true;
    other.flags.push_back({"f", 1});
    CHECK_EQ(scene::run_key(other), key);
    other.seed++;
    CHECK(scene::run_key(other) != key);
    other = r;
    std::swap(other.biomes[0].levels[0].seed, other.biomes[0].levels[1].seed);
    CHECK(scene::run_key(other) != key && scene::run_key(scene::RunInfo{}) != 0);
}
