// Random evenings. A run depends on its seed only; a failure prints how to repeat it:
//
//   build\host\net\net_tests.exe --filter Fuzz_Sessions --start 123 --seeds 1
//
// Fuzz_Sessions: players come, go, crash, stand still, lose their network, are kicked, while all send
// at random. Nothing may arrive twice, damaged, out of order or in the wrong membership; nobody may be
// thrown out without a reason; and when the network is good again everybody knows the same and
// everything reliable is there.
// Fuzz_Datagrams: datagrams are changed on their way, but stay right on the outside. Nothing is
// promised then, except that nobody crashes, hangs, or takes memory without end, and that new players
// can come afterwards.
#include <cstdlib>

#include "ledger.hpp"
#include "memory_use.hpp"
#include "net/discovery.hpp"
#include "net/handshake.hpp"
#include "session_helpers.hpp"

using namespace coop;
using namespace coop::net;

namespace {

constexpr double kLost = 20;  // seconds of silence until a peer is lost, in these runs

struct Seat;

struct Evening {
    SimNetwork net;
    Random random;
    std::vector<std::unique_ptr<Seat>> seats;  // the host first
    u32 serials = 0;
    u64 tokens;
    std::string trouble;
    int joins = 0, leaves = 0, kicks = 0, crashes = 0, pauses = 0, outages = 0, moves = 0, restarts = 0, losses = 0, renamings = 0;

    explicit Evening(u64 seed) : net(mix64(seed * 2 + 1)), random(mix64(seed * 2)), tokens(mix64(seed) | 1) {}
    bool loud = testing::option("loud") != nullptr;
    void fail(const std::string& what) {
        if (trouble.empty()) trouble = testing::format("at %.2f s: %s", net.now, what.c_str());
    }
    void note(const std::string& what) {
        if (loud) std::printf("    %7.2f %s\n", net.now, what.c_str());
    }
    Seat& host() { return *seats[0]; }
};

/// One machine and whoever plays on it.
struct Seat final : SessionListener {
    Evening& evening;
    const int number;
    u32 address = 0;
    u16 port = 50000;
    std::unique_ptr<Session> session;
    double period = 1 / 72.0, next = 0;
    double clock_offset = 0;
    double still_until = 0;
    bool clock_stands = false;
    double heal_at = 1e9;       // the end of an outage
    bool excused = false;       // too fresh, or nobody could hear him for long: the session may end
    bool doomed = false;        // it will certainly end
    bool banned = false;        // kicked, and the host knows him again
    double good_since = 0;      // host and client run and hear each other since then …
    double last_good = 0;       // … and did so for a while until then
    double rejoin_at = 0;
    bool wants_in = true;
    SentAccount sent[kMaxPlayers];
    ReceivedAccount received[kMaxPlayers];
    bool here[kMaxPlayers] = {};  // who was announced and has not left …
    letters::Name names[kMaxPlayers];  // … and what he was called the last time
    int name = 0;                    // number of the one that he has now
    bool joined = false, ended = false, talkative = true;
    std::vector<u8> scratch;

    Seat(Evening& e, int n) : evening(e), number(n) {}
    bool is_host() const { return number == 0; }
    std::string who() const { return "machine " + std::to_string(number); }
    /// What is said about its signs changes with it.
    letters::Name called() const { return {who() + (name ? ", " + std::to_string(name) : ""), letters::shapes_from(u8((name + number) % 6))}; }
    /// What the host hears about him: it changes with his name.
    std::vector<u8> about() const { return {u8(number), u8(name), u8(name >> 8)}; }
    bool active() const { return session && session->state() == SessionState::Active; }

    void start() {
        SessionConfig c;
        c.me.name = called().text;
        c.me.shapes = called().shapes;
        c.me.install_id = number % 2 ? u64(1000 + number) : 0;
        c.me.about = about();
        c.join_timeout = 8;
        c.transport.lost_after = kLost;
        c.transport.max_queued = 8 * 1024 * 1024;
        c.seed = evening.tokens++;
        session.reset();
        std::fill(std::begin(here), std::end(here), false);
        joined = ended = doomed = false;
        excused = true;
        evening.note(who() + " starts");
        const Endpoint at{address, is_host() ? kDefaultPort : ++port};
        auto socket = evening.net.open_at(at);
        session = is_host() ? Session::host(std::move(socket), c, *this)
                            : Session::join(std::move(socket), {evening.host().address, kDefaultPort}, c, *this);
        if (is_host()) here[0] = joined = true;
    }

