// The mod as a whole: start, order of a frame, what happens when parts of it are missing or fail, the end.
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <thread>

#include "child.hpp"
#include "game/schema.hpp"
#include "il2/error.hpp"
#include "run.hpp"
#include "mod/version.hpp"

#if defined(_WIN32)
#include <windows.h>
#endif

using namespace coop;
using namespace coop::mod;
using app::Role;
using session::State;

TEST(Mod_StartAndFirstScene) {
    Run r("mod-start");
    write_all(r.folder / "mod/coop.cfg", "name=Hanna\noff=nothing\n");
    r.start();
    REQUIRE(r.begun);
    CHECK_EQ(Recorder::all(), std::string("content.install items.install"));
    r.frame();
    r.frame();
    CHECK_EQ(Recorder::all(), std::string());  // no scene with a player yet: nothing is done
    r.player = 100;
    r.frame();
    CHECK_EQ(Recorder::all(), std::string("content.scene_ready items.scene_ready content.update items.update content.late items.late"));
    r.player = 200;  // the next scene
    TestClock::now += 5;
    r.mod->frame_start();
    CHECK(Recorder::all().starts_with("content.scene_leaving items.scene_leaving content.scene_ready"));
    CHECK(app::frame().number == 4 && app::frame().dt == 0.1f);
    r.mod->physics_step();
    r.mod->physics_step();
    CHECK_EQ(Recorder::all(), std::string("content.fixed items.fixed content.fixed items.fixed"));
    r.mod->frame_end();
    Recorder::told.clear();
    r.player = 0;
    r.frame();
    r.player = 300;
    r.frame();
    CHECK(Recorder::all().find("items.scene_ready") != std::string::npos);
    CHECK(r.mod->my_name() == "Hanna" && r.mod->has_a_name());
    CHECK(r.said(std::string("co-op mod ") + kVersion + " (build 1), game build game 1") && r.said("version of the game: 20261115D") && r.said("there is no feature with the name that stands in \"off\" as number") && !r.said("nothing\""));
    r.mod.reset();
    CHECK(session::state() == State::Idle && app::role() == Role::None);
    CHECK(r.log_text().find(std::string("co-op mod ") + kVersion + " (build 1)") != std::string::npos);
}

/// A load ends in the middle of a frame: from then on the features find nothing but dead objects.
TEST(Mod_TheSceneGoesInTheMiddleOfAFrame) {
    Run r("mod-middle");
    r.start();
    r.player = 1;
    r.frame();
    for (int way = 0; way < 3; way++) {
        const u64 next = u64(way) + 2;
        TestClock::now += 0.0139;
        r.mod->frame_start();
        Recorder::told.clear();
        if (way == 0) r.mod->scene_unloaded();  // of a room of the level: nothing
        CHECK(Recorder::told.empty());
        r.player = way == 2 ? 0 : next;
        if (way == 0) r.mod->scene_unloaded();
        if (way == 1) r.mod->physics_step();
        r.mod->frame_end();
        const std::string told = Recorder::all();
        CHECK_MSG(told.starts_with("content.scene_leaving items.scene_leaving") && told.find("scene_ready") == told.npos, "%d: %s", way, told.c_str());
        r.player = next;
        r.frame();
        CHECK(Recorder::all().starts_with("content.scene_ready items.scene_ready content.update"));
    }
    r.mod->goodbye();
    r.player = 0;
    r.mod->scene_unloaded();  // the end of the program unloads scenes too
    CHECK(Recorder::told.empty());
}

TEST(Mod_OneHalfOfTheFrameIsMissing) {
    Run r("mod-halves");
    r.start();
    r.player = 1;
    r.frame();
    Recorder::told.clear();
    for (int i = 0; i < 3; i++) {  // only the start comes
        TestClock::now += 0.0139;
        r.mod->frame_start();
    }
    CHECK_EQ(Recorder::told.size(), size_t(10));
    CHECK(Recorder::all().starts_with("content.update items.update content.late items.late content.update"));
    r.mod->frame_end();
    Recorder::told.clear();
    for (int i = 0; i < 3; i++) {  // only the end comes
        TestClock::now += 0.0139;
        r.mod->frame_end();
    }
    CHECK_EQ(Recorder::told.size(), size_t(12));
    CHECK_EQ(app::frame().number, u64(7));
}

