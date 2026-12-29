#include "game.hpp"

#include <algorithm>
#include <map>
#include <set>

#include "rep/record.hpp"
#include "rep/wire.hpp"
#include "table.hpp"

namespace coop::rep {

namespace {

constexpr FieldId kFields = 4;

const char* name(Do what) {
    static const char* const names[] = {"spawn", "despawn", "state", "clear", "stream", "move", "claim", "give", "event", "take", "world", "join", "leave", "outage", "doubt"};
    return names[size_t(what)];
}
std::string show(EntityId id) { return testing::format("%d:%u", creator_of(id), counter_of(id)); }

/// Everything a machine asks its registry for has a serial number. It is in the values, the arguments and the
/// events, so that whoever gets one of these knows what it was and what its author believed.
struct Call {
    PeerId who = kNoPeer;
    Do what = Do::Spawn;
    double at = 0;
    EntityId about = kNoEntity;
    FieldId field = 0;
    u32 title = 0;  // of the ownership under which it was written
    Audience audience;
    bool ordered = false;
    bool complete = false;  // everybody was in the world when it was sent
    u32 order = 0;          // a value: when the host has got it, counted over all values; 0: not (yet)
    std::vector<std::pair<EntityId, u32>> group;  // with their titles
    std::vector<std::pair<EntityId, u32>> last;   // a gift: the newest values that the giver has streamed himself
};

/// Between a replicator and its link. Tells a client that its registry is wrong, which it is not: a repair
/// can come at any moment and must leave everything as it is.
class Forger final : public Link {
public:
    explicit Forger(Link& link) : link_(link) {}
    bool doubt[kMaxPeers] = {};

    PeerId self() const override { return link_.self(); }
    double host_time(double now) const override { return link_.host_time(now); }
    void receive(double now, LinkListener& listener) override { link_.receive(now, listener); }
    void send(PeerId to, Channel channel, Bytes message) override {
        if (channel != Channel::Ordered || !doubt[to] || self() != kHost) return link_.send(to, channel, message);
        doubt[to] = false;
        std::vector<u8> more(message.begin(), message.end());
        Writer w(more);
        w.u8(u8(wire::Op::Digest));
        w.varint(1);
        w.u8(kThing);
        w.varint(77);
        w.u64(77);
        link_.send(to, channel, more);
    }
    void flush(double now) override { link_.flush(now); }
    size_t budget(PeerId to) override { return link_.budget(to); }
    size_t max_unreliable() const override { return link_.max_unreliable(); }
    size_t max_reliable() const override { return link_.max_reliable(); }
    void drop(PeerId p) override { link_.drop(p); }

private:
    Link& link_;
};

/// One change of owner as the host has made it. `title`: the serial of the call that caused it.
struct Reign {
    Epoch epoch;
    u32 title;
    PeerId owner;
};

class Player;

class Game {
public:
    Game(const Setup& s, MakeWires make, bool tracing) : setup(s), wires(make(s)), random(mix64(s.seed ^ 0x47)), tracing_(tracing) {
        calls.push_back({});
    }
    Verdict run();

    void fail(const std::string& what) {
        if (!verdict.problem.empty()) return;
        verdict.problem = what;
        note(kNoPeer, "*** " + what);
    }
    void note(PeerId p, const std::string& what) {
        if (tracing_) verdict.trace += p == kNoPeer ? testing::format("  %7.3f     %s\n", now, what.c_str()) : testing::format("  %7.3f  #%d %s\n", now, p, what.c_str());
    }
    u32 call(Call c) {
        c.at = now;
        calls.push_back(std::move(c));
        return u32(calls.size() - 1);
    }
    const Reign* reign(EntityId id, Epoch epoch) const {
        const auto h = reigns.find(id);
        if (h == reigns.end()) return nullptr;
        for (const Reign& r : h->second)
            if (r.epoch == epoch) return &r;
        return nullptr;
    }
    /// He was the owner without a break from the time he wrote under `title` until `epoch`.
    bool still_his(EntityId id, Epoch epoch, PeerId writer, u32 title) const {
        const auto& h = reigns.at(id);
        // A title that he has given himself and that the host has not granted (yet): it was built on another.
        while (std::ranges::none_of(h, [&](const Reign& r) { return r.title == title; })) {
            const Call& c = calls[title];
            const auto before = std::ranges::find(c.group, id, &std::pair<EntityId, u32>::first);
            if (c.who != writer || before == c.group.end()) return false;
            title = before->second;
        }
        for (auto r = h.rbegin(); r != h.rend(); ++r) {
            if (r->epoch > epoch) continue;
            if (r->owner != writer) return false;
            if (r->title == title) return true;
        }
        return false;
    }
    /// This is the newest value that has been streamed of the entity.
    bool has(const Entity& e, u32 value) const {
        const Bytes v = e.stream(calls[value].field);
        if (v.size() < 4) return false;
        return u32(v[0] | v[1] << 8 | v[2] << 16 | v[3] << 24) == value;
    }
    /// All machines are in the world.
    bool complete() const;
    void frame(PeerId p);
    void happen(const Action& a);
    void settle();
    void compare_all();

    const Setup& setup;
    std::unique_ptr<Wires> wires;
    net::Random random;
    double now = 100;
    std::vector<Call> calls;
    std::map<EntityId, std::vector<Reign>> reigns;
    std::unique_ptr<Player> players[kMaxPeers];
    double next_frame[kMaxPeers] = {};
    size_t next_action = 0;
    std::vector<Action> todo[kMaxPeers];
    u32 values_at_host = 0;
    double opened_at = 0;  // the world
    bool calm_course = true;  // nobody has left or joined later, and there was one world only
    Verdict verdict;

private:
    bool tracing_;
};

/// One machine with one feature that knows its world from the callbacks and from what it has done itself.
class Player final : public Listener {
public:
    struct Sample {
        std::vector<u8> value;
        double time = 0;
    };
    struct Thing {
        EntityId id = kNoEntity;
        Kind kind = 0;
        PeerId owner = kNoPeer;
        Epoch epoch = 0;
        u32 title = 0;
        std::map<FieldId, std::vector<u8>> state;
        std::map<FieldId, Sample> stream;
        double moves_until = 0;
        double told_at = 0;  // whose it is, or that something was refused
    };

    Player(Game& game, PeerId id, Link& way) : game_(game), self_(id), link(way), rep(Replicator::create(link, *this, kRules)) {}