    void open_account(PeerId id) {
        sent[id] = {};
        sent[id].serial = ++evening.serials;
        received[id] = {};
    }

    // ---- what the session tells

    void legal(bool ok, const char* what) {
        if (!ok) evening.fail(who() + ": " + what);
    }
    void on_joined() override {
        legal(!joined && !is_host(), "joined twice");
        joined = true;
        evening.note(who() + " is in as " + std::to_string(session->local_id()));
        here[session->local_id()] = true;
        open_account(kHostPeer);
        evening.joins++;
    }
    void on_peer_joined(const Peer& p) override {
        legal(joined && p.id < kMaxPlayers && !here[p.id], "a peer who was there already has joined");
        here[p.id] = true;
        names[p.id] = p.called();
        if (is_host()) open_account(p.id);
    }
    void on_peer_left(const Peer& p, LeaveReason reason) override {
        legal(here[p.id], "a peer has left who was not there");
        here[p.id] = false;
        evening.note(who() + testing::format(": %d has left, reason %d", int(p.id), int(reason)));
        evening.leaves++;
        evening.losses += reason == LeaveReason::Lost;
        legal(reason != LeaveReason::BadData && reason != LeaveReason::FellBehind, "a peer was dropped for a reason that cannot be");
    }
    void on_peer_silent(const Peer& p) override { legal(here[p.id], "silence of a peer who is not there"); }
    void on_peer_renamed(const Peer& p, const letters::Name& before) override {
        legal(here[p.id] && names[p.id] == before && p.called() != before, "a peer is called something else who was not called that");
        names[p.id] = p.called();
        evening.renamings++;
    }
    void on_message(PeerId from, Delivery d, Bytes b) override {
        legal(here[from] && joined && !ended, "a message from somebody who is not there");
        const std::string wrong = received[from].take(d, b);
        if (!wrong.empty()) evening.fail(who() + ": " + wrong);
    }
    void on_ended(EndReason reason) override {
        legal(!ended, "ended twice");
        ended = true;
        evening.note(who() + testing::format(": ended, reason %d%s%s", int(reason), excused ? ", excused" : "", doomed ? ", doomed" : ""));
        if (reason == EndReason::NoAnswer || reason == EndReason::Refused) return;
        legal(excused || doomed, testing::format("the session ended without a reason (%d)", int(reason)).c_str());
    }

    // ---- what he does

