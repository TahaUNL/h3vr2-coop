// The mod asleep: what the features are told when it falls asleep and wakes up, what still runs meanwhile, and when that is.
#include <random>

#include "fakes.hpp"
#include "helpers.hpp"
#include "il2/error.hpp"
#include "mod/app.hpp"
#include "mod/score_gate.hpp"
#include "mod/work_queue.hpp"
#include "run.hpp"

using namespace coop;
using namespace coop::mod;
using app::Role;
using session::State;

namespace {

struct Bodies : Recorder {
    Bodies() : Recorder("bodies", {2, 3}) {}
};
struct Scene : Recorder {
    Scene() : Recorder("scene") {}
};
struct Panel : Recorder {
    Panel() : Recorder("panel") { feature = always_awake("panel"); }
};

struct Bench {
    TestClock clock;
    TestLog log;
    WorkQueue queue;
    Modules modules{queue};
    FakeRegistry registry;
    Content& content = modules.add<Content>();
    mod::Items& items = modules.add<mod::Items>();
    Bodies& bodies = modules.add<Bodies>();
    Panel& panel = modules.add<Panel>();
    Frame frame;

    Bench() {
        Recorder::told.clear();
        g_app = {&modules, {}, nullptr};
        frame.number = 1;
        modules.install();
        modules.scene_ready();
        Recorder::told.clear();
    }
    ~Bench() { g_app = {}; }
    void one_frame() {
        frame.number++;
        modules.look_after(frame);
        modules.update(frame);
        modules.fixed(frame);
        modules.late(frame);
    }
};

/// The whole mod with "alone=off".
struct Alone : Run {
    Scene* scene = nullptr;
    int gates = 0;
    bool fits;  // the hook of the gate goes in
    std::string version;  // of the game
    ScoreGate* gate = nullptr;
    bool starts = false;  // the start screen stands. The game says so until the next scene is there
    Outside::Place next;
    Outside::Day day{true, 0};

    explicit Alone(const std::string& name, const std::string& settings = "alone=off\n", bool gate_fits = true, const std::string& version = kGameVersion)
        : Run(name), fits(gate_fits), version(version) {
        write_all(folder / "mod/coop.cfg", settings);
        begin();
    }
    void begin() {
        mod.reset();
        android.clear();
        Recorder::told.clear();
        Outside o = outside();
        o.install_gate = [this](Feature& scores, ScoreGate& g) {
            CHECK_EQ(std::string(scores.name), std::string("scores"));
            CHECK(mod->modules().state(1).name != nullptr && Recorder::told.empty());  // before all features
            gates++;
            gate = &g;
            if (!fits) throw il2::Error(il2::Error::Kind::Other, "the sender cannot be hooked");
        };
        o.next_scene = [this] { return next; };
        o.day_played = [this] { return day; };
        o.in_the_start_screen = [this] { return starts; };
        o.hooks_of_the_awake = [] { return std::vector<std::string>{"before Footlong.A.B()"}; };
        mod = std::make_unique<Mod>(std::move(o));
        begun = mod->begin({folder / "mod", folder / "inside", folder / "SaveData"}, {"build 1", "game 1"});
        mod->set_game_version(version);
        mod->modules().add<Content>();
        scene = &mod->modules().add<Scene>();
        items = &mod->modules().add<mod::Items>();
        mod->modules().add<Panel>();
        mod->install();
    }
    /// The old one goes in the middle of a frame, and the next one stands in the frame after it.
    void next_scene(bool board = false, bool results = false, bool start_screen = false) {
        next = {results, board};
        TestClock::now += 0.0139;
        mod->frame_start();
        const u64 before = std::exchange(player, 0);
        mod->scene_unloaded();
        mod->frame_end();
        player = before + 1;
        starts = start_screen;
        frame();
    }
    bool counts() { return gate->may_send("challenge_1", 1); }
};

}  // namespace

TEST(Asleep_GivesEverythingBack) {
    Bench b;
    b.items.rests_for = 3;
    b.modules.sleep();
    // First what belongs to the scene, from all, and then what outlives it. Who is awake always hears nothing of it.
    CHECK_EQ(Recorder::all(), std::string("content.scene_leaving items.scene_leaving bodies.scene_leaving bodies.rest items.rest"));
    CHECK(app::asleep() && !b.content.feature.on() && b.panel.feature.on());
    b.one_frame();
    CHECK_EQ(Recorder::all(), std::string("items.rest content.watch items.watch bodies.watch panel.update panel.fixed panel.late"));
    b.one_frame();
    // Whoever comes first has the last word: what the others still hold may be his.
    CHECK_EQ(Recorder::all(), std::string("items.rest content.rest panel.update panel.fixed panel.late"));
    b.one_frame();
    CHECK_EQ(Recorder::all(), std::string("panel.update panel.fixed panel.late"));
    CHECK_EQ(g_bolt.passed, u64(0));
    b.modules.wake();
    CHECK_EQ(Recorder::all(), std::string("content.scene_ready items.scene_ready bodies.scene_ready"));
    b.modules.wake();
    CHECK(Recorder::told.empty() && !app::asleep());
}

