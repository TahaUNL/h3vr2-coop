// The session machine in both roles on a simulated network: every order in every state, and the loss of
// the connection at every step.
#include <algorithm>
#include <cstdlib>
#include <memory>
#include <set>

#include "helpers.hpp"
#include "mod/recent.hpp"
#include "base/letters.hpp"
#include "mod/session_control.hpp"
#include "net/random.hpp"
#include "net/sim_network.hpp"

using namespace coop;
using namespace coop::mod;
using session::State;

namespace {

struct Machine;

/// Stands for the replicator: greets everybody it hears of, and checks that it is only called when it may be.
struct User final : SessionUser, net::SessionListener {
    Machine& machine;
    net::Session& session;
    User(Machine& m, net::Session& s) : machine(m), session(s) {}
    ~User() override;
    void receive(double now) override {
        inside = true;
        session.receive(now);
        inside = false;
    }
    /// Like the replicator: what is written into it goes out here and not before.
    void flush(double now) override {
        if (std::exchange(last_word, false))
            for (const net::Peer& p : session.peers())
                if (p.id != session.local_id()) greet(p.id);
        session.flush(now);
    }
    net::SessionListener& listener() override { return *this; }

    bool inside = false, ended = false, last_word = false;
    void on_peer_joined(const net::Peer& p) override {
        CHECK(inside);
        if (session.is_host()) greet(p.id);
    }
    void on_peer_left(const net::Peer&, net::LeaveReason) override { CHECK(inside); }
    void on_message(net::PeerId from, net::Delivery, Bytes bytes) override;
    void on_ended(net::EndReason) override {
        CHECK(!ended);
        ended = true;
    }
    void greet(net::PeerId to) {
        const u8 hello[] = {42};
        session.send(to, hello, net::Delivery::ReliableOrdered);
    }
};

/// One headset.
struct Machine final : SessionPort {
    net::SimNetwork& net;
    u32 address;
    std::string name;
    letters::Shapes shapes = letters::Shapes::Unsaid;
    u64 compat = 7, install = 0;
    u16 my_port = net::kDefaultPort;
    bool wifi = true;             // networks() knows it
    std::string excuse;           // why_not()
    bool has_a_last_word = false;  // game_ended() writes something into the registry
    int put_down_frames = 0;      // before it is ready to leave
    bool no_sockets = false, refuses_to_start = false;
    std::vector<u8> word;         // about()
    int asked_about = 0;

    std::unique_ptr<SessionControl> control;
    User* user = nullptr;
    int started = 0, ended = 0, before_first = 0, greetings = 0;
    app::Role role = app::Role::None;
    std::vector<std::string> said;
    std::vector<State> after_end;
    net::Endpoint asked;
    std::vector<RecentHost> remembered;
    std::vector<Ending> endings;
    std::vector<std::string> renamings;
    double now = 0;               // of its own clock
    bool asleep = false;
    std::string problem;          // the last one

    Machine(net::SimNetwork& network, u32 last, std::string of_name)
        : net(network), address(net::ipv4(10, 0, 0, last)), name(std::move(of_name)), install(last * 1111) {
        now = last * 1000.0;
        again();
    }
    /// The game is started anew.
    void again(const SessionControl::Times& times = {}) {
        control.reset();
        control = std::make_unique<SessionControl>(*this, times);
    }

    std::unique_ptr<net::DatagramSocket> open_socket(u16 port) override {
        if (no_sockets) return nullptr;
        static u16 next = 20000;
        return net.open_at({address, port ? port : ++next});
    }
    std::vector<net::LocalNetwork> networks() override {
        if (!wifi) return {};
        return {{address, 24, "wlan0"}};
    }
    net::Identity identity() override {
        net::Identity me;
        me.name = name;
        me.shapes = shapes;
        me.version = "1.0";
        me.compat = compat;
        me.install_id = install;
        me.about = word;
        return me;
    }
    std::vector<u8> about() override {
        asked_about++;
        return word;
    }
    u16 port() override { return my_port; }
    std::string why_not() override { return excuse; }
    void before_first_game() override {
        CHECK_EQ(started, 0);
        before_first++;
    }
    void asked_for(const net::Endpoint& host) override { asked = host; }
    void played_with(const net::Endpoint& host, const letters::Name& his) override {
        CHECK(role == app::Role::Client);
        remembered.push_back({host, his.text, his.shapes});
    }
    void over(const Ending& e) override {
        CHECK(role == app::Role::None && control->state() == State::Idle && control->joined_for() == 0);
        endings.push_back(e);
    }
    void renamed(const std::string& before, const letters::Name& to) override { renamings.push_back(before + " > " + to.text); }
    /// As the mod does it.
    void rename(const std::string& to, letters::Shapes whose = letters::Shapes::Unsaid) {
        name = to;
        shapes = whose;
        control->rename({to, whose});
    }
    std::unique_ptr<SessionUser> game_started(net::Session& s, app::Role r) override {
        CHECK(role == app::Role::None && user == nullptr && s.state() == net::SessionState::Active);
        CHECK(control->state() == (r == app::Role::Host ? State::Hosting : State::Connected));
        if (refuses_to_start) return nullptr;
        role = r;
        started++;
        auto made = std::make_unique<User>(*this, s);
        user = made.get();
        return made;
    }
    void game_ended() override {
        CHECK(user != nullptr && role != app::Role::None);
        role = app::Role::None;
        ended++;
        after_end.push_back(control->state());
        user->last_word = has_a_last_word;
    }
    bool ready_to_leave() override { return --put_down_frames < 0; }
    void tell(const std::string& text) override {
        said.push_back(text);
        check_readable(text);
    }

    void frame(double dt) {
        now += dt;
        if (asleep) return;
        control->receive(now);
        control->flush(now);
        const State s = control->state();
        const bool in_game = s == State::Hosting || s == State::Connected || s == State::Leaving;
        CHECK_MSG(in_game == (user != nullptr), "%s: state %d", name.c_str(), int(s));
        CHECK_EQ(started - ended, in_game ? 1 : 0);
        CHECK((role == app::Role::Host) == (s == State::Hosting));
        CHECK(in_game != control->players().empty());
        if (control->problem() != problem) check_readable(problem = control->problem());
    }
    State state() const { return control->state(); }
    bool has_said(std::string_view part) const {
        return std::any_of(said.begin(), said.end(), [&](const std::string& s) { return s.find(part) != s.npos; });
    }
    std::string everybody() const {
        std::string out;
        for (const net::Peer& p : control->players()) out += (out.empty() ? "" : " ") + p.name;
        return out;
    }
};

User::~User() { machine.user = nullptr; }
void User::on_message(net::PeerId, net::Delivery, Bytes bytes) {
    CHECK(inside && bytes.size() == 1 && bytes[0] == 42);
    machine.greetings++;
}

struct Table {
    TestLog log;
    net::SimNetwork net;
    Machine host, a, b;
    static constexpr const char* kHost = "10.0.0.1";

    explicit Table(u64 seed = 1) : net(seed), host(net, 1, "Hanna"), a(net, 2, "Ayse"), b(net, 3, "Bob") {}
    std::vector<Machine*> all() { return {&host, &a, &b}; }

    void tick(double dt = 0.0139) {
        net.now += dt;
        for (Machine* m : all()) m->frame(dt);
    }
    template <class Done>
    bool until(double seconds, Done&& done) {
        for (const double end = net.now + seconds; net.now < end;) {
            tick();
            if (done()) return true;
        }
        return false;
    }
    void run(double seconds) {
        until(seconds, [] { return false; });
    }
    bool reach(Machine& m, State s, double seconds = 5) {
        return until(seconds, [&] { return m.state() == s; });
    }
    void open_and_join() {
        host.control->host();
        REQUIRE(reach(host, State::Hosting));
        a.control->join(kHost);
        REQUIRE(reach(a, State::Connected));
        run(0.3);
    }
    void cut(Machine& m, bool on) { net.cut(m.address, on, on); }
    /// A guest: his network is gone for so long that the host does not know him any more. He hears that, and before he is in again it is gone once more.
    void lose(Machine& m) {
        cut(m, true);
        run(62);
        CHECK(m.state() == State::Connected && m.control->waits_for_host());
        cut(m, false);
        REQUIRE(reach(m, State::Reconnecting));
        cut(m, true);
    }
    /// Its router gives it another address.
    void move(Machine& m, u32 last) {
        net.move(m.address, net::ipv4(10, 0, 0, last));
        m.address = net::ipv4(10, 0, 0, last);
    }
};

}  // namespace

