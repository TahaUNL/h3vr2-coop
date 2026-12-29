// What the features are told, in which order, by kind and event, and what happens when one of them fails.
#include "fakes.hpp"
#include "helpers.hpp"
#include "il2/error.hpp"
#include "mod/app.hpp"
#include "mod/work_queue.hpp"

using namespace coop;
using namespace coop::mod;
using app::Role;

namespace {

constexpr rep::Kind kItem = 3, kEnemy = 4, kPlayer = 2;

struct Content : Recorder {
    Content() : Recorder("content") {}
};
struct Items : Recorder {
    Items() : Recorder("items", {kItem}, {1, 2}) {}
};
struct Bodies : Recorder {
    Bodies() : Recorder("bodies", {kPlayer, kItem}, {2, 30}) {}
};
struct Sound : Recorder {
    Sound() : Recorder("sound", {}, {70}) {}
};

struct Bench {
    TestClock clock;
    TestLog log;
    WorkQueue queue;
    Modules modules{queue};
    FakeRegistry registry;
    Content& content = modules.add<Content>();
    Items& items = modules.add<Items>();
    Bodies& bodies = modules.add<Bodies>();
    Frame frame;

    Bench() {
        Recorder::told.clear();
        g_app = {&modules, {}, nullptr};
    }
    ~Bench() { g_app = {}; }

    void to_the_middle_of_a_game() {
        modules.install();
        modules.session_started(Role::Client, registry);
        modules.world_opened();
        modules.scene_ready();
        Recorder::told.clear();
    }
    void fail(Recorder& r, const char* what, int times) {
        r.bad = what;
        for (int i = 0; i < times; i++) modules.update(frame);
        r.bad.clear();
        Recorder::told.clear();
    }
};

}  // namespace

TEST(Modules_LifeInTheFixedOrder) {
    Bench b;
    b.modules.install();
    CHECK_EQ(Recorder::all(), std::string("content.install items.install bodies.install"));
    b.modules.install();
    CHECK_EQ(Recorder::all(), std::string());  // once
    b.modules.scene_ready();
    CHECK_EQ(Recorder::all(), std::string("content.scene_ready items.scene_ready bodies.scene_ready"));
    CHECK(app::role() == Role::None && !app::in_world());
    CHECK_THROWS(app::registry(), il2::Error);
    b.modules.session_started(Role::Host, b.registry);
    CHECK_EQ(Recorder::all(), std::string("content.session_started items.session_started bodies.session_started"));
    CHECK(app::is_host() && &app::registry() == &b.registry && app::self() == 1);
    b.modules.world_opened();
    CHECK_EQ(Recorder::all(), std::string("content.world_opened items.world_opened bodies.world_opened"));
    b.modules.world_opened();
    CHECK_EQ(Recorder::all(), std::string("content.world_opened items.world_opened bodies.world_opened"));  // every new one
    b.modules.look_after();
    b.modules.update(b.frame);
    b.modules.fixed(b.frame);
    b.modules.late(b.frame);
    CHECK_EQ(Recorder::all(), std::string("content.update items.update bodies.update content.fixed items.fixed bodies.fixed "
                                          "content.late items.late bodies.late"));
    b.modules.scene_leaving();
    CHECK_EQ(Recorder::all(), std::string("content.scene_leaving items.scene_leaving bodies.scene_leaving"));
    b.modules.session_ended();
    CHECK_EQ(Recorder::all(), std::string("content.session_ended items.session_ended bodies.session_ended"));
    CHECK(app::role() == Role::None && app::self() == 0);
    b.modules.session_ended();
    b.modules.scene_leaving();
    CHECK_EQ(Recorder::all(), std::string());
}