    void frame() {
        const double now = evening.net.now;
        if (now < still_until) {
            if (clock_stands) clock_offset -= period;
            return;
        }
        if (!session) return;
        session->receive(now + clock_offset);
        if (active()) {
            for (PeerId id = 0; id < kMaxPlayers; id++) {
                const Peer* p = session->find(id);
                legal((p != nullptr) == here[id] && (!p || p->called() == (p->local ? called() : names[id])), "peers() is not what the callbacks told");
            }
            if (talkative && evening.random.chance(0.3)) talk();
        }
        session->flush(now + clock_offset);
    }
    void talk() {
        Random& r = evening.random;
        const PeerId to = is_host() ? PeerId(1 + r.below(3)) : kHostPeer;
        if (!session->find(to)) return;
        const Delivery d = Delivery(r.below(4));
        size_t size = kLedgerHeader + size_t(r.below(r.chance(0.1) ? 1100 : 100));
        if (d >= Delivery::ReliableOrdered && r.chance(0.02)) size = size_t(1000 + r.below(r.chance(0.1) ? 200000 : 10000));
        const SendResult result = session->send(to, next_message(sent[to], d, size, scratch), d);
        legal(result == SendResult::Ok, "a message was not taken");
    }
};

bool chance_per_second(Random& r, double rate, double seconds) { return r.chance(rate * seconds); }

/// Follows for every client whether his session has a reason to end.
void watch(Evening& e) {
    const double now = e.net.now;
    const auto fine = [&](const Seat& s) { return now >= s.still_until && s.heal_at > 1e8; };
    for (auto& p : e.seats) {
        Seat& s = *p;
        if (!fine(s) || !fine(e.host()) || !s.active()) s.good_since = now;
        if (now - s.good_since > 3) {
            s.last_good = now;
            s.excused = false;
        }
        if (now - s.last_good > kLost - 5) s.excused = true;
    }
}

void act(Evening& e, double seconds) {
    Random& r = e.random;
    Seat& host = e.host();
    for (auto& p : e.seats) {
        Seat& s = *p;
        const double now = e.net.now;
        if (now >= s.heal_at) {
            e.net.cut(s.address, false, false);
            e.net.set_offline(s.address, false);
            s.heal_at = 1e9;
        }
        if (now < s.still_until) continue;
        if (!s.is_host()) {
            if (s.session && s.session->finished() && s.wants_in) {
                s.session.reset();
                s.rejoin_at = now + r.between(0, 3);
            }
            if (!s.session && s.wants_in && now >= s.rejoin_at) s.start();
            if (!s.wants_in && chance_per_second(r, 0.2, seconds)) s.wants_in = true;
        }
        if (s.session && chance_per_second(r, 0.1, seconds)) {
            for (int times = r.chance(0.3) ? 3 : 1; times > 0; times--) {
                s.name++;
                s.session->rename(s.called().text, s.called().shapes);
                s.session->tell_host(s.about());
            }
            e.note(s.who() + " is called " + s.called().text + " now");
        }
        if (s.heal_at > 1e8 && chance_per_second(r, 0.04, seconds)) {
            e.outages++;
            const double length = r.between(0.1, 12);
            e.note(s.who() + testing::format(": outage of %.1f s", length));
            s.heal_at = now + length;
            const int kind = r.below(5);
            if (kind == 0) e.net.set_offline(s.address, true, r.chance(0.5));
            else e.net.cut(s.address, kind != 1, kind != 2);
        }
        if (chance_per_second(r, 0.03, seconds)) {
            e.pauses++;
            const bool too_long = r.chance(0.2);
            s.still_until = now + (too_long ? r.between(kLost + 6, 2 * kLost) : r.between(0.05, kLost * 0.4));
            s.clock_stands = r.chance(0.5);
            e.note(s.who() + testing::format(": stands still for %.1f s%s", s.still_until - now, s.clock_stands ? ", clock too" : ""));
            if (too_long) {
                s.doomed = true;
                if (s.is_host())
                    for (auto& other : e.seats) other->doomed = true;
            }
        }
        if (chance_per_second(r, 0.02, seconds)) {
            e.moves++;
            const u32 fresh = ipv4(10, 0, 1 + u32(r.below(200)), 1 + u32(r.below(250)));
            const bool taken = std::any_of(e.seats.begin(), e.seats.end(), [&](auto& o) { return o->address == fresh; });
            if (!taken && !s.is_host()) {
                e.net.move(s.address, fresh);
                s.address = fresh;
                e.note(s.who() + ": new address");
            }
        }
        if (!s.is_host() && s.session && chance_per_second(r, 0.02, seconds)) {
            if (r.chance(0.5)) {
                e.note(s.who() + " leaves");
                s.session->leave();
                s.wants_in = false;
            } else {  // the program is killed: nobody hears of it
                e.crashes++;
                e.note(s.who() + " crashes");
                e.net.cut(s.address, true, true);
                s.session.reset();
                e.net.cut(s.address, false, false);
                s.heal_at = 1e9;
                s.rejoin_at = now + r.between(0, 5);
            }
        }
    }
    if (host.active() && chance_per_second(r, 0.02, seconds)) {
        const PeerId id = PeerId(1 + r.below(3));
        for (auto& s : e.seats)
            if (!s->is_host() && s->active() && s->session->local_id() == id && host.session->find(id) && host.session->find(id)->name.starts_with(s->who())) {
                s->doomed = true;
                s->banned = s->number % 2 == 1;
                e.note(s->who() + " is kicked");
                e.kicks += host.session->kick(id);
                break;
            }
    }
    if (chance_per_second(r, 0.005, seconds) && e.net.now >= host.still_until) {
        e.restarts++;
        e.note("the host starts anew");
        for (auto& s : e.seats) s->doomed = true, s->banned = false;
        e.net.cut(host.address, true, true);
        host.session.reset();
        e.net.cut(host.address, false, false);
        host.heal_at = 1e9;
        host.start();
    }
    if (chance_per_second(r, 0.1, seconds)) {
        LinkQuality& q = e.net.quality;
        q.min_latency = r.between(0.001, 0.08);
        q.max_latency = q.min_latency + r.between(0, 0.08);
        q.loss = r.chance(0.5) ? 0 : r.between(0, 0.25);
        q.duplicate = r.chance(0.5) ? 0 : r.between(0, 0.1);
        q.late = r.chance(0.5) ? 0 : r.between(0, 0.05);
        q.late_by = r.between(0.05, 3);
        q.burst = r.chance(0.7) ? 0 : r.between(0, 0.02);
        q.burst_end = r.between(0.05, 0.5);
        q.damage = r.chance(0.8) ? 0 : 0.02;
    }
}

void run(Evening& e, double seconds, bool wild) {
    const double end = e.net.now + seconds;
    double next_act = e.net.now;
    while (e.trouble.empty()) {
        Seat* first = e.seats[0].get();
        for (auto& s : e.seats)
            if (s->next < first->next) first = s.get();
        if (first->next > end) break;
        e.net.now = std::max(e.net.now, first->next);
        if (e.net.now >= next_act) {
            if (wild) act(e, 0.05);
            watch(e);
            next_act += 0.05;
        }
        first->next += first->period * (wild && e.random.chance(0.01) ? 8 : 1);
        first->frame();
    }
}

std::string play(u64 seed, Evening& e) {
    const int clients = 1 + int(seed % 4);  // four want in, but there are three places
    for (int i = 0; i <= clients; i++) {
        e.seats.push_back(std::make_unique<Seat>(e, i));
        Seat& s = *e.seats.back();
        s.address = ipv4(10, 0, 0, u32(1 + i));
        s.period = 1 / e.random.between(45, 120);
        s.next = e.random.between(0, 0.01);
        s.clock_offset = e.random.between(-1000, 1000);
        s.rejoin_at = e.random.between(0, 3);
    }
    e.host().start();
    run(e, 60, true);
    if (!e.trouble.empty()) return e.trouble;

    // Everything gets good again.
    e.net.quality = {.min_latency = 0.01, .max_latency = 0.02};
    for (auto& s : e.seats) {
        s->still_until = 0;
        s->heal_at = 1e9;
        e.net.cut(s->address, false, false);
        e.net.set_offline(s->address, false);
    }
    const double end = e.net.now + 45;
    while (e.net.now < end && e.trouble.empty()) {  // who wants in comes in
        for (auto& s : e.seats)
            if (!s->is_host() && s->wants_in && (!s->session || s->session->finished())) s->start();
        run(e, 0.5, false);
    }
    for (auto& s : e.seats) s->talkative = false;
    run(e, 5, false);
    if (!e.trouble.empty()) return e.trouble;

    Seat& host = e.host();
    size_t in = 0, waiting = 0;
    for (auto& p : e.seats) {
        Seat& s = *p;
        if (s.is_host()) continue;
        if (!s.active()) {
            waiting += s.wants_in && !s.banned;
            continue;
        }
        in++;
        if (s.banned) return s.who() + " was kicked and is in again";
        const PeerId id = s.session->local_id();
        const Peer* there = host.session->find(id);
        if (!there || there->called() != s.called()) return s.who() + " believes to be in the session, the host does not";
        if (there->about != s.about()) return s.who() + ": the host has something old about him";
        const std::string down = s.received[0].complete(host.sent[id]), up = host.received[id].complete(s.sent[0]);
        if (!down.empty()) return "host to " + s.who() + ": " + down;
        if (!up.empty()) return s.who() + " to host: " + up;
        if (s.received[0].serial != 0 && s.received[0].serial != host.sent[id].serial) return s.who() + ": accounts of different memberships";
        if (s.session->queued(0) + host.session->queued(id) != 0) return s.who() + ": something is still waiting";
        if (s.session->peers().size() != host.session->peers().size()) return s.who() + ": knows other peers than the host";
        for (const Peer& a : host.session->peers()) {
            const Peer* b = s.session->find(a.id);
            if (!b || b->name != a.name || b->returned != a.returned || !b->about.empty()) return s.who() + ": knows something else about a peer than the host";
            if (b->silent || a.silent) return "somebody is still silent";
        }
        const double error = s.session->host_time(e.net.now + s.clock_offset) - (e.net.now + host.clock_offset);
        if (std::fabs(error) > 0.02) return s.who() + testing::format(": the host's time is off by %.3f s", error);
    }
    if (in + 1 != host.session->peers().size()) return "the host has a peer who is not there";
    if (waiting > 0 && in < 3) return "somebody was not let in although there was room";
    return {};
}

int option(const char* name, int otherwise) {
    const char* text = testing::option(name);
    return text ? std::atoi(text) : otherwise;
}

TEST(Fuzz_Sessions) {
    QuietLog quiet;
    const int start = option("start", 1), seeds = option("seeds", 150);
    int joins = 0, leaves = 0, kicks = 0, crashes = 0, pauses = 0, outages = 0, moves = 0, restarts = 0, losses = 0, renamings = 0, failed = 0;
    for (int seed = start; seed < start + seeds; seed++) {
        Evening e{u64(seed)};
        const std::string trouble = play(u64(seed), e);
        failed += !trouble.empty();
        CHECK_MSG(trouble.empty(), "seed %d: %s\n        again: net_tests.exe --filter Fuzz_Sessions --start %d --seeds 1", seed, trouble.c_str(), seed);
        joins += e.joins, leaves += e.leaves, kicks += e.kicks, crashes += e.crashes, pauses += e.pauses, outages += e.outages, moves += e.moves;
        restarts += e.restarts, losses += e.losses, renamings += e.renamings;
        if (failed == 10) break;
    }
    std::printf("    seeds %d to %d: %d joins, %d leaves, %d kicks, %d crashes, %d standstills, %d outages, %d moves, %d host restarts, %d lost, %d new names heard\n", start,
                start + seeds - 1, joins, leaves, kicks, crashes, pauses, outages, moves, restarts, losses, renamings);
    if (seeds >= 100) CHECK(kicks > 0 && crashes > 0 && pauses > 0 && outages > 0 && moves > 0 && restarts > 0 && losses > 0 && renamings > 0);
}

// ---- datagrams that are changed on their way

/// Changes some of the datagrams that arrive, and makes them right on the outside again.
class HostileSocket final : public DatagramSocket {
public:
    HostileSocket(std::unique_ptr<SimSocket> inner, Random& random, const double& amount) : inner_(std::move(inner)), random_(random), amount_(amount) {}
    Endpoint local() const override { return inner_->local(); }
    SendStatus send(Bytes d, const Endpoint& to) override { return inner_->send(d, to); }
    bool reopen() override { return inner_->reopen(); }