/// What the bolt lets through is counted by the bolt itself, and here by hand.
TEST(Asleep_NobodyElseRuns) {
    Bench b;
    b.modules.sleep();
    Recorder::told.clear();
    b.modules.scene_leaving();
    b.modules.scene_ready();
    for (int i = 0; i < 10; i++) b.one_frame();
    std::string all = Recorder::all();
    CHECK_MSG(all.starts_with("panel.scene_leaving panel.scene_ready content.watch items.watch bodies.watch panel.update") && all.find("watch", 80) == all.npos, "%s", all.c_str());
    CHECK(all.find("items.update") == all.npos && g_bolt.passed == 0);
    guard(b.items.feature, "hook", [] { CHECK(false); });
    CHECK(!b.modules.run(b.items, "x", [] { CHECK(false); }));
}

TEST(Asleep_WhoCannotRestIsWaitedFor) {
    Bench b;
    CHECK(b.modules.can_rest(false) && b.modules.can_rest(true));
    b.items.rests = false;
    CHECK(!b.modules.can_rest(false) && b.modules.can_rest(true));
    b.items.rests_between = false;
    CHECK(!b.modules.can_rest(true));
    b.modules.switch_off("items", Off::Errors);  // it has no say
    CHECK(b.modules.can_rest(false));
    b.panel.rests = false;  // and neither has who does not sleep
    CHECK(b.modules.can_rest(false));
}

TEST(Asleep_RestIsAskedUntilAllAreDone) {
    Bench b;
    b.bodies.rests_for = 5;
    b.items.bad = "rest";  // one that fails is done with it
    b.modules.sleep();
    CHECK_EQ(b.items.feature.errors, 0u);  // its turn comes when bodies is done
    Recorder::told.clear();
    int asked = 0;
    for (int i = 0; i < 10; i++) {
        b.one_frame();
        for (const std::string& s : Recorder::told) asked += s == "bodies.rest";
        Recorder::told.clear();
    }
    CHECK(asked == 4 && b.items.feature.errors == 1);
    // Woken in the middle of it: it simply goes on.
    b.bodies.rests_for = 5;
    b.modules.wake();
    b.modules.sleep();
    b.modules.wake();
    Recorder::told.clear();
    b.one_frame();
    CHECK(Recorder::all().find("rest") == std::string::npos);
}

TEST(Asleep_EveryNewSceneIsLookedAt) {
    Bench b;
    b.modules.sleep();
    b.items.watches_for = 3;
    Recorder::told.clear();
    const auto looks = [&](int frames) {
        int n = 0;
        for (int i = 0; i < frames; i++) b.one_frame();
        for (const std::string& s : Recorder::told) n += s == "items.watch";
        Recorder::told.clear();
        return n;
    };
    CHECK_EQ(looks(8), 3);
    b.modules.scene_leaving();
    CHECK_EQ(looks(3), 0);  // nothing stands
    b.modules.scene_ready();
    CHECK_EQ(looks(8), 1);
    b.items.bad = "watch";
    b.modules.scene_leaving();
    b.modules.scene_ready();
    looks(8);
    CHECK_EQ(b.items.feature.errors, 1u);
}

/// Off in the options is who was switched off, and nobody else.
TEST(Asleep_IsNoFailure) {
    Bench b;
    b.modules.switch_off("bodies", Off::Setting);
    b.modules.look_after();
    b.modules.sleep();
    b.modules.scene_leaving();
    b.modules.scene_ready();
    b.one_frame();
    CHECK(b.modules.state(0).off == Off::No && b.modules.state(1).off == Off::No && b.modules.state(2).off == Off::Setting && b.modules.state(3).off == Off::No);
    CHECK(!b.modules.works("items") && !app::works<mod::Items>() && app::works("panel"));  // it does not act now
    CHECK(TestLog::count("cannot run here") == 0);
    // He switches it on again meanwhile, and it comes with the others.
    Recorder::told.clear();
    CHECK(b.modules.switch_on("bodies") && b.modules.state(2).off == Off::No);
    b.one_frame();
    CHECK_EQ(Recorder::all(), std::string("bodies.watch panel.update panel.fixed panel.late"));
    b.modules.wake();
    CHECK_EQ(Recorder::all(), std::string("content.scene_ready items.scene_ready bodies.scene_ready"));
}

/// One that is on for the first time is installed when it wakes up.
TEST(Asleep_AFailedInstallIsNotTakenForASleepOne) {
    TestClock clock;
    TestLog log;
    WorkQueue queue;
    Modules modules{queue};
    mod::Items& items = modules.add<mod::Items>();
    modules.switch_off("items", Off::Setting);
    modules.install();
    modules.sleep();
    Recorder::told.clear();
    CHECK(modules.switch_on("items"));
    Frame frame;
    frame.number = 1;
    modules.look_after(frame);
    CHECK(Recorder::told.empty() && items.feature.state == Feature::State::On && modules.state(0).off == Off::No);
    modules.wake();
    CHECK_EQ(Recorder::all(), std::string("items.install"));
}

