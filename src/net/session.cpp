// How somebody gets in: the client knocks with a message outside of any connection, again and again.
// The host answers with a refusal, or opens the connection whose token was in the knock and sends the
// welcome through it. The first message that comes back proves that the welcome was read; only then the
// client is a peer. Until then he is a guest, who has a number but is not mentioned to anybody. So old
// knocks that arrive late, or in a heap after the host stood still, never become players.
//
// Messages of the session itself carry the control mark. Their first byte says what they are:
//
//   Welcome   u8 number | u8 max players | f64 time in the knock | f64 host time | bool returned | u8 count | peers
//             | u8 count | count x (u32 address | u16 port)    where else the host can be found
//   Ready     u8 number | name                   the client has read the welcome. His name can have changed since he knocked
//   Joined    peer                               somebody new
//   Left      u8 number | u8 reason
//   Silent    u8 number | bool silent
//   Ping      f64 client time
//   Pong      f64 client time | f64 host time | u8 count | count x (u8 number | u16 round trip in ms)
//   Renamed   u8 number | name                   somebody is called something else now; from a client: he himself
//   About     bytes                              from a client: Identity::about. Behind Ready, and whenever it has changed
//
// A name: text | u8 letters::Shapes
// A peer: u8 number | bool silent | bool returned | u64 content hash | version | name
#include "net/session.hpp"

#include <algorithm>
#include <cstdio>
#include <optional>

#include "base/letters.hpp"
#include "base/log.hpp"
#include "base/mutation.hpp"
#include "net/handshake.hpp"
#include "net/host_clock.hpp"
#include "net/names.hpp"
#include "net/transport.hpp"

namespace coop::net {

namespace {

enum class Control : u8 { Welcome = 1, Ready, Joined, Left, Silent, Ping, Pong, Renamed, About };

/// Why a connection was closed on purpose.
enum Code : u8 { kLeft = 1, kKicked, kOver, kReplaced, kDropped, kSaved };

constexpr double kKnockEvery = 0.3;
constexpr double kPingEvery = 0.5;
constexpr double kQuickPing = 0.1;      // while the host's clock is not well known
constexpr int kQuickPings = 5;
constexpr double kGuestPatience = 5;    // seconds for a guest to answer the welcome
constexpr double kStillTalking = 1;     // a peer heard within this time is not replaced by his own old knock
constexpr double kMentionAgain = 30;    // seconds until somebody who was turned away is mentioned again
constexpr size_t kMostMentioned = 6;    // in that time: whoever invents names does not fill the host's screen
constexpr size_t kMostAddresses = 4;

const char* name_of(LeaveReason r) {
    constexpr const char* names[] = {"left", "kicked", "lost", "fell behind", "sent bad data", "session over"};
    return names[size_t(r)];
}
const char* name_of(EndReason r) {
    constexpr const char* names[] = {"none",      "left",      "the host left",    "the host has saved",       "kicked",
                                     "refused",   "no answer", "the host is lost", "the host does not know us", "fell behind", "bad data"};
    return names[size_t(r)];
}

}  // namespace

struct Session::Impl final : TransportListener {
    struct Guest {
        Connection* connection = nullptr;
        Peer peer;
        u64 install_id = 0;
        double heard_at = 0;  // the last knock
    };
    struct Request {
        handshake::Knock knock;
        Endpoint from;
    };
    struct Memory {
        u64 install_id = 0;
        PeerId id = kNoPeer;
        double until = 0;
    };

    SessionConfig config;
    SessionListener& listener;
    const bool hosting;
    Random random;
    Transport transport;
    SessionState state;
    EndReason end_reason = EndReason::None;
    Refusal refusal;
    std::vector<Peer> peers;
    PeerId me = kNoPeer;
    Connection* links[kMaxPlayers] = {};  // direct connections by number
    double now = 0;                       // of the last receive()
    double passed = 0;                    // since the one before
    bool started = false;
    std::vector<u8> scratch;

    // host
    bool open = true;
    u64 session_id = 0;
    std::vector<Guest> guests;
    std::vector<Request> requests;
    std::vector<Memory> memories;
    std::vector<u64> banned;
    struct Sentence {
        PeerId id;
        LeaveReason reason;  // Kicked or BadData
    };
    std::vector<Sentence> sentences;  // carried out in the next receive()
    struct Mention {
        u64 install_id;
        u32 address;
        double until;
    };
    std::vector<Mention> mentioned;  // who was turned away
    bool twin_seen = false;
    u64 installs[kMaxPlayers] = {};
    u64 run = 0;
    std::vector<Endpoint> addresses;  // of the host, besides the one that is in use. A client's are what he was told

    // client
    Endpoint host_address;
    u32 token = 0;
    Connection* to_host = nullptr;
    double give_up_at = 0, next_knock = 0;
    HostClock clock;
    double next_ping = 0;
    int quick_pings = kQuickPings;

