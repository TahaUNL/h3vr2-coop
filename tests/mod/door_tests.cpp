// The whole mod with its panel and the sheet at the doors to a score, without the game: what he presses in the options and at a terminal, and
// what the gate lets out then.
#include <algorithm>
#include <optional>
#include <random>

#include "game/panel/mod_link.hpp"
#include "game/scores/core.hpp"
#include "il2/error.hpp"
#include "run.hpp"

using namespace coop;
using namespace coop::mod;
using session::State;
using What = panel::Command::What;

namespace {

std::string in_one_line(std::string text) {
    std::replace(text.begin(), text.end(), '\n', ' ');
    return text;
}

struct Scene : Recorder {
    Scene() : Recorder("scene") {}
};
struct Panel : Recorder {
    Panel() : Recorder("panel") { feature = always_awake("panel"); }
};

constexpr scores::Way kRange{.door = scores::Door::Range}, kOther{.door = scores::Door::Challenge};
constexpr scores::Way kHere{.door = scores::Door::Challenge, .loads = false};

/// One start of the game, and somebody who stands before a terminal.
struct Evening : Run, scores::Port {
    std::string version;  // of the game
    bool gate_fits;
    ScoreGate* gate = nullptr;
    Outside::Place next;
    Outside::Day day{true, 0};
    std::unique_ptr<scores::Core> core;
    std::optional<panel::View> sheet;
    std::vector<std::string> said_to_him;
    std::optional<scores::Way> on_his_way;

    explicit Evening(const std::string& name, const std::string& settings, const std::string& version = kGameVersion, bool gate_fits = true)
        : Run(name), version(version), gate_fits(gate_fits) {
        write_all(folder / "mod/coop.cfg", settings);
        begin();
    }
    void begin() {
        core.reset();
        mod.reset();
        android.clear();
        Recorder::told.clear();
        Outside o = outside();
        o.install_gate = [this](Feature&, ScoreGate& g) {
            gate = &g;
            if (!gate_fits) throw il2::Error(il2::Error::Kind::Other, "the sender cannot be hooked");
        };
        o.next_scene = [this] { return next; };
        o.day_played = [this] { return day; };
        o.in_the_start_screen = [this] { return starts; };
        mod = std::make_unique<Mod>(std::move(o));
        begun = mod->begin({folder / "mod", folder / "inside", folder / "SaveData"}, {"build 1", "game 1"});
        mod->set_game_version(version);
        mod->modules().add<Content>();
        mod->modules().add<Scene>();
        items = &mod->modules().add<mod::Items>();
        mod->modules().add<Panel>();
        mod->install();
        core = std::make_unique<scores::Core>(scores::Known{mod->rest(), mod->book(), mod->gate()}, *this);
        player = 1;
        turn();
    }
    bool starts = false;  // the start screen stands. The game says so until the next scene is there

    void turn() {
        frame();
        core->update({sheet.has_value(), app::is_client(), false});
    }
    void next_scene(bool board = false) {
        next = {false, board};
        TestClock::now += 0.0139;
        mod->frame_start();
        const u64 before = std::exchange(player, 0);
        core->scene_leaving();
        mod->scene_unloaded();
        mod->frame_end();
        player = before + 1;
        starts = false;
        on_his_way.reset();
        turn();
    }
    std::string file() { return read_all(folder / "mod/coop.cfg"); }

    // scores::Port
    void at_a_door() override { mod->at_a_door(); }
    void without_it() override { mod->without_it(); }
    void goes_in() override { mod->goes_in(); }
    bool note() const override { return mod->score_note(); }
    bool set_note(bool on) override { return mod->set_score_note(on); }
    void say(std::string_view title, std::string_view text) override { said_to_him.push_back(std::string(title) + ": " + std::string(text)); }
    bool show(const scores::Way&, const panel::View& view) override { return sheet = view, true; }
    void hide() override { sheet.reset(); }
    void enter(const scores::Way& way) override { pull(way); }
    void load(const scores::Way& way) override { on_his_way = way; }