TEST(Asleep_QuestionsAreAnswered) {
    Bench b;
    b.modules.sleep();
    int answers = 0;
    CHECK(b.modules.ask("content", "table", [&] { answers += b.content.feature.on() && b.items.feature.on(); }));
    CHECK(answers == 1 && !b.content.feature.on() && g_bolt.passed == 0);
    CHECK(!b.modules.ask("content", "table", [] { throw il2::Error(il2::Error::Kind::Other, "no answer"); }));
    CHECK(!b.content.feature.on());
    // What the one who is asked runs in order to answer belongs to the question: it has guards of its own around what can fail.
    b.modules.ask("content", "table", [&] {
        for (int i = 0; i < 3; i++) guard(b.content.feature, "looks something up", [&] { answers++; });
    });
    CHECK(answers == 4 && g_bolt.passed == 0);
    answers = 1;
    // What runs besides, because of a question, is what must not be.
    b.modules.ask("content", "table", [&] { guard(b.items.feature, "a hook of somebody else", [] {}); });
    CHECK_EQ(g_bolt.passed, u64(1));
    b.modules.switch_off("content", Off::Errors);
    CHECK(!b.modules.ask("content", "table", [&] { answers++; }) && answers == 1);
}

TEST(Asleep_NoJobIsLeft) {
    Bench b;
    int steps = 0, own = 0;
    Feature part{"bodies"};
    b.queue.add(b.items.feature, "build", 0, [&] { return steps++, false; }, work::Lives::World);
    b.queue.add(part, "paint", 0, [&] { return steps++, false; }, work::Lives::Game);
    b.queue.add(b.panel.feature, "keys", -100, [&] { return own++, true; }, work::Lives::World);
    b.modules.sleep();
    CHECK_EQ(b.queue.waiting(), size_t(1));
    b.queue.run(1);
    CHECK(steps == 0 && own == 1);
}

TEST(Asleep_WokenBySession) {
    Alone r("asleep-session");
    CHECK(app::asleep() && r.mod->rest().clean());
    r.player = 1;
    r.frame();
    CHECK(r.mod->asleep() && Recorder::all().find("items.update") == std::string::npos);
    session::join("10.0.0.99");  // nobody answers there: that wakes nobody
    r.run(1);
    CHECK(r.state() == State::Connecting && r.mod->asleep());
    session::leave();
    r.run(0.1);
    session::host();
    Recorder::told.clear();
    r.frame();
    const std::string all = Recorder::all();
    CHECK_MSG(all.starts_with("panel.update") == false && all.starts_with("content.scene_ready scene.scene_ready items.scene_ready content.session_started"), "%s", all.c_str());
    CHECK(r.state() == State::Hosting && !app::asleep() && !r.mod->rest().clean());
    CHECK(all.find("items.update") != std::string::npos);
    CHECK(!r.mod->alone());  // what he has chosen stays
}

/// From the first scene on, for as long as he plays alone.
TEST(Alone_FromTheStart) {
    Alone r("alone-start", "alone=off\nlog=debug\n");
    CHECK(r.gates == 1 && r.gate != nullptr);
    CHECK(r.said("asleep: he plays alone, without the mod") && !r.said("awake are"));
    CHECK(Recorder::all().starts_with("content.install scene.install items.install panel.install"));  // the hooks are in
    r.player = 1;
    for (int i = 0; i < 5; i++) r.frame();
    r.mod->physics_step();
    CHECK(r.said("asleep: awake are ") && r.said("asleep: awake is the hook before Footlong.A.B()"));
    for (const std::string& s : Recorder::told) CHECK_MSG(s.starts_with("panel.") || s.ends_with(".rest") || s.ends_with(".watch"), "%s", s.c_str());
    r.next_scene(true);
    CHECK(r.mod->asleep() && r.counts() && app::attempt().counts);
    CHECK(!r.said("asleep, and yet"));
    CHECK_EQ(read_all(r.folder / "mod/coop.cfg"), std::string("alone=off\nlog=debug\n"));
}

TEST(Alone_OnAsItIsAtFirst) {
    Alone r("alone-on", "name=Hanna\n");
    r.player = 1;
    r.frame();
    CHECK(!app::asleep() && r.mod->alone() && Recorder::all().find("items.update") != std::string::npos);
    r.next_scene(true);
    CHECK(!r.counts() && !app::attempt().counts && r.gate->last().why == Rest::Why::Mod);
}