TEST(Session_HostJoinLeave) {
    Table t;
    CHECK(t.host.state() == State::Idle && t.host.control->problem().empty());
    t.open_and_join();
    CHECK(t.host.before_first == 1 && t.a.before_first == 1 && t.b.before_first == 0);
    CHECK_EQ(t.a.asked.address, t.host.address);
    CHECK_EQ(t.host.everybody(), std::string("Hanna Ayse"));
    CHECK_EQ(t.a.everybody(), std::string("Hanna Ayse"));
    CHECK_EQ(t.a.greetings, 1);  // what the host sends in the first moment reaches the user
    CHECK(t.host.has_said("Ayse has joined.") && t.a.has_said("You are in the game of Hanna."));
    CHECK(!t.a.has_said("joined"));  // whoever was there before is not announced

    t.b.control->join(std::string(Table::kHost) + ":47777");
    REQUIRE(t.reach(t.b, State::Connected));
    t.run(0.3);
    CHECK(t.a.has_said("Bob has joined.") && t.a.everybody() == "Hanna Ayse Bob");
    CHECK_EQ(t.a.control->numbers().size(), size_t(1));
    CHECK_EQ(t.host.control->numbers().size(), size_t(2));

    t.b.control->leave();
    REQUIRE(t.reach(t.b, State::Idle));
    t.run(0.5);
    CHECK(t.host.has_said("Bob has left.") && t.a.has_said("Bob has left."));
    CHECK(t.b.control->problem().empty() && t.b.after_end == std::vector<State>{State::Idle});

    t.host.control->leave();
    REQUIRE(t.reach(t.host, State::Idle));
    REQUIRE(t.reach(t.a, State::Idle));
    CHECK_EQ(t.a.control->problem(), std::string("The host has ended the game."));
    CHECK(t.a.has_said("The host has ended the game."));
    CHECK(t.a.after_end == std::vector<State>{State::Idle});  // no way back
    CHECK(t.a.control->players().empty());
}

TEST(Session_NobodyAnswers) {
    Table t;
    t.a.control->join("10.0.0.99");
    REQUIRE(t.reach(t.a, State::Connecting));
    CHECK(!t.reach(t.a, State::Idle, 9));
    REQUIRE(t.reach(t.a, State::Idle));
    CHECK_EQ(t.a.control->problem(), std::string("Nobody answers at that address."));
    CHECK(t.a.started == 0 && t.a.has_said("Nobody answers"));
    // Cancelled in the middle.
    t.a.said.clear();
    t.a.control->join("10.0.0.99");
    t.run(2);
    t.a.control->leave();
    REQUIRE(t.reach(t.a, State::Idle, 0.1));
    CHECK(t.a.control->problem().empty() && t.a.said.empty());
}

TEST(Session_BadAddresses) {
    Table t;
    for (const char* text : {"", "10.0.0", "10.0.0.256", "abc", "0.0.0.0", "255.255.255.255", "10.0.0.1:0", "10.0.0.1:99999"}) {
        t.a.control->join(text);
        t.tick();
        CHECK_MSG(t.a.state() == State::Idle && t.a.control->problem() == "This is not an address.", "%s", text);
    }
    CHECK_EQ(t.a.asked.address, 0u);  // not remembered
    t.a.no_sockets = true;
    t.a.control->join("10.0.0.1");
    t.tick();
    CHECK_EQ(t.a.control->problem(), std::string("There is no network."));
    t.a.control->search(true);
    t.tick();
    CHECK(t.a.state() == State::Idle && t.a.control->problem() == "There is no network.");
    t.a.control->host();
    t.tick();
    CHECK(t.a.state() == State::Idle && t.a.control->problem() == "Port 47777 is in use on this headset.");
}

TEST(Session_RefusedWithTheReason) {
    Table t;
    t.host.control->host();
    t.a.compat = 8;
    t.a.control->join(Table::kHost);
    REQUIRE(t.until(3, [&] { return !t.a.control->problem().empty(); }));
    CHECK_MSG(t.a.control->problem().find("other game content") != std::string::npos, "%s", t.a.control->problem().c_str());
    CHECK(t.a.state() == State::Idle && t.a.has_said("The host has"));
    CHECK(t.host.said == std::vector<std::string>{"Ayse cannot join: another build of mod 1.0, or other game content."});
    CHECK(t.host.state() == State::Hosting && t.host.everybody() == "Hanna");
}

TEST(Session_SentencesFitWithTheLongestValues) {
    net::Identity me;
    me.version = "10.20.30-beta-4";
    me.game_build = 20261115;
    for (const auto reason : {net::RefuseReason::OtherVersion, net::RefuseReason::Full, net::RefuseReason::Closed, net::RefuseReason::Kicked})
        for (const u32 build : {20261115u, 20271231u})
            for (const char* version : {"10.20.30-beta-4", "10.20.31-beta-5"}) check_readable(net::explain({reason, version, build, 4, 4}, me));
    // What the host reads of somebody who was turned away is a message only.
    const auto fits = [&](const char* name, const char* version, u32 build) {
        const std::string sentence = net::explain({name, version, build}, me);
        CHECK_MSG(panel::width(sentence, 1) <= 40, "too long for a message: %s", sentence.c_str());
    };
    for (const char* version : {"10.20.30-beta-4", "10.20.31-beta-5"}) fits("Ayse", version, me.game_build);
    me.version = "10.2.0";
    // Behind the longest name, too, he reads the numbers and what to do.
    const std::string longest(32, 'W');
    for (const char* name : {"Ayse", "Captain Meatball Jr.", longest.c_str(), "Дмитрий Александрович Щукин", "صصصصصصصصصصصصصصص", "王小明王小明王小明王小明王小明", "김민준김민준김민준김민준", "👨\u200D👩👨\u200D👩👨\u200D👩👨\u200D👩"}) {
        for (const u32 build : {20261115u, 20271231u}) fits(name, "10.1.3", build);
        fits(name, "10.2.0", me.game_build);
    }
    CHECK_EQ(net::explain({"Captain Meatball Jr.", "10.1.3", me.game_build}, me), std::string("Captain Mea… cannot join: mod 10.1.3, you have 10.2.0. Use the same version."));
    check_readable("Port 47777 is in use on this headset.");
}

TEST(Session_KickedStaysOut) {
    Table t;
    t.open_and_join();
    t.a.control->kick(0);   // only the host may
    t.host.control->kick(0);
    t.host.control->kick(3);
    t.run(0.3);
    CHECK(t.a.state() == State::Connected && t.host.state() == State::Hosting);
    t.host.control->kick(1);
    REQUIRE(t.reach(t.a, State::Idle));
    CHECK_EQ(t.a.control->problem(), std::string("The host has removed you from the game."));
    CHECK(t.host.has_said("Ayse was removed."));
    t.a.control->join(Table::kHost);
    REQUIRE(t.until(3, [&] { return !t.a.control->problem().empty(); }));
    CHECK_EQ(t.a.control->problem(), std::string("The host has removed you from this game."));
}

/// The headset of the host is off, or his network is gone: his guest goes on in the same game when he is back.
TEST(Session_AHostIsWaitedFor) {
    for (const double away : {8.0, 50.0, 240.0, 293.0}) {
        Table t;
        t.open_and_join();
        t.a.said.clear();
        CHECK(!t.a.control->waits_for_host() && t.a.control->seconds_left() == 0);
        t.host.asleep = true;
        t.run(6);
        CHECK(t.a.control->waits_for_host() && t.a.said.empty());
        CHECK_IN_RANGE(t.a.control->seconds_left(), 292, 296);
        t.run(away - 6);
        CHECK_IN_RANGE(t.a.control->seconds_left(), 298 - away, 302 - away);
        t.host.asleep = false;
        t.run(2);
        CHECK(!t.a.control->waits_for_host() && t.a.control->seconds_left() == 0);
        CHECK_MSG(t.a.state() == State::Connected && t.a.started == 1 && t.a.ended == 0 && t.host.everybody() == "Hanna Ayse", "%.0f s: state %d, the host has %s", away, int(t.a.state()),
                  t.host.everybody().c_str());
        CHECK(t.a.said == (away < 10 ? std::vector<std::string>{} : std::vector<std::string>{"The host is away. In the co-op panel you can stop waiting.", "The host is back."}));
    }
}

