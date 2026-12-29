// The promises of the four deliveries, on bad networks and against strange senders.
#include "helpers.hpp"

using namespace coop;
using namespace coop::net;

namespace {

void make_bad(SimNetwork& net, double loss = 0.25, double duplicate = 0.1) {
    net.quality = {.min_latency = 0.01, .max_latency = 0.15, .loss = loss, .duplicate = duplicate};
}

/// Sends `total` messages, five per tick, and waits until all are there.
void all_arrive(Pair& p, Delivery delivery, int total, size_t max_size, u64 seed) {
    Random random(seed);
    int sent = 0;
    const bool done = p.until(120, [&] {
        for (int i = 0; i < 5 && sent < total; i++, sent++)
            CHECK(p.a->send(*p.ab, numbered(sent, size_t(4 + random.below(int(max_size)))), delivery) == SendResult::Ok);
        return p.lb.messages.size() >= size_t(total) && p.ab->queued() == 0;
    });
    CHECK_MSG(done, "%d of %d arrived", int(p.lb.messages.size()), total);
    p.run(1);  // nothing more may come
}

void ordered(int seed) {
    SimNetwork net{u64(seed)};
    make_bad(net);
    Pair p(net);
    all_arrive(p, Delivery::ReliableOrdered, 500, 400, u64(seed));
    CHECK(numbers_of(p.lb.messages, Delivery::ReliableOrdered) == count_to(500));
    CHECK(net.counters().lost > 0 && net.counters().duplicated > 0);
    CHECK(p.ab->stats().resent > 0);
}
TEST_CASE(ordered, "Ordered_OnceAndInOrder(1)", 1);
TEST_CASE(ordered, "Ordered_OnceAndInOrder(2)", 2);
TEST_CASE(ordered, "Ordered_OnceAndInOrder(3)", 3);

void unordered(int seed) {
    SimNetwork net{u64(seed)};
    make_bad(net);
    Pair p(net);
    all_arrive(p, Delivery::ReliableUnordered, 500, 60, u64(seed));
    const std::vector<int> got = numbers_of(p.lb.messages, Delivery::ReliableUnordered);
    CHECK(sorted(got) == count_to(500));
    CHECK_MSG(got != count_to(500), "nothing overtook anything: jitter was not exercised");
}
TEST_CASE(unordered, "Unordered_Once(4)", 4);
TEST_CASE(unordered, "Unordered_Once(5)", 5);
TEST_CASE(unordered, "Unordered_Once(6)", 6);

void send_1000(Pair& p, Delivery delivery) {
    for (int i = 0; i < 1000; i++) {
        p.a->send(*p.ab, numbered(i, 32), delivery);
        p.tick();
    }
    p.run(1);
}

TEST(Sequenced_NeverBackwards) {
    for (u64 seed : {7, 8}) {
        SimNetwork net(seed);
        make_bad(net, 0.2, 0.2);
        Pair p(net);
        send_1000(p, Delivery::Sequenced);
        const std::vector<int> got = numbers_of(p.lb.messages, Delivery::Sequenced);
        for (size_t i = 1; i < got.size(); i++) CHECK_MSG(got[i] > got[i - 1], "%d after %d", got[i], got[i - 1]);
        CHECK_IN_RANGE(got.size(), 100, 700);  // most are overtaken: 10 ms apart, up to 140 ms of jitter
    }
}

TEST(Unreliable_AtMostOnceAndLateOnesToo) {
    for (u64 seed : {9, 10}) {
        SimNetwork net(seed);
        make_bad(net, 0.2, 0.2);
        Pair p(net);
        send_1000(p, Delivery::Unreliable);
        std::vector<int> got = numbers_of(p.lb.messages, Delivery::Unreliable);
        CHECK(!std::is_sorted(got.begin(), got.end()));
        std::sort(got.begin(), got.end());
        CHECK_MSG(std::adjacent_find(got.begin(), got.end()) == got.end(), "a message came twice");
        CHECK_IN_RANGE(got.size(), 740, 860);  // everything that was not lost
    }
}

TEST(Unreliable_EverythingOnACleanLink) {
    for (Delivery delivery : {Delivery::Unreliable, Delivery::Sequenced}) {
        SimNetwork net(11);
        net.quality.min_latency = net.quality.max_latency = 0.03;
        Pair p(net);
        int sent = 0;
        p.until(5, [&] {
            for (int i = 0; i < 3 && sent < 1000; i++) p.a->send(*p.ab, numbered(sent++, 32), delivery);
            return p.lb.messages.size() >= 1000;
        });
        CHECK(numbers_of(p.lb.messages, delivery) == count_to(1000));
    }
}

TEST(Unreliable_SmallOnesShareDatagrams) {
    SimNetwork net(12);
    Pair p(net);
    p.run(0.1);
    const i64 before = p.ab->stats().datagrams_out;
    for (int i = 0; i < 100; i++) p.a->send(*p.ab, numbered(i, 40), Delivery::Unreliable);
    p.tick();
    CHECK_EQ(p.ab->stats().datagrams_out - before, 4);  // 100 x 42 bytes, 28 in each datagram
    p.run(0.1);
    CHECK_EQ(p.lb.messages.size(), 100u);
}

void large(Delivery delivery, int seed) {
    SimNetwork net{u64(seed)};
    make_bad(net, 0.1, 0.05);
    Pair p(net);
    const size_t sizes[] = {kFragmentSize, kFragmentSize + 1, kFragmentSize * 2, kFragmentSize * 2 + 1, 5000, 100000, 512000, 17, 0};
    const int count = int(std::size(sizes));
    for (int i = 0; i < count; i++) {
        const std::vector<u8> message = sizes[i] == 0 ? std::vector<u8>() : numbered(i, sizes[i]);
        CHECK(p.a->send(*p.ab, message, delivery) == SendResult::Ok);
    }
    REQUIRE_MSG(p.until(60, [&] { return int(p.lb.messages.size()) >= count; }), "%d of %d arrived", int(p.lb.messages.size()), count);
    p.run(1);
    REQUIRE(int(p.lb.messages.size()) == count);
    std::vector<int> order;
    for (const Recorded& m : p.lb.messages) {
        const int index = m.data.empty() ? count - 1 : number_of(m.data);
        order.push_back(index);
        if (index >= 0 && index < count) CHECK_EQ(m.data.size(), sizes[index]);
    }
    CHECK(sorted(order) == count_to(count));
    if (delivery == Delivery::ReliableOrdered) CHECK(order == count_to(count));
}
TEST_CASE(large, "Large_ArriveWhole(ordered)", Delivery::ReliableOrdered, 13);
TEST_CASE(large, "Large_ArriveWhole(unordered)", Delivery::ReliableUnordered, 14);

TEST(Reliable_NumbersWrapAround) {
    SimNetwork net(15);
    net.quality = {.min_latency = 0.002, .max_latency = 0.015, .loss = 0.03};
    Pair p(net);
    const int total = 70000;  // more than the 65536 numbers on the wire, in both queues
    int sent = 0;
    const bool done = p.until(300, [&] {
        for (; sent < total && p.ab->queued() < 200000; sent++) {
            p.a->send(*p.ab, numbered(sent, 4), Delivery::ReliableOrdered);
            p.a->send(*p.ab, numbered(sent, 4), Delivery::ReliableUnordered);
        }
        return p.lb.messages.size() >= size_t(2 * total);
    });
    REQUIRE_MSG(done, "%d arrived", int(p.lb.messages.size()));
    CHECK(numbers_of(p.lb.messages, Delivery::ReliableOrdered) == count_to(total));
    CHECK(sorted(numbers_of(p.lb.messages, Delivery::ReliableUnordered)) == count_to(total));
}

TEST(Packets_NumbersWrapAround) {
    SimNetwork net(16);
    net.quality = {.min_latency = 0.005, .max_latency = 0.02, .loss = 0.05};
    Pair p(net);
    const int total = 66500;
    int sent = 0;
    while (sent < total) {
        for (int i = 0; i < 20; i++, sent++) p.a->send(*p.ab, numbered(sent, 1100), Delivery::Unreliable);
        p.tick();
        if (sent % 1000 == 0) p.a->send(*p.ab, numbered(sent / 1000, 10), Delivery::ReliableOrdered);
    }
    p.run(1);
    CHECK(numbers_of(p.lb.messages, Delivery::ReliableOrdered).size() == 66u);
    CHECK(p.ab->stats().datagrams_out > 65536);
    CHECK_IN_RANGE(p.lb.messages.size(), total * 0.94, total * 0.96);
    CHECK_IN_RANGE(p.ab->stats().loss_out, 0.03, 0.07);
    CHECK_IN_RANGE(p.ba->stats().loss_in, 0.03, 0.07);
}

TEST(Control_MarkTravelsWithTheMessage) {
    SimNetwork net(17);
    Pair p(net);
    for (Delivery d : {Delivery::Unreliable, Delivery::Sequenced, Delivery::ReliableOrdered, Delivery::ReliableUnordered}) {
        p.a->send(*p.ab, numbered(1, 10), d, true);
        p.a->send(*p.ab, numbered(2, 10), d, false);
        if (d >= Delivery::ReliableOrdered) p.a->send(*p.ab, numbered(3, 5000), d, true);
    }
    p.run(0.3);
    REQUIRE(p.lb.messages.size() == 10u);
    for (const Recorded& m : p.lb.messages) CHECK_EQ(m.control, number_of(m.data) != 2);
}

TEST(Sizes_AreLimited) {
    SimNetwork net(18);
    TransportConfig small;
    small.max_message = 10000;
    Pair p(net, small);
    CHECK(p.a->send(*p.ab, std::vector<u8>(kMaxUnreliable), Delivery::Unreliable) == SendResult::Ok);
    CHECK(p.a->send(*p.ab, std::vector<u8>(kMaxUnreliable + 1), Delivery::Unreliable) == SendResult::TooLarge);
    CHECK(p.a->send(*p.ab, std::vector<u8>(kMaxUnreliable + 1), Delivery::Sequenced) == SendResult::TooLarge);
    CHECK(p.a->send(*p.ab, std::vector<u8>(10001), Delivery::ReliableOrdered) == SendResult::TooLarge);
    CHECK(p.a->send(*p.ab, std::vector<u8>(10000), Delivery::ReliableUnordered) == SendResult::Ok);
    p.run(0.5);
    CHECK_EQ(p.lb.messages.size(), 2u);
}

TEST(Sizes_ReceiverHasItsOwnLimit) {
    QuietLog quiet;
    for (Delivery delivery : {Delivery::ReliableOrdered, Delivery::ReliableUnordered})
        for (size_t size : {size_t(100), size_t(101), size_t(10000), size_t(10001)}) {
            SimNetwork net(19);
            TransportConfig small;
            small.max_message = size > 200 ? 10000 : 100;
            Pair p(net, {}, small);
            p.a->send(*p.ab, numbered(1, size), delivery);
            p.run(0.5);
            const bool fits = size == small.max_message;
            CHECK_EQ(p.lb.messages.size(), fits ? 1u : 0u);
            CHECK_EQ(p.lb.endings.size(), fits ? 0u : 1u);
            if (!fits && !p.lb.endings.empty()) CHECK(p.lb.endings[0].cause == CloseCause::BadData);
        }
}

// ---- senders that do not play by the rules: datagrams made by hand

struct Stranger {
    SimNetwork net{20};
    Recorder listener;
    std::unique_ptr<Transport> victim;
    std::unique_ptr<SimSocket> socket;
    Connection* connection;
    u16 packet = 0;