/// He presses it in the options.
TEST(Alone_TheSwitch) {
    Alone r("alone-switch", "# mine\n");
    r.player = 1;
    r.frame();
    r.scene->rests = false;  // in his tube
    r.mod->set_alone(false);
    r.run(0.1);
    CHECK(!r.mod->asleep() && !r.mod->alone() && settings().text(key::kAlone) == "off");
    r.scene->rests = true;
    Recorder::told.clear();
    r.frame();
    CHECK(r.mod->asleep() && Recorder::all().starts_with("content.scene_leaving scene.scene_leaving items.scene_leaving"));
    r.next.board = true;
    CHECK(!r.counts());  // this scene has begun with the mod
    r.next_scene(true);
    CHECK(r.counts());
    r.mod->set_alone(true);
    r.frame();
    CHECK(!r.mod->asleep() && r.mod->alone() && !r.counts());
    CHECK_EQ(read_all(r.folder / "mod/coop.cfg"), std::string("# mine\nalone=on\n"));
    CHECK_EQ(r.gates, 1);
}

/// Without "scene" nobody can say how he stands there.
TEST(Alone_WithoutTheScenes) {
    Alone r("alone-no-scene", "off=scene\n");
    r.player = 1;
    r.frame();
    r.mod->set_alone(false);
    r.run(0.2);
    CHECK(!r.mod->asleep());
    r.next_scene();
    CHECK(r.mod->asleep() && r.mod->rest().clean());
}

/// Where others have been it counts from the next scene on; the results belong to the level before them.
TEST(Alone_AfterAnEveningTogether) {
    Alone r("alone-after");
    r.player = 1;
    r.frame();
    session::host();
    r.frame();
    r.friend_joins();
    r.run(1);
    REQUIRE(session::players().size() == 2);
    r.next_scene(true);
    CHECK(!r.mod->asleep() && !r.counts() && r.gate->last().why == Rest::Why::Others);
    r.other.session->leave();
    r.run(0.5);
    session::leave();
    r.run(0.5);
    CHECK(r.state() == State::Idle && !r.mod->asleep() && !r.counts());
    r.next_scene(false, true);
    CHECK(!r.mod->asleep() && !r.counts());
    r.next_scene(true);
    CHECK(r.mod->asleep() && r.counts());
}

/// The way back to a lost host is looked for: that is not alone.
TEST(Alone_WhileItTriesToGetBack) {
    Alone r("alone-back");
    r.player = 1;
    r.frame();
    net::SessionConfig c;
    c.me.name = "Bob";
    c.me.compat = compat(5);
    r.other.session = net::Session::host(r.net.open_at({net::ipv4(10, 0, 0, 2), net::kDefaultPort}), c, r.other);
    session::join("10.0.0.2");
    r.run(1);
    REQUIRE(r.state() == State::Connected);
    // The host has given him up after a minute, he hears that, and then nothing more.
    r.net.cut(net::ipv4(10, 0, 0, 2), true, true);
    r.run(70);
    REQUIRE(r.state() == State::Connected);
    r.net.cut(net::ipv4(10, 0, 0, 2), false, false);
    for (int i = 0; i < 300 && r.state() != State::Reconnecting; i++) r.frame();
    r.net.cut(net::ipv4(10, 0, 0, 2), true, true);
    REQUIRE(r.state() == State::Reconnecting);
    CHECK(app::role() == Role::None);
    r.next_scene(true);
    CHECK(!r.mod->asleep() && !r.counts() && r.gate->last().why == Rest::Why::Lost);
    session::leave();
    r.run(0.1);
    CHECK(r.state() == State::Idle && !r.mod->asleep());
    r.next_scene(true);
    CHECK(r.mod->asleep() && r.counts());
}

/// The day of a daily run is used up when he stands in its level, not when it ends, and by nobody else but the game itself known.
TEST(Alone_TheDayIsWrittenDown) {
    Alone r("alone-day", "");
    r.player = 1;
    r.frame();
    r.day = {};  // on his way, in his tube
    r.next_scene(true);
    r.run(0.5);
    CHECK(!app::day_used(4741));
    r.day = {true, 4741};
    r.frame();
    CHECK(app::day_used(4741) && r.said("day 4741 is played"));
    CHECK(read_all(r.folder / "inside/coop-install.cfg").find("days=4741") != std::string::npos);
    // The next one without the mod, and he switches it on in the middle.
    r.mod->set_alone(false);
    r.day = {true, 4742};
    r.next_scene(true);
    CHECK(r.mod->asleep() && !app::day_used(4742) && app::attempt().counts);
    r.mod->set_alone(true);
    r.run(0.1);
    CHECK(app::day_used(4742) && !app::attempt().counts);
    // Without the mod again, but it was played already: he may, and it does not count.
    r.mod->set_alone(false);
    r.next_scene(true);
    CHECK(r.mod->rest().clean() && !app::attempt().counts && !r.gate->may_send("facility_dailyrun_4742", 1));
    r.day = {true, 0};
    app::use_day(4800);
    CHECK(app::day_used(4800));
    r.next_scene(true);
    CHECK(app::attempt().counts);
    // After a new start too.
    r.begin();
    CHECK(app::day_used(4741) && app::day_used(4742) && app::day_used(4800) && !app::day_used(4743));
}