TEST(Modules_RegistryCallbacksGoToWhoNamedTheKind) {
    Bench b;
    FakeEntity item{41, kItem}, player{42, kPlayer}, enemy{43, kEnemy};
    b.modules.install();
    b.modules.spawned(item);  // nobody has been told of a session
    Recorder::told.clear();
    b.modules.session_started(Role::Client, b.registry);
    Recorder::told.clear();
    b.modules.spawned(item);
    b.modules.spawned(player);
    b.modules.spawned(enemy);
    CHECK_EQ(Recorder::all(), std::string("items.spawned41 bodies.spawned41 bodies.spawned42"));
    b.modules.state_changed(player, 5);
    b.modules.streamed(item, 6);
    b.modules.owner_changed(player, 0, {});
    b.modules.despawned(item);
    CHECK_EQ(Recorder::all(), std::string("bodies.state_changed5 items.streamed6 bodies.streamed6 bodies.owner_changed42 "
                                          "items.despawned41 bodies.despawned41"));
    b.modules.peer_joined(2);
    b.modules.peer_silent(2, true);
    b.modules.peer_left(2);
    CHECK_EQ(Recorder::told.size(), size_t(9));
    Recorder::told.clear();
    // A group is told once, to everybody who named one of its kinds.
    rep::Entity* mixed[] = {&enemy, &player};
    rep::Entity* strangers[] = {&enemy};
    b.modules.refused(mixed, {});
    b.modules.refused(strangers, {});
    CHECK_EQ(Recorder::all(), std::string("bodies.refused2"));
}

TEST(Modules_EventsGoToWhoNamedThem) {
    Bench b;
    b.modules.add<Sound>();
    b.to_the_middle_of_a_game();
    FakeEntity enemy{43, kEnemy};
    b.modules.event(&enemy, 1, {}, 0, 0);  // the kind of the entity does not matter
    b.modules.event(nullptr, 2, {}, 0, 0);
    b.modules.event(nullptr, 70, {}, 0, 0);
    b.modules.event(nullptr, 99, {}, 0, 0);
    CHECK_EQ(Recorder::all(), std::string("items.event1 items.event2 bodies.event2 sound.event70"));
}

TEST(Modules_OneNoIsEnough) {
    Bench b;
    b.to_the_middle_of_a_game();
    FakeEntity item{41, kItem}, enemy{43, kEnemy};
    rep::Entity* group[] = {&item};
    rep::Entity* nobodys[] = {&enemy};
    CHECK(b.modules.approve(1, group, {}) && b.modules.approve(1, nobodys, {}));
    b.bodies.says_yes = false;
    CHECK(!b.modules.approve(1, group, {}));
    CHECK(b.modules.approve(1, nobodys, {}));
    b.bodies.bad = "approve";  // no answer is no "no"
    CHECK(b.modules.approve(1, group, {}));
}

TEST(Modules_WeightsAreMultiplied) {
    Bench b;
    b.to_the_middle_of_a_game();
    FakeEntity item{41, kItem}, enemy{43, kEnemy};
    b.items.weight = 0.5f;
    CHECK_EQ(b.modules.priority(item, 1), 0.5f);  // the other one says 1, which changes nothing
    b.bodies.weight = 4;
    CHECK_EQ(b.modules.priority(item, 1), 2.0f);
    b.bodies.weight = std::nanf("");
    CHECK_EQ(b.modules.priority(item, 1), 0.5f);
    b.bodies.weight = -1;
    CHECK_EQ(b.modules.priority(item, 1), 0.5f);
    CHECK_EQ(b.modules.priority(enemy, 1), 1.0f);
}

TEST(Modules_AFailureStaysWithTheOneWhoFails) {
    Bench b;
    b.to_the_middle_of_a_game();
    b.items.bad = "*";
    b.modules.update(b.frame);
    CHECK_EQ(Recorder::all(), std::string("content.update items.update bodies.update"));
    CHECK(b.items.feature.errors == 1 && b.items.feature.on() && b.bodies.feature.errors == 0);
}

TEST(Modules_WhoTripsGivesEverythingBack) {
    Bench b;
    b.to_the_middle_of_a_game();
    b.queue.add(b.items.feature, "build", 0, [] { return true; }, work::Lives::Game);
    b.fail(b.items, "update", 5);
    CHECK(!b.items.feature.on());
    b.modules.look_after();
    CHECK_EQ(Recorder::all(), std::string("items.session_ended items.scene_leaving"));
    CHECK(!b.items.feature.on() && b.queue.waiting() == 0);
    CHECK(b.modules.state(1).off == Off::Errors && std::string(b.modules.state(1).last_error).find("asked to fail") != std::string::npos);
    b.modules.look_after();
    b.modules.update(b.frame);
    FakeEntity item{41, kItem};
    b.modules.spawned(item);
    CHECK_EQ(Recorder::all(), std::string("content.update bodies.update bodies.spawned41"));
    CHECK(!app::works<Items>() && app::works<Bodies>() && !app::works<Sound>());
    CHECK(&app::get<Items>() == &b.items);
    CHECK_THROWS(app::get<Sound>(), il2::Error);
}

