// Session machine, registry and features together, over the simulated network: what the features of a host
// and of a guest hear, from the first moment to the last.
#include "fakes.hpp"
#include "helpers.hpp"
#include "mod/game.hpp"
#include "mod/session_control.hpp"
#include "mod/work_queue.hpp"
#include "net/sim_network.hpp"

using namespace coop;
using namespace coop::mod;
using app::Role;
using session::State;

namespace {

constexpr rep::Kind kItem = 3;
constexpr rep::EventKind kShot = 10;

/// Opens the world as a host, and is there at once as a guest: what the scene feature does in the game.
struct Scene final : Recorder {
    bool there = true;  // the scene of the world stands here
    Modules* modules = nullptr;
    bool ready_for_it = false;
    Scene() : Recorder("scene") {}
    void session_started() override {
        Recorder::session_started();
        if (modules->role() == Role::Host) modules->registry()->open_world(Bytes{reinterpret_cast<const u8*>("hub"), 3});
    }
    void world_opened() override {
        Recorder::world_opened();
        ready_for_it = false;
    }
    void update(const Frame&) override {
        if (modules->role() == Role::None || ready_for_it || !there || modules->registry()->world() == 0) return;
        ready_for_it = modules->registry()->world_ready(modules->registry()->world());
    }
    void late(const Frame&) override {}
};

struct Items final : Recorder {
    Modules* modules = nullptr;
    Items() : Recorder("items", {kItem}, {kShot}) {}
    void update(const Frame&) override {}
    void late(const Frame&) override {}
    std::vector<rep::KindRules> rules() const override { return {{.kind = kItem, .name = "item", .anyone_creates = true, .claimable = true}}; }
};

struct Machine final : SessionPort {
    net::SimNetwork& net;
    u32 address;
    std::string name;
    WorkQueue queue;
    Modules modules{queue};
    Scene& scene = modules.add<Scene>();
    Items& items = modules.add<Items>();
    std::vector<rep::KindRules> rules = modules.rules();
    SessionControl control{*this};
    std::vector<std::string> heard;
    int leave_frames = 0;

    Machine(net::SimNetwork& network, u32 last, std::string of_name) : net(network), address(net::ipv4(10, 0, 0, last)), name(std::move(of_name)) {
        scene.modules = items.modules = &modules;
        modules.install();
        modules.scene_ready();
    }
    std::unique_ptr<net::DatagramSocket> open_socket(u16 port) override {
        static u16 next = 41000;
        return net.open_at({address, port ? port : ++next});
    }
    std::vector<net::LocalNetwork> networks() override { return {}; }
    net::Identity identity() override {
        net::Identity me;
        me.name = name;
        me.install_id = address;
        return me;
    }
    u16 port() override { return net::kDefaultPort; }
    std::string why_not() override { return ""; }
    void before_first_game() override {}
    void asked_for(const net::Endpoint&) override {}
    void played_with(const net::Endpoint&, const letters::Name&) override {}
    std::unique_ptr<SessionUser> game_started(net::Session& s, Role role) override {
        auto game = make_game(s, modules, rules);
        modules.session_started(role, game->registry());
        return game;
    }
    void game_ended() override { modules.session_ended(); }
    bool ready_to_leave() override { return --leave_frames < 0; }
    void tell(const std::string&) override {}

    /// Everything its features have been told in this frame goes into its own list.
    void frame(double now) {
        Recorder::told.clear();
        control.receive(now + address);
        modules.update({});
        modules.late({});
        control.flush(now + address);
        heard.insert(heard.end(), Recorder::told.begin(), Recorder::told.end());
    }
    std::string all() {
        std::string out;
        for (const std::string& s : heard) out += (out.empty() ? "" : " ") + s;
        heard.clear();
        return out;
    }
    rep::Replicator& registry() { return *modules.registry(); }
};

struct Table {
    TestLog log;
    net::SimNetwork net{3};
    Machine host{net, 1, "Hanna"}, guest{net, 2, "Ayse"};
    void run(double seconds) {
        for (const double end = net.now + seconds; net.now < end;) {
            net.now += 0.0139;
            host.frame(net.now);
            guest.frame(net.now);
        }
    }
    void play() {
        host.control.host();
        run(0.2);
        guest.control.join("10.0.0.1");
        run(1);
        REQUIRE(guest.control.state() == State::Connected && guest.registry().in_world());
    }
};

rep::EntityId spawn(Machine& m, const char* info) { return m.registry().spawn(kItem, Bytes{reinterpret_cast<const u8*>(info), 4}); }

}  // namespace