namespace {
/// He goes into levels of daily runs, and through their ends to the results. There the game asks day_again(), and gives him the experience or not.
struct Days {
    Alone& r;
    /// Did its results give him the experience? As in the game the day is known as soon as the level is played, and not there any more when it has gone.
    bool pays(Outside::Day day) {
        r.day = day;
        r.next_scene(true);
        r.run(0.1);
        const bool again = app::day_again();
        r.next_scene(false, true);
        CHECK_EQ(app::day_again(), again);
        r.day = {true, 0};
        r.run(0.1);
        CHECK_EQ(app::day_again(), again);
        return !again;
    }
    /// He is let out into it and goes home without results: the host goes home by the menu, or a game has crashed.
    void broken_off(Outside::Day day) {
        r.day = day;
        r.next_scene(true);
        r.run(0.1);
        r.day = {true, 0};
        home();
    }
    void home() {
        r.next_scene();
        CHECK(!app::day_again());
    }
    void next_start() {
        r.begin();
        r.player = 1;
        r.frame();
    }
};
constexpr bool kGuest = true;
}  // namespace

/// The experience of a day comes once: whoever has had it gets none for a further run, and who plays it for the first time gets all of it.
TEST(Alone_AFurtherRunOfADay) {
    Alone r("alone-day-again", "");
    r.player = 1;
    r.frame();
    Days days{r};
    CHECK(app::day_counts(4741) && !app::had_day(4741));
    CHECK(days.pays({true, 4741, kGuest}));
    CHECK(app::had_day(4741) && !app::day_counts(4741) && !app::had_day(4742) && app::day_counts(4742));
    CHECK(!days.pays({true, 4741, kGuest}));  // begun anew out of the results
    days.home();
    CHECK(!days.pays({true, 4741}) && days.pays({true, 0}));  // as the host, or alone at home. Free play has nothing to do with it
    days.next_start();
    CHECK(!days.pays({true, 4741, kGuest}));
    // Only taken along to the results: it is no run of his, and he gets what is given there. But when he has had that day it is a further one.
    CHECK(days.pays({true, 4742, kGuest, true}) && app::day_counts(4742) && !app::had_day(4742));
    CHECK(!days.pays({true, 4741, kGuest, true}));
    days.home();
    CHECK(days.pays({true, 4742, kGuest}) && !days.pays({true, 4742, kGuest}));
    // The server lets the host begin what he has had, because he is not alone: the book has the day from before the level.
    app::use_day(4750), app::end_day(4750);
    CHECK(!days.pays({true, 4750}));
    days.home();
    // He has played this one elsewhere, says the server on his page. It was not with the mod, and for the leaderboard it is not our business.
    app::end_day(4751);
    CHECK(app::had_day(4751) && !app::day_counts(4751) && !app::day_used(4751) && !days.pays({true, 4751, kGuest}));
}

/// The host breaks a guest's first run off: no results, no experience. The next one brings him all of it, and it is the leaderboard alone for which his day is used up.
TEST(Alone_AFirstRunThatWasBrokenOff) {
    Alone r("alone-day-broken-off", "");
    r.player = 1;
    r.frame();
    Days days{r};
    days.broken_off({true, 4741, kGuest});
    CHECK(app::day_used(4741) && !app::day_counts(4741) && !app::had_day(4741));
    days.next_start();
    days.broken_off({true, 4741, kGuest});
    // That one ends while he is only on his way back into it. He was in its level, so what its results give him is the experience of this day.
    CHECK(days.pays({true, 4741, kGuest, true}) && !days.pays({true, 4741, kGuest}));
    days.home();
    // Whoever has begun it himself has had it, as the server says too, and comes along for nothing.
    days.broken_off({true, 4742});
    CHECK(app::had_day(4742) && !app::day_counts(4742) && !days.pays({true, 4742, kGuest}));
}

/// With the connection gone he goes home by the exit, has his results, and is taken back into the same level.
TEST(Alone_TheSameRunPaysOnce) {
    Alone r("alone-day-twice", "");
    r.player = 1;
    r.frame();
    Days days{r};
    CHECK(days.pays({true, 4741, kGuest}) && app::had_day(4741) && !days.pays({true, 4741, kGuest}));
}

/// A tube that never lets go of him is passed when the level ends. The results come all the same, and what they give him was decided when the level was there.
TEST(Alone_AFurtherRunWhoseTubeNeverOpens) {
    Alone r("alone-day-tube", "");
    r.player = 1;
    r.frame();
    Days days{r};
    CHECK(days.pays({false, 4741, kGuest}) && app::day_counts(4741) && !app::had_day(4741));  // not let out: he has not had it
    days.home();
    CHECK(days.pays({true, 4741, kGuest}));
    days.home();
    CHECK(!days.pays({false, 4741, kGuest}));
}