TEST(Mod_AGameFromBeginningToEnd) {
    Run r("mod-game");
    r.start();
    r.player = 1;
    r.frame();
    CHECK(!files::exists(r.folder / "mod/coop-saves") && !files::exists(r.folder / "inside/coop-install.cfg"));  // nothing is written without a reason
    session::host();
    CHECK(session::state() == State::Idle);
    Recorder::told.clear();
    r.frame();
    CHECK(session::state() == State::Hosting && app::role() == Role::Host && app::self() == 0);
    CHECK(Recorder::all().starts_with("content.session_started items.session_started"));
    CHECK(r.rules.size() == 1 && r.rules[0].kind == 3 && r.rules[0].claimable);
    CHECK_EQ(files::numbered(r.folder / "mod/coop-saves").size(), size_t(1));
    CHECK(files::exists(r.folder / "inside/coop-install.cfg"));
    r.friend_joins();
    r.run(1);
    REQUIRE(session::players().size() == 2);
    CHECK(session::player(1) && session::player(1)->name == "Ayse" && session::player(3) == nullptr);
    CHECK(r.said("told: player 1 has joined.") && !r.said("Ayse"));
    CHECK_EQ(r.other.session->peers()[0].name, r.mod->my_name());
    CHECK(r.mod->my_name().starts_with("Player ") && !r.mod->has_a_name());
    r.run(12);
    CHECK_EQ(r.times("player 1: "), 1);  // the first ones soon, then the short log has them once a minute
    CHECK(r.said("items: 0.00 ms a frame, 0.0 at most; things 3"));
    r.run(50);
    CHECK_EQ(r.times("player 1: "), 1);
    r.run(10);
    CHECK_EQ(r.times("player 1: "), 2);
    CHECK(r.said("registry: 0 entities, 0 requests wait, 0.0 operations/s, 0 refused, 0 RESYNCS"));
    session::leave();
    Recorder::told.clear();
    r.frame();
    CHECK(session::state() == State::Idle && app::role() == Role::None && session::players().empty());
    CHECK(Recorder::all().starts_with("content.session_ended items.session_ended"));
    session::host();
    r.run(5);
    CHECK(session::state() == State::Hosting);
    CHECK_EQ(files::numbered(r.folder / "mod/coop-saves").size(), size_t(1));  // once per start
    CHECK(read_all(r.folder / "SaveData/Profile0/Economy.json.gz") == "money");
}

TEST(Mod_JoinRemembersTheAddress) {
    Run r("mod-join");
    r.start();
    r.player = 1;
    r.frame();
    session::join("10.0.0.2");
    r.frame();
    CHECK(session::state() == State::Connecting && settings().text(key::kLastHost) == "10.0.0.2");
    session::leave();
    r.frame();
    session::join("10.0.0.2:5000");
    r.frame();
    CHECK_EQ(settings().text(key::kLastHost), std::string("10.0.0.2:5000"));
    CHECK(r.said("asking a host in the same network") && !r.said("10.0.0.2"));
    session::leave();
    r.frame();
    r.content = 0;
    session::host();
    r.frame();
    CHECK_EQ(r.mod->session()->problem(), std::string("The game is still loading."));
    r.content = 5;
    r.excuse = "Finish the introduction first.";
    session::host();
    r.frame();
    CHECK_EQ(r.mod->session()->problem(), r.excuse);
}

TEST(Mod_NoGameWithoutTheFeatureThatFollows) {
    struct Scene : Recorder {
        Scene() : Recorder("scene") {}
    };
    Run r("mod-no-scene");
    r.start();
    r.mod->modules().add<Scene>();
    r.mod->modules().install();
    r.player = 1;
    r.frame();
    CHECK_EQ(r.mod->why_no_game(), std::string());
    r.mod->modules().switch_off("scene", Off::Errors);
    r.frame();
    CHECK_EQ(r.mod->why_no_game(), std::string("Without \"scene\" there can be no game. More in the options."));
    session::host();
    r.frame();
    CHECK(r.state() == State::Idle);
}

/// The folder of the mod is handed on with everything in it. The other headset is another one all the same, and
/// each keeps its own number for good.
TEST(Mod_ACopiedFolderIsAnotherHeadset) {
    Run first("mod-first");
    write_all(first.folder / "mod/coop.cfg", "name=Hanna\n");
    first.start();
    first.player = 1;
    first.frame();
    session::host();
    first.frame();
    session::leave();
    first.run(5);
    const u64 number = first.number_in_a_knock();
    CHECK(number != 0);
    CHECK_MSG(read_all(first.folder / "mod/coop.cfg").find("install") == std::string::npos, "%s", read_all(first.folder / "mod/coop.cfg").c_str());
    first.mod.reset();

    Run second("mod-second");
    std::filesystem::copy(std::filesystem::path(first.folder / "mod"), second.folder / "mod", std::filesystem::copy_options::recursive);
    second.start();
    second.player = 1;
    second.frame();
    const u64 other = second.number_in_a_knock();
    CHECK(other != 0 && other != number && second.mod->my_name() == "Hanna");
    second.start();
    second.frame();
    CHECK_EQ(second.number_in_a_knock(), other);
    second.mod.reset();

    first.start();
    first.frame();
    CHECK_EQ(first.number_in_a_knock(), number);
}

