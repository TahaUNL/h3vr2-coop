// Finding hosts: by broadcast, by typed address, and one by one where broadcasts are not heard.
#include "net/discovery.hpp"

#include <map>

#include "net/handshake.hpp"
#include "session_helpers.hpp"

using namespace coop;
using namespace coop::net;

namespace {

/// Notes when who was asked.
class CountingSocket final : public DatagramSocket {
public:
    struct Notes {
        std::map<u32, std::vector<double>> asked;
        int broadcasts = 0, reopened = 0;
        bool down = false;
    };
    CountingSocket(std::unique_ptr<SimSocket> inner, SimNetwork& net, Notes& notes) : inner_(std::move(inner)), net_(net), notes_(notes) {}
    Endpoint local() const override { return inner_->local(); }
    bool receive(std::span<u8> into, size_t& length, Endpoint& from) override { return inner_->receive(into, length, from); }
    SendStatus send(Bytes d, const Endpoint& to) override {
        if (notes_.down) return SendStatus::Down;
        if (to.address == kBroadcast) notes_.broadcasts++;
        else notes_.asked[to.address].push_back(net_.now);
        return inner_->send(d, to);
    }
    bool reopen() override {
        notes_.reopened++;
        notes_.down = false;
        return inner_->reopen();
    }

private:
    std::unique_ptr<SimSocket> inner_;
    SimNetwork& net_;
    Notes& notes_;
};

SearchConfig search_config() {
    SearchConfig c;
    c.compat = 0xC0;
    return c;
}

struct Seeker {
    Table t;
    CountingSocket::Notes notes;
    std::unique_ptr<LanSearch> search;
    Endpoint address;
    int changes = 0;

