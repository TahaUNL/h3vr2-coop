// Joining, leaving, coming back, being thrown out; what everybody knows about the others.
#include "net/session.hpp"

#include <iterator>
#include <map>

#include "base/letters.hpp"
#include "net/handshake.hpp"
#include "net/names.hpp"
#include "session_helpers.hpp"

using namespace coop;
using namespace coop::net;

namespace {

using Leaves = std::vector<Leaving>;
using Silences = std::vector<Silence>;
using Ends = std::vector<EndReason>;
using Renamings = std::vector<Renaming>;
using letters::Shapes;

const u8 kOneByte[] = {42};

TEST(Join_NumbersAndNames) {
    QuietLog quiet;
    Table t(1);
    SessionConfig hc = t.config("Łucja");
    hc.me.content_hash = 111;
    Node& host = t.host(hc);
    CHECK(host.active() && host.session->is_host() && host.session->local_id() == 0);
    SessionConfig ac = t.config("Bob");
    ac.me.version = "1.1";
    ac.me.content_hash = 222;
    Node& a = t.join(ac);
    CHECK(a.session->state() == SessionState::Joining);
    CHECK(a.session->peers().empty() && a.session->local_id() == kNoPeer);
    CHECK(a.session->send(0, kOneByte, Delivery::ReliableOrdered) == SendResult::NotConnected);
    REQUIRE(t.until(1, [&] { return host.joins.size() == 1; }));

    CHECK(a.active() && !a.session->is_host() && a.session->local_id() == 1);
    CHECK_EQ(a.joined, 1);
    CHECK_EQ(host.joined, 0);
    REQUIRE(a.joins.size() == 1u);
    CHECK(a.joins[0].id == 0 && a.joins[0].name == "Łucja" && a.joins[0].version == "1.0" && a.joins[0].content_hash == 111);
    CHECK(host.joins[0].id == 1 && host.joins[0].name == "Bob" && host.joins[0].version == "1.1" && host.joins[0].content_hash == 222);
    CHECK(!host.joins[0].returned && !host.joins[0].local && !host.joins[0].silent);
    CHECK((a.numbers() == std::vector<int>{0, 1}) && (host.numbers() == std::vector<int>{0, 1}));
    CHECK(a.session->find(1)->local && !a.session->find(0)->local);
    CHECK(host.session->find(3) == nullptr);
}

TEST(Messages_BothWaysAndToAll) {
    QuietLog quiet;
    Table t(2);
    Node& host = t.host();
    Node &a = t.join("a"), &b = t.join("b"), &c = t.join("c");
    REQUIRE(t.everybody_has(4, 2));
    CHECK_EQ(int(host.session->send_to_all(numbered(1, 10), Delivery::ReliableOrdered)), 0);
    CHECK_EQ(int(host.session->send_to_all(numbered(2, 10), Delivery::Unreliable, 2)), 0);
    CHECK(host.session->send(3, numbered(3, 10), Delivery::ReliableUnordered) == SendResult::Ok);
    CHECK(host.session->send(0, kOneByte, Delivery::ReliableOrdered) == SendResult::NotConnected);  // itself
    CHECK(host.session->send(9, kOneByte, Delivery::ReliableOrdered) == SendResult::NotConnected);
    for (Node* n : {&a, &b, &c}) {
        CHECK(n->session->send(0, numbered(n->session->local_id(), 10), Delivery::ReliableUnordered) == SendResult::Ok);
        CHECK(n->session->send(n == &a ? PeerId(2) : PeerId(1), kOneByte, Delivery::ReliableOrdered) == SendResult::NotConnected);  // only through the host
    }
    t.run(0.5);
    std::vector<int> from;
    for (const Told& m : host.messages) {
        CHECK_EQ(number_of(m.data), int(m.from));
        from.push_back(m.from);
    }
    CHECK((sorted(from) == std::vector<int>{1, 2, 3}));
    for (Node* n : {&a, &b, &c}) {
        const int id = n->session->local_id();
        CHECK((numbers_told(*n, Delivery::ReliableOrdered) == std::vector<int>{1}));
        CHECK_EQ(numbers_told(*n, Delivery::Unreliable).size(), id == 2 ? 0u : 1u);
        CHECK_EQ(numbers_told(*n, Delivery::ReliableUnordered).size(), id == 3 ? 1u : 0u);
        for (const Told& m : n->messages) CHECK_EQ(int(m.from), 0);
    }
}

/// What is sent from inside the callbacks of joining arrives, whatever the network does.
TEST(Messages_FromTheFirstMoment) {
    QuietLog quiet;
    struct Eager : Node {
        void on_joined() override {
            Node::on_joined();
            for (Delivery d : {Delivery::ReliableUnordered, Delivery::ReliableOrdered}) session->send(0, numbered(7, 3000), d);
        }
        void on_peer_joined(const Peer& p) override {
            Node::on_peer_joined(p);
            if (session->is_host())
                for (Delivery d : {Delivery::ReliableUnordered, Delivery::ReliableOrdered}) session->send(p.id, numbered(8, 3000), d);
        }
    };
    for (u64 seed = 1; seed <= 40; seed++) {
        Table t(seed);
        t.net.quality = {.min_latency = 0.005, .max_latency = 0.12, .loss = 0.25, .duplicate = 0.1};
        t.nodes.push_back(std::make_unique<Eager>());
        t.nodes.push_back(std::make_unique<Eager>());
        Node &host = *t.nodes[0], &a = *t.nodes[1];
        auto socket = t.net.open(kDefaultPort);
        host.address = socket->local();
        host.session = Session::host(std::move(socket), t.fresh(t.config("host")), host);
        t.join_again(a, t.config("a"));
        REQUIRE_MSG(t.until(10, [&] { return host.messages.size() == 2 && a.messages.size() == 2; }), "seed %d: %d and %d of 2", int(seed),
                    int(host.messages.size()), int(a.messages.size()));
        t.run(0.5);
        CHECK(host.messages.size() == 2 && a.messages.size() == 2 && host.joins.size() == 1);
    }
}

TEST(Refusal_SaysWhy) {
    QuietLog quiet;
    Table t(3);
    Node& host = t.host();
    const auto refused = [&](SessionConfig c) {
        Node& n = t.join(c);
        CHECK(t.until(1, [&] { return n.ended(); }));
        CHECK(n.session->end_reason() == EndReason::Refused && !may_rejoin(n.session->end_reason()));
        CHECK((n.ends == Ends{EndReason::Refused}));
        CHECK(n.joined == 0 && n.joins.empty() && n.leaves.empty());
        CHECK(n.session->finished());
        const std::string text = explain(n.session->refusal(), c.me);
        t.nodes.pop_back();
        return text;
    };
    SessionConfig other = t.config("x");
    other.me.compat = 0xC1;
    other.me.version = "1.1";
    CHECK_EQ(refused(other), std::string("Use the same mod version. Host: 1.0, you: 1.1."));
    other.me.game_build = 200600;
    CHECK_EQ(refused(other), std::string("The host has version 200522 of the game, you have 200600."));
    other.me.game_build = 200522;
    other.me.version = "1.0";
    CHECK(refused(other).find("another build of mod 1.0") != std::string::npos);

    // The same compat number: everything else is only text.
    SessionConfig same = t.config("y");
    same.me.version = "0.9";
    same.me.game_build = 7;
    t.join(same);
    CHECK(t.everybody_has(2, 1));

    host.session->set_open(false);
    CHECK_EQ(refused(t.config("z")), std::string("The host lets nobody in at the moment."));
    host.session->set_open(true);
    t.join("b"), t.join("c");
    REQUIRE(t.everybody_has(4, 1));
    CHECK_EQ(refused(t.config("d")), std::string("The game is full (4 of 4 players)."));
    CHECK_EQ(host.joins.size(), 3u);
    CHECK(host.leaves.empty());
}

/// Both have to do something about another version, so the host hears of it as well: once, however often it is knocked.
TEST(Refusal_TheHostHearsOfAnotherVersion) {
    QuietLog quiet;
    Table t(5);
    Node& host = t.host();
    const Identity mine = t.config("host").me;
    SessionConfig other = t.config("Ada", 7);
    other.me.compat = 0xC1;
    other.me.version = "1.1";
    // The answers get lost: he knocks for as long as he has patience.
    other.join_timeout = 3;
    Node& ada = *t.nodes.emplace_back(std::make_unique<Node>());
    ada.address = {ipv4(10, 0, 0, 77), 40000};
    t.net.cut(ada.address.address, false, true);
    t.join_again(ada, other);
    CHECK(t.until(4, [&] { return ada.ended(); }) && ada.session->end_reason() == EndReason::NoAnswer);
    REQUIRE(host.turned_away.size() == 1);
    CHECK_EQ(explain(host.turned_away[0], mine), std::string("Ada cannot join: mod 1.1, you have 1.0. Use the same version."));
    t.net.cut(ada.address.address, false, false);
    const auto tries = [&](const SessionConfig& c) {
        t.join_again(ada, c);
        CHECK(t.until(1, [&] { return ada.ended(); }) && ada.session->end_reason() == EndReason::Refused);
        return host.turned_away.size();
    };
    CHECK_EQ(tries(other), 1u);  // again at once
    t.run(30);
    CHECK_EQ(tries(other), 2u);

    // Without an install id it is the address that counts.
    t.run(31);
    other.me.install_id = 0;
    other.me.version = "1.0";
    other.me.game_build = 200600;
    CHECK(tries(other) == 3 && tries(other) == 3);
    CHECK_EQ(explain(host.turned_away[2], mine), std::string("Ada cannot join: version 200600 of the game, you have 200522."));
    other.me.game_build = 200522;
    t.run(31);
    CHECK_EQ(tries(other), 4u);
    CHECK_EQ(explain(host.turned_away[3], mine), std::string("Ada cannot join: another build of mod 1.0, or other game content."));

    // Somebody who invents names and numbers.
    t.run(31);
    for (u64 i = 1; i <= 20; i++) {
        other.me.install_id = 100 + i;
        other.me.name = "\x01 A\nB " + std::to_string(i);
        tries(other);
    }
    CHECK_EQ(host.turned_away.size(), 10u);
    CHECK_EQ(host.turned_away[4].name, std::string("A B 1"));

    // Whoever fits, or is refused for another reason, is nobody to mention.
    t.run(31);
    host.session->set_open(false);
    CHECK_EQ(tries(t.config("z", 9)), 10u);
    host.session->set_open(true);
    t.join(t.config("Bob", 8));
    CHECK(t.until(1, [&] { return host.joins.size() == 1; }));
    CHECK(host.turned_away.size() == 10 && host.leaves.empty());
}

TEST(Join_NobodyThere) {
    QuietLog quiet;
    Table t(4);
    Node& lonely = *t.nodes.emplace_back(std::make_unique<Node>());
    const Endpoint nobody{ipv4(10, 200, 0, 1), kDefaultPort};
    SessionConfig c = t.config("lonely");
    c.join_timeout = 2;
    t.join_again(lonely, c, &nobody);
    REQUIRE(t.until(5, [&] { return lonely.ended(); }));
    CHECK_IN_RANGE(t.net.now, 1.99, 2.1);
    CHECK((lonely.ends == Ends{EndReason::NoAnswer}));
    CHECK(may_rejoin(lonely.session->end_reason()));
    CHECK(lonely.session->finished());

    Node n;
    CHECK(Session::join(t.net.open(), {kBroadcast, 1}, c, n) == nullptr);
    CHECK(Session::join(t.net.open(), {0, 1}, c, n) == nullptr);
    CHECK(Session::join(nullptr, nobody, c, n) == nullptr);
    c.max_players = 5;
    CHECK(Session::host(t.net.open(), c, n) == nullptr);
    c.max_players = 4;
    c.transport.lost_after = c.transport.silent_after;
    CHECK(Session::host(t.net.open(), c, n) == nullptr);
    CHECK(Session::join(t.net.open(), nobody, c, n) == nullptr);
}

TEST(FourPlayers_OnABadNetwork) {
    QuietLog quiet;
    Table t(5);
    t.net.quality = {.min_latency = 0.01, .max_latency = 0.06, .loss = 0.1, .duplicate = 0.05};
    Node& host = t.host();
    for (const char* name : {"p1", "p2", "p3"}) t.join(name);
    REQUIRE(t.everybody_has(4, 10));
    std::vector<int> numbers;
    for (auto& n : t.nodes) {
        numbers.push_back(n->session->local_id());
        CHECK((n->numbers() == std::vector<int>{0, 1, 2, 3}));
        CHECK_EQ(n->joins.size(), 3u);
        for (auto& other : t.nodes) CHECK(n->name_of(other->session->local_id()) == other->name_of(other->session->local_id()));
    }
    CHECK((sorted(numbers) == std::vector<int>{0, 1, 2, 3}));

    // One leaves by himself: the others hear it, he hears nothing.
    Node* leaver = nullptr;
    for (auto& n : t.nodes)
        if (n->session->local_id() == 2) leaver = n.get();
    leaver->session->leave();
    CHECK(leaver->ended() && leaver->session->end_reason() == EndReason::Left && leaver->session->peers().empty());
    CHECK(!leaver->session->finished());
    REQUIRE(t.until(5, [&] {
        return std::all_of(t.nodes.begin(), t.nodes.end(), [&](auto& n) { return n.get() == leaver || n->leaves.size() == 1; });
    }));
    for (auto& n : t.nodes)
        if (n.get() != leaver) CHECK((n->leaves == Leaves{{2, LeaveReason::Left}}));
    CHECK(t.until(4, [&] { return leaver->session->finished(); }));
    CHECK(leaver->ends.empty() && leaver->leaves.empty());

    // The host ends it.
    t.run(1);
    host.session->leave();
    REQUIRE(t.until(5, [&] { return std::all_of(t.nodes.begin(), t.nodes.end(), [](auto& n) { return n->ended(); }); }));
    for (auto& n : t.nodes) {
        if (n.get() == leaver || n.get() == &host) continue;
        CHECK((n->ends == Ends{EndReason::HostLeft}));
        CHECK(!may_rejoin(n->session->end_reason()));
        CHECK_EQ(n->leaves.size(), 3u);  // number 2 before, now the host and the other one
        CHECK(n->leaves.back().reason == LeaveReason::Ended);
    }
    CHECK(host.ends.empty());
    CHECK(t.until(4, [&] { return host.session->finished(); }));
}

TEST(Leave_IsQuickOnAGoodNetwork) {
    QuietLog quiet;
    Table t(31);
    Node& host = t.host();
    Node& a = t.join("a");
    REQUIRE(t.everybody_has(2, 1));
    a.session->send(0, numbered(1, 3000), Delivery::ReliableOrdered);
    a.session->leave();
    REQUIRE(t.until(0.2, [&] { return host.leaves.size() == 1 && a.session->finished(); }));
    CHECK_EQ(host.messages.size(), 1u);
    t.join("b");
    REQUIRE(t.until(1, [&] { return host.session->peers().size() == 2; }));
    host.session->leave();
    CHECK(t.until(0.2, [&] { return host.session->finished() && t.nodes.back()->ended(); }));
}

/// Longest that leave() can take: nobody answers any more.
TEST(Leave_IsOverSoonEvenWithoutAnswers) {
    QuietLog quiet;
    Table t(6);
    Node& host = t.host();
    Node& a = t.join("a");
    REQUIRE(t.everybody_has(2, 1));
    host.session->send(1, numbered(1, 100000), Delivery::ReliableOrdered);
    t.net.cut(a.address.address, true, true);
    host.session->leave();
    CHECK(t.until(4, [&] { return host.session->finished(); }));
}

TEST(End_WithoutLeaveIsHeardToo) {
    QuietLog quiet;
    Table t(7);
    t.host();
    Node &a = t.join("a"), &b = t.join("b");
    REQUIRE(t.everybody_has(3, 1));
    b.session.reset();
    REQUIRE(t.until(1, [&] { return !a.leaves.empty(); }));
    CHECK((a.leaves == Leaves{{2, LeaveReason::Left}}));
    t.nodes[0]->session.reset();
    REQUIRE(t.until(1, [&] { return a.ended(); }));
    CHECK((a.ends == Ends{EndReason::HostLeft}));
}

/// Everybody hears that the run is saved: who is in, who is only just being let in, and also when much is under way.
TEST(End_TheHostHasSaved) {
    QuietLog quiet;
    for (const int under_way : {0, 200000})
        for (u64 seed = 1; seed <= 20; seed++) {
            Table t(seed);
            t.net.quality = {.min_latency = 0.04, .max_latency = 0.06, .loss = 0.1};
            Node& host = t.host();
            Node &a = t.join("a"), &b = t.join("b");
            REQUIRE(t.everybody_has(3, 3));
            Node& c = t.join("c");
            t.until(2, [&] { return c.active(); });
            if (under_way) host.session->send(1, std::vector<u8>(size_t(under_way)), Delivery::ReliableOrdered);
            host.session->leave(true);
            CHECK(t.until(4, [&] { return host.session->finished() && a.ended() && b.ended() && c.ended(); }));
            for (Node* n : {&a, &b, &c}) CHECK((n->ends == Ends{EndReason::HostSaved}));
        }
    CHECK(!may_rejoin(EndReason::HostSaved));

    // He has knocked, and the answer is still on its way to him.
    Table t(5);
    t.net.quality = {.min_latency = 0.05, .max_latency = 0.05};
    Node& host = t.host();
    Node& a = t.join("a");
    t.run(0.07);
    CHECK(!a.active() && host.session->peers().size() == 1);
    host.session->leave(true);
    CHECK(t.until(1, [&] { return a.ended(); }) && (a.ends == Ends{EndReason::HostSaved}));

    // A guest saves nothing for others.
    Table u(6);
    Node& stays = u.host();
    Node& goes = u.join("goes");
    REQUIRE(u.everybody_has(2, 1));
    goes.session->leave(true);
    CHECK(u.until(1, [&] { return !stays.leaves.empty(); }) && (stays.leaves == Leaves{{1, LeaveReason::Left}}));
}

/// A guest who was silent when the host has ended it, or whom he had given up before, hears it when he asks: as long as anybody listens there.
TEST(End_WhoWasAwayHearsItToo) {
    QuietLog quiet;
    for (const bool saved : {false, true})
        for (const double before : {5.0, 40.0}) {
            Table t(7);
            SessionConfig hc = t.config("host"), ac = t.config("a", 501);
            hc.transport.lost_after = 20;
            ac.transport.lost_after = 300;
            Node& host = t.host(hc);
            Node& a = t.join(ac);
            REQUIRE(t.everybody_has(2, 1));
            t.net.cut(a.address.address, true, true);
            t.run(before);
            CHECK_EQ(host.leaves.size(), size_t(before > 20));
            host.session->leave(saved);
            t.run(30);
            CHECK(host.session->finished() && a.active());
            t.net.cut(a.address.address, false, false);
            REQUIRE_MSG(t.until(2, [&] { return a.ended(); }), "silent for %.0f s before", before);
            CHECK((a.ends == Ends{saved ? EndReason::HostSaved : EndReason::HostLeft}));
            // The same for somebody who knocks now.
            Node& b = t.join("b");
            REQUIRE(t.until(1, [&] { return b.ended(); }));
            CHECK((b.ends == Ends{saved ? EndReason::HostSaved : EndReason::HostLeft}));
        }
}

/// Whoever comes in is told where else the host can be found, as it is at that moment.
TEST(Join_WhereElseTheHostIs) {
    QuietLog quiet;
    Table t(8);
    Node& host = t.host();
    Node& early = t.join("early");
    REQUIRE(t.everybody_has(2, 1));
    CHECK(early.session->addresses().empty());

    const Endpoint wifi{ipv4(192, 168, 1, 20), 47777}, far{ipv4(100, 64, 1, 2), 48000}, third{ipv4(10, 1, 1, 1), 1}, fourth{ipv4(10, 1, 1, 2), 2};
    const Endpoint all[] = {wifi, {kBroadcast, 5}, far, wifi, {kAnyAddress, 7}, third, fourth, {ipv4(10, 1, 1, 3), 3}};
    host.session->set_addresses(all);
    early.session->set_addresses(all);  // only a host is asked for that
    Node& late = t.join("late");
    REQUIRE(t.everybody_has(3, 1));
    const std::span<const Endpoint> told = late.session->addresses();
    CHECK((std::vector<Endpoint>(told.begin(), told.end()) == std::vector<Endpoint>{wifi, far, third, fourth}));
    CHECK(early.session->addresses().empty());
    host.session->leave(true);
    REQUIRE(t.until(1, [&] { return late.ended(); }));
    CHECK_EQ(late.session->addresses().size(), 4u);
}

/// A player is known to the host by the number of his headset, whatever number he has in the session.
TEST(Return_IsKnownForGood) {
    QuietLog quiet;
    Table t(10);
    Node& host = t.host(t.config("host", 500));
    Node &a = t.join(t.config("a", 501)), &b = t.join("b");
    REQUIRE(t.everybody_has(3, 1));
    const auto id = [&](const std::string& name) {
        for (const Peer& p : host.session->peers())
            if (p.name == name) return host.session->lasting_id(p.id);
        return u64(1);
    };
    CHECK(id("host") == 500 && id("a") == 501 && id("b") == 0);
    CHECK(host.session->lasting_id(3) == 0 && host.session->lasting_id(kNoPeer) == 0);
    CHECK(a.session->lasting_id(0) == 0 && a.session->lasting_id(a.session->local_id()) == 0 && b.session->lasting_id(0) == 0);
    const PeerId was = a.session->local_id();
    a.session->leave();
    REQUIRE(t.until(1, [&] { return host.session->peers().size() == 2; }));
    CHECK(host.session->lasting_id(was) == 0);
}

/// The program ends: it says goodbye four times and does nothing else any more. In play there is nearly always
/// something under way that has not been confirmed; the others must not wait for that.
TEST(End_InTheMiddleOfPlay) {
    QuietLog quiet;
    for (const bool host_quits : {true, false})
        for (const int under_way : {0, 1, 40, 300000}) {
            for (const double loss : {0.0, 0.2}) {
                int unheard = 0;
                for (u64 seed = 1; seed <= 100; seed++) {
                    Table t(seed);
                    t.net.quality = {.min_latency = 0.03, .max_latency = 0.032};
                    Node& host = t.host();
                    Node& a = t.join("a");
                    REQUIRE(t.everybody_has(2, 2));
                    t.run(0.3);
                    Node &quitter = host_quits ? host : a, &other = host_quits ? a : host;
                    if (under_way) quitter.session->send(host_quits ? 1 : 0, std::vector<u8>(size_t(under_way)), Delivery::ReliableOrdered);
                    t.tick();
                    t.net.quality.loss = loss;
                    quitter.still = true;
                    for (int i = 0; i < 4; i++) {
                        quitter.session->leave();
                        quitter.session->hurry_goodbye();
                        t.tick();
                        if (i % 2 == 0) t.tick();
                    }
                    if (!t.until(1, [&] { return host_quits ? other.ended() : !other.leaves.empty(); })) unheard++;
                    else CHECK(host_quits ? (other.ends == Ends{EndReason::HostLeft}) : (other.leaves == Leaves{{1, LeaveReason::Left}}));
                }
                CHECK_MSG(unheard <= (loss > 0 ? 2 : 0), "%s quits, %d reliable bytes under way, %.0f %% loss: %d of 100 times nobody hears of it",
                          host_quits ? "the host" : "a guest", under_way, loss * 100, unheard);
            }
        }
}

/// The program goes on after all: the session ends as it does without hurry.
TEST(End_HurriedAndThenNotTheEnd) {
    QuietLog quiet;
    for (const bool heard : {true, false}) {
        Table t(33);
        Node& host = t.host();
        Node &a = t.join("a"), &b = t.join("b");
        REQUIRE(t.everybody_has(3, 1));
        host.session->hurry_goodbye();  // nobody has left yet: nothing
        t.run(0.2);
        CHECK(a.active() && b.active());
        host.session->send_to_all(numbered(1, 50000), Delivery::ReliableOrdered);
        if (!heard) t.net.cut(host.address.address, true, true);
        host.session->leave();
        for (int i = 0; i < 8; i++) host.session->hurry_goodbye();
        CHECK(t.until(heard ? 0.2 : 4, [&] { return host.session->finished(); }));
        t.net.cut(host.address.address, false, false);
        t.run(1);
        CHECK((a.ends == Ends{EndReason::HostLeft}) && (b.ends == Ends{EndReason::HostLeft}));
    }
}

// ---- coming back

TEST(Return_GivesTheOldNumber) {
    QuietLog quiet;
    Table t(8);
    Node& host = t.host();
    const SessionConfig ac = t.config("a", 501), bc = t.config("b", 502);
    Node &a = t.join(ac);
    REQUIRE(t.everybody_has(2, 1));
    Node &b = t.join(bc);
    REQUIRE(t.everybody_has(3, 1));
    a.session->leave();
    REQUIRE(t.until(1, [&] { return host.leaves.size() == 1; }));
    t.run(100);

    // Somebody new does not get number 1: it is kept.
    Node& c = t.join(t.config("c", 503));
    REQUIRE(t.until(1, [&] { return c.active(); }));
    CHECK_EQ(int(c.session->local_id()), 3);
    t.join_again(a, ac);
    REQUIRE(t.everybody_has(4, 1));
    CHECK_EQ(int(a.session->local_id()), 1);
    CHECK(a.session->find(1)->returned && host.joins.back().returned && host.joins.back().id == 1);
    CHECK(b.joins.back().returned && b.session->find(1)->returned);
    CHECK(!c.session->find(3)->returned && !host.session->find(2)->returned);

    // Everybody gets his own, whoever comes back first.
    a.session->leave(), b.session->leave();
    REQUIRE(t.until(1, [&] { return host.session->peers().size() == 2; }));
    t.join_again(b, bc);
    REQUIRE(t.until(1, [&] { return b.active(); }));
    t.join_again(a, ac);
    REQUIRE(t.everybody_has(4, 1));
    CHECK(b.session->local_id() == 2 && a.session->local_id() == 1);

    // When it is the only free one, somebody new gets it, and the old owner comes too late.
    a.session->leave();
    REQUIRE(t.until(1, [&] { return host.session->peers().size() == 3; }));
    Node& d = t.join(t.config("d", 504));
    REQUIRE(t.until(1, [&] { return d.active(); }));
    CHECK_EQ(int(d.session->local_id()), 1);
    CHECK(!d.session->find(1)->returned);
    t.join_again(a, ac);
    REQUIRE(t.until(1, [&] { return a.ended(); }));
    CHECK(a.session->refusal().reason == RefuseReason::Full);
}

/// His number is given away in the very moment in which he comes back: he is in, but as a new one.
TEST(Return_TooLateForTheOldNumber) {
    QuietLog quiet;
    Table t(32);
    Node& host = t.host();
    const SessionConfig ac = t.config("a", 501);
    Node& a = t.join(ac);
    REQUIRE(t.everybody_has(2, 1));
    Node& b = t.join(t.config("b", 502));
    REQUIRE(t.everybody_has(3, 1));
    t.join(t.config("c", 503));
    REQUIRE(t.everybody_has(4, 1));
    a.session->leave();
    REQUIRE(t.until(1, [&] { return host.session->peers().size() == 3; }));
    b.session->leave();
    REQUIRE(t.until(1, [&] { return host.session->peers().size() == 2; }));
    Node& d = t.join(t.config("d", 504));  // both free numbers are kept; he gets the one that was left first
    t.join_again(a, ac);
    std::swap(t.nodes[1], t.nodes.back());  // d knocks before a does
    REQUIRE(t.until(1, [&] { return host.session->peers().size() == 4; }));
    CHECK(d.session->local_id() == 1 && a.session->local_id() == 2);
    CHECK(!a.session->find(2)->returned && !host.session->find(2)->returned && !host.session->find(1)->returned);
}

TEST(Return_IsForgottenAfterAWhile) {
    QuietLog quiet;
    Table t(9);
    SessionConfig hc = t.config("host");
    hc.remember_for = 20;
    Node& host = t.host(hc);
    const SessionConfig ac = t.config("a", 501);
    Node& a = t.join(ac);
    REQUIRE(t.everybody_has(2, 1));
    a.session->leave();
    t.run(21);
    host.session->set_open(false);
    t.join_again(a, ac);
    REQUIRE(t.until(1, [&] { return a.ended(); }));
    CHECK(a.session->refusal().reason == RefuseReason::Closed);
}

/// A closed session is closed to strangers only.
TEST(Return_IntoAClosedSession) {
    QuietLog quiet;
    Table t(10);
    Node& host = t.host();
    const SessionConfig ac = t.config("a", 501);
    Node& a = t.join(ac);
    REQUIRE(t.everybody_has(2, 1));
    host.session->set_open(false);
    a.session->leave();
    t.run(5);
    t.join_again(a, ac);
    CHECK(t.everybody_has(2, 1));
}

/// Two without an id do not inherit anything from each other.
TEST(Return_NeedsAnId) {
    QuietLog quiet;
    Table t(11);
    Node& host = t.host();
    Node& a = t.join("a");
    REQUIRE(t.everybody_has(2, 1));
    a.session->leave();
    t.run(5);
    t.join_again(a, t.config("a"));
    REQUIRE(t.everybody_has(2, 1));
    CHECK(!host.joins.back().returned);
}

/// The program was killed and started again: nobody said goodbye.
TEST(Return_AfterACrashReplacesTheOldOne) {
    QuietLog quiet;
    Table t(12);
    Node& host = t.host();
    const SessionConfig ac = t.config("a", 501);
    Node& a = t.join(ac);
    Node& b = t.join("b");
    REQUIRE(t.everybody_has(3, 1));
    t.run(2);
    t.net.cut(a.address.address, true, true);
    a.session.reset();
    t.net.cut(a.address.address, false, false);
    t.join_again(a, ac);
    REQUIRE(t.until(2, [&] { return host.joins.size() == 3; }));
    CHECK(a.active() && a.session->local_id() == 1);
    CHECK((host.leaves == Leaves{{1, LeaveReason::Lost}}));
    REQUIRE(t.until(1, [&] { return b.joins.size() == 3; }));
    CHECK((b.leaves == Leaves{{1, LeaveReason::Lost}}));
    CHECK_EQ(host.session->peers().size(), 3u);
}

/// A knock that was on its way for long must not throw out the player who sent it.
TEST(Return_OldKnockDoesNotHurt) {
    QuietLog quiet;
    Table t(13);
    Node& host = t.host();
    const SessionConfig ac = t.config("a", 501);
    Node& a = t.join(ac);
    REQUIRE(t.everybody_has(2, 1));
    t.run(3);
    auto old = t.net.open();
    for (u32 token : {u32(12345), u32(999)}) {
        handshake::Knock k;
        k.token = token;
        k.version = {0xC0, 200522, "1.0"};
        k.install_id = 501;
        k.name = "a";
        std::array<u8, 300> memory;
        Writer w = wire::begin(memory, wire::Kind::Message);
        handshake::write(w, k);
        old->send(wire::seal(memory, w), host.address);
        t.run(1);
    }
    CHECK(host.leaves.empty() && a.active() && host.joins.size() == 1);
}

/// A knock of somebody who has given up long ago makes no player, and takes no place for long.
TEST(Join_OldKnocksMakeNoGhosts) {
    QuietLog quiet;
    for (int behaviour = 0; behaviour < 2; behaviour++) {
        Table t(14);
        Node& host = t.host();
        t.net.quality = {.min_latency = 0.01, .max_latency = 0.01, .duplicate = 0.5, .late = 0.5, .late_by = 2};
        Node& a = t.join(t.config("a", behaviour == 0 ? 0 : 501));
        REQUIRE(t.until(5, [&] { return host.joins.size() == 1; }));
        a.session->leave();
        t.run(20);
        CHECK_EQ(host.joins.size(), 1u);
        CHECK_EQ(host.leaves.size(), 1u);
        CHECK_EQ(host.session->peers().size(), 1u);
    }
}

/// Somebody knocks once and is never heard again: he is not mentioned, and his place is soon free.
TEST(Join_IsNotCompleteWithoutAnAnswer) {
    QuietLog quiet;
    Table t(29);
    SessionConfig hc = t.config("host");
    hc.max_players = 2;
    Node& host = t.host(hc);
    auto socket = t.net.open();
    handshake::Knock k;
    k.token = 4711;
    k.version = {0xC0, 200522, "1.0"};
    std::array<u8, 300> memory;
    Writer w = wire::begin(memory, wire::Kind::Message);
    handshake::write(w, k);
    socket->send(wire::seal(memory, w), host.address);
    t.run(0.1);
    Node& early = t.join("early");
    REQUIRE(t.until(1, [&] { return early.ended(); }));
    CHECK(early.session->refusal().reason == RefuseReason::Full);
    t.run(6);
    CHECK(host.joins.empty() && host.leaves.empty() && host.session->peers().size() == 1);
    t.nodes.pop_back();
    t.join("late");
    CHECK(t.everybody_has(2, 1));
}

/// The host stood still while somebody tried again and again. All of it is read at once afterwards.
TEST(Join_HeapOfKnocksAfterAStandstill) {
    QuietLog quiet;
    for (const u64 install : {u64(0), u64(501)}) {
        Table t(15);
        Node& host = t.host();
        t.run(0.1);
        host.still = true;
        Node& a = *t.nodes.emplace_back(std::make_unique<Node>());
        SessionConfig c = t.config("a", install);
        c.join_timeout = 0.5;
        for (int i = 0; i < 4; i++) {
            t.join_again(a, c);
            if (i < 3) {
                t.run(0.7);
                CHECK(a.session->end_reason() == EndReason::NoAnswer);
            }
        }
        t.run(0.1);
        host.still = false;
        REQUIRE(t.until(1, [&] { return host.joins.size() == 1; }));
        t.run(10);
        CHECK(a.active());
        CHECK_EQ(host.joins.size(), 1u);
        CHECK(host.leaves.empty());
        CHECK_EQ(host.session->peers().size(), 2u);
    }
}

/// The host was away so long that the player gave him up and has been knocking since. One leave, one
/// join, never two of him.
TEST(Return_AfterALongStandstillOfTheHost) {
    QuietLog quiet;
    Table t(16);
    Node& host = t.host();
    SessionConfig c = t.config("a", 501);
    c.join_timeout = 5;
    Node& a = t.join(c);
    REQUIRE(t.everybody_has(2, 1));
    t.run(3);
    host.still = true;
    REQUIRE(t.until(70, [&] { return a.ended(); }));
    CHECK((a.ends == Ends{EndReason::Lost}) && may_rejoin(a.session->end_reason()));
    CHECK((a.silences == Silences{{0, true}}));
    for (int i = 0; i < 20; i++) {
        t.join_again(a, c);
        t.run(7);
    }
    t.join_again(a, c);
    t.run(0.5);
    host.still = false;
    REQUIRE(t.until(3, [&] { return host.joins.size() == 2; }));
    CHECK((host.leaves == Leaves{{1, LeaveReason::Lost}}));
    CHECK(host.joins[1].id == 1 && host.joins[1].returned);
    t.run(5);
    CHECK_EQ(host.session->peers().size(), 2u);
    CHECK(a.active() && host.joins.size() == 2 && host.leaves.size() == 1);
}

/// The host gets another address in the middle of the session. Whoever loses him later has to know it.
TEST(Return_HostHasAnotherAddress) {
    QuietLog quiet;
    for (int way = 0; way < 4; way++) {
        Table t(34);
        SessionConfig hc = t.config("host"), ac = t.config("a", 501);
        hc.transport.lost_after = ac.transport.lost_after = 8;
        Node& host = t.host(hc);
        Node& a = t.join(ac);
        CHECK(a.session->host_address() == host.address);  // the one that is asked
        REQUIRE(t.everybody_has(2, 1));
        const Endpoint moved{ipv4(10, 0, 0, 77), host.address.port};
        t.net.move(host.address.address, moved.address);
        t.run(2);
        CHECK(a.active() && a.session->host_address() == moved);
        if (way == 0) t.net.cut(a.address.address, true, true);  // lost
        if (way == 1) host.session->leave();
        if (way == 2) a.session->drop(kHostPeer);
        if (way == 3) a.session->leave();
        REQUIRE(t.until(10, [&] { return a.ended(); }));
        t.run(1);
        CHECK_MSG(a.session->host_address() == moved, "way %d", way);
        if (way != 0) continue;
        t.net.cut(a.address.address, false, false);
        const Endpoint last = a.session->host_address();
        t.join_again(a, ac, &last);
        CHECK(t.until(1, [&] { return a.active(); }));
    }
}

TEST(Return_HostHasStartedAnew) {
    QuietLog quiet;
    Table t(17);
    Node& host = t.host();
    const SessionConfig ac = t.config("a", 501);
    Node& a = t.join(ac);
    REQUIRE(t.everybody_has(2, 1));
    t.net.cut(host.address.address, true, true);  // killed: no goodbye gets out
    host.session.reset();
    t.net.cut(host.address.address, false, false);
    host.session = Session::host(t.net.open_at(host.address), t.fresh(t.config("host")), host);
    REQUIRE(t.until(1, [&] { return a.ended(); }));  // long before the silence would be too long
    CHECK((a.ends == Ends{EndReason::Forgotten}));
    CHECK(may_rejoin(a.session->end_reason()));
    t.join_again(a, ac);
    CHECK(t.everybody_has(2, 1));
}

// ---- kick

TEST(Kick_ForThisSession) {
    QuietLog quiet;
    Table t(18);
    Node& host = t.host();
    const SessionConfig ac = t.config("a", 501);
    Node& a = t.join(ac);
    Node& b = t.join(t.config("b", 502));
    REQUIRE(t.everybody_has(3, 1));
    const PeerId id = a.session->local_id();
    CHECK(!a.session->kick(0));  // not his right
    CHECK(!host.session->kick(0) && !host.session->kick(3) && !host.session->kick(200));
    CHECK(host.session->kick(id));
    CHECK(host.leaves.empty());  // told in the next receive()
    REQUIRE(t.until(1, [&] { return a.ended() && !b.leaves.empty(); }));
    CHECK((a.ends == Ends{EndReason::Kicked}));
    CHECK(!may_rejoin(a.session->end_reason()));
    CHECK((host.leaves == Leaves{{id, LeaveReason::Kicked}}) && (b.leaves == Leaves{{id, LeaveReason::Kicked}}));
    t.join_again(a, ac);
    REQUIRE(t.until(1, [&] { return a.ended(); }));
    CHECK(a.session->refusal().reason == RefuseReason::Kicked);
    CHECK_EQ(explain(a.session->refusal(), ac.me), std::string("The host has removed you from this game."));
}

/// The kicked one learns that he was kicked, even when every goodbye was lost or overtaken.
TEST(Kick_IsNotMistakenForALostConnection) {
    QuietLog quiet;
    for (u64 seed = 1; seed <= 20; seed++) {
        Table t(seed);
        t.net.quality = {.min_latency = 0.01, .max_latency = 0.1, .loss = 0.4};
        Node& host = t.host();
        Node& a = t.join("a");
        REQUIRE(t.everybody_has(2, 10));
        host.session->kick(1);
        REQUIRE(t.until(10, [&] { return a.ended(); }));
        CHECK_MSG(a.session->end_reason() == EndReason::Kicked, "seed %d: end reason %d", int(seed), int(a.session->end_reason()));
    }
}

/// For a peer who sends nonsense: out, but not for good.
TEST(Drop_EndsTheConnectionOnly) {
    QuietLog quiet;
    Table t(30);
    Node& host = t.host();
    const SessionConfig ac = t.config("a", 501);
    Node& a = t.join(ac);
    Node& b = t.join("b");
    REQUIRE(t.everybody_has(3, 1));
    const PeerId id = a.session->local_id();
    CHECK(!host.session->drop(3) && !host.session->drop(0) && !a.session->drop(2));
    CHECK(host.session->drop(id));
    CHECK(host.leaves.empty());  // not from inside the call
    REQUIRE(t.until(1, [&] { return a.ended() && b.leaves.size() == 1; }));
    CHECK((host.leaves == Leaves{{id, LeaveReason::BadData}}) && (b.leaves == host.leaves));
    CHECK(may_rejoin(a.session->end_reason()));
    t.join_again(a, ac);
    REQUIRE(t.everybody_has(3, 1));
    CHECK_EQ(int(a.session->local_id()), int(id));

    CHECK(a.session->drop(0));
    CHECK(a.active());
    REQUIRE(t.until(1, [&] { return host.leaves.size() == 2; }));
    CHECK((a.ends.back() == EndReason::BadData) && may_rejoin(a.session->end_reason()));
    CHECK(b.active() && host.active());
}

/// The layer above may make its things after the receive() that let us in: nothing has come yet.
TEST(Join_NoMessageInTheSameReceive) {
    QuietLog quiet;
    for (u64 seed = 1; seed <= 100; seed++) {
        Table t(seed);
        t.net.quality = {.min_latency = 0.001, .max_latency = 0.2, .loss = 0.2, .duplicate = 0.2, .late = 0.1, .late_by = 0.5};
        Node& host = t.host();
        Node& a = t.join("a");
        const auto send = [&] {
            for (Delivery d : {Delivery::Unreliable, Delivery::ReliableUnordered}) host.session->send_to_all(kOneByte, d);
        };
        bool joined = false;
        for (int i = 0; i < 1000 && !joined; i++) {
            t.net.now += 0.01;
            host.session->receive(t.net.now);
            send();
            host.session->flush(t.net.now);
            a.session->receive(t.net.now);
            joined = a.active();
            CHECK(a.messages.empty());
            a.session->flush(t.net.now);
        }
        CHECK(joined);
    }
}

// ---- silence

TEST(Silence_EverybodyIsTold) {
    QuietLog quiet;
    Table t(19);
    Node& host = t.host();
    Node &a = t.join("a"), &b = t.join("b");
    REQUIRE(t.everybody_has(3, 1));
    a.still = true;  // the headset is taken off
    t.run(3.6);
    CHECK((host.silences == Silences{{1, true}}));
    CHECK((b.silences == Silences{{1, true}}));
    CHECK(host.session->find(1)->silent && b.session->find(1)->silent);
    CHECK_EQ(host.session->send_budget(1), 0u);
    CHECK(host.session->send_budget(2) > 0);
    // Whoever comes now sees it as well.
    Node& c = t.join("c");
    REQUIRE(t.until(1, [&] { return c.active(); }));
    CHECK(c.session->find(1)->silent && !c.session->find(2)->silent);
    host.session->send(1, numbered(5, 100000), Delivery::ReliableOrdered);
    t.run(36);
    a.still = false;
    REQUIRE(t.until(2, [&] { return a.messages.size() == 1; }));
    t.run(0.5);
    CHECK((host.silences == Silences{{1, true}, {1, false}}));
    CHECK((b.silences == Silences{{1, true}, {1, false}}));
    CHECK((c.silences == Silences{{1, false}}));
    CHECK_MSG(a.silences.empty() && a.ends.empty(), "the one who was away blames the others");
    CHECK(host.leaves.empty() && b.leaves.empty());

    host.still = true;
    t.run(10);
    for (Node* n : {&a, &b, &c}) CHECK((n->silences.back() == Silence{0, true}));
    host.still = false;
    t.run(1);
    for (Node* n : {&a, &b, &c}) CHECK((n->silences.back() == Silence{0, false}));
    CHECK(host.leaves.empty());
}

TEST(Silence_TooLongIsTheEnd) {
    QuietLog quiet;
    Table t(20);
    SessionConfig hc = t.config("host");
    hc.transport.silent_after = 1;
    hc.transport.lost_after = 8;
    Node& host = t.host(hc);
    Node &a = t.join("a"), &b = t.join("b");
    REQUIRE(t.everybody_has(3, 1));
    a.still = true;
    REQUIRE(t.until(20, [&] { return !host.leaves.empty() && !b.leaves.empty(); }));
    CHECK((host.leaves == Leaves{{1, LeaveReason::Lost}}) && (b.leaves == Leaves{{1, LeaveReason::Lost}}));
    a.still = false;
    REQUIRE(t.until(1, [&] { return a.ended(); }));
    CHECK((a.ends == Ends{EndReason::Forgotten}));
}

/// Why somebody has gone, the host's log and that of a guest say with what the way to him was like.
TEST(Silence_TheLogSaysHowTheWayWas) {
    static std::vector<std::string> lines;
    lines.clear();
    log::set_sink([](log::Level, const char* line) { lines.push_back(line); });
    const auto times = [](const char* part) { return std::count_if(lines.begin(), lines.end(), [&](const std::string& l) { return l.starts_with(part); }); };
    {
        Table t(20);
        SessionConfig hc = t.config("host");
        hc.transport.silent_after = 1;
        hc.transport.lost_after = 8;
        Node& host = t.host(hc);
        Node &a = t.join("a"), &b = t.join("b");
        REQUIRE(t.everybody_has(3, 1));
        t.run(5);
        a.still = true;
        REQUIRE(t.until(20, [&] { return !host.leaves.empty(); }));
        CHECK_EQ(int(times("net: the way to player 1 until now: ")), 1);
        CHECK_EQ(int(times("net: the way to player ")), 1);
        host.session->kick(2);
        t.run(1);
        CHECK(b.ended());
        CHECK_EQ(int(times("net: the way to player 2 until now: ")), 1);  // of the host
        CHECK_EQ(int(times("net: the way to player 0 until now: ")), 1);  // of the guest
        CHECK(lines.size() > 1 && std::any_of(lines.begin(), lines.end(), [](const std::string& l) { return l.find(" ms, lost ") != l.npos && l.find("; in all ") != l.npos; }));
    }
    log::set_sink(nullptr);
}

TEST(Silence_CanBeAnnounced) {
    QuietLog quiet;
    Table t(21);
    SessionConfig hc = t.config("host");
    hc.transport.lost_after = 8;
    Node& host = t.host(hc);
    Node& a = t.join("a");
    REQUIRE(t.everybody_has(2, 1));
    CHECK(a.session->silence_confirmed());
    a.session->announce_silence(30);
    CHECK(!a.session->silence_confirmed());
    CHECK(t.until(0.2, [&] { return a.session->silence_confirmed(); }));
    a.still = true;
    t.run(28);
    a.still = false;
    t.run(1);
    CHECK(host.leaves.empty() && a.active());
}

TEST(FallingBehind_CostsOnlyTheSlowOne) {
    QuietLog quiet;
    Table t(22);
    SessionConfig hc = t.config("host");
    hc.transport.max_queued = 300000;
    Node& host = t.host(hc);
    Node &a = t.join("a"), &b = t.join("b");
    REQUIRE(t.everybody_has(3, 1));
    a.still = true;
    int missed_a = 0, missed_b = 0, sent = 0;
    for (; sent < 1000 && host.leaves.empty(); sent++) {
        const u8 missed = host.session->send_to_all(numbered(sent, 1000), Delivery::ReliableOrdered);
        missed_a += (missed >> 1) & 1;
        missed_b += (missed >> 2) & 1;
        t.tick();
    }
    CHECK_IN_RANGE(sent, 280, 290);
    CHECK_EQ(missed_a, 1);
    CHECK_EQ(missed_b, 0);
    CHECK((host.leaves == Leaves{{1, LeaveReason::FellBehind}}));
    t.run(1);
    CHECK(numbers_told(b, Delivery::ReliableOrdered) == count_to(sent));
    a.still = false;
    REQUIRE(t.until(1, [&] { return a.ended(); }));
    CHECK(may_rejoin(a.session->end_reason()));
}

// ---- time

TEST(Time_OfTheHost) {
    QuietLog quiet;
    Table t(23);
    t.net.quality = {.min_latency = 0.02, .max_latency = 0.05, .loss = 0.05};
    Node& host = t.host();
    Node& a = t.join("a");
    host.clock_offset = 5000;
    a.clock_offset = 123.5;
    REQUIRE(t.until(5, [&] { return a.active(); }));
    // Good from the first moment, and never backwards or in leaps after it.
    double before = a.session->host_time(t.net.now + 123.5);
    CHECK_IN_RANGE(before - (t.net.now + 5000), -0.06, 0.06);
    double worst = 0;
    for (int i = 0; i < 6000; i++) {
        t.tick();
        const double at = a.session->host_time(t.net.now + 123.5);
        CHECK_IN_RANGE(at - before, 0.0097, 0.0103);
        before = at;
        if (i > 500) worst = std::max(worst, std::fabs(at - (t.net.now + 5000)));
    }
    CHECK_MSG(worst < 0.02, "off by %.1f ms", worst * 1000);
    CHECK_EQ(host.session->host_time(77), 77.0);
}

/// While the headset sleeps its clock stands still too: afterwards the old difference is wrong by the
/// length of the sleep.
TEST(Time_AfterAClockHasStoodStill) {
    QuietLog quiet;
    for (int round = 0; round < 10; round++) {
        const bool client_sleeps = round % 2 == 0;
        Table t(u64(100 + round));
        t.net.quality = {.min_latency = 0.005, .max_latency = 0.035};
        Node& host = t.host();
        Node& a = t.join("a");
        REQUIRE(t.everybody_has(2, 1));
        t.run(5);
        Node& sleeper = client_sleeps ? a : host;
        sleeper.still = true;
        t.run(40);
        sleeper.clock_offset -= 40;
        sleeper.still = false;
        t.run(1);
        const double error = a.session->host_time(t.net.now + a.clock_offset) - (t.net.now + host.clock_offset);
        CHECK_MSG(std::fabs(error) < 0.03, "round %d: the host's time is off by %.3f s", round, error);
    }
}

/// The same with a network that loses much: the first answers to arrive are bad ones, and the good one comes
/// late. It must still be followed.
TEST(Time_AfterAClockHasStoodStillOnABadNetwork) {
    QuietLog quiet;
    std::vector<int> rounds = count_to(60);
    rounds.insert(rounds.end(), {611, 1151, 1967});  // the worst of three thousand
    for (const int round : rounds) {
        const double length = round % 3 == 0 ? 40 : 2;
        Table t(u64(500 + round));
        t.net.quality = {.min_latency = 0.02, .max_latency = 0.04};
        Node& host = t.host();
        Node& a = t.join("a");
        REQUIRE(t.everybody_has(2, 1));
        t.run(5 + round * 0.01);
        Node& sleeper = round % 2 == 0 ? a : host;
        for (int nap = 0; nap < (length > 10 || round % 4 < 2 ? 1 : 3); nap++) {  // some doze off again at once
            if (nap > 0) t.run(0.3);
            sleeper.still = true;
            t.run(length);
            sleeper.clock_offset -= length;
            sleeper.still = false;
            t.net.quality.loss = 0.4;
        }
        t.run(12);
        REQUIRE(a.active());
        const double error = a.session->host_time(t.net.now + a.clock_offset) - (t.net.now + host.clock_offset);
        CHECK_MSG(std::fabs(error) < 0.03, "round %d: the host's time is off by %.3f s", round, error);
    }
}

/// Somebody uploads beside one of the two: that way takes 300 ms longer, and all answers are wrong by half of
/// it. The host's time must go on evenly, whenever that begins or ends, and stay right for a quarter of an hour.
TEST(Time_AnUploadDoesNotMoveIt) {
    QuietLog quiet;
    for (const bool beside_host : {true, false})
        for (const double length : {10.0, 90.0, 900.0, 2500.0, -60.0}) {  // negative: it was there before he joined
            Table t(1);
            const LinkQuality usual{.min_latency = 0.02, .max_latency = 0.023}, slow{.min_latency = 0.32, .max_latency = 0.323};
            t.net.quality = usual;
            Node& host = t.host();
            Node& a = *t.nodes.emplace_back(std::make_unique<Node>());
            a.address = t.net.open()->local();
            const auto upload = [&](bool on) {
                t.net.set_quality(host.address.address, on && beside_host ? slow : usual);
                t.net.set_quality(a.address.address, on && !beside_host ? slow : usual);
            };
            upload(length < 0);
            t.join_again(a, t.config("a"));
            REQUIRE(t.everybody_has(2, 3));
            t.run(3);
            double before = a.session->host_time(t.net.now), worst = 0;
            int uneven = 0;
            const auto watch = [&](double seconds) {
                for (const double end = t.net.now + seconds; t.net.now < end;) {
                    t.tick();
                    const double at = a.session->host_time(t.net.now);
                    uneven += at - before < 0.0097 || at - before > 0.0103;
                    before = at;
                    worst = std::max(worst, std::fabs(at - t.net.now));
                }
            };
            watch(7);
            upload(true);
            watch(std::fabs(length));
            upload(false);
            watch(20);
            CHECK_MSG(uneven == 0, "beside the host %d, %.0f s: the host's time jumped in %d frames", int(beside_host), length, uneven);
            if (length > 0 && length < 1000) CHECK_MSG(worst < 0.02, "beside the host %d, %.0f s: off by %.0f ms", int(beside_host), length, worst * 1000);
            CHECK_MSG(std::fabs(before - t.net.now) < 0.02, "beside the host %d, %.0f s: off by %.0f ms at the end", int(beside_host), length, (before - t.net.now) * 1000);
        }
}

TEST(Time_RoundTripsAreKnownToAll) {
    QuietLog quiet;
    Table t(25);
    Node& host = t.host();
    Node& a = t.join("a");
    Node& b = t.join("b");
    t.net.set_quality(a.address.address, {.min_latency = 0.02, .max_latency = 0.02});
    t.net.set_quality(b.address.address, {.min_latency = 0.06, .max_latency = 0.06});
    REQUIRE(t.everybody_has(3, 2));
    for (int i = 0; i < 500; i++) {
        host.session->send_to_all(kOneByte, Delivery::Unreliable);
        t.tick();
    }
    for (Node* n : {&host, &a, &b}) {
        CHECK_IN_RANGE(n->session->find(1)->round_trip, 0.025, 0.055);
        CHECK_IN_RANGE(n->session->find(2)->round_trip, 0.105, 0.135);
        CHECK_EQ(n->session->find(0)->round_trip, 0.0);
    }
    CHECK_IN_RANGE(a.session->link(0).round_trip, 0.025, 0.055);
    CHECK_EQ(a.session->link(2).datagrams_out, 0);
}

// ---- calls from inside the callbacks

enum class When { Joined, PeerJoined, PeerLeft, PeerSilent, Message, Count };

/// Leaves from inside the callback `when`.
struct Quitter : Node {
    When when = When::Joined;
    bool quit = false;
    int after = 0;
    void maybe(When w) {
        after += quit;
        if (w == when && !quit) {
            quit = true;
            session->leave();
        }
    }
    void on_joined() override { maybe(When::Joined); }
    void on_peer_joined(const Peer& p) override {
        maybe(When::PeerJoined);
        CHECK(!p.name.empty());  // still there after the end
    }
    void on_peer_left(const Peer& p, LeaveReason) override {
        maybe(When::PeerLeft);
        CHECK(!p.name.empty());
    }
    void on_peer_silent(const Peer& p) override {
        maybe(When::PeerSilent);
        CHECK(!p.name.empty());
    }
    void on_message(PeerId, Delivery, Bytes b) override {
        maybe(When::Message);
        number_of(b);
    }
    void on_ended(EndReason) override { after++; }
};

TEST(Callbacks_MayEndEverything) {
    QuietLog quiet;
    for (bool on_host : {true, false})
        for (int w = on_host ? 1 : 0; w < int(When::Count); w++) {
            Table t(26);
            auto quitter = std::make_unique<Quitter>();
            Quitter& q = *quitter;
            q.when = When(w);
            if (on_host) {
                t.nodes.push_back(std::move(quitter));
                auto socket = t.net.open(kDefaultPort);
                q.address = socket->local();
                q.session = Session::host(std::move(socket), t.fresh(t.config("q")), q);
            } else {
                t.host();
            }
            Node& a = t.join("a");
            if (!on_host) {
                t.nodes.push_back(std::move(quitter));
                t.join_again(q, t.config("q"));
            }
            t.run(1);
            Node& other = on_host ? a : *t.nodes[0];
            for (int i = 0; i < 3; i++)
                if (other.active()) other.session->send_to_all(numbered(i, 5000), Delivery::ReliableOrdered);
            t.run(1);
            if (on_host) a.still = true;
            else t.nodes[0]->still = true;
            t.run(5);
            a.still = t.nodes[0]->still = false;
            t.run(1);
            if (on_host ? a.active() : true) a.session->leave();
            t.run(3);
            CHECK_MSG(q.quit, "case %d was never reached", w);
            CHECK_MSG(q.after == 0, "case %d: %d callbacks after leave()", w, q.after);
            CHECK(q.session->finished());
        }
}

TEST(Callbacks_MayKick) {
    QuietLog quiet;
    struct Strict : Node {
        void on_message(PeerId from, Delivery d, Bytes b) override {
            Node::on_message(from, d, b);
            CHECK(session->kick(from) && session->kick(from));
        }
    };
    Table t(27);
    t.nodes.push_back(std::make_unique<Strict>());
    Node& host = *t.nodes[0];
    auto socket = t.net.open(kDefaultPort);
    host.address = socket->local();
    host.session = Session::host(std::move(socket), t.fresh(t.config("host")), host);
    Node &a = t.join("a"), &b = t.join("b");
    REQUIRE(t.everybody_has(3, 1));
    a.session->send(0, kOneByte, Delivery::ReliableOrdered);
    t.run(1);
    CHECK_EQ(host.leaves.size(), 1u);
    CHECK((a.ends == Ends{EndReason::Kicked}));
    CHECK(b.active() && host.session->peers().size() == 2);
}

// ---- another name

TEST(Rename_EverybodyHearsOfIt) {
    QuietLog quiet;
    Table t(35);
    Node& host = t.host();
    Node &a = t.join("a"), &b = t.join("b"), &c = t.join("c");
    REQUIRE(t.everybody_has(4, 2));
    a.session->rename("  Ada\x07  L. ");
    CHECK_EQ(a.names(), std::string("host, Ada L., b, c"));  // for himself at once
    t.run(0.3);
    for (Node* n : {&host, &a, &b, &c}) CHECK_EQ(n->names(), std::string("host, Ada L., b, c"));
    for (Node* n : {&host, &b, &c}) CHECK((n->renamings == Renamings{{1, "a", "Ada L."}}));
    host.session->rename("Hanna");
    CHECK_EQ(host.name_of(0), std::string("Hanna"));
    t.run(0.3);
    for (Node* n : {&host, &a, &b, &c}) CHECK_EQ(n->names(), std::string("Hanna, Ada L., b, c"));
    CHECK((a.renamings == Renamings{{0, "host", "Hanna"}}));  // nobody is told of his own
    CHECK_EQ(host.renamings.size(), 1u);
    // The same name again is no news. One that somebody else has is allowed.
    host.session->rename(" Hanna");
    b.session->rename("Hanna");
    t.run(0.3);
    for (Node* n : {&host, &a, &b, &c}) CHECK_EQ(n->names(), std::string("Hanna, Ada L., Hanna, c"));
    CHECK((c.renamings == Renamings{{1, "a", "Ada L."}, {0, "host", "Hanna"}, {2, "b", "Hanna"}}));
    // Whoever comes later finds the names of now.
    c.session->leave();
    REQUIRE(t.until(1, [&] { return host.session->peers().size() == 3; }));
    Node& d = t.join("d");
    REQUIRE(t.until(1, [&] { return d.active(); }));
    CHECK(d.names() == "Hanna, Ada L., Hanna, d" && d.renamings.empty());
}

/// The last word counts for everybody, however fast one came after the other and whatever the network does with them.
TEST(Rename_ManyTimesOnABadNetwork) {
    QuietLog quiet;
    for (u64 seed = 1; seed <= 30; seed++) {
        Table t(seed);
        t.net.quality = {.min_latency = 0.01, .max_latency = 0.12, .loss = 0.25, .duplicate = 0.1, .late = 0.1, .late_by = 0.5};
        t.host();
        t.join("a"), t.join("b");
        REQUIRE(t.everybody_has(3, 15));
        for (int i = 0; i <= 20; i++) {
            for (auto& n : t.nodes) n->session->rename(std::to_string(n->session->local_id()) + ": " + std::to_string(i));
            if (i % 3 != 0) t.tick();  // two in one frame, too
        }
        t.net.quality.loss = 0.1;
        t.run(4);
        for (auto& n : t.nodes) {
            CHECK_MSG(n->names() == "0: 20, 1: 20, 2: 20", "seed %d: %s", int(seed), n->names().c_str());
            std::map<PeerId, std::string> last;
            for (const Renaming& r : n->renamings) {
                CHECK_MSG(!last.count(r.id) || last[r.id] == r.before, "seed %d: from %s, but he was called %s", int(seed), r.before.c_str(), last[r.id].c_str());
                last[r.id] = r.name;
            }
        }
    }
}

/// The one who comes, the host and somebody who is there already are called something else after every single frame of the way in.
TEST(Rename_AtEveryStepOfAJoin) {
    QuietLog quiet;
    for (const double loss : {0.0, 0.3}) {
        for (int step = 0; step < 60; step++) {
            Table t(u64(step + 1));
            t.net.quality = {.min_latency = 0.02, .max_latency = 0.05, .loss = loss, .duplicate = loss / 3};
            Node& host = t.host();
            Node& a = t.join("a");
            REQUIRE(t.everybody_has(2, 15));
            Node& b = t.join("b");
            for (int i = 0; i < step; i++) t.tick();
            host.session->rename("Hanna", Shapes::Taiwan), a.session->rename("Ayse", Shapes::HongKong), b.session->rename("Bob", Shapes::Japan);
            REQUIRE(t.everybody_has(3, 15));
            t.run(4);
            for (Node* n : {&host, &a, &b}) CHECK_MSG(n->names() == "Hanna, Ayse, Bob" && n->shapes() == "taiwan, hongkong, japan", "loss %.1f, step %d: %s, %s", loss, step, n->names().c_str(), n->shapes().c_str());
        }
    }
}

/// Whose shapes the signs of a name have goes wherever the name goes, and stands beside it: never in it.
TEST(Shapes_GoWithTheName) {
    QuietLog quiet;
    Table t(36);
    const auto called = [&](const char* name, Shapes shapes) {
        SessionConfig c = t.config(name);
        c.me.shapes = shapes;
        return c;
    };
    Node& host = t.host(called("田中直樹", Shapes::Japan));
    CHECK_EQ(host.shapes(), std::string("japan"));
    Node &a = t.join(called("直", Shapes::HongKong)), &b = t.join(called("直", Shapes::Unsaid));
    REQUIRE(t.everybody_has(3, 2));
    Node& c = t.join(called("孫直", Shapes::Korea));  // the others hear it when he comes, he when he is let in
    REQUIRE(t.everybody_has(4, 2));
    for (Node* n : {&host, &a, &b, &c}) CHECK_MSG(n->names() == "田中直樹, 直, 直, 孫直" && n->shapes() == "japan, hongkong, -, korea", "%s, %s", n->names().c_str(), n->shapes().c_str());
    CHECK(c.joins.size() == 3 && c.joins[0].called() == (letters::Name{"田中直樹", Shapes::Japan}) && b.joins.back().shapes == Shapes::Korea);

    // Only that is new, and then only the name: both are news, with what was said before. The same again is none.
    a.session->rename("直", Shapes::Taiwan);
    host.session->rename("Hanna");
    t.run(0.3);
    a.session->rename("直", Shapes::Taiwan);
    t.run(0.3);
    for (Node* n : {&host, &a, &b, &c}) CHECK_EQ(n->shapes(), std::string("-, taiwan, -, korea"));
    CHECK((b.renamings == Renamings{{0, "田中直樹", "Hanna", Shapes::Japan, Shapes::Unsaid}, {1, "直", "直", Shapes::HongKong, Shapes::Taiwan}}) ||
          (b.renamings == Renamings{{1, "直", "直", Shapes::HongKong, Shapes::Taiwan}, {0, "田中直樹", "Hanna", Shapes::Japan, Shapes::Unsaid}}));

    // Who is turned away is somebody with a name as well.
    SessionConfig other = called("直子", Shapes::Japan);
    other.me.compat = 0xC1;
    other.me.version = "1.1";
    t.join(other);
    REQUIRE(t.until(1, [&] { return host.turned_away.size() == 1; }));
    CHECK_EQ(explain(host.turned_away[0], t.config("Hanna").me), letters::alone("直子", Shapes::Japan) + " cannot join: mod 1.1, you have 1.0. Use the same version.");
}

/// Somebody comes back into his place with other shapes than he had, and somebody else comes later; and three of them are called the same.
TEST(Shapes_OfWhoComesBack) {
    QuietLog quiet;
    Table t(3);
    const auto called = [&](const char* name, Shapes shapes, u64 id) {
        SessionConfig c = t.config(name, id);
        c.me.shapes = shapes;
        return c;
    };
    Node& host = t.host(called("割", Shapes::Japan, 1));
    Node &a = t.join(called("割", Shapes::Taiwan, 2)), &b = t.join(called("割", Shapes::Unsaid, 3));
    REQUIRE(t.everybody_has(3, 2));
    a.still = true;
    t.run(1);
    t.join_again(a, called("割直", Shapes::HongKong, 2));
    a.still = false;
    REQUIRE(t.until(5, [&] { return a.active(); }));
    t.run(1);
    Node& c = t.join(called("割", Shapes::China, 4));
    REQUIRE(t.everybody_has(4, 5));
    for (Node* n : {&host, &a, &b, &c}) CHECK_MSG(n->names() == "割, 割直, 割, 割" && n->shapes() == "japan, hongkong, -, china", "%s: %s", n->names().c_str(), n->shapes().c_str());
    a.session->rename("割直", Shapes::Unsaid);
    host.session->rename("割", Shapes::Korea);
    t.run(1);
    for (Node* n : {&host, &a, &b, &c}) CHECK_MSG(n->shapes() == "korea, -, -, china", "%s", n->shapes().c_str());
}

TEST(Rename_WhileHeIsThrownOut) {
    QuietLog quiet;
    for (int frames = 0; frames < 8; frames++) {
        Table t(u64(frames + 1));
        Node& host = t.host();
        Node &a = t.join("a"), &b = t.join("b");
        REQUIRE(t.everybody_has(3, 2));
        t.net.quality = {.min_latency = 0.02, .max_latency = 0.03};
        a.session->rename("Ada");
        for (int i = 0; i < frames; i++) t.tick();
        host.session->kick(1);
        t.run(1);
        CHECK((a.ends == Ends{EndReason::Kicked}));
        for (Node* n : {&host, &b}) CHECK(n->names() == "host, b" && n->renamings.size() <= 1 && n->leaves.size() == 1);
        a.session->rename("Ayla");  // it is over: nobody hears of it
        CHECK(a.session->peers().empty());
        t.run(1);
        CHECK(a.ended() && host.renamings.size() <= 1);
    }
}

// ---- text of other people

TEST(Names_AreCleaned) {
    CHECK_EQ(clean_name("Nora"), std::string("Nora"));
    CHECK_EQ(clean_name("  Zo\xC3\xAB \t\n M\xC3\xBCller\xE3\x80\x80  "), std::string("Zo\xC3\xAB M\xC3\xBCller"));
    CHECK_EQ(clean_name("a\x01\x1F\x7F" "b\xC2\x85" "c"), std::string("abc"));                      // control characters
    CHECK_EQ(clean_name("a\xE2\x80\x8B\xE2\x80\xAE\xEF\xBB\xBF" "b"), std::string("ab"));           // invisible, turns the direction
    CHECK_EQ(clean_name("\xF0\x9F\x98\x80 ok"), std::string("\xF0\x9F\x98\x80 ok"));                // an emoji stays
    CHECK_EQ(clean_name("\xC3("), std::string("\xEF\xBF\xBD("));                                    // not valid UTF-8
    CHECK_EQ(clean_name("\xED\xA0\x80\xC0\xAF\xF4\x90\x80\x80"), std::string("\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD"));
    for (const char* nothing : {"", "   ", "\n\x02", "\xE2\x80\x8B"}) CHECK(clean_name(nothing) == "Player" && clean_name(nothing, "").empty());
    CHECK_EQ(clean_name(std::string(40, 'x')), std::string(32, 'x'));
    std::string wide, cut;
    for (int i = 0; i < 40; i++) wide += "\xF0\x9F\x98\x80";
    for (int i = 0; i < 32; i++) cut += "\xF0\x9F\x98\x80";
    CHECK_EQ(clean_name(wide), cut);
    CHECK(cut.size() <= handshake::kMaxName);
    CHECK_EQ(clean_name(std::string(31, 'x') + " yz"), std::string(31, 'x'));
    // Commands of the game's texts; the last one would be a "<" that nobody has looked at.
    CHECK_EQ(clean_name("C:\\new\\temp \\u003Cb>"), std::string("C:/new/temp /u003Cb>"));
    CHECK_EQ(clean_version("1.0\\n", 24), std::string("1.0/n"));
    CHECK_EQ(clean_version("1.2\n<b>\xC3\xA9", 24), std::string("1.2<b>"));
    CHECK_EQ(clean_version("0123456789", 4), std::string("0123"));
}

/// The joiners that Persian, the scripts of India and pictures of several parts need stay; anywhere else nobody would see them.
TEST(Names_JoinersStayWhereTheyMeanSomething) {
    for (const std::string name : {"علی\u200Cرضا", "क्\u200Dष", "Ada 👩\u200D🚀", "👩🏽\u200D🚀", "Ada ❤\uFE0F", "❤\uFE0F\u200D🔥", "1\uFE0F\u20E3", "ᠰᠠᠷ\u180Eᠠ", "Ada 🏴\U000E0067\U000E0062\U000E0065\U000E006E\U000E0067\U000E007F!", "🏴\u200D☠\uFE0F"}) CHECK_EQ(clean_name(name), name);
    for (const auto& [raw, clean] : {std::pair{"A\u200Cda", "Ada"}, {"A\u200Dda", "Ada"}, {"\u200Cعلی\u200C", "علی"}, {"علی\u200C رضا", "علی رضا"}, {"Ada\uFE0F", "Ada"}, {"علی\u200C\u200Cرضا", "علی\u200Cرضا"}, {"👩\u200D", "👩"}, {"\uFE0F", "Player"}})
        CHECK_EQ(clean_name(raw), std::string(clean));
}

/// What is too long ends behind a whole sign, and a second look changes nothing.
TEST(Names_EndWithAWholeSign) {
    const std::string family = "👨\u200D👩\u200D👧\u200D👦", x30(30, 'x');
    CHECK_EQ(clean_name(x30 + family), x30);
    CHECK_EQ(clean_name(x30 + "e\u0302\u0301"), x30);
    CHECK_EQ(clean_name(x30 + "e\u0302e\u0301"), x30 + "e\u0302");
    CHECK_EQ(clean_name(std::string(31, 'x') + "🇧🇷"), std::string(31, 'x'));
    std::string crowd = "👨", all_that_fit = crowd;
    for (int i = 1; i < 40; i++) crowd += "\u200D👨", all_that_fit += i < 16 ? "\u200D👨" : "";
    CHECK_EQ(clean_name(crowd), all_that_fit);  // one sign that is longer than a name
    Random random(9);
    const char* const parts[] = {"a", " ", "\u200C", "\u200D", "\uFE0F", "ع", "ل", "क", "\u094D", "👨", "🇧", "\u0301", "\u202E", "你", "\\", "🏴", "\U000E0067", "\U000E0062\U000E007F", "ᠷ", "\u180E"};
    for (int round = 0; round < 5000; round++) {
        std::string raw;
        for (int n = random.below(60); n > 0; n--) raw += parts[random.below(int(std::size(parts)))];
        const std::string name = clean_name(raw);
        CHECK_MSG(clean_name(name) == name && name.size() <= handshake::kMaxName, "%s became %s, and that %s", raw.c_str(), name.c_str(), clean_name(name).c_str());
    }
}

/// Marks stand above each other in the game's texts. More of them than a language has are a tower above his head and across the rows of the panel.
TEST(Names_NoTowersOfMarks) {
    for (const char* name : {"ที่น้ำ", "น้ำผึ้ง", "Ne\u0302\u0301m", "ຫຼ້າ", "שְׁלֹמֹה", "مُحَمَّد", "လှိုင့်", "ख़्रिस्ती"}) CHECK_EQ(clean_name(name), std::string(name));
    for (const char* letter : {"น", "Z", "ນ", "क", "ב", "ب"})
        for (const char* mark : {"\u0E49", "\u0301", "\u0EC9", "\u20DD", "\u05B8", "\u064E", "\u0F71"}) {
            std::string tower = letter, four = letter;
            for (int i = 0; i < 31; i++) tower += mark, four += i < 4 ? mark : "";
            CHECK_EQ(clean_name(tower), four);
            CHECK_EQ(clean_name(tower + "a"), four + "a");
        }
    std::string mixed = "น";
    for (int i = 0; i < 10; i++) mixed += "\u0E49\u0301\u200C";
    CHECK_EQ(clean_name(mixed), std::string("น\u0E49\u0301\u0E49\u0301"));
    // Between two Arabic marks a joiner stays, and they still belong to one letter. What comes out once does not change when it is cleaned again, by the next machine.
    std::string arabic = "ب";
    for (int i = 0; i < 10; i++) arabic += "\u064E\u200C";
    const std::string kept = "ب\u064E\u200C\u064E\u200C\u064E\u200C\u064E";
    CHECK_EQ(clean_name(arabic), kept);
    CHECK_EQ(clean_name(arabic + "a"), kept + "a");
    CHECK_EQ(clean_name(kept + "a"), kept + "a");
    CHECK_EQ(clean_name("ب\u200C\u061Ca"), std::string("بa"));
}

TEST(Names_InASentence) {
    CHECK_EQ(short_name("Maximiliana Alexandrovna"), std::string("Maximiliana Alex…"));
    CHECK_EQ(short_name("王小明王小明王小明"), letters::alone("王小明王小明王小…"));
    CHECK_EQ(short_name("محمد"), letters::alone("محمد"));
    CHECK_EQ(short_name(letters::Name{"田中直樹田中直樹田", Shapes::Japan}), letters::alone("田中直樹田中直樹…", Shapes::Japan));
    const Identity mine{.name = "Ada", .version = "1.0", .game_build = 1};
    CHECK_EQ(explain(TurnedAway{"דן 7", "1.1", 1}, mine), letters::alone("דן 7") + " cannot join: mod 1.1, you have 1.0. Use the same version.");
    // What he has to do stands behind the name, so a long one gives way. Wide letters count twice.
    CHECK_EQ(explain(TurnedAway{"Maximiliana Alexandrovna", "1.1", 1}, mine), std::string("Maximiliana… cannot join: mod 1.1, you have 1.0. Use the same version."));
    CHECK_EQ(explain(TurnedAway{"田中直樹田中", "1.0", 2, Shapes::Japan}, mine), letters::alone("田中直樹田…", Shapes::Japan) + " cannot join: version 2 of the game, you have 1.");
}

TEST(Names_TheSameButForCapitals) {
    for (const auto& [a, b] : {std::pair{"nora", "Nora"}, {"IŞIL ÇAĞRI ÖZTÜRK 2", "ışıl çağrı öztürk 2"}, {"ilker", "İlker"}, {"ilker", "Ilker"}, {"Zoé", "ZOÉ"}, {"ДМИТРИЙ ЁЖ", "Дмитрий Ёж"}, {"ΕΛΕΝΗ", "Ελένη"}, {"NGUYỄN", "Nguyễn"}, {"محمد", "محمد"}, {"", ""}})
        CHECK_MSG(same_letters(a, b) && same_letters(b, a), "%s, %s", a, b);
    for (const auto& [a, b] : {std::pair{"Nora", "Noraa"}, {"Nora", "Nova"}, {"Ada", "A da"}, {"Sule", "Şule"}, {"Дима", "Дина"}, {"王小明", "王小月"}, {"محمد", "محمود"}, {"Ada 1", "Ada 2"}, {"a×", "a÷"}, {"@", "`"}, {"", "a"}})
        CHECK_MSG(!same_letters(a, b) && !same_letters(b, a), "%s, %s", a, b);
}

/// A message of the session itself, as one made by hand: the first one has the number 1.
void say(SimSocket& socket, const Endpoint& to, u32 token, u16 number, const std::vector<u8>& message) {
    std::array<u8, 300> memory;
    Writer w = wire::begin(memory, wire::Kind::Connected);
    w.u32(token);
    w.u16(number);
    w.u8(4 | 0x10);  // ordered, and from the session
    w.u16(u16(number - 1));
    w.blob(message, 200);
    socket.send(wire::seal(memory, w), to);
}

TEST(Names_AreCleanedOnBothSides) {
    QuietLog quiet;
    Table t(28);
    Node& host = t.host(t.config("  the\x07 host "));
    Node& b = t.join("b");
    REQUIRE(t.everybody_has(2, 1));
    // A client that does not clean its own name, and speaks for others.
    auto socket = t.net.open();
    handshake::Knock k;
    k.token = 4711;
    k.version = {0xC0, 200522, "1.0\x1B[0m"};
    k.name = "evil\xE2\x80\xAE\x08 name";
    std::array<u8, 300> memory;
    Writer w = wire::begin(memory, wire::Kind::Message);
    handshake::write(w, k);
    socket->send(wire::seal(memory, w), host.address);
    t.run(0.1);
    say(*socket, host.address, 4711, 1, {2});  // ready
    t.run(0.1);
    REQUIRE(host.joins.size() == 2u);
    CHECK_EQ(host.joins[1].name, std::string("evil name"));
    CHECK_EQ(host.joins[1].version, std::string("1.0[0m"));
    CHECK_EQ(host.names(), std::string("the host, b, evil name"));
    say(*socket, host.address, 4711, 2, {8, 1, 7, 'w', 0x08, 'o', 'r', 's', 'e', ' ', 6});  // renamed, with the number of b, and in shapes of no country
    t.run(0.1);
    say(*socket, host.address, 4711, 3, {8, 2, 7, 'h', 'a', 'l', 'f'});  // the rest of it is missing
    t.run(0.1);
    say(*socket, host.address, 4711, 4, {8, 2, 4, 'h', 'a', 'l', 'f'});  // … or only whose shapes it has
    t.run(0.1);
    for (Node* n : {&host, &b}) CHECK(n->names() == "the host, b, worse" && n->shapes() == "-, -, -");

    // And a host who passes on whatever he hears.
    auto other = t.net.open(kDefaultPort);
    const Endpoint there = other->local();
    Node& a = *t.nodes.emplace_back(std::make_unique<Node>());
    t.join_again(a, t.config("a"), &there);
    t.run(0.1);
    size_t length = 0;
    REQUIRE(other->receive(memory, length, a.address) && handshake::read(Bytes(memory).first(length).subspan(wire::kHeader), k));
    std::vector<u8> welcome;
    Writer m(welcome);
    m.u8(1), m.u8(1), m.u8(4), m.f64(k.sent_at), m.f64(0), m.u8(0);  // he is number 1 of 4
    m.u8(1), m.u8(0), m.bools(false, false), m.u64(0), m.str("1.0\n", 24), m.str(" evil\x08  host", 128), m.u8(200);  // and one is there
    say(*other, a.address, k.token, 1, welcome);
    t.run(0.1);
    REQUIRE(a.active());
    CHECK(a.names() == "evil host, a" && a.joins[0].version == "1.0" && a.session->addresses().empty());  // (he says nothing of other addresses)
    say(*other, a.address, k.token, 2, {8, 0, 7, 'w', 0x08, 'o', 'r', 's', 'e', ' ', 255});
    t.run(0.1);
    say(*other, a.address, k.token, 3, {8, 0, 7, 'h', 'a', 'l', 'f'});
    t.run(0.1);
    CHECK(a.names() == "worse, a" && a.shapes() == "-, -");
}

// ---- what he says about himself

using About = std::vector<u8>;

About about_at(const Node& host, PeerId id) {
    const Peer* p = host.session->find(id);
    return p ? p->about : About{0xEE};
}

TEST(About_IsForTheHostAlone) {
    QuietLog quiet;
    Table t(36);
    SessionConfig mine = t.config("host"), his = t.config("a");
    mine.me.about = {1};
    his.me.about = {7, 0, 200};
    Node& host = t.host(mine);
    Node &a = t.join(his), &b = t.join("b");
    REQUIRE(t.everybody_has(3, 2));
    CHECK(host.joins.size() == 2 && host.joins[0].about == (About{7, 0, 200}) && host.joins[1].about.empty());
    const auto nobody_else = [&] {
        for (const Node* n : {&a, &b})
            for (const Peer& p : n->session->peers()) CHECK_MSG(p.about.empty(), "%s knows what %s has said", n->name_of(n->session->local_id()).c_str(), p.name.c_str());
    };
    nobody_else();
    a.session->tell_host(About{8});
    t.run(0.3);
    CHECK(about_at(host, 1) == About{8} && about_at(host, 2).empty());
    b.session->tell_host(About{});
    b.session->tell_host(About{9, 9});
    host.session->tell_host(About{5});  // he has none
    a.session->tell_host(About(33, 1));  // too much is nothing at all
    t.run(0.3);
    CHECK(about_at(host, 1) == About{8} && about_at(host, 2) == (About{9, 9}) && about_at(host, 0).empty());
    nobody_else();
    a.session->tell_host(About{});  // he takes it back
    t.run(0.3);
    CHECK(about_at(host, 1).empty());
    // When he comes again he says it again.
    a.session->leave();
    REQUIRE(t.until(1, [&] { return host.session->peers().size() == 2; }));
    his.me.about = {3};
    t.join_again(a, his);
    REQUIRE(t.until(1, [&] { return host.session->peers().size() == 3; }));
    CHECK(host.joins.back().about == About{3});
    a.session->leave();
    a.session->tell_host(About{4});  // it is over
    t.run(0.3);
}

/// Whatever comes through first makes him a player, and that can be anything: his answer to the welcome has been lost.
TEST(About_IsKnownBeforeHeCounts) {
    QuietLog quiet;
    Table t(37);
    Node& host = t.host();
    auto socket = t.net.open();
    handshake::Knock k;
    k.token = 4712;
    k.version = {0xC0, 200522, "1.0"};
    k.name = "a";
    k.about = {1, 2, 3};
    std::array<u8, 300> memory;
    Writer w = wire::begin(memory, wire::Kind::Message);
    handshake::write(w, k);
    socket->send(wire::seal(memory, w), host.address);
    t.run(0.1);
    CHECK(host.joins.empty());
    say(*socket, host.address, 4712, 1, {6, 0, 0, 0, 0, 0, 0, 0, 0});  // what time is it?
    t.run(0.1);
    REQUIRE(host.joins.size() == 1);
    CHECK(host.joins[0].about == (About{1, 2, 3}));
    About longer(34, 1);
    longer[0] = 9;
    say(*socket, host.address, 4712, 2, longer);  // of a later version
    t.run(0.1);
    CHECK(about_at(host, 1) == (About{1, 2, 3}));
    say(*socket, host.address, 4712, 3, {9, 4});
    t.run(0.1);
    CHECK(about_at(host, 1) == About{4});
}

/// It changes after every single frame of the way in, and the last word counts.
TEST(About_AtEveryStepOfAJoin) {
    QuietLog quiet;
    for (const double loss : {0.0, 0.3}) {
        for (int step = 0; step < 60; step++) {
            Table t(u64(step + 1));
            t.net.quality = {.min_latency = 0.02, .max_latency = 0.05, .loss = loss, .duplicate = loss / 3};
            Node& host = t.host();
            SessionConfig his = t.config("a");
            his.me.about = {1};
            Node& a = t.join(his);
            for (int i = 0; i < step; i++) t.tick();
            a.session->tell_host(About{2});
            REQUIRE(t.everybody_has(2, 15));
            CHECK_MSG(host.joins[0].about == About{1} || host.joins[0].about == About{2}, "loss %.1f, step %d: he has come without a word", loss, step);
            t.run(4);
            CHECK_MSG(about_at(host, 1) == About{2}, "loss %.1f, step %d", loss, step);
        }
    }
}

/// A knock of a later version, or a damaged one: he has to hear why he cannot come in, whatever stands there.
TEST(About_NothingInItKeepsAKnockAway) {
    handshake::Knock k;
    k.token = 5;
    k.version = {1, 2, "1.0"};
    k.name = "name";
    k.about = {1, 2, 3};
    k.shapes = Shapes::Korea;
    std::vector<u8> bytes;
    Writer w(bytes);
    handshake::write(w, k);
    const size_t before = bytes.size() - 5;
    for (size_t n = before; n <= bytes.size(); n++) {
        handshake::Knock heard;
        heard.about = {9};
        heard.shapes = Shapes::Japan;
        CHECK_MSG(handshake::read(Bytes(bytes).first(n), heard) && heard.name == "name", "%d bytes are missing", int(bytes.size() - n));
        CHECK(heard.about == (n + 1 >= bytes.size() ? k.about : About{}) && heard.shapes == (n == bytes.size() ? k.shapes : Shapes::Unsaid));
    }
    bytes.resize(before);
    bytes.push_back(33);
    bytes.insert(bytes.end(), 33, u8(1));
    handshake::Knock heard;
    CHECK(handshake::read(Bytes(bytes), heard) && heard.token == 5 && heard.name == "name" && heard.about.empty());
    // As the version before reads it: the old fields stand where they stood.
    Reader old(bytes);
    CHECK(old.u8() == 3 && old.u32() == 5);
    handshake::Version version;
    version.read(old);
    CHECK(old.u64() == 0 && old.u64() == 0 && old.f64() == 0 && old.str(128) == "name");
}

/// What a version from before these fields says is understood, and it understands what we say.
TEST(Handshake_WithoutTheNewestFields) {
    using handshake::RunThere;
    std::vector<u8> question, answer;
    Writer q(question), a(answer);
    handshake::Question ask;
    ask.mark = 7;
    ask.run = 0x1122334455667788;
    handshake::write(q, ask);
    handshake::Answer say;
    say.mark = 7;
    say.version = {1, 2, "1.0"};
    say.players = 2;
    say.host = 99;
    say.name = "name";
    say.run = RunThere::Here;
    say.shapes = Shapes::HongKong;
    handshake::write(a, say);

    for (size_t missing = 0; missing <= 8; missing++) {
        handshake::Question heard;
        CHECK(handshake::read(Bytes(question).first(question.size() - missing), heard) && heard.mark == 7);
        CHECK_EQ(heard.run, missing == 0 ? ask.run : 0);
    }
    handshake::Answer heard;
    CHECK(handshake::read(Bytes(answer), heard) && heard.run == RunThere::Here && heard.name == "name" && heard.shapes == Shapes::HongKong);
    CHECK(handshake::read(Bytes(answer).first(answer.size() - 1), heard) && heard.run == RunThere::Here && heard.name == "name" && heard.shapes == Shapes::Unsaid);
    CHECK(handshake::read(Bytes(answer).first(answer.size() - 2), heard) && heard.run == RunThere::NotAsked && heard.name == "name" && heard.host == 99);
    answer.end()[-2] = 3, answer.back() = 6;  // words of a later version
    CHECK(handshake::read(Bytes(answer), heard) && heard.run == RunThere::NotAsked && heard.shapes == Shapes::Unsaid);

    // As the version before reads them: the old fields stand where they stood.
    Reader old_question(question), old_answer(answer);
    CHECK(old_question.u8() == 1 && old_question.u32() == 7);
    CHECK(old_answer.u8() == 2 && old_answer.u32() == 7);
    handshake::Version version;
    version.read(old_answer);
    CHECK(version.text == "1.0" && old_answer.u8() == 2 && old_answer.u8() == 0 && old_answer.u8() == 0 && old_answer.u64() == 99 && old_answer.str(128) == "name");
}

TEST(Handshake_SurvivesCutAndLongerMessages) {
    handshake::Knock k;
    k.token = 5;
    k.version = {1, 2, "1.0"};
    k.install_id = 3;
    k.name = "name";
    std::vector<u8> bytes;
    Writer w(bytes);
    handshake::write(w, k);
    for (size_t n = 0; n + 2 < bytes.size(); n++) {  // the last two are fields that can be missing
        handshake::Knock cut;
        CHECK(!handshake::read(Bytes(bytes).first(n), cut));
    }
    w.u64(77);  // a field that a later version may add
    handshake::Knock longer;
    CHECK(handshake::read(Bytes(bytes), longer) && longer.name == "name" && longer.token == 5 && longer.version.text == "1.0");
    handshake::Refusal other;
    CHECK(!handshake::read(Bytes(bytes), other));
}

}  // namespace