    /// True: the game lets him in.
    bool pull(const scores::Way& way) {
        if (!core->at_door(way)) return false;
        on_his_way = way;
        return true;
    }
    bool press(What what) {
        if (!sheet) return false;
        if (what == What::Tick) return core->press(sheet->tick.command), turn(), true;
        for (const panel::Button& b : sheet->buttons)
            if (b.command.what == what) return core->press(b.command), turn(), true;
        return false;
    }
};

/// The options in the wrist menu.
struct Options {
    Evening& r;
    panel::ModLink link{*r.mod};
    panel::Model model{link};

    explicit Options(Evening& e) : r(e) {
        model.toggle();
        press("Options");
    }
    const panel::View& look() {
        r.turn();
        model.update(link.facts(TestClock::now), TestClock::now);
        return model.view();
    }
    std::string title() { return in_one_line(look().title); }
    /// A large one, or one below.
    bool press(std::string_view label) {
        const panel::View v = look();
        for (const std::vector<panel::Button>& all : {v.buttons, v.foot})
            for (const panel::Button& b : all)
                if (b.label == label) return model.press(b.command), look(), look(), true;
        return false;
    }
    panel::Row row(std::string_view name) {
        for (const panel::Row& one : look().rows)
            if (one.name == name) return one;
        return {};
    }
    void turn(std::string_view name) {
        model.press(row(name).button.command);
        look(), look();
    }
};

}  // namespace

/// He went in "without it" and wants the mod back in that range: it is there at once, and he is told at the next challenge.
TEST(Door_TurnItOnWhereHeIsWithoutIt) {
    Evening r("door-turn-on", "");
    CHECK(!r.pull(kRange) && r.press(What::GoWithout) && r.on_his_way);
    r.next_scene(true);
    REQUIRE(r.mod->asleep() && r.mod->rest().clean());
    Options o(r);
    CHECK_EQ(o.row("Mod when alone").button.label, std::string("Off"));
    o.turn("Mod when alone");
    CHECK_EQ(o.title(), std::string("Your score will not count any more"));
    CHECK(r.mod->asleep() && o.press("Turn it on"));
    CHECK(!r.mod->asleep() && o.row("Mod when alone").button.label == "On" && !r.gate->may_send("challenge_1", 5));
    CHECK(!r.pull(kHere) && r.sheet);
}

/// The mod does not fit the game: it sleeps whatever stands there, and a switch would be a lie. What he has chosen stays for the version that fits.
TEST(Door_NothingToSwitchWhereTheModDoesNotFit) {
    for (const bool another_version : {true, false})
        for (const char* settings : {"", "alone=off\n"}) {
            Evening r("door-no-switch", settings, another_version ? "20261221A" : kGameVersion, another_version);
            r.write_note(true);  // a run with others waits, and can never go on here
            r.begin();
            r.starts = true;
            r.turn();
            CHECK(r.mod->asleep());
            r.next_scene(true);
            CHECK(r.mod->asleep() && r.mod->attempt_counts());
            Options o(r);
            const panel::Row row = o.row("Mod when alone");
            CHECK(row.detail == "not possible" && row.button.label.empty());
            CHECK_EQ(in_one_line(o.look().info), std::string("While you are alone this is the game as the store sells it."));
            for (const int number : {0, 1, panel::Command::kAllTheSame}) {  // a button from before
                o.model.press({What::ModAlone, number, {}});
                CHECK_EQ(o.title(), std::string("Options"));
            }
            CHECK(r.mod->set_alone(true) && r.mod->set_alone(false) && r.file() == settings);
            CHECK(r.pull(kHere) && !r.sheet && r.gate->may_send("challenge_1", 5));
        }
}

