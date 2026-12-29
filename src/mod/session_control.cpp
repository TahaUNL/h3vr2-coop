#include "mod/session_control.hpp"

#include <algorithm>
#include <utility>

#include "base/letters.hpp"
#include "base/log.hpp"
#include "base/mutation.hpp"
#include "net/names.hpp"

namespace coop::mod {

namespace {

constexpr double kLongestStep = 0.25;  // more between two frames: this machine stood still
constexpr double kLongestGoodbye = 6;
constexpr double kNetworksEvery = 1;   // the Wi-Fi may come while the list is open
constexpr double kShortTry = 4;        // when the host can be at one of two addresses
constexpr double kAddressesEvery = 10;  // the Wi-Fi may come later than the game
constexpr double kAboutEvery = 1;
constexpr double kTellsOfSilence = 10;  // shorter ones come and go
constexpr double kAway = 3;             // net::TransportConfig::silent_after

const char* name_of(session::State s) {
    constexpr const char* names[] = {"idle", "searching", "starting", "hosting", "connecting", "connected", "leaving", "reconnecting"};
    return names[size_t(s)];
}

}  // namespace

const char* way_to(const net::Endpoint& address, std::span<const net::LocalNetwork> networks) {
    const auto within = [](u32 a, u32 b, int prefix) { return prefix > 0 && ((a ^ b) >> (32 - std::min(prefix, 32))) == 0; };
    const u32 a = address.address;
    if (a >> 24 == 127) return "on this headset itself";
    for (const net::LocalNetwork& n : networks)
        if (n.address == a) return "on this headset itself";
    if (within(a, net::ipv4(100, 64, 0, 0), 10)) return "over Tailscale or another VPN";
    for (const net::LocalNetwork& n : networks)
        if (within(a, n.address, n.prefix)) return "in the same network";
    const bool is_private = within(a, net::ipv4(10, 0, 0, 0), 8) || within(a, net::ipv4(172, 16, 0, 0), 12) || within(a, net::ipv4(192, 168, 0, 0), 16);
    return is_private ? "in another private network" : "on the internet";
}

SessionControl::~SessionControl() {
    // Whoever ends the mod has told the features before. The user needs the session to the end.
    user_.reset();
}

// ---- small things

void SessionControl::go(State next) {
    if (state_ == next) return;
    COOP_INFO("session: %s, was %s", name_of(next), name_of(state_));
    state_ = next;
}

void SessionControl::fail(std::string why) {
    problem_ = std::move(why);
    COOP_WARN("session: %s", log::plain(problem_, log::By::Us).c_str());
    go(State::Idle);
}

std::span<const net::Peer> SessionControl::players() const {
    if (!session_ || !user_) return {};
    return session_->peers();
}

double SessionControl::seconds_left() const {
    if (waits_for_host()) return std::max(silent_since_ + times_.wait_for_host - clock_, 0.0);
    return state_ == State::Reconnecting ? std::max(until_ - clock_, 0.0) : 0;
}

std::span<const net::FoundHost> SessionControl::found() const {
    if (!search_) return {};
    return search_->hosts();
}

void SessionControl::announce_silence(double seconds) {
    if (session_ && user_) session_->announce_silence(std::max(seconds, 0.0));
}

net::SessionConfig SessionControl::config() {
    me_ = port_.identity();
    net::SessionConfig c;
    c.me = me_;
    return c;
}

std::string SessionControl::because(net::EndReason reason) const {
    using net::EndReason;
    switch (reason) {
        case EndReason::None:
        case EndReason::Left: return "";
        case EndReason::HostLeft: return "The host has ended the game.";
        case EndReason::HostSaved: return "The host has saved the run. Your things are saved too.";
        case EndReason::Kicked: return "The host has removed you from the game.";
        case EndReason::Refused: return net::explain(session_->refusal(), me_);
        // Without the address: these sentences are written into the log.
        case EndReason::NoAnswer: return session_->offline() ? "There is no network." : "Nobody answers at that address.";
        case EndReason::Lost: return "The connection to the host is lost.";
        case EndReason::Forgotten: return "The host does not know you any more.";
        case EndReason::FellBehind: return "The connection to the host is too slow.";
        case EndReason::BadData: return "The connection to the host has failed.";
    }
    return "";
}

std::vector<std::string> SessionControl::numbers() const {
    std::vector<std::string> lines;
    for (const net::Peer& p : players()) {
        const net::LinkStats s = session_->link(p.id);
        if (p.local || s.datagrams_out == 0) continue;  // connected to the host only
        lines.push_back("player " + std::to_string(p.id) + ": " + net::in_words(s) + (p.silent ? ", silent" : ""));
    }
    return lines;
}

// ---- orders

void SessionControl::carry_out(const Order& o) {
    const bool free = state_ == State::Idle || state_ == State::Searching;
    switch (o.what) {
        case Order::Host:
            if (!free || !may_begin()) return;
            until_ = clock_ + times_.port_wait;
            open_game();
            break;
        case Order::Join: {
            if (!free || !may_begin()) return;
            const auto address = net::parse_endpoint(o.text, net::kDefaultPort);
            if (!address || !net::is_single_machine(*address)) return fail("This is not an address.");
            host_ = *address;
            port_.asked_for(host_);
            for_run_ = 0;
            guest_ = true;
            ask_host(State::Connecting);
            break;
        }
        case Order::Leave:
            // Who is on his way out has his reason already, and who is out as well.
            if (state_ == State::Idle || state_ == State::Leaving) break;
            problem_ = COOP_MUT("why_is_forgotten") ? "" : o.text;
            how_ = o.how;
            switch (state_) {
                case State::Idle:
                case State::Leaving: break;
                case State::Searching: stop_search(); [[fallthrough]];
                case State::Starting: go(State::Idle); break;
                case State::Connecting:
                case State::Reconnecting:
                    if (session_) session_->leave();
                    retire();
                    go(State::Idle);
                    tell_the_end(Ending::How::ByPlayer);
                    break;
                case State::Hosting:
                    finish(State::Idle, true);
                    tell_the_end(Ending::How::ByPlayer);
                    break;
                case State::Connected:
                    until_ = clock_ + times_.put_down;
                    go(State::Leaving);
                    break;
            }
            break;
        case Order::StopWaiting:
            // He has not left of his own: when the host is back he may be fetched.
            if (waits_for_host()) {
                finish(State::Idle);
            } else if (state_ == State::Reconnecting) {
                if (session_) session_->leave();
                retire();
            } else {
                break;
            }
            fail("You wait no longer for the host.");
            tell_the_end(Ending::How::Other);
            break;
        case Order::Kick:
            if (state_ == State::Hosting) session_->kick(o.player);
            break;
        case Order::Search:
            if (state_ != State::Idle) return;
            problem_.clear();
            {
                net::SearchConfig c;
                c.compat = port_.identity().compat;
                // The usual port, and the one that is set here: friends often have the same settings.
                if (const u16 own = port_.port(); own != net::kDefaultPort && !COOP_MUT("own_port_is_not_asked")) c.ports.push_back(own);
                c.networks = port_.networks();
                if (net::is_single_machine(host_)) c.also.push_back(host_);  // may be somewhere else
                if (net::is_single_machine(heard_at_) && heard_at_ != host_) c.also.push_back(heard_at_);
                search_ = net::LanSearch::start(port_.open_socket(0), c);
                look_again_ = clock_ + kNetworksEvery;
            }
            if (!search_) return fail("There is no network.");
            go(State::Searching);
            break;
        case Order::StopSearch:
            if (state_ != State::Searching) return;
            stop_search();
            go(State::Idle);
            break;
        case Order::Rename:
            if (session_ && !COOP_MUT("a_name_waits_for_the_next_game")) session_->rename(o.text, o.shapes);
            break;
    }
}

void SessionControl::stop_search() { search_.reset(); }

bool SessionControl::come_along(const net::Endpoint& host, u64 run) {
    if ((state_ != State::Idle && state_ != State::Searching) || run == 0 || !net::is_single_machine(host) || !port_.why_not().empty()) return false;
    if (!may_begin()) return false;
    host_ = host;
    for_run_ = run;
    guest_ = true;
    ask_host(State::Connecting);
    return state_ == State::Connecting;
}

void SessionControl::plays(u64 run) {
    if (state_ != State::Hosting || !session_) return;
    session_->set_run(run);
    played_ = run;
}

std::vector<net::Endpoint> SessionControl::host_places() const {
    std::vector<net::Endpoint> all;
    if (!session_ || !user_ || session_->is_host()) return all;
    const auto add = [&](const net::Endpoint& e) {
        if (net::is_single_machine(e) && std::find(all.begin(), all.end(), e) == all.end()) all.push_back(e);
    };
    add(session_->host_address());
    add(asked_at_);
    for (const net::Endpoint& e : session_->addresses()) add(e);
    return all;
}

/// Of a game that is hosted here: a VPN is another address than the Wi-Fi, and the friend knows only the one that he has typed.
void SessionControl::tell_addresses() {
    addresses_at_ = clock_ + kAddressesEvery;
    std::vector<net::Endpoint> mine;
    for (const net::LocalNetwork& n : port_.networks()) mine.push_back({n.address, port_.port()});
    session_->set_addresses(mine);
}

/// Of a guest, also while he knocks.
void SessionControl::tell_about() {
    about_at_ = clock_ + kAboutEvery;
    std::vector<u8> now = port_.about();
    if ((now.empty() && !COOP_MUT("nobody_to_ask_is_a_word")) || (now == me_.about && !COOP_MUT("says_the_same_every_second"))) return;
    session_->tell_host(now);
    me_.about = std::move(now);
}

void SessionControl::tell_the_end(Ending::How how) {
    if (how == Ending::How::ByPlayer && how_ == Leave::Waits) how = Ending::How::Waiting;
    for_run_ = 0;
    port_.over({how, guest_, std::exchange(lasted_, 0.0), std::exchange(played_, 0)});
}

/// Before every game and every try to join one.
bool SessionControl::may_begin() {
    problem_.clear();
    stop_search();
    go(State::Idle);
    if (std::string why = port_.why_not(); !why.empty()) {
        fail(std::move(why));
        return false;
    }
    if (!std::exchange(had_a_game_, true) || COOP_MUT("every_game_is_the_first")) port_.before_first_game();
    return true;
}

void SessionControl::open_game() {
    const u16 port = port_.port();
    std::erase_if(closing_, [](const Closing& c) { return c.session->finished(); });  // from here on the new game answers there
    std::unique_ptr<net::DatagramSocket> socket = port_.open_socket(port);
    if (!socket) {
        // The last game may still be saying goodbye there.
        if (!closing_.empty() && clock_ < until_ && !COOP_MUT("port_is_not_waited_for")) return go(State::Starting);
        return fail("Port " + std::to_string(port) + " is in use on this headset.");
    }
    session_ = net::Session::host(std::move(socket), config(), *this);
    if (!session_) return fail("The game could not be opened.");
    guest_ = false;
    for_run_ = played_ = 0;
    tell_addresses();
    begin(app::Role::Host);
}

void SessionControl::ask_host(State next) {
    std::unique_ptr<net::DatagramSocket> socket = port_.open_socket(0);
    net::SessionConfig c = config();
    if (!COOP_MUT("gives_the_host_a_minute")) c.transport.lost_after = times_.wait_for_host;
    net::Endpoint to = host_;
    if (next == State::Reconnecting) {
        c.join_timeout = std::clamp(until_ - clock_, 1.0, c.join_timeout);
        // He can have got another address during the game, and by now the first one again.
        if (heard_at_ != host_) {
            c.join_timeout = std::min(c.join_timeout, kShortTry);
            if (tries_++ % 2 == 0 || COOP_MUT("only_the_last_address")) to = heard_at_;
        }
    }
    asked_at_ = to;
    session_ = net::Session::join(std::move(socket), to, c, *this);
    if (session_) return go(next);
    if (next == State::Reconnecting) next_try_ = clock_ + times_.between_tries;
    else if (for_run_) go(State::Idle), for_run_ = 0;
    else fail("There is no network.");
}

// ---- the game

void SessionControl::begin(app::Role role) {
    const bool back = state_ == State::Reconnecting;
    go(role == app::Role::Host ? State::Hosting : State::Connected);
    if (!back) began_at_ = clock_;
    lasted_ = 0;
    silent_since_ = offline_since_ = -1;
    if (role == app::Role::Client && !COOP_MUT("only_where_he_was_heard_last")) session_->look_also_at({host_});
    user_ = port_.game_started(*session_, role);
    if (!user_) {
        session_->leave();
        retire();
        fail("The game could not be started.");
        return tell_the_end(Ending::How::Refused);
    }
    if (role == app::Role::Client) port_.played_with(asked_at_, session_->peers()[0].called());
    if (back) port_.tell("Connected again.");
    else if (role == app::Role::Client) port_.tell("You are in the game of " + letters::alone(session_->peers()[0].called()) + ".");
}

/// The game is over here: the features hear of it while everything can still be read. `by_choice`: my player ends the game that he hosts, and what the
/// features say in that moment still reaches the others.
void SessionControl::finish(State next, bool by_choice) {
    go(next);
    port_.game_ended();
    if (by_choice && !COOP_MUT("nobody_hears_the_last_words")) user_->flush(now_);
    user_.reset();
    if (session_->state() != net::SessionState::Ended) session_->leave(by_choice && how_ == Leave::Saved && !COOP_MUT("nobody_hears_that_it_is_saved"));
    retire();
    lasted_ = std::max(clock_ - began_at_, 0.001);
    for_run_ = 0;
}

/// The session has nothing to do any more but to say goodbye. That of a host says it as long as a guest would wait for him: who is silent now hears it when he
/// is back.
void SessionControl::retire() {
    if (session_) {
        const bool answers = session_->is_host() && !COOP_MUT("a_late_guest_waits_in_vain");
        closing_.push_back({std::move(session_), clock_ + (answers ? times_.wait_for_host : kLongestGoodbye), answers});
    }
    session_.reset();
}

/// It has ended by itself.
void SessionControl::over(net::EndReason reason) {
    const std::string why = because(reason);
    if (user_) {
        // He has waited for him as long as he does. Not so when this machine has stood still itself for that long: then the others have had some seconds.
        const bool waited = reason == net::EndReason::Lost && waits_for_host() && seconds_left() < 1 && !COOP_MUT("waits_and_tries");
        const bool again = state_ == State::Connected && !waited && (net::may_rejoin(reason) || COOP_MUT("kicked_tries_again")) && !COOP_MUT("lost_is_lost");
        if (again) {
            until_ = clock_ + times_.keep_trying;
            next_try_ = clock_;
            heard_at_ = COOP_MUT("only_the_first_address") ? host_ : session_->host_address();
            tries_ = 0;
            finish(State::Reconnecting);
            port_.tell("The host is lost. Trying to get back in.");
        } else {
            const bool wanted = state_ == State::Leaving || reason == net::EndReason::Left;
            finish(State::Idle);
            if (!wanted) {
                problem_ = why;
                port_.tell(why);
            }
            tell_the_end(wanted ? Ending::How::ByPlayer : reason == net::EndReason::Kicked ? Ending::How::Kicked : Ending::How::Other);
        }
        return;
    }
    const bool refused = reason == net::EndReason::Refused, full = refused && session_->refusal().reason == net::RefuseReason::Full;
    const bool banned = reason == net::EndReason::Kicked || (refused && session_->refusal().reason == net::RefuseReason::Kicked);
    retire();
    if (reason == net::EndReason::Left) return go(State::Idle);
    if (state_ == State::Reconnecting && net::may_rejoin(reason) && clock_ < until_) {
        next_try_ = clock_ + times_.between_tries;
        return;
    }
    const bool gave_up = state_ == State::Reconnecting && net::may_rejoin(reason);
    if (for_run_ != 0 && !COOP_MUT("a_try_of_its_own_makes_a_noise")) {
        COOP_INFO("session: could not come along: %s", why.c_str());
        go(State::Idle);
    } else {
        fail(gave_up ? "The connection to the host is lost." : why);
        port_.tell(problem_);
    }
    tell_the_end(banned ? Ending::How::Kicked : refused && !full ? Ending::How::Refused : Ending::How::Other);
}

/// A short silence comes and goes, and the panel shows it. A longer one he reads wherever he looks, and its end: whether it is he himself who is cut off, or
/// the host is away. (A host reads elsewhere who of his guests is away.)
void SessionControl::look_at_the_others() {
    const bool hosts = state_ == State::Hosting;
    if (!offline()) offline_since_ = -1;
    else if (offline_since_ < 0) offline_since_ = clock_;
    if (hosts ? offline_since_ < 0 : !waits_for_host()) {
        const Told told = std::exchange(told_, Told::Nothing);
        // (A host whom nobody is left to wait for can still be without one.)
        if (told != Told::Nothing && (hosts ? !session_->offline() : state_ == State::Connected)) port_.tell(told == Told::NoNetwork ? "The network is back." : "The host is back.");
    } else if (told_ == Told::Nothing && clock_ - (hosts ? offline_since_ : silent_since_) >= kTellsOfSilence) {
        told_ = offline() ? Told::NoNetwork : Told::HostIsAway;
        port_.tell(hosts                       ? "You have no network. The others wait for you."
                   : told_ == Told::NoNetwork ? "You have no network. In the co-op panel you can stop waiting."
                                              : "The host is away. In the co-op panel you can stop waiting.");
    }
}

void SessionControl::pump() {
    if (user_) user_->receive(now_);
    else session_->receive(now_);
    if (session_->state() == net::SessionState::Ended) return over(session_->end_reason());
    // The host sends nothing but the welcome before it has heard our answer to it, so the user misses nothing.
    if (!user_ && session_->state() == net::SessionState::Active) begin(app::Role::Client);
    if (state_ == State::Leaving && (port_.ready_to_leave() || clock_ >= until_ || COOP_MUT("leaves_at_once"))) {
        user_->flush(now_);
        finish(State::Idle);
        tell_the_end(Ending::How::ByPlayer);
    }
}

void SessionControl::receive(double now) {
    if (started_) clock_ += std::clamp(now - now_, 0.0, kLongestStep);
    started_ = true;
    now_ = now;

    for (Closing& c : closing_) c.session->receive(now);
    std::erase_if(closing_, [&](const Closing& c) { return (c.session->finished() && !c.answers) || clock_ >= c.until; });
    for (const Order& o : std::exchange(orders_, {})) carry_out(o);

    if (search_) {
        if (clock_ >= look_again_ && !COOP_MUT("networks_are_looked_up_once")) {
            look_again_ = clock_ + kNetworksEvery;
            search_->set_networks(port_.networks());
        }
        search_->update(now);
    }
    look_at_the_others();
    if (session_) {
        if (state_ == State::Hosting && clock_ >= addresses_at_) tell_addresses();
        if (state_ != State::Hosting && clock_ >= about_at_) tell_about();
        pump();
    } else if (state_ == State::Starting) {
        open_game();
    } else if (state_ == State::Reconnecting) {
        if (clock_ >= until_) {
            fail("The connection to the host is lost.");
            port_.tell(problem_);
            tell_the_end(Ending::How::Other);
        } else if (clock_ >= next_try_) {
            if (port_.why_not().empty() || COOP_MUT("scene_does_not_matter")) ask_host(State::Reconnecting);  // else the scene is changing: a moment later
        }
    }
}

void SessionControl::flush(double now) {
    if (user_) user_->flush(now);
    else if (session_) session_->flush(now);
    for (Closing& c : closing_) c.session->flush(now);
}

void SessionControl::abandon() {
    orders_.clear();
    stop_search();
    const bool was_in = user_ != nullptr;
    how_ = Leave::Own;
    if (was_in) finish(State::Idle);
    else if (session_) session_->leave();
    retire();
    if (state_ == State::Idle && !was_in) return;
    fail("The co-op game has failed and was ended.");
    port_.tell(problem_);
    tell_the_end(Ending::How::Refused);
}

void SessionControl::say_goodbye() {
    if (session_) {
        session_->leave();
        session_->hurry_goodbye();
    }
    for (Closing& c : closing_) c.session->hurry_goodbye();
}

// ---- what the session tells

void SessionControl::on_peer_joined(const net::Peer& p) {
    if (!user_) return;  // those who were there before us
    user_->listener().on_peer_joined(p);
    port_.tell(letters::alone(p.called()) + (p.returned ? " is back." : " has joined."));
}

void SessionControl::on_peer_left(const net::Peer& p, net::LeaveReason reason) {
    if (!user_) return;
    user_->listener().on_peer_left(p, reason);
    switch (reason) {
        case net::LeaveReason::Left: port_.tell(letters::alone(p.called()) + " has left."); break;
        case net::LeaveReason::Kicked: port_.tell(letters::alone(p.called()) + " was removed."); break;
        case net::LeaveReason::Lost:
        case net::LeaveReason::FellBehind:
        case net::LeaveReason::BadData: port_.tell("The connection to " + letters::alone(p.called()) + " is lost."); break;
        case net::LeaveReason::Ended: break;  // everybody at once; the end has its own line
    }
}

void SessionControl::on_peer_silent(const net::Peer& p) {
    if (state_ != State::Hosting && p.id == net::kHostPeer) silent_since_ = p.silent ? clock_ - kAway : -1;
    if (user_) user_->listener().on_peer_silent(p);
}

void SessionControl::on_peer_renamed(const net::Peer& p, const letters::Name& before) {
    if (!user_) return;
    user_->listener().on_peer_renamed(p, before);
    if (p.id == net::kHostPeer && !COOP_MUT("a_host_keeps_his_old_name")) port_.played_with(asked_at_, p.called());
    port_.renamed(before.text, p.called());
    // The game writes its messages in capitals: this one would say the same word twice.
    if (net::same_letters(before.text, p.name) && !COOP_MUT("capitals_are_news")) return;
    port_.tell(letters::alone(before) + " is now called " + letters::alone(p.called()) + ".");
}

void SessionControl::on_turned_away(const net::TurnedAway& who) {
    if (user_) user_->listener().on_turned_away(who);
    port_.tell(net::explain(who, me_));
}

void SessionControl::on_message(net::PeerId from, net::Delivery delivery, Bytes bytes) {
    if (user_) user_->listener().on_message(from, delivery, bytes);
    else COOP_ERROR("session: a message before the game has begun");
}

void SessionControl::on_ended(net::EndReason reason) {
    if (user_) user_->listener().on_ended(reason);
}

}  // namespace coop::mod