    Impl(std::unique_ptr<DatagramSocket> socket, const SessionConfig& c, SessionListener& l, bool is_host)
        : config(c),
          listener(l),
          hosting(is_host),
          random(c.seed != 0 ? c.seed : random_seed()),
          transport(std::move(socket), c.transport, *this),
          state(is_host ? SessionState::Active : SessionState::Joining) {
        config.me.name = clean_name(config.me.name);
        config.me.version = clean_version(config.me.version, handshake::kMaxVersion);
        if (config.me.about.size() > handshake::kMostAbout) config.me.about.clear();
        if (hosting) {
            session_id = random.next();
            me = kHostPeer;
            peers.push_back(my_peer());
        }
    }

    // ---- everybody

    double timer() const { return transport.clock(); }  // stands still when the machine does

    Peer my_peer() const {
        Peer p;
        p.id = me;
        p.name = config.me.name;
        p.shapes = config.me.shapes;
        p.version = config.me.version;
        p.content_hash = config.me.content_hash;
        p.local = true;
        return p;
    }
    Peer* find(PeerId id) {
        for (Peer& p : peers)
            if (p.id == id) return &p;
        return nullptr;
    }
    PeerId id_of(const Connection& c) const {
        for (PeerId i = 0; i < kMaxPlayers; i++)
            if (links[i] == &c) return i;
        return kNoPeer;
    }
    Guest* guest_of(const Connection& c) {
        for (Guest& g : guests)
            if (g.connection == &c) return &g;
        return nullptr;
    }
    void add_peer(const Peer& p) {
        peers.insert(std::upper_bound(peers.begin(), peers.end(), p, [](const Peer& a, const Peer& b) { return a.id < b.id; }), p);
    }

    template <class F>
    void control(Connection& c, Control type, Delivery delivery, F&& write) {
        scratch.clear();
        Writer w(scratch);
        w.u8(u8(type));
        write(w);
        transport.send(c, scratch, delivery, true);
    }
    /// To every peer and every guest: a guest's welcome shows how things were when it was written.
    template <class F>
    void tell_everybody(Control type, F&& write, const Connection* except = nullptr) {
        for (Connection* c : links)
            if (c && c != except) control(*c, type, Delivery::ReliableOrdered, write);
        for (Guest& g : guests)
            if (g.connection != except) control(*g.connection, type, Delivery::ReliableOrdered, write);
    }
    /// Of whoever it is: what he is called, and whose shapes it has.
    static void write_name(Writer& w, const letters::Name& name) {
        w.str(name.text, handshake::kMaxName);
        w.u8(u8(COOP_MUT("a_name_goes_without_its_shapes") ? letters::Shapes::Unsaid : name.shapes));
    }
    static letters::Name read_name(Reader& r, bool as_it_comes = false) {
        const std::string_view name = r.str(handshake::kMaxName);
        return {as_it_comes ? std::string(name) : clean_name(name), letters::shapes_from(r.u8())};
    }
    static void take(Peer& p, const letters::Name& name) { p.name = name.text, p.shapes = name.shapes; }

    static void write_peer(Writer& w, const Peer& p) {
        w.u8(p.id);
        w.bools(p.silent, p.returned);
        w.u64(p.content_hash);
        w.str(p.version, handshake::kMaxVersion);
        write_name(w, p.called());
    }
    static Peer read_peer(Reader& r) {
        Peer p;
        p.id = r.u8();
        r.bools(p.silent, p.returned);
        p.content_hash = r.u64();
        p.version = clean_version(r.str(handshake::kMaxVersion), handshake::kMaxVersion);
        take(p, read_name(r));
        if (p.id >= kMaxPlayers) r.fail();
        return p;
    }

    void receive(double t) {
        passed = started ? t - now : 0;
        now = t;
        if (!hosting && !started) give_up_at = config.join_timeout;
        started = true;
        carry_out_sentences();
        requests.clear();
        transport.receive(t);  // also after the end: goodbyes want an answer
        if (hosting && state == SessionState::Active) {
            answer_knocks();
            drop_guests();
        }
        carry_out_sentences();
        if (hosting || state == SessionState::Ended) return;
        knock();
        ping();
    }

    // ---- what the transport tells

    void on_open(Connection&) override {}

    void on_message(Connection& c, Delivery delivery, bool is_control, Bytes bytes) override {
        if (state == SessionState::Ended) return;
        if (Guest* g = guest_of(c)) admit(*g);
        if (is_control) {
            Reader r(bytes);
            const Control type = Control(r.u8());
            if (hosting) hear_client(c, type, r);
            else hear_host(c, type, r);
            return;
        }
        const PeerId from = id_of(c);
        if (from != kNoPeer && state == SessionState::Active) listener.on_message(from, delivery, bytes);
    }

    void on_silence(Connection& c, bool silent) override {
        const PeerId id = id_of(c);
        if (id == kNoPeer || state != SessionState::Active) return;
        if (!silent) quick_pings = kQuickPings;
        set_silent(id, silent);
        if (hosting && !COOP_MUT("silence_is_not_told")) tell_everybody(Control::Silent, [&](Writer& w) { w.u8(id), w.u8(silent); }, &c);
    }

