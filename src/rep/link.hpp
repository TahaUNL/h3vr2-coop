// What the replication layer needs from the network: messages to and from a few peers around a host.
// SessionLink (session_link.hpp) is the real one, the tests have one in memory.
#pragma once

#include "rep/types.hpp"

namespace coop::rep {

enum class Channel : u8 {
    Ordered,     // arrives once, in the order of sending
    Unordered,   // arrives once, in any order
    Unreliable,  // arrives in any order, more than once, or never
};

/// Called only from inside Link::receive().
class LinkListener {
public:
    /// Host only: somebody is connected. A peer that comes back after on_left is a new one.
    virtual void on_joined(PeerId) = 0;
    /// Host only: gone for good. Nothing it has sent arrives after this.
    virtual void on_left(PeerId) = 0;
    /// Nothing has been heard from it for a while, or it is back. What is sent to it meanwhile on the
    /// reliable channels arrives later. A client is told this about the host only.
    virtual void on_silent(PeerId, bool silent) = 0;
    /// Client only: the session is over.
    virtual void on_ended() = 0;
    /// The bytes are valid during the call.
    virtual void on_message(PeerId from, Channel, Bytes) = 0;

protected:
    ~LinkListener() = default;
};

class Link {
public:
    /// This machine. It has joined before the replicator is made, and the id stays.
    virtual PeerId self() const = 0;
    /// The clock shared by all peers, in seconds, for the local time `now`.
    virtual double host_time(double now) const = 0;

    virtual void receive(double now, LinkListener& listener) = 0;
    /// Takes the message; flush() sends it. A client can reach the host only.
    virtual void send(PeerId to, Channel channel, Bytes message) = 0;
    virtual void flush(double now) = 0;

    /// Bytes of unreliable messages that `to` can be sent in the next flush.
    virtual size_t budget(PeerId to) = 0;
    virtual size_t max_unreliable() const = 0;
    /// More than kMaxOperation by 64 KB at least.
    virtual size_t max_reliable() const = 0;

    /// Ends the connection: the peer has sent something impossible. on_left or on_ended follows, but not
    /// from inside this call.
    virtual void drop(PeerId) = 0;

protected:
    ~Link() = default;
};

}  // namespace coop::rep
