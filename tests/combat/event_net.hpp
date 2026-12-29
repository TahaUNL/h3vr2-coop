// Events between a host and his guests over the real transport and the simulated bad network, carried as the registry
// does it (docs/REP-LAYER.md, "Events"): everything goes through the host, ordered ones in line, loose ones as soon as
// they are there and not when they are older than a second. On top of that every event can come twice, which the
// registry never does.
#pragma once

#include <array>
#include <memory>

#include "base/bytes.hpp"
#include "carrier.hpp"
#include "net/sim_network.hpp"
#include "net/transport.hpp"
#include "rep/interp.hpp"

namespace coop::combat {

class EventNet final : public Carrier {
public:
    /// `repeats`: chance that an event is handed over a second time, up to two seconds later.
    EventNet(int machines, u64 seed, const net::LinkQuality& quality, double repeats = 0)
        : machines_(machines), repeats_(repeats), random_(seed ^ 0x5EED), net_(seed) {
        net_.now = 100;
        net_.quality = quality;
        std::vector<net::Endpoint> at;
        for (int i = 0; i < machines; i++) {
            Node& n = nodes_[size_t(i)];
            n.owner = this;
            n.id = rep::PeerId(i);
            auto socket = net_.open();
            at.push_back(socket->local());
            n.transport = std::make_unique<net::Transport>(std::move(socket), net::TransportConfig{}, n);
        }
        for (int i = 1; i < machines; i++) {
            nodes_[0].line[size_t(i)] = nodes_[0].transport->open(at[size_t(i)], u32(100 + i), true);
            nodes_[size_t(i)].line[0] = nodes_[size_t(i)].transport->open(at[0], u32(100 + i), true);
        }
    }

    double now() const override { return net_.now; }
    double playback(rep::PeerId me, rep::PeerId of) const override { return nodes_[me].clock[of].playback().time; }
    bool network_tick(rep::PeerId) const override { return frame_ % 2 == 0; }
    i64 lost() const { return net_.counters().lost; }

    bool send(rep::PeerId from, rep::EntityId about, rep::EventKind kind, Bytes bytes, rep::Audience to, rep::Delivery how) override {
        using To = rep::Audience::To;
        if (to.to == To::Peer && (to.peer == from || to.peer >= machines_)) return false;
        std::vector<u8> m;
        Writer w{m};
        w.u8(from);
        w.u8(to.to == To::Peer ? to.peer : 0xFF);
        w.u8(u8(how));
        w.varint(about);
        w.u16(kind);
        w.f64(now());
        w.raw(bytes);
        if (from == rep::kHost) pass_on(m);
        else post(from, rep::kHost, how, m);
        return true;
    }

    void begin_frame(double dt) override {
        frame_++;
        net_.now += dt;
        for (int i = 0; i < machines_; i++) nodes_[size_t(i)].transport->receive(net_.now);
        for (int i = 0; i < machines_; i++)
            for (auto& c : nodes_[size_t(i)].clock) c.advance(net_.now);
        for (size_t i = 0; i < again_.size();) {
            if (again_[i].at > now()) {
                i++;
                continue;
            }
            const Again a = std::move(again_[i]);
            again_.erase(again_.begin() + std::ptrdiff_t(i));
            deliver(a.to, a.message);
        }
    }

    void end_frame() override {
        // The moving things, which the playback clocks follow.
        if (network_tick(0))
            for (int i = 0; i < machines_; i++) {
                Node& n = nodes_[size_t(i)];
                n.newest[size_t(i)] = now();
                std::vector<u8> m;
                Writer w{m};
                w.u8(0xFE);
                for (double t : n.newest) w.f64(t);
                for (net::Connection* line : n.line)
                    if (line) n.transport->send(*line, m, net::Delivery::Unreliable);
            }
        for (int i = 0; i < machines_; i++) nodes_[size_t(i)].transport->flush(net_.now);
    }

private:
    struct Node final : net::TransportListener {
        EventNet* owner = nullptr;
        rep::PeerId id = 0;
        std::unique_ptr<net::Transport> transport;
        std::array<net::Connection*, rep::kMaxPeers> line{};
        std::array<rep::PlaybackClock, rep::kMaxPeers> clock;
        std::array<double, rep::kMaxPeers> newest{};

        void on_open(net::Connection&) override {}
        void on_message(net::Connection&, net::Delivery, bool, Bytes b) override { owner->got(*this, b); }
        void on_silence(net::Connection&, bool) override {}
        void on_closed(net::Connection&, net::CloseCause, u8) override {}
        void on_datagram(const net::Endpoint&, Bytes) override {}
    };
    struct Again {
        double at;
        rep::PeerId to;
        std::vector<u8> message;
    };

    void post(rep::PeerId from, rep::PeerId to, rep::Delivery how, Bytes m) {
        Node& n = nodes_[from];
        n.transport->send(*n.line[to], m, how == rep::Delivery::Ordered ? net::Delivery::ReliableOrdered : net::Delivery::ReliableUnordered);
    }

    /// The host has something for one or for everybody but the sender.
    void pass_on(Bytes m) {
        const rep::PeerId from = m[0], to = m[1];
        for (int i = 0; i < machines_; i++) {
            const rep::PeerId peer = rep::PeerId(i);
            if (peer == from || (to != 0xFF && to != peer)) continue;
            if (peer == rep::kHost) hand_over(peer, m);
            else post(rep::kHost, peer, rep::Delivery(m[2]), m);
        }
    }

    void got(Node& n, Bytes m) {
        if (m[0] == 0xFE) {
            Reader r{m.subspan(1)};
            for (size_t i = 0; i < n.newest.size(); i++) {
                const double t = r.f64();
                if (i == n.id || t <= n.newest[i]) continue;
                n.newest[i] = t;
                n.clock[i].arrived(t, now());
            }
        } else if (n.id == rep::kHost) {
            pass_on(m);
        } else {
            hand_over(n.id, m);
        }
    }

    void hand_over(rep::PeerId to, Bytes m) {
        if (random_.chance(repeats_)) again_.push_back({now() + random_.between(0, 2), to, {m.begin(), m.end()}});
        deliver(to, m);
    }

    void deliver(rep::PeerId to, Bytes m) {
        Reader r{m};
        const rep::PeerId from = r.u8();
        r.u8();
        const auto how = rep::Delivery(r.u8());
        const auto about = rep::EntityId(r.varint());
        const rep::EventKind kind = r.u16();
        const double time = r.f64();
        if (how == rep::Delivery::Loose && now() - time > 1) return;
        on_event(to, about, kind, r.rest(), from, time);
    }

    int machines_;
    double repeats_;
    int frame_ = 0;
    net::Random random_;
    net::SimNetwork net_;  // before the transports, which hold its sockets
    std::array<Node, rep::kMaxPeers> nodes_;
    std::vector<Again> again_;
};

}  // namespace coop::combat