    explicit Seeker(u64 seed) : t(seed) {}
    void start(const SearchConfig& c) {
        auto socket = t.net.open();
        address = socket->local();
        search = LanSearch::start(std::make_unique<CountingSocket>(std::move(socket), t.net, notes), c);
    }
    template <class Done>
    bool until(double seconds, Done&& done) {
        for (const double end = t.net.now + seconds; t.net.now < end;) {
            t.tick();
            changes += search->update(t.net.now);
            if (done()) return true;
        }
        return false;
    }
    void run(double seconds) {
        until(seconds, [] { return false; });
    }
    const FoundHost* named(const std::string& name) const {
        for (const FoundHost& h : search->hosts())
            if (h.name == name) return &h;
        return nullptr;
    }
};

TEST(Search_ByBroadcast) {
    QuietLog quiet;
    Seeker s(1);
    s.t.net.quality.min_latency = s.t.net.quality.max_latency = 0.015;
    Node& host = s.t.host(s.t.config("Nora"));
    SessionConfig other = s.t.config("Other");
    other.me.compat = 0xC1;
    other.me.version = "2.0";
    other.me.game_build = 200600;
    s.t.host(other);
    s.start(search_config());
    REQUIRE(s.until(0.2, [&] { return s.search->hosts().size() == 2; }));
    const FoundHost *h = s.named("Nora"), *o = s.named("Other");
    REQUIRE(h && o);
    CHECK(h->address == host.address && h->compatible && h->has_room && h->players == 1 && h->max_players == 4);
    CHECK(h->version == "1.0" && h->game_build == 200522);
    CHECK_IN_RANGE(h->round_trip, 0.025, 0.055);
    CHECK(!o->compatible && o->version == "2.0" && o->game_build == 200600);
    CHECK_IN_RANGE(s.changes, 1, 2);

    // Nothing new: no change is reported. Somebody joins: it is.
    s.run(3);
    CHECK_IN_RANGE(s.changes, 1, 2);
    const int before = s.changes;
    SessionConfig c = s.t.config("a");
    Node& a = *s.t.nodes.emplace_back(std::make_unique<Node>());
    const Endpoint to = h->address;
    s.t.join_again(a, c, &to);  // straight from the list
    s.run(2);
    CHECK(a.active());
    CHECK_EQ(s.changes, before + 1);
    CHECK_EQ(s.named("Nora")->players, 2);

    host.session->rename("Ada");
    s.run(1.5);
    CHECK(s.changes == before + 2 && !s.named("Nora") && s.named("Ada") && s.search->hosts().size() == 2);
    CHECK(s.named("Ada")->shapes == letters::Shapes::Unsaid);
    host.session->rename("Ada", letters::Shapes::Taiwan);  // the same, and whose signs they are
    s.run(1.5);
    CHECK(s.changes == before + 3 && s.named("Ada")->called() == (letters::Name{"Ada", letters::Shapes::Taiwan}));

    host.session->set_open(false);
    s.run(1.5);
    CHECK(!s.named("Ada")->has_room);

    // Gone from the list soon after it is gone.
    host.session->leave();
    const double gone = s.t.net.now;
    REQUIRE(s.until(6, [&] { return s.search->hosts().size() == 1; }));
    CHECK_IN_RANGE(s.t.net.now - gone, 2.4, 3.6);
}

TEST(Search_TypedAddressOutsideOfTheNetwork) {
    QuietLog quiet;
    Seeker s(2);
    Node& host = s.t.host();
    s.t.net.set_deaf_to_broadcasts(host.address.address);
    SearchConfig c = search_config();
    s.start(c);
    s.run(3);
    CHECK(s.search->hosts().empty());
    c.also.push_back(host.address);
    s.start(c);
    CHECK(s.until(0.2, [&] { return s.search->hosts().size() == 1; }));
}

/// A headset that never sees broadcasts is found all the same.
TEST(Search_OneByOne) {
    QuietLog quiet;
    Seeker s(3);
    Node& host = s.t.host();
    s.t.net.set_deaf_to_broadcasts(host.address.address);
    SearchConfig c = search_config();
    c.networks = {{ipv4(10, 0, 0, 2), 24, "wlan0"}, {ipv4(172, 16, 5, 1), 24, "other"}};
    s.start(c);
    REQUIRE(s.until(3, [&] { return s.search->hosts().size() == 1; }));
    s.run(9.4 - s.t.net.now);

    // Everybody in the own /24 but itself was asked, evenly over two seconds, and again five seconds later.
    size_t asked = 0;
    for (const auto& [address, times] : s.notes.asked) {
        if (address == ipv4(172, 16, 5, 255) || address == ipv4(10, 0, 0, 255)) continue;  // the broadcast addresses of the networks
        asked++;
        CHECK_MSG((address >> 8) == (ipv4(10, 0, 0, 0) >> 8) && address != s.address.address && (address & 255) != 0, "asked %s", address_text(address).c_str());
        if (address == host.address.address) continue;  // asked every second once it is known
        REQUIRE(times.size() == 2);
        CHECK_IN_RANGE(times[1] - times[0], 4.9, 5.1);
        CHECK_IN_RANGE(times[0], 0.4, 2.6);
    }
    CHECK_EQ(asked, 253u);
    CHECK(s.notes.asked[ipv4(10, 0, 0, 3)][0] < s.notes.asked[ipv4(10, 0, 0, 200)][0]);  // neighbours first
    std::map<int, int> per_tick;
    for (const auto& [address, times] : s.notes.asked)
        for (const double at : times) per_tick[int(at * 100 + 0.5)]++;
    for (const auto& [tick, count] : per_tick) CHECK_MSG(count <= 6, "%d questions in one frame", count);

    // It stays in the list although it hears no broadcast.
    const int changes = s.changes;
    s.run(10);
    CHECK_EQ(s.search->hosts().size(), 1u);
    CHECK_EQ(s.changes, changes);

    // Closed list: silence.
    s.search.reset();
    const size_t total = s.notes.asked[ipv4(10, 0, 0, 77)].size();
    for (int i = 0; i < 1000; i++) s.t.tick();
    CHECK_EQ(s.notes.asked[ipv4(10, 0, 0, 77)].size(), total);
}

/// A home network of 1022 addresses. The host is in another quarter of it than the headset and hears no
/// broadcasts, so only his own address leads to him.
TEST(Search_OneByOneInAWiderNetwork) {
    QuietLog quiet;
    const u32 me = ipv4(10, 0, 1, 30), there = ipv4(10, 0, 3, 200);
    for (const int prefix : {22, 21}) {
        Seeker s(10);
        Node& host = *s.t.nodes.emplace_back(std::make_unique<Node>());
        auto socket = s.t.net.open_at({there, kDefaultPort});
        host.address = socket->local();
        host.session = Session::host(std::move(socket), s.t.fresh(s.t.config("host")), host);
        s.t.net.set_deaf_to_broadcasts(there);
        SearchConfig c = search_config();
        c.networks = {{me, prefix, "wlan0"}};
        s.start(c);
        const bool found = s.until(5.8, [&] { return s.search->hosts().size() == 1; });
        CHECK_MSG(found == (prefix == 22), "/%d: found %d after %.1f s", prefix, int(found), s.t.net.now);
        if (prefix != 22) continue;  // there might be thousands

        // The own /24 first and as fast as ever, then the nearest ones; never many at once.
        s.run(5.8 - s.t.net.now);
        const auto when = [&](u32 address) { return s.notes.asked[address].empty() ? 99.0 : s.notes.asked[address][0]; };
        double last_own = 0, first_other = 99;
        for (u32 a = ipv4(10, 0, 0, 1); a <= ipv4(10, 0, 3, 254); a++) {
            if (a == me) continue;
            CHECK_MSG(when(a) < 5.8, "%s was not asked", address_text(a).c_str());
            if (a >> 8 == me >> 8) last_own = std::max(last_own, when(a));
            else first_other = std::min(first_other, when(a));
        }
        CHECK_MSG(last_own < 2.6 && last_own <= first_other, "own /24 until %.2f, the others from %.2f", last_own, first_other);
        CHECK(when(ipv4(10, 0, 0, 250)) < when(ipv4(10, 0, 0, 3)) && when(ipv4(10, 0, 2, 3)) < when(ipv4(10, 0, 3, 3)));
        std::map<int, int> per_tick;
        for (const auto& [address, times] : s.notes.asked)
            for (const double at : times) per_tick[int(at * 100 + 0.5)]++;
        for (const auto& [tick, count] : per_tick) CHECK_MSG(count <= 5, "%d questions in one frame", count);

        // Then it rests as long as it has asked.
        s.run(11 - s.t.net.now);
        const std::vector<double>& times = s.notes.asked[ipv4(10, 0, 1, 31)];
        REQUIRE(times.size() == 2);
        CHECK_IN_RANGE(times[1] - times[0], 10, 10.4);

        // The headset was taken off meanwhile: it goes on where it was.
        size_t before = 0, after = 0;
        for (const auto& [address, at] : s.notes.asked) before += at.size();
        s.t.net.now += 60;
        s.search->update(s.t.net.now);
        for (const auto& [address, at] : s.notes.asked) after += at.size();
        CHECK_MSG(after - before <= 60, "%d questions at once", int(after - before));
    }
}

TEST(Search_OneByOneStaysInTheOwnSubnet) {
    const struct {
        int prefix;
        size_t count;
        u32 first, last;
    } cases[] = {{24, 253, ipv4(10, 0, 0, 1), ipv4(10, 0, 0, 254)}, {25, 125, ipv4(10, 0, 0, 129), ipv4(10, 0, 0, 254)},
                 {23, 509, ipv4(10, 0, 0, 1), ipv4(10, 0, 1, 254)}, {22, 1021, ipv4(10, 0, 0, 1), ipv4(10, 0, 3, 254)},
                 {21, 253, ipv4(10, 0, 0, 1), ipv4(10, 0, 0, 254)}, {16, 253, ipv4(10, 0, 0, 1), ipv4(10, 0, 0, 254)},
                 {30, 1, ipv4(10, 0, 0, 201), ipv4(10, 0, 0, 202)}, {31, 0, 0, 0}, {32, 0, 0, 0}};
    for (const auto& c : cases) {
        Seeker s(4);
        SearchConfig config = search_config();
        config.networks = {{ipv4(10, 0, 0, 201), c.prefix, "wlan0"}};
        s.start(config);
        s.run(6);
        if (c.prefix < 31) CHECK_EQ(s.notes.asked.erase(ipv4(10, 0, 0, 201) | ~0u >> c.prefix), 1u);  // the broadcast address
        CHECK_MSG(s.notes.asked.size() == c.count, "/%d: %d addresses asked", c.prefix, int(s.notes.asked.size()));
        for (const auto& [address, times] : s.notes.asked) CHECK(address >= c.first && address <= c.last && address != ipv4(10, 0, 0, 201));
    }
    Seeker off(5);
    SearchConfig config = search_config();
    config.networks = {{ipv4(10, 0, 0, 201), 24, "wlan0"}};
    config.one_by_one = false;
    off.start(config);
    off.run(4);
    off.notes.asked.erase(ipv4(10, 0, 0, 255));
    CHECK(off.notes.asked.empty());
    CHECK_EQ(off.notes.broadcasts, 4);
}

/// The port that the player has set in his coop.cfg, because the usual one was taken.
TEST(Search_AnotherPort) {
    QuietLog quiet;
    for (const bool deaf : {false, true}) {
        Seeker s(8);
        Node& usual = s.t.host(s.t.config("usual"));
        s.t.nodes.push_back(std::make_unique<Node>());
        Node& other = *s.t.nodes.back();
        auto socket = s.t.net.open(48000);
        other.address = socket->local();
        other.session = Session::host(std::move(socket), s.t.fresh(s.t.config("other")), other);
        if (deaf)
            for (Node* n : {&usual, &other}) s.t.net.set_deaf_to_broadcasts(n->address.address);
        SearchConfig c = search_config();
        c.networks = {{ipv4(10, 0, 0, 200), 24, "wlan0"}};
        s.start(c);
        s.run(4);
        CHECK(s.named("usual") && !s.named("other"));  // nobody can guess it
        c.ports.push_back(48000);
        s.start(c);
        REQUIRE(s.until(deaf ? 2.6 : 0.2, [&] { return s.search->hosts().size() == 2; }));
        CHECK(s.named("usual")->address == usual.address && s.named("other")->address == other.address);
    }
}

/// The list is opened while the headset still looks for its Wi-Fi, and later it gets into another one. 255.255.255.255
/// goes into a VPN; so only the new network's own broadcast finds a host, or the questions one by one if he
/// hears no broadcasts.
TEST(Search_TheNetworkComesLater) {
    QuietLog quiet;
    const LocalNetwork vpn{ipv4(10, 2, 0, 2), 32, "tun0"}, wifi{ipv4(10, 0, 0, 200), 24, "wlan0"}, other{ipv4(10, 0, 1, 77), 24, "wlan0"};
    for (const bool deaf : {false, true}) {
        Seeker s(9);
        Node& host = s.t.host(s.t.config("host"));
        if (deaf) s.t.net.set_deaf_to_broadcasts(host.address.address);
        SearchConfig c = search_config();
        c.networks = {vpn};
        s.start(c);
        s.t.net.set_behind_a_vpn(s.address.address);
        s.run(3);
        CHECK(s.search->hosts().empty());
        s.search->set_networks({});
        s.run(1);
        s.search->set_networks({wifi, vpn});
        const double there = s.t.net.now;
        REQUIRE_MSG(s.until(2.5, [&] { return s.search->hosts().size() == 1; }), "deaf %d: not found", int(deaf));
        if (!deaf) CHECK_MSG(s.t.net.now - there < 0.1, "asked only after %.1f s", s.t.net.now - there);

        // The same answer of the system again and again disturbs nothing; without a network the old one is kept.
        s.run(there + 2.5 - s.t.net.now);
        s.notes.asked.clear();
        for (int i = 0; i < 100; i++) {
            s.search->set_networks(i % 10 == 9 ? std::vector<LocalNetwork>() : std::vector<LocalNetwork>{wifi});
            s.run(0.1);
        }
        CHECK_EQ(s.notes.asked[ipv4(10, 0, 0, 150)].size(), 2u);  // every five seconds

        // Another network: its own neighbours, at once.
        s.notes.asked.clear();
        s.search->set_networks({other});
        s.run(2.1);
        CHECK(s.notes.asked.count(ipv4(10, 0, 0, 150)) == 0);
        CHECK(s.notes.asked[ipv4(10, 0, 1, 78)].size() == 1 && s.notes.asked[ipv4(10, 0, 1, 254)].size() == 1 && s.notes.asked.count(other.address) == 0);
    }
}

/// A host that is reached in two networks at once is one host.
TEST(Search_TwoAddressesOneHost) {
    Seeker s(6);
    auto wifi = s.t.net.open(kDefaultPort), vpn = s.t.net.open(kDefaultPort);
    s.start(search_config());
    bool wifi_works = true;
    std::array<u8, 300> memory;
    const auto answer = [&](SimSocket& socket, u32 lag) {
        size_t length;
        Endpoint from;
        while (socket.receive(memory, length, from)) {
            handshake::Question q;
            if (wire::open(Bytes(memory).first(length)) != wire::Kind::Message || !handshake::read(Bytes(memory).first(length).subspan(wire::kHeader), q)) continue;
            handshake::Answer a;
            a.mark = q.mark - lag;
            a.version = {0xC0, 200522, "1.0\n"};
            a.host = 99;
            a.name = "\x07 both\xE2\x80\xAE";
            std::array<u8, 300> out;
            Writer w = wire::begin(out, wire::Kind::Message);
            handshake::write(w, a);
            socket.send(wire::seal(out, w), from);
        }
    };
    const auto run = [&](double seconds, u32 lag = 0) {
        s.until(seconds, [&] {
            if (wifi_works) answer(*wifi, lag);
            answer(*vpn, lag);
            return false;
        });
    };
    run(3);
    REQUIRE(s.search->hosts().size() == 1u);
    CHECK(s.search->hosts()[0].address == wifi->local());
    CHECK(s.search->hosts()[0].name == "both" && s.search->hosts()[0].version == "1.0");  // cleaned, as all text of others
    CHECK_EQ(s.changes, 1);
    wifi_works = false;
    run(4);
    REQUIRE(s.search->hosts().size() == 1u);
    CHECK(s.search->hosts()[0].address == vpn->local());

    // Answers to questions that were never asked, or long ago, do not count.
    run(6, 10000);
    CHECK(s.search->hosts().empty());
    run(2, u32(-500));
    CHECK(s.search->hosts().empty());
}

/// Whoever knows a run by its key hears where it is played, and nobody else hears that there is one.
TEST(Search_ForARun) {
    QuietLog quiet;
    Seeker s(9);
    Node &his = s.t.host(s.t.config("his")), &another = s.t.host(s.t.config("another"));
    s.t.host(s.t.config("no run"));
    his.session->set_run(77);
    another.session->set_run(88);
    SearchConfig c = search_config();
    s.start(c);
    REQUIRE(s.until(0.3, [&] { return s.search->hosts().size() == 3; }));
    for (const FoundHost& h : s.search->hosts()) CHECK(h.run == RunThere::NotAsked);

    c.run = 77;
    s.start(c);
    REQUIRE(s.until(0.3, [&] { return s.search->hosts().size() == 3; }));
    CHECK(s.named("his")->run == RunThere::Here && s.named("another")->run == RunThere::Elsewhere && s.named("no run")->run == RunThere::Elsewhere);

    // He begins something else, and later he goes on with it.
    const int before = s.changes;
    his.session->set_run(0);
    s.run(1.5);
    CHECK(s.named("his")->run == RunThere::Elsewhere && s.changes == before + 1);
    his.session->set_run(77);
    s.run(1.5);
    CHECK(s.named("his")->run == RunThere::Here && s.changes == before + 2);
}

TEST(Search_SocketIsOpenedAgain) {
    QuietLog quiet;
    Seeker s(7);
    s.t.host();
    s.notes.down = true;
    s.start(search_config());
    CHECK(s.until(3, [&] { return s.search->hosts().size() == 1; }));
    CHECK_EQ(s.notes.reopened, 1);
}

}  // namespace