/// It is his own network that is gone, and his system says so.
TEST(Session_NotTheHostIsAway) {
    Table t;
    t.open_and_join();
    t.a.said.clear();
    t.net.set_offline(t.a.address, true);
    t.run(20);
    CHECK(t.a.control->waits_for_host() && t.a.control->offline() && t.a.said == std::vector<std::string>{"You have no network. In the co-op panel you can stop waiting."});
    t.net.set_offline(t.a.address, false);
    t.run(2);
    CHECK(t.a.started == 1 && !t.a.control->offline() && t.a.said.back() == "The network is back.");
}

/// It is the host's own network that is gone. She keeps her guests for as long as they wait for her, and it goes on from there.
TEST(Session_TheHostHasNoNetwork) {
    for (const double away : {50.0, 100.0, 200.0, 285.0}) {
        Table t;
        t.open_and_join();
        t.host.said.clear(), t.a.said.clear();
        t.net.set_offline(t.host.address, true);
        t.run(5);
        CHECK(t.host.control->offline() && t.host.said.empty());
        t.run(away - 5);
        t.net.set_offline(t.host.address, false);
        t.run(3);
        CHECK_MSG(t.a.state() == State::Connected && t.a.started == 1 && t.host.everybody() == "Hanna Ayse" && !t.host.control->offline(), "after %.0f s: the guest is in his %d. game, the host has %s", away, t.a.started,
                  t.host.everybody().c_str());
        CHECK(t.host.said == (std::vector<std::string>{"You have no network. The others wait for you.", "The network is back."}));
        CHECK(t.a.said == (std::vector<std::string>{"The host is away. In the co-op panel you can stop waiting.", "The host is back."}));
    }
    // Longer than anybody waits: then he is alone, and reads it. That it is back is not said while it is not.
    Table t;
    t.open_and_join();
    t.host.said.clear();
    t.net.set_offline(t.host.address, true);
    t.run(310);
    CHECK(t.host.everybody() == "Hanna" && t.a.state() == State::Idle);
    CHECK(t.host.said == (std::vector<std::string>{"You have no network. The others wait for you.", "The connection to Ayse is lost."}));
}

/// Her headset was off, and its Wi-Fi with it. It comes back some seconds after her game.
TEST(Session_TheHostsNetworkWakesLater) {
    for (const double later : {1.0, 6.0, 20.0, 50.0}) {
        Table t;
        t.open_and_join();
        t.net.set_offline(t.host.address, true);
        t.host.asleep = true;
        t.run(230);
        t.host.asleep = false;
        t.run(later);
        t.net.set_offline(t.host.address, false);
        t.run(4);
        CHECK_MSG(t.a.state() == State::Connected && t.a.started == 1 && t.host.everybody() == "Hanna Ayse", "%.0f s after her: the guest is in his %d. game", later, t.a.started);
    }
}

/// Only one of her guests is gone while she has no network: he gets the minute that he always has.
TEST(Session_AGuestWhoIsGoneWhenTheHostsNetworkIsBack) {
    Table t;
    t.open_and_join();
    t.b.control->join(Table::kHost);
    REQUIRE(t.reach(t.b, State::Connected));
    t.net.set_offline(t.host.address, true);
    t.run(30);
    t.cut(t.b, true);
    t.run(60);
    t.net.set_offline(t.host.address, false);
    t.run(50);
    CHECK_EQ(t.host.everybody(), std::string("Hanna Ayse Bob"));
    REQUIRE(t.until(12, [&] { return t.host.everybody() == "Hanna Ayse"; }));
    CHECK(t.a.state() == State::Connected && t.a.started == 1);
}

/// The host has ended the game while a guest could not hear it. He hears it as soon as he is back, and does not wait for nobody.
TEST(Session_AHostWhoHasLeftIsNotWaitedFor) {
    for (const bool sleeps : {false, true})
        for (const double off : {30.0, 90.0, 280.0}) {
            Table t;
            t.open_and_join();
            t.a.asleep = sleeps;
            t.cut(t.a, true);
            t.run(off - 15);
            t.host.control->leave();
            t.run(15);
            CHECK(t.host.state() == State::Idle);
            t.cut(t.a, false);
            t.a.asleep = false;
            t.a.said.clear();
            REQUIRE_MSG(t.reach(t.a, State::Idle, 3), "off for %.0f s: he still waits", off);
            CHECK(t.a.said == std::vector<std::string>{"The host has ended the game."} && t.a.control->problem() == "The host has ended the game.");
        }
    // His headset was off, and its Wi-Fi on: the first thing that he reads is what the host has said while she still played.
    for (const double off : {90.0, 280.0}) {
        Table t;
        t.open_and_join();
        t.a.asleep = true;
        t.run(off - 15);
        CHECK_EQ(t.host.everybody(), std::string("Hanna"));
        t.host.control->leave();
        t.run(15);
        t.a.asleep = false;
        REQUIRE_MSG(t.until(3, [&] { return t.a.state() == State::Idle; }), "off for %.0f s: he still tries", off);
        CHECK_EQ(t.a.control->problem(), std::string("The host has ended the game."));
    }
    // Her port is free for the next game all the same, and in that one he is again.
    Table t;
    t.open_and_join();
    t.cut(t.a, true);
    t.run(10);
    t.host.control->leave();
    t.run(20);
    t.host.control->host();
    t.tick();
    CHECK(t.host.state() == State::Hosting);
    t.cut(t.a, false);
    REQUIRE(t.until(10, [&] { return t.a.started == 2; }));
    t.run(0.3);
    CHECK(t.a.state() == State::Connected && t.host.everybody() == "Hanna Ayse");
}

/// The host has got another address, and the first one, where his guest had looked for him, belongs to somebody else who hosts as well.
TEST(Session_SomebodyElseAtTheFirstAddress) {
    Table t;
    t.open_and_join();
    t.move(t.host, 77);
    t.run(5);
    REQUIRE(t.a.state() == State::Connected && t.a.started == 1);
    t.move(t.b, 1);
    t.b.control->host();
    t.run(2);
    t.host.asleep = true;
    t.run(40);
    CHECK_MSG(t.a.started == 1 && t.a.state() == State::Connected && t.a.control->waits_for_host(), "in his %d. game, with %s", t.a.started, t.a.everybody().c_str());
    t.host.asleep = false;
    t.run(2);
    CHECK(t.a.everybody() == "Hanna Ayse" && !t.a.control->waits_for_host());
}

/// Five minutes, and not one more: then he is lost for good, and nobody tries to get back to him.
TEST(Session_AHostWhoDoesNotComeBack) {
    Table t;
    t.open_and_join();
    t.host.asleep = true;
    CHECK(!t.reach(t.a, State::Reconnecting, 295) && t.a.state() == State::Connected && t.a.ended == 0);
    REQUIRE(t.reach(t.a, State::Idle, 10));
    CHECK(t.a.ended == 1 && t.a.after_end.back() == State::Idle);
    CHECK_EQ(t.a.control->problem(), std::string("The connection to the host is lost."));
    CHECK(t.a.endings.back().how == Ending::How::Other);
}