/// Whoever begins a day alone has the word of the makers' server that he can, with the mod on as without it. It does not have to have heard of a run in which his game has crashed.
/// What it cannot know is that somebody else's run has brought him the experience.
TEST(Alone_TheServerLetsHimBeginItAgain) {
    for (const bool awake : {false, true}) {
        Alone r(awake ? "alone-day-server-awake" : "alone-day-server-asleep");
        r.player = 1;
        r.frame();
        r.next_scene();
        CHECK(r.mod->asleep());
        Days days{r};
        days.broken_off({true, 4741});
        days.next_start();
        r.mod->set_alone(awake);
        r.next_scene();
        CHECK(r.mod->asleep() == !awake && app::had_day(4741));
        CHECK_MSG(days.pays({true, 4741}), "%s: alone he gets nothing for a run that his game lets him begin", awake ? "awake" : "asleep");
        days.home();
        app::use_day(4742), app::end_day(4742);
        CHECK(!days.pays({true, 4742}));
        // Asleep it stays between him and that server, results included.
        days.home();
        CHECK_EQ(days.pays({true, 4741}), !awake);
    }
}

/// The gate is of no feature: whatever happens to one, no score goes out that must not.
TEST(Alone_NobodyTakesTheGateAway) {
    Alone r("alone-gate", "off=scene, content, scores\n");
    CHECK(r.gates == 1);
    r.player = 1;
    r.run(0.2);
    CHECK(!r.counts());
    r.throws_when_looking = true;  // the mod itself fails again and again, and gives up
    r.run(3);
    CHECK(r.said("it stays off until the next start") && !r.counts());
    r.throws_when_looking = false;
    r.player++;
    r.run(1);
    CHECK(!r.counts());
}

/// His score has gone out. What he does after that is not about this level any more, on the way to its results or at them.
TEST(Alone_ADayThatWasSentIsNotUsedUp) {
    for (const bool results : {false, true}) {
        Alone r(results ? "alone-sent-results" : "alone-sent-level");
        r.player = 1;
        r.frame();
        r.day = {true, 4741};
        r.next_scene(true);
        CHECK(r.gate->may_send("facility_dailyrun_4741", 5000));
        if (results) r.next_scene(false, true);
        r.mod->set_alone(true);
        r.run(0.1);
        CHECK(!r.mod->asleep() && !app::day_used(4741) && !app::day_counts(4741) && app::day_counts(4742));
        r.begin();  // the next start of the game knows it too
        r.player++;
        r.day = {true, 4741};
        r.next_scene(true);
        CHECK(!app::day_used(4741) && !app::day_counts(4741) && app::day_counts(4742));
        r.day = {true, 4742};  // that of the next day, with the mod
        r.next_scene(true);
        CHECK(app::day_used(4742) && !app::day_used(4741) && !app::day_counts(4742));
    }
}

/// The hook does not go in, in another version of the game for example. Nobody could hold back a score then: so there is no game with others,
/// and alone he has that of the store, whatever he has chosen.
TEST(Alone_WithoutAGateNobodyPlaysTogether) {
    for (const char* settings : {"", "alone=off\n"}) {
        Alone r("alone-no-gate", settings, false);
        r.player = 1;
        r.frame();
        const std::string why = r.mod->why_no_game();
        CHECK(!why.empty() && r.said("told: " + why));
        check_readable(why);
        session::host();
        r.run(0.5);
        CHECK(r.state() == State::Idle);
        session::join("10.0.0.2");
        r.run(0.5);
        CHECK(r.state() == State::Idle && r.mod->asleep() && !r.mod->alone());
        r.mod->set_alone(true);
        r.next_scene(true);
        CHECK(r.mod->asleep() && Recorder::all().find("items.update") == std::string::npos);
    }
    Alone r("alone-a-gate", "");
    r.player = 1;
    r.frame();
    CHECK(r.mod->why_no_game().empty() && !r.mod->asleep());
}

/// Somebody has put the mod onto another version of the game by hand. Half of it would do something else there: enemies are taken for items, for
/// example. So he has the game of the store, and reads which version he needs. When the game does not say its version nobody is sent away.
TEST(Alone_InAnotherVersionOfTheGameItSleeps) {
    {
        Alone r("alone-newer", "", true, "20261221A");
        r.player = 1;
        r.frame();
        const std::string why = "This mod is for version 20261115D of the game. You have 20261221A.";
        CHECK_EQ(r.mod->why_no_game(), why);
        CHECK(r.said("told: " + why) && r.mod->asleep() && !r.mod->alone());
        check_readable(why);
        session::host();
        r.run(0.5);
        CHECK(r.state() == State::Idle);
        session::join("10.0.0.2");
        r.run(0.5);
        CHECK(r.state() == State::Idle);
        r.mod->set_alone(true);
        r.next_scene();
        CHECK(r.mod->asleep() && Recorder::all().find("items.update") == std::string::npos);
    }
    Alone r("alone-nobody-knows", "", true, kNoVersion);
    r.player = 1;
    r.frame();
    CHECK(r.mod->why_no_game().empty() && !r.mod->asleep());
}