TEST(Modules_SwitchedOnAgainItHearsWhatItHasMissed) {
    Bench b;
    b.to_the_middle_of_a_game();
    b.fail(b.items, "update", 5);
    b.modules.look_after();
    Recorder::told.clear();
    CHECK(b.modules.switch_on("Items"));
    CHECK_EQ(Recorder::all(), std::string());  // not in the middle of a frame
    b.modules.look_after();
    CHECK_EQ(Recorder::all(), std::string("items.session_started items.world_opened items.scene_ready items.resynced"));
    CHECK(b.modules.state(1).off == Off::No);
    CHECK(!b.modules.switch_on("nobody"));

    // Tripped, and on again before anybody has looked: it must have given everything back in between.
    b.fail(b.items, "update", 5);
    b.modules.switch_on("items");
    b.modules.look_after();
    CHECK_EQ(Recorder::all(), std::string("items.session_ended items.scene_leaving items.session_started items.world_opened "
                                          "items.scene_ready items.resynced"));
}

TEST(Modules_ATrippedOneStillForgetsTheScene) {
    Bench b;
    b.to_the_middle_of_a_game();
    b.fail(b.items, "update", 5);
    b.modules.scene_leaving();  // in the same frame, before anybody has looked
    CHECK_EQ(Recorder::all(), std::string("content.scene_leaving items.scene_leaving bodies.scene_leaving"));
    b.modules.session_ended();
    CHECK_EQ(Recorder::all(), std::string("content.session_ended items.session_ended bodies.session_ended"));
    b.modules.look_after();
    CHECK_EQ(Recorder::all(), std::string());
}

TEST(Modules_AddedWithoutTheirType) {
    Bench b;
    b.modules.add(std::make_unique<Recorder>("world"));
    b.modules.add(nullptr);
    CHECK(b.modules.count() == 4 && app::works("World") && !app::works("sound") && app::works("items"));
    b.modules.install();
    CHECK_EQ(Recorder::all(), std::string("content.install items.install bodies.install world.install"));
    b.modules.switch_off("world", Off::Errors);
    CHECK(!app::works("world"));
    CHECK_THROWS(app::get<Sound>(), il2::Error);
    g_app = {};
    CHECK(!app::works("items"));
}

TEST(Modules_LeftOffFromTheStart) {
    Bench b;
    CHECK(b.modules.switch_off("Items", Off::Crashed) && !b.modules.switch_off("nobody", Off::Setting));
    b.modules.install();
    b.modules.session_started(Role::Host, b.registry);
    CHECK_EQ(Recorder::all(), std::string("content.install bodies.install content.session_started bodies.session_started"));
    CHECK(b.modules.state(1).off == Off::Crashed);
    b.modules.switch_on("items");
    b.modules.look_after();
    CHECK_EQ(Recorder::all(), std::string("items.install items.session_started"));
}

TEST(Modules_WhatCannotBeInstalledIsNeverTriedAgain) {
    Bench b;
    b.items.bad = "install";
    b.modules.install();
    b.items.bad.clear();
    CHECK(b.modules.state(1).off == Off::Unfit && !app::works<Items>());
    b.modules.scene_ready();
    b.modules.update(b.frame);
    CHECK_EQ(Recorder::all(), std::string("content.install items.install bodies.install content.scene_ready bodies.scene_ready "
                                          "content.update bodies.update"));
    CHECK(!b.modules.switch_on("items"));
    b.modules.look_after();
    CHECK_EQ(Recorder::all(), std::string());
    CHECK_EQ(TestLog::count("items cannot run here"), 1);
}