TEST(Session_StopsWaiting) {
    Table t;
    t.open_and_join();
    t.a.control->stop_waiting();  // he is there: nothing comes of it
    t.run(0.5);
    CHECK(t.a.state() == State::Connected);
    t.host.asleep = true;
    t.run(20);
    t.a.control->stop_waiting();
    t.tick();
    CHECK(t.a.state() == State::Idle && t.a.ended == 1 && t.a.after_end.back() == State::Idle);
    CHECK_EQ(t.a.control->problem(), std::string("You wait no longer for the host."));
    CHECK(t.a.endings.back().how == Ending::How::Other);  // he has not left him: when he is back they can go on
    t.run(3);
    t.host.asleep = false;
    REQUIRE(t.until(2, [&] { return t.host.everybody() == "Hanna"; }));
    CHECK(t.host.has_said("Ayse has left."));
    // The same while he tries to get back in.
    t.open_and_join();
    t.lose(t.a);
    t.run(3);
    t.a.control->stop_waiting();
    t.tick();
    CHECK(t.a.state() == State::Idle && t.a.endings.back().how == Ending::How::Other);
    t.a.control->host();  // and free for something new
    CHECK(t.reach(t.a, State::Hosting));
    t.a.control->stop_waiting();
    t.run(0.5);
    CHECK(t.a.state() == State::Hosting);
}

/// Only the network between them is gone, and the host has given him up after a minute. He is in again at once, as soon as it is there.
TEST(Session_LostAndBackByItself) {
    Table t;
    t.open_and_join();
    t.cut(t.a, true);
    t.run(100);
    CHECK(t.a.state() == State::Connected && t.a.ended == 0 && t.host.everybody() == "Hanna");
    t.cut(t.a, false);
    REQUIRE(t.until(5, [&] { return t.a.started == 2; }));
    t.run(0.3);
    CHECK(t.a.started == 2 && t.a.has_said("Connected again.") && t.host.has_said("Ayse is back."));
    CHECK_EQ(t.a.control->seconds_left(), 0.0);
    CHECK_EQ(t.a.everybody(), std::string("Hanna Ayse"));

    t.lose(t.a);
    CHECK(t.a.ended == 2 && t.a.after_end.back() == State::Reconnecting);
    CHECK(t.a.has_said("Trying to get back in"));
    CHECK(t.a.control->seconds_left() > 59 && t.a.control->players().empty());
    t.run(20);
    CHECK_IN_RANGE(t.a.control->seconds_left(), 38, 41);
    t.cut(t.a, false);
    REQUIRE(t.reach(t.a, State::Connected, 12));
}

/// While nobody could tell the host has got his first address back, or another one.
TEST(Session_AHostIsWaitedForWhereverHeIs) {
    for (const double away : {20.0, 100.0}) {
        Table t;
        t.open_and_join();
        t.move(t.host, 77);
        t.run(5);
        REQUIRE(t.a.state() == State::Connected && t.a.started == 1);
        t.cut(t.a, true);
        t.run(5);
        t.move(t.host, 1);
        t.run(away);
        t.cut(t.a, false);
        t.run(8);
        CHECK_MSG(t.a.state() == State::Connected && t.a.started == (away < 60 ? 1 : 2) && !t.a.control->waits_for_host(), "after %.0f s: state %d, in %d games", away, int(t.a.state()), t.a.started);
    }
}

/// His own headset was off for longer than anybody waits, and its Wi-Fi takes a while. That is not the host's doing.
TEST(Session_AHeadsetThatWasOffForLong) {
    Table t;
    t.open_and_join();
    t.a.asleep = true;
    t.run(400);
    t.cut(t.a, true);
    t.a.asleep = false;
    t.run(12);
    CHECK(t.a.state() == State::Reconnecting);
    t.cut(t.a, false);
    CHECK(t.reach(t.a, State::Connected, 12));
}

/// The host has got another address in the middle of the game, which goes on. Later a guest loses him: he must
/// get back by himself, also when the host has his first address again by then, and whenever his own network
/// comes back.
TEST(Session_BackToAHostWhoHasMoved) {
    for (const bool moves_back : {false, true}) {
        for (const double away : {0.0, 3.0, 7.0, 12.0, 23.0, 38.0, 52.0}) {
            Table t;
            t.open_and_join();
            t.move(t.host, 77);
            t.run(5);
            REQUIRE(t.a.state() == State::Connected && t.a.started == 1);
            t.lose(t.a);
            if (moves_back) t.move(t.host, 1);
            t.run(away);
            t.cut(t.a, false);
            CHECK_MSG(t.reach(t.a, State::Connected, 6), "host has moved back %d, network back after %.0f s: state %d, %s", int(moves_back), away, int(t.a.state()),
                      t.a.control->problem().c_str());
            t.run(0.3);
            CHECK_EQ(t.host.everybody(), std::string("Hanna Ayse"));
        }
        Table t;
        t.open_and_join();
        t.move(t.host, 77);
        t.run(5);
        t.a.asleep = true;  // the headset is taken off; the host gives him up
        t.run(90);
        if (moves_back) t.move(t.host, 1);
        t.a.asleep = false;
        CHECK_MSG(t.until(20, [&] { return t.a.started == 2; }), "host has moved back %d: state %d", int(moves_back), int(t.a.state()));
    }
}

TEST(Session_LostForGood) {
    Table t;
    t.open_and_join();
    t.lose(t.a);
    t.a.said.clear();
    CHECK(!t.reach(t.a, State::Idle, 57));
    REQUIRE(t.reach(t.a, State::Idle, 8));
    CHECK_EQ(t.a.control->problem(), std::string("The connection to the host is lost."));
    CHECK(t.a.ended == 1 && t.a.said == std::vector<std::string>{"The connection to the host is lost."});
    REQUIRE(t.until(5, [&] { return t.host.everybody() == "Hanna"; }));
    CHECK(t.host.has_said("The connection to Ayse is lost."));
}

TEST(Session_CancelWhileReconnecting) {
    Table t;
    t.open_and_join();
    t.lose(t.a);
    t.run(3.7);
    t.a.control->host();  // does not fit
    t.a.control->join("10.0.0.3");
    t.a.control->search(true);
    t.tick();
    CHECK(t.a.state() == State::Reconnecting);
    t.a.control->leave();
    t.tick();
    CHECK(t.a.state() == State::Idle && t.a.control->problem().empty());
    t.a.control->host();  // and free for something new
    CHECK(t.reach(t.a, State::Hosting));
}

TEST(Session_TheHostWasStartedAnew) {
    Table t;
    t.open_and_join();
    t.cut(t.host, true);  // the game of the host has crashed: no goodbye that arrives
    t.host.control.reset();
    t.host.role = app::Role::None;
    t.host.started = t.host.ended = 0;
    t.host.again();
    t.run(2);
    t.cut(t.host, false);
    t.host.control->host();
    REQUIRE(t.reach(t.a, State::Reconnecting, 70));
    REQUIRE(t.reach(t.a, State::Connected, 15));
    t.run(0.3);
    CHECK_EQ(t.host.everybody(), std::string("Hanna Ayse"));
}

TEST(Session_ReconnectingWaitsForTheScene) {
    Table t;
    t.open_and_join();
    t.lose(t.a);
    t.a.excuse = "A scene is loading.";
    t.cut(t.a, false);
    t.run(15);
    CHECK(t.a.state() == State::Reconnecting);
    t.a.excuse.clear();
    CHECK(t.reach(t.a, State::Connected, 3));
}

TEST(Session_WhyNot) {
    Table t;
    t.a.excuse = "Finish the introduction first.";
    t.a.control->host();
    t.tick();
    CHECK(t.a.state() == State::Idle && t.a.control->problem() == t.a.excuse && t.a.before_first == 0);
    t.a.control->join(Table::kHost);
    t.tick();
    CHECK(t.a.state() == State::Idle && t.a.control->problem() == t.a.excuse);
    CHECK_EQ(t.a.asked.address, 0u);
    t.a.excuse.clear();
    t.a.control->host();
    t.tick();
    CHECK(t.a.state() == State::Hosting && t.a.control->problem().empty());
}