    bool receive(std::span<u8> into, size_t& length, Endpoint& from) override {
        if (!inner_->receive(into, length, from)) return false;
        if (!random_.chance(amount_) || length <= wire::kHeader) {
            if (old_.size() < 64) old_.emplace_back(into.begin(), into.begin() + std::ptrdiff_t(length));
            else if (random_.chance(0.1)) old_[size_t(random_.below(64))].assign(into.begin(), into.begin() + std::ptrdiff_t(length));
            return true;
        }
        std::vector<u8> d(into.begin(), into.begin() + std::ptrdiff_t(length));
        for (int changes = 1 + random_.below(3); changes > 0; changes--) change(d);
        d.resize(std::clamp<size_t>(d.size(), wire::kHeader, wire::kMaxDatagram));
        if (random_.chance(0.9)) {
            const u8 kind = random_.chance(0.95) ? d[6] : u8(1 + random_.below(3));
            Writer w = wire::begin(d, wire::Kind(kind));
            const std::vector<u8> body(d.begin() + wire::kHeader, d.end());
            w.raw(body);
            wire::seal(d, w);
        }
        std::copy(d.begin(), d.end(), into.begin());
        length = d.size();
        return true;
    }

private:
    void change(std::vector<u8>& d) {
        // Mostly behind the token and the packet number, or nothing would get far.
        const size_t first = std::min(d.size() - 1, random_.chance(0.8) ? wire::kHeader + 6 : wire::kHeader);
        const size_t at = first + size_t(random_.below(int(d.size() - first)));
        switch (random_.below(8)) {
            case 0: d[at] ^= u8(1u << random_.below(8)); break;
            case 1: d[at] = u8(random_.next()); break;
            case 2: d.resize(at + 1); break;
            case 3: d.insert(d.begin() + std::ptrdiff_t(at), size_t(1 + random_.below(20)), u8(random_.next())); break;
            case 4: {
                constexpr u8 values[] = {0, 1, 0x7F, 0x80, 0xFF};
                for (size_t i = at; i < std::min(d.size(), at + 1 + size_t(random_.below(4))); i++) d[i] = values[random_.below(5)];
                break;
            }
            case 5: d.erase(d.begin() + std::ptrdiff_t(at), d.begin() + std::ptrdiff_t(std::min(d.size(), at + 1 + size_t(random_.below(8))))); break;
            case 6:  // the end of another one
                if (!old_.empty()) {
                    const std::vector<u8>& o = old_[size_t(random_.below(int(old_.size())))];
                    if (o.size() > at) {
                        d.resize(at);
                        d.insert(d.end(), o.begin() + std::ptrdiff_t(at), o.end());
                    }
                }
                break;
            default:  // an old one again
                if (!old_.empty()) d = old_[size_t(random_.below(int(old_.size())))];
        }
        if (d.empty()) d.push_back(0);
    }

