// Connections over one datagram socket: four ways of delivery, acknowledgements, resends, pacing,
// signs of life. Knows nothing about players; the session (session.hpp) is its only user.
//
// A connection is known by a token that both sides are given by the session, not by its address: a
// machine that changes its address keeps its connections. Time spent between two calls counts at most
// kLongestStep, so a machine that stood still does not blame the others for the silence.
#pragma once

#include <memory>
#include <span>
#include <vector>

#include "base/bytes.hpp"
#include "net/packet_log.hpp"
#include "net/random.hpp"
#include "net/rate_control.hpp"
#include "net/reliable.hpp"
#include "net/socket.hpp"
#include "net/types.hpp"
#include "net/wire.hpp"

namespace coop::net {

enum class CloseCause : u8 {
    Remote,     // the other side closed it; its code says why
    Forgotten,  // the other side does not know the connection (it gave up, or was restarted)
    Lost,       // silent for too long
    Overrun,    // too much is waiting for it
    BadData,    // it sent something impossible
};

class Connection {
public:
    enum class State : u8 {
        Expected,  // nothing has come from the other side yet
        Open,
        Closing,  // reliable messages are still on their way out
        Leaving,  // says goodbye
        Closed,
    };

    Connection(u32 token, const Endpoint& remote, bool mute, const RateLimits& rate)
        : token_(token), remote_(remote), mute_(mute), rate_(rate) {}

    State state() const { return state_; }
    u32 token() const { return token_; }
    const Endpoint& remote() const { return remote_; }
    bool silent() const { return silent_; }
    double silence() const { return silence_; }
    /// Bytes of unreliable messages that the next flush sends without delay to anybody.
    size_t live_budget() const;
    size_t queued() const { return queued_; }
    LinkStats stats() const;
    /// The other side knows how long this side will be silent.
    bool notice_arrived() const { return notice_state_ != Notice::Unconfirmed; }

    void* user = nullptr;

private:
    friend class Transport;

    struct Meter {
        double seconds = 0, bytes_out = 0, bytes_in = 0;
        double arrived = 0, lost = 0;          // of what was sent
        double expected_in = 0, got_in = 0;    // of what the other side sent
    };

    u32 token_;
    Endpoint remote_;
    State state_ = State::Expected;
    bool mute_;  // the other side does not know the token yet: wait until it speaks
    BlockPool pool_;

    // out
    SentPackets sent_;
    u64 next_packet_ = 1;
    u64 oldest_flying_ = 1;    // no packet older than this is in flight
    u64 largest_arrived_ = 0;
    u64 trusted_from_ = 1;     // older packets say nothing about the path: one side stood still
    double in_flight_ = 0;     // bytes …
    double bulk_in_flight_ = 0;  // … and those of reliable units among them
    double last_sent_at_ = -1e9, last_asking_at_ = -1e9;  // any packet; one that wants an answer
    std::vector<u8> live_;     // unreliable messages, already as chunks
    std::vector<u16> live_sizes_;
    SendQueue queues_[2];      // ordered, unordered
    size_t queued_ = 0;
    u8 turn_ = 0;
    int probes_ = 0;           // in a row without an answer
    bool overrun_ = false;

    // in
    ReceivedPackets received_;
    u64 newest_sequenced_ = 0;
    OrderedReceiver ordered_;
    UnorderedReceiver unordered_;
    int ack_due_ = 0;          // packets that want an answer
    double ack_due_since_ = 0;
    double newest_since_ = 0;  // the newest packet may have been waiting to be read since then

    // the path
    RateControl rate_;
    double round_trip_ = 0, deviation_ = 0;  // with the waiting for frames; 0: not measured
    double path_ = 0;                        // without
    Meter meter_, last_;       // this second; the ones before, fading
    LinkStats totals_;

    // signs of life
    double silence_ = 0;
    double excused_ = 0;       // of that: while nothing could be sent to it, for want of a network here
    bool cut_off_ = false;     // the last datagram to it has found none
    bool silent_ = false;
    double allowed_silence_ = 0;  // announced by the other side
    u16 remote_notice_ = 0;
    enum class Notice : u8 { None, Unconfirmed, Confirmed } notice_state_ = Notice::None;
    u16 notice_ = 0;
    u32 notice_seconds_ = 0;

    // closing
    u8 code_ = 0;
    double close_by_ = 0;
    int goodbyes_ = 0;
};

/// Called only from inside receive(). It may send, open and close, but not destroy the transport.
class TransportListener {
public:
    /// The first datagram of the other side: the connection is open.
    virtual void on_open(Connection&) = 0;
    /// `control` as it was given to send(). The bytes are valid during the call.
    virtual void on_message(Connection&, Delivery, bool control, Bytes) = 0;
    virtual void on_silence(Connection&, bool silent) = 0;
    /// Not called for connections that this side closed. The connection is destroyed in the next receive().
    virtual void on_closed(Connection&, CloseCause, u8 code) = 0;
    /// A message outside of any connection.
    virtual void on_datagram(const Endpoint& from, Bytes) = 0;

protected:
    ~TransportListener() = default;
};

class Transport {
public:
    static constexpr double kLongestStep = 0.25;