TEST(Session_TheOldPortIsWaitedFor) {
    Table t;
    t.open_and_join();
    t.cut(t.a, true);  // does not hear the goodbye, so the old game holds the port for a while
    t.host.control->leave();
    t.host.control->host();  // in the same frame
    t.tick();
    CHECK(t.host.state() == State::Starting);
    REQUIRE(t.reach(t.host, State::Hosting, 5));
    CHECK(t.host.started == 2 && t.host.ended == 1);
    CHECK(t.host.before_first == 1);
    // The same, and changed his mind.
    t.b.control->join(Table::kHost);
    REQUIRE(t.reach(t.b, State::Connected));
    t.cut(t.b, true);
    t.host.control->leave();
    t.host.control->host();
    t.tick();
    REQUIRE(t.host.state() == State::Starting);
    t.host.control->leave();
    t.run(6);
    CHECK(t.host.state() == State::Idle && t.host.control->problem().empty());
}

TEST(Session_ThePortIsTakenBySomebodyElse) {
    Table t;
    auto other = t.net.open_at({t.host.address, net::kDefaultPort});
    t.host.control->host();
    t.tick();
    CHECK_EQ(t.host.control->problem(), std::string("Port 47777 is in use on this headset."));
    other.reset();
    t.host.control->host();
    CHECK(t.reach(t.host, State::Hosting));
}

TEST(Session_LeavingPutsThingsDownFirst) {
    Table t;
    t.open_and_join();
    t.a.put_down_frames = 20;
    t.a.control->leave();
    t.tick();
    CHECK(t.a.state() == State::Leaving && t.a.role == app::Role::Client);
    t.a.control->leave();  // once is enough
    for (int i = 0; i < 18; i++) t.tick();
    CHECK(t.a.state() == State::Leaving);
    t.tick();
    t.tick();
    CHECK(t.a.state() == State::Idle && t.a.ended == 1);

    t.b.put_down_frames = 1000000;  // never: two seconds are enough
    t.b.control->join(Table::kHost);
    REQUIRE(t.reach(t.b, State::Connected));
    t.b.control->leave();
    t.run(1.9);
    CHECK(t.b.state() == State::Leaving);
    CHECK(t.reach(t.b, State::Idle, 0.3));

    // The host is lost in the middle of it: he wanted to go anyway.
    t.a.put_down_frames = 1000000;
    t.a.control->join(Table::kHost);
    REQUIRE(t.reach(t.a, State::Connected));
    t.a.control->leave();
    t.host.control->leave();
    t.run(0.5);
    CHECK(t.a.state() == State::Idle && t.a.control->problem().empty());
}

/// The mod takes him out of a game, because his level could not be built for example. A message says why and is gone in two seconds; in the panel it can still
/// be read afterwards.
TEST(Session_TakenOutWithAReason) {
    const std::string why = "The level could not be built here.";
    Table t;
    t.open_and_join();
    t.a.control->leave(why);
    t.tick();
    t.a.control->leave();  // too late: it is not his wish any more
    REQUIRE(t.reach(t.a, State::Idle));
    CHECK_EQ(t.a.control->problem(), why);
    t.run(3);
    CHECK_EQ(t.a.control->problem(), why);
    t.a.control->join(Table::kHost);
    REQUIRE(t.reach(t.a, State::Connected));
    CHECK(t.a.control->problem().empty());

    // The host goes in the middle of it.
    t.a.put_down_frames = 1000000;
    t.a.control->leave(why);
    t.host.control->leave();
    t.run(0.5);
    CHECK(t.a.state() == State::Idle && t.a.control->problem() == why);
    // And the host himself, in a scene to which nobody can come.
    t.open_and_join();
    t.host.control->leave(why);
    REQUIRE(t.reach(t.host, State::Idle));
    CHECK_EQ(t.host.control->problem(), why);
    REQUIRE(t.reach(t.a, State::Idle));
    CHECK_EQ(t.a.control->problem(), std::string("The host has ended the game."));
    // While he is on his way back to a host whom he has lost.
    t.open_and_join();
    t.lose(t.a);
    t.a.control->leave(why);
    t.tick();
    CHECK(t.a.state() == State::Idle && t.a.control->problem() == why);
}

/// The host ends his game, and what a feature writes into the registry when it hears of that still reaches everybody.
TEST(Session_TheHostsLastWords) {
    for (const double loss : {0.0, 0.3}) {
        Table t;
        t.open_and_join();
        t.b.control->join(Table::kHost);
        REQUIRE(t.reach(t.b, State::Connected));
        t.run(0.3);
        t.net.quality.loss = loss;
        const int a = t.a.greetings, b = t.b.greetings;
        t.host.has_a_last_word = true;
        t.host.control->leave();
        t.run(2);
        CHECK(t.host.state() == State::Idle);
        CHECK_MSG(t.a.greetings == a + 1 && t.b.greetings == b + 1, "loss %.1f: %d and %d", loss, t.a.greetings - a, t.b.greetings - b);
        for (Machine* m : {&t.a, &t.b}) CHECK(m->control->problem() == "The host has ended the game.");
    }
}

/// A name from the right stands in every sentence as it stands above his head, and does not turn the sentence round: a number at its end would.
TEST(Session_NamesFromTheRightKeepToThemselves) {
    Table t;
    const std::string host = "דן 7", guest = "محمد 9";
    t.host.rename(host), t.a.rename(guest);
    t.open_and_join();
    CHECK(t.host.has_said(letters::alone(guest) + " has joined.") && t.a.has_said("You are in the game of " + letters::alone(host) + "."));
    for (Machine* m : t.all()) m->said.clear();
    t.a.rename("علي 1");
    t.run(0.3);
    CHECK(t.host.said == std::vector<std::string>{letters::alone(guest) + " is now called " + letters::alone("علي 1") + "."});
    t.a.control->leave();
    t.run(1);
    CHECK(t.host.said.back() == letters::alone("علي 1") + " has left.");
    for (Machine* m : t.all())
        for (const std::string& s : m->said) {
            int apart = 0;
            for (std::string_view rest = s; !rest.empty();) {
                const u32 c = letters::take(rest);
                apart += c == letters::kBegin ? 1 : c == letters::kEnd ? -1 : 0;
                CHECK_MSG(!letters::is_from_the_right(c) || apart > 0, "%s", s.c_str());
            }
        }
}

/// Whose shapes the Chinese signs of somebody have he is given in every sentence about him, and a sentence about what he was called has those of then.
TEST(Session_NamesInTheirShapes) {
    using letters::alone;
    using letters::Shapes;
    Table t;
    t.host.rename("田中", Shapes::Japan), t.a.rename("直", Shapes::HongKong);
    t.open_and_join();
    CHECK(t.host.has_said(alone("直", Shapes::HongKong) + " has joined.") && t.a.has_said("You are in the game of " + alone("田中", Shapes::Japan) + "."));
    CHECK(t.a.remembered.back().called() == (letters::Name{"田中", Shapes::Japan}));
    for (Machine* m : t.all()) m->said.clear();
    t.a.rename("直子", Shapes::Japan);
    t.run(0.3);
    CHECK(t.host.said == std::vector<std::string>{alone("直", Shapes::HongKong) + " is now called " + alone("直子", Shapes::Japan) + "."});
    // The same name in other shapes is nothing to read about. It is seen, and remembered.
    t.host.rename("田中", Shapes::Korea);
    t.run(0.3);
    CHECK(t.a.said.empty() && t.a.remembered.back().shapes == Shapes::Korea && t.a.control->players()[0].shapes == Shapes::Korea);
    t.a.control->leave();
    t.run(1);
    CHECK(t.host.said.back() == alone("直子", Shapes::Japan) + " has left.");
}