/// Log files are handed on when something goes wrong. Where a friend lives is not in them.
TEST(Mod_NoAddressesInTheLog) {
    Run r("mod-addresses");
    write_all(r.folder / "mod/coop.cfg", "last_host=203.0.113.8\nlog=debug\n");
    r.start();
    r.player = 1;
    r.frame();
    for (const char* address : {"203.0.113.9", "203.0.113.9:50123", "203.0.113.900"}) {
        session::join(address);
        r.run(12);
        CHECK_MSG(session::state() == State::Idle && !r.mod->session()->problem().empty(), "%s", address);
    }
    session::search(true);
    r.run(3);
    r.mod->goodbye();
    CHECK(r.said("asking a host on the internet") && r.said("told: Nobody answers"));
    for (const std::string& log : {r.log_text(), [] { std::string all; for (const std::string& line : Run::android) all += line + "\n"; return all; }()})
        for (const char* part : {".0.113", "113.9", "113.8"}) CHECK_MSG(log.find(part) == log.npos, "%s is in the log", part);
}

TEST(Mod_LeftOffInTheSettings) {
    Run r("mod-off");
    write_all(r.folder / "mod/coop.cfg", "off= Items\nlog=debug\n");
    r.start();
    CHECK(r.mod->modules().state(r.mod->modules().index_of("items")).off == Off::Setting && !app::works<Items>() && app::works<Content>());
    CHECK(r.said("3 features, off: items (left off in coop.cfg)"));
    r.player = 1;
    r.frame();
    Recorder::told.clear();
    CHECK(r.mod->switch_on("items") && !r.mod->switch_on("nobody"));
    r.frame();
    CHECK(Recorder::all().starts_with("items.install items.scene_ready content.update items.update"));
}

/// Not one gun was shared for an evening, and nobody read why.
TEST(Mod_SomethingIsOffAndAFriendComes) {
    Run r("mod-missing");
    write_all(r.folder / "mod/coop.cfg", "off=items\n");
    r.start();
    r.player = 1;
    r.run(1);
    const char* const mine = "told: Not shared with the others: guns. Turn on here: Options.";
    CHECK(!r.said("Not shared"));  // alone nothing is missed
    session::host();
    r.run(1);
    CHECK_EQ(r.times(mine), 1);
    r.friend_joins();
    r.run(2);
    REQUIRE(session::players().size() == 2);
    CHECK_EQ(r.times(mine), 2);
    auto& events = static_cast<FakeRegistry&>(app::registry()).events;
    REQUIRE(!events.empty() && events.back().first == coop::game::kMissing);
    const size_t sent = events.size();
    r.run(60);
    // What the other headset says of itself comes the same way, and is read with its name.
    r.mod->modules().event(nullptr, coop::game::kMissing, events.back().second, 1, 0);
    CHECK_EQ(r.times("told: Not shared with player 1: guns. Turn on there: Options."), 1);
    CHECK_EQ(r.times(mine), 2);
    // Nobody has the headset on. Then somebody puts it on.
    TestClock::now += 30, r.net.now += 30;
    r.run(4);
    CHECK_EQ(r.times("Not shared with player 1"), 2);
    CHECK_EQ(r.times(mine), 3);
    CHECK(r.mod->switch_on("items"));
    r.run(1);
    CHECK_EQ(events.size(), sent + 1);  // the others hear that it is on again
    CHECK(r.times(mine) == 3 && r.items->feature.on());
    // In the next world it is said to everybody who comes there, and who comes back is told like somebody new.
    r.mod->modules().switch_off("items", Off::Setting);
    r.run(1);
    CHECK_EQ(events.size(), sent + 2);
    r.mod->modules().world_opened();
    r.run(1);
    CHECK_EQ(events.size(), sent + 3);
    CHECK_EQ(r.times(mine), 3);
    r.other.session->leave();
    r.run(1);
    REQUIRE(session::players().size() == 1);
    r.other.session.reset();
    r.friend_joins();
    r.run(2);
    REQUIRE(session::players().size() == 2);
    CHECK_EQ(events.size(), sent + 4);
    CHECK_EQ(r.times(mine), 4);
}

TEST(Mod_AFeatureThatFailsIsToldToThePlayer) {
    Run r("mod-trip");
    r.start();
    r.player = 1;
    r.items->bad = "update";
    r.run(0.2);
    CHECK(!r.items->feature.on() && r.said("told: items is switched off after errors.") && r.said("items: update: "));
    r.items->bad.clear();
    r.mod->switch_on("items");
    r.run(0.1);
    CHECK(r.items->feature.on());
}

TEST(Mod_APartThatFailsIsNotTheWhole) {
    Run r("mod-part");
    r.start();
    r.player = 1;
    Feature part{"items"};
    for (u32 i = 0; i < part.trip_errors; i++) guard(part, "paint", [] { throw std::runtime_error("no colour"); });
    CHECK(!part.on() && r.items->feature.on());
    CHECK(r.said("told: Part of items is switched off after errors.") && !r.said("More in the options"));
}