TEST(Modules_TheRegistryCanBeReadToTheEnd) {
    struct Reader : Module {
        bool could_read = false, had_a_role = true;
        Reader() : Module("reader") {}
        void session_ended() override {
            could_read = app::registry().self() == 1;
            had_a_role = app::role() != Role::None;
        }
    };
    Bench b;
    Reader& reader = b.modules.add<Reader>();
    b.to_the_middle_of_a_game();
    b.modules.switch_off("reader", Off::Errors);  // alone, while the game goes on
    b.modules.look_after();
    CHECK(reader.could_read && !reader.had_a_role && app::is_client());
    b.modules.switch_on("reader");
    b.modules.look_after();
    reader.could_read = false, reader.had_a_role = true;
    b.modules.session_ended();
    CHECK(reader.could_read && !reader.had_a_role);
    CHECK_THROWS(app::registry(), il2::Error);
}

TEST(Modules_AWorldOpenedByAFeatureReachesAll) {
    // The scene feature opens the world from inside its own session_started(); the ones after it in the
    // order have not been told of the session yet.
    struct Scene : Recorder {
        Modules* modules = nullptr;
        Scene() : Recorder("scene") {}
        void session_started() override {
            Recorder::session_started();
            modules->world_opened();
        }
    };
    TestClock clock;
    WorkQueue queue;
    Modules modules{queue};
    FakeRegistry registry;
    modules.add<Content>();
    modules.add<Scene>().modules = &modules;
    modules.add<Items>();
    modules.install();
    Recorder::told.clear();
    modules.session_started(Role::Host, registry);
    CHECK_EQ(Recorder::all(), std::string("content.session_started scene.session_started content.world_opened scene.world_opened "
                                          "items.session_started items.world_opened items.resynced"));
}

TEST(Modules_JobsEndWithTheirWorld) {
    Bench b;
    b.to_the_middle_of_a_game();
    auto job = [&](work::Lives lives) { return b.queue.add(b.items.feature, "x", 0, [] { return false; }, lives); };
    const JobId w1 = job(work::Lives::World);
    b.modules.world_opened();
    CHECK(!b.queue.pending(w1));
    const JobId w2 = job(work::Lives::World), s = job(work::Lives::Session);
    b.modules.scene_leaving();
    CHECK(!b.queue.pending(w2) && b.queue.pending(s));
    b.modules.session_ended();
    CHECK(!b.queue.pending(s));
}

TEST(Modules_TimeIsMeasured) {
    Bench b;
    b.to_the_middle_of_a_game();
    b.items.takes = 0.005;
    for (int i = 0; i < 100; i++) {
        TestClock::now += 0.0139;
        b.modules.update(b.frame);
        b.items.takes = i == 50 ? 0.009 : 0.001;
        b.modules.late(b.frame);
        b.items.takes = 0.005;
    }
    CHECK_EQ(TestLog::count("slow: items: update took 5.0 ms"), 1);  // once in ten seconds
    const std::vector<std::string> lines = b.modules.numbers();
    REQUIRE(lines.size() == 3);  // all have numbers of their own
    CHECK_EQ(lines[1], std::string("items: 6.08 ms a frame, 14.0 at most; things 3"));
    CHECK_EQ(lines[0], std::string("content: 0.00 ms a frame, 0.0 at most; things 3"));
    b.modules.session_ended();
    CHECK(b.modules.numbers().empty());  // counted from the last time

    // Alone nobody has anything of his own to say, and whoever takes next to nothing gets no line. What they take together is in one, so that the lines add up to the whole mod.
    b.modules.late(b.frame), b.modules.numbers();  // the end of the session is over
    for (int i = 0; i < 100; i++) {
        b.items.takes = 0.002, b.content.takes = 0.00001, b.bodies.takes = i == 7 ? 0.0002 : 0.00001;
        b.modules.update(b.frame);
        b.items.takes = b.content.takes = b.bodies.takes = 0;
        b.modules.late(b.frame);
    }
    const std::vector<std::string> alone = b.modules.numbers();
    REQUIRE(alone.size() == 2);
    CHECK_EQ(alone[0], std::string("items: 2.00 ms a frame, 2.0 at most"));
    CHECK_EQ(alone[1], std::string("the rest of the mod: 0.02 ms a frame, 0.2 at most; 2 features"));

    b.frame.black = true;
    TestClock::now += 100;
    b.modules.update(b.frame);
    CHECK_EQ(TestLog::count("slow:"), 1);  // nobody sees it
}

