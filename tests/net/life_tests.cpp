// Signs of life: silence, giving up, standing still, other addresses, dead sockets, goodbyes.
#include "helpers.hpp"

using namespace coop;
using namespace coop::net;

namespace {

TransportConfig quick() {
    TransportConfig c;
    c.silent_after = 1;
    c.lost_after = 5;
    return c;
}

TEST(Silence_IsReportedAndThenTheConnectionIsLost) {
    QuietLog quiet;
    SimNetwork net(1);
    Pair p(net);
    p.greet();
    p.run(100);  // nothing to say for a long time: keep-alives are enough
    CHECK(p.la.silences.empty() && p.lb.silences.empty());

    net.cut(p.at_b.address, true, true);
    const double cut = net.now;
    REQUIRE(p.until(10, [&] { return !p.la.silences.empty(); }));
    CHECK_IN_RANGE(net.now - cut, 2.4, 3.1);  // from the last sign of life, at most a keep-alive before
    CHECK(p.la.silences[0] && p.ab->silent());
    CHECK(p.la.endings.empty());
    REQUIRE(p.until(100, [&] { return !p.la.endings.empty() && !p.lb.endings.empty(); }));
    CHECK_IN_RANGE(net.now - cut, 59.4, 60.1);
    CHECK(p.la.endings[0].cause == CloseCause::Lost && p.lb.endings[0].cause == CloseCause::Lost);
    CHECK(p.a->connections().empty());
}

TEST(Silence_EndsWithTheFirstDatagram) {
    SimNetwork net(2);
    Pair p(net);
    p.greet();
    for (int round = 0; round < 3; round++) {
        net.cut(p.at_b.address, true, true);
        p.a->send(*p.ab, numbered(round, 5000), Delivery::ReliableOrdered);
        p.run(10);
        CHECK_EQ(p.lb.messages.size(), size_t(round));
        net.cut(p.at_b.address, false, false);
        const double back = net.now;
        REQUIRE(p.until(5, [&] { return p.lb.messages.size() == size_t(round + 1); }));
        CHECK_MSG(net.now - back < 1.2, "%.2f s until the lost data was there", net.now - back);
        CHECK_EQ(p.la.silences.size(), size_t(2 * round + 2));
        CHECK(!p.ab->silent());
        p.run(2);
    }
    CHECK((p.la.silences == std::vector<bool>{true, false, true, false, true, false}));
}

TEST(Silence_AnnouncedOneIsWaitedFor) {
    QuietLog quiet;
    const struct {
        double announced, silent;
        bool survives;
    } cases[] = {{0, 4, true}, {0, 7, false}, {20, 19, true}, {20, 23, false}};
    for (const auto& c : cases) {
        SimNetwork net(3);
        Pair p(net, quick(), quick());
        p.greet();
        if (c.announced > 0) p.b->announce_silence(c.announced);
        CHECK_EQ(p.ba->notice_arrived(), c.announced == 0);
        const double end = net.now + c.silent;  // b stands still from now on
        while (net.now < end) {
            net.now += 0.01;
            p.a->receive(net.now);
            p.a->flush(net.now);
        }
        CHECK_EQ(p.la.silences.size(), 1u);
        CHECK_MSG(p.la.endings.empty() == c.survives, "announced %.0f s, silent for %.0f s", c.announced, c.silent);
        p.run(1);
        CHECK_MSG(p.lb.endings.empty() == c.survives, "the one who stood still thinks otherwise");
        if (c.survives) {
            CHECK(p.ba->notice_arrived());
            CHECK(!p.ab->silent());
        } else if (!p.lb.endings.empty()) {
            CHECK(p.lb.endings[0].cause == CloseCause::Forgotten);
        }
    }
}

/// Whoever has no network himself cannot know who else is gone. He waits longer then, but not for ever; and when it is back everybody has the time that he has
/// always.
TEST(Silence_WithoutANetworkOfHisOwn) {
    QuietLog quiet;
    TransportConfig waits = quick();
    waits.lost_after = 1000;
    TransportConfig shorter = quick();
    shorter.own_outage = 60;
    for (const double away : {4.0, 20.0, 50.0}) {
        SimNetwork net(4);
        Pair p(net, shorter, waits);
        p.greet();
        net.set_offline(p.at_a.address, true);
        p.run(away);
        CHECK(p.la.silences == std::vector<bool>{true});
        net.set_offline(p.at_a.address, false);
        p.run(1);
        CHECK_MSG(p.la.endings.empty() && !p.ab->silent() && p.lb.endings.empty(), "after %.0f s", away);
        // That outage is over: the next silence is his.
        net.cut(p.at_b.address, true, true);
        const double cut = net.now;
        REQUIRE(p.until(10, [&] { return !p.la.endings.empty(); }));
        CHECK_IN_RANGE(net.now - cut, 4.4, 5.1);
    }
    SimNetwork net(4);
    Pair p(net, shorter, waits);
    p.greet();
    net.set_offline(p.at_a.address, true);
    const double off = net.now;
    REQUIRE(p.until(100, [&] { return !p.la.endings.empty(); }));
    CHECK_IN_RANGE(net.now - off, 59, 60.1);
}

/// At an address that the other side had once there can be a stranger who does not know us. After a long silence it can be he himself who has begun anew.
TEST(Silence_AStrangerDoesNotEndIt) {
    QuietLog quiet;
    TransportConfig config;
    config.lost_after = 300;
    SimNetwork net(4);
    Pair p(net, config, config);
    p.greet();
    Recorder other;
    Transport stranger(net.open(), config, other);
    p.a->look_also_at({stranger.local()});
    net.cut(p.at_b.address, true, true);
    const double cut = net.now;
    const auto both = [&] { stranger.receive(net.now), stranger.flush(net.now); return !p.la.endings.empty(); };
    CHECK(!p.until(55, both));
    CHECK(p.ab->silent());
    REQUIRE(p.until(10, both));
    CHECK(p.la.endings[0].cause == CloseCause::Forgotten);
    CHECK_IN_RANGE(net.now - cut, 59, 62);
}

TEST(Silence_AnnouncementGetsThroughLossAndCanBeTakenBack) {
    QuietLog quiet;
    SimNetwork net(4);
    net.quality = {.min_latency = 0.01, .max_latency = 0.1, .loss = 0.5};
    Pair p(net, quick(), quick());
    p.greet();
    p.b->announce_silence(100);
    REQUIRE(p.until(3, [&] { return p.ba->notice_arrived(); }));
    p.b->announce_silence(0);
    REQUIRE(p.until(3, [&] { return p.ba->notice_arrived(); }));
    net.cut(p.at_b.address, true, true);
    CHECK(p.until(6, [&] { return !p.la.endings.empty(); }));
}

/// The headset was taken off: the whole program stops for a while, then everything goes on.
void stands_still(bool clock_goes_on, bool system_buffer_overflows) {
    SimNetwork net(5);
    net.quality = {.min_latency = 0.01, .max_latency = 0.03, .loss = 0.02};
    Pair p(net);
    p.greet();
    p.run(1);
    double clock_of_b = 0;
    const auto tick = [&](bool b_runs) {
        net.now += 0.01;
        p.a->receive(net.now);
        if (system_buffer_overflows)
            for (int i = 0; i < 3; i++) p.a->send(*p.ab, std::vector<u8>(1000), Delivery::Unreliable);
        p.a->flush(net.now);
        if (b_runs) {
            p.b->receive(net.now - clock_of_b);
            p.b->flush(net.now - clock_of_b);
        } else if (!clock_goes_on) {
            clock_of_b += 0.01;
        }
    };
    p.b->send(*p.ba, numbered(0, 50000), Delivery::ReliableOrdered);
    tick(true);
    int sent = 0;
    for (int i = 0; i < 4000; i++) {  // 40 s
        if (i % 100 == 0) p.a->send(*p.ab, numbered(sent++, 20000), Delivery::ReliableOrdered);
        tick(false);
    }
    CHECK_EQ(p.la.silences.size(), 1u);
    const double back = net.now;
    while (net.now < back + 10 && (numbers_of(p.lb.messages, Delivery::ReliableOrdered).size() < 40u || p.la.messages.empty())) tick(true);
    CHECK_MSG(net.now - back < 2.5, "%.2f s until everything was there again", net.now - back);
    CHECK(numbers_of(p.lb.messages, Delivery::ReliableOrdered) == count_to(40));
    CHECK((numbers_of(p.la.messages, Delivery::ReliableOrdered) == std::vector<int>{0}));
    CHECK(p.la.endings.empty() && p.lb.endings.empty());
    CHECK((p.la.silences == std::vector<bool>{true, false}));
    CHECK_MSG(p.lb.silences.empty(), "the one who stood still blames the other");
    for (int i = 0; i < 300; i++) tick(true);
    CHECK_IN_RANGE(p.ab->stats().round_trip, 0.01, 0.1);  // the pause is not a slow path
    CHECK_IN_RANGE(p.ba->stats().round_trip, 0.01, 0.1);
    if (system_buffer_overflows) CHECK(net.counters().unread > 0);
}
TEST_CASE(stands_still, "Standstill_EverythingGoesOn(clock goes on)", true, false);
TEST_CASE(stands_still, "Standstill_EverythingGoesOn(clock stops too)", false, false);
TEST_CASE(stands_still, "Standstill_EverythingGoesOn(too much for the system's buffer)", true, true);

TEST(Standstill_OfBothAtOnce) {
    SimNetwork net(6);
    Pair p(net);
    p.greet();
    p.a->send(*p.ab, numbered(0, 100000), Delivery::ReliableOrdered);
    p.tick();
    net.now += 300;
    CHECK(p.until(3, [&] { return p.lb.messages.size() == 1; }));
    p.run(5);
    CHECK(p.la.endings.empty() && p.lb.endings.empty());
}

/// Longer than the others wait: they have given up in the meantime. Whoever does not speak up soon after
/// is let go at once and not a minute later.
TEST(Standstill_TooLongForTheOthers) {
    QuietLog quiet;
    SimNetwork net(7);
    Pair p(net);
    p.greet();
    for (int i = 0; i < 100; i++) {  // the last words of b wait in the system
        net.now += 0.01;
        p.b->receive(net.now);
        p.b->flush(net.now);
    }
    p.b.reset();
    net.now += 100;
    const double back = net.now;
    REQUIRE(p.until(20, [&] { return !p.la.endings.empty(); }));
    CHECK_MSG(net.now - back < 6, "%.1f s", net.now - back);
}

TEST(Address_ChangesAndTheConnectionStays) {
    SimNetwork net(8);
    net.quality = {.min_latency = 0.01, .max_latency = 0.04};
    Pair p(net);
    p.greet();
    for (int i = 0; i < 4; i++) {
        const Endpoint& at = i % 2 == 0 ? p.at_a : p.at_b;
        const u32 fresh = ipv4(10, 0, 1, u32(i + 1));
        p.a->send(*p.ab, numbered(i, 30000), Delivery::ReliableOrdered);
        p.b->send(*p.ba, numbered(i, 30000), Delivery::ReliableOrdered);
        p.tick();
        net.move(at.address, fresh);
        (i % 2 == 0 ? p.at_a : p.at_b).address = fresh;
        REQUIRE_MSG(p.until(4, [&] { return p.lb.messages.size() == size_t(i + 1) && p.la.messages.size() == size_t(i + 1); }), "move %d", i);
        p.run(1);
    }
    CHECK(p.ab->remote() == p.at_b && p.ba->remote() == p.at_a);
    CHECK(p.la.endings.empty() && p.lb.endings.empty());
}

TEST(Address_OldDatagramsDoNotLeadBack) {
    SimNetwork net(9);
    net.quality = {.min_latency = 0.01, .max_latency = 0.01, .late = 0.3, .late_by = 0.5};
    Pair p(net);
    p.greet();
    const u32 fresh = ipv4(10, 0, 1, 1);
    p.b->send(*p.ba, numbered(1, 10), Delivery::ReliableOrdered);
    for (int i = 0; i < 20; i++) {
        p.b->send(*p.ba, numbered(1, 10), Delivery::Unreliable);
        p.tick();
    }
    net.move(p.at_b.address, fresh);
    for (int i = 0; i < 100; i++) {  // those that are still on their way come from the old address
        p.b->send(*p.ba, numbered(1, 10), Delivery::Unreliable);
        p.tick();
        if (i > 10) CHECK_EQ(p.ab->remote().address, fresh);
    }
}

TEST(Socket_NetworkIsGoneAndComesBack) {
    QuietLog quiet;
    for (bool kills_sockets : {false, true}) {
        SimNetwork net(10);
        Pair p(net);
        p.greet();
        p.b->send(*p.ba, numbered(0, 200000), Delivery::ReliableOrdered);
        p.tick();
        net.set_offline(p.at_b.address, true, kills_sockets);
        p.run(20);
        CHECK(p.la.messages.empty());
        net.set_offline(p.at_b.address, false);
        const double back = net.now;
        REQUIRE_MSG(p.until(10, [&] { return p.la.messages.size() == 1; }), "sockets die: %d", int(kills_sockets));
        CHECK_MSG(net.now - back < 2, "%.2f s after the network was back", net.now - back);
        p.b->send(*p.ba, numbered(1, 10), Delivery::ReliableOrdered);
        p.a->send(*p.ab, numbered(1, 10), Delivery::ReliableOrdered);
        p.run(1);
        CHECK_EQ(p.la.messages.size(), 2u);
        CHECK_EQ(p.lb.messages.size(), 1u);
        CHECK(p.la.endings.empty() && p.lb.endings.empty());
    }
}

/// The worst kind: sending seems to work, but the socket is dead.
class DeafSocket final : public DatagramSocket {
public:
    DeafSocket(std::unique_ptr<SimSocket> inner, bool& deaf) : inner_(std::move(inner)), deaf_(deaf) { inner_->new_port_on_reopen = true; }
    Endpoint local() const override { return inner_->local(); }
    bool receive(std::span<u8> into, size_t& length, Endpoint& from) override { return !deaf_ && inner_->receive(into, length, from); }
    SendStatus send(Bytes d, const Endpoint& to) override { return deaf_ ? SendStatus::Sent : inner_->send(d, to); }
    bool reopen() override { return deaf_ = false, inner_->reopen(); }

private:
    std::unique_ptr<SimSocket> inner_;
    bool& deaf_;
};

TEST(Socket_DiesWithoutSayingSo) {
    SimNetwork net(11);
    Recorder la, lb;
    bool deaf = false;
    auto sa = net.open(), sb = net.open();
    const Endpoint at_a = sa->local(), at_b = sb->local();
    Transport a(std::make_unique<DeafSocket>(std::move(sa), deaf), {}, la), b(std::move(sb), {}, lb);
    Connection *ab = a.open(at_b, 1, true), *ba = b.open(at_a, 1, true);
    const auto run = [&](double seconds) {
        for (int i = 0; i < int(seconds * 100); i++) {
            net.now += 0.01;
            for (Transport* t : {&a, &b}) t->receive(net.now), t->flush(net.now);
        }
    };
    a.announce_silence(0);
    b.announce_silence(0);
    run(1);
    deaf = true;
    a.send(*ab, numbered(1, 10), Delivery::ReliableOrdered);
    run(8);
    CHECK(!deaf);  // it was opened again
    CHECK_EQ(lb.messages.size(), 1u);
    CHECK(ba->remote() == a.local() && !(a.local() == at_a));  // and has another port now
    CHECK(la.endings.empty() && lb.endings.empty());
}

/// A host who waits for his friends sends nothing that could tell him that his socket is dead.
TEST(Socket_DiesWhileNobodyIsConnected) {
    SimNetwork net(19);
    Recorder la;
    auto socket = net.open(kDefaultPort);
    const Endpoint at = socket->local();
    Transport host(std::move(socket), {}, la);
    auto friends = net.open();
    const auto run = [&](double seconds) {
        for (int i = 0; i < int(seconds * 100); i++) {
            net.now += 0.01;
            host.receive(net.now);
            host.flush(net.now);
        }
    };
    const auto is_heard = [&] {
        const size_t before = la.outside.size();
        std::array<u8, 20> memory;
        Writer w = wire::begin(memory, wire::Kind::Message);
        w.u8(1);
        friends->send(wire::seal(memory, w), at);
        run(0.1);
        return la.outside.size() == before + 1;
    };
    run(100);
    CHECK(is_heard());
    for (int i = 0; i < 3; i++) {
        net.set_offline(at.address, true, true);
        net.set_offline(at.address, false);
        CHECK(!is_heard());
        run(31);
        CHECK(is_heard());
        CHECK(!host.offline());
        run(60);
    }
}

TEST(Goodbye_ComesAfterTheLastWords) {
    SimNetwork net(12);
    net.quality = {.min_latency = 0.01, .max_latency = 0.15, .loss = 0.2};
    Pair p(net);
    p.greet();
    for (int i = 0; i < 20; i++) p.a->send(*p.ab, numbered(i, 3000), Delivery::ReliableOrdered);
    p.a->close(*p.ab, 7);
    CHECK(p.ab->state() == Connection::State::Closing);
    CHECK(p.a->send(*p.ab, numbered(1, 4), Delivery::ReliableOrdered) == SendResult::NotConnected);
    CHECK(p.a->send(*p.ab, numbered(1, 4), Delivery::Unreliable) == SendResult::NotConnected);
    REQUIRE(p.until(4, [&] { return !p.lb.endings.empty(); }));
    CHECK(numbers_of(p.lb.messages, Delivery::ReliableOrdered) == count_to(20));
    CHECK(p.lb.endings[0].cause == CloseCause::Remote && p.lb.endings[0].code == 7);
    CHECK(p.until(2, [&] { return p.a->connections().empty(); }));
    CHECK(p.la.endings.empty());  // its own wish
}

TEST(Goodbye_DoesNotWaitForever) {
    QuietLog quiet;
    SimNetwork net(13);
    Pair p(net);
    p.greet();
    net.cut(p.at_b.address, true, true);
    p.a->send(*p.ab, numbered(1, 5000), Delivery::ReliableOrdered);
    p.a->close(*p.ab, 7);
    p.run(3.7);
    CHECK(p.a->connections().empty());
    // b hears nothing of it, but learns why as soon as the network is back.
    net.cut(p.at_b.address, false, false);
    p.run(1);
    REQUIRE(p.lb.endings.size() == 1u);
    CHECK(p.lb.endings[0].cause == CloseCause::Remote && p.lb.endings[0].code == 7);
}

TEST(Goodbye_WhenTheProgramEnds) {
    SimNetwork net(14);
    Pair p(net);
    p.greet();
    p.a.reset();
    p.run(0.2);
    CHECK_EQ(p.lb.endings.size(), 1u);
}

TEST(Unknown_ConnectionIsAnsweredAtOnce) {
    SimNetwork net(15);
    Pair p(net);
    p.greet();
    auto socket = net.open_at({ipv4(10, 0, 0, 99), 1000});
    Recorder fresh;
    Transport restarted(std::move(socket), {}, fresh);
    Recorder la;
    Transport a(net.open(), {}, la);
    Connection* c = a.open(restarted.local(), 555, true);  // from the time before the restart
    a.send(*c, numbered(1, 10), Delivery::ReliableOrdered);
    for (int i = 0; i < 20; i++) {
        net.now += 0.01;
        for (Transport* t : {&a, &restarted}) t->receive(net.now), t->flush(net.now);
    }
    REQUIRE(la.endings.size() == 1u);
    CHECK(la.endings[0].cause == CloseCause::Forgotten);
    CHECK(fresh.messages.empty() && fresh.opened == 0);
}

TEST(Expected_NothingIsSentBeforeTheOtherSideSpeaks) {
    SimNetwork net(16);
    Recorder la, lb;
    auto sa = net.open(), sb = net.open();
    const Endpoint at_a = sa->local(), at_b = sb->local();
    Transport a(std::move(sa), {}, la), b(std::move(sb), {}, lb);
    Connection* ab = a.open(at_b, 9, false);
    CHECK(!a.open(at_b, 9, false));  // the token is taken
    a.send(*ab, numbered(1, 10), Delivery::ReliableOrdered);
    const auto run = [&](int ticks) {
        for (int i = 0; i < ticks; i++) {
            net.now += 0.01;
            for (Transport* t : {&a, &b}) t->receive(net.now), t->flush(net.now);
        }
    };
    run(300);
    CHECK_EQ(ab->stats().datagrams_out, 0);
    CHECK(la.silences.empty());
    Connection* ba = b.open(at_a, 9, true);
    b.send(*ba, numbered(2, 10), Delivery::ReliableOrdered);
    run(20);
    CHECK_EQ(la.opened, 1);
    CHECK_EQ(lb.opened, 1);
    CHECK_EQ(la.messages.size(), 1u);
    CHECK_EQ(lb.messages.size(), 1u);
}

TEST(Queue_FullOneIsReportedAndEndsTheConnection) {
    QuietLog quiet;
    TransportConfig config;
    config.max_queued = 100000;
    SimNetwork net(17);
    Pair p(net, config);
    p.greet();
    net.cut(p.at_b.address, true, true);
    int taken = 0;
    while (taken < 1000 && p.a->send(*p.ab, numbered(taken, 952), Delivery::ReliableOrdered) == SendResult::Ok) taken++;
    CHECK_EQ(taken, 100);  // 952 + 48 each
    CHECK_EQ(p.ab->queued(), 100000u);
    CHECK(p.la.endings.empty());  // not from inside send()
    p.tick();
    REQUIRE(p.la.endings.size() == 1u);
    CHECK(p.la.endings[0].cause == CloseCause::Overrun);
    net.cut(p.at_b.address, false, false);
    p.run(1);
    REQUIRE(p.lb.endings.size() == 1u);
    CHECK(p.lb.endings[0].cause == CloseCause::Forgotten);
}

TEST(Stats_ShowWhatThePathDoes) {
    SimNetwork net(18);
    net.quality = {.min_latency = 0.04, .max_latency = 0.05, .loss = 0.1};
    Pair p(net);
    p.greet();
    for (int i = 0; i < 1000; i++) {
        p.a->send(*p.ab, std::vector<u8>(459), Delivery::Unreliable);  // 503 bytes on the wire
        p.b->send(*p.ba, std::vector<u8>(59), Delivery::Unreliable);
        p.tick();
    }
    const LinkStats a = p.ab->stats(), b = p.ba->stats();
    CHECK_IN_RANGE(a.round_trip, 0.075, 0.11);
    CHECK_IN_RANGE(b.round_trip, 0.075, 0.11);
    CHECK_IN_RANGE(a.loss_out, 0.05, 0.16);
    CHECK_IN_RANGE(b.loss_in, 0.05, 0.16);
    CHECK_IN_RANGE(a.bytes_out, 48000, 53000);
    CHECK_IN_RANGE(b.bytes_in, 42000, 49000);
    CHECK_IN_RANGE(b.bytes_out, 9000, 12000);
    CHECK_EQ(a.queued, 0u);
    CHECK(a.silence < 0.2);
}

}  // namespace