/// He switches, hosts, joins, loses the host, goes from scene to scene and starts the game again, all by chance. A score goes out exactly when
/// the mod has slept and nobody was there or could have been, in every moment since before the scene began. Worked out here by looking on.
TEST(Alone_WhateverHeDoes) {
    std::mt19937 random(4711);
    const auto chance = [&](double p) { return std::uniform_real_distribution<double>(0, 1)(random) < p; };
    int sent = 0, kept = 0, lost = 0;
    for (int life = 0; life < 25; life++) {
        Alone r("alone-chance", chance(0.5) ? "alone=off\n" : "");
        r.player = 1;
        const auto spoiled = [&] {
            const State s = r.state();
            return !r.mod->asleep() || s == State::Hosting || s == State::Connected || s == State::Leaving || s == State::Reconnecting;
        };
        bool dirty = !r.mod->asleep();
        const auto ask = [&](const char* when) {
            const bool goes = r.counts();
            CHECK_MSG(goes == !dirty, "life %d, %s: %s", life, when, goes ? "it goes out and must not" : "it is held back");
            (goes ? sent : kept)++;
        };
        const auto frames = [&](int n) {
            for (int i = 0; i < n; i++) r.frame(), dirty |= spoiled();
        };
        const auto host_is_lost = [&] {  // and the way back to him begins
            r.net.cut(net::ipv4(10, 0, 0, 2), true, true);
            for (int i = 0; i < 70 && r.state() == State::Connected; i++) r.run(1), dirty |= spoiled();
            r.net.cut(net::ipv4(10, 0, 0, 2), false, false);
            for (int i = 0; i < 300 && r.state() == State::Connected; i++) r.frame(), dirty |= spoiled();
            lost += r.state() == State::Reconnecting;
            if (chance(0.5)) r.net.cut(net::ipv4(10, 0, 0, 2), true, true);
        };
        frames(1);
        for (int step = 0; step < 120; step++) {
            const int what = int(random() % 11);
            if (what == 0) r.mod->set_alone(chance(0.5));
            if (what == 1 && r.state() == State::Idle) session::host();
            if (what == 2) session::leave(), r.other.session.reset();
            if (what == 3 && r.state() == State::Hosting && !r.other.session) r.friend_joins();
            if (what == 4 && r.other.session && r.state() == State::Hosting) r.other.session->leave();
            if (what == 5 && r.state() == State::Idle) {
                net::SessionConfig c;
                c.me.name = "Bob";
                c.me.compat = compat(5);
                r.other.session = net::Session::host(r.net.open_at({net::ipv4(10, 0, 0, 2), net::kDefaultPort}), c, r.other);
                session::join("10.0.0.2");
            }
            if (what == 6 && r.state() == State::Connected && chance(0.5)) host_is_lost();
            if (what == 7) r.scene->rests = chance(0.7);
            if (what >= 8) {
                const bool results = chance(0.2);
                r.next = {results, true};
                TestClock::now += 0.0139, r.net.now += 0.0139;
                r.mod->frame_start();
                dirty |= spoiled();
                const u64 before = std::exchange(r.player, 0);
                r.mod->scene_unloaded();
                dirty = spoiled() || (results && dirty);
                ask("between two scenes");
                r.mod->frame_end();
                dirty |= spoiled();
                r.player = before + 1;
                Recorder::told.clear();
            }
            frames(1 + int(random() % 6));
            ask("in a scene");
        }
        CHECK(!r.said("asleep, and yet"));
        r.other.session.reset();
    }
    CHECK_MSG(sent > 100 && kept > 100 && lost > 0, "sent %d, kept %d, lost hosts %d", sent, kept, lost);
}

/// In the start screen the mod is awake while a run that he has hosted waits, in whatever profile, because "Continue" has to open it; and of itself it shows him nothing then. Everywhere
/// else, and with nothing that could go on from there, it sleeps. A profile that is deleted takes its note along all the same, and what is kept about the runs that its player has been in:
/// the next one in its place has been in none of them.
TEST(Alone_ARunWithOthersIsNoted) {
    for (const int note : {-1, 0, 1, 2, 3, 4}) {
        Alone r("alone-noted-" + std::to_string(note + 1));
        if (note == 3) r.write_kept(2);
        else if (note >= 0) r.write_note(note == 0 || note == 4, note == 2 || note == 4 ? 2 : 0);
        const bool waits = note == 0 || note == 4;
        r.begin();
        r.starts = true;
        r.player = 1;
        r.run(0.1);
        CHECK_MSG(r.mod->asleep() == !waits && !r.own_body.empty() && r.own_body.back() == !waits, "%d", note);
        r.next_scene();
        CHECK_MSG(r.mod->asleep() && r.mod->rest().clean() && r.own_body.back(), "%d", note);
        r.next_scene(false, false, true);
        r.run(0.1);
        CHECK_EQ(r.mod->asleep(), !waits);
        if (note < 2) continue;
        r.mod->forget_profile(2);
        r.run(0.1);
        CHECK(r.mod->asleep() && r.own_body.back());
        r.profile = 2;
        CHECK(!r.mod->noted() && r.mod->kept()->empty());
    }
}