    Game& game_;
    const PeerId self_;
    Forger link;
    std::unique_ptr<Replicator> rep;
    std::map<EntityId, std::unique_ptr<Thing>> things;
    std::set<PeerId> others;
    std::set<u32> heard;            // events
    std::map<PeerId, u32> last_from;  // ordered ones
    bool over = false;
    double ready_at = 1e9;
    int doubts = 0;  // that it has been told of
    double out_until = 0;  // the last outage
    bool in_callback = false;
    u32 round = 0;  // of receive()

    struct Moment {
        double time = 0;
        std::vector<std::pair<EntityId, u32>> values;  // with their serials
    };
    std::vector<Moment> moments;   // its last network ticks and what it has streamed in them, see said_now()
    double known[kMaxPeers] = {};  // of the others: Playback::newest

    // ---- helpers

    void fail(const std::string& what) { game_.fail(testing::format("#%d: %s", self_, what.c_str())); }
    void note(const std::string& what) { game_.note(self_, what); }

    static std::vector<u8> value(u32 serial, size_t size) {
        std::vector<u8> v(std::max<size_t>(size, 4));
        for (size_t i = 0; i < v.size(); i++) v[i] = i < 4 ? u8(serial >> (8 * i)) : u8(serial + i);
        return v;
    }
    /// 0 when it is not one of our values.
    u32 serial_of(Bytes v) {
        u32 serial = 0;
        for (size_t i = 0; i < 4 && i < v.size(); i++) serial |= u32(v[i]) << (8 * i);
        if (v.size() < 4 || serial == 0 || serial >= game_.calls.size() || !std::ranges::equal(v, value(serial, v.size()))) {
            fail("a damaged value");
            return 0;
        }
        return serial;
    }
    static const Record& inside(const Entity& e) { return static_cast<const Record&>(e); }
    /// A claim or a gift of ours is under way: the visible owner is the one we expect.
    static bool expected(const Entity& e) { return inside(e).local && inside(e).local->owner_requests > 0; }

    /// Whose it is and since when, as the registry says. Inside of a callback that is more than the callbacks
    /// have told: an operation about several things is applied as a whole before the first of them.
    PeerId owner(const Thing& t) { return rep->find(t.id)->owner; }
    u32 title(const Thing& t) {
        const Entity& e = *rep->find(t.id);
        const Reign* r = expected(e) ? nullptr : game_.reign(t.id, e.epoch);
        return r ? r->title : t.title;
    }

    Thing* thing(const Entity& e) {
        const auto t = things.find(e.id);
        if (t == things.end() || e.user != t->second.get()) {
            fail("a callback about " + show(e.id) + ", which it does not know");
            return nullptr;
        }
        return t->second.get();
    }
    Thing& make(Entity& e) {
        auto& t = things[e.id] = std::make_unique<Thing>();
        t->id = e.id;
        t->kind = e.kind;
        e.user = t.get();
        return *t;
    }
    /// The host writes down in which order it gets values, and whether each was from the owner of that time.
    /// Everything that can be read is looked at, because a callback can end what the next one is about.
    void take_down(const Entity& e, Epoch epoch) {
        if (self_ != kHost) return;
        const auto value = [&](FieldId, Bytes v) {
            Call& c = game_.calls[serial_of(v)];
            if (c.order != 0) return;
            c.order = ++game_.values_at_host;
            if (c.who != kHost && !game_.still_his(e.id, epoch, c.who, c.title)) fail(testing::format("value %u of #%d for %s counted, although it was not his", serial_of(v), c.who, show(e.id).c_str()));
        };
        e.each_state(value);
        e.each_stream([&](FieldId f, Bytes v, double) { value(f, v); });
    }
    /// A value that can be seen now, in the place of `before` (0: of none). All machines see the values in the
    /// order in which the host has got them, some leave out some.
    void see(const Entity& e, u32 serial, u32 before) {
        if (serial == 0 || serial == before) return;
        const Call& c = game_.calls[serial];
        if (c.about != e.id) fail("the value of something else");
        if (c.who == self_ && c.order == 0) return;
        if (c.order == 0) fail(testing::format("value %u of #%d for %s has not come from the host", serial, c.who, show(e.id).c_str()));
        if (before && game_.calls[before].order > c.order) fail(testing::format("%s went back from %u to %u", show(e.id).c_str(), before, serial));
    }
    /// It has written this value itself.
    void wrote(Bytes v) {
        if (self_ == kHost && !v.empty()) game_.calls[serial_of(v)].order = ++game_.values_at_host;
    }
    /// The one function of a level-triggered feature: everything as it is now.
    void look(Entity& e, Thing& t) {
        t.told_at = game_.now;
        t.owner = e.owner;
        const auto states = std::move(t.state);
        const auto streams = std::move(t.stream);
        t.state.clear();
        t.stream.clear();
        e.each_state([&](FieldId f, Bytes v) {
            const auto old = states.find(f);
            see(e, serial_of(v), old == states.end() ? 0 : serial_of(old->second));
            t.state[f].assign(v.begin(), v.end());
        });
        e.each_stream([&](FieldId f, Bytes v, double time) {
            const auto old = streams.find(f);
            see(e, serial_of(v), old == streams.end() || old->second.value.empty() ? 0 : serial_of(old->second.value));
            t.stream[f] = {{v.begin(), v.end()}, time};
        });
        t.epoch = e.epoch;
        if (expected(e) || !e.confirmed) return;
        if (const Reign* r = game_.reign(e.id, e.epoch))
            t.title = r->title;
        else
            fail(testing::format("%s has an owner since %u, which the host does not know", show(e.id).c_str(), e.epoch));
    }

    /// After every receive() and after everything it does itself: what the feature shows is what the registry says.
    void compare() {
        size_t seen = 0;
        for (const KindRules& k : kRules)
            rep->each(k.kind, [&](Entity& e) {
                seen++;
                const auto at = things.find(e.id);
                if (at == things.end() || e.user != at->second.get()) return fail(show(e.id) + " came without a callback");
                Thing& t = *at->second;
                if (expected(e) || !e.confirmed) t.told_at = game_.now;  // no callback comes with the answer
                if (t.owner != e.owner) return fail(testing::format("%s belongs to %d and not to %d, and there was no callback", show(e.id).c_str(), e.owner, t.owner));
                size_t fields = 0;
                e.each_state([&](FieldId f, Bytes v) {
                    fields++;
                    const auto s = t.state.find(f);
                    if (s == t.state.end() || !std::ranges::equal(s->second, v)) fail(testing::format("state %s.%d has changed without a callback", show(e.id).c_str(), f));
                });
                if (fields != t.state.size()) fail("a state of " + show(e.id) + " has gone without a callback");
                fields = 0;
                e.each_stream([&](FieldId f, Bytes v, double time) {
                    fields++;
                    const auto s = t.stream.find(f);
                    if (s == t.stream.end() || s->second.time != time || !std::ranges::equal(s->second.value, v))
                        fail(testing::format("stream %s.%d has changed without a callback", show(e.id).c_str(), f));
                });
                if (fields != t.stream.size()) fail("a stream of " + show(e.id) + " has gone without a callback");
                if (e.confirmed && !expected(e)) {
                    const Reign* r = game_.reign(e.id, e.epoch);
                    if (!r || r->title != t.title || r->owner != e.owner) fail(show(e.id) + " has got a new owner without a callback");
                }
            });
        if (seen != things.size()) fail("something has gone without a callback");
    }

