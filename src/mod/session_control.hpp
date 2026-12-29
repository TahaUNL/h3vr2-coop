// The state machine behind session.hpp. It makes net::Session objects one after the other, keeps the layer
// on top of the running one (the replicator) for exactly as long as the game lasts, and gets a client back
// in by itself when the host was lost.
//
// Orders are carried out at the beginning of the next frame, never in the middle of a callback: a feature
// may call leave() from anywhere.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "mod/module.hpp"
#include "mod/session.hpp"
#include "net/discovery.hpp"
#include "net/session.hpp"
#include "net/socket.hpp"

namespace coop::mod {

/// What works with a session that is on. Made when the game starts here, destroyed when it is over.
class SessionUser {
public:
    virtual ~SessionUser() = default;
    /// Must call receive() and flush() of the session.
    virtual void receive(double now) = 0;
    virtual void flush(double now) = 0;
    /// Gets everything the session has to tell from the beginning of the game on.
    virtual net::SessionListener& listener() = 0;
};

/// How a game, or a try to get into one, has ended.
struct Ending {
    enum class How : u8 {
        ByPlayer,  // my player, or something here that will be the same the next time
        Waiting,   // not to follow the host now, but he would like to come along again (session::Leave::Waits)
        Kicked,
        Refused,   // for good; not because it was full
        Other,     // the host has ended it, is lost, does not answer, has no room
    } how = How::Other;
    bool guest = false;
    double lasted = 0;  // seconds of the game; 0: it has not come to one
    u64 run = 0;        // of a host: that he has played last, see SessionControl::plays()
};

/// What the machine needs from the mod.
class SessionPort {
public:
    /// Port 0: any. Null: taken, or there is no network.
    virtual std::unique_ptr<net::DatagramSocket> open_socket(u16 port) = 0;
    virtual std::vector<net::LocalNetwork> networks() = 0;
    /// Asked for every game and every try to join one.
    virtual net::Identity identity() = 0;
    /// Identity::about as it is now. Asked once a second while there is a host to hear it. Nothing: nobody can say it at the moment, and the last word holds.
    virtual std::vector<u8> about() { return {}; }
    virtual u16 port() = 0;  // of a game that is hosted here
    /// Why there can be no game at this moment, as a sentence; empty: there can.
    virtual std::string why_not() = 0;
    /// Once, before the first game of this process.
    virtual void before_first_game() = 0;
    /// The player has asked for this host.
    virtual void asked_for(const net::Endpoint& host) = 0;
    /// The host at this address has let him in. Again when that one is called something else.
    virtual void played_with(const net::Endpoint& host, const letters::Name& name) = 0;

    /// The game starts here: from now on it has its role. Null: it cannot, and ends at once.
    virtual std::unique_ptr<SessionUser> game_started(net::Session& session, app::Role role) = 0;
    /// It is over; session::state() says already how it goes on. The user still lives during this call.
    virtual void game_ended() = 0;
    /// Nothing is left of the game or the try, and there will be no other one by itself.
    virtual void over(const Ending&) {}
    /// Somebody else in the game is called something else from now on.
    virtual void renamed(const std::string& before, const letters::Name& now) { (void)before, (void)now; }
    /// See Module::ready_to_leave().
    virtual bool ready_to_leave() = 0;
    /// A line for the player, wherever he looks.
    virtual void tell(const std::string& text) = 0;

protected:
    ~SessionPort() = default;
};

class SessionControl final : private net::SessionListener {
public:
    using State = session::State;

    /// Seconds in which this machine did not stand still.
    struct Times {
        double wait_for_host = 300;  // a guest for a host who is silent: the game goes on, and what is the host's stands still
        double keep_trying = 60;    // to get back in when the host does not know him any more
        double between_tries = 1;
        double port_wait = 5;       // for the port of the last game
        double put_down = 2;        // for ready_to_leave()
    };

    SessionControl(SessionPort& port, const Times& times) : port_(port), times_(times) {}
    explicit SessionControl(SessionPort& port) : SessionControl(port, Times()) {}
    ~SessionControl();
    SessionControl(const SessionControl&) = delete;
    SessionControl& operator=(const SessionControl&) = delete;

    /// From the settings: the search asks this one too, he may be outside of the own network.
    void set_last_host(const net::Endpoint& host) { host_ = host; }

    // ---- orders
    using Leave = session::Leave;
    void host() { order({Order::Host, {}, 0}); }
    void join(const std::string& address) { order({Order::Join, address, 0}); }
    /// See session::leave().
    void leave(std::string why = {}, Leave how = Leave::Own) { order({Order::Leave, std::move(why), 0, how}); }
    /// A guest does not wait any longer for a host who is silent, or whom he tries to get back to: he is gone then.
    void stop_waiting() { order({Order::StopWaiting, {}, 0}); }
    void kick(net::PeerId player) { order({Order::Kick, {}, player}); }
    void search(bool on) { order({on ? Order::Search : Order::StopSearch, {}, 0}); }
    /// identity() has another name from now on.
    void rename(const letters::Name& name) { order({.what = Order::Rename, .text = name.text, .shapes = name.shapes}); }
    /// At once.
    void announce_silence(double seconds);
    /// At once, and not from a callback: into the game of this host, because this run goes on there. The player has not asked for it, so he
    /// hears nothing of it when it leads nowhere. False: it cannot be tried now.
    bool come_along(const net::Endpoint& host, u64 run);
    /// Host: see net::Session::set_run(). Over with the game.
    void plays(u64 run);