    void set_silent(PeerId id, bool silent) {
        Peer* p = find(id);
        if (!p || p->silent == silent) return;
        p->silent = silent;
        const Peer copy = *p;
        listener.on_peer_silent(copy);
    }

    /// He is called that from now on.
    void call(PeerId id, const letters::Name& name) {
        Peer* p = find(id);
        if (!p || p->called() == name) return;
        const letters::Name before = p->called();
        take(*p, name);
        const Peer copy = *p;
        if (hosting && !COOP_MUT("new_names_stay_with_the_host"))  // he himself knows it already
            tell_everybody(Control::Renamed, [&](Writer& w) { w.u8(id), write_name(w, name); }, links[id]);
        if (!copy.local) listener.on_peer_renamed(copy, before);
    }

    void rename(std::string_view wanted, letters::Shapes shapes) {
        if (state == SessionState::Ended) return;
        const letters::Name name{clean_name(wanted), shapes};
        if (!COOP_MUT("searchers_find_the_old_name")) config.me.name = name.text, config.me.shapes = shapes;
        if (state == SessionState::Joining) return;  // the next knock says it, and the answer to the welcome
        call(me, name);
        if (!hosting) control(*to_host, Control::Renamed, Delivery::ReliableOrdered, [&](Writer& w) { w.u8(me), write_name(w, name); });
    }

    void tell_host(Bytes about) {
        if (hosting || state == SessionState::Ended || about.size() > handshake::kMostAbout) return;
        config.me.about.assign(about.begin(), about.end());
        if (state == SessionState::Active) say_about();  // else the next knock does, and it stands behind the answer to the welcome
    }

    void say_about() {
        if (COOP_MUT("nothing_new_about_him")) return;
        control(*to_host, Control::About, Delivery::ReliableOrdered, [&](Writer& w) { w.raw(config.me.about); });
    }

    void on_closed(Connection& c, CloseCause cause, u8 code) override {
        if (state == SessionState::Ended) return;
        if (!hosting) {
            forget_host();
            end(cause == CloseCause::Remote      ? (code == kKicked  ? EndReason::Kicked
                                                    : code == kOver  ? EndReason::HostLeft
                                                    : code == kSaved ? EndReason::HostSaved
                                                                     : EndReason::Forgotten)
                : cause == CloseCause::Forgotten ? EndReason::Forgotten
                : cause == CloseCause::Lost      ? EndReason::Lost
                : cause == CloseCause::Overrun   ? EndReason::FellBehind
                                                 : EndReason::BadData);
            return;
        }
        std::erase_if(guests, [&](const Guest& g) { return g.connection == &c; });
        const PeerId id = id_of(c);
        if (id != kNoPeer)
            remove_peer(id, cause == CloseCause::Remote && code == kLeft ? LeaveReason::Left
                            : cause == CloseCause::Overrun               ? LeaveReason::FellBehind
                            : cause == CloseCause::BadData               ? LeaveReason::BadData
                                                                         : LeaveReason::Lost);
    }

    void on_datagram(const Endpoint& from, Bytes body) override {
        if (state == SessionState::Ended) {
            // Nobody is at home any more. That is told to whoever knocks: he can have heard yesterday's word only, that he is not known here.
            handshake::Knock late;
            if (hosting && handshake::read(body, late) && !COOP_MUT("knocks_at_an_empty_house")) transport.send_last_word(from, late.token);
            return;
        }
        if (!hosting) {
            hear_refusal(body);
            return;
        }
        handshake::Question question;
        if (handshake::read(body, question)) {
            handshake::Answer a;
            a.mark = question.mark;
            a.version = my_version();
            a.players = u8(peers.size() + guests.size());
            a.max_players = u8(config.max_players);
            a.has_room = has_room();
            a.host = session_id;
            a.name = config.me.name;
            a.shapes = config.me.shapes;
            a.run = about(question.run);
            send_outside(from, a);
            return;
        }
        // Knocks are answered when everything that has arrived is read: only the last one of each counts.
        Request request;
        request.from = from;
        if (!handshake::read(body, request.knock) || request.knock.token == 0) return;
        const auto same = [&](const Request& r) {
            const u64 install = request.knock.install_id;
            return r.knock.token == request.knock.token || (install != 0 ? r.knock.install_id == install : r.from == from);
        };
        std::erase_if(requests, same);
        requests.push_back(std::move(request));
    }

    template <class Message>
    void send_outside(const Endpoint& to, const Message& message) {
        scratch.clear();
        Writer w(scratch);
        handshake::write(w, message);
        transport.send_outside(to, scratch);
    }
    handshake::Version my_version() const { return {config.me.compat, config.me.game_build, config.me.version}; }

    // ---- host

