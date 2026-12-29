// A session: one host and up to three others, each connected to the host only. This is what the
// layers above use of the network.
//
//   every frame:  session->receive(now);  …  send(…)  …  session->flush(now);
//
// `now` is any clock in seconds that does not run backwards. Everything happens inside these calls:
// no threads, no waiting. A machine may stand still between two calls for as long as it likes; it
// does not count that as silence of the others.
#pragma once

#include <memory>
#include <span>
#include <string>
#include <vector>

#include "base/letters.hpp"
#include "net/endpoint.hpp"
#include "net/socket.hpp"
#include "net/types.hpp"

namespace coop::net {

using PeerId = u8;
inline constexpr PeerId kHostPeer = 0;  // the others are 1 to 3
inline constexpr PeerId kNoPeer = 0xFF;
inline constexpr int kMaxPlayers = 4;

/// What this machine tells the others about itself.
struct Identity {
    std::string name = "Player";  // UTF-8. Control characters are taken out, longer than 32 characters is cut
    std::string version;          // of the mod, for people to read; at most 24 bytes
    u32 game_build = 0;           // for people to read
    u64 compat = 0;               // decides: only machines with the same number play together
    u64 content_hash = 0;         // passed on, decides nothing
    /// Random number that the mod keeps for good. A player who comes back is recognised by it: he gets
    /// his number back, and his old connection is replaced. Only the host sees it. 0: a stranger each time.
    u64 install_id = 0;
    /// What the layers above say about this player, for the host alone; nobody here reads it. At most 32 bytes, else nothing. It is in the
    /// knock, so the host has it before he counts him; later: tell_host().
    std::vector<u8> about;
    letters::Shapes shapes = letters::Shapes::Unsaid;  // of the Chinese signs in the name: goes wherever that goes
};

struct SessionConfig {
    Identity me;
    int max_players = kMaxPlayers;  // with the host, 2 to 4
    double join_timeout = 10;       // seconds until a host that does not answer is given up
    double remember_for = 300;      // seconds that the number of a player who left is kept for him
    TransportConfig transport;      // among others: when a peer counts as silent, when as lost
    u64 seed = 0;                   // tests: the same course every time; another one for each session. 0: random
};

/// Somebody in the session, this machine included.
struct Peer {
    PeerId id = kNoPeer;
    std::string name;
    std::string version;
    u64 content_hash = 0;
    double round_trip = 0;  // seconds between him and the host; 0: the host himself, or not known yet
    bool local = false;     // this machine
    bool silent = false;    // no sign of life at the moment (standing still, loading, no network); may come back
    bool returned = false;  // was in this session before and has his old number
    std::vector<u8> about;  // on the host: Identity::about, as this player has said it last. Nobody else has it
    letters::Shapes shapes = letters::Shapes::Unsaid;  // of the Chinese signs in the name