    /// It has streamed this, or nothing (0). Written down if it is one of its network ticks, and the thing surely its own.
    void said_now(const Entity& e, FieldId f, u32 serial) {
        if (!rep->network_tick() || !e.confirmed || expected(e)) return;
        auto& values = this_moment().values;
        std::erase_if(values, [&](const auto& v) { return v.first == e.id && game_.calls[v.second].field == f; });
        if (serial) values.push_back({e.id, serial});
    }
    Moment& this_moment() {
        if (moments.size() > 100) moments.erase(moments.begin(), moments.begin() + 50);
        if (moments.empty() || moments.back().time != rep->host_time()) moments.push_back({rep->host_time(), {}});
        return moments.back();
    }
    /// Whoever takes it for known what somebody has said at a moment has got everything that he said then. Only when
    /// an operation about the thing itself is under way, a value can be in it or still wait for it.
    void check_what_is_known() {
        for (PeerId p = 0; p < kMaxPeers; p++) {
            const double newest = rep->playback(p).newest;
            Player* author = game_.players[p].get();
            if (p == self_ || !author || std::exchange(known[p], newest) == newest) continue;
            // Times before the opening of the world are sent as that one: a clock may be a little behind.
            if (author->moments.empty() || newest < author->moments[0].time || newest < game_.opened_at + 0.0001) continue;
            const auto said = std::ranges::find_if(author->moments, [&](const Moment& m) { return std::abs(m.time - newest) < 0.00006; });  // sent in steps of 0.1 ms
            if (said == author->moments.end()) {
                fail(testing::format("%.4f is not one of the network ticks of #%d", newest, p));
                continue;
            }
            if (rep->stats().resyncs < u64(doubts) || game_.now < out_until + 1) continue;
            for (const auto& [id, serial] : said->values)
                if (!has_value_of(said->time, id, serial, *author)) fail(testing::format("it takes %.4f of #%d for known, and has not got value %u of %s", newest, p, serial, show(id).c_str()));
        }
    }
    bool has_value_of(double time, EntityId id, u32 serial, Player& author) {
        const Call& c = game_.calls[serial];
        const auto agreed = [&](Player& p) {
            const Entity* e = p.rep->find(id);
            return e && e->confirmed && !expected(*e) && p.title(*p.things[id]) == c.title;
        };
        if (!agreed(*this) || !agreed(author) || !agreed(*game_.players[kHost])) return true;
        // The host waits until he has heard that this machine knows the owner.
        if (game_.now < things[id]->told_at + 1 || author.things[id]->told_at >= c.at) return true;
        return rep->find(id)->stream_time(c.field) > time - 0.0001;
    }

    // ---- callbacks

