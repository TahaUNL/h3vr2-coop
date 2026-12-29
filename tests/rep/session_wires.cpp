// The machines of a random game connected by real sessions over a simulated network.
#include <stdexcept>

#include "game.hpp"
#include "net/sim_network.hpp"
#include "rep/session_link.hpp"
#include "testing.hpp"

namespace coop::rep {

namespace {

/// Passes everything on as soon as there is a link.
struct Ear final : net::SessionListener {
    SessionLink* link = nullptr;
    void on_peer_joined(const net::Peer& p) override { if (link) link->on_peer_joined(p); }
    void on_peer_left(const net::Peer& p, net::LeaveReason r) override { if (link) link->on_peer_left(p, r); }
    void on_peer_silent(const net::Peer& p) override { if (link) link->on_peer_silent(p); }
    void on_message(net::PeerId from, net::Delivery d, Bytes b) override { if (link) link->on_message(from, d, b); }
    void on_ended(net::EndReason r) override { if (link) link->on_ended(r); }
};

class SessionWires final : public Wires {
public:
    explicit SessionWires(const Setup& s) : setup_(s), net_(mix64(s.seed ^ 0x4E)), random_(mix64(s.seed ^ 0x4C)) {
        for (int p = 0; p < s.players; p++) {
            Node& n = nodes_[p];
            n.offset = p == 0 ? 0 : random_.between(-50, 1000);
            n.address = net::ipv4(10, 0, 0, u8(p + 1));
            if (p > 0) net_.set_quality(n.address, quality(s.ways[p]));
            if (s.rate[p] > 0) net_.set_uplink(n.address, {40000 + s.rate[p], 0.3});
        }
        Node& host = nodes_[0];
        host.session = net::Session::host(net_.open_at({host.address, net::kDefaultPort}), config(0), host.ear);
        connect(host);
    }

    void at(double now) override {
        net_.now = now;
        for (int p = 0; p < setup_.players; p++) {
            Node& n = nodes_[p];
            if (n.out && now >= n.out_until) net_.cut(n.address, n.out = false, false);
            n.known |= nodes_[0].session->find(PeerId(p)) != nullptr;
        }
    }
    void join(PeerId p) override {
        nodes_[p].wants = true;
        nodes_[p].link.reset();
        nodes_[p].ear.link = nullptr;
        nodes_[p].session.reset();
    }
    Link* link(PeerId p) override {
        Node& n = nodes_[p];
        if (n.link) return n.link.get();
        // Not before the host has let him in for good. The first message to him comes later than that.
        if (n.session && nodes_[0].session->find(p) && n.session->state() == net::SessionState::Active) {
            if (n.session->local_id() != p) throw std::runtime_error("a machine has got another number");
            n.wants = false;
            connect(n);
            return n.link.get();
        }
        // One after the other for the first time, so that each gets the number that he has here.
        if (n.wants && !n.session && nodes_[p - 1].known)
            n.session = net::Session::join(net_.open_at({n.address, u16(41000 + n.attempts++)}), {nodes_[0].address, net::kDefaultPort}, config(p), n.ear);
        if (!n.session) return nullptr;
        n.session->receive(net_.now + n.offset);
        n.session->flush(net_.now + n.offset);
        if (n.session->state() == net::SessionState::Ended) n.session.reset();  // tries again
        return nullptr;
    }
    void lose(PeerId p) override {
        if (random_.chance(0.5))
            nodes_[0].session->drop(p);
        else if (nodes_[p].session)
            nodes_[p].session->drop(kHost);
    }
    void outage(PeerId p, double seconds) override {
        Node& n = nodes_[p];
        if (n.out) return;
        n.out = true;
        n.out_until = net_.now + seconds;
        net_.cut(n.address, true, true);
    }
    double calm() override {
        double until = 0;
        for (int p = 1; p < setup_.players; p++) {
            net_.set_quality(nodes_[p].address, {.min_latency = setup_.ways[p].latency, .max_latency = setup_.ways[p].latency});
            if (nodes_[p].out) until = std::max(until, nodes_[p].out_until);
        }
        return until;
    }
    bool idle() const override {
        for (int p = 1; p < setup_.players; p++) {
            const auto& s = nodes_[p].session;
            if (!s || s->state() != net::SessionState::Active) continue;
            if (s->queued(kHost) > 0 || nodes_[0].session->queued(PeerId(p)) > 0) return false;
        }
        return true;
    }
    double clock(PeerId p, double now) const override { return now + nodes_[p].offset; }
    void stands_still(PeerId p, double seconds) override { nodes_[p].offset -= seconds; }
    double clock_error() const override { return 2; }  // when the first answer of the host has come late
    double sent(PeerId p) override { return net_.uplink_bytes(nodes_[p].address); }

private:
    struct Node {
        u32 address = 0;
        double offset = 0;
        Ear ear;
        std::unique_ptr<net::Session> session;
        std::unique_ptr<SessionLink> link;
        bool wants = false, known = false, out = false;
        double out_until = 0;
        int attempts = 0;
    };

    static net::LinkQuality quality(const Way& w) {
        return {.min_latency = w.latency, .max_latency = w.latency + w.jitter, .loss = w.loss, .duplicate = w.repeat, .late = w.late, .late_by = w.late_by};
    }
    net::SessionConfig config(int p) {
        net::SessionConfig c;
        c.me.name = testing::format("machine %d", p);
        c.me.install_id = u64(100 + p);
        c.seed = mix64(setup_.seed ^ u64(p) << 32 ^ ++sessions_);
        return c;
    }
    static void connect(Node& n) {
        n.link = std::make_unique<SessionLink>(*n.session);
        n.ear.link = n.link.get();
    }

    const Setup& setup_;
    net::SimNetwork net_;
    net::Random random_;
    u64 sessions_ = 0;
    Node nodes_[kMaxPeers];
};

}  // namespace

std::unique_ptr<Wires> session_wires(const Setup& setup) { return std::make_unique<SessionWires>(setup); }

}  // namespace coop::rep