    Transport(std::unique_ptr<DatagramSocket> socket, const TransportConfig& config, TransportListener& listener);
    /// Tells the others, as well as that works without waiting.
    ~Transport();
    Transport(const Transport&) = delete;
    Transport& operator=(const Transport&) = delete;

    /// `known_to_remote`: the other side expects this token already. Null if the token was used before:
    /// datagrams of the old connection could still come.
    Connection* open(const Endpoint& remote, u32 token, bool known_to_remote);
    /// Takes the message; flush() sends it.
    SendResult send(Connection& connection, Bytes message, Delivery delivery, bool control = false);
    /// The other side learns the code (not 0). The reliable messages already taken still go out before,
    /// unless `now`.
    void close(Connection& connection, u8 code, bool now = false);
    /// For a program that is about to end: one goodbye to everybody who is being closed, whatever still waits
    /// to be sent. Called a few times with a little time in between, it gets past a short gap.
    void hurry_goodbyes();
    /// Sends a message outside of any connection, at once. At most kMaxOutside bytes.
    void send_outside(const Endpoint& to, Bytes message);
    static constexpr size_t kMaxOutside = wire::kMaxDatagram - wire::kHeader;

    /// Tells everybody that nothing may be heard from this side for so long. Goes out at once and with
    /// every datagram until it is confirmed. 0 takes it back.
    void announce_silence(double seconds);
    /// Where a silent peer may be besides: what goes out to him goes to one of these too, in turn. For a machine with one connection.
    void look_also_at(std::vector<Endpoint> addresses) { also_at_ = std::move(addresses); }

    void receive(double now);
    void flush(double now);

    std::span<const std::unique_ptr<Connection>> connections() const { return connections_; }
    Endpoint local() const { return socket_->local(); }
    /// Seconds in which this machine did not stand still. Every timer runs on it.
    double clock() const { return clock_; }
    /// The socket does not take anything, for want of a network.
    bool offline() const { return down_since_ >= 0; }
    /// What a machine hears that still writes to a connection that is over or was never there, unless it was told another reason. 0: that nobody knows it.
    void last_word(u8 code) { last_word_ = code; }
    /// Says it at once to somebody who asks for a connection with this token.
    void send_last_word(const Endpoint& to, u32 token) { send_closed(to, token); }

private:
    struct Ended {
        u32 token = 0;
        u8 code = 0;
    };

    void advance(double now);

    // in
    void handle_datagram(const Endpoint& from, Bytes datagram);
    void handle_connected(const Endpoint& from, Bytes datagram);
    void sign_of_life(Connection& c);
    void read_chunks(Connection& c, u64 number, Reader& r);
    bool read_message(Connection& c, u64 number, u8 head, Reader& r);
    bool read_ack(Connection& c, Reader& r);
    void arrived(Connection& c, SentPacket& p);
    void lost(Connection& c, SentPacket& p);
    void measured(Connection& c, double round_trip, double waited);
    void find_lost(Connection& c);
    void check_silence();
    void finish(Connection& c, CloseCause cause, u8 code);
    void remove(Connection& c);

    // out
    void flush_live(Connection& c);
    void flush_rest(Connection& c);
    void send_units(Connection& c, bool only_into_open_packet);
    void write_unit(Connection& c, u8 queue, u64 sequence);
    void probe(Connection& c);
    void begin_empty_packet(Connection& c);
    void begin_packet(Connection& c);
    bool send_packet(Connection& c);
    bool make_room(Connection& c, size_t size);
    void say_goodbye(Connection& c);
    void send_closed(const Endpoint& to, u32 token);
    SendStatus to_socket(Bytes datagram, const Endpoint& to);
    void repair_socket();
    Connection* find(u32 token);
    const Ended* find_ended(u32 token) const;
    void remember_ended(u32 token, u8 code) { ended_[next_ended_++ % ended_.size()] = {token, code}; }

    std::unique_ptr<DatagramSocket> socket_;
    TransportConfig config_;
    TransportListener& listener_;
    std::vector<std::unique_ptr<Connection>> connections_;
    std::vector<std::unique_ptr<Connection>> gone_;
    std::vector<Connection*> visiting_;
    std::array<Ended, 64> ended_;  // the last ones, for datagrams that still come
    size_t next_ended_ = 0;
    u8 last_word_ = 0;
    double announced_silence_ = 0;
    std::vector<Endpoint> also_at_;
    size_t also_turn_ = 0;

    double clock_ = 0;
    double now_ = 0, last_receive_ = 0, receive_before_ = 0;
    bool started_ = false;
    bool stood_still_ = false;       // longer than a connection lives
    int closed_answers_ = 0;         // in this receive()
    size_t first_to_flush_ = 0;

    // the packet being written
    std::array<u8, wire::kMaxDatagram> out_;
    Writer w_{std::span<u8>()};
    SentPacket packet_;
    bool packet_open_ = false;
    double packet_live_ = 0, packet_bulk_ = 0;  // message bytes in it
    std::array<u8, 2048> in_;

    // the socket
    bool blocked_ = false;           // it takes nothing more in this flush
    double down_since_ = -1;
    double heard_at_ = 0;            // anything at all
    double next_repair_ = 0;
    double repair_after_ = 0;        // so much silence
};

}  // namespace coop::net
