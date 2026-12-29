// A network in memory, for the tests of the replication layer and of the features above it: delays, losses,
// repeats, wrong order, outages, all from a seed. Peer 0 is the host. The test moves `now`.
//
//   MemoryNet net(seed);
//   auto host = net.host();            auto guest = net.join(1);
//   Replicator::create(*host, …);      Replicator::create(*guest, …);
#pragma once

#include <algorithm>
#include <functional>
#include <memory>
#include <vector>

#include "net/random.hpp"
#include "rep/link.hpp"

namespace coop::rep {

/// The way between the host and one other, the same in both directions. Seconds, and shares of the messages.
struct Way {
    double latency = 0.02, jitter = 0;
    double loss = 0, repeat = 0;
    double late = 0, late_by = 0.3;  // some take much longer
};

class MemoryLink;

class MemoryNet {
public:
    explicit MemoryNet(u64 seed) : random_(seed) {}

    double now = 0;
    Way way[kMaxPeers];  // to and from that peer
    double rate[kMaxPeers] = {};  // unreliable bytes per second to him; 0: no limit
    size_t max_unreliable = 1160, max_reliable = 1 << 20;
    /// Sees every message when it is sent, can change it, and throws it away by returning false.
    std::function<bool(PeerId from, PeerId to, Channel, std::vector<u8>&)> tap;

    std::unique_ptr<MemoryLink> host();
    std::unique_ptr<MemoryLink> join(PeerId p);
    bool connected(PeerId p) const { return connected_[p]; }
    /// The connection is gone. The host hears it now or after `delay`, the other one now.
    void lose(PeerId p, double delay = 0) {
        if (!connected_[p]) return;
        connected_[p] = false;
        connection_[p]++;
        const auto unheard = [&](const Item& i) { return i.what == What::Joined && i.from == p; };
        if (std::erase_if(inbox_[kHost], unheard) == 0) put(kHost, What::Left, p, now + delay);
        put(p, What::Ended, kHost, now);
    }
    /// Nothing gets through for a while. What is reliable arrives afterwards.
    void outage(PeerId p, double seconds) {
        const double from = now, until = now + seconds;
        if (!connected_[p] || out_until_[p] > now) return;
        out_until_[p] = until;
        for (PeerId at : {kHost, p}) {
            auto& inbox = inbox_[at];
            std::erase_if(inbox, [&](const Item& i) {
                return i.what == What::Message && i.channel == Channel::Unreliable && peer(at, i) == p && i.at < until;
            });
            double& last = ordered_[at == kHost][p];
            for (Item& i : inbox) {
                if (i.what != What::Message || peer(at, i) != p) continue;
                i.at = std::max(i.at, until + (i.at - from) * 0.1);
                if (i.channel == Channel::Ordered) last = std::max(last, i.at);
            }
        }
        if (seconds <= kSilentAfter) return;
        put(kHost, What::Silent, p, from + kSilentAfter);
        put(p, What::Silent, kHost, from + kSilentAfter);
        put(kHost, What::Back, p, until);
        put(p, What::Back, kHost, until);
    }
    /// When the last outage is over.
    double restored() const { return *std::ranges::max_element(out_until_); }
    /// Keeps what is sent on this channel from now on, until release().
    void hold(PeerId from, PeerId to, Channel channel) { holds_.push_back({from, to, channel, {}}); }
    /// What was held back arrives at once, in the order of sending.
    void release() {
        for (Hold& h : holds_)
            for (auto& bytes : h.kept) put(h.to, What::Message, h.from, now, h.channel, std::move(bytes));
        holds_.clear();
    }
    /// Nothing is on its way, except frames: they never end.
    bool idle() const {
        const auto frame = [](const Item& i) { return i.what == What::Message && i.channel == Channel::Unreliable; };
        return std::ranges::all_of(inbox_, [&](const auto& inbox) { return std::ranges::all_of(inbox, frame); });
    }

private:
    friend class MemoryLink;
    static constexpr double kSilentAfter = 3;

    enum class What : u8 { Joined, Left, Ended, Silent, Back, Message };
    struct Item {
        double at;
        u64 order;
        What what;
        PeerId from;
        Channel channel;
        u32 connection;
        std::vector<u8> bytes;
    };
    struct Hold {
        PeerId from, to;
        Channel channel;
        std::vector<std::vector<u8>> kept;
    };

    static PeerId peer(PeerId at, const Item& i) { return at == kHost ? i.from : at; }
    void put(PeerId to, What what, PeerId from, double at, Channel channel = {}, std::vector<u8> bytes = {}) {
        inbox_[to].push_back({at, order_++, what, from, channel, connection_[to == kHost ? from : to], std::move(bytes)});
    }

