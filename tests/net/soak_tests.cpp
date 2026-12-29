// Ten minutes of play: four players on a bad network, with everything that happens on an evening.
#include <functional>

#include "ledger.hpp"
#include "session_helpers.hpp"

using namespace coop;
using namespace coop::net;

namespace {

/// A player who sends and receives as the game does: a stream within the budget, small operations all
/// the time, and the host a snapshot for everybody who comes.
class Player final : public SessionListener {
public:
    std::unique_ptr<Session> session;
    std::string name;
    double period = 1 / 72.0, next = 0;
    double clock_offset = 0;
    bool still = false;
    u32& serials;
    Random random;
    SentAccount sent[kMaxPlayers];
    ReceivedAccount received[kMaxPlayers];
    std::vector<Leaving> leaves;
    std::vector<EndReason> ends;
    int silences = 0, joins = 0;
    std::string trouble;
    int frame_count = 0;
    double worst_queue = 0;
    bool quiet = false;

    Player(std::string n, u32& s, u64 seed) : name(std::move(n)), serials(s), random(seed) {}

    void on_joined() override { open_account(kHostPeer); }
    void on_peer_joined(const Peer& p) override {
        joins++;
        if (!session->is_host()) return;
        open_account(p.id);
        send(p.id, Delivery::ReliableOrdered, 300000);
    }
    void on_peer_left(const Peer& p, LeaveReason r) override { leaves.push_back({p.id, r}); }
    void on_peer_silent(const Peer&) override { silences++; }
    void on_message(PeerId from, Delivery d, Bytes b) override {
        const std::string wrong = received[from].take(d, b);
        if (!wrong.empty() && trouble.empty()) trouble = wrong;
    }
    void on_ended(EndReason r) override { ends.push_back(r); }