    void world_opened() override {
        note(testing::format("  world %d", rep->world()));
        if (self_ == kHost) game_.opened_at = rep->host_time();
        things.clear();
        for (const KindRules& k : kRules) rep->each(k.kind, [&](Entity&) { fail("a new world that is not empty"); });
        ready_at = game_.now + game_.random.unit() * game_.setup.loading;
    }
    void resynced() override {
        note("  repaired");
        if (rep->stats().resyncs > u64(doubts)) fail("a repair");
        // What it had asked for is void, and nobody has told it so.
        for (const auto& [id, t] : things) look(*rep->find(id), *t);
    }
    void ended() override {
        note("  ended");
        over = true;
    }
    void spawned(Entity& e) override {
        note(testing::format("  spawned %s of %d", show(e.id).c_str(), e.owner));
        if (e.user || things.contains(e.id)) return fail("spawned() for " + show(e.id) + ", which it knows");
        if (rep->find(e.id) != &e) return fail("spawned() for something that cannot be found");
        const u32 made = serial_of(e.info());
        if (!made) return;
        const Call& c = game_.calls[made];
        if (c.what != Do::Spawn || c.about != e.id) fail("the wrong info");
        if (self_ == kHost) game_.reigns[e.id].push_back({e.epoch, made, e.owner});
        take_down(e, e.epoch);
        look(e, make(e));
        react(e);
    }
    void despawned(Entity& e) override {
        note("  despawned " + show(e.id));
        Thing* t = thing(e);
        if (!t) return;
        if (rep->find(e.id)) fail("despawned() for something that can be found");
        if (self_ == kHost && e.owner != kHost) {
            // Its owner has ended it while he was the owner, or he has left.
            const bool asked = std::ranges::any_of(game_.calls, [&](const Call& c) {
                return c.what == Do::Despawn && c.about == e.id && c.who == e.owner && c.title == t->title;
            });
            if (!asked && !(e.kind == kBody && rep->phase(e.owner) == PeerPhase::Absent)) fail(show(e.id) + " was ended by somebody who was not its owner");
        }
        things.erase(e.id);
        react(e);
    }
    void owner_changed(Entity& e, PeerId before, Bytes args) override {
        const u32 serial = args.empty() ? 0 : serial_of(args);
        note(testing::format("  owner %s: %d -> %d (%u)", show(e.id).c_str(), before, e.owner, serial));
        Thing* t = thing(e);
        if (!t) return;
        if (self_ == kHost) crown(e, before, serial);
        if (before != t->owner && !touched_) fail("owner_changed() with the wrong owner before");
        take_down(e, t->epoch);
        look(e, *t);
        react(e);
    }
    /// The host writes down who owns what since when, and whether the one who wanted it so could want it.
    void crown(Entity& e, PeerId before, u32 serial) {
        if (game_.reign(e.id, e.epoch)) return;
        if (serial == 0) {
            if (rep->phase(before) != PeerPhase::Absent) fail("a new owner without arguments");
            game_.reigns[e.id].push_back({e.epoch, game_.call({before, Do::Leave, 0, e.id}), e.owner});
            return;
        }
        const Call& c = game_.calls[serial];
        for (const auto& [id, title] : c.group) {
            Entity* g = rep->find(id);
            if (!g || g->epoch != e.epoch) {
                fail("a group was not changed as a whole");
                continue;
            }
            Thing* other = things.contains(id) ? things[id].get() : nullptr;
            if (other) take_down(*g, other->epoch);
            const u32 is = other ? other->title : 0;
            if (is != title) fail(testing::format("%s of %s by #%d counted, although he did not know who owned it", name(c.what), show(id).c_str(), c.who));
            for (const auto& [what, value] : c.last)
                if (what == id && !game_.has(*g, value) && game_.still_his(id, other->epoch, c.who, game_.calls[value].title))
                    fail(testing::format("a gift of #%d without his last value %u for %s", c.who, value, show(id).c_str()));
            game_.reigns[id].push_back({e.epoch, serial, g->owner});
        }
    }
    void state_changed(Entity& e, FieldId f) override {
        const Bytes v = e.state(f);
        const u32 serial = v.empty() ? 0 : serial_of(v);
        note(testing::format("  state %s.%d = %u", show(e.id).c_str(), f, serial));
        Thing* t = thing(e);
        if (!t) return;
        take_down(e, e.epoch);
        if (serial) {
            const auto old = t->state.find(f);
            if (game_.calls[serial].field != f) fail("the wrong state");
            see(e, serial, old == t->state.end() ? 0 : serial_of(old->second));
            t->state[f].assign(v.begin(), v.end());
        } else {
            t->state.erase(f);
        }
        react(e);
    }
    void streamed(Entity& e, FieldId f) override {
        const Bytes v = e.stream(f);
        const u32 serial = v.empty() ? 0 : serial_of(v);
        note(testing::format("  stream %s.%d = %u", show(e.id).c_str(), f, serial));
        Thing* t = thing(e);
        if (!t) return;
        take_down(e, e.epoch);
        const auto old = t->stream.find(f);
        const u32 before = old == t->stream.end() ? 0 : serial_of(old->second.value);
        if (e.owner == self_ && before && game_.calls[before].title == t->title && game_.calls[before].who == self_)
            fail(testing::format("stream %s.%d, written here, was replaced", show(e.id).c_str(), f));
        if (serial) {
            if (game_.calls[serial].field != f) fail("the wrong stream");
            see(e, serial, before);
            t->stream[f] = {{v.begin(), v.end()}, e.stream_time(f)};
        } else {
            t->stream.erase(f);
        }
        react(e);
    }
    void refused(std::span<Entity* const> group, Bytes args) override {
        std::string all;
        for (Entity* e : group) all += " " + show(e->id);
        note(testing::format("  refused%s (%u)", all.c_str(), args.empty() ? 0 : serial_of(args)));
        if (group.empty()) fail("refused() about nothing");
        for (Entity* e : group)
            if (Thing* t = thing(*e)) look(*e, *t);
        react(*group[0]);
    }
    void event(Entity* about, EventKind kind, Bytes b, PeerId from, double time) override {
        const u32 serial = serial_of(b);
        note(testing::format("  event %u about %s from %d", serial, about ? show(about->id).c_str() : "nothing", from));
        if (!serial) return;
        game_.verdict.events++;
        const Call& c = game_.calls[serial];
        if (c.what != Do::Event || c.who != from || c.about != (about ? about->id : kNoEntity) || kind != 7) return fail("the wrong event");
        if (about && !thing(*about)) return;
        if (!heard.insert(serial).second) fail(testing::format("event %u came twice", serial));
        if (c.ordered) {
            u32& last = last_from[from];
            if (serial < last) fail(testing::format("event %u came after %u", serial, last));
            last = serial;
        } else if (game_.now - c.at > 1.1 + 2 * game_.wires->clock_error()) {
            fail("a loose event came very late");
        }
        if (std::abs(time - c.at) > game_.wires->clock_error()) fail("an event with the wrong time");
        if (c.audience.to == Audience::To::Others && from == self_) fail("an event for others came back");
        if (c.audience.to == Audience::To::Peer && c.audience.peer != self_) fail("an event for somebody else");
        if (c.audience.to == Audience::To::Owner && inside(*about).confirmed_owner != self_ && c.ordered) fail("an event for the owner, who is somebody else");
        if (about) react(*about);
    }
    void peer_joined(PeerId p) override {
        note(testing::format("  joined %d", p));
        if (p == self_ || !others.insert(p).second) fail("joined twice");
    }
    void peer_left(PeerId p) override {
        note(testing::format("  left %d", p));
        if (!others.erase(p)) fail("left without having joined");
        for (const auto& [id, t] : things)
            if (t->owner == p && !expected(*rep->find(id))) fail(show(id) + " belongs to somebody who has left");
        last_from.erase(p);
    }
    void peer_silent(PeerId p, bool silent) override { note(testing::format("  %s %d", silent ? "silent" : "back", p)); }

    bool approve(PeerId who, std::span<Entity* const> group, Bytes args) override {
        const u32 serial = serial_of(args);
        if (!serial) return false;
        const Call& c = game_.calls[serial];
        if (c.who != who || c.what != Do::Claim || c.group.size() != group.size()) fail("approve() with the wrong arguments");
        const bool yes = double(mix64(serial ^ game_.setup.seed) % 1000) >= 1000 * game_.setup.denied;
        note(testing::format("  approve claim %u of #%d: %s", serial, who, yes ? "yes" : "no"));
        return yes;
    }
    float priority(const Entity& e, PeerId) override { return e.kind == kBody ? 3.0f : 1.0f; }

    // ---- what it does

    void react(Entity& e) {
        if (in_callback || game_.setup.reacts == 0) return;
        const u64 dice = mix64(game_.setup.seed ^ mix64(e.id * 131 + e.epoch * 7 + self_ + round));
        if (double(dice % 10000) >= 10000 * game_.setup.reacts) return;
        static constexpr Do kActs[] = {Do::Claim, Do::Give, Do::State, Do::Despawn, Do::Stream, Do::Event, Do::Spawn};
        in_callback = true;
        act(kActs[mix64(dice) % std::size(kActs)], mix64(dice + 1));
        in_callback = false;
        touched_ = true;
    }

    /// Something it knows; of its own if `own` and there is such a thing.
    Thing* pick(net::Random& r, bool own) {
        std::vector<Thing*> all, mine;
        for (const auto& [id, t] : things) {
            if (!rep->find(id)) continue;  // its callback is still to come
            all.push_back(t.get());
            if (owner(*t) == self_) mine.push_back(t.get());
        }
        const auto& from = own && !mine.empty() ? mine : all;
        return from.empty() ? nullptr : from[size_t(r.below(int(from.size())))];
    }

