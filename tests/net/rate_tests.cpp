// How fast data goes out: quick on a LAN, gentle on a slow uplink, live data first, nobody waits for
// somebody else. Machines run at their own frame rates here, as headsets do.
#include <cstring>
#include <functional>

#include "helpers.hpp"

using namespace coop;
using namespace coop::net;

namespace {

/// One host and up to three others. The host streams live messages to everyone at `live` bytes per
/// second, as far as the budget allows.
struct Party {
    struct Friend {
        Recorder listener;
        std::unique_ptr<Transport> transport;
        Connection* at_host = nullptr;
        Connection* own = nullptr;
        Endpoint address;
        double credit = 0, live_sent = 0, live_got = 0, worst_delay = 0, delay_sum = 0;
        int live_count = 0;
        double bulk_done = -1;
        double period, next;
        bool frozen = false;
        size_t seen = 0;
    };
    SimNetwork net;
    Recorder listener;
    std::unique_ptr<Transport> host;
    Endpoint address;
    std::vector<std::unique_ptr<Friend>> friends;
    double period = 1 / 72.0, next = 0.002;
    double live = 0;
    double hitch_chance = 0;
    Random random;
    double queue_sum = 0, queue_worst = 0;
    int frames = 0;
    std::vector<u8> scratch;

    explicit Party(int count, const LinkQuality& quality, u64 seed = 1, const TransportConfig& config = {}) : net(seed), random(seed) {
        net.quality = quality;
        auto socket = net.open();
        address = socket->local();
        host = std::make_unique<Transport>(std::move(socket), config, listener);
        for (int i = 0; i < count; i++) {
            auto f = std::make_unique<Friend>();
            auto s = net.open();
            f->address = s->local();
            f->transport = std::make_unique<Transport>(std::move(s), config, f->listener);
            f->own = f->transport->open(address, u32(100 + i), true);
            f->at_host = host->open(f->address, u32(100 + i), true);
            f->period = 1 / (72.0 + i * 0.3);
            f->next = random.between(0, f->period);
            f->transport->announce_silence(0);  // only to be heard
            friends.push_back(std::move(f));
        }
        run(0.5);
    }

    void send_live(Friend& f) {
        f.credit = std::min(f.credit + live * period, 3000.0);
        while (f.credit >= 200) {
            const size_t size = std::min({size_t(f.credit), f.at_host->live_budget(), size_t(1100)});
            if (size < 100) break;
            scratch.assign(size, 0);
            std::memcpy(scratch.data(), &net.now, sizeof net.now);
            host->send(*f.at_host, scratch, Delivery::Unreliable);
            f.credit -= double(size);
            f.live_sent += double(size);
        }
    }

    void run(double seconds) {
        const double end = net.now + seconds;
        while (true) {
            Friend* who = nullptr;
            double when = next;
            for (auto& f : friends)
                if (f->next < when) when = f->next, who = f.get();
            if (when > end) {
                net.now = end;
                return;
            }
            net.now = when;
            const double extra = random.chance(hitch_chance) ? random.between(0.05, 0.2) : 0;
            if (!who) {
                next += period + extra;
                host->receive(net.now);
                if (live > 0)
                    for (auto& f : friends) send_live(*f);
                host->flush(net.now);
                const double wait = net.worst_uplink_wait(address.address);
                net.forget_worst_waits();
                queue_sum += wait;
                queue_worst = std::max(queue_worst, wait);
                frames++;
                continue;
            }
            Friend& f = *who;
            f.next += f.period + extra;
            if (f.frozen) continue;
            f.transport->receive(net.now);
            f.transport->flush(net.now);
            for (; f.seen < f.listener.messages.size(); f.seen++) {
                const Recorded& m = f.listener.messages[f.seen];
                if (m.delivery != Delivery::Unreliable) {
                    f.bulk_done = net.now;
                    continue;
                }
                double sent_at;
                std::memcpy(&sent_at, m.data.data(), sizeof sent_at);
                f.live_got += double(m.data.size());
                f.live_count++;
                f.delay_sum += net.now - sent_at;
                f.worst_delay = std::max(f.worst_delay, net.now - sent_at);
            }
        }
    }

