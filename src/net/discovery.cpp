#include "net/discovery.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include "base/mutation.hpp"
#include "net/names.hpp"
#include "net/random.hpp"
#include "net/wire.hpp"

namespace coop::net {

namespace {
constexpr double kFirstSweep = 0.5;     // seconds: most hosts have answered the broadcast by then
constexpr int kWidest = 22;             // prefix of the largest network that is asked one by one as a whole
// Each address where nobody is costs the network a few broadcasts of the system (ARP), and for some seconds a
// place in the system's table of neighbours (1024 in Linux). So only so many are asked, and whoever has stood
// still does not catch up at once.
constexpr double kMostPerSecond = 200;
constexpr double kLongestStep = 0.25;
constexpr double kReopenEvery = 1;
constexpr double kOtherAddress = 2.5;   // seconds of silence until another address of a host is taken
}  // namespace

struct LanSearch::Impl {
    struct Entry {
        u64 host = 0;
        double seen_at = 0;
    };

    std::unique_ptr<DatagramSocket> socket;
    SearchConfig config;
    std::vector<FoundHost> hosts;
    std::vector<Entry> entries;       // one for each of hosts
    std::vector<u32> neighbours;      // the addresses that are asked one by one, nearest first …
    LocalNetwork swept;               // … in this network
    size_t next_neighbour = 0;
    u32 salt = u32(random_seed());
    double start = 0, now = 0;
    double next_ask = 0, next_reopen = 0;
    double sweeping = -kFirstSweep;   // seconds since this round of single questions has begun
    bool started = false, changed = false, down = false;

    Impl(std::unique_ptr<DatagramSocket> s, const SearchConfig& c) : socket(std::move(s)), config(c) { find_neighbours(); }

    void set_networks(std::vector<LocalNetwork> networks) {
        if (COOP_MUT("networks_never_change")) return;
        config.networks = std::move(networks);
        if (!find_neighbours() || !started) return;
        next_neighbour = 0;
        sweeping = 0;
        next_ask = now - start;
    }

    /// Of the first network. True if that is another one than before. While there is none the old ones stay: it
    /// may come back.
    bool find_neighbours() {
        if (!config.one_by_one || config.networks.empty()) return false;
        const LocalNetwork& first = config.networks.front();
        if (first.address == swept.address && first.prefix == swept.prefix) return false;
        swept = first;
        neighbours.clear();
        add_neighbours(first);
        return true;
    }

    void add_neighbours(const LocalNetwork& network) {
        const bool whole = network.prefix >= kWidest && !COOP_MUT("only_the_own_quarter");
        const int prefix = whole ? network.prefix : std::max(network.prefix, 24);
        if (prefix > 30) return;
        const u32 mask = ~0u << (32 - prefix);
        const u32 first = (network.address & mask) + 1, last = (network.address | ~mask) - 1;
        for (u32 a = first; a <= last; a++)
            if (a != network.address) neighbours.push_back(a);
        // The own /24 first.
        const auto order = [&](u32 a) { return std::pair((a ^ network.address) >> 8 != 0, a > network.address ? a - network.address : network.address - a); };
        std::sort(neighbours.begin(), neighbours.end(), [&](u32 a, u32 b) { return order(a) < order(b); });
    }

    void ask(const Endpoint& to) {
        // The mark is the time of the question: an answer needs no bookkeeping.
        handshake::Question q;
        q.mark = salt + u32((now - start) * 1000);
        q.run = config.run;
        std::array<u8, 64> memory;
        Writer w = wire::begin(memory, wire::Kind::Message);
        handshake::write(w, q);
        down |= socket->send(wire::seal(memory, w), to) == SendStatus::Down;
    }

    void ask_at_every_port(u32 address) {
        for (const u16 port : config.ports) {
            ask({address, port});
            if (COOP_MUT("only_the_first_port")) return;
        }
    }

    void ask_everybody() {
        ask_at_every_port(kBroadcast);  // some VPNs swallow this one …
        for (const LocalNetwork& n : config.networks)  // … but not those of the networks
            if (n.prefix > 0 && n.prefix < 31) ask_at_every_port(n.address | (~0u >> n.prefix));
        for (const Endpoint& e : config.also) ask(e);
        for (const FoundHost& h : hosts) ask(h.address);  // he may not hear broadcasts
    }