    void act(Do what, u64 dice) {
        net::Random r(dice);
        switch (what) {
            case Do::Spawn: return spawn(r);
            case Do::Despawn: return despawn(r);
            case Do::State:
            case Do::Clear: return set_state(r, what == Do::Clear);
            case Do::Stream:
                if (Thing* t = pick(r, !r.chance(0.1))) set_stream(*t, FieldId(1 + r.below(kFields)), r);
                return;
            case Do::Move:
                if (Thing* t = pick(r, true)) t->moves_until = game_.now + r.between(0.05, 1);
                return;
            case Do::Claim:
            case Do::Give:
            case Do::Take: return change_owner(what, r);
            case Do::Event: return send_event(r);
            case Do::World:
                if (things.size() < 100 && !in_callback) {
                    game_.calm_course = false;
                    note("opens a world");
                    if (rep->open_world(bytes("next")) == 0) fail("no new world");
                }
                return;
            default: return;
        }
    }

    void spawn(net::Random& r) {
        const Kind kind = Kind(1 + r.below(3));
        if (rep->stats().entities > size_t(game_.setup.crowd)) return;
        const bool may = rep->in_world() && (kind != kFixture || self_ == kHost);
        const u32 serial = game_.call({self_, Do::Spawn});
        std::vector<std::pair<FieldId, std::vector<u8>>> values;
        std::vector<FieldValue> state, stream;
        for (FieldId f = 1; f <= kFields; f++) {
            if (r.chance(0.4)) values.push_back({f, value(game_.call({self_, Do::State, 0, 0, f, serial}), 4)});
            if (r.chance(0.4)) values.push_back({FieldId(f + 100), value(game_.call({self_, Do::Stream, 0, 0, f, serial}), size_t(r.below(30)))});
        }
        for (const auto& [f, v] : values) f > 100 ? stream.push_back({FieldId(f - 100), v}) : state.push_back({f, v});
        const EntityId id = rep->spawn(kind, value(serial, 4), state, stream);
        note(testing::format("spawns %s %s (%u)", kRules[kind - 1].name, id ? show(id).c_str() : "- no", serial));
        if ((id != kNoEntity) != may) fail("spawn() has " + std::string(may ? "failed" : "worked"));
        if (!id) return;
        for (size_t i = serial; i < game_.calls.size(); i++) game_.calls[i].about = id;
        Entity& e = *rep->find(id);
        Thing& t = make(e);
        t.title = serial;
        t.owner = self_;
        t.epoch = e.epoch;
        for (const FieldValue& f : state) t.state[f.field].assign(f.value.begin(), f.value.end()), wrote(f.value);
        for (const FieldValue& f : stream) t.stream[f.field] = {{f.value.begin(), f.value.end()}, e.stream_time(f.field)}, wrote(f.value);
        if (self_ == kHost) game_.reigns[id].push_back({e.epoch, serial, self_});
        for (const FieldValue& f : stream)
            if (std::abs(e.stream_time(f.field) - game_.now) > game_.wires->clock_error()) fail("a first value with the wrong time");
    }

    void despawn(net::Random& r) {
        Thing* t = pick(r, !r.chance(0.2));
        if (!t) return;
        const bool may = rep->in_world() && (self_ == kHost || owner(*t) == self_);
        if (!may || r.chance(0.7)) {
            const EntityId id = t->id;
            game_.call({self_, Do::Despawn, 0, id, 0, title(*t)});
            const bool did = rep->despawn(id);
            note(testing::format("ends %s%s", show(id).c_str(), did ? "" : " - no"));
            if (did != may) fail("despawn() has " + std::string(may ? "failed" : "worked"));
            if (did) things.erase(id);
        }
    }

    void set_state(net::Random& r, bool clear) {
        Thing* t = pick(r, !r.chance(0.2));
        if (!t) return;
        std::vector<std::vector<u8>> values;
        std::vector<FieldValue> fields;
        for (int n = 1 + r.below(3); n > 0; n--) {
            const FieldId f = FieldId(1 + r.below(kFields));
            if (std::ranges::any_of(fields, [&](const FieldValue& v) { return v.field == f; })) continue;
            const bool empty = clear && r.chance(0.7);
            const size_t size = t->kind == kFixture ? 4 : r.chance(0.02) ? 3000 : size_t(r.below(24));
            values.push_back(empty ? std::vector<u8>() : value(game_.call({self_, Do::State, 0, t->id, f, title(*t)}), size));
            fields.push_back({f, values.back()});
        }
        for (size_t i = 0; i < fields.size(); i++) fields[i].value = values[i];
        const bool may = rep->in_world() && owner(*t) == self_;
        const bool did = rep->set_state(t->id, fields);
        std::string all;
        for (const FieldValue& f : fields) all += testing::format(" .%d = %u", f.field, f.value.empty() ? 0 : serial_of(f.value));
        note(testing::format("changes %s%s%s", show(t->id).c_str(), all.c_str(), did ? "" : " - no"));
        if (did != may) fail("set_state() has " + std::string(may ? "failed" : "worked"));
        if (!did) return;
        for (const FieldValue& f : fields) {
            wrote(f.value);
            if (f.value.empty())
                t->state.erase(f.field);
            else
                t->state[f.field].assign(f.value.begin(), f.value.end());
        }
    }

    void set_stream(Thing& t, FieldId f, net::Random& r) {
        const bool may = rep->in_world() && owner(t) == self_;
        const bool empty = r.chance(0.03);
        const auto v = empty ? std::vector<u8>() : value(game_.call({self_, Do::Stream, 0, t.id, f, title(t)}), size_t(r.below(r.chance(0.15) ? 255 : 24)));
        const bool did = rep->set_stream(t.id, f, v, rep->host_time());
        note(testing::format("streams %s.%d = %u%s", show(t.id).c_str(), f, empty ? 0 : serial_of(v), did ? "" : " - no"));
        if (did != may) fail("set_stream() has " + std::string(may ? "failed" : "worked"));
        if (!did) return;
        wrote(v);
        said_now(*rep->find(t.id), f, empty ? 0 : serial_of(v));
        if (empty)
            t.stream.erase(f);
        else
            t.stream[f] = {v, rep->find(t.id)->stream_time(f)};
    }