/// After a crash the mod looks for a feature of the name that was at work, and says it to the player when a part gives up. So every guard has the name of a
/// feature that he can find in the options.
TEST(Mod_EveryPartHasTheNameOfItsFeature) {
    const std::filesystem::path source = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "src";
    std::set<std::string> features{"mod", "headset"};  // the last is asked by the mod itself, which reads by this name that it has crashed there (Gauge_ACrash)
    std::vector<std::pair<std::string, std::string>> parts;  // name, file
    const std::regex feature("Module\\(\"([^\"]+)\""), guards("\\bFeature\\b[^;()\\n]*\\{[^;\\n]*;"), name("\"([^\"]+)\"");
    const auto each = [](const std::string& text, const std::regex& what, auto&& f) {
        for (std::sregex_iterator it(text.begin(), text.end(), what), end; it != end; ++it) f(*it);
    };
    for (const char* folder : {"game", "mod"})
        for (const auto& file : std::filesystem::recursive_directory_iterator(source / folder)) {
            if (file.path().extension() != ".cpp" && file.path().extension() != ".hpp") continue;
            std::ostringstream all;
            all << std::ifstream(file.path()).rdbuf();
            const std::string text = all.str();
            each(text, feature, [&](const std::smatch& m) { features.insert(m[1]); });
            each(text, guards, [&](const std::smatch& m) { each(m[0].str(), name, [&](const std::smatch& n) { parts.emplace_back(n[1], file.path().filename().string()); }); });
        }
    CHECK_MSG(features.size() > 10 && parts.size() > 15, "%zu features, %zu guards", features.size(), parts.size());
    for (const auto& [part, file] : parts) CHECK_MSG(features.contains(part), "%s: a guard is called \"%s\", and no feature is", file.c_str(), part.c_str());
}

TEST(Mod_ErrorsOfTheNetworkEndTheGameOnly) {
    Run r("mod-network");
    r.start();
    r.player = 1;
    r.frame();
    session::host();
    r.run(0.1);
    REQUIRE(session::state() == State::Hosting);
    r.throws_when_receiving = true;
    r.run(0.1);
    CHECK(session::state() == State::Idle && app::role() == Role::None);
    CHECK(r.said("told: network is switched off after errors.") && r.said("told: The co-op game has failed and was ended."));
    CHECK_EQ(r.mod->session()->problem(), std::string("The co-op game has failed and was ended."));
    CHECK(app::works<Items>() && app::works<Content>());  // the others have only been told that it is over
    r.throws_when_receiving = false;
    session::host();
    r.run(0.1);
    CHECK(session::state() == State::Idle);
    check_readable(r.mod->why_no_game());
    CHECK(r.mod->switch_on("network"));
    r.run(0.1);
    CHECK(session::state() == State::Idle);  // the order of before is forgotten
    session::host();
    r.run(0.1);
    CHECK(session::state() == State::Hosting);  // as if nothing had happened
}

TEST(Mod_WhatFailsForEverIsGivenUp) {
    Run r("mod-recover");
    r.start();
    r.player = 1;
    r.frame();
    session::host();
    r.frame();
    r.throws_when_looking = true;
    Recorder::told.clear();
    r.run(1);
    CHECK(r.said("it stays off until the next start"));
    CHECK(r.mod->session() == nullptr && !app::works<Items>() && app::role() == Role::None);
    CHECK(Recorder::all().find("items.session_ended") != std::string::npos);
    session::host();
    r.run(0.1);
    CHECK(Recorder::told.empty() && session::state() == State::Idle);
}

