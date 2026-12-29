// A network in memory with bad manners: delays, jitter, loss (reliable messages arrive late, others not at
// all), outages. Everybody has a clock of his own.
#pragma once

#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <vector>

#include "rep/link.hpp"

namespace world_test {

using namespace coop;
using rep::PeerId;

struct Quality {
    double latency = 0.01, jitter = 0;  // seconds, one way
    double loss = 0;
};

class Net;

class End final : public rep::Link {
public:
    End(Net& net, PeerId self, double clock) : net_(net), self_(self), clock_(clock) {}

    PeerId self() const override { return self_; }
    double host_time(double now) const override { return now - clock_; }
    void receive(double now, rep::LinkListener& listener) override;
    void send(PeerId to, rep::Channel channel, Bytes message) override;
    void flush(double) override {}
    size_t budget(PeerId) override { return 20000; }
    size_t max_unreliable() const override { return 1200; }
    size_t max_reliable() const override { return rep::kMaxOperation + 100000; }
    void drop(PeerId) override { dropped++; }

    double clock() const { return clock_; }
    int dropped = 0;

private:
    friend class Net;
    struct Packet {
        double at;
        u64 order;
        PeerId from;
        rep::Channel channel;
        std::vector<u8> bytes;
    };
    struct Notice {
        double at;
        PeerId peer;
        enum What { Joined, Left, Silent, Back, Ended } what;
    };

    Net& net_;
    PeerId self_;
    double clock_;
    std::vector<Packet> coming_;
    std::vector<Notice> notices_;
    std::map<PeerId, double> last_ordered_;
};

class Net {
public:
    explicit Net(u32 seed) : random_(seed) {}

    double now = 0;  // everybody's clock is this plus his offset
    Quality quality;

    End& open(PeerId id, double clock = 0) {
        ends_[id] = std::make_unique<End>(*this, id, clock);
        if (id != rep::kHost) ends_[rep::kHost]->notices_.push_back({now, id, End::Notice::Joined});
        return *ends_[id];
    }
    /// The player is gone for good.
    void close(PeerId id) {
        End& host = *ends_[rep::kHost];
        std::erase_if(host.notices_, [&](const End::Notice& n) { return n.peer == id; });
        host.notices_.push_back({now, id, End::Notice::Left});
        std::erase_if(host.coming_, [&](const End::Packet& p) { return p.from == id; });
        host.last_ordered_.erase(id);
        outages_.erase(id);
        ends_[id]->notices_.push_back({now, rep::kHost, End::Notice::Ended});
        ends_[id]->coming_.clear();
        closed_[id] = std::move(ends_[id]);
        ends_[id].reset();
    }
    /// Nothing gets through to or from him for so long.
    void outage(PeerId id, double seconds) {
        outages_[id] = {now, now + seconds};
        // What is on its way arrives afterwards.
        for (auto& e : ends_)
            if (e)
                for (End::Packet& p : e->coming_)
                    if (p.from == id || e->self_ == id) {
                        p.at = std::max(p.at, now + seconds + quality.latency);
                        // Nothing that is sent later may overtake it.
                        if (p.channel == rep::Channel::Ordered) e->last_ordered_[p.from] = std::max(e->last_ordered_[p.from], p.at);
                    }
        if (seconds > 3) {
            End& host = *ends_[rep::kHost];
            host.notices_.push_back({now + 3, id, End::Notice::Silent});
            host.notices_.push_back({now + seconds, id, End::Notice::Back});
            ends_[id]->notices_.push_back({now + 3, rep::kHost, End::Notice::Silent});
            ends_[id]->notices_.push_back({now + seconds, rep::kHost, End::Notice::Back});
        }
    }
    double chance() { return std::uniform_real_distribution<double>(0, 1)(random_); }
    size_t in_flight() const {
        size_t n = 0;
        for (const auto& e : ends_)
            if (e)
                for (const End::Packet& p : e->coming_) n += p.channel != rep::Channel::Unreliable;
        return n;
    }

private:
    friend class End;
    struct Span {
        double from, to;
    };
    std::array<std::unique_ptr<End>, size_t(rep::kMaxPeers)> ends_;
    std::array<std::unique_ptr<End>, size_t(rep::kMaxPeers)> closed_;
    std::map<PeerId, Span> outages_;
    std::mt19937 random_;
    u64 order_ = 0;
};

inline void End::send(PeerId to, rep::Channel channel, Bytes message) {
    if (!net_.ends_[to] || net_.ends_[self_].get() != this) return;
    End& other = *net_.ends_[to];
    double at = net_.now + net_.quality.latency + net_.chance() * net_.quality.jitter;
    const PeerId client = self_ == rep::kHost ? to : self_;
    const auto out = net_.outages_.find(client);
    const bool cut = out != net_.outages_.end() && net_.now < out->second.to;
    if (channel == rep::Channel::Unreliable) {
        if (cut || net_.chance() < net_.quality.loss) return;
    } else {
        while (net_.chance() < net_.quality.loss) at += 2 * net_.quality.latency + 0.03;
        if (cut) at = std::max(at, out->second.to + net_.quality.latency);
        if (channel == rep::Channel::Ordered) {
            double& last = other.last_ordered_[self_];
            at = last = std::max(at, last + 1e-7);
        }
    }
    other.coming_.push_back({at, net_.order_++, self_, channel, {message.begin(), message.end()}});
}

inline void End::receive(double, rep::LinkListener& listener) {
    std::stable_sort(notices_.begin(), notices_.end(), [](const Notice& a, const Notice& b) { return a.at < b.at; });
    std::vector<Notice> due;
    std::erase_if(notices_, [&](const Notice& n) {
        if (n.at > net_.now) return false;
        due.push_back(n);
        return true;
    });
    for (const Notice& n : due) {
        if (n.what == Notice::Joined) listener.on_joined(n.peer);
        if (n.what == Notice::Left) listener.on_left(n.peer);
        if (n.what == Notice::Silent) listener.on_silent(n.peer, true);
        if (n.what == Notice::Back) listener.on_silent(n.peer, false);
        if (n.what == Notice::Ended) listener.on_ended();
    }
    std::vector<Packet> ready;
    std::erase_if(coming_, [&](Packet& p) {
        if (p.at > net_.now) return false;
        ready.push_back(std::move(p));
        return true;
    });
    std::sort(ready.begin(), ready.end(), [](const Packet& a, const Packet& b) { return a.at != b.at ? a.at < b.at : a.order < b.order; });
    for (const Packet& p : ready) listener.on_message(p.from, p.channel, p.bytes);
}

}  // namespace world_test