    void change_owner(Do what, net::Random& r) {
        std::vector<Thing*> group;
        for (int n = r.chance(0.6) ? 1 : 1 + r.below(3); n > 0; n--)
            if (Thing* t = pick(r, what == Do::Give); t && !std::ranges::count(group, t)) group.push_back(t);
        if (group.empty()) return;
        const PeerId to = what == Do::Claim ? self_ : PeerId(r.below(game_.setup.players));
        const bool give = what != Do::Claim;
        if (what == Do::Take && self_ != kHost) return;
        bool may = rep->in_world();
        Call c{self_, give ? Do::Give : Do::Claim};
        std::vector<EntityId> ids;
        std::string all;
        for (Thing* t : group) {
            c.group.push_back({t->id, title(*t)});
            ids.push_back(t->id);
            all += " " + show(t->id);
            if (give)
                rep->find(t->id)->each_stream([&](FieldId, Bytes v, double) {
                    if (const u32 serial = serial_of(v); game_.calls[serial].who == self_) c.last.push_back({t->id, serial});
                });
            if (give ? owner(*t) != self_ && self_ != kHost : t->kind == kBody || inside(*rep->find(t->id)).giving()) may = false;
        }
        if (give && (self_ != kHost && to == self_)) may = false;
        if (give && to != kHost && rep->phase(to) != PeerPhase::InWorld) may = false;
        const u32 serial = game_.call(c);
        const auto args = value(serial, 4);
        note(testing::format("%s%s%s (%u)", give ? "gives" : "claims", all.c_str(), give ? testing::format(" to %d", to).c_str() : "", serial));
        const bool did = give ? rep->give(ids, to, args) : rep->claim(ids, args);
        if (did != may && !(self_ == kHost && !give && !did)) fail(std::string(give ? "give() has " : "claim() has ") + (may ? "failed" : "worked"));
        if (!did) return note("  - no");
        for (Thing* t : group) {
            t->owner = to;
            t->title = serial;
            t->epoch = rep->find(t->id)->epoch;
            if (self_ == kHost) game_.reigns[t->id].push_back({t->epoch, serial, to});
        }
    }

    void send_event(net::Random& r) {
        Thing* t = r.chance(0.7) ? pick(r, false) : nullptr;
        Audience to = r.chance(0.5) ? Audience::others() : r.chance(0.5) ? Audience::owner() : Audience::one(PeerId(r.below(game_.setup.players)));
        Call c{self_, Do::Event};
        c.about = t ? t->id : kNoEntity;
        c.audience = to;
        c.ordered = r.chance(0.5);
        c.complete = game_.complete();
        bool may = rep->in_world();
        if (to.to == Audience::To::Owner && (!t || owner(*t) == self_)) may = false;
        if (to.to == Audience::To::Peer && (to.peer == self_ || rep->phase(to.peer) != PeerPhase::InWorld)) may = false;
        const u32 serial = game_.call(c);
        const bool did = rep->send_event(c.about, 7, value(serial, size_t(r.below(40))), to, c.ordered ? Delivery::Ordered : Delivery::Loose);
        note(testing::format("%s event %u about %s%s", c.ordered ? "ordered" : "loose", serial, t ? show(t->id).c_str() : "nothing", did ? "" : " - no"));
        if (did != may) fail("send_event() has " + std::string(may ? "failed" : "worked"));
        if (!did) game_.calls[serial].who = kNoPeer;
    }