/// Does nothing when the tests run as usual: a run of the whole mod that really crashes.
TEST(Child_WholeMod) {
    const std::string mode = testing::option("child", "");
    if (!mode.starts_with("whole")) return;
#if defined(_WIN32)
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#endif
    Run r(testing::option("folder"), TestFolder::AsItIs());
    static bool bad = mode == "whole-headset";  // at the first question, or after more than an hour
    if (mode.starts_with("whole-headset")) {
        r.headset.knows = [](Headset::Asked) { return !bad || *static_cast<volatile bool*>(nullptr); };
        r.headset.number = [](Headset::Asked) { return bad ? *static_cast<volatile float*>(nullptr) : std::optional<float>(0.5f); };
        r.headset.count = [](Headset::Asked) { return std::optional<i32>(1); };
    }
    r.start();
    r.player = 1;
    if (mode.starts_with("whole-headset")) {
        for (int i = 0; !bad && i < 40000; i++) r.frame(0.1);
        bad = true;
        r.run(3);
    }
    if (mode == "whole-evening") {
        session::host();
        for (int i = 0; i < 7000; i++) r.frame(0.05);
    }
    if (mode == "whole-gap" || mode == "whole-next-game" || mode.starts_with("whole-lost")) {
        // A guest: six minutes, then the network is gone for more than a minute, and he is back in. Or he leaves, and joins once more. Or the host is gone for good.
        const auto opens = [&] {
            net::SessionConfig c;
            c.me.name = "Bob";
            c.me.compat = compat(5);
            r.other.session = net::Session::host(r.net.open_at({net::ipv4(10, 0, 0, 2), net::kDefaultPort}), c, r.other);
        };
        const auto plays = [&](double seconds) {
            for (const double end = r.net.now + seconds; r.net.now < end;) r.frame(0.05);
        };
        opens();
        session::join("10.0.0.2");
        plays(360);
        if (session::state() != State::Connected) std::exit(40);
        if (mode.starts_with("whole-lost")) {
            if (mode == "whole-lost") {
                // He waits for him in vain.
                r.net.set_offline(net::ipv4(10, 0, 0, 2), true);
                plays(75);
                if (session::state() != State::Connected) std::exit(41);
                plays(230);
            } else {
                // The host does not know him any more, and is gone before he is in again.
                r.net.set_offline(net::ipv4(10, 0, 0, 1), true);
                plays(75);
                r.net.set_offline(net::ipv4(10, 0, 0, 1), false);
                for (int i = 0; i < 200 && session::state() == State::Connected; i++) r.frame(0.05);
                r.net.set_offline(net::ipv4(10, 0, 0, 2), true);
                plays(5);
                if (session::state() != State::Reconnecting) std::exit(41);
                if (mode == "whole-lost-cancelled") session::stop_waiting();
                else plays(60);
            }
            plays(1);
            if (session::state() != State::Idle) std::exit(42);
            if (mode == "whole-lost-next-game") session::host();
        } else if (mode == "whole-gap") {
            r.net.set_offline(net::ipv4(10, 0, 0, 1), true);
            plays(75);
            if (session::state() != State::Connected) std::exit(41);
            r.net.set_offline(net::ipv4(10, 0, 0, 1), false);
        } else {
            session::leave();
            plays(10);
            session::join("10.0.0.2");
        }
        plays(20);
        const State now = mode == "whole-lost-next-game" ? State::Hosting : mode.starts_with("whole-lost") ? State::Idle : State::Connected;
        if (session::state() != now) std::exit(43);
    }
    r.items->crashes = true;
    r.run(1);
}

TEST(Mod_ACrashAfterAGoodEvening) {
    Run r("mod-evening");
    CHECK(run_child("whole-evening", r.folder.path).badly);
    r.start();
    REQUIRE(r.begun);
    CHECK(r.said("the last run has crashed: ") && r.said("items has crashed the game after a time in which all was well, and stays on.") && r.said("3 features") && !r.said(", off: "));
    r.player = 1;
    r.run(1);
    const size_t items = r.mod->modules().index_of("items");
    CHECK(app::works<Items>() && r.mod->modules().state(items).crashed && !r.mod->modules().state(0).crashed && !r.said("told: "));
    r.mod.reset();
    CHECK(run_child("whole-crash", r.folder.path).badly);
    r.start();
    CHECK(r.said("off: items (crashed the game twice)"));
}

TEST(Mod_ACrashIsToldAtTheNextStart) {
    Run r("mod-crashed");
    CHECK(run_child("whole-crash", r.folder.path).badly);
    r.start();
    REQUIRE(r.begun);
    CHECK(r.said("the last run has crashed: ") && r.said("at work: items: update (inside mod: features)"));
    CHECK(r.said("off: items (crashed the game)") && !app::works<Items>());
    r.frame();
    CHECK(!r.said("told: "));  // nobody could see it
    r.player = 1;
    r.frame();
    CHECK(r.said("Co-op: items off") && r.said("told: The game has crashed in it. Turn on: co-op panel, Options."));
    CHECK(r.mod->switch_on("items"));
    r.frame();
    CHECK(app::works<Items>());
    r.mod.reset();

    CHECK(run_child("whole-crash", r.folder.path).badly);  // the second time: for good
    r.start();
    CHECK(r.said("off: items (crashed the game twice)"));
    r.start();
    CHECK(r.said("off: items (crashed the game twice)"));
    r.start("build 2");
    CHECK(!r.said("off: items") && app::works<Items>());  // another build begins with a clean sheet
}

/// Who has lost the host for a minute goes on with the same evening. A second game is another one: it can crash whenever one begins. And when nobody lets him in again his game has ended like any other.
TEST(Mod_ACrashAfterAGapInAGoodEvening) {
    for (const std::string how : {"gap", "next-game", "lost", "lost-cancelled", "lost-next-game"}) {
        Run r("mod-" + how);
        const Ended ended = run_child("whole-" + how, r.folder.path);
        CHECK_MSG(ended.badly, "%s: exit code %d", how.c_str(), ended.code);
        r.start();
        REQUIRE(r.begun);
        CHECK_MSG(r.said("stays on.") == (how == "gap") && r.said("off: items (crashed the game)") == (how != "gap"), "%s", how.c_str());
    }
}