/// Nobody is there, and it does not count all the same.
TEST(Door_WhileItLooksForTheHost) {
    Evening r("door-way-back", "last_host=10.0.0.2\n");
    net::SessionConfig c;
    c.me.name = "Bob";
    c.me.compat = compat(5);
    r.other.session = net::Session::host(r.net.open_at({net::ipv4(10, 0, 0, 2), net::kDefaultPort}), c, r.other);
    r.turn();
    session::join("10.0.0.2");
    for (int i = 0; i < 100; i++) r.turn();
    REQUIRE(r.state() == State::Connected);
    r.next_scene(true);
    r.net.cut(net::ipv4(10, 0, 0, 2), true, true);  // the host gives him up after a minute, he hears that, and then nothing more
    for (int i = 0; i < 72 * 70; i++) r.turn();
    r.net.cut(net::ipv4(10, 0, 0, 2), false, false);
    for (int i = 0; i < 300 && r.state() != State::Reconnecting; i++) r.turn();
    r.net.cut(net::ipv4(10, 0, 0, 2), true, true);
    REQUIRE(r.state() == State::Reconnecting);
    r.turn();
    CHECK(!r.pull(kHere) && in_one_line(r.sheet->info).starts_with("The co-op mod is looking for your host."));
    session::leave();
    r.turn(), r.turn();
    CHECK(r.state() == State::Idle && in_one_line(r.sheet->info).starts_with("You have not been alone in this range."));
}

/// A run with others waits to go on, and he goes to a leaderboard meanwhile. Only in the start screen the mod is awake for that run, and there is no
/// door there. So he has at the doors what somebody has who has no such run: without a word when it counts, without the mod when he wants that,
/// and nobody takes him out of it. When he is back it goes on.
TEST(Door_WhileARunWithOthersWaits) {
    for (const bool hosted : {true, false})
        for (const bool off : {true, false}) {
            Evening r("door-run-waits", off ? "alone=off\n" : "");
            r.write_note(hosted);
            r.starts = true;
            r.begin();
            CHECK(r.mod->asleep() == (off && !hosted));
            r.next_scene();
            REQUIRE(r.mod->noted() && r.mod->asleep() == off && r.mod->rest().clean() == off);
            net::SessionConfig c;
            c.me.name = "Hanna";
            c.me.compat = compat(5);
            constexpr scores::Way kDaily{.door = scores::Door::Daily, .day = 4741};
            if (off) {
                CHECK(r.pull(kDaily) && !r.sheet);
            } else {
                CHECK(!r.pull(kDaily) && in_one_line(r.sheet->info).starts_with("The co-op mod is on.") && r.press(What::GoWithout) && r.on_his_way);
            }
            r.day = {true, 4741};
            r.next_scene(true);
            CHECK(r.mod->asleep() && r.mod->attempt_counts());
            // The others are there now.
            r.other.session = net::Session::host(r.net.open_at({net::ipv4(10, 0, 0, 2), net::kDefaultPort}), c, r.other);
            r.other.session->set_run(77);
            r.run(12);
            CHECK(r.state() == State::Idle && r.mod->asleep() && !r.said("goes on with your run"));
            CHECK(r.gate->may_send("facility_dailyrun_4741", 5));
            r.day = {true, 0};
            r.next_scene();
            CHECK(r.mod->asleep() == off);
            r.run(8);
            CHECK(r.state() == (hosted ? State::Idle : State::Connected) && r.said("goes on with your run") == !hosted);
        }
}