TEST(Stack_WhatHostAndGuestHear) {
    Table t;
    t.host.control.host();
    t.run(0.1);
    CHECK_EQ(t.host.all(), std::string("scene.session_started scene.world_opened items.session_started items.world_opened items.resynced"));
    REQUIRE(t.host.registry().in_world());
    const rep::EntityId gun = spawn(t.host, "gun ");
    REQUIRE(gun != 0);
    t.guest.heard.clear();
    t.guest.control.join("10.0.0.1");
    t.run(1);
    CHECK_EQ(t.guest.all(), "scene.session_started items.session_started scene.world_opened items.world_opened items.spawned" + std::to_string(gun));
    CHECK_EQ(t.host.all(), std::string("scene.peer_joined1 items.peer_joined1"));

    const rep::EntityId ids[] = {gun};
    CHECK(t.guest.registry().claim(ids));
    t.run(0.5);
    CHECK_EQ(t.host.all(), "items.approve1 items.owner_changed" + std::to_string(gun));
    CHECK(t.host.registry().find(gun)->owner == 1);
    t.guest.registry().send_event(gun, kShot, Bytes{}, rep::Audience::others(), rep::Delivery::Loose);
    t.guest.registry().set_state(gun, 1, Bytes{reinterpret_cast<const u8*>("x"), 1});
    t.run(0.5);
    const std::string heard = t.host.all();
    CHECK_MSG(heard.find("items.event10") != heard.npos && heard.find("items.state_changed1") != heard.npos, "%s", heard.c_str());

    // One who is asked and says no.
    t.host.items.says_yes = false;
    const rep::EntityId rock = spawn(t.host, "rock");
    t.run(0.3);
    t.guest.all();
    const rep::EntityId stone[] = {rock};
    CHECK(t.guest.registry().claim(stone));
    t.run(0.5);
    CHECK_EQ(t.guest.all(), std::string("items.refused1"));
    CHECK(t.guest.registry().find(rock)->owner == 0);
}

TEST(Stack_LeavingAndTheEnd) {
    Table t;
    t.play();
    const rep::EntityId gun = spawn(t.guest, "gun ");
    t.run(0.5);
    t.host.all();
    t.guest.all();
    // What is put down in the last frames still reaches the others.
    t.guest.leave_frames = 10;
    t.guest.control.leave();
    t.run(0.05);
    CHECK(t.guest.control.state() == State::Leaving);
    t.guest.registry().set_state(gun, 1, Bytes{reinterpret_cast<const u8*>("on the floor"), 12});
    t.run(1);
    CHECK(t.guest.control.state() == State::Idle);
    CHECK_EQ(t.guest.all(), std::string("scene.session_ended items.session_ended"));
    REQUIRE(t.host.registry().find(gun) != nullptr);
    CHECK(t.host.registry().find(gun)->owner == 0 && t.host.registry().find(gun)->state(1).size() == 12);
    CHECK_EQ(t.host.all(), "items.state_changed1 items.owner_changed" + std::to_string(gun) + " scene.peer_left1 items.peer_left1");
    t.host.control.leave();
    t.run(0.1);
    CHECK_EQ(t.host.all(), std::string("scene.session_ended items.session_ended"));
}

TEST(Stack_LostAndBack) {
    Table t;
    t.play();
    const rep::EntityId gun = spawn(t.host, "gun ");
    t.run(0.3);
    t.guest.all();
    t.net.cut(t.guest.address, true, true);
    t.run(4);
    CHECK_EQ(t.guest.all(), std::string("scene.peer_silent0 items.peer_silent0"));
    t.run(200);  // he waits, and the host has given him up
    CHECK(t.guest.control.state() == State::Connected);
    CHECK_EQ(t.guest.all(), std::string());
    t.net.cut(t.guest.address, false, false);
    t.run(12);
    REQUIRE(t.guest.control.state() == State::Connected);
    CHECK_EQ(t.guest.all(), "scene.session_ended items.session_ended scene.session_started items.session_started scene.world_opened items.world_opened items.spawned" + std::to_string(gun));
    CHECK(t.guest.registry().find(gun) != nullptr && t.guest.registry().self() == 1);
}

TEST(Stack_AFeatureSwitchedOnInTheMiddle) {
    Table t;
    t.play();
    const rep::EntityId gun = spawn(t.host, "gun ");
    t.run(0.3);
    t.guest.modules.switch_off("items", Off::Setting);
    t.guest.modules.look_after();
    t.guest.all();
    spawn(t.host, "rock");
    t.run(0.3);
    CHECK_EQ(t.guest.all(), std::string());
    t.guest.modules.switch_on("items");
    Recorder::told.clear();
    t.guest.modules.look_after();
    CHECK_EQ(Recorder::all(), std::string("items.session_started items.world_opened items.scene_ready items.resynced"));
    int seen = 0;
    t.guest.registry().each(kItem, [&](rep::Entity&) { seen++; });
    CHECK(seen == 2 && t.guest.registry().find(gun) != nullptr);  // everything is there to be looked at
}