TEST(Mod_GoodbyeFromAnotherThread) {
    for (const bool in_play : {false, true}) {
        Run r("mod-goodbye");
        r.start();
        r.player = 1;
        r.frame();
        session::host();
        r.frame();
        r.friend_joins();
        r.run(1);
        REQUIRE(session::players().size() == 2);
        if (in_play) r.running->send_to_all(Bytes{reinterpret_cast<const u8*>("a shot"), 6}, net::Delivery::ReliableOrdered);  // nobody will confirm it
        std::thread([&] { r.mod->goodbye(); }).join();
        CHECK(r.log_text().find("player 1 has joined") != std::string::npos);  // nothing waits in memory
        Recorder::told.clear();
        r.run(0.5);
        CHECK(Recorder::told.empty());  // nothing of the mod runs any more
        CHECK_MSG(r.other.session->state() == net::SessionState::Ended && r.other.session->end_reason() == net::EndReason::HostLeft, "in play: %d", int(in_play));
        // The app was only put aside for a while.
        r.run(3);
        CHECK(r.said("the game goes on") && session::state() == State::Idle && app::role() == Role::None);
        CHECK(Recorder::all().find("items.session_ended") != std::string::npos);
        session::host();
        r.run(4);
        CHECK(session::state() == State::Hosting);
    }
}

TEST(Mod_TwoStartsShareAJournal) {
    Run r("mod-journal");
    r.start();
    r.player = 1;
    r.frame();
    r.mod->goodbye();
    r.start();
    CHECK(!r.said("the last run"));
    r.frame();
    // A run that ends without a word while something is at work.
    {
        Journal journal;
        journal.open(r.folder / "inside/other.bin", 1);
        *journal.at_work() = journal.runs("items");
    }
    r.mod.reset();
    std::filesystem::rename(r.folder / "inside/other.bin", r.folder / "inside/coop-journal.bin");
    r.start();
    CHECK(r.begun && r.said("the last run ended while \"items\" was at work"));
}

TEST(Mod_HeavyWorkGoesFasterInTheDark) {
    Run r("mod-work");
    r.start();
    r.player = 1;
    r.frame();
    int steps = 0;
    for (int i = 0; i < 40; i++) work::add(r.items->feature, "build", 0, [&] { steps++; TestClock::now += 0.001; return true; });
    r.frame();
    CHECK_IN_RANGE(steps, 2, 3);
    r.black = true;
    steps = 0;
    r.frame();
    CHECK_IN_RANGE(steps, 12, 13);
}

/// What he is told goes into the log as somebody would write it, without the name: nor is anything left of what sets one apart in a line of the game and says whose shapes it has.
TEST(Mod_MessagesInTheLogWithoutTheirNames) {
    Run r("log-messages");
    write_all(r.folder / "mod/coop.cfg", "name=Hanna\n");
    r.start();
    r.player = 1;
    session::host();
    r.run(0.5);
    net::SessionConfig c;
    c.me.name = "田中直樹";
    c.me.shapes = letters::Shapes::Japan;
    c.me.compat = compat(5);
    r.other.session = net::Session::join(r.net.open_at({net::ipv4(10, 0, 0, 2), 40000}), {net::ipv4(10, 0, 0, 1), net::kDefaultPort}, c, r.other);
    r.run(3);
    r.mod.reset();
    const std::string log = r.log_text();
    CHECK(log.find("told: player 1 has joined.") != log.npos && log.find("Hanna") == log.npos);
    for (const char* part : {"田", "中", "直", "樹"}) CHECK(log.find(part) == log.npos);
    for (std::string_view rest = log; !rest.empty();) {
        const u32 sign = letters::take(rest);
        CHECK(!letters::is_begin(sign) && sign != letters::kEnd);
    }
}