    void frame(double network_time) {
        if (still || !session) return;
        const double now = network_time + clock_offset;
        session->receive(now);
        if (session->state() == SessionState::Active && !quiet) act();
        session->flush(now);
    }

private:
    void open_account(PeerId id) {
        sent[id] = {};
        sent[id].serial = ++serials;
        received[id] = {};
    }
    void send(PeerId to, Delivery d, size_t size) {
        const SendResult result = session->send(to, next_message(sent[to], d, size, scratch_), d);
        if (result != SendResult::Ok && trouble.empty()) trouble = testing::format("send: result %d", int(result));
    }
    void act() {
        frame_count++;
        for (PeerId to = 0; to < kMaxPlayers; to++) {
            if (to == session->local_id() || !session->find(to) || (!session->is_host() && to != kHostPeer)) continue;
            worst_queue = std::max(worst_queue, double(session->queued(to)));
            if (frame_count % 2 == 0) {
                const size_t budget = std::min<size_t>(session->send_budget(to), session->is_host() ? 1100 : 400);
                if (budget > 100) send(to, frame_count % 4 ? Delivery::Unreliable : Delivery::Sequenced, budget);
            }
            if (random.chance(0.15)) send(to, Delivery::ReliableOrdered, size_t(20 + random.below(200)));
            if (random.chance(0.08)) send(to, Delivery::ReliableUnordered, size_t(20 + random.below(100)));
            if (random.chance(0.002)) send(to, Delivery::ReliableOrdered, 20000);
        }
    }
    std::vector<u8> scratch_;
};

void ten_minutes(int seed) {
    QuietLog quiet;
    SimNetwork net{u64(seed)};
    // 150 ms there and back with 30 ms of jitter to either side, every tenth datagram lost, some twice,
    // some much too late.
    net.quality = {.min_latency = 0.06, .max_latency = 0.09, .loss = 0.1, .duplicate = 0.02, .late = 0.02, .late_by = 0.15};
    u32 serials = 0;
    std::vector<std::unique_ptr<Player>> players;
    Endpoint addresses[4];
    const auto config = [&](int i) {
        SessionConfig c;
        c.me.name = players[size_t(i)]->name;
        c.me.install_id = u64(100 + i);
        c.join_timeout = 30;
        c.seed = u64(seed) * 100000 + u64(net.now * 10) + u64(i);
        return c;
    };
    const double rates[] = {72, 72.3, 90, 60};
    for (int i = 0; i < 4; i++) {
        players.push_back(std::make_unique<Player>("player " + std::to_string(i), serials, u64(seed * 10 + i)));
        Player& p = *players.back();
        p.period = 1 / rates[i];
        p.next = i * 0.003;
        p.clock_offset = i * 1000.0;
        auto socket = net.open(i == 0 ? kDefaultPort : u16(0));
        addresses[i] = socket->local();
        p.session = i == 0 ? Session::host(std::move(socket), config(i), p) : Session::join(std::move(socket), addresses[0], config(i), p);
    }
    Player& host = *players[0];

    struct Event {
        double at;
        const char* what;
        std::function<void()> action;
    };
    const auto cut = [&](int i, bool out, bool in) { return [&, i, out, in] { net.cut(addresses[i].address, out, in); }; };
    std::vector<Event> events = {
        {60, "three seconds without any network for one", cut(1, true, true)},
        {63, "", cut(1, false, false)},
        {90, "three seconds in one direction only", cut(2, true, false)},
        {93, "", cut(2, false, false)},
        {120, "three seconds for the host, so for all", cut(0, true, true)},
        {123, "", cut(0, false, false)},
        {150, "a headset is taken off for 40 s", [&] { players[1]->still = true; }},
        {190, "", [&] { players[1]->still = false; }},
        {230, "another one, whose clock stands still too", [&] { players[2]->still = true; }},
        {270, "", [&] { players[2]->still = false, players[2]->clock_offset -= 40; }},
        {300, "the host's headset, clock and all", [&] { host.still = true; }},
        {340, "", [&] { host.still = false, host.clock_offset -= 40; }},
        {370, "another access point: a new address", [&] { net.move(addresses[3].address, ipv4(10, 0, 9, 3)), addresses[3].address = ipv4(10, 0, 9, 3); }},
        {390, "no Wi-Fi for 15 s, and the socket is dead afterwards", [&] { net.set_offline(addresses[1].address, true, true); }},
        {405, "", [&] { net.set_offline(addresses[1].address, false); }},
        {430, "the game loads a level", [&] { players[3]->session->announce_silence(30); }},
        {430.5, "", [&] { players[3]->still = true; }},
        {455, "", [&] { players[3]->still = false; }},
        {455.1, "", [&] { players[3]->session->announce_silence(0); }},
        {480, "one leaves", [&] { players[2]->session->leave(); }},
        {490, "… and comes back", [&] {
             Player& p = *players[2];
             p.session.reset();
             auto socket = net.open_at({addresses[2].address, u16(addresses[2].port + 1)});
             p.session = Session::join(std::move(socket), addresses[0], config(2), p);
         }},
        {580, "the network gets good, everything still on its way arrives", [&] { net.quality = {}; }},
    };

    size_t next_event = 0;
    double worst_clock = 0;
    while (net.now < 600) {
        Player* first = players[0].get();
        for (auto& p : players)
            if (p->next < first->next) first = p.get();
        while (next_event < events.size() && events[next_event].at <= first->next) events[next_event++].action();
        net.now = first->next;
        first->next += first->period;
        first->quiet = net.now > 595;
        first->frame(net.now);
        // The host's time, whenever nobody has just been away.
        const bool settled = net.now > 10 && !(net.now > 60 && net.now < 65) && !(net.now > 120 && net.now < 125) && !(net.now > 150 && net.now < 192) &&
                             !(net.now > 230 && net.now < 345) && !(net.now > 390 && net.now < 460) && !(net.now > 480 && net.now < 495);
        if (first != &host && settled && first->session->state() == SessionState::Active)
            worst_clock = std::max(worst_clock, std::fabs(first->session->host_time(net.now + first->clock_offset) - (net.now + host.clock_offset)));
    }
    // Now nobody sends any more; what is left arrives.
    for (int i = 0; i < 300; i++) {
        net.now += 0.01;
        for (auto& p : players) {
            p->session->receive(net.now + p->clock_offset);
            p->session->flush(net.now + p->clock_offset);
        }
    }

    CHECK_MSG(worst_clock < 0.03, "the host's time was off by %.1f ms", worst_clock * 1000);
    double live_sent = 0, live_got = 0;
    for (int i = 0; i < 4; i++) {
        Player& p = *players[size_t(i)];
        CHECK_MSG(p.trouble.empty(), "player %d: %s", i, p.trouble.c_str());
        REQUIRE_MSG(p.ends.empty() && p.session->state() == SessionState::Active, "player %d is out", i);
        CHECK_EQ(p.session->peers().size(), 4u);
        CHECK_MSG(p.worst_queue < 2000000, "player %d had %.0f KB waiting", i, p.worst_queue / 1000);
        for (const Peer& other : p.session->peers()) CHECK(!other.silent);
        if (i == 0) continue;
        const PeerId id = p.session->local_id();  // in the order in which their knocks got through
        const std::string down = p.received[0].complete(host.sent[id]), up = host.received[id].complete(p.sent[0]);
        CHECK_MSG(down.empty(), "from the host to player %d: %s", i, down.c_str());
        CHECK_MSG(up.empty(), "from player %d to the host: %s", i, up.c_str());
        CHECK_EQ(p.session->queued(0) + host.session->queued(id), 0u);
        live_sent += p.sent[0].next[0] + host.sent[id].next[0];
        live_got += p.received[0].count[0] + host.received[id].count[0];
    }
    CHECK((host.leaves == std::vector<Leaving>{{players[2]->session->local_id(), LeaveReason::Left}}));  // he said so, and has his number back
    CHECK_EQ(host.joins, 4);
    CHECK_MSG(live_got > 0.85 * live_sent, "%.0f of %.0f live messages", live_got, live_sent);
    std::printf("    %.0f live messages, %.0f %% arrived; %lld datagrams, %lld lost, %lld unread; the host's time within %.1f ms\n", live_sent,
                live_got / live_sent * 100, (long long)net.counters().sent, (long long)net.counters().lost, (long long)net.counters().unread, worst_clock * 1000);
}
TEST_CASE(ten_minutes, "Soak_TenMinutesOfFourPlayers(1)", 1);
TEST_CASE(ten_minutes, "Soak_TenMinutesOfFourPlayers(2)", 2);
TEST_CASE(ten_minutes, "Soak_TenMinutesOfFourPlayers(3)", 3);
TEST_CASE(ten_minutes, "Soak_TenMinutesOfFourPlayers(4)", 4);
TEST_CASE(ten_minutes, "Soak_TenMinutesOfFourPlayers(5)", 5);

/// The kinds of network that people have, from a good LAN to one that is hardly usable.
TEST(Soak_AllKindsOfNetworks) {
    QuietLog quiet;
    const struct {
        const char* name;
        double latency, jitter, loss, burst, burst_end, burst_loss, late, duplicate, bytes_per_second, queue;
        double snapshot;    // seconds in which a snapshot of 300 KB must be there
        double live_share;  // of the live messages must arrive
    } kinds[] = {
        {"lan", 0.0005, 0.0002, 0, 0, 0.5, 1, 0, 0, 0, 0.2, 0.5, 0.99},
        {"good wifi", 0.012, 0.004, 0.005, 0, 0.5, 1, 0, 0, 0, 0.2, 0.8, 0.98},
        {"bad wifi", 0.035, 0.025, 0.02, 0.01, 0.25, 0.6, 0.02, 0.005, 0, 0.2, 2, 0.92},
        {"phone hotspot", 0.07, 0.04, 0.01, 0.01, 0.2, 0.5, 0.01, 0, 250e3, 0.3, 5, 0.9},
        {"transatlantic", 0.09, 0.008, 0.003, 0, 0.5, 1, 0, 0, 0, 0.2, 2, 0.98},
        {"hell", 0.2, 0.15, 0.08, 0.03, 0.1, 0.9, 0.1, 0.05, 64e3, 0.5, 60, 0.4},
    };
    for (const auto& k : kinds) {
        SimNetwork net(99);
        net.quality.min_latency = std::max(0.0, k.latency - k.jitter);
        net.quality.max_latency = k.latency + k.jitter;
        net.quality.loss = k.loss;
        net.quality.burst = k.burst;
        net.quality.burst_end = k.burst_end;
        net.quality.burst_loss = k.burst_loss;
        net.quality.late = k.late;
        net.quality.duplicate = k.duplicate;
        u32 serials = 0;
        Player host("host", serials, 1), guest("guest", serials, 2);
        SessionConfig config;
        config.join_timeout = 30;
        config.seed = 1;
        auto socket = net.open(kDefaultPort);
        const Endpoint at = socket->local();
        net.set_uplink(at.address, {k.bytes_per_second, k.queue});
        host.session = Session::host(std::move(socket), config, host);
        config.seed = 2;
        guest.session = Session::join(net.open(), at, config, guest);
        double joined = -1, snapshot = -1;
        const auto run = [&](double seconds) {
            for (const double end = net.now + seconds; net.now < end;) {
                net.now += 1 / 72.0;
                host.frame(net.now);
                guest.frame(net.now + 0.004);
                if (joined < 0 && host.joins > 0) joined = net.now;
                if (snapshot < 0 && guest.received[0].next_ordered > 0) snapshot = net.now;
            }
        };
        run(k.bytes_per_second > 0 && k.bytes_per_second < 100e3 ? 120 : 60);
        CHECK_MSG(joined > 0 && joined < (k.live_share < 0.5 ? 8 : 1.5), "%s: joined after %.2f s", k.name, joined);
        CHECK_MSG(snapshot > 0 && snapshot - joined < k.snapshot, "%s: the snapshot took %.2f s", k.name, snapshot - joined);
        const double share = double(guest.received[0].count[0]) / host.sent[1].next[0];
        CHECK_MSG(share > k.live_share, "%s: %.0f %% of the live messages", k.name, share * 100);
        const LinkStats link = host.session->link(1);
        host.quiet = guest.quiet = true;
        run(k.live_share < 0.5 ? 30 : 3);
        CHECK_MSG(host.trouble.empty() && guest.trouble.empty(), "%s: %s%s", k.name, host.trouble.c_str(), guest.trouble.c_str());
        CHECK_MSG(guest.received[0].complete(host.sent[1]).empty() && host.received[1].complete(guest.sent[0]).empty(), "%s: something is missing", k.name);
        std::printf("    %-14s joined %4.0f ms, 300 KB in %5.0f ms, live %3.0f %%, round trip %3.0f ms, %3.0f KB/s, loss %2.0f %%\n", k.name, joined * 1000,
                    (snapshot - joined) * 1000, share * 100, link.round_trip * 1000, link.bytes_out / 1000, link.loss_out * 100);
    }
}

}  // namespace