    // ---- frame
    void receive(double now);
    void flush(double now);

    // ---- the end
    /// Something has gone wrong in the mod itself: the game ends here, now.
    void abandon();
    /// The program is about to end: tells the others, with nothing but network code, so that it works on any
    /// thread as long as no frame runs. One datagram for each of them, which can be lost: to be called a few
    /// times. If the program goes on after all, the next receive() finds the session ended.
    void say_goodbye();

    // ---- what there is to show
    State state() const { return state_; }
    std::span<const net::Peer> players() const;
    int most_players() const { return net::kMaxPlayers; }
    /// Why the last game or try has ended, a sentence. Empty when the player has ended it himself, and
    /// again when he hosts, joins or searches.
    const std::string& problem() const { return problem_; }
    /// Address of the host the player has asked for.
    const net::Endpoint& target() const { return host_; }
    /// The run for which come_along() has led into the game that runs, or into the try. 0: my player has asked for it himself, or it is one that
    /// he had lost in between.
    u64 joined_for() const { return for_run_; }
    /// A guest: where the host of the running game can be found, the one that works first.
    std::vector<net::Endpoint> host_places() const;
    /// Host: see net::Session::lasting_id().
    u64 lasting_id(net::PeerId player) const { return session_ && user_ ? session_->lasting_id(player) : 0; }
    /// A guest in the game of a host who is silent.
    bool waits_for_host() const { return state_ == State::Connected && silent_since_ >= 0; }
    /// This machine has no network at the moment, by what its system says, and somebody is at the other end of it.
    bool offline() const { return session_ && user_ && session_->offline() && session_->peers().size() > 1; }
    /// While he waits, and while reconnecting: until the host is given up.
    double seconds_left() const;
    std::span<const net::FoundHost> found() const;
    /// One line per connection, for the log.
    std::vector<std::string> numbers() const;

private:
    struct Order {
        enum What : u8 { Host, Join, Leave, StopWaiting, Kick, Search, StopSearch, Rename } what;
        std::string text;  // address, name, reason
        net::PeerId player = 0;
        session::Leave how = session::Leave::Own;
        letters::Shapes shapes = letters::Shapes::Unsaid;  // of the name
    };
    void order(Order o) { orders_.push_back(std::move(o)); }
    void carry_out(const Order& o);

    void go(State next);
    void fail(std::string why);
    bool may_begin();
    void look_at_the_others();
    net::SessionConfig config();
    void open_game();
    void ask_host(State next);
    void begin(app::Role role);
    void pump();
    void over(net::EndReason reason);
    void finish(State next, bool by_choice = false);
    void tell_the_end(Ending::How how);
    void tell_addresses();
    void tell_about();
    void retire();
    void stop_search();
    std::string because(net::EndReason reason) const;

    void on_peer_joined(const net::Peer& p) override;
    void on_peer_left(const net::Peer& p, net::LeaveReason reason) override;
    void on_peer_silent(const net::Peer& p) override;
    void on_peer_renamed(const net::Peer& p, const letters::Name& before) override;
    void on_turned_away(const net::TurnedAway& who) override;
    void on_message(net::PeerId from, net::Delivery delivery, Bytes bytes) override;
    void on_ended(net::EndReason reason) override;

    SessionPort& port_;
    const Times times_;
    State state_ = State::Idle;
    std::vector<Order> orders_;
    std::string problem_;
    bool had_a_game_ = false;

    double now_ = 0;
    double clock_ = 0;  // stands still when the machine does
    bool started_ = false;
    double until_ = 0;     // end of the state: Starting, Leaving, Reconnecting
    double next_try_ = 0;
    double silent_since_ = -1;   // a guest: the host. Below 0: he is there
    double offline_since_ = -1;  // this machine
    enum class Told : u8 { Nothing, HostIsAway, NoNetwork } told_ = Told::Nothing;  // and he has not read yet that it is over

    net::Endpoint host_;                        // the one the player has asked for
    net::Endpoint asked_at_;                    // where session_ has asked for him
    net::Endpoint heard_at_;                    // where the one that was lost was heard last
    int tries_ = 0;                             // to get back in to him
    u64 for_run_ = 0;                           // see joined_for()
    u64 played_ = 0;                            // see plays()
    double addresses_at_ = 0;                   // when a host looks again where he can be found
    double about_at_ = 0;                       // when a guest looks again whether there is something new about him
    Leave how_ = Leave::Own;                    // the last order to leave
    bool guest_ = false;                        // of the last game or try
    double began_at_ = 0, lasted_ = 0;          // of the last game, with the times in between in which the host was lost
    net::Identity me_;                          // of the running session
    std::unique_ptr<net::Session> session_;     // asks for a host, or runs
    std::unique_ptr<SessionUser> user_;         // only while it runs
    std::unique_ptr<net::LanSearch> search_;
    double look_again_ = 0;                     // at the networks of this machine, while searching
    struct Closing {
        std::unique_ptr<net::Session> session;
        double until = 0;
        bool answers = false;                   // also when everybody has heard it
    };
    std::vector<Closing> closing_;              // say goodbye
};

/// For the log, in which nobody's address stands: on which way that machine is reached from here. "in the same network", "over Tailscale or another VPN" …
const char* way_to(const net::Endpoint& address, std::span<const net::LocalNetwork> networks);

}  // namespace coop::mod