    /// What is played here hears only who knows it already.
    handshake::RunThere about(u64 asked) const {
        using handshake::RunThere;
        if (asked == 0) return run != 0 && COOP_MUT("the_run_is_told_to_everybody") ? RunThere::Here : RunThere::NotAsked;
        return asked == run || COOP_MUT("any_host_has_the_run") ? RunThere::Here : RunThere::Elsewhere;
    }

    bool has_room() const { return open && int(peers.size() + guests.size()) < config.max_players; }

    void answer_knocks() {
        std::vector<Request> all;
        all.swap(requests);
        for (const Request& r : all) {
            answer(r);
            if (state == SessionState::Ended) return;  // a callback has ended it
        }
    }

    /// The host hears of somebody with another version: both have to do something about it.
    void mention(const Request& request) {
        const handshake::Knock& k = request.knock;
        std::erase_if(mentioned, [&](const Mention& m) { return m.until <= timer(); });
        const auto same = [&](const Mention& m) { return k.install_id != 0 ? m.install_id == k.install_id : m.address == request.from.address; };
        if (!COOP_MUT("every_knock_is_mentioned") && (mentioned.size() >= kMostMentioned || std::any_of(mentioned.begin(), mentioned.end(), same))) return;
        mentioned.push_back({k.install_id, request.from.address, timer() + kMentionAgain});
        const TurnedAway who{clean_name(k.name), clean_version(k.version.text, handshake::kMaxVersion), k.version.game_build, k.shapes};
        COOP_INFO("net: turned away: mod %s, game %u", who.version.c_str(), who.game_build);
        if (!COOP_MUT("turned_away_in_silence")) listener.on_turned_away(who);
    }

    void answer(const Request& request) {
        const handshake::Knock& k = request.knock;
        const auto refuse = [&](RefuseReason reason) {
            handshake::Refusal r;
            r.token = k.token;
            r.reason = u8(reason);
            r.version = my_version();
            r.players = u8(peers.size() + guests.size());
            r.max_players = u8(config.max_players);
            send_outside(request.from, r);
        };
        for (Guest& g : guests)
            if (g.connection->token() == k.token) {
                g.heard_at = timer();
                return;
            }
        for (Connection* c : links)
            if (c && c->token() == k.token) return;
        if (k.version.compat != config.me.compat && !COOP_MUT("versions_do_not_matter")) {
            refuse(RefuseReason::OtherVersion);
            return mention(request);
        }
        const bool known = k.install_id != 0;
        if (known && std::find(banned.begin(), banned.end(), k.install_id) != banned.end()) return refuse(RefuseReason::Kicked);

        // The same player again: his old connection is of no use to him any more. Unless it is well
        // alive; then this is an old knock that was on its way for long.
        PeerId old_number = kNoPeer;
        if (known) {
            for (PeerId i = 1; i < kMaxPlayers; i++) {
                if (!links[i] || installs[i] != k.install_id) continue;
                if (links[i]->silence() < kStillTalking && !COOP_MUT("old_knock_replaces")) {
                    if (!twin_seen) COOP_WARN("net: a knock with the install id of player %u, who is well alive: ignored", unsigned(i));
                    twin_seen = true;
                    return;
                }
                Connection& old = *links[i];
                remove_peer(i, LeaveReason::Lost);
                transport.close(old, kReplaced, true);
                if (state == SessionState::Ended) return;
                break;
            }
            for (size_t i = 0; i < guests.size(); i++)
                if (guests[i].install_id == k.install_id) {
                    transport.close(*guests[i].connection, kReplaced, true);
                    guests.erase(guests.begin() + std::ptrdiff_t(i));
                    break;
                }
            for (const Memory& m : memories)
                if (m.install_id == k.install_id && m.until > timer()) old_number = m.id;
        }
        if (!open && old_number == kNoPeer) return refuse(RefuseReason::Closed);
        const PeerId id = choose_id(k.install_id);
        if (id == kNoPeer) return refuse(RefuseReason::Full);
        Connection* c = transport.open(request.from, k.token, true);
        if (!c) return;

        Guest guest;
        guest.connection = c;
        guest.install_id = k.install_id;
        guest.heard_at = timer();
        guest.peer.id = id;
        take(guest.peer, {clean_name(k.name), k.shapes});
        guest.peer.version = clean_version(k.version.text, handshake::kMaxVersion);
        guest.peer.content_hash = k.content_hash;
        guest.peer.returned = id == old_number;
        if (!COOP_MUT("his_word_comes_after_him")) guest.peer.about = k.about;
        control(*c, Control::Welcome, Delivery::ReliableOrdered, [&](Writer& w) {
            w.u8(id);
            w.u8(u8(config.max_players));
            w.f64(k.sent_at);
            w.f64(now);
            w.u8(guest.peer.returned);
            w.u8(u8(peers.size()));
            for (const Peer& p : peers) write_peer(w, p);
            w.u8(u8(addresses.size()));
            for (const Endpoint& e : addresses) w.u32(e.address), w.u16(e.port);
        });
        guests.push_back(std::move(guest));
        if (COOP_MUT("guest_is_a_peer")) admit(guests.back());
    }