    std::unique_ptr<SimSocket> inner_;
    Random& random_;
    const double& amount_;
    std::vector<std::vector<u8>> old_;
};

/// Only looks whether what it is told can be true.
struct Doubter final : SessionListener {
    Session* session = nullptr;
    bool host = false, joined = false, ended = false;
    bool here[kMaxPlayers] = {};
    std::string trouble;
    long long messages = 0, bytes = 0;

    void legal(bool ok, const char* what) {
        if (!ok && trouble.empty()) trouble = what;
    }
    void on_joined() override {
        legal(!joined && !host, "joined twice");
        joined = true;
        here[session->local_id()] = true;
        legal(session->addresses().size() <= 4 && std::all_of(session->addresses().begin(), session->addresses().end(), is_single_machine), "impossible addresses");
    }
    void on_peer_joined(const Peer& p) override {
        legal(p.id < kMaxPlayers && !here[p.id] && !ended, "joined twice");
        here[p.id % kMaxPlayers] = true;
        legal(p.shapes <= letters::Shapes::HongKong, "shapes of no country");
        legal(!p.name.empty() && p.name.size() <= handshake::kMaxName && p.version.size() <= handshake::kMaxVersion, "a name that is too long");
    }
    void on_peer_left(const Peer& p, LeaveReason r) override {
        legal(here[p.id % kMaxPlayers] && u8(r) <= u8(LeaveReason::Ended), "left without being there");
        here[p.id % kMaxPlayers] = false;
    }
    void on_peer_silent(const Peer& p) override { legal(here[p.id % kMaxPlayers], "silence of nobody"); }
    void on_message(PeerId from, Delivery d, Bytes b) override {
        legal(from < kMaxPlayers && here[from] && u8(d) < 4 && b.size() <= TransportConfig{}.max_message, "an impossible message");
        messages++;
        for (const u8 x : b) bytes += x;  // reads all of it
    }
    void on_ended(EndReason) override { legal(!ended, "ended twice"), ended = true; }
};

std::string storm(u64 seed, long long& messages, int& endings) {
    SimNetwork net(mix64(seed));
    Random random(mix64(seed + 1000000));
    net.quality = {.min_latency = 0.005, .max_latency = 0.02, .loss = 0.02};
    double amount = random.chance(0.3) ? 0.2 : 0.03;
    const Endpoint at{ipv4(10, 0, 0, 1), kDefaultPort};
    struct Player {
        Doubter listener;
        std::unique_ptr<Session> session;
    };
    std::vector<std::unique_ptr<Player>> players;
    u32 next_address = ipv4(10, 0, 1, 1);
    const auto start = [&](size_t i) {
        SessionConfig c;
        c.me.name = "machine " + std::to_string(i);
        c.me.install_id = amount > 0 ? i : 100 + i;  // those of the storm may have been kicked
        c.join_timeout = 3;
        c.seed = mix64(seed * 1000 + next_address) | 1;
        players[i]->session.reset();
        players[i]->listener = {};
        Doubter& l = players[i]->listener;
        auto socket = std::make_unique<HostileSocket>(net.open_at(i == 0 ? at : Endpoint{next_address++, 5000}), random, amount);
        players[i]->session = i == 0 ? Session::host(std::move(socket), c, l) : Session::join(std::move(socket), at, c, l);
        l.session = players[i]->session.get();
        l.host = i == 0;
        l.here[0] = i == 0;
        if (i != 0) return;
        const Endpoint elsewhere[] = {{ipv4(192, 168, 1, 20), 47777}, {ipv4(100, 64, 1, 2), 47777}};
        players[i]->session->set_addresses(elsewhere);
        players[i]->session->set_run(77);
    };
    // Somebody who looks for the run that is played here.
    SearchConfig looking;
    looking.run = 77;
    looking.also = {at};
    looking.ask_every = 0.2;
    const auto search = LanSearch::start(std::make_unique<HostileSocket>(net.open_at({ipv4(10, 0, 2, 1), 5000}), random, amount), looking);
    for (size_t i = 0; i < 4; i++) {
        players.push_back(std::make_unique<Player>());
        start(i);
    }
    std::vector<u8> data(20000);
    for (u8& b : data) b = u8(random.next());
    const long long before = bytes_in_use();
    const auto run = [&](double seconds) -> std::string {
        for (const double end = net.now + seconds; net.now < end;) {
            net.now += 0.014;
            search->update(net.now);
            for (const FoundHost& h : search->hosts())
                if (h.run > RunThere::Elsewhere || h.shapes > letters::Shapes::HongKong || h.name.empty() || h.name.size() > handshake::kMaxName) return "the search has found something impossible";
            for (size_t i = 0; i < players.size(); i++) {
                Session& s = *players[i]->session;
                s.receive(net.now);
                if (!players[i]->listener.trouble.empty()) return players[i]->listener.trouble;
                if (random.chance(0.5)) s.send_to_all(Bytes(data).first(size_t(random.below(random.chance(0.05) ? 20000 : 300))), Delivery(2 + random.below(2)));
                if (random.chance(0.5)) s.send_to_all(Bytes(data).first(size_t(random.below(900))), Delivery(random.below(2)));
                if (i == 0 && amount > 0 && random.chance(0.002)) s.kick(PeerId(1 + random.below(3)));
                s.flush(net.now);
                if (i > 0 && s.state() == SessionState::Ended && random.chance(0.05)) {
                    endings++;
                    messages += players[i]->listener.messages;
                    start(i);
                }
            }
            if (bytes_in_use() - before > 200 * 1024 * 1024) return "takes more and more memory";
        }
        return {};
    };
    std::string trouble = run(20);
    if (!trouble.empty()) return trouble;
    if (players[0]->session->state() != SessionState::Active) return "the host was talked out of his session";

    // The storm is over: whoever was broken off without the host noticing is lost after a minute, and
    // somebody new comes in and is understood.
    amount = 0;
    while (players.size() > 1) players.pop_back();
    trouble = run(65);
    if (!trouble.empty()) return trouble;
    players.push_back(std::make_unique<Player>());
    players.push_back(std::make_unique<Player>());
    start(1), start(2);
    trouble = run(3);
    for (size_t i : {1, 2}) {
        const Session& p = *players[i]->session;
        if (p.state() != SessionState::Active)
            return testing::format("nobody can join after the storm (state %d, end %d, refusal %d, %d peers at the host)", int(p.state()), int(p.end_reason()),
                                   int(p.refusal().reason), int(players[0]->session->peers().size()));
        if (players[i]->listener.messages == 0) return "nothing is heard after the storm";
    }
    for (auto& p : players) messages += p->listener.messages;
    if (search->hosts().size() != 1 || search->hosts()[0].run != RunThere::Here || players[1]->session->addresses().size() != 2) return "nobody finds the run after the storm";
    return trouble;
}

TEST(Fuzz_Datagrams) {
    QuietLog quiet;
    const int start = option("start", 1), seeds = option("seeds", 60);
    long long messages = 0;
    int endings = 0, failed = 0;
    for (int seed = start; seed < start + seeds && failed < 10; seed++) {
        const std::string trouble = storm(u64(seed), messages, endings);
        failed += !trouble.empty();
        CHECK_MSG(trouble.empty(), "seed %d: %s\n        again: net_tests.exe --filter Fuzz_Datagrams --start %d --seeds 1", seed, trouble.c_str(), seed);
    }
    std::printf("    seeds %d to %d: %lld messages, %d sessions broken off\n", start, start + seeds - 1, messages, endings);
    CHECK(messages > 1000LL * seeds && endings > seeds / 2);
}

}  // namespace