    explicit Stranger(const TransportConfig& config = {}) {
        socket = net.open();
        victim = std::make_unique<Transport>(net.open(), config, listener);
        connection = victim->open(socket->local(), 1234, true);
    }
    /// Sends a datagram that is right on the outside.
    template <class F>
    void send(F&& chunks) {
        std::array<u8, wire::kMaxDatagram> memory;
        Writer w = wire::begin(memory, wire::Kind::Connected);
        w.u32(1234);
        w.u16(++packet);
        chunks(w);
        CHECK(w.ok());
        socket->send(wire::seal(memory, w), victim->local());
        net.now += 0.02;
        victim->receive(net.now);
        victim->flush(net.now);
    }
    static void unit(Writer& w, u8 kind, u16 sequence, Bytes bytes) {
        w.u8(kind);
        w.u16(sequence);
        w.blob(bytes, 2000);
    }
    static void fragment(Writer& w, u8 kind, u16 sequence, u16 index, u16 count, size_t length) {
        w.u8(kind | 0x20);
        w.u16(sequence);
        w.u16(index);
        w.u16(count);
        w.blob(std::vector<u8>(length), 2000);
    }
};
constexpr u8 kOrderedChunk = 4, kUnorderedChunk = 5;

TEST(Repeats_OfAUnitInAnotherDatagramAreDropped) {
    Stranger s;
    for (u8 kind : {kOrderedChunk, kUnorderedChunk})
        for (int sequence : {1, 1, 0, 1, 0, 2, 2, 1, 0})  // while there is a gap before it, and later
            s.send([&](Writer& w) { Stranger::unit(w, kind, u16(sequence), numbered(sequence, 8)); });
    CHECK(numbers_of(s.listener.messages, Delivery::ReliableOrdered) == count_to(3));
    CHECK((numbers_of(s.listener.messages, Delivery::ReliableUnordered) == std::vector<int>{1, 0, 2}));
    CHECK(s.listener.endings.empty());
}

TEST(Fragments_MemoryForUnfinishedMessagesIsLimited) {
    QuietLog quiet;
    TransportConfig config;
    config.max_message = 3 * kFragmentSize;  // so at most 1024 + 2 x 4 fragments may wait
    Stranger s(config);
    // The first fragment of a new message each time, never the rest.
    int sent = 0;
    for (; s.listener.endings.empty() && sent < 3000; sent++)
        s.send([&](Writer& w) { Stranger::fragment(w, kUnorderedChunk, u16(sent), 0, 3, kFragmentSize); });
    REQUIRE(s.listener.endings.size() == 1u);
    CHECK(s.listener.endings[0].cause == CloseCause::BadData);
    CHECK_EQ(sent, 1024 + 2 * 4 + 1);
}

/// The limit is one that an honest sender never reaches.
TEST(Fragments_HonestSenderStaysBelowTheLimit) {
    SimNetwork net(25);
    net.quality = {.min_latency = 0.01, .max_latency = 0.2, .loss = 0.3, .duplicate = 0.1, .late = 0.1, .late_by = 0.3};
    TransportConfig config;
    config.max_message = 20000;
    Pair p(net, config, config);
    for (int i = 0; i < 200; i++) p.a->send(*p.ab, numbered(i, size_t(15000 + i * 25)), Delivery::ReliableUnordered);
    REQUIRE(p.until(300, [&] { return p.lb.messages.size() == 200; }));
    CHECK(sorted(numbers_of(p.lb.messages, Delivery::ReliableUnordered)) == count_to(200));
    CHECK(p.lb.endings.empty());
}

TEST(Fragments_ImpossibleOnesCloseTheConnection) {
    QuietLog quiet;
    const struct {
        const char* what;
        u16 index, count;
        size_t length;
    } cases[] = {{"index past the end", 3, 3, 10},   {"only one", 0, 1, 10},          {"empty", 1, 2, 0},
                 {"short in the middle", 0, 2, 100}, {"too long", 1, 2, kFragmentSize + 1}, {"larger than any message", 0, 60000, kFragmentSize}};
    for (const auto& c : cases)
        for (u8 kind : {kOrderedChunk, kUnorderedChunk}) {
            Stranger s;
            s.send([&](Writer& w) { Stranger::fragment(w, kind, 0, c.index, c.count, c.length); });
            CHECK_MSG(s.listener.endings.size() == 1 && s.listener.endings[0].cause == CloseCause::BadData, "%s", c.what);
            CHECK(s.listener.messages.empty());
        }
    Stranger mixed;  // a whole message in the middle of a fragmented one
    mixed.send([&](Writer& w) { Stranger::fragment(w, kOrderedChunk, 0, 0, 3, kFragmentSize); });
    mixed.send([&](Writer& w) { Stranger::unit(w, kOrderedChunk, 1, numbered(1, 8)); });
    CHECK_EQ(mixed.listener.endings.size(), 1u);
    Stranger far_ahead;
    far_ahead.send([&](Writer& w) { Stranger::unit(w, kOrderedChunk, 1024, numbered(1, 8)); });
    CHECK_EQ(far_ahead.listener.endings.size(), 1u);
}

TEST(Acks_ForWhatWasNeverSentCloseTheConnection) {
    QuietLog quiet;
    Stranger s;
    s.send([&](Writer& w) {
        w.u8(1);
        w.u16(500);
        w.varint(0);
        w.u8(1);
        w.varint(1);
    });
    CHECK_EQ(s.listener.endings.size(), 1u);
}

TEST(Damage_IsNoticed) {
    SimNetwork net(21);
    net.quality.damage = 0.3;
    Pair p(net);
    all_arrive(p, Delivery::ReliableOrdered, 300, 1000, 21);
    CHECK(numbers_of(p.lb.messages, Delivery::ReliableOrdered) == count_to(300));
    CHECK(net.counters().damaged > 20);
    CHECK(p.la.endings.empty() && p.lb.endings.empty());
}

TEST(Garbage_IsIgnored) {
    SimNetwork net(22);
    Pair p(net);
    auto stranger = net.open();
    Random random(22);
    std::vector<u8> junk;
    for (int i = 0; i < 3000; i++) {
        junk.resize(size_t(random.below(1300)));
        for (u8& b : junk) b = u8(random.next());
        if (i % 2 == 0 && junk.size() > wire::kHeader && junk.size() <= wire::kMaxDatagram) {  // right on the outside
            Writer w = wire::begin(junk, wire::Kind(1 + random.below(3)));
            w.raw(std::vector<u8>(junk.begin() + wire::kHeader, junk.end()));
            wire::seal(junk, w);
        }
        stranger->send(junk, p.at_b);
        if (i % 50 == 0) p.tick();
    }
    p.a->send(*p.ab, numbered(1, 10), Delivery::ReliableOrdered);
    p.run(0.5);
    CHECK((numbers_of(p.lb.messages, Delivery::ReliableOrdered) == std::vector<int>{1}));
    CHECK(p.lb.endings.empty());
}

TEST(Outside_MessagesNeedNoConnection) {
    SimNetwork net(23);
    Pair p(net);
    p.a->send_outside(p.at_b, std::vector<u8>{9, 8, 7});
    p.a->send_outside(p.at_b, std::vector<u8>(Transport::kMaxOutside + 1));  // too large: not sent
    p.run(0.1);
    REQUIRE(p.lb.outside.size() == 1u);
    CHECK((p.lb.outside[0] == std::vector<u8>{9, 8, 7}));
    CHECK(p.lb.outside_from[0] == p.at_a);
}

TEST(Close_InsideACallbackIsSafe) {
    struct Closer : Recorder {
        Transport* transport = nullptr;
        void on_message(Connection& c, Delivery d, bool control, Bytes b) override {
            transport->close(c, 5, true);
            Recorder::on_message(c, d, control, b);  // the bytes are still there
        }
    };
    for (Delivery delivery : {Delivery::ReliableOrdered, Delivery::ReliableUnordered, Delivery::Unreliable}) {
        SimNetwork net(24);
        net.quality = {.min_latency = 0.01, .max_latency = 0.08};
        Recorder la;
        Closer lb;
        auto sa = net.open(), sb = net.open();
        const Endpoint at_a = sa->local(), at_b = sb->local();
        Transport a(std::move(sa), {}, la), b(std::move(sb), {}, lb);
        lb.transport = &b;
        Connection* ab = a.open(at_b, 5, true);
        b.open(at_a, 5, true);
        for (int i = 0; i < 5; i++) a.send(*ab, numbered(i, delivery == Delivery::Unreliable ? 100 : 30000), delivery);
        for (int i = 0; i < 100; i++) {
            net.now += 0.01;
            for (Transport* t : {&a, &b}) t->receive(net.now), t->flush(net.now);
        }
        REQUIRE(lb.messages.size() == 1u);
        number_of(lb.messages[0].data);
        REQUIRE(la.endings.size() == 1u);
        CHECK(la.endings[0].cause == CloseCause::Remote && la.endings[0].code == 5);
        CHECK(lb.endings.empty());  // its own wish
        CHECK(b.connections().empty() && a.connections().empty());
    }
}

}  // namespace