    /// His old number, or one that is kept for nobody, or the one that was given up first.
    PeerId choose_id(u64 install_id) {
        bool taken[kMaxPlayers] = {true};
        for (const Peer& p : peers) taken[p.id] = true;
        for (const Guest& g : guests) taken[g.peer.id] = true;
        PeerId best = kNoPeer;
        double best_until = 1e300;
        for (PeerId id = 1; id < config.max_players; id++) {
            if (taken[id]) continue;
            double until = 0;
            for (const Memory& m : memories) {
                if (m.id != id || m.until <= timer()) continue;
                if (install_id != 0 && m.install_id == install_id && !COOP_MUT("number_is_forgotten")) return id;
                until = m.until;
            }
            if (COOP_MUT("numbers_are_not_kept")) until = 0;
            if (until < best_until) {
                best = id;
                best_until = until;
            }
        }
        return best;
    }

    void admit(const Guest& guest) {
        const Guest g = guest;
        std::erase_if(guests, [&](const Guest& other) { return other.connection == g.connection; });
        links[g.peer.id] = g.connection;
        installs[g.peer.id] = g.install_id;
        std::erase_if(memories, [&](const Memory& m) { return m.id == g.peer.id || (m.install_id == g.install_id && g.install_id != 0); });
        add_peer(g.peer);
        COOP_INFO("net: player %u joined%s", unsigned(g.peer.id), g.peer.returned ? " again" : "");
        tell_everybody(Control::Joined, [&](Writer& w) { write_peer(w, g.peer); }, g.connection);
        listener.on_peer_joined(g.peer);
    }

    void drop_guests() {
        for (size_t i = 0; i < guests.size();) {
            const Guest& g = guests[i];
            if (std::min(timer() - g.heard_at, g.connection->silence()) < kGuestPatience) {
                i++;
                continue;
            }
            transport.close(*g.connection, kReplaced, true);
            guests.erase(guests.begin() + std::ptrdiff_t(i));
        }
    }

    /// Of a connection that is over: for whoever wants to know why.
    void tell_of_the_way_to(PeerId id) {
        if (!links[id] || COOP_MUT("nobody_says_how_it_was")) return;
        const LinkStats s = links[id]->stats();
        COOP_INFO("net: the way to player %u until now: %s; in all %lld datagrams out, %lld in", unsigned(id), in_words(s).c_str(), static_cast<long long>(s.datagrams_out), static_cast<long long>(s.datagrams_in));
    }

    void remove_peer(PeerId id, LeaveReason reason) {
        const Peer* p = find(id);
        if (!p) return;
        const Peer gone = *p;
        tell_of_the_way_to(id);
        links[id] = nullptr;
        peers.erase(peers.begin() + (p - peers.data()));
        if (reason != LeaveReason::Kicked && installs[id] != 0) memories.push_back({installs[id], id, timer() + config.remember_for});
        std::erase_if(memories, [&](const Memory& m) { return m.until <= timer(); });
        installs[id] = 0;
        COOP_INFO("net: player %u is gone: %s", unsigned(id), name_of(reason));
        tell_everybody(Control::Left, [&](Writer& w) { w.u8(id), w.u8(u8(reason)); });
        listener.on_peer_left(gone, reason);
    }

    void carry_out_sentences() {
        while (!sentences.empty() && state == SessionState::Active) {
            const Sentence s = sentences.back();
            sentences.pop_back();
            Connection* c = links[s.id];
            if (!c) continue;
            if (!hosting) {
                transport.close(*c, kLeft, true);
                forget_host();
                end(EndReason::BadData);
                return;
            }
            const bool kicked = s.reason == LeaveReason::Kicked;
            if (kicked && installs[s.id] != 0 && !COOP_MUT("kicked_may_return")) banned.push_back(installs[s.id]);
            transport.close(*c, kicked ? kKicked : kDropped, true);
            remove_peer(s.id, s.reason);
        }
    }

    void hear_client(Connection& c, Control type, Reader& r) {
        if (type == Control::Renamed || (type == Control::Ready && !COOP_MUT("ready_says_no_name"))) {
            const PeerId said = r.u8();  // he speaks for nobody else
            const letters::Name name = read_name(r, COOP_MUT("a_new_name_as_it_comes"));
            if (r.ok()) call(COOP_MUT("he_names_others") ? said : id_of(c), name);
            return;
        }
        if (type == Control::About) {
            const Bytes said = r.rest();
            Peer* p = find(id_of(c));
            if (p && said.size() <= handshake::kMostAbout) p->about.assign(said.begin(), said.end());
            return;
        }
        if (type != Control::Ping) return;
        const double asked = r.f64();
        if (!r.ok()) return;
        control(c, Control::Pong, Delivery::Unreliable, [&](Writer& w) {
            w.f64(asked);
            w.f64(now);
            w.u8(u8(peers.size() - 1));
            for (Peer& p : peers) {
                if (p.id == kHostPeer) continue;
                p.round_trip = links[p.id]->stats().round_trip;
                w.u8(p.id);
                w.u16(u16(std::clamp(p.round_trip * 1000 + 0.5, 0.0, 65535.0)));
            }
        });
    }