/// He reads that he will be taken along into the run, and in these seconds he goes through a door and is told that it counts, by a word or by none. The grinder takes
/// longer than what is left of them. What he was told holds: he gets there, and it is sent.
TEST(Door_InTheSecondsBeforeHeIsTakenAlong) {
    for (const bool off : {true, false}) {
        Evening r("door-seconds", off ? "alone=off\n" : "");
        r.write_note(false);
        r.begin();
        net::SessionConfig c;
        c.me.name = "Hanna";
        c.me.compat = compat(5);
        r.other.session = net::Session::host(r.net.open_at({net::ipv4(10, 0, 0, 2), net::kDefaultPort}), c, r.other);
        r.other.session->set_run(77);
        for (int i = 0; i < 240 && r.mod->reunion().step() != Reunion::Step::Soon; i++) r.turn();
        REQUIRE(r.mod->reunion().step() == Reunion::Step::Soon);
        r.run(3.5);
        CHECK(r.pull(kRange) == off && (off || (r.sheet && r.press(What::GoWithout) && r.on_his_way)));
        r.in_a_machine = true;
        r.run(3);
        CHECK(r.state() == State::Idle && r.mod->reunion().step() == Reunion::Step::Resting);
        r.in_a_machine = false;
        r.next_scene(true);
        r.run(8);
        CHECK(r.state() == State::Idle && r.mod->asleep() && r.gate->may_send("challenge_1", 5));
        // At home he comes along, as he was told.
        r.next_scene();
        r.run(8);
        CHECK(r.state() == State::Connected);
    }
}

/// His settings cannot be written. Whatever he chooses holds until the game ends, and that is said, in the panel and at the terminal.
TEST(Door_WhatCannotBeKeptIsSaid) {
    Evening r("door-not-kept", "name=Hanna\n" + std::string(100000, 'x'));
    CHECK(!r.pull(kRange) && r.press(What::Tick) && r.sheet->tick.on);
    CHECK_EQ(r.said_to_him, std::vector<std::string>{"Leaderboard: This cannot be saved. It counts until the game ends."});
    r.press(What::GoBack);
    CHECK(r.pull(kRange) && !r.sheet);
    r.next_scene();
    Options o(r);
    for (const char* name : {"Show my body", "Friendly fire", "Respawns", "Mod when alone", "Leaderboard note"}) {
        o.press("Back"), o.press("Options");
        CHECK_EQ(o.title(), std::string("Options"));
        const std::string before = o.row(name).button.label;
        o.turn(name);
        CHECK_MSG(o.title() == "This cannot be saved. It counts until the game ends." && o.row(name).button.label != before, "%s: %s", name, o.title().c_str());
    }
}

/// The score of the day has gone out, and the results are being loaded: nothing can spoil it any more.
TEST(Door_NobodyAsksAboutAScoreThatHasGone) {
    Evening r("door-gone", "alone=off\n");
    r.day = {true, 4741};
    r.next_scene(true);
    CHECK(r.mod->attempt_counts() && r.gate->may_send("facility_dailyrun_4741", 5));
    r.turn();
    CHECK(!r.mod->attempt_counts());
    r.day = {true, 4742};
    r.next_scene(true);
    CHECK(r.mod->attempt_counts());
}

/// coop.cfg as older versions and people have left it: what makes no sense is as at first, and what he turns then stands there at the next start,
/// beside everything that stood there before.
TEST(Door_SettingsOfEveryKind) {
    using R = run::Respawns;
    struct Case {
        const char* file;
        bool note;
        R respawns;
        bool alone;
    };
    for (const Case& c : {Case{"", true, R::Relaxed, true}, Case{"name=Hanna\r\nfriendly_fire=off\r\nown_body=off", true, R::Relaxed, true}, Case{"\xEF\xBB\xBFrespawns = None   # hard\nscore_note = NO\n", false, R::None, true},
                          Case{"respawns=\nscore_note=\nalone=\n", true, R::Relaxed, true}, Case{"respawns=2\nscore_note=maybe\nalone=perhaps\n", true, R::Relaxed, true},
                          Case{"respawns=strict\nrespawns=none\nscore_note=on\nscore_note=off\n", false, R::None, true}, Case{"RESPAWNS=Strict\nScore_Note=0\nALONE=Off\n", false, R::Strict, false}}) {
        Evening r("door-old", c.file);
        CHECK_MSG(r.mod->score_note() == c.note && r.mod->rules().respawns == c.respawns && r.mod->rules().respawns_here == c.respawns && r.mod->alone() == c.alone, "%s", c.file);
        CHECK(r.mod->set_score_note(!c.note) && r.mod->set_respawns(R::Strict));
        const std::string now = r.file(), before = c.file;
        r.begin();
        CHECK_MSG(r.mod->score_note() == !c.note && r.mod->rules().respawns == R::Strict, "%s ->\n%s", c.file, now.c_str());
        if (before.find("friendly") != before.npos) CHECK(!r.mod->rules().friendly_fire && r.mod->my_name() == "Hanna" && !r.mod->own_body());
        if (before.find("# hard") != before.npos) CHECK_MSG(now.find("# hard") != now.npos, "%s", now.c_str());
    }
}

