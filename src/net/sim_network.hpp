// A bad network in memory, for tests. The same seed and the same traffic give the same losses and
// delays every time. The caller moves the time (`now`); sockets must not outlive their network.
#pragma once

#include <map>

#include "net/random.hpp"
#include "net/socket.hpp"

namespace coop::net {

/// What happens to datagrams on their way. Chances are per datagram, times in seconds, one way.
struct LinkQuality {
    double min_latency = 0.01, max_latency = 0.01;  // the difference is jitter
    double loss = 0;
    double duplicate = 0;
    double late = 0, late_by = 0.1;  // some arrive much later than those sent after them
    double damage = 0;               // one bit is flipped
    double burst = 0, burst_end = 0.2, burst_loss = 1;  // runs of losses: chance to begin, to end, loss inside
};

/// A connection with limited speed and a queue in front of it.
struct Pipe {
    double bytes_per_second = 0;  // 0: no limit
    double queue_seconds = 0.2;   // what would have to wait longer is dropped
};

class SimSocket;

class SimNetwork {
public:
    explicit SimNetwork(u64 seed) : random_(seed) {}
    ~SimNetwork();
    SimNetwork(const SimNetwork&) = delete;
    SimNetwork& operator=(const SimNetwork&) = delete;

    double now = 0;
    LinkQuality quality;

    /// A socket on a new machine with the next address 10.0.0.x. Port 0: the next free one.
    std::unique_ptr<SimSocket> open(u16 port = 0);
    /// A socket on the machine with this address.
    std::unique_ptr<SimSocket> open_at(const Endpoint& at);

    // One machine, by address.
    void set_quality(u32 address, const LinkQuality& quality);  // replaces `quality` for what it sends and gets
    void set_uplink(u32 address, const Pipe& pipe) { machine(address).up.pipe = pipe; }
    void set_downlink(u32 address, const Pipe& pipe) { machine(address).down.pipe = pipe; }
    /// Datagrams from and to it vanish without a word.
    void cut(u32 address, bool outgoing, bool incoming);
    /// It has no network and knows it: sending reports Down. With `kills_sockets` its sockets stay
    /// dead afterwards until they are opened again.
    void set_offline(u32 address, bool offline, bool kills_sockets = false);
    /// Its system throws broadcasts away, as some headsets and phones do.
    void set_deaf_to_broadcasts(u32 address) { machine(address).deaf_to_broadcasts = true; }
    /// A VPN on it swallows what it sends to 255.255.255.255. A broadcast to its own network goes out.
    void set_behind_a_vpn(u32 address) { machine(address).behind_a_vpn = true; }
    /// It gets another address; what is on its way to the old one is lost.
    void move(u32 from, u32 to);

    struct Counters {
        i64 sent = 0, lost = 0, duplicated = 0, damaged = 0;
        i64 overflowed = 0;  // too long a queue in front of a pipe
        i64 unread = 0;      // the receiver's system had no room for more
    };
    const Counters& counters() const { return counters_; }
    /// Bytes that went into the uplink, and the longest time one of them waited there.
    double uplink_bytes(u32 address) { return machine(address).up.bytes; }
    double worst_uplink_wait(u32 address) { return machine(address).up.worst_wait; }
    void forget_worst_waits();

private:
    friend class SimSocket;

    struct Queue {
        Pipe pipe;
        double free_at = 0, worst_wait = 0, bytes = 0;
        /// When the last byte is through, for something that arrives at `at`; negative if it is dropped.
        double pass(double at, size_t size);
    };
    struct Machine {
        Queue up, down;
        std::optional<LinkQuality> quality;
        bool cut_out = false, cut_in = false, offline = false, in_burst = false, deaf_to_broadcasts = false, behind_a_vpn = false;
    };
    struct Datagram {
        double at;
        u64 order;
        Endpoint from;
        std::vector<u8> bytes;
    };

    Machine& machine(u32 address) { return machines_[address]; }
    SimSocket* socket_at(const Endpoint& at);
    void send(SimSocket& from, Bytes datagram, const Endpoint& to);
    void carry(SimSocket& from, Bytes datagram, SimSocket& to);
    std::vector<u8> spare_buffer();

    Random random_;
    Counters counters_;
    std::map<u32, Machine> machines_;
    std::vector<SimSocket*> sockets_;
    std::vector<std::vector<u8>> spare_;
    u64 order_ = 0;
    u32 next_address_ = ipv4(10, 0, 0, 1);
    u16 next_port_ = 50000;
};

class SimSocket final : public DatagramSocket {
public:
    ~SimSocket() override;
    Endpoint local() const override { return local_; }
    bool receive(std::span<u8> into, size_t& length, Endpoint& from) override;
    SendStatus send(Bytes datagram, const Endpoint& to) override;
    bool reopen() override;

    /// How often reopen() was called with success.
    int reopened = 0;
    /// The next reopen() gets another port.
    bool new_port_on_reopen = false;

private:
    friend class SimNetwork;
    SimSocket(SimNetwork* network, const Endpoint& at) : network_(network), local_(at) {}
    void arrive();

    SimNetwork* network_;
    Endpoint local_;
    bool dead_ = false;
    std::vector<SimNetwork::Datagram> coming_;  // heap, the earliest on top
    std::vector<SimNetwork::Datagram> waiting_;  // arrived, not yet read; first in, first out
    size_t next_waiting_ = 0;
    size_t waiting_cost_ = 0;
};

}  // namespace coop::net