    // ---- client

    void keep_addresses(std::span<const Endpoint> all) {
        addresses.clear();
        for (const Endpoint& e : all)
            if (is_single_machine(e) && addresses.size() < kMostAddresses && std::find(addresses.begin(), addresses.end(), e) == addresses.end()) addresses.push_back(e);
    }

    void forget_host() {
        if (state == SessionState::Active) tell_of_the_way_to(kHostPeer);
        if (to_host) host_address = to_host->remote();
        links[kHostPeer] = to_host = nullptr;
    }

    void knock() {
        if (state != SessionState::Joining) return;
        if (timer() >= give_up_at) {
            transport.close(*to_host, kLeft, true);
            forget_host();
            end(EndReason::NoAnswer);
            return;
        }
        if (timer() < next_knock) return;
        next_knock = timer() + kKnockEvery;
        handshake::Knock k;
        k.token = token;
        k.version = my_version();
        k.install_id = config.me.install_id;
        k.content_hash = config.me.content_hash;
        k.sent_at = now;
        k.name = config.me.name;
        k.about = config.me.about;
        k.shapes = config.me.shapes;
        send_outside(host_address, k);
    }

    void hear_refusal(Bytes body) {
        handshake::Refusal r;
        if (state != SessionState::Joining || !handshake::read(body, r) || r.token != token) return;
        refusal.reason = r.reason <= u8(RefuseReason::Kicked) ? RefuseReason(r.reason) : RefuseReason::Closed;
        refusal.version = clean_version(r.version.text, handshake::kMaxVersion);
        refusal.game_build = r.version.game_build;
        refusal.players = r.players;
        refusal.max_players = r.max_players;
        transport.close(*to_host, kLeft, true);
        forget_host();
        end(EndReason::Refused);
    }

    void ping() {
        if (state != SessionState::Active) return;
        clock.advance(passed);
        if (passed > kStillTalking) quick_pings = kQuickPings;  // the host's clock went on, ours may not have
        if (timer() < next_ping) return;
        next_ping = timer() + (quick_pings > 0 ? kQuickPing : kPingEvery);
        if (quick_pings > 0) quick_pings--;
        control(*to_host, Control::Ping, Delivery::Unreliable, [&](Writer& w) { w.f64(now); });
    }

    void hear_host(Connection& c, Control type, Reader& r) {
        if (type == Control::Welcome) {
            if (state == SessionState::Joining) read_welcome(c, r);
            return;
        }
        if (state != SessionState::Active) return;
        switch (type) {
            case Control::Joined: {
                const Peer p = read_peer(r);
                if (!r.ok() || find(p.id)) break;
                add_peer(p);
                listener.on_peer_joined(p);
                break;
            }
            case Control::Left: {
                const PeerId id = r.u8();
                const LeaveReason reason = r.enumeration(LeaveReason::Ended);
                const Peer* p = find(id);
                if (!r.ok() || !p || p->local || id == kHostPeer) break;
                const Peer gone = *p;
                peers.erase(peers.begin() + (p - peers.data()));
                listener.on_peer_left(gone, reason);
                break;
            }
            case Control::Silent: {
                const PeerId id = r.u8();
                const bool silent = r.u8() != 0;
                if (r.ok() && id != me && id != kHostPeer) set_silent(id, silent);
                break;
            }
            case Control::Renamed: {
                const PeerId id = r.u8();
                const letters::Name name = read_name(r);
                if (r.ok()) call(id, name);
                break;
            }
            case Control::Pong: {
                const double asked = r.f64(), host = r.f64();
                const int count = r.u8();
                if (!r.ok()) break;
                clock.answer(asked, host, now);
                for (int i = 0; i < count; i++) {
                    const PeerId id = r.u8();
                    const double round_trip = r.u16() / 1000.0;
                    if (Peer* p = r.ok() ? find(id) : nullptr) p->round_trip = round_trip;
                }
                break;
            }
            default: break;
        }
    }