/// Whatever somebody calls himself, and whatever he reads about others: no line has a name in it, whole or in part, in Android's log, in the file, or in what the next
/// start says about this one. Nor has an exception of the game.
TEST(Mod_NobodysNameInTheLog) {
    struct People {
        const char *mine, *his, *later;
        std::vector<const char*> parts;
    };
    const std::vector<People> all{
        {"Quillon Vex", "Zephyrine Okonkwo Jr.", "Brunhilde", {"Quillon", "Vex", "Zeph", "Okonk", "Jr.", "Brunh"}},
        {"Çağrı Şükrü", "Gülümser Iğdır", "Öykü", {"Çağrı", "ükrü", "Gülüm", "Iğd", "Öykü"}},
        {"高橋", "渡辺 さくら", "ミナト#7", {"高", "橋", "渡", "辺", "さく", "ミナト", "#7"}},
        {"محمد علي", "فاطمة 77", "ليلى", {"محمد", "علي", "فاط", "77", "ليلى"}},
        {"Quillon \\o/", "Zephyrine /TR/", "Brunhilde ttv://brunh", {"Quillon", "Zeph", "/TR/", "Brunh", "ttv"}},  // what looks like something else
        {"D:/ Quillon", "Zephyrine 77.88.99.11", "123456789012345 Brun", {"Quillon", "Zeph", "77.88", "Brun", "an address", "long number", "12345"}},
        {"joined", "The host", "is", {"The host", "joined has", "called is"}},  // words of the sentences themselves
    };
    int number = 0;
    for (const People& p : all) {
        Run r("mod-names-" + std::to_string(++number));
        write_all(r.folder / "mod/coop.cfg", std::string("name=") + p.mine + "\nname_shapes=japan\nlast_host=100.77.88.99\nrecent=203.0.113.4 " + p.later + "\nlog=debug\n");
        r.start();
        r.player = 1;
        const auto joins = [&](const char* name, u16 port, u64 compat) {
            net::SessionConfig c;
            c.me.name = name, c.me.shapes = letters::Shapes::Japan, c.me.compat = compat, c.me.install_id = 77, c.me.version = "0.1.2";
            r.other.session = net::Session::join(r.net.open_at({net::ipv4(10, 0, 0, 2), port}), {net::ipv4(10, 0, 0, 1), net::kDefaultPort}, c, r.other);
            r.run(2);
        };
        session::host();
        r.run(0.5);
        joins(p.his, 40000, compat(6));  // turned away
        r.other.session.reset();
        joins(p.his, 40001, compat(5));
        REQUIRE(session::players().size() == 2);
        r.mod->modules().event(nullptr, coop::game::kMissing, Bytes{reinterpret_cast<const u8*>("\1\0\0\0\1"), 5}, 1, 0);  // his items are off
        guard(r.items->feature, "try", [&] { throw il2::Error(il2::Error::Kind::Managed, log::plain(std::string("no key '") + p.his + "' in '/data/" + p.mine + "/x'")); });
        r.other.session->rename(p.later);
        r.run(1);
        r.mod->rename(p.his);
        r.other.session->leave();
        r.run(2);
        session::leave();
        r.run(8);
        // The other way round: he is the guest.
        net::SessionConfig c;
        c.me.name = p.later, c.me.compat = compat(5);
        r.other.session = net::Session::host(r.net.open_at({net::ipv4(10, 0, 0, 2), net::kDefaultPort}), c, r.other);
        session::join("10.0.0.2");
        r.run(1);
        CHECK_EQ(int(session::state()), int(State::Connected));
        r.other.session.reset();
        r.run(12);
        const int told = r.times("told: ");
        CHECK_MSG(told >= 7, "%d", told);
        for (const char* line : {"told: a player cannot join: ", "told: player 1 has joined.", "told: Not shared with player 1: guns.", "told: a player is now called player 1.", "told: You are in the game of player 0."})
            CHECK_MSG(r.said(line) || p.his == all.back().his, "%s: %s", p.his, line);
        CHECK_MSG(r.said("told: a player has left.") || p.his == all.back().his, "%s", p.his);  // whole: joining and leaving are not the same
        std::string log = [] {
            std::string text;
            for (const std::string& line : Run::android) text += line + "\n";
            return text;
        }();
        r.start();  // and what it says about the last one
        r.mod.reset();
        log += r.log_text();
        for (const char* part : p.parts) CHECK_MSG(log.find(part) == log.npos, "%s is in the log: %s", part, log.substr(log.rfind('\n', log.find(part)) + 1, 160).c_str());
        for (const char* part : {"100.77.88", "203.0.113", "10.0.0.2"}) CHECK_MSG(log.find(part) == log.npos, "%s is in the log", part);
    }
}

/// What an exception of the game says about somebody, by whatever name it knows him; and what is only like a name stays: without it nobody finds the fault.
TEST(Mod_NamesInAnException) {
    Run r("mod-exception");
    write_all(r.folder / "mod/coop.cfg", "name=Quillon Vex\nlog=debug\n");
    r.start();
    r.player = 1;
    r.run(0.1);
    const auto becomes = [&](const std::string& text, const std::string& what) { CHECK_MSG(log::plain(text) == what, "%s", log::plain(text).c_str()); };
    r.mod->rename("Bo");
    becomes("no key 'Quillon Vex' or 'Bo' in Bo", "no key 'my player' or 'my player' in Bo");  // his name of before; one of two letters where it stands by itself
    r.mod->rename("Player");
    const std::string stack = "System.NullReferenceException: x\n  at Footlong.Player.TakeDamage (Footlong.DamageSummary d) \n  at Player.Hit () \n  at A+Player..ctor () \n  at Footlong.Player+<Die>d__3.MoveNext ()";
    becomes(stack, stack);
    becomes("Player is not there, nor is 'Player', Player. Player.json", "my player is not there, nor is 'my player', my player. my player.json");
    r.mod->rename("\xD7\x93\xD7\xA0\xD7\x99\xD7\x90\xD7\x9C");  // from right to left: the game has it as it is drawn
    becomes("no letters for '\xD7\x9C\xD7\x90\xD7\x99\xD7\xA0\xD7\x93'", "no letters for 'my player'");
}