    void sweep(double passed) {
        sweeping += std::clamp(passed, 0.0, COOP_MUT("catches_up_at_once") ? 1e9 : kLongestStep);
        if (sweeping < 0 || neighbours.empty()) return;
        const double all = double(neighbours.size()), takes = std::max({config.sweep_seconds, all / kMostPerSecond, 0.001});
        const size_t due = std::min(neighbours.size(), size_t(all * sweeping / takes) + 1);
        for (; next_neighbour < due; next_neighbour++) ask_at_every_port(neighbours[next_neighbour]);
        if (next_neighbour == neighbours.size() && sweeping >= std::max(config.sweep_every, 2 * takes)) {
            sweeping = 0;
            next_neighbour = 0;
        }
    }

    void receive() {
        std::array<u8, 2048> memory;
        size_t length = 0;
        Endpoint from;
        for (int i = 0; i < 512 && socket->receive(memory, length, from); i++) {
            const Bytes datagram(memory.data(), length);
            handshake::Answer a;
            if (wire::open(datagram) != wire::Kind::Message || !handshake::read(datagram.subspan(wire::kHeader), a)) continue;
            const double age = (now - start) - double(a.mark - salt) / 1000;
            if ((age < -0.002 || age > config.forget_after) && !COOP_MUT("any_answer_counts")) continue;
            take(a, from, std::max(age, 0.0));
        }
    }

    void take(const handshake::Answer& a, const Endpoint& from, double round_trip) {
        size_t i = 0;
        while (i < entries.size() && entries[i].host != a.host) i++;
        if (i == entries.size() || COOP_MUT("hosts_twice")) {
            i = entries.size();
            entries.push_back({a.host, now});
            hosts.push_back({});
            hosts[i].address = from;
            hosts[i].round_trip = round_trip;
            changed = true;
        }
        FoundHost& h = hosts[i];
        if (h.address != from) {
            if (now - entries[i].seen_at < kOtherAddress) return;
            h.address = from;
            changed = true;
        }
        entries[i].seen_at = now;
        FoundHost fresh = h;
        fresh.name = clean_name(a.name);
        fresh.shapes = a.shapes;
        fresh.version = clean_version(a.version.text, handshake::kMaxVersion);
        fresh.game_build = a.version.game_build;
        fresh.players = a.players;
        fresh.max_players = a.max_players;
        fresh.compatible = a.version.compat == config.compat;
        fresh.has_room = a.has_room;
        fresh.run = a.run;
        changed |= fresh.called() != h.called() || fresh.version != h.version || fresh.game_build != h.game_build || fresh.players != h.players ||
                   fresh.max_players != h.max_players || fresh.compatible != h.compatible || fresh.has_room != h.has_room ||
                   fresh.run != h.run;
        fresh.round_trip = h.round_trip + (round_trip - h.round_trip) / 4;
        h = std::move(fresh);
    }

    bool update(double t) {
        if (!started) start = now = t;
        const double passed = t - now;
        started = true;
        now = t;
        changed = false;
        receive();
        for (size_t i = entries.size(); i-- > 0;) {
            if (now - entries[i].seen_at <= config.forget_after) continue;
            entries.erase(entries.begin() + std::ptrdiff_t(i));
            hosts.erase(hosts.begin() + std::ptrdiff_t(i));
            changed = true;
        }
        if (down && now - start >= next_reopen) {
            socket->reopen();
            next_reopen = now - start + kReopenEvery;
            down = false;
        }
        if (now - start >= next_ask) {
            next_ask = now - start + config.ask_every;
            ask_everybody();
        }
        sweep(passed);
        return changed;
    }
};

LanSearch::LanSearch(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
LanSearch::~LanSearch() = default;

std::unique_ptr<LanSearch> LanSearch::start(std::unique_ptr<DatagramSocket> socket, const SearchConfig& config) {
    if (!socket) return nullptr;
    return std::unique_ptr<LanSearch>(new LanSearch(std::make_unique<Impl>(std::move(socket), config)));
}

void LanSearch::set_networks(std::vector<LocalNetwork> networks) { impl_->set_networks(std::move(networks)); }
bool LanSearch::update(double now) { return impl_->update(now); }
std::span<const FoundHost> LanSearch::hosts() const { return impl_->hosts; }

}  // namespace coop::net