/// By chance, with real sessions: he hosts, somebody comes and goes, he turns the switch, goes to the ranges and presses what he likes there. What
/// was said at the door is what the gate does.
TEST(Door_AndTheGateNeverSayTwoThings) {
    int sent = 0, kept = 0, sheets = 0;
    for (u32 seed = 1; seed <= 40; seed++) {
        std::mt19937 dice(seed);
        const auto any = [&] { return std::uniform_real_distribution<>(0, 1)(dice); };
        Evening r("door-walk", any() < 0.5 ? "alone=off\n" : "");
        bool range = false;
        enum class Said { Nothing, Counts, Not } said = Said::Nothing;  // of the range that comes, or in which he stands
        const auto spoils = [&] {
            if (said == Said::Counts) said = Said::Nothing;
        };
        for (int step = 0; step < 120; step++) {
            const double what = any();
            if (what < 0.06 && r.state() == State::Idle) {
                session::host(), r.turn(), r.turn(), spoils();
            } else if (what < 0.09 && r.state() == State::Hosting && !r.other.session) {
                r.friend_joins(), r.run(0.5), spoils();
            } else if (what < 0.13 && r.other.session) {
                r.other.session->leave(), r.run(0.3), r.other.session.reset(), r.run(0.3);
            } else if (what < 0.22 && r.state() == State::Hosting) {
                session::leave(), r.run(0.3), r.other.session.reset();
            } else if (what < 0.27) {
                const bool on = any() < 0.5;
                r.mod->set_alone(on);
                if (on) spoils();
            } else if (what < 0.30) {
                r.mod->set_score_note(any() < 0.7);
            } else if (what < 0.75) {
                const scores::Way way = !range ? kRange : any() < 0.6 ? kHere : kOther;
                const bool counts = way.loads ? r.mod->rest().next_is_clean() : r.mod->rest().clean();
                if (r.pull(way)) {
                    if (way.loads) said = counts ? Said::Counts : Said::Not;
                } else {
                    REQUIRE(r.sheet.has_value());
                    CHECK_MSG(!counts, "seed %u, step %d: a sheet although it counts", seed, step);
                    sheets++;
                    const double answer = any();
                    if (answer < 0.2) r.press(What::GoBack);
                    else if (answer < 0.6 && r.press(What::GoWithout)) said = Said::Counts;
                    else if (r.press(What::GoAnyway) && way.loads) said = Said::Not;
                    CHECK(!r.sheet);
                }
                // "Load without it" loads the range in which he stands.
                if (r.on_his_way && (r.on_his_way->loads || (said == Said::Counts && !counts))) r.next_scene(true), range = true;
                r.on_his_way.reset();
            } else if (what < 0.80 && range) {
                r.next_scene(false), range = false, said = Said::Nothing;
            }
            r.turn();
            if (!range || any() < 0.6) continue;
            const bool goes = r.gate->may_send("challenge_1", 5);
            CHECK_MSG(said != Said::Counts || goes, "seed %u, step %d: he was let in as if it counts, and it is not sent", seed, step);
            CHECK_MSG(said != Said::Not || !goes, "seed %u, step %d: he read that it does not count, and it is sent", seed, step);
            (goes ? sent : kept)++;
        }
    }
    CHECK_MSG(sent > 100 && kept > 100 && sheets > 100, "%d sent, %d not sent, %d sheets", sent, kept, sheets);
}