/// Who is called something else in the middle of a game is that for everybody at once, and for whoever comes, and when he comes
/// back himself. He is told nothing about it.
TEST(Session_ANewName) {
    Table t;
    t.open_and_join();
    t.b.control->join(Table::kHost);
    REQUIRE(t.reach(t.b, State::Connected));
    t.run(0.3);
    for (Machine* m : t.all()) m->said.clear();
    t.a.rename("Ada");
    t.run(0.3);
    for (Machine* m : t.all()) CHECK_EQ(m->everybody(), std::string("Hanna Ada Bob"));
    t.host.rename("Hannah");
    t.run(0.3);
    for (Machine* m : t.all()) CHECK_EQ(m->everybody(), std::string("Hannah Ada Bob"));
    CHECK(t.a.said == std::vector<std::string>{"Hanna is now called Hannah."});
    CHECK(t.b.said == (std::vector<std::string>{"Ayse is now called Ada.", "Hanna is now called Hannah."}));
    CHECK(t.host.said == std::vector<std::string>{"Ayse is now called Ada."});

    // While he tries to get back in, and in the frame in which he asks somebody.
    t.lose(t.a);
    t.run(0.5);
    t.a.rename("Ayla");
    t.cut(t.a, false);
    REQUIRE(t.reach(t.a, State::Connected, 12));
    t.run(0.3);
    CHECK(t.host.everybody() == "Hannah Ayla Bob" && t.host.has_said("Ayla is back."));
    t.b.control->leave();
    REQUIRE(t.reach(t.b, State::Idle));
    t.b.rename("Ben");  // without a session there is nobody to tell
    t.tick();
    t.b.control->join(Table::kHost);
    t.b.rename("Bert");
    REQUIRE(t.reach(t.b, State::Connected));
    t.run(0.3);
    CHECK_EQ(t.host.everybody(), std::string("Hannah Ayla Bert"));
}

/// What a guest says about himself is with the host when he comes, and a second later at most when it changes. Else nothing is sent, and a host says nothing.
TEST(Session_WhatAGuestSaysAboutHimself) {
    Table t;
    using Word = std::vector<u8>;
    const auto heard = [&](net::PeerId id) {
        for (const net::Peer& p : t.host.control->players())
            if (p.id == id) return p.about;
        return Word{0xEE};
    };
    t.a.word = {1};
    t.host.word = {5};
    t.open_and_join();
    CHECK(heard(1) == Word{1} && heard(0).empty() && t.host.asked_about == 0);
    t.a.asked_about = 0;
    // (Reliable words that are under way: there are none as long as nobody has anything to say.)
    size_t waiting = 0;
    CHECK(!t.until(10, [&] { return (waiting = std::max(waiting, t.a.user->session.queued(0))) > 0; }));
    CHECK_MSG(t.a.asked_about >= 9 && t.a.asked_about <= 11, "asked %d times in ten seconds", t.a.asked_about);
    t.a.word = {2, 3};
    CHECK(t.until(1.2, [&] { return heard(1) == (Word{2, 3}); }));
    t.a.word.clear();  // there is nobody to ask
    t.run(3);
    CHECK(heard(1) == (Word{2, 3}));

    // Lost, and back with the word of now. The host hears it before anybody is told that he is back.
    t.lose(t.a);
    t.a.word = {4};
    t.cut(t.a, false);
    REQUIRE(t.until(12, [&] { return t.host.has_said("Ayse is back."); }));
    CHECK(heard(1) == Word{4});
    // It changes while he knocks at somebody who does not answer yet.
    t.b.word = {6};
    t.cut(t.b, true);
    t.b.control->join(Table::kHost);
    t.run(3);
    t.b.word = {7};
    t.run(1.2);
    t.cut(t.b, false);
    REQUIRE(t.reach(t.b, State::Connected));
    REQUIRE(t.until(1, [&] { return t.host.has_said("Bob has joined."); }));
    CHECK(heard(2) == Word{7});
}

/// The game writes its messages in capitals: whoever only makes a capital of his first letter would be announced with twice the same
/// word. The lists have it, and so has what a guest keeps of his host.
TEST(Session_ANewNameInOtherCapitals) {
    Table t;
    t.a.name = "nora";
    t.open_and_join();
    for (Machine* m : t.all()) m->said.clear();
    for (const char* name : {"Nora", "NORA", "nora"}) {
        t.a.rename(name);
        t.run(0.3);
        CHECK_EQ(t.host.everybody(), "Hanna " + std::string(name));
    }
    t.host.rename("HANNA");
    t.run(0.3);
    CHECK(t.a.everybody() == "HANNA nora" && t.a.remembered.back().name == "HANNA");
    for (Machine* m : t.all()) CHECK_MSG(m->said.empty(), "%s reads: %s", m->name.c_str(), m->said.empty() ? "" : m->said[0].c_str());
    t.a.rename("Noraa");
    t.run(0.3);
    CHECK(t.host.said == std::vector<std::string>{"nora is now called Noraa."});
}

/// Not every try: who has let him in, where he was asked, and what he is called now.
TEST(Session_RemembersWhoLetHimIn) {
    Table t;
    t.a.control->join("10.0.0.99");
    REQUIRE(t.reach(t.a, State::Connecting));
    REQUIRE(t.reach(t.a, State::Idle, 12));
    CHECK(t.a.asked.address == net::ipv4(10, 0, 0, 99) && t.a.remembered.empty());
    t.open_and_join();
    const net::Endpoint first{net::ipv4(10, 0, 0, 1), net::kDefaultPort}, second{net::ipv4(10, 0, 0, 77), net::kDefaultPort};
    CHECK(t.a.remembered == (std::vector<RecentHost>{{first, "Hanna"}}));
    t.host.rename("Hannah");
    t.run(0.3);
    CHECK(t.a.remembered.size() == 2 && t.a.remembered.back() == (RecentHost{first, "Hannah"}));
    // He has got another address, and that is where the way back has led.
    t.move(t.host, 77);
    t.run(5);
    t.lose(t.a);
    t.cut(t.a, false);
    REQUIRE(t.reach(t.a, State::Connected, 6));
    CHECK(t.a.remembered.size() == 3 && t.a.remembered.back() == (RecentHost{second, "Hannah"}));
    t.host.rename("Hanna");
    t.run(0.3);
    CHECK(t.a.remembered.size() == 4 && t.a.remembered.back() == (RecentHost{second, "Hanna"}));
    CHECK(t.host.remembered.empty() && t.b.remembered.empty());
}

/// The program ends in the middle of a game, or a moment after the player has left it, while something is still
/// under way. The others hear of it at once, and not after a minute of silence.
TEST(Session_TheProgramEnds) {
    for (const bool has_left : {false, true}) {
        for (const bool host_quits : {false, true}) {
            Table t;
            t.open_and_join();
            Machine &quits = host_quits ? t.host : t.a, &other = host_quits ? t.a : t.host;
            quits.user->greet(host_quits ? 1 : 0);
            if (has_left) quits.control->leave();
            quits.frame(0.0139);
            CHECK(quits.state() == (has_left ? State::Idle : host_quits ? State::Hosting : State::Connected));
            quits.asleep = true;
            for (int i = 0; i < 4; i++) {
                quits.control->say_goodbye();
                t.tick();
            }
            t.run(0.2);
            if (host_quits) CHECK_MSG(other.control->problem() == "The host has ended the game.", "has left %d: state %d", int(has_left), int(other.state()));
            else CHECK_MSG(other.has_said("Ayse has left."), "has left %d", int(has_left));
        }
    }
}

TEST(Session_SearchAndJoin) {
    Table t;
    t.host.control->host();
    t.a.control->search(true);
    REQUIRE(t.until(3, [&] { return !t.a.control->found().empty(); }));
    const net::FoundHost& found = t.a.control->found()[0];
    CHECK(t.a.state() == State::Searching && found.name == "Hanna" && found.compatible && found.has_room && found.players == 1);
    t.a.control->join(net::to_text(found.address));
    REQUIRE(t.reach(t.a, State::Connected));
    CHECK(t.a.control->found().empty());
    t.b.control->search(true);
    t.run(1);
    t.b.control->search(false);
    t.tick();
    CHECK(t.b.state() == State::Idle && t.b.control->found().empty());
    t.b.control->search(true);
    t.tick();
    t.b.control->host();  // ends the search
    t.tick();
    CHECK(t.b.state() == State::Hosting);
}

/// The list is open before the Wi-Fi is there, or the headset gets into another one meanwhile. A VPN swallows
/// 255.255.255.255, so only what the headset knows about its network leads to the host.
TEST(Session_SearchBeforeTheWifiIsThere) {
    for (const bool deaf : {false, true}) {
        Table t;
        t.net.set_behind_a_vpn(t.a.address);
        if (deaf) t.net.set_deaf_to_broadcasts(t.host.address);
        t.host.control->host();
        t.a.wifi = false;
        t.a.control->search(true);
        t.run(4);
        CHECK(t.a.state() == State::Searching && t.a.control->found().empty());
        t.a.wifi = true;
        CHECK_MSG(t.until(3.5, [&] { return !t.a.control->found().empty(); }), "the host hears broadcasts: %d", int(!deaf));
    }
}