    /// Sends a large message to friend `i`; returns how long it took, or 99.
    double snapshot(int i, size_t size, double patience = 20) {
        Friend& f = *friends[size_t(i)];
        const double start = net.now;
        f.bulk_done = -1;
        queue_sum = queue_worst = 0;
        frames = 0;
        host->send(*f.at_host, numbered(1, size), Delivery::ReliableOrdered);
        while (f.bulk_done < 0 && net.now < start + patience) run(0.02);
        return f.bulk_done < 0 ? 99 : f.bulk_done - start;
    }
    double average_queue() const { return queue_sum / std::max(frames, 1); }
};

LinkQuality path(double round_trip, double jitter = 0.002, double loss = 0) {
    LinkQuality q;
    q.min_latency = round_trip / 2;
    q.max_latency = round_trip / 2 + jitter;
    q.loss = loss;
    return q;
}

constexpr double kMbit = 125000;  // bytes per second

TEST(Rate_SnapshotOnALan) {
    for (u64 seed : {1, 2, 3, 4, 5}) {
        Party p(1, path(0.001, 0), seed);
        p.run(1);
        const double took = p.snapshot(0, 300000);
        CHECK_MSG(took < 0.25, "300 KB took %.3f s", took);
        const double second = p.snapshot(0, 500000);
        CHECK_MSG(second < 0.3, "500 KB took %.3f s", second);
    }
}

TEST(Rate_SnapshotOverWifiWithHitches) {
    Party p(1, path(0.004, 0.004, 0.002), 6);
    p.net.set_uplink(p.address.address, {80 * kMbit, 0.1});
    p.live = 40000;
    p.hitch_chance = 0.02;
    p.run(2);
    for (int i = 0; i < 5; i++) {
        const double took = p.snapshot(0, 500000);
        CHECK_MSG(took < 0.7, "500 KB took %.3f s", took);
        p.run(1);
    }
}

/// 5 Mbit/s upwards, 80 ms there and back: nearly all of it is used, and the queue in front of it stays
/// short, so that nobody else behind the same router suffers.
TEST(Rate_SlowUplinkIsUsedButNotFlooded) {
    for (double queue : {0.2, 1.0}) {
        Party p(1, path(0.080), 7);
        p.net.set_uplink(p.address.address, {5 * kMbit, queue});
        p.live = 40000;
        p.run(1);
        const double took = p.snapshot(0, 500000);  // 0.95 s at the full speed
        CHECK_MSG(took < 1.5, "500 KB took %.2f s", took);
        CHECK_MSG(p.queue_worst < 0.13, "a datagram waited %.0f ms", p.queue_worst * 1000);
        CHECK_MSG(p.average_queue() < 0.045, "on average %.0f ms of queue", p.average_queue() * 1000);
        // And it stays like that in a long transfer.
        const double longer = p.snapshot(0, 1000000);  // 1.85 s
        CHECK_MSG(longer < 2.5, "1 MB took %.2f s", longer);
        CHECK_MSG(p.queue_worst < 0.13, "a datagram waited %.0f ms", p.queue_worst * 1000);
        CHECK_MSG(p.average_queue() < 0.06, "on average %.0f ms of queue", p.average_queue() * 1000);
        CHECK_EQ(p.net.counters().overflowed, 0);
    }
}

/// A queue so short that the round trip never tells of it: only the losses do.
TEST(Rate_ShortQueueReactsToLoss) {
    Party p(1, path(0.080), 8);
    p.net.set_uplink(p.address.address, {5 * kMbit, 0.02});
    p.run(1);
    p.snapshot(0, 1000000);
    const auto before = p.net.counters();
    const double took = p.snapshot(0, 1000000);
    const double dropped = double(p.net.counters().overflowed - before.overflowed);
    const double sent = double(p.net.counters().sent - before.sent);
    CHECK_MSG(took < 3, "1 MB took %.2f s", took);
    CHECK_MSG(dropped / sent < 0.15, "%.0f of %.0f datagrams dropped", dropped, sent);
}

TEST(Rate_RandomLossIsNotCongestion) {
    for (double loss : {0.02, 0.1, 0.2}) {
        Party p(1, path(0.150, 0.030, loss), 9);
        p.live = 30000;
        p.run(1);
        const double took = p.snapshot(0, 500000);
        CHECK_MSG(took < (loss > 0.15 ? 8.0 : 3.0), "500 KB with %.0f %% loss took %.2f s", loss * 100, took);
    }
}

/// Round trips that jump between 20 and 120 ms are no queue, however often three long ones follow each
/// other. A steady stream must not be throttled until it falls behind.
TEST(Rate_JitterIsNotCongestion) {
    for (const size_t size : {3000, 5000})
        for (const u64 seed : {3, 5, 18}) {
            Party p(1, path(0.020, 0.050, 0.03), seed);
            p.live = 50000;
            Party::Friend& f = *p.friends[0];
            size_t longest = 0;
            double lowest_rate = 1e9;
            for (int i = 0; i < 60 * 36; i++) {  // 36 times a second for a minute
                p.host->send(*f.at_host, std::vector<u8>(size), Delivery::ReliableOrdered);
                p.run(1 / 36.0);
                if (i < 72) continue;
                longest = std::max(longest, f.at_host->queued());
                lowest_rate = std::min(lowest_rate, f.at_host->stats().rate);
            }
            CHECK_MSG(longest < 60000, "up to %d KB were waiting", int(longest / 1000));
            CHECK_MSG(lowest_rate > 110e3, "the rate went down to %.0f KB/s", lowest_rate / 1000);
        }
}

/// The game stutters: one machine shows only a few frames per second.
TEST(Rate_MachinesWithFewFrames) {
    for (double rate : {30.0, 12.0, 4.0})
        for (bool slow_host : {false, true}) {
            Party p(1, path(0.010, 0.005, 0.01), 20);
            Party::Friend& f = *p.friends[0];
            (slow_host ? p.period : f.period) = 1 / rate;
            p.live = 40000;
            p.run(5);
            const i64 resent = f.at_host->stats().resent;
            const double took = p.snapshot(0, 300000);
            CHECK_MSG(took < 0.5 + 25 / rate, "%.0f frames per second, host %d: 300 KB took %.2f s", rate, int(slow_host), took);
            CHECK_MSG(f.at_host->stats().resent - resent < 100, "%.0f frames per second, host %d: %d of 259 fragments sent again", rate, int(slow_host),
                      int(f.at_host->stats().resent - resent));
            CHECK_MSG(f.live_got > 0.9 * std::min(p.live, 3000 * rate) * (p.net.now - 1), "%.0f frames per second, host %d: %.0f live bytes in %.1f s", rate,
                      int(slow_host), f.live_got, p.net.now);
            p.run(5);
            CHECK(p.listener.silences.empty() && f.listener.silences.empty());
        }
}

TEST(Rate_LiveDataDoesNotWaitForASnapshot) {
    Party p(1, path(0.080), 10);
    p.net.set_uplink(p.address.address, {5 * kMbit, 0.5});
    p.live = 60000;
    p.run(2);
    Party::Friend& f = *p.friends[0];
    f.live_sent = f.live_got = f.worst_delay = f.delay_sum = 0;
    f.live_count = 0;
    const double took = p.snapshot(0, 1000000);
    CHECK_MSG(took < 3, "1 MB took %.2f s", took);
    CHECK_MSG(f.live_got > 0.85 * p.live * took, "only %.0f of %.0f live bytes got through", f.live_got, p.live * took);
    CHECK_MSG(f.delay_sum / f.live_count < 0.12, "live messages took %.0f ms on average", f.delay_sum / f.live_count * 1000);
}

/// Ten small reliable messages a second to the first friend, for so long; `meanwhile` comes a hundred times a
/// second. Returns the longest time in which none of them arrived.
double longest_gap(Party& p, double seconds, const std::function<void(int)>& meanwhile = {}) {
    Party::Friend& f = *p.friends[0];
    f.bulk_done = p.net.now;
    double longest = 0;
    for (int i = 0; i < int(seconds * 100); i++) {
        if (i % 10 == 0) p.host->send(*f.at_host, numbered(i, 40), Delivery::ReliableOrdered);
        if (meanwhile) meanwhile(i);
        p.run(0.01);
        longest = std::max(longest, p.net.now - f.bulk_done);
    }
    return longest;
}

/// A longer way for good (a relay, a router whose queue fills up): more live data is under way than the window
/// allows. Without reliable messages nobody would see a grab, a shot or a door.
TEST(Rate_ReliableMessagesGoOnWhenTheRoundTripGrows) {
    for (double later : {0.200, 0.250, 0.300, 0.500, 0.800}) {
        for (double live : {15000.0, 40000.0, 60000.0}) {
            Party p(1, path(0.040), 1);
            p.live = live;
            p.run(15);
            p.net.quality = path(later);
            const double longest = longest_gap(p, 30);
            CHECK_MSG(longest < later + 0.3, "round trip 40 -> %.0f ms, %.0f KB/s live: no reliable message arrived for %.1f s", later * 1000, live / 1000, longest);
        }
    }
}

/// Somebody in the host's house uploads for seven seconds at a time and fills the queue of the router.
TEST(Rate_ReliableMessagesGoOnBesideAnUpload) {
    Party p(3, path(0.040), 1);
    p.net.set_uplink(p.address.address, {10 * kMbit, 0.4});
    p.live = 40000;
    auto phone = p.net.open_at({p.address.address, 9});
    auto cloud = p.net.open(9);
    const std::vector<u8> photo(1172);
    p.run(15);
    const double longest = longest_gap(p, 44, [&](int i) {
        if (i % 1100 < 700)
            for (int k = 0; k < (i % 2 ? 10 : 11); k++) phone->send(photo, cloud->local());  // as much as the uplink carries
    });
    CHECK_MSG(longest < 1.2, "no reliable message arrived for %.1f s", longest);
}

TEST(Rate_OneSlowFriendDoesNotHoldBackTheOthers) {
    Party p(3, path(0.030), 11);
    Party::Friend &slow = *p.friends[0], &b = *p.friends[1], &c = *p.friends[2];
    p.net.set_downlink(slow.address.address, {0.25 * kMbit, 0.3});
    p.live = 40000;
    p.host->send(*slow.at_host, numbered(1, 1000000), Delivery::ReliableOrdered);  // more than a minute for it
    p.run(3);
    const double took = p.snapshot(1, 500000);
    CHECK_MSG(took < 0.6, "a snapshot for a fast friend took %.2f s", took);
    p.run(2);
    for (Party::Friend* f : {&b, &c}) {
        CHECK_MSG(f->live_got > 0.95 * p.live * (p.net.now - 0.6), "%.0f live bytes in %.1f s", f->live_got, p.net.now - 0.5);
        CHECK_MSG(f->worst_delay < 0.07, "a live message took %.0f ms", f->worst_delay * 1000);
    }
    CHECK(slow.at_host->queued() > 500000);
    CHECK(slow.at_host->live_budget() < 5000);
    CHECK(b.at_host->live_budget() > 15000);
}

/// The budget is what makes the layer above send less when the path cannot take it.
TEST(Rate_BudgetFollowsThePath) {
    Party p(1, path(0.050), 12);
    p.live = 150000;
    p.run(3);
    Party::Friend& f = *p.friends[0];
    CHECK(f.live_got > 0.95 * p.live * 2.8);
    p.net.set_uplink(p.address.address, {0.8 * kMbit, 0.2});  // 100 KB/s from now on
    p.run(5);
    const auto before = p.net.counters();
    const double got = f.live_got;
    p.run(10);
    const double share = double(p.net.counters().overflowed - before.overflowed) / double(p.net.counters().sent - before.sent);
    CHECK_MSG(share < 0.15, "%.0f %% of the datagrams were dropped", share * 100);
    CHECK_MSG(f.live_got - got > 10 * 60000, "only %.0f KB/s got through", (f.live_got - got) / 10000);
}

/// Three friends behind an old line, and a long fight that wants a little more than the line carries. The
/// budgets must go down until the queue in front of it gets shorter, and stay there: once the queue counts as
/// the usual round trip, nothing ends it.
TEST(Rate_ThreeFriendsOnANarrowUplink) {
    for (double mbit : {1.0, 1.4})
        for (double queue : {0.4, 1.0}) {
            Party p(3, path(0.050), 1);
            p.net.set_uplink(p.address.address, {mbit * kMbit, queue});
            p.live = mbit < 1.2 ? 45000 : 60000;
            p.run(100);
            for (auto& f : p.friends) f->delay_sum = f->live_count = 0, f->live_got = 0;
            const double longest = longest_gap(p, 20);
            double delay = 0, loss = 0, got = 0;
            for (auto& f : p.friends) delay += f->delay_sum / f->live_count / 3, loss += f->at_host->stats().loss_out / 3, got += f->live_got / 20;
            CHECK_MSG(delay < 0.3 && loss < 0.05, "%.1f Mbit/s: after two minutes live data takes %.0f ms and %.0f %% of it is lost", mbit, delay * 1000, loss * 100);
            CHECK_MSG(got > 0.75 * mbit * kMbit, "%.1f Mbit/s: only %.0f KB/s of live data", mbit, got / 1000);
            CHECK_MSG(longest < 2, "%.1f Mbit/s: no reliable message arrived for %.1f s", mbit, longest);
        }
}

TEST(Rate_BudgetIsSpentAndComesBack) {
    SimNetwork net(13);
    Pair p(net);
    p.greet();
    const size_t full = p.ab->live_budget();
    CHECK_IN_RANGE(full, 15000, 30000);
    p.a->send(*p.ab, std::vector<u8>(1000), Delivery::Unreliable);
    CHECK_IN_RANGE(full - p.ab->live_budget(), 900, 1000);  // already before the flush
    while (p.ab->live_budget() > 1100) p.a->send(*p.ab, std::vector<u8>(1100), Delivery::Unreliable);
    p.tick();
    const size_t after = p.ab->live_budget();
    CHECK_MSG(after < 6000, "budget %d right after it was used up", int(after));
    p.run(0.2);
    CHECK(p.ab->live_budget() > full * 9 / 10);
}

/// Who ignores the budget for a while gets it back soon after he has stopped.
TEST(Rate_DebtIsLimited) {
    SimNetwork net(19);
    Pair p(net);
    p.greet();
    for (int i = 0; i < 300; i++) {
        for (int k = 0; k < 10; k++) p.a->send(*p.ab, std::vector<u8>(1100), Delivery::Unreliable);  // 1.1 MB/s
        p.tick();
    }
    p.run(0.3);
    CHECK(p.ab->live_budget() > 10000);
}

TEST(Rate_NothingLiveForAFrozenFriend) {
    Party p(2, path(0.010), 14);
    p.live = 50000;
    p.run(2);
    Party::Friend &frozen = *p.friends[0], &other = *p.friends[1];
    frozen.frozen = true;
    p.run(3);
    CHECK_EQ(frozen.at_host->live_budget(), 0u);
    p.host->send(*frozen.at_host, numbered(1, 300000), Delivery::ReliableOrdered);
    p.run(1);
    const double before = p.net.uplink_bytes(p.address.address);
    CHECK_EQ(before, 0.0);  // no pipe: count datagrams instead
    const i64 datagrams = frozen.at_host->stats().datagrams_out;
    const double got = other.live_got;
    p.run(20);
    const i64 sent = frozen.at_host->stats().datagrams_out - datagrams;
    CHECK_MSG(sent <= 70, "%d datagrams in 20 s for somebody who does not answer", int(sent));
    CHECK(other.live_got - got > 0.95 * 20 * p.live);
    frozen.frozen = false;
    const double back = p.net.now;
    while (frozen.bulk_done < 0 && p.net.now < back + 5) p.run(0.02);
    CHECK_MSG(frozen.bulk_done - back < 1.5, "%.2f s until everything was there", frozen.bulk_done - back);
}

/// Too much for the uplink, in spite of the budgets: what is dropped is not always the same friend's.
TEST(Rate_ThreeStreamsShareTheLosses) {
    TransportConfig config;
    config.rate.start = config.rate.highest = 100e3;
    config.rate.lowest = 3 * 100e3;  // budgets that do not learn
    Party p(3, path(0.040), 17, config);
    p.net.set_uplink(p.address.address, {1.6 * kMbit, 0.05});
    p.live = 80000;  // three times 80 KB/s, but the path carries 200
    p.run(10);
    double least = 1e9, most = 0;
    for (auto& f : p.friends) {
        const double share = f->live_got / f->live_sent;
        least = std::min(least, share);
        most = std::max(most, share);
    }
    CHECK_MSG(least < 0.95, "nothing was dropped");
    CHECK_MSG(least > most - 0.2, "one gets %.0f %%, another %.0f %%", least * 100, most * 100);
}

TEST(Rate_ThreeSnapshotsAtOnce) {
    Party p(3, path(0.080), 15);
    p.net.set_uplink(p.address.address, {5 * kMbit, 0.3});
    p.live = 20000;
    p.run(1);
    const double start = p.net.now;
    for (auto& f : p.friends) p.host->send(*f->at_host, numbered(1, 300000), Delivery::ReliableOrdered);
    p.run(6);
    for (auto& f : p.friends) CHECK_MSG(f->bulk_done > 0 && f->bulk_done - start < 4, "took %.2f s", f->bulk_done - start);  // 1.7 s at the full speed
    CHECK_MSG(p.queue_worst < 0.25, "a datagram waited %.0f ms", p.queue_worst * 1000);
}

/// A socket that takes only a few datagrams at a time, as a phone's can.
class NarrowSocket final : public DatagramSocket {
public:
    NarrowSocket(std::unique_ptr<SimSocket> inner, int& room) : inner_(std::move(inner)), room_(room) {}
    Endpoint local() const override { return inner_->local(); }
    bool receive(std::span<u8> into, size_t& length, Endpoint& from) override { return inner_->receive(into, length, from); }
    SendStatus send(Bytes d, const Endpoint& to) override { return room_-- > 0 ? inner_->send(d, to) : SendStatus::Busy; }
    bool reopen() override { return inner_->reopen(); }

private:
    std::unique_ptr<SimSocket> inner_;
    int& room_;
};

TEST(Rate_FullSocketLosesNothingReliable) {
    SimNetwork net(16);
    Recorder la, lb, lc;
    int room = 0;
    auto sa = net.open(), sb = net.open(), sc = net.open();
    const Endpoint at_a = sa->local(), at_b = sb->local(), at_c = sc->local();
    Transport a(std::make_unique<NarrowSocket>(std::move(sa), room), {}, la), b(std::move(sb), {}, lb), c(std::move(sc), {}, lc);
    Connection *ab = a.open(at_b, 1, true), *ac = a.open(at_c, 2, true);
    b.open(at_a, 1, true);
    c.open(at_a, 2, true);
    a.send(*ab, numbered(1, 400000), Delivery::ReliableOrdered);
    int live = 0;
    for (int i = 0; i < 200; i++) {
        net.now += 0.01;
        room = 5;
        a.receive(net.now);
        a.send(*ac, numbered(live++, 100), Delivery::Unreliable);
        a.flush(net.now);
        for (Transport* t : {&b, &c}) t->receive(net.now), t->flush(net.now);
    }
    CHECK((numbers_of(lb.messages, Delivery::ReliableOrdered) == std::vector<int>{1}));
    CHECK_MSG(lc.messages.size() > 190, "%d of 200 live messages beside a large transfer", int(lc.messages.size()));
    CHECK(ab->stats().loss_out < 0.02);  // what never left is not a loss
}

}  // namespace