    void frame(double now, std::vector<Action>& todo) {
        round++;
        touched_ = false;
        rep->receive(now);
        compare();
        check_what_is_known();
        if (rep->network_tick()) this_moment();
        if (ready_at <= game_.now && !over) {
            ready_at = 1e9;
            rep->world_ready(rep->world());
        }
        if (over && (rep->in_world() || rep->spawn(kThing, value(1, 4)) != kNoEntity)) fail("it goes on after the end");
        for (const Action& a : todo) act(a.what, a.dice);
        if (rep->network_tick() && rep->in_world()) {
            net::Random r(mix64(round + self_));
            for (const auto& [id, t] : things)
                if (t->moves_until > game_.now && owner(*t) == self_)
                    for (int n = 1 + r.below(2); n > 0; n--) set_stream(*t, FieldId(1 + r.below(kFields)), r);
        }
        if (!todo.empty()) compare();
        todo.clear();
        rep->flush(now + 0.005);  // as in the game, where a frame takes its time
    }

private:
    bool touched_ = false;  // it has done something in a callback of this round
};

// ---- the course of a game

bool Game::complete() const {
    for (PeerId p = 0; p < setup.players; p++)
        if (!players[p] || !players[p]->rep->in_world()) return false;
    return true;
}

void Game::frame(PeerId p) {
    if (!players[p]) {
        Link* link = wires->link(p);
        if (!link) return;
        players[p] = std::make_unique<Player>(*this, p, *link);
        note(p, "is connected");
    }
    if (p == kHost && players[p]->rep->world() == 0 && players[p]->rep->host_time() != 0) players[p]->rep->open_world(bytes("first"));
    players[p]->frame(wires->clock(p, now), todo[p]);
    std::erase_if(complaints, [](const std::string& line) { return line.find("net: a knock with the install id") != line.npos; });
    if (players[p]->doubts > 0) std::erase_if(complaints, [](const std::string& line) { return line.find("differ at") != line.npos || line.find(": digest") != line.npos; });
    if (!complaints.empty()) fail(testing::format("#%d: the log says: %s", p, complaints[0].c_str()));
}

void Game::happen(const Action& a) {
    const PeerId p = a.machine;
    net::Random r(a.dice);
    switch (a.what) {
        case Do::Join:
            if (players[p] && !players[p]->over) return;
            calm_course = false;
            players[p] = nullptr;
            todo[p].clear();
            note(p, "joins");
            return wires->join(p);
        case Do::Leave:
            if (!players[p] || players[p]->over) return;
            calm_course = false;
            note(p, "is lost");
            return wires->lose(p);
        case Do::Outage: {
            const double seconds = r.chance(0.2) ? r.between(3, 5) : r.between(0.05, 1);
            note(p, testing::format("has no network for %.2f s", seconds));
            if (players[p]) players[p]->out_until = now + seconds;
            return wires->outage(p, seconds);
        }
        case Do::Doubt:
            if (!players[p] || !players[0]) return;
            calm_course = false;  // an ordered event that is under way to the host is lost
            players[0]->link.doubt[p] = true;
            players[p]->doubts++;
            return note(p, "will doubt its registry");
        default: todo[p].push_back(a);
    }
}

void Game::compare_all() {
    const Replicator& host = *players[0]->rep;
    for (PeerId p = 0; p < setup.players; p++) {
        if (!players[p] || players[p]->over) continue;
        Player& it = *players[p];
        if (it.rep->stats().requests_waiting != 0) fail(testing::format("#%d still waits for answers", p));
        if (it.rep->stats().resyncs > u64(it.doubts)) fail("a repair");
        if (it.rep->stats().entities != host.stats().entities) fail(testing::format("#%d has %zu entities, the host %zu", p, it.rep->stats().entities, host.stats().entities));
        for (PeerId q = 0; q < kMaxPeers; q++) {
            if (it.rep->phase(q) != host.phase(q)) fail(testing::format("#%d has the wrong phase for %d", p, q));
            const bool there = players[q] && !players[q]->over;  // or lost, and the host has not noticed yet
            if (it.rep->silent(q) && there) fail(testing::format("#%d takes %d for silent", p, q));
            if (q != p && q != kHost && it.others.contains(q) != (host.phase(q) != PeerPhase::Absent)) fail(testing::format("#%d is wrong about who is there", p));
        }
        for (const auto& [id, t] : it.things) {
            const Entity *a = it.rep->find(id), *b = host.find(id);
            if (!a || !b) return fail(testing::format("%s is on #%d but not on the host", show(id).c_str(), p));
            if (a->owner != b->owner || a->epoch != b->epoch || !a->confirmed || a->claiming || Player::inside(*a).local) fail(testing::format("%s is not at rest on #%d", show(id).c_str(), p));
            if (!std::ranges::equal(a->info(), b->info())) fail("different info");
            for (FieldId f = 1; f <= kFields; f++) {
                if (!std::ranges::equal(a->state(f), b->state(f))) fail(testing::format("state %s.%d is different on #%d", show(id).c_str(), f, p));
                if (!std::ranges::equal(a->stream(f), b->stream(f))) fail(testing::format("stream %s.%d is different on #%d", show(id).c_str(), f, p));
                else if (!a->stream(f).empty() && a->stream_time(f) != b->stream_time(f)) fail(testing::format("stream %s.%d has another time on #%d", show(id).c_str(), f, p));
            }
        }
    }
    if (!calm_course) return;
    // Ordered events have reached everybody they were meant for.
    for (u32 serial = 1; serial < calls.size(); serial++) {
        const Call& c = calls[serial];
        if (c.what != Do::Event || !c.ordered || !c.complete || c.who == kNoPeer || (c.about != kNoEntity && !host.find(c.about))) continue;
        if (c.audience.to == Audience::To::Owner) continue;
        for (PeerId p = 0; p < setup.players; p++) {
            if (p == c.who || (c.audience.to == Audience::To::Peer && p != c.audience.peer)) continue;
            const bool hid_it = std::ranges::any_of(calls, [&](const Call& d) { return d.what == Do::Despawn && d.about == c.about && d.who == p; });
            if (!players[p]->heard.contains(serial) && !hid_it) fail(testing::format("event %u did not reach #%d", serial, p));
        }
    }
}

/// Without new actions everything comes to rest, and then all machines say the same.
void Game::settle() {
    // Longer than any time after which something is sent again.
    constexpr double kQuiet = 1.1;
    double quiet_since = std::max(now, wires->calm());
    u64 before = 0;
    const double end = quiet_since + 60;
    while (now - quiet_since < kQuiet) {
        if (now > end) {
            std::string all;
            for (const auto& p : players) {
                if (!p || p->over) continue;
                const Stats s = p->rep->stats();
                all += testing::format("; #%d: %zu requests, %llu ordered, %llu loose bytes, %llu values%s", p->self_, s.requests_waiting, static_cast<unsigned long long>(s.ordered_bytes),
                                       static_cast<unsigned long long>(s.loose_bytes), static_cast<unsigned long long>(s.values), p->rep->in_world() ? "" : ", not in the world");
            }
            return fail("it does not come to rest" + all);
        }
        const double until = now + 0.02;
        while (now < until && verdict.problem.empty()) {
            const PeerId p = PeerId(std::min_element(next_frame, next_frame + setup.players) - next_frame);
            now = std::max(now, next_frame[p]);
            next_frame[p] = now + setup.frame[p];
            wires->at(now);
            frame(p);
        }
        if (!verdict.problem.empty()) return;
        u64 traffic = 0;
        bool rest = wires->idle();
        for (int p = 0; p < setup.players; p++) rest &= players[p] != nullptr;  // else he is still joining
        for (const auto& p : players) {
            if (!p || p->over) continue;
            const Stats s = p->rep->stats();
            traffic += s.ordered_bytes + s.loose_bytes + s.values;
            // Thrown out by the host and not aware of it yet: then he still has to hear it.
            rest &= p->rep->in_world() && s.requests_waiting == 0 && players[0]->rep->phase(p->self_) != PeerPhase::Absent;
        }
        if (!rest || traffic != before) quiet_since = std::max(now, quiet_since);
        before = traffic;
    }
}

Verdict Game::run() {
    complaints.clear();
    for (PeerId p = 0; p < setup.players; p++) {
        next_frame[p] = now + random.unit() * setup.frame[p];
        if (p > 0) wires->join(p);
    }
    const double start = now;
    while (now < start + setup.seconds && verdict.problem.empty()) {
        const PeerId p = PeerId(std::min_element(next_frame, next_frame + setup.players) - next_frame);
        now = next_frame[p];
        wires->at(now);
        while (next_action < setup.actions.size() && setup.actions[next_action].at <= now - start) happen(setup.actions[next_action++]);
        next_frame[p] = now + setup.frame[p] * random.between(0.8, 1.2) + (random.chance(setup.hitch) ? random.between(0.1, 0.5) : 0);
        frame(p);
    }
    if (verdict.problem.empty()) settle();
    if (verdict.problem.empty()) compare_all();
    // Long enough for a digest.
    if (verdict.problem.empty() && setup.seed % 4 == 0) {
        for (const double end = now + 5.5; now < end && verdict.problem.empty(); now += 0.05) {
            wires->at(now);
            for (PeerId p = 0; p < setup.players; p++) frame(p);
        }
        compare_all();
    }
    for (const auto& p : players) {
        if (!p) continue;
        verdict.operations += p->rep->stats().operations;
        verdict.refused += p->self_ == kHost ? p->rep->stats().refused : 0;
        verdict.frames += p->rep->stats().frames;
    }
    return std::move(verdict);
}

// ---- in memory

class MemoryWires final : public Wires {
public:
    explicit MemoryWires(const Setup& s) : net_(mix64(s.seed ^ 0x4E)) {
        net::Random r(mix64(s.seed ^ 0x4C));
        net_.max_unreliable = s.max_unreliable;
        for (int p = 0; p < kMaxPeers; p++) {
            net_.way[p] = s.ways[p];
            net_.rate[p] = s.rate[p];
            offset_[p] = p == 0 ? 0 : r.between(-50, 1000);
            error_[p] = p == 0 ? 0 : r.between(-s.clock_error, s.clock_error);
        }
        links_[0] = net_.host();
    }
    void at(double now) override { net_.now = now; }
    void join(PeerId p) override {
        links_[p] = net_.join(p);
        links_[p]->clock_offset = offset_[p];
        links_[p]->clock_error = error_[p];
    }
    Link* link(PeerId p) override { return net_.connected(p) || p == kHost ? links_[p].get() : nullptr; }
    void lose(PeerId p) override { net_.lose(p, 0.01); }
    void outage(PeerId p, double seconds) override { net_.outage(p, seconds); }
    double calm() override {
        for (Way& w : net_.way) w = {.latency = w.latency};
        return net_.restored();
    }
    bool idle() const override { return net_.idle(); }
    double clock(PeerId p, double now) const override { return now + offset_[p]; }

private:
    MemoryNet net_;
    std::unique_ptr<MemoryLink> links_[kMaxPeers];
    double offset_[kMaxPeers], error_[kMaxPeers];
};

}  // namespace

std::unique_ptr<Wires> memory_wires(const Setup& setup) { return std::make_unique<MemoryWires>(setup); }

Verdict play(const Setup& setup, MakeWires wires, bool trace) { return Game(setup, wires, trace).run(); }

Setup make_setup(u64 seed) {
    net::Random r(mix64(seed));
    Setup s;
    s.seed = seed;
    s.players = 2 + r.below(3);
    s.seconds = r.between(1, 4);
    const auto one_of = [&](std::initializer_list<double> values) { return values.begin()[r.below(int(values.size()))]; };
    const double latency = one_of({0.002, 0.02, 0.06}), loss = one_of({0, 0.02, 0.1, 0.3});
    for (int p = 1; p < s.players; p++) {
        s.ways[p] = {.latency = latency * r.between(0.5, 2), .jitter = one_of({0, 0.01, 0.05}), .loss = loss,
                     .repeat = one_of({0, 0, 0.1}), .late = one_of({0, 0, 0.05, 0.2}), .late_by = one_of({0.1, 0.3, 1})};
        s.rate[p] = s.rate[0] = one_of({0, 0, 0, 40000, 8000});
    }
    s.max_unreliable = r.chance(0.7) ? 1160 : 420;
    s.clock_error = one_of({0, 0.01, 0.05});
    for (double& f : s.frame) f = 1 / one_of({72, 72, 90, 36, 20});
    s.hitch = one_of({0, 0, 0.01});
    s.loading = one_of({0, 0.1, 0.5});
    s.denied = one_of({0, 0.1, 0.4});
    s.reacts = one_of({0, 0.03, 0.15});
    s.crowd = int(one_of({1, 3, 12}));

    // Every game has its own mixture, so that some consist of claims mainly and others of moving things.
    double weight[size_t(Do::Last) + 1], sum = 0;
    for (double& w : weight) w = one_of({0, 1, 1, 3});
    weight[size_t(Do::Spawn)] = 2;
    weight[size_t(Do::Claim)] += 1;
    weight[size_t(Do::World)] *= 0.15;
    for (Do d : {Do::Join, Do::Leave, Do::Outage, Do::Doubt}) weight[size_t(d)] *= 0.25;
    for (double w : weight) sum += w;
    for (int n = 10 + r.below(r.chance(0.2) ? 600 : 150); n > 0; n--) {
        double at = r.unit() * sum;
        size_t what = 0;
        while (what < size_t(Do::Last) && at >= weight[what]) at -= weight[what++];
        const bool to_client = Do(what) >= Do::Join;
        const PeerId p = Do(what) == Do::World || Do(what) == Do::Take ? kHost : to_client ? PeerId(1 + r.below(s.players - 1)) : PeerId(r.below(s.players));
        s.actions.push_back({r.unit() * s.seconds, p, Do(what), r.next()});
    }
    std::ranges::sort(s.actions, {}, &Action::at);
    return s;
}

Setup shrink(Setup s, MakeWires wires) {
    const auto fails = [&](const Setup& t) { return !play(t, wires).problem.empty(); };
    // First everything that makes a trace hard to read.
    const auto attempt = [&](auto&& change) {
        Setup t = s;
        change(t);
        if (fails(t)) s = std::move(t);
    };
    attempt([](Setup& t) { t.reacts = 0; });
    attempt([](Setup& t) { t.hitch = 0; });
    attempt([](Setup& t) { t.denied = 0; });
    attempt([](Setup& t) { t.loading = 0; });
    attempt([](Setup& t) { for (Way& w : t.ways) w.jitter = 0; });
    attempt([](Setup& t) { for (Way& w : t.ways) w.loss = w.late = w.repeat = 0; });
    attempt([](Setup& t) { for (double& x : t.rate) x = 0; });
    attempt([](Setup& t) { for (double& f : t.frame) f = 1.0 / 72; });
    // Then the actions, in ever smaller pieces.
    for (size_t piece = s.actions.size(); piece > 0; piece = piece > 1 ? piece / 2 : 0)
        for (size_t at = 0; at < s.actions.size();) {
            Setup t = s;
            t.actions.erase(t.actions.begin() + std::ptrdiff_t(at), t.actions.begin() + std::ptrdiff_t(std::min(at + piece, t.actions.size())));
            if (fails(t))
                s = std::move(t);
            else
                at += piece;
        }
    attempt([](Setup& t) { t.players = 2; std::erase_if(t.actions, [](const Action& a) { return a.machine > 1; }); });
    attempt([](Setup& t) { t.players = std::min(t.players, 3); std::erase_if(t.actions, [](const Action& a) { return a.machine > 2; }); });
    return s;
}

std::string describe(const Setup& s) {
    std::string all = testing::format("seed %llu: %d machines, %.1f s, %zu actions, claims denied %.0f %%, reactions %.0f %%, frames up to %zu bytes\n",
                                      static_cast<unsigned long long>(s.seed), s.players, s.seconds, s.actions.size(), 100 * s.denied, 100 * s.reacts, s.max_unreliable);
    for (int p = 1; p < s.players; p++)
        all += testing::format("  way to %d: %.0f ms + %.0f, loss %.0f %%, %.0f bytes/s\n", p, 1000 * s.ways[p].latency, 1000 * s.ways[p].jitter, 100 * s.ways[p].loss, s.rate[p]);
    return all;
}

}  // namespace coop::rep