    void read_welcome(Connection& c, Reader& r) {
        const PeerId id = r.u8();
        r.u8();  // how many players there can be
        const double asked = r.f64(), host = r.f64();
        const bool returned = r.u8() != 0;
        const int count = r.u8();
        std::vector<Peer> others;
        for (int i = 0; i < count && r.ok(); i++) others.push_back(read_peer(r));
        std::vector<Endpoint> elsewhere;
        for (int n = r.remaining() > 0 ? r.u8() : 0; n > 0 && r.ok(); n--) {
            const u32 address = r.u32();
            elsewhere.push_back({address, r.u16()});
        }
        if (!r.ok() || id == kHostPeer || id >= kMaxPlayers || others.empty() || others[0].id != kHostPeer) {
            transport.close(c, kLeft, true);
            forget_host();
            end(EndReason::BadData);
            return;
        }
        keep_addresses(elsewhere);
        me = id;
        links[kHostPeer] = &c;
        clock.answer(asked, host, now);
        peers.clear();
        for (const Peer& p : others)
            if (p.id != id && !find(p.id)) add_peer(p);
        Peer self = my_peer();
        self.returned = returned;
        add_peer(self);
        state = SessionState::Active;
        COOP_INFO("net: joined as player %u%s", unsigned(id), returned ? " again" : "");
        control(c, Control::Ready, Delivery::ReliableOrdered, [&](Writer& w) { w.u8(me), write_name(w, {config.me.name, config.me.shapes}); });
        if (!config.me.about.empty()) say_about();  // it can have changed since he knocked
        const std::vector<Peer> all = peers;
        listener.on_joined();
        for (const Peer& p : all) {
            if (state != SessionState::Active) return;
            if (!p.local) listener.on_peer_joined(p);
        }
    }

    void end(EndReason reason) {
        state = SessionState::Ended;
        end_reason = reason;
        COOP_INFO("net: the session is over: %s", name_of(reason));
        std::vector<Peer> all;
        all.swap(peers);
        for (const Peer& p : all)
            if (!p.local) listener.on_peer_left(p, LeaveReason::Ended);
        listener.on_ended(reason);
    }

    // ---- the end