/// "port" in coop.cfg, because the usual one was taken.
TEST(Session_SearchWithAnotherPort) {
    const struct {
        u16 host, guest;
        bool found;
    } cases[] = {{48000, 48000, true}, {net::kDefaultPort, 48000, true}, {48000, net::kDefaultPort, false}};
    for (const auto& c : cases) {
        for (const bool deaf : {false, true}) {
            Table t;
            t.host.my_port = c.host;
            t.a.my_port = c.guest;
            if (deaf) t.net.set_deaf_to_broadcasts(t.host.address);
            t.host.control->host();
            t.a.control->search(true);
            t.run(3);
            CHECK_MSG(t.a.control->found().empty() != c.found, "host %u, guest %u, deaf %d", c.host, c.guest, int(deaf));
            // Whoever does not have the same setting types it; without a port the usual one is meant.
            t.a.control->join(c.found ? net::to_text(t.a.control->found()[0].address) : "10.0.0.1:48000");
            CHECK(t.reach(t.a, State::Connected));
        }
    }
}

TEST(Session_AHeadsetThatIsTakenOff) {
    Table t;
    t.open_and_join();
    t.a.asleep = true;
    t.run(300);  // the host gives it up after a minute
    CHECK_EQ(t.host.everybody(), std::string("Hanna"));
    t.a.asleep = false;
    REQUIRE(t.until(20, [&] { return t.a.started == 2; }));
    t.run(0.3);
    CHECK(t.a.state() == State::Connected && t.host.has_said("Ayse is back."));

    t.host.asleep = true;  // the world stands still; its guests wait for a minute
    t.run(30);
    CHECK(t.a.state() == State::Connected);
    t.host.asleep = false;
    t.run(3);
    CHECK(t.a.state() == State::Connected && t.a.started == 2 && t.host.started == 1);
}

TEST(Session_AStartThatFails) {
    Table t;
    t.host.refuses_to_start = true;
    t.host.control->host();
    t.tick();
    CHECK(t.host.state() == State::Idle && t.host.control->problem() == "The game could not be started.");
    t.host.refuses_to_start = false;
    t.host.control->host();
    REQUIRE(t.reach(t.host, State::Hosting));
    t.a.refuses_to_start = true;
    t.a.control->join(Table::kHost);
    REQUIRE(t.until(3, [&] { return !t.a.control->problem().empty(); }));
    CHECK(t.a.state() == State::Idle && t.a.started == 0);
}

/// The connection breaks (or comes back) after every single frame of joining, for a moment or for long. In the middle of the gap both are
/// called something else.
TEST(Session_LossAtEveryStep) {
    for (int step = 0; step < 40; step++) {
        for (const double length : {0.4, 80.0}) {
            Table t(u64(step) + 100);
            t.net.quality.min_latency = 0.02, t.net.quality.max_latency = 0.05;
            t.host.control->host();
            t.a.control->join(Table::kHost);
            for (int i = 0; i < step; i++) t.tick();
            t.cut(t.a, true);
            t.run(length / 2);
            t.host.rename("Hannah"), t.a.rename("Ada");
            t.run(length / 2);
            t.cut(t.a, false);
            const bool settled = t.until(75, [&] { return t.a.state() == State::Connected || t.a.state() == State::Idle; });
            CHECK_MSG(settled, "step %d, %.1f s: state %d", step, length, int(t.a.state()));
            t.run(3);
            const bool in = t.a.state() == State::Connected;
            CHECK_MSG(in == (t.host.everybody() == "Hannah Ada"), "step %d, %.1f s: %d, the host has %s", step, length, int(t.a.state()),
                      t.host.everybody().c_str());
            if (in) CHECK_MSG(t.a.everybody() == "Hannah Ada" && t.a.remembered.back().name == "Hannah", "step %d, %.1f s: he has %s", step, length, t.a.everybody().c_str());
            if (length < 1) CHECK_MSG(in, "step %d: a short gap", step);
            if (!in) CHECK(!t.a.control->problem().empty());
        }
    }
}

/// Everybody presses anything at any time while the network is bad. It always ends in a state that is right.
/// More of it: --seeds 2000
TEST(Session_AnyOrderAtAnyTime) {
    std::set<int> seen;
#if defined(_DEBUG)
    constexpr const char* usual = "4";
#else
    constexpr const char* usual = "100";
#endif
    const u64 seeds = u64(std::atoi(testing::option("seeds", usual)));
    for (u64 seed = 1; seed <= seeds; seed++) {
        Table t(seed);
        net::Random random(seed * 77), names(seed);
        u32 fresh = 10;  // the next address that somebody gets
        t.net.quality.loss = 0.1;
        t.net.quality.min_latency = 0.01, t.net.quality.max_latency = 0.12;
        for (int round = 0; round < 60; round++) {
            for (Machine* m : t.all()) {
                const bool before = names.chance(0.1), after = names.chance(0.1);  // the order that he gives in the same frame
                const auto rename = [&](const char* mark) { m->rename(m->name.substr(0, m->name.find(' ')) + " " + std::to_string(round) + mark); };
                if (before) rename("a");
                switch (random.below(14)) {
                    case 0: m->control->host(); break;
                    case 1:
                    case 2:
                    case 3: m->control->join(net::address_text(t.all()[size_t(random.below(3))]->address)); break;
                    case 4:
                        m->control->leave();
                        if (names.chance(0.8)) m->control->host();  // and at once another one, while the last one still says goodbye
                        break;
                    case 5: m->control->kick(net::PeerId(random.below(4))); break;
                    case 6: m->control->search(random.chance(0.5)); break;
                    case 7:
                        t.cut(*m, random.chance(0.4));
                        if (names.chance(0.3)) t.net.set_offline(m->address, names.chance(0.6));
                        break;
                    case 8: m->asleep = random.chance(0.4); break;
                    case 9: m->excuse = random.chance(0.3) ? "Not now." : ""; break;
                    case 10: m->put_down_frames = random.below(100); break;
                    case 11:
                        if (random.chance(0.3)) t.move(*m, fresh++);
                        break;
                    default: break;
                }
                if (after) rename("b");
            }
            const double length = random.chance(0.15) ? random.between(30, 150) : random.between(0, 3);
            t.until(length, [&] {
                for (Machine* m : t.all()) seen.insert(int(m->state()));
                return false;
            });
        }
        for (Machine* m : t.all()) {
            t.cut(*m, false);
            t.net.set_offline(m->address, false);
            m->asleep = false;
            m->excuse.clear();
        }
        t.run(400);  // whoever waits for a host who will never come does it for five minutes
        // Every client is with a host who knows him, and every guest of a host is a client of his.
        int clients = 0, guests = 0;
        for (Machine* m : t.all()) {
            const State s = m->state();
            for (const net::Peer& p : m->control->players())
                CHECK_MSG(p.name == t.host.name || p.name == t.a.name || p.name == t.b.name, "seed %d: %s has a %s in his list, and nobody is called that", int(seed),
                          m->name.c_str(), p.name.c_str());
            CHECK_MSG(s == State::Idle || s == State::Searching || s == State::Hosting || s == State::Connected, "seed %d: %s in state %d", int(seed),
                      m->name.c_str(), int(s));
            // Somebody was called that before, and he hears nothing about himself. What he keeps of his host is what that one is called now.
            for (const std::string& line : m->said) {
                const size_t at = line.find(" is now called ");
                if (at == line.npos) continue;
                const std::string was = line.substr(0, at), is = line.substr(at + 15, line.size() - at - 16), who = was.substr(0, was.find(' '));
                CHECK_MSG(is.starts_with(who + " ") && is != was && !m->name.starts_with(who), "seed %d: %s reads \"%s\"", int(seed), m->name.c_str(), line.c_str());
            }
            if (s == State::Connected) CHECK_EQ(m->remembered.back().name, m->control->players()[0].name);
            clients += s == State::Connected;
            if (s == State::Hosting) guests += int(m->control->players().size()) - 1;
        }
        CHECK_MSG(clients == guests, "seed %d: %d clients, %d guests", int(seed), clients, guests);
    }
    for (int s = 0; s < 8; s++) CHECK_MSG(seen.count(s) || seeds < 100, "state %d was not reached", s);
}

