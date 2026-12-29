// A star network in memory for the replication core: ordered messages come in order and late, loose ones in any
// order, unreliable ones twice or never. The same seed gives the same accidents.
#pragma once

#include <algorithm>
#include <memory>
#include <random>
#include <vector>

#include "rep/link.hpp"

namespace enemies_test {

using namespace coop;

struct Random {
    std::mt19937 r;
    explicit Random(u32 seed) : r(seed) {}
    u32 below(u32 n) { return n ? r() % n : 0; }
    double d(double lo, double hi) { return lo + (hi - lo) * (r() / 4294967296.0); }
    float f(float lo, float hi) { return float(d(double(lo), double(hi))); }
    bool chance(double p) { return r() / 4294967296.0 < p; }
};

struct Quality {
    double delay = 0.03, jitter = 0.03, loss = 0.05, twice = 0.02;
};

class Air {
public:
    explicit Air(u32 seed) : random_(seed) {}
    Quality quality;

    class End final : public rep::Link {
    public:
        rep::PeerId self() const override { return self_; }
        double host_time(double now) const override { return now; }
        void receive(double now, rep::LinkListener& listener) override {
            for (const Notice& n : take(notices_)) {
                if (n.what == Notice::Joined) listener.on_joined(n.peer);
                else if (n.what == Notice::Left) listener.on_left(n.peer);
                else listener.on_silent(n.peer, n.what == Notice::Silent);
            }
            std::vector<Letter> here;
            std::erase_if(coming_, [&](Letter& l) {
                if (l.at > now) return false;
                here.push_back(std::move(l));
                return true;
            });
            std::sort(here.begin(), here.end(), [](const Letter& a, const Letter& b) { return a.at != b.at ? a.at < b.at : a.order < b.order; });
            for (const Letter& l : here) {
                bytes_in += l.bytes.size();
                listener.on_message(l.from, l.channel, l.bytes);
            }
        }
        void send(rep::PeerId to, rep::Channel channel, Bytes message) override { air_->carry(*this, to, channel, message); }
        void flush(double now) override { now_ = now; }
        size_t budget(rep::PeerId) override { return budget_per_flush; }
        size_t max_unreliable() const override { return 1160; }
        size_t max_reliable() const override { return 1 << 20; }
        void drop(rep::PeerId p) override { dropped.push_back(p); }

        size_t budget_per_flush = 6000;
        size_t bytes_in = 0;
        std::vector<rep::PeerId> dropped;
        double now_ = 0;

    private:
        friend class Air;
        struct Notice {
            enum What { Joined, Left, Silent, Back } what;
            rep::PeerId peer;
        };
        struct Letter {
            double at;
            u64 order;
            rep::PeerId from;
            rep::Channel channel;
            std::vector<u8> bytes;
        };
        static std::vector<Notice> take(std::vector<Notice>& v) { return std::exchange(v, {}); }

        End(Air* air, rep::PeerId self) : air_(air), self_(self) {}
        Air* air_;
        rep::PeerId self_;
        std::vector<Notice> notices_;
        std::vector<Letter> coming_;
        double in_order_[rep::kMaxPeers] = {};
    };

    /// Peer 0 first.
    std::unique_ptr<End> connect(rep::PeerId p) {
        std::unique_ptr<End> end(new End(this, p));
        ends_[p] = end.get();
        if (p != rep::kHost) ends_[0]->notices_.push_back({End::Notice::Joined, p});
        return end;
    }
    void disconnect(rep::PeerId p) {
        std::erase_if(ends_[0]->coming_, [p](const auto& l) { return l.from == p; });
        ends_[0]->notices_.push_back({End::Notice::Left, p});
        ends_[0]->in_order_[p] = 0;
        ends_[p] = nullptr;
    }
    void silence(rep::PeerId p, bool on) { ends_[0]->notices_.push_back({on ? End::Notice::Silent : End::Notice::Back, p}); }
    double clock = 0;

private:
    void carry(End& from, rep::PeerId to, rep::Channel channel, Bytes message) {
        End* end = ends_[to];
        if (!end) return;
        int copies = 1;
        if (channel == rep::Channel::Unreliable) copies = random_.chance(quality.loss) ? 0 : random_.chance(quality.twice) ? 2 : 1;
        for (; copies > 0; copies--) {
            double at = clock + quality.delay + random_.d(0, quality.jitter);
            if (channel == rep::Channel::Ordered) at = end->in_order_[from.self_] = std::max(at, end->in_order_[from.self_]);
            end->coming_.push_back({at, order_++, from.self_, channel, std::vector<u8>(message.begin(), message.end())});
        }
    }

    Random random_;
    End* ends_[rep::kMaxPeers] = {};
    u64 order_ = 0;
};

}  // namespace enemies_test