    void leave(bool saved = false) {
        if (state == SessionState::Ended) return;
        state = SessionState::Ended;
        end_reason = EndReason::Left;
        peers.clear();
        const u8 code = !hosting ? kLeft : saved && !COOP_MUT("saved_sounds_like_gone") ? kSaved : kOver;
        for (Connection*& c : links) {
            if (c) transport.close(*c, code);
            c = nullptr;
        }
        for (const Guest& g : guests) transport.close(*g.connection, code);
        guests.clear();
        // Who was silent just now does not hear it, and who was lost before that is not told.
        if (hosting && !COOP_MUT("the_late_ones_hear_nothing")) transport.last_word(code);
        if (to_host) transport.close(*to_host, code);  // still knocking
        if (!hosting) forget_host();
    }
};

// ------------------------------------------------------------------------------- the outside

Session::Session(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Session::~Session() { impl_->leave(); }  // the transport then says goodbye with the right reason

static bool can_work(const SessionConfig& c) {
    const TransportConfig& t = c.transport;
    return c.max_players >= 2 && c.max_players <= kMaxPlayers && c.join_timeout > 0 && t.silent_after > 0 && t.lost_after > t.silent_after &&
           t.keep_alive > 0 && t.max_message > 0 && t.max_message <= 16 * 1024 * 1024 && t.max_queued > 0 && t.rate.lowest > 0 &&
           t.rate.start >= t.rate.lowest && t.rate.highest >= t.rate.start;
}

std::unique_ptr<Session> Session::host(std::unique_ptr<DatagramSocket> socket, const SessionConfig& config, SessionListener& listener) {
    if (!socket || !can_work(config)) return nullptr;
    return std::unique_ptr<Session>(new Session(std::make_unique<Impl>(std::move(socket), config, listener, true)));
}

std::unique_ptr<Session> Session::join(std::unique_ptr<DatagramSocket> socket, const Endpoint& host, const SessionConfig& config,
                                       SessionListener& listener) {
    if (!socket || !is_single_machine(host) || !can_work(config)) return nullptr;
    auto impl = std::make_unique<Impl>(std::move(socket), config, listener, false);
    impl->host_address = host;
    while (impl->token == 0) impl->token = u32(impl->random.next());
    impl->to_host = impl->transport.open(host, impl->token, false);
    return std::unique_ptr<Session>(new Session(std::move(impl)));
}

void Session::receive(double now) { impl_->receive(now); }
void Session::flush(double now) { impl_->transport.flush(now); }

SessionState Session::state() const { return impl_->state; }
EndReason Session::end_reason() const { return impl_->end_reason; }
const Refusal& Session::refusal() const { return impl_->refusal; }
bool Session::is_host() const { return impl_->hosting; }
PeerId Session::local_id() const { return impl_->me; }
std::span<const Peer> Session::peers() const { return impl_->peers; }
const Peer* Session::find(PeerId id) const { return impl_->find(id); }

SendResult Session::send(PeerId to, Bytes message, Delivery delivery) {
    Connection* c = to < kMaxPlayers && impl_->state == SessionState::Active ? impl_->links[to] : nullptr;
    return c ? impl_->transport.send(*c, message, delivery) : SendResult::NotConnected;
}

u8 Session::send_to_all(Bytes message, Delivery delivery, PeerId except) {
    u8 missed = 0;
    for (PeerId id = 0; id < kMaxPlayers; id++)
        if (impl_->links[id] && id != except && send(id, message, delivery) != SendResult::Ok) missed |= u8(1u << id);
    return missed;
}

size_t Session::send_budget(PeerId to) const { return to < kMaxPlayers && impl_->links[to] ? impl_->links[to]->live_budget() : 0; }
size_t Session::queued(PeerId to) const { return to < kMaxPlayers && impl_->links[to] ? impl_->links[to]->queued() : 0; }
LinkStats Session::link(PeerId to) const { return to < kMaxPlayers && impl_->links[to] ? impl_->links[to]->stats() : LinkStats{}; }

double Session::host_time(double now) const { return impl_->hosting ? now : impl_->clock.at(now); }

void Session::announce_silence(double seconds) { impl_->transport.announce_silence(seconds); }
void Session::look_also_at(std::vector<Endpoint> addresses) {
    if (!is_host()) impl_->transport.look_also_at(std::move(addresses));
}
void Session::rename(std::string_view name, letters::Shapes shapes) { impl_->rename(name, shapes); }
void Session::tell_host(Bytes about) { impl_->tell_host(about); }
bool Session::silence_confirmed() const {
    return std::all_of(std::begin(impl_->links), std::end(impl_->links), [](const Connection* c) { return !c || c->notice_arrived(); });
}

bool Session::drop(PeerId id) {
    if (id >= kMaxPlayers || !impl_->links[id]) return false;
    impl_->sentences.push_back({id, LeaveReason::BadData});
    return true;
}
void Session::set_open(bool open) { impl_->open = open; }
bool Session::kick(PeerId id) {
    if (!impl_->hosting || id >= kMaxPlayers || !impl_->links[id]) return false;
    impl_->sentences.push_back({id, LeaveReason::Kicked});
    return true;
}
void Session::set_run(u64 run) { impl_->run = run; }
void Session::set_addresses(std::span<const Endpoint> addresses) {
    if (impl_->hosting) impl_->keep_addresses(addresses);
}
std::span<const Endpoint> Session::addresses() const { return impl_->addresses; }
u64 Session::lasting_id(PeerId id) const {
    if (!impl_->hosting || id >= kMaxPlayers) return 0;
    return id == kHostPeer ? impl_->config.me.install_id : impl_->installs[id];
}
void Session::leave(bool saved) { impl_->leave(saved); }
bool Session::finished() const { return impl_->state == SessionState::Ended && impl_->transport.connections().empty(); }
void Session::hurry_goodbye() {
    if (impl_->state == SessionState::Ended) impl_->transport.hurry_goodbyes();
}
Endpoint Session::host_address() const { return impl_->to_host ? impl_->to_host->remote() : impl_->host_address; }
bool Session::offline() const { return impl_->transport.offline(); }
Endpoint Session::local() const { return impl_->transport.local(); }

std::string in_words(const LinkStats& s) {
    char text[240];
    std::snprintf(text, sizeof text, "%.0f ms, lost %.1f %% out %.1f %% in, %.1f kB/s out %.1f in, path %.0f kB/s, waiting %zu B, resent %lld", s.round_trip * 1e3, s.loss_out * 100, s.loss_in * 100,
                  s.bytes_out / 1e3, s.bytes_in / 1e3, s.rate / 1e3, s.queued, static_cast<long long>(s.resent));
    return text;
}

std::string explain(const Refusal& refusal, const Identity& me) {
    char text[200];
    const std::string version = clean_version(me.version, handshake::kMaxVersion);
    switch (refusal.reason) {
        case RefuseReason::OtherVersion:
            if (refusal.game_build != me.game_build)
                std::snprintf(text, sizeof text, "The host has version %u of the game, you have %u.", refusal.game_build, me.game_build);
            else if (refusal.version != version)
                std::snprintf(text, sizeof text, "Use the same mod version. Host: %s, you: %s.", refusal.version.c_str(), version.c_str());
            else
                std::snprintf(text, sizeof text, "The host has another build of mod %s, or other game content.", version.c_str());
            break;
        case RefuseReason::Full: std::snprintf(text, sizeof text, "The game is full (%d of %d players).", refusal.players, refusal.max_players); break;
        case RefuseReason::Closed: std::snprintf(text, sizeof text, "The host lets nobody in at the moment."); break;
        case RefuseReason::Kicked: std::snprintf(text, sizeof text, "The host has removed you from this game."); break;
    }
    return text;
}

std::string explain(const TurnedAway& who, const Identity& me) {
    // Behind the name stands what he has to do, and a message is cut at its end.
    constexpr size_t kLongestName = 11;  // letters
    const std::string version = clean_version(me.version, handshake::kMaxVersion);
    const std::string name = letters::called(COOP_MUT("a_long_name_pushes_the_reason_out") ? who.name : letters::cut(who.name, kLongestName), who.shapes);
    if (who.game_build != me.game_build)
        return name + " cannot join: version " + std::to_string(who.game_build) + " of the game, you have " + std::to_string(me.game_build) + ".";
    if (who.version != version) return name + " cannot join: mod " + who.version + ", you have " + version + ". Use the same version.";
    return name + " cannot join: another build of mod " + version + ", or other game content.";
}

}  // namespace coop::net