/// Into the game of somebody who goes on with a run. The player has not asked for it, so a try that leads nowhere makes no noise and
/// leaves the address alone that he has typed.
TEST(Session_AlongWithARun) {
    using How = Ending::How;
    Table t;
    const net::Endpoint host{t.host.address, net::kDefaultPort}, nobody{net::ipv4(10, 0, 0, 99), net::kDefaultPort};
    t.host.control->plays(77);  // too early
    t.host.control->host();
    REQUIRE(t.reach(t.host, State::Hosting));
    t.host.control->plays(77);
    CHECK(t.a.control->come_along(host, 77) && t.a.state() == State::Connecting && t.a.control->joined_for() == 77);
    CHECK(!t.a.control->come_along(host, 77));  // one at a time
    REQUIRE(t.reach(t.a, State::Connected));
    t.run(0.3);
    CHECK(t.a.control->joined_for() == 77 && t.a.asked == net::Endpoint{} && t.a.has_said("You are in the game of Hanna."));
    CHECK(t.a.remembered.size() == 1);  // but he has been there
    t.host.control->leave("", session::Leave::Saved);
    REQUIRE(t.reach(t.a, State::Idle));
    CHECK(t.a.control->problem() == "The host has saved the run. Your things are saved too." && t.a.has_said("The host has saved the run."));
    REQUIRE(t.a.endings.size() == 1);
    CHECK(t.a.endings[0].how == How::Other && t.a.endings[0].guest);
    CHECK_IN_RANGE(t.a.endings[0].lasted, 0.2, 1.0);
    CHECK(t.host.endings.size() == 1 && t.host.endings[0].how == How::ByPlayer && !t.host.endings[0].guest);

    t.a.said.clear();
    CHECK(t.a.control->come_along(nobody, 77));
    REQUIRE(t.reach(t.a, State::Idle, 12));
    CHECK(t.a.said.empty() && t.a.control->problem().empty());
    CHECK(t.a.endings.size() == 2 && t.a.endings[1].how == How::Other && t.a.endings[1].lasted == 0);

    // It is not tried when it cannot be.
    t.a.excuse = "Wait until the scene is loaded.";
    CHECK(!t.a.control->come_along(host, 77) && t.a.control->problem().empty());
    t.a.excuse.clear();
    CHECK(!t.a.control->come_along(host, 0) && !t.a.control->come_along({}, 77));
    t.a.no_sockets = true;
    CHECK(!t.a.control->come_along(host, 77) && t.a.state() == State::Idle && t.a.said.empty());
    CHECK(t.a.endings.size() == 2);
}

/// How a game or a try has ended decides whether he is fetched again.
TEST(Session_HowItHasEnded) {
    using How = Ending::How;
    const auto last = [](Machine& m) {
        REQUIRE(!m.endings.empty());
        const Ending e = m.endings.back();
        m.endings.clear();
        return e;
    };
    const net::Endpoint host{net::ipv4(10, 0, 0, 1), net::kDefaultPort};
    {
        Table t;
        t.open_and_join();
        t.a.control->leave();
        REQUIRE(t.reach(t.a, State::Idle));
        CHECK(last(t.a).how == How::ByPlayer);
        t.a.control->join(Table::kHost);
        REQUIRE(t.reach(t.a, State::Connected));
        t.a.control->leave("The host has begun something else.", session::Leave::Waits);
        REQUIRE(t.reach(t.a, State::Idle));
        CHECK(last(t.a).how == How::Waiting && t.a.control->problem() == "The host has begun something else.");
        t.a.control->join(Table::kHost);  // and cancelled
        t.tick();
        t.a.control->leave();
        t.tick();
        CHECK(last(t.a).how == How::ByPlayer);
        CHECK(t.a.control->come_along(host, 5));
        REQUIRE(t.reach(t.a, State::Connected));
        t.run(0.5);
        t.host.control->kick(1);
        REQUIRE(t.reach(t.a, State::Idle));
        CHECK(last(t.a).how == How::Kicked);
        CHECK(t.a.control->come_along(host, 5));  // he is not let in any more
        REQUIRE(t.reach(t.a, State::Idle));
        CHECK(last(t.a).how == How::Kicked);
    }
    {
        Table t;
        t.host.control->host();
        t.a.compat = 8;
        t.a.control->join(Table::kHost);
        REQUIRE(t.until(3, [&] { return !t.a.endings.empty(); }));
        const Ending e = last(t.a);
        CHECK(e.how == How::Refused && e.lasted == 0 && e.guest);
    }
    {
        // Lost, back, and lost for good: all of it was one game.
        Table t;
        t.open_and_join();
        t.run(20);
        t.lose(t.a);
        CHECK(t.a.endings.empty());
        t.cut(t.a, false);
        REQUIRE(t.reach(t.a, State::Connected, 5));
        t.host.asleep = true;
        t.cut(t.host, true);
        REQUIRE(t.reach(t.a, State::Idle, 310));
        const Ending e = last(t.a);
        CHECK(e.how == How::Other && e.lasted > 130);
    }
    {
        Table t;
        t.open_and_join();
        t.lose(t.a);
        t.a.control->leave();
        t.tick();
        CHECK(last(t.a).how == How::ByPlayer);
    }
}

/// A guest hears where else the host is, for another day; also of a network that has come later.
TEST(Session_WhereTheHostCanBeFound) {
    Table t;
    t.host.wifi = false;
    t.host.my_port = 48000;
    t.host.control->host();
    REQUIRE(t.reach(t.host, State::Hosting));
    CHECK(t.host.control->host_places().empty() && t.host.control->lasting_id(0) == t.host.install);
    t.host.wifi = true;
    t.run(11);
    t.net.move(t.host.address, net::ipv4(10, 0, 0, 77));  // (the address by which he is asked is another one than he knows of)
    t.a.control->join("10.0.0.77:48000");
    REQUIRE(t.reach(t.a, State::Connected));
    CHECK((t.a.control->host_places() == std::vector<net::Endpoint>{{net::ipv4(10, 0, 0, 77), 48000}, {net::ipv4(10, 0, 0, 1), 48000}}));
    t.run(0.3);
    CHECK(t.host.control->lasting_id(1) == t.a.install && t.a.control->lasting_id(0) == 0);
    t.a.control->leave();
    REQUIRE(t.reach(t.a, State::Idle));
    CHECK(t.a.control->host_places().empty() && t.host.control->lasting_id(3) == 0);
}

/// Nobody's address stands in the log. What helps whoever looks for a fault is the way to it.
TEST(Session_TheLogSaysOnWhichWayAHostIsReached) {
    const std::vector<net::LocalNetwork> networks{{net::ipv4(192, 168, 1, 20), 24, "wlan0"}, {net::ipv4(100, 101, 102, 103), 32, "tun0"}};
    const auto way = [&](u8 a, u8 b, u8 c, u8 d) { return std::string(way_to({net::ipv4(a, b, c, d), 47777}, networks)); };
    CHECK_EQ(way(192, 168, 1, 7), std::string("in the same network"));
    CHECK_EQ(way(192, 168, 2, 7), std::string("in another private network"));
    CHECK_EQ(way(172, 31, 0, 1), std::string("in another private network"));
    CHECK_EQ(way(172, 32, 0, 1), std::string("on the internet"));
    CHECK_EQ(way(100, 127, 0, 1), std::string("over Tailscale or another VPN"));
    CHECK_EQ(way(100, 128, 0, 1), std::string("on the internet"));
    CHECK_EQ(way(203, 0, 113, 9), std::string("on the internet"));
    CHECK_EQ(way(127, 0, 0, 1), std::string("on this headset itself"));
    CHECK_EQ(way(192, 168, 1, 20), std::string("on this headset itself"));
    CHECK_EQ(way(100, 101, 102, 103), std::string("on this headset itself"));
}