    void send(PeerId from, PeerId to, Channel channel, Bytes message) {
        const PeerId p = from == kHost ? to : from;
        if (!connected_[p]) return;
        std::vector<u8> bytes(message.begin(), message.end());
        if (tap && !tap(from, to, channel, bytes)) return;
        for (Hold& h : holds_)
            if (h.from == from && h.to == to && h.channel == channel) return h.kept.push_back(std::move(bytes));

        const Way& w = way[p];
        const bool out = out_until_[p] > now;
        const auto delay = [&] {
            return w.latency + w.jitter * random_.unit() + (random_.chance(w.late) ? w.late_by * random_.unit() : 0);
        };
        if (channel == Channel::Unreliable) {
            purses_[from][to].bytes -= double(bytes.size());
            if (out) return;
            if (random_.chance(w.repeat)) put(to, What::Message, from, now + delay(), channel, bytes);
            if (!random_.chance(w.loss)) put(to, What::Message, from, now + delay(), channel, std::move(bytes));
            return;
        }
        double at = (out ? out_until_[p] : now) + delay();
        while (random_.chance(w.loss)) at += 2 * w.latency + 0.03;  // sent again
        if (channel == Channel::Ordered) {
            double& last = ordered_[to == kHost][p];
            last = at = std::max(at, last);
        }
        put(to, What::Message, from, at, channel, std::move(bytes));
    }

    /// What has come together since the last time, for a quarter of a second at most.
    size_t budget(PeerId from, PeerId to) {
        if (rate[to] <= 0) return 1 << 20;
        Purse& purse = purses_[from][to];
        purse.bytes = std::min(purse.bytes + (now - purse.at) * rate[to], std::max(rate[to] / 4, 2.0 * double(max_unreliable)));
        purse.at = now;
        return size_t(std::max(purse.bytes, 0.0));
    }

    void receive(PeerId self, LinkListener& listener) {
        while (true) {
            auto& inbox = inbox_[self];
            auto next = inbox.end();
            for (auto i = inbox.begin(); i != inbox.end(); ++i)
                if (i->at <= now && (next == inbox.end() || i->at < next->at || (i->at == next->at && i->order < next->order))) next = i;
            if (next == inbox.end()) return;
            Item item = std::move(*next);
            inbox.erase(next);
            const PeerId p = peer(self, item);
            if (item.what != What::Left && item.what != What::Ended && item.connection != connection_[p]) continue;
            switch (item.what) {
                case What::Joined: listener.on_joined(p); break;
                case What::Left: listener.on_left(p); break;
                case What::Ended: listener.on_ended(); break;
                case What::Silent: listener.on_silent(item.from, true); break;
                case What::Back: listener.on_silent(item.from, false); break;
                case What::Message: listener.on_message(item.from, item.channel, item.bytes); break;
            }
        }
    }

    net::Random random_;
    std::vector<Item> inbox_[kMaxPeers];
    std::vector<Hold> holds_;
    bool connected_[kMaxPeers] = {};
    u32 connection_[kMaxPeers] = {};
    double ordered_[2][kMaxPeers] = {};  // when the last ordered message arrives, from the host and to him
    double out_until_[kMaxPeers] = {};
    struct Purse {
        double bytes = 0, at = 0;
    } purses_[kMaxPeers][kMaxPeers];
    u64 order_ = 0;
};

class MemoryLink final : public Link {
public:
    MemoryLink(MemoryNet& net, PeerId self) : net_(net), self_(self) {}

    double clock_offset = 0;  // this machine's clock shows so much more than the net's
    double clock_error = 0;   // and it is wrong by this about the host's time

    PeerId self() const override { return self_; }
    double host_time(double now) const override { return now - clock_offset + clock_error; }
    void receive(double, LinkListener& listener) override { net_.receive(self_, listener); }
    void send(PeerId to, Channel channel, Bytes message) override { net_.send(self_, to, channel, message); }
    void flush(double) override {}
    size_t budget(PeerId to) override { return net_.budget(self_, to); }
    size_t max_unreliable() const override { return net_.max_unreliable; }
    size_t max_reliable() const override { return net_.max_reliable; }
    void drop(PeerId p) override {
        drops++;
        if (const PeerId other = self_ == kHost ? p : self_; net_.connected(other)) net_.lose(other);
    }

    int drops = 0;

private:
    MemoryNet& net_;
    PeerId self_;
};

inline std::unique_ptr<MemoryLink> MemoryNet::host() { return std::make_unique<MemoryLink>(*this, kHost); }

inline std::unique_ptr<MemoryLink> MemoryNet::join(PeerId p) {
    lose(p);
    for (Item& i : inbox_[kHost])
        if (i.what == What::Left && i.from == p) i.at = now;
    connected_[p] = true;
    connection_[p]++;
    inbox_[p].clear();
    out_until_[p] = 0;
    ordered_[0][p] = ordered_[1][p] = 0;
    put(kHost, What::Joined, p, now);
    return std::make_unique<MemoryLink>(*this, p);
}

}  // namespace coop::rep