    /// For whoever shows it, or hands it on: letters::alone() takes it.
    letters::Name called() const { return {name, shapes}; }
};

enum class SessionState : u8 {
    Joining,  // asks the host again and again
    Active,   // hosting, or let in by the host
    Ended,    // for good; end_reason() says why. Joining again takes a new Session
};

enum class EndReason : u8 {
    None,
    Left,        // leave() was called here
    HostLeft,    // the host ended the session
    HostSaved,   // the same, and he has saved the run: it can go on another day
    Kicked,      // by the host
    Refused,     // the host does not let us in, see refusal()
    NoAnswer,    // nobody answered at that address
    Lost,        // the host was silent for too long
    Forgotten,   // the host does not know us any more: he gave us up, or has started anew
    FellBehind,  // too much was waiting to be sent to the host
    BadData,     // the host sent something impossible
};

/// Whether it makes sense to join the same host again.
constexpr bool may_rejoin(EndReason r) {
    return r == EndReason::NoAnswer || r == EndReason::Lost || r == EndReason::Forgotten || r == EndReason::FellBehind || r == EndReason::BadData;
}

enum class LeaveReason : u8 {
    Left,        // of his own will
    Kicked,
    Lost,        // silent for too long, or he has started anew
    FellBehind,  // too much was waiting for him
    BadData,     // he sent something impossible
    Ended,       // the whole session is over
};

enum class RefuseReason : u8 {
    OtherVersion,  // compat is different
    Full,
    Closed,        // the host lets nobody in at the moment
    Kicked,        // he was thrown out of this session before
};

struct Refusal {
    RefuseReason reason = RefuseReason::Closed;
    // about the host
    std::string version;
    u32 game_build = 0;
    int players = 0, max_players = 0;
};

/// How good a connection is, for the log: "35 ms, lost 0.0 % out 1.2 % in, …"
std::string in_words(const LinkStats& link);

/// The refusal as an English sentence: "Use the same mod version. Host: 1.0, you: 1.1."
std::string explain(const Refusal& refusal, const Identity& me);

/// Somebody whom the host has not let in because his compat number is another one.
struct TurnedAway {
    std::string name;
    std::string version;  // his
    u32 game_build = 0;
    letters::Shapes shapes = letters::Shapes::Unsaid;
};

/// The same for the host: "Ada cannot join: mod 1.1, you have 1.0. Use the same version."
std::string explain(const TurnedAway& who, const Identity& me);

/// Called from inside Session::receive() only. A callback may call everything of the session, but not
/// destroy it. A Peer& is valid during the call.
class SessionListener {
public:
    /// The host let us in. local_id() is set; on_peer_joined() follows for everybody who is there. The
    /// host sends nothing before he knows that we are in, so on_message() is not called in the same
    /// receive().
    virtual void on_joined() {}
    virtual void on_peer_joined(const Peer&) {}
    virtual void on_peer_left(const Peer&, LeaveReason) {}
    /// peer.silent has changed.
    virtual void on_peer_silent(const Peer&) {}
    /// Another player is called something else from now on; `before`: until now.
    virtual void on_peer_renamed(const Peer&, const letters::Name& before) { (void)before; }
    /// On the host: somebody with another version wanted to come in. He has been told why he cannot; the same one is
    /// mentioned again after half a minute at the earliest.
    virtual void on_turned_away(const TurnedAway&) {}
    /// On a client everything comes from the host. The bytes are valid during the call.
    virtual void on_message(PeerId /*from*/, Delivery, Bytes) {}
    /// Once, and not after leave(). Before it on_peer_left(Ended) comes for everybody.
    virtual void on_ended(EndReason) {}

protected:
    ~SessionListener() = default;
};

class Session {
public:
    /// Opens a session. The socket should be bound to the port that the others know (kDefaultPort).
    /// Null: no socket, or a configuration that cannot work.
    static std::unique_ptr<Session> host(std::unique_ptr<DatagramSocket> socket, const SessionConfig& config, SessionListener& listener);
    /// Asks the host at that address to let us in; the state is Joining until he has answered. Null: no
    /// socket, not the address of a single machine, or a configuration that cannot work.
    static std::unique_ptr<Session> join(std::unique_ptr<DatagramSocket> socket, const Endpoint& host, const SessionConfig& config,
                                         SessionListener& listener);
    /// Closes the socket. Without leave() the others hear of it only if the last datagrams get through.
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    /// Takes what has arrived, calls the listener, watches the times.
    void receive(double now);
    /// Sends what send() has taken, as fast as each path allows.
    void flush(double now);

    SessionState state() const;
    EndReason end_reason() const;
    /// Set when end_reason() is Refused.
    const Refusal& refusal() const;
    bool is_host() const;
    /// Our number; kNoPeer while joining.
    PeerId local_id() const;
    /// Everybody, this machine included, by number. Empty while joining.
    std::span<const Peer> peers() const;
    const Peer* find(PeerId id) const;