/// Somebody hosts, his friend comes, the connection is bad, and after less than a minute he is gone. For that fault people send their log, and it is the short one.
TEST(Mod_AShortGameInTheShortLog) {
    for (const bool hosts : {true, false}) {
        Run r(hosts ? "mod-short-host" : "mod-short-guest");
        write_all(r.folder / "mod/coop.cfg", "log=info\n");
        r.start();
        r.player = 1;
        r.run(5);
        if (hosts) {
            session::host();
            r.run(1);
            r.friend_joins();
        } else {
            net::SessionConfig c;
            c.me.name = "Ayse", c.me.compat = compat(5);
            r.other.session = net::Session::host(r.net.open_at({net::ipv4(10, 0, 0, 2), net::kDefaultPort}), c, r.other);
            session::join("10.0.0.2");
        }
        const char* way = hosts ? "player 1: " : "player 0: ";
        r.run(9);
        REQUIRE(session::players().size() == 2);
        CHECK_EQ(r.times(way), 0);
        r.run(3);
        CHECK_EQ(r.times(way), 1);
        CHECK_EQ(r.times("registry: "), 1);
        r.run(30);
        r.other.session.reset();  // without a word: his headset is off
        r.run(40);
        CHECK_EQ(r.times(hosts ? "net: the way to player 1 until now: " : "net: the way to player 0 until now: "), 1);
        session::leave();
        r.items->counted = "things 5";
        r.run(2);
        CHECK(r.times("registry: ") >= 2);
        CHECK(!hosts || r.said("; things 5"));
        const int before = r.times("registry: ");
        r.run(130);
        CHECK_EQ(r.times("registry: "), before);  // alone nobody has any
        // The next one is as the first.
        if (!hosts) continue;
        session::host();
        r.run(1);
        r.friend_joins();
        r.run(12);
        CHECK_EQ(r.times(way), 2);
        std::thread([&] { r.mod->goodbye(); }).join();  // he quits the game
        CHECK_EQ(r.times(way), 3);
    }
}

/// The disk of the headset is full for some time. Whoever looks into the file, or into Android's log, finds out what has become of the lines.
TEST(Mod_TheLogAndAFullDisk) {
    static std::atomic<bool> full = false;
    full = false;
    Run r("mod-full");
    write_all(r.folder / "mod/coop.cfg", "log=info\n");
    r.disk = [] { return !full; };
    r.start();
    r.player = 1;
    /// Seconds of the game, until the thread of the log has come so far.
    const auto until = [&](auto&& f) {
        return soon([&] {
            r.run(1.05);
            return f();
        });
    };
    r.run(2);
    CHECK(r.mod->has_its_own_log());
    full = true;
    for (int i = 0; i < 3; i++) COOP_ERROR("trouble %d", i);
    CHECK(until([&] { return r.said("log: the disk takes nothing."); }));
    CHECK(!r.mod->has_its_own_log());  // Android's log has everything now
    r.run(5);
    full = false;
    CHECK(until([&] { return r.said("log: the disk takes the log again"); }));
    CHECK(r.mod->has_its_own_log());
    CHECK(r.times("log: the disk takes nothing.") == 1 && r.times("log: the disk takes the log again") == 1);
    r.mod.reset();
    const std::string all = r.log_text();
    for (const char* line : {"E trouble 0\n", "E trouble 2\n", "W log: the disk takes nothing.", "W log: the disk takes the log again\n"}) CHECK_MSG(all.find(line) != all.npos, "%s", line);
}

/// Whatever stands behind name_shapes: one of the five words, or nobody has said anything. The log says that it was none, and not what it was.
TEST(Mod_AnyWordForTheShapes) {
    using letters::Shapes;
    for (const std::string& value : {std::string("japan,china"), std::string(60000, 'j'), std::string("ja\0pan", 6), std::string("\xFF\xFE"), std::string("日本"), std::string("=japan"), std::string("1"), std::string("\"japan\"")}) {
        Run r("word-for-the-shapes");
        write_all(r.folder / "mod/coop.cfg", "name=割\nname_shapes=" + value + "\n");
        r.start();
        CHECK_MSG(r.mod->my_shapes() == Shapes::Unsaid && r.mod->my_name() == "割" && r.said("counts as not said"), "%s", value.substr(0, 20).c_str());
        CHECK(value.size() < 3 || !r.said(value.substr(0, 8)));
    }
    for (const auto& [file, wanted] : {std::pair{"\xEF\xBB\xBFname_shapes= JAPAN\t# x\r\nname=割\r\n", Shapes::Japan}, {"name_shapes=japan\nname=割\nname_shapes=\n", Shapes::Unsaid}, {"name_shapes=\nname=割\nname_shapes=taiwan\n", Shapes::Taiwan}}) {
        Run r("word-for-the-shapes");
        write_all(r.folder / "mod/coop.cfg", file);
        r.start();
        CHECK_MSG(r.mod->my_shapes() == wanted && !r.said("counts as not said"), "%s", file);
    }
}
