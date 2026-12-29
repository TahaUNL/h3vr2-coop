// The replication layer over a session of the network layer.
//
//   SessionLink link(session);                       // hosting, or let in by the host
//   auto registry = Replicator::create(link, listener, kinds);
//   every frame: registry->receive(now); …; registry->flush(now);    // both go on to the session
//
// The listener that the session was made with passes everything on to the link from then on.
#pragma once

#include "base/log.hpp"
#include "net/session.hpp"
#include "rep/link.hpp"

namespace coop::rep {

class SessionLink final : public Link, public net::SessionListener {
public:
    explicit SessionLink(net::Session& session) : session_(session) {}

    PeerId self() const override { return session_.local_id(); }
    double host_time(double now) const override { return session_.host_time(now); }
    void receive(double now, LinkListener& listener) override {
        listener_ = &listener;
        session_.receive(now);
        listener_ = nullptr;
    }
    void send(PeerId to, Channel channel, Bytes message) override {
        constexpr net::Delivery how[] = {net::Delivery::ReliableOrdered, net::Delivery::ReliableUnordered, net::Delivery::Unreliable};
        // A full queue ends the connection, and that will be heard. This would be a mistake in this layer.
        if (session_.send(to, message, how[int(channel)]) == net::SendResult::TooLarge) COOP_ERROR("rep: a message of %zu bytes is too large", message.size());
    }
    void flush(double now) override { session_.flush(now); }
    size_t budget(PeerId to) override { return session_.send_budget(to); }
    size_t max_unreliable() const override { return net::kMaxUnreliable; }
    size_t max_reliable() const override { return net::TransportConfig{}.max_message; }
    void drop(PeerId p) override { session_.drop(p); }

    // A client hears about the others from the host, in order with everything else.
    void on_peer_joined(const net::Peer& p) override {
        if (listener_ && session_.is_host()) listener_->on_joined(p.id);
    }
    void on_peer_left(const net::Peer& p, net::LeaveReason) override {
        if (listener_ && session_.is_host()) listener_->on_left(p.id);
    }
    void on_peer_silent(const net::Peer& p) override {
        if (listener_ && (session_.is_host() || p.id == kHost)) listener_->on_silent(p.id, p.silent);
    }
    void on_message(net::PeerId from, net::Delivery how, Bytes message) override {
        if (!listener_) return;
        const bool ordered = how == net::Delivery::ReliableOrdered, unordered = how == net::Delivery::ReliableUnordered;
        listener_->on_message(from, ordered ? Channel::Ordered : unordered ? Channel::Unordered : Channel::Unreliable, message);
    }
    void on_ended(net::EndReason) override {
        if (listener_) listener_->on_ended();
    }

private:
    static_assert(kHost == net::kHostPeer && kMaxPeers == net::kMaxPlayers);
    static_assert(kMaxOperation + 64 * 1024 <= net::TransportConfig{}.max_message);

    net::Session& session_;
    LinkListener* listener_ = nullptr;  // during receive()
};

}  // namespace coop::rep
