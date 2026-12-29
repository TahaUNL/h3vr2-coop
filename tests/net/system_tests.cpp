// On real sockets of this machine, with the real clock. Only on the loopback address: a socket that
// listens to the network makes Windows ask the user about its firewall.
#include <chrono>
#include <thread>

#include "net/discovery.hpp"
#include "session_helpers.hpp"

using namespace coop;
using namespace coop::net;

namespace {

template <class Frame, class Done>
bool until(double seconds, Frame&& frame, Done&& done) {
    const auto start = std::chrono::steady_clock::now();
    while (true) {
        const double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        if (now > seconds) return false;
        frame(now);
        if (done()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

SessionConfig config(const char* name) {
    SessionConfig c;
    c.me.name = name;
    return c;
}

TEST(System_SessionOverLoopback) {
    QuietLog quiet;
    Node host, client;
    host.session = Session::host(UdpSocket::open(0, kLoopback), config("host"), host);
    REQUIRE(host.session);
    client.session = Session::join(UdpSocket::open(0, kLoopback), host.session->local(), config("client"), client);
    REQUIRE(client.session);
    const auto frame = [&](double now) {
        host.frame(now);
        client.frame(now);
    };
    REQUIRE(until(5, frame, [&] { return host.joins.size() == 1; }));
    client.session->send(0, numbered(7, 500000), Delivery::ReliableOrdered);
    for (int i = 0; i < 20; i++) host.session->send(1, numbered(i, 100), Delivery::ReliableUnordered);
    REQUIRE(until(5, frame, [&] { return host.messages.size() == 1 && client.messages.size() == 20; }));
    CHECK(number_of(host.messages[0].data) == 7 && host.messages[0].data.size() == 500000);
    CHECK(sorted(numbers_told(client, Delivery::ReliableUnordered)) == count_to(20));
    client.session->leave();
    REQUIRE(until(5, frame, [&] { return client.session->finished() && host.leaves.size() == 1; }));
    CHECK(host.leaves[0].reason == LeaveReason::Left);
}

TEST(System_SearchOverLoopback) {
    QuietLog quiet;
    Node host;
    host.session = Session::host(UdpSocket::open(0, kLoopback), config("the host"), host);
    REQUIRE(host.session);
    SearchConfig c;
    c.also = {host.session->local()};
    auto search = LanSearch::start(UdpSocket::open(0, kLoopback), c);
    REQUIRE(search);
    REQUIRE(until(3, [&](double now) { host.frame(now), search->update(now); }, [&] { return !search->hosts().empty(); }));
    CHECK(search->hosts()[0].name == "the host" && search->hosts()[0].address == host.session->local());
}

TEST(System_SocketBasics) {
    int error = 0;
    auto a = UdpSocket::open(0, kLoopback, &error), b = UdpSocket::open(0, kLoopback);
    REQUIRE(a && b);
    CHECK_EQ(error, 0);
    const Endpoint at_a = a->local(), at_b = b->local();
    CHECK(at_a.port != 0 && at_a.address == kLoopback);
    CHECK(!UdpSocket::open(at_a.port, kLoopback, &error));  // taken
    CHECK(error != 0);

    std::array<u8, 2000> memory;
    size_t length = 0;
    Endpoint from;
    CHECK(!b->receive(memory, length, from));  // does not wait
    const auto passes = [&] {
        const std::vector<u8> datagram = numbered(3, 1200);
        CHECK(a->send(datagram, at_b) == SendStatus::Sent);
        const bool got = until(1, [](double) {}, [&] { return b->receive(memory, length, from); });
        CHECK(got && length == 1200 && from == a->local());
    };
    passes();
    // The other side is gone: neither sending nor receiving is disturbed by the system's complaints.
    b.reset();
    for (int i = 0; i < 5; i++) CHECK(a->send(numbered(1, 100), at_b) == SendStatus::Sent);
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(!a->receive(memory, length, from));
    b = UdpSocket::open(at_b.port, kLoopback);
    REQUIRE(b);
    passes();

    CHECK(a->reopen() && a->local() == at_a);
    CHECK(b->reopen() && b->local() == at_b);
    passes();
}

TEST(System_LocalNetworks) {
    for (const LocalNetwork& n : local_networks()) {
        CHECK(n.address != 0 && n.address != kLoopback);
        CHECK_IN_RANGE(n.prefix, 1, 32);
        CHECK(!n.name.empty());
    }
}

TEST(Endpoint_Text) {
    CHECK((parse_endpoint("192.168.1.20") == Endpoint{ipv4(192, 168, 1, 20), kDefaultPort}));
    CHECK((parse_endpoint("  10.0.0.1:5000\n") == Endpoint{ipv4(10, 0, 0, 1), 5000}));
    CHECK((parse_endpoint("010.000.000.001", 7) == Endpoint{ipv4(10, 0, 0, 1), 7}));
    for (const char* bad : {"", " ", "1.2.3", "1.2.3.", "1.2.3.4.5", "256.1.1.1", "1.2.3.4:", "1.2.3.4:70000", "1.2.3.4 5", "a.b.c.d", "-1.2.3.4", "1..2.3",
                            "99999999999.1.1.1"})
        CHECK_MSG(!parse_endpoint(bad), "'%s'", bad);
    CHECK_EQ(to_text({ipv4(10, 0, 255, 1), 47777}), std::string("10.0.255.1:47777"));
    CHECK(is_single_machine({ipv4(100, 64, 0, 1), 1}));
    CHECK(!is_single_machine({ipv4(224, 0, 0, 1), 1}) && !is_single_machine({kBroadcast, 1}) && !is_single_machine({0, 1}) && !is_single_machine({1, 0}));
}

}  // namespace