    /// A client reaches the host only. The bytes are copied.
    SendResult send(PeerId to, Bytes message, Delivery delivery);
    /// To every connected peer but `except`. Returns those who did not get it, as bits (1 << id).
    u8 send_to_all(Bytes message, Delivery delivery, PeerId except = kNoPeer);
    /// Bytes of unreliable messages that `to` can take until the next flush. More is sent as well, but
    /// then waits in queues on the way and takes from the next budgets. 0 for a peer who is not heard.
    size_t send_budget(PeerId to) const;
    /// Reliable bytes that have not arrived yet; TransportConfig::max_queued is the limit.
    size_t queued(PeerId to) const;
    /// Of the direct connection to that peer; zeros when there is none.
    LinkStats link(PeerId to) const;

    /// The host's clock at the moment that this machine's clock calls `now`. Runs smoothly; the same as
    /// `now` on the host.
    double host_time(double now) const;

    /// Tells the others that this machine will be silent for up to so many seconds, so that they wait
    /// longer than usual before they give it up. Goes out at once. 0 takes it back.
    void announce_silence(double seconds);
    /// On a client: where the host may be besides. As long as nothing is heard of him every sign of life goes to one of these too, for he can have got
    /// another address meanwhile, or his first one back.
    void look_also_at(std::vector<Endpoint> addresses);
    /// Everybody has heard the last announcement.
    bool silence_confirmed() const;

    /// This machine's player is called something else from now on: here at once, for the others and for whoever
    /// searches as soon as they hear of it. At any time, also while joining. After the end nothing happens.
    void rename(std::string_view name, letters::Shapes shapes = letters::Shapes::Unsaid);

    /// On a client: Identity::about is this from now on. At any time, also while joining.
    void tell_host(Bytes about);

    /// For a peer who has sent something impossible: the connection ends in the next receive(), with
    /// BadData as the reason. He may come back. On a client drop(kHostPeer) ends the session. False: no
    /// connection to that peer.
    bool drop(PeerId id);

    /// On the host: the number by which this player's headset is known for good (Identity::install_id). 0: it has none, there
    /// is no such peer, or this machine is a client. Not for the log, and never to be sent.
    u64 lasting_id(PeerId id) const;

    // The host's rights.
    /// Whether new players are let in. Those who come back are, always.
    void set_open(bool open);
    /// He is told, and cannot come back into this session. False: no such peer.
    bool kick(PeerId id);
    /// The run that is played here, for those who ask for exactly this one (SearchConfig::run). Nobody else hears of it.
    /// 0: none that somebody could come back into.
    void set_run(u64 run);
    /// Where else this host can be found, at most four of them. Whoever comes in from now on is told.
    void set_addresses(std::span<const Endpoint> addresses);

    /// On a client: what the host has said of that when he let us in. Also after the end.
    std::span<const Endpoint> addresses() const;

    /// Ends the session for everybody (host) or for us. The state is Ended at once and no callback comes
    /// any more. Go on calling receive() and flush() until finished(), then destroy the session. `saved`: the host has saved
    /// the run, and the others hear that (EndReason::HostSaved). A client who was silent then hears it when he asks, as long as receive() of the
    /// session is called, also after finished().
    void leave(bool saved = false);
    /// Nothing is left to be said. Within four seconds after the end.
    bool finished() const;
    /// After leave(), when the program is about to end and there will be no receive() and no flush() any more:
    /// everybody is told now, in one datagram per call. A few calls, some milliseconds apart.
    void hurry_goodbye();

    /// Where a client has heard the host last, also after the end; until then the address that was asked. The
    /// host can get another one in the middle of the session.
    Endpoint host_address() const;
    /// The system says that there is no network at the moment.
    bool offline() const;
    /// Address and port of our socket.
    Endpoint local() const;

private:
    struct Impl;
    explicit Session(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace coop::net