/// "Go on" in the panel, while the mod is asleep in his hub: it wakes up, and only then the feature hears of it.
TEST(Alone_GoesOnWithItFromThePanel) {
    for (const bool hosted : {true, false}) {
        Alone r(hosted ? "alone-go-on-host" : "alone-go-on-guest");
        r.write_note(hosted);
        r.begin();
        r.player = 1;
        r.run(0.1);
        REQUIRE(r.mod->asleep());
        CHECK(r.mod->go_on().empty() && r.set_out.empty());
        r.scene->rests = false;  // he is on his way
        r.frame();
        CHECK(!r.mod->asleep() && r.set_out.size() == 1);
        r.run(1);
        CHECK(!r.mod->asleep() && r.set_out.size() == 1);
        if (!hosted) CHECK(r.mod->reunion().step() == Reunion::Step::Stopped);
        r.scene->rests = true;  // he is there
        r.run(0.1);
        CHECK(r.mod->asleep());
        // It does not go after all: he reads why, and it falls asleep again.
        r.stays_because = "Your game lacks something.";
        CHECK(r.mod->go_on().empty());
        r.run(0.1);
        CHECK(r.set_out.size() == 2 && r.said("told: Your game lacks something.") && r.mod->asleep());
        // The run is over before the next frame.
        r.stays_because.clear();
        CHECK(r.mod->go_on().empty());
        session::forget(77);
        r.run(0.1);
        CHECK(r.set_out.size() == 2 && r.said("told: That run is over.") && r.mod->asleep());
    }
}

/// He plays a noted run alone: a guest who has gone on with it, or its host when the others are gone. The mod sleeps there and does not see how he saves or loses it: as soon as he is out of
/// it the note goes all the same. If his game ends in the level he still has it, as with the mod; and also when he has opened his game there meanwhile, for then the feature knows.
TEST(Alone_TheRunEndsWithoutTheMod) {
    enum class How { Over, TurnsItOn, Crash, Opens, AnotherRun };
    for (const bool hosted : {true, false})
        for (const How how : {How::Over, How::TurnsItOn, How::Crash, How::Opens, How::AnotherRun}) {
            Alone r("alone-run-ends");
            r.write_note(hosted);
            r.begin();
            r.player = 1;
            r.scene->rests = false;
            r.own_run = true, r.plays_the_noted_run = how != How::AnotherRun;
            r.mod->set_alone(true);
            r.run(0.1);
            r.scene->rests = true;
            r.mod->set_alone(false);
            r.run(0.1);
            CHECK(r.mod->asleep() && r.mod->noted());
            r.next_scene(false, true);  // the results
            r.next_scene();             // and the next level
            CHECK(r.mod->asleep() && r.mod->noted());
            if (how == How::Crash) r.own_run = r.plays_the_noted_run = false, r.begin(), r.player++, r.run(0.1);
            if (how == How::Opens) {
                session::host();
                r.run(0.1);
                CHECK(!r.mod->asleep());
                session::leave();
                r.run(0.1);
            }
            r.next_scene(false, true);
            if (how == How::TurnsItOn) r.mod->set_alone(true), r.run(0.1);  // at the results the feature does not know any more which run it was
            r.own_run = r.plays_the_noted_run = false;
            r.next_scene();
            r.run(0.1);
            CHECK_MSG((r.mod->noted() == nullptr) == (how <= How::TurnsItOn), "%d, %d", hosted, int(how));
        }
}

/// His host goes on with their run. He is asleep in his hub: the search wakes nobody, and the game does. In an attempt that counts for a leaderboard nobody fetches him.
TEST(Alone_IsFetchedButNotOutOfAnAttempt) {
    Alone r("alone-fetched");
    r.write_note(false);
    r.begin();
    r.player = 1;
    r.frame();
    net::SessionConfig c;
    c.me.name = "Hanna";
    c.me.compat = compat(5);
    r.other.session = net::Session::host(r.net.open_at({net::ipv4(10, 0, 0, 2), net::kDefaultPort}), c, r.other);
    r.other.session->set_run(77);
    r.next_scene(true);
    REQUIRE(r.mod->asleep() && r.mod->attempt_counts());
    r.run(12);
    CHECK(r.state() == State::Idle && r.mod->asleep() && r.counts() && r.mod->reunion().step() == Reunion::Step::Resting);
    CHECK(!r.said("goes on with your run"));
    r.next_scene(false, true);  // its results
    CHECK(!r.mod->attempt_counts());
    r.next_scene();
    for (int i = 0; i < 240 && r.mod->reunion().step() != Reunion::Step::Soon; i++) r.frame();
    CHECK(r.mod->reunion().step() == Reunion::Step::Soon && r.mod->asleep());
    r.run(6);
    CHECK(r.state() == State::Connected && !r.mod->asleep());
}