/// Every line of the regular numbers costs room: nobody has one who counts nothing, or has nothing new to say. How long somebody takes stands in the long log only.
TEST(Modules_WhoHasNothingToSaySaysNothing) {
    Bench b;
    b.to_the_middle_of_a_game();
    b.content.counted = "0 things, 0.0 seen", b.bodies.counted = "";
    const auto a_frame = [&](double items) {
        b.items.takes = items;
        b.modules.update(b.frame);
        b.items.takes = 0;
        b.modules.late(b.frame);
    };
    a_frame(0);
    CHECK((b.modules.numbers() == std::vector<std::string>{"items: 0.00 ms a frame, 0.0 at most; things 3"}));
    a_frame(0);
    CHECK(b.modules.numbers().empty());  // the same as before
    a_frame(0.001);
    CHECK((b.modules.numbers() == std::vector<std::string>{"items: 1.00 ms a frame, 1.0 at most"}));
    a_frame(0.001);
    CHECK(b.modules.numbers(true).empty());
    b.items.counted = "things 4";
    a_frame(0.001);
    CHECK((b.modules.numbers(true) == std::vector<std::string>{"items: 1.00 ms a frame, 1.0 at most; things 4"}));
    b.items.counted = "things 0";  // all of them are gone: whoever has read "4" hears it once
    CHECK((b.modules.numbers(true) == std::vector<std::string>{"items: 0.00 ms a frame, 0.0 at most; things 0"}));
    CHECK(b.modules.numbers(true).empty());
    b.items.counted = "things 4", b.modules.numbers(true);
    b.items.counted = "";  // … or he has no numbers at all any more
    CHECK((b.modules.numbers(true) == std::vector<std::string>{"items: 0.00 ms a frame, 0.0 at most; nothing"}));
    CHECK(b.modules.numbers(true).empty());
    b.items.counted = "things 4", b.modules.numbers(true);
    b.modules.session_ended();
    CHECK(b.modules.numbers(true).empty());  // the next game begins with nothing
    b.modules.session_started(Role::Host, b.registry);
    CHECK((b.modules.numbers(true) == std::vector<std::string>{"items: 0.00 ms a frame, 0.0 at most; things 4"}));
    b.fail(b.items, "update", 1);
    CHECK((b.modules.numbers(true) == std::vector<std::string>{"items: 0.00 ms a frame, 0.0 at most, errors 1"}));
}

TEST(App_AsksTheFeatures) {
    Bench b;
    b.to_the_middle_of_a_game();
    FakeEntity item{41, kItem};
    b.registry.entities[41] = &item;
    Pose pose;
    CHECK(!app::pose_of(41, 0, pose) && !app::pose_of(99, 0, pose));
    b.bodies.shows = true;
    b.bodies.pose.p = {1, 2, 3};
    CHECK(app::pose_of(41, 0, pose) && pose.p.y == 2);
    b.items.shows = true;  // comes first
    b.items.pose.p = {4, 5, 6};
    CHECK(app::pose_of(41, 0, pose) && pose.p.y == 5);
    b.items.bad = "*";  // fails: the next one is asked
    CHECK(app::pose_of(41, 0, pose) && pose.p.y == 2);

    Identity identity;
    CHECK(!app::identify(nullptr, identity));
    CHECK(app::identify(reinterpret_cast<::game::Collider*>(8), identity) && identity.part == 7);
    b.bodies.shows = false;
    CHECK(!app::identify(reinterpret_cast<::game::Collider*>(8), identity));

    CHECK(app::in_world());
    b.registry.my_phase = rep::PeerPhase::Loading;  // a host whose scene is still changing
    CHECK(!app::in_world());
    b.registry.my_phase = rep::PeerPhase::InWorld;
    b.registry.readable = false;
    CHECK(!app::in_world());
}
