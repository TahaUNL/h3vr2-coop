// A fight in a typical level, with made-up values of the sizes that docs/BODIES.md, ENEMIES.md, ITEMS.md and
// COMBAT.md give: what it costs in traffic and time, and that it takes no memory from the system.
#include <malloc.h>

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <new>

#include "game.hpp"
#include "rep/replicator.hpp"
#include "testing.hpp"

namespace {
thread_local long long g_allocations = 0;
}

void* operator new(std::size_t size) {
    void* p = std::malloc(size ? size : 1);
    if (!p) throw std::bad_alloc();
    g_allocations++;
    return p;
}
void operator delete(void* p) noexcept { std::free(p); }
void* operator new[](std::size_t size) { return operator new(size); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

using namespace coop;
using namespace coop::rep;

namespace {

constexpr int kPlayers = 4;

// ---- links that keep their memory

class Pipe {
public:
    void put(double at, Channel channel, Bytes b) {
        if (read_ > 65536 && 2 * read_ > bytes_.size()) {
            bytes_.erase(bytes_.begin(), bytes_.begin() + std::ptrdiff_t(read_));
            read_ = 0;
        }
        const Head h{at, u32(b.size()), channel};
        const u8* const head = reinterpret_cast<const u8*>(&h);
        bytes_.insert(bytes_.end(), head, head + sizeof h);
        bytes_.insert(bytes_.end(), b.begin(), b.end());
    }
    template <class F>
    void take(double now, F&& f) {
        while (read_ < bytes_.size()) {
            Head h;
            std::memcpy(&h, bytes_.data() + read_, sizeof h);
            if (h.at > now) return;
            const size_t at = read_ + sizeof h;
            read_ = at + h.size;
            f(h.channel, Bytes(bytes_).subspan(at, h.size));
        }
    }

private:
    struct Head {
        double at;
        u32 size;
        Channel channel;
    };
    std::vector<u8> bytes_;
    size_t read_ = 0;
};

class PipeLink final : public Link {
public:
    Pipe (*pipes)[kMaxPeers] = nullptr;  // [from][to]
    PeerId id = 0;
    double now = 0;
    bool told = false;

    PeerId self() const override { return id; }
    double host_time(double t) const override { return t; }
    void receive(double t, LinkListener& listener) override {
        now = t;
        if (id == kHost && !told)
            for (PeerId p = 1; p < kPlayers; p++) listener.on_joined(p);
        told = true;
        for (PeerId p = 0; p < kPlayers; p++) pipes[p][id].take(now, [&](Channel c, Bytes b) { listener.on_message(p, c, b); });
    }
    void send(PeerId to, Channel channel, Bytes message) override { pipes[id][to].put(now + 0.03, channel, message); }
    void flush(double) override {}
    size_t budget(PeerId) override { return 1 << 16; }
    size_t max_unreliable() const override { return 1160; }
    size_t max_reliable() const override { return 1 << 20; }
    void drop(PeerId p) override { CHECK_MSG(false, "dropped %d", p); }
};

// ---- the level

constexpr Kind kPlayer = 1, kItem = 2, kEnemy = 3, kDoor = 4;
constexpr KindRules kLevel[] = {
    {.kind = kPlayer, .name = "player", .anyone_creates = true, .when_owner_leaves = KindRules::Orphan::Despawn},
    {.kind = kItem, .name = "item", .anyone_creates = true, .claimable = true},
    {.kind = kEnemy, .name = "enemy"},
    {.kind = kDoor, .name = "door"},
};
enum : FieldId { kPose = 1, kLeft, kRight, kLeftFingers, kRightFingers, kRound = 8, kPart = 32 };
enum : FieldId { kPlace = 1, kContent, kLook, kMarks };
enum : EventKind { kShot = 1, kHit, kResult, kSound };

struct Mix {
    const char* name;
    int enemies = 28, items = 300, doors = 60;
    bool bodies = true, guns = true, shooting = true, things = true;
};

class Actor final : public Listener {
public:
    Actor(Link& link, const Mix& mix) : rep(Replicator::create(link, *this, kLevel)), mix_(mix), self_(link.self()), dice_(u64(self_) + 7) {
        for (u8& b : noise_) b = u8(dice_.below(256));
    }

    std::unique_ptr<Replicator> rep;

    void world_opened() override { rep->world_ready(rep->world()); }
    void streamed(Entity& e, FieldId f) override { seen_ += e.stream(f).size(); }
    void event(Entity* about, EventKind kind, Bytes, PeerId from, double) override {
        if (kind != kHit || self_ != kHost || !about) return;
        rep->set_state(about->id, kMarks, value(300));
        rep->send_event(about->id, kResult, value(24), Audience::one(from), Delivery::Loose);
    }

    void furnish() {
        for (int i = 0; i < mix_.enemies; i++) {
            enemies_[i] = rep->spawn(kEnemy, value(24), {}, {});
            const FieldValue look[] = {{kLook, value(12)}}, pose[] = {{kPose, value(13)}};
            weapons_[i] = rep->spawn(kItem, value(12), look, pose);
        }
        for (int i = 0; i < mix_.items; i++) {
            const FieldValue content[] = {{kPlace, value(16)}, {kContent, value(i % 4 ? 20 : 600)}}, pose[] = {{kPose, value(13)}};
            rep->spawn(kItem, value(12), content, pose);
        }
        for (int i = 0; i < mix_.doors; i++) {
            const FieldValue at[] = {{kPlace, value(3)}};
            doors_[i] = rep->spawn(kDoor, value(12), at, {});
        }
    }

    void frame(double now) {
        if (!rep->in_world()) return;
        if (!body_) {
            body_ = rep->spawn(kPlayer, value(4), {}, {});
            const FieldValue content[] = {{kContent, value(900)}, {kLook, value(60)}};
            gun_ = rep->spawn(kItem, value(12), content, {});
            magazine_ = rep->spawn(kItem, value(12), content, {});
        }
        const bool shooting = mix_.shooting && std::fmod(now + self_ * 1.3, 6) < 2;
        if (rep->network_tick()) {
            tick_++;
            if (mix_.bodies) body();
            if (mix_.guns) {
                write(gun_, kPose, 13);
                write(magazine_, kPose, 13);
                for (FieldId part = 0; part < 4 && shooting; part++) write(gun_, FieldId(kPart + 3 * part), part ? 3 : 7);
                for (FieldId round = 0; round < 2 && shooting; round++) write(gun_, FieldId(kRound + round), 9);
            }
            if (mix_.things) things(now);
            if (self_ == kHost) host();
        }
        if (shooting && now >= next_shot_) shoot(now);
        if (mix_.things && dice_.chance(0.07)) rep->send_event(kNoEntity, kSound, value(18), Audience::others(), Delivery::Loose);
    }

private:
    Bytes value(size_t size) { return Bytes(noise_).subspan(size_t(dice_.below(int(sizeof noise_ - size))), size); }
    bool write(EntityId id, FieldId f, size_t size) { return rep->set_stream(id, f, value(size), rep->host_time()); }

    void body() {
        write(body_, kPose, 19);
        write(body_, kLeft, 17);
        write(body_, kRight, 17);
        if (tick_ % 60 < 30 && tick_ % 2 == 0) write(body_, tick_ % 4 ? kLeftFingers : kRightFingers, 62);
    }
    void shoot(double now) {
        next_shot_ = now + 0.1;
        rep->send_event(gun_, kShot, value(42), Audience::others(), Delivery::Loose);
        rep->set_state(magazine_, kLook, value(48));
        if (!dice_.chance(0.6)) return;
        EntityId target = kNoEntity;
        int left = dice_.below(std::max(mix_.enemies, 1));
        rep->each(kEnemy, [&](Entity& e) {
            if (left-- == 0) target = e.id;
        });
        if (self_ != kHost && target) rep->send_event(target, kHit, value(97), Audience::owner(), Delivery::Ordered);
        if (self_ == kHost && target) rep->set_state(target, kMarks, value(300));
    }
    /// Takes something, throws it, takes the next; makes things and uses them up.
    void things(double now) {
        if (now >= next_grab_) {
            next_grab_ = now + dice_.between(1.5, 3);
            if (thrown_) rep->set_state(thrown_, kPlace, value(16));
            thrown_ = kNoEntity;
            int left = dice_.below(mix_.items);
            rep->each(kItem, [&](Entity& e) {
                if (left-- == 0 && e.info().size() == 12 && e.owner == kHost) thrown_ = e.id;
            });
            if (thrown_ && !rep->claim({&thrown_, 1}, value(3))) thrown_ = kNoEntity;
        }
        if (thrown_ && next_grab_ - now > 0.7 && !write(thrown_, kPose, 13)) thrown_ = kNoEntity;
        if (now < next_made_) return;
        next_made_ = now + dice_.between(0.5, 1.5);
        EntityId& oldest = made_[made_count_++ % std::size(made_)];
        if (oldest) rep->despawn(oldest);
        const FieldValue content[] = {{kPlace, value(16)}, {kContent, value(20)}}, pose[] = {{kPose, value(13)}};
        oldest = rep->spawn(kItem, value(12), content, pose);
    }

    /// Enemies near, farther and far; what else moves by itself; doors.
    void host() {
        for (int i = 0; i < mix_.enemies; i++) {
            const int every = i % 3 == 0 ? 2 : i % 3 == 1 ? 4 : 12;
            if ((tick_ + i) % every != 0) continue;
            write(enemies_[i], kPose, size_t(30 + dice_.below(20)));
            write(weapons_[i], kPose, 13);
        }
        int left = mix_.things ? 10 : 0;
        for (int i = 0; i < mix_.items && left > 0; i += 7, left--) {
            const EntityId id = make_entity_id(kHost, u32(2 * mix_.enemies + i + 1));
            if (const Entity* e = rep->find(id); e && e->owner == kHost) write(id, kPose, 13);
        }
        for (int i = 0; i < 2 && i < mix_.doors; i++) write(doors_[(tick_ / 72 * 2 + i) % mix_.doors], kPose, 3);
    }

    const Mix mix_;
    const PeerId self_;
    net::Random dice_;
    u8 noise_[2048];
    size_t seen_ = 0;
    int tick_ = 0;
    EntityId body_ = 0, gun_ = 0, magazine_ = 0, thrown_ = 0;
    EntityId enemies_[64] = {}, weapons_[64] = {}, doors_[64] = {}, made_[10] = {};
    size_t made_count_ = 0;
    double next_shot_ = 0, next_grab_ = 0, next_made_ = 0;
};

using Watch = std::chrono::steady_clock;
double since(Watch::time_point t) { return std::chrono::duration<double, std::micro>(Watch::now() - t).count(); }

/// In microseconds.
struct Times {
    std::vector<double> all;
    double mean() const {
        double sum = 0;
        for (double t : all) sum += t;
        return sum / double(all.size());
    }
    /// The slowest one of so many.
    double slowest(size_t of) {
        std::ranges::sort(all);
        return all[all.size() - 1 - all.size() / of];
    }
};

/// Returns how often memory was taken from the system in the last minute.
long long play_with_pipes(const Mix& mix) {
    auto pipes = std::make_unique<Pipe[][kMaxPeers]>(kMaxPeers);
    PipeLink links[kPlayers];
    std::unique_ptr<Actor> actors[kPlayers];
    for (PeerId p = 0; p < kPlayers; p++) {
        links[p].pipes = pipes.get();
        links[p].id = p;
        actors[p] = std::make_unique<Actor>(links[p], mix);
    }
    double now = 100;
    actors[0]->rep->receive(now);
    actors[0]->rep->open_world({});
    actors[0]->furnish();

    Times receive[2], write[2], flush[2], all[2];
    const auto forget = [&] {
        for (Times* t : {receive, write, flush, all})
            for (int i = 0; i < 2; i++) t[i].all.clear(), t[i].all.reserve(72 * 60 * 3 + 10);
    };
    const auto run = [&](double seconds, bool measure) {
        for (const double end = now + seconds; now < end;) {
            now += 1.0 / 72;
            for (PeerId p = 0; p < kPlayers; p++) {
                const auto a = Watch::now();
                actors[p]->rep->receive(now);
                const double received = since(a);
                const auto b = Watch::now();
                actors[p]->frame(now);
                const double written = since(b);
                const auto c = Watch::now();
                actors[p]->rep->flush(now);
                const double flushed = since(c);
                if (!measure) continue;
                const int who = p == kHost ? 0 : 1;
                receive[who].all.push_back(received);
                write[who].all.push_back(written);
                flush[who].all.push_back(flushed);
                all[who].all.push_back(received + flushed);
            }
        }
    };
    forget();
    run(0.2, true);
    std::printf("    snapshots for three who join at once: %.0f KB each, made in %.0f us, read in %.0f us\n", double(actors[0]->rep->stats().ordered_bytes) / 3000,
                flush[0].slowest(~size_t(0)), receive[1].slowest(~size_t(0)));
    run(600, false);  // records that are used again have to grow to their size first
    forget();
    const long long before = g_allocations;
    run(60, true);
    const long long allocations = g_allocations - before;
    for (PeerId p = 0; p < kPlayers; p++) CHECK(actors[p]->rep->in_world() && actors[p]->rep->stats().resyncs == 0);
    for (int who = 0; who < 2; who++) {
        std::printf("    %-6s %4.1f us per frame (receive %.1f, flush %.1f), the slowest of 100 frames %.0f, of 1000 %.0f; the calls between them %.1f\n", who ? "client" : "host",
                    all[who].mean(), receive[who].mean(), flush[who].mean(), all[who].slowest(100), all[who].slowest(1000), write[who].mean());
        // The headset is four to six times slower than this.
        CHECK_MSG(all[who].mean() * 6 < 500, "%.0f us", all[who].mean());
    }
    return allocations;
}

/// Kilobytes per second.
void play_with_sessions(const Mix& mix) {
    Setup s;
    s.seed = 5;
    s.players = kPlayers;
    for (Way& w : s.ways) w = {.latency = 0.025, .jitter = 0.01, .loss = 0.01};
    for (double& r : s.rate) r = 4e6;  // only so that it is counted
    const auto wires = session_wires(s);
    double now = 100;
    for (PeerId p = 1; p < kPlayers; p++) wires->join(p);
    std::unique_ptr<Actor> actors[kPlayers];
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end;) {
            now += 1.0 / 72;
            wires->at(now);
            for (PeerId p = 0; p < kPlayers; p++) {
                Link* const link = wires->link(p);
                if (!link) continue;
                const double t = wires->clock(p, now);
                const bool first = !actors[p];
                if (first) actors[p] = std::make_unique<Actor>(*link, mix);
                actors[p]->rep->receive(t);
                if (first && p == kHost) {
                    actors[p]->rep->open_world({});
                    actors[p]->furnish();
                }
                actors[p]->frame(t);
                actors[p]->rep->flush(t);
            }
        }
    };
    run(10);
    Stats before[kPlayers];
    double wire[kPlayers];
    for (PeerId p = 0; p < kPlayers; p++) {
        REQUIRE(actors[p] && actors[p]->rep->in_world());
        before[p] = actors[p]->rep->stats();
        wire[p] = wires->sent(p);
    }
    run(60);
    double streams[2] = {}, ordered[2] = {}, loose[2] = {}, total[2] = {};
    for (PeerId p = 0; p < kPlayers; p++) {
        const Stats after = actors[p]->rep->stats();
        const int who = p == kHost ? 0 : 1;
        streams[who] += double(after.frame_bytes - before[p].frame_bytes) / 60000 / 3;
        ordered[who] += double(after.ordered_bytes - before[p].ordered_bytes) / 60000 / 3;
        loose[who] += double(after.loose_bytes - before[p].loose_bytes) / 60000 / 3;
        total[who] += (wires->sent(p) - wire[p]) / 60000 / 3;
        CHECK_EQ(after.resyncs, u64(0));
    }
    std::printf("    %-24s host to each: streams %5.1f, ordered %4.1f, loose %4.1f, on the wire %5.1f KB/s;  each to host: %5.1f + %4.1f + %4.1f, %5.1f KB/s\n", mix.name,
                streams[0], ordered[0], loose[0], total[0], streams[1], ordered[1], loose[1], total[1]);
}

}  // namespace

TEST(Load_TrafficOfAFight) {
    const Mix nothing{.name = "nothing", .enemies = 0, .items = 0, .doors = 0, .bodies = false, .guns = false, .shooting = false, .things = false};
    Mix bodies = nothing, guns = nothing, enemies = nothing, things = nothing, shooting = nothing;
    bodies.name = "4 players", bodies.bodies = true;
    guns.name = "4 guns with magazines", guns.guns = true;
    enemies.name = "28 enemies with guns", enemies.enemies = 28;
    things.name = "300 things, 60 doors", things.things = true, things.items = 300, things.doors = 60;
    shooting.name = "shooting", shooting.shooting = shooting.guns = true;
    for (const Mix& m : {nothing, bodies, guns, shooting, enemies, things, Mix{.name = "all of it"}}) play_with_sessions(m);
}

TEST(Load_TimeAndMemoryOfAFight) {
    const long long allocations = play_with_pipes({.name = "all of it"});
#if defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL > 0
    const long long most = 1 << 30;  // the checked library allocates by itself
#else
    const long long most = 30;  // now and then a queue is longer than ever before
#endif
    CHECK_MSG(allocations < most, "memory was taken from the system %lld times", allocations);
}
