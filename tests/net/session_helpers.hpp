// One player for the tests of the session: records what his session tells him, runs on his own clock,
// can stand still.
#pragma once

#include <string>

#include "helpers.hpp"
#include "net/session.hpp"

namespace coop::net {

struct Told {
    PeerId from;
    Delivery delivery;
    std::vector<u8> data;
};

struct Leaving {
    PeerId id;
    LeaveReason reason;
    friend bool operator==(const Leaving&, const Leaving&) = default;
};
struct Silence {
    PeerId id;
    bool silent;
    friend bool operator==(const Silence&, const Silence&) = default;
};

struct Renaming {
    PeerId id;
    std::string before, name;
    letters::Shapes shapes_before = letters::Shapes::Unsaid, shapes = letters::Shapes::Unsaid;
    friend bool operator==(const Renaming&, const Renaming&) = default;
};

class Node : public SessionListener {
public:
    std::unique_ptr<Session> session;
    Endpoint address;
    double clock_offset = 0;  // his clock shows this much more than the network's
    bool still = false;

    int joined = 0;
    std::vector<Peer> joins;
    std::vector<Leaving> leaves;
    std::vector<Silence> silences;
    std::vector<Renaming> renamings;
    std::vector<TurnedAway> turned_away;
    std::vector<Told> messages;
    std::vector<EndReason> ends;

    void on_joined() override { joined++; }
    void on_peer_joined(const Peer& p) override { joins.push_back(p); }
    void on_peer_left(const Peer& p, LeaveReason r) override { leaves.push_back({p.id, r}); }
    void on_peer_silent(const Peer& p) override { silences.push_back({p.id, p.silent}); }
    void on_peer_renamed(const Peer& p, const letters::Name& before) override { renamings.push_back({p.id, before.text, p.name, before.shapes, p.shapes}); }
    void on_turned_away(const TurnedAway& who) override { turned_away.push_back(who); }
    void on_message(PeerId from, Delivery d, Bytes b) override { messages.push_back({from, d, {b.begin(), b.end()}}); }
    void on_ended(EndReason r) override { ends.push_back(r); }

    void frame(double network_time) {
        if (still || !session) return;
        session->receive(network_time + clock_offset);
        session->flush(network_time + clock_offset);
    }
    std::vector<int> numbers() const {
        std::vector<int> out;
        for (const Peer& p : session->peers()) out.push_back(p.id);
        return out;
    }
    std::string name_of(PeerId id) const {
        const Peer* p = session->find(id);
        return p ? p->name : "?";
    }
    /// Everybody in his list, by number.
    std::string names() const {
        std::string out;
        for (const Peer& p : session->peers()) out += (out.empty() ? "" : ", ") + p.name;
        return out;
    }
    /// … and whose shapes are said of each name.
    std::string shapes() const {
        std::string out;
        for (const Peer& p : session->peers()) out += (p.id ? ", " : "") + std::string(p.shapes == letters::Shapes::Unsaid ? "-" : letters::word_for(p.shapes));
        return out;
    }
    bool active() const { return session && session->state() == SessionState::Active; }
    bool ended() const { return session && session->state() == SessionState::Ended; }
};

/// A network with a host and others who join.
struct Table {
    SimNetwork net;
    std::vector<std::unique_ptr<Node>> nodes;  // the host first
    u64 next_seed = 1000;

    explicit Table(u64 seed) : net(seed) {}

    SessionConfig config(const std::string& name, u64 install_id = 0) {
        SessionConfig c;
        c.me.name = name;
        c.me.version = "1.0";
        c.me.game_build = 200522;
        c.me.compat = 0xC0;
        c.me.install_id = install_id;
        return c;
    }
    SessionConfig fresh(SessionConfig c) {
        c.seed = next_seed++;
        return c;
    }
    Node& host(const SessionConfig& c) {
        nodes.insert(nodes.begin(), std::make_unique<Node>());
        Node& n = *nodes.front();
        auto socket = net.open(kDefaultPort);
        n.address = socket->local();
        n.session = Session::host(std::move(socket), fresh(c), n);
        return n;
    }
    Node& host() { return host(config("host")); }
    Node& join(const SessionConfig& c) {
        nodes.push_back(std::make_unique<Node>());
        join_again(*nodes.back(), c);
        return *nodes.back();
    }
    Node& join(const std::string& name) { return join(config(name)); }
    /// A new attempt of the same player, from a new port of the same machine.
    void join_again(Node& n, const SessionConfig& c, const Endpoint* host_address = nullptr) {
        const Endpoint to = host_address ? *host_address : nodes.front()->address;
        n.session.reset();
        auto socket = n.address.address != 0 ? net.open_at({n.address.address, u16(n.address.port + 1)}) : net.open();
        n.address = socket->local();
        n.session = Session::join(std::move(socket), to, fresh(c), n);
        CHECK(n.session != nullptr);
    }
    void tick() {
        net.now += 0.01;
        for (auto& n : nodes) n->frame(net.now);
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
    bool everybody_has(int players, double seconds) {
        return until(seconds, [&] {
            return std::all_of(nodes.begin(), nodes.end(), [&](auto& n) { return n->active() && n->session->peers().size() == size_t(players); });
        });
    }
};

inline std::vector<int> numbers_told(const Node& n, Delivery delivery) {
    std::vector<int> out;
    for (const Told& t : n.messages)
        if (t.delivery == delivery) out.push_back(number_of(t.data));
    return out;
}

}  // namespace coop::net
