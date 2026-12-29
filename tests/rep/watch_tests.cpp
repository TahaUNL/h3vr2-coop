// What players see of each other's movements through whole registries while all of them play: frames go out between
// the network ticks too, because an operation has come or the host has heard somebody, and one tick can need several.
#include <cmath>
#include <cstring>

#include "table.hpp"

using namespace coop;
using namespace coop::rep;

namespace {

struct Play {
    const char* name;
    int players = 4, things = 1;  // things of each
    double operations = 20;       // of each, per second
    size_t size = 4;              // of a value
    Way way{.latency = 0.02, .jitter = 0.005, .loss = 0.005};
    double rate = 0;
};

/// Where a thing is. Every third one goes on evenly with 1 m/s, the others stop and start again.
double place(int thing, double t) {
    if (thing % 3 == 0) return t;
    const double period = 1.1 + 0.13 * (thing % 7), goes = 0.6, n = std::floor(t / period);
    return goes * n + std::min(t - period * n, goes);
}

struct Sight {
    double frames = 0, behind = 0, off = 0, most_off = 0;
    double even = 0, uneven = 0;  // of those that go on evenly: frames, and those of them in which it seemed otherwise
};

/// A machine with things that move, sampled in every network tick, and what it shows of the others.
class Player final : public Listener {
public:
    Player(MemoryNet& net, PeerId id, const Play& play, u64 seed)
        : link(id == kHost ? net.host() : net.join(id)), rep(Replicator::create(*link, *this, kRules)), dice(seed), next(net.now + dice.unit() / 72), play_(play) {}

    std::unique_ptr<MemoryLink> link;
    std::unique_ptr<Replicator> rep;
    net::Random dice;
    double next;  // frame
    Sight sight;

    void frame(double now) {
        rep->receive(now);
        const double t = rep->host_time();
        if (rep->in_world()) {
            while (int(mine_.size()) < play_.things) {
                const u8 number = u8(mine_.size());
                const FieldValue at{kA, value(place(number, t))};
                mine_.push_back(rep->spawn(kBody, {&number, 1}, {}, {&at, 1}));
            }
            if (rep->network_tick())
                for (int i = 0; i < play_.things; i++) rep->set_stream(mine_[size_t(i)], kA, value(place(i, t)), t);
            if (dice.chance(play_.operations / 72)) {
                const u8 b[] = {u8(dice.below(256)), u8(dice.below(256))};
                rep->set_state(mine_[0], kA, b);
            }
        }
        for (Seen& s : seen_) {
            const Playback p = rep->playback(s.of);
            const double shown = double(s.track.at(p)), off = std::fabs(shown - place(s.number, p.time)), speed = (shown - s.shown) * 72;
            s.shown = shown;
            sight.frames++;
            sight.behind += t - p.time;
            sight.off += off;
            sight.most_off = std::max(sight.most_off, off);
            if (s.number % 3 != 0) continue;
            sight.even++;
            sight.uneven += speed < 0.8 || speed > 1.25;
        }
        rep->flush(now + 0.01);
    }

    void world_opened() override { rep->world_ready(rep->world()); }
    void spawned(Entity& e) override {
        seen_.push_back({e.owner, int(e.info()[0]), {}, 0});
        e.user = reinterpret_cast<void*>(seen_.size());
        streamed(e, kA);
    }
    void streamed(Entity& e, FieldId) override {
        float at;
        std::memcpy(&at, e.stream(kA).data(), 4);
        seen_[reinterpret_cast<size_t>(e.user) - 1].track.push(e.stream_time(kA), at);
    }

private:
    struct Seen {
        PeerId of;
        int number;
        Track<float> track;
        double shown;
    };
    Bytes value(double at) {
        const float f = float(at);
        std::memcpy(value_, &f, 4);
        return Bytes(value_).first(play_.size);
    }

    const Play play_;
    std::vector<EntityId> mine_;
    std::vector<Seen> seen_;
    u8 value_[255] = {};
};

/// A minute of it, as everybody together has seen it.
Sight watch(const Play& play, u64 seed) {
    MemoryNet net(seed);
    for (Way& w : net.way) w = play.way;
    for (double& r : net.rate) r = play.rate;
    std::vector<std::unique_ptr<Player>> all;
    for (int p = 0; p < play.players; p++) all.push_back(std::make_unique<Player>(net, PeerId(p), play, seed * 10 + u64(p)));
    const auto run = [&](double seconds) {
        for (const double end = net.now + seconds; net.now < end;) {
            Player& p = **std::ranges::min_element(all, {}, [](const auto& x) { return x->next; });
            net.now = p.next;
            p.next += 1.0 / 72;
            p.frame(net.now);
        }
    };
    all[0]->frame(net.now);
    all[0]->rep->open_world({});
    run(8);
    for (auto& p : all) p->sight = {};
    run(60);
    Sight sum;
    for (auto& p : all) {
        sum.frames += p->sight.frames, sum.behind += p->sight.behind, sum.off += p->sight.off;
        sum.even += p->sight.even, sum.uneven += p->sight.uneven;
        sum.most_off = std::max(sum.most_off, p->sight.most_off);
    }
    return sum;
}

}  // namespace

TEST(Watch_WhoMovesEvenlyIsSeenToMoveEvenly) {
    const u64 seeds = std::strtoull(testing::option("seeds", "1"), nullptr, 10);
    struct Case {
        Play play;
        double behind, uneven, off;  // at most: seconds, share of the frames, metres on average
    };
    for (const Case& c : {
             Case{{"two players", 2}, 0.08, 0.0002, 0.0001},
             Case{{"four players"}, 0.1, 0.0005, 0.0001},
             Case{{"30 things of 60 bytes each", 4, 30, 20, 60}, 0.1, 0.0015, 0.0002},
             Case{{"  further away", 4, 30, 20, 60, {.latency = 0.04, .jitter = 0.01, .loss = 0.02}}, 0.13, 0.004, 0.0003},
             Case{{"  in any order", 4, 30, 20, 60, {.latency = 0.03, .jitter = 0.03, .loss = 0.01}}, 0.15, 0.004, 0.0003},
             Case{{"  a tenth is lost", 4, 30, 20, 60, {.latency = 0.03, .jitter = 0.005, .loss = 0.1}}, 0.12, 0.025, 0.0008},
             Case{{"  room for half of it", 4, 30, 20, 60, {.latency = 0.02, .jitter = 0.005, .loss = 0.005}, 1e5}, 0.1, 0.012, 0.003},
         }) {
        for (u64 seed = 1; seed <= seeds; seed++) {
            const Sight s = watch(c.play, seed);
            const double behind = s.behind / s.frames, uneven = s.uneven / s.even, off = s.off / s.frames;
            std::printf("    %-28s %3.0f ms behind, %4.2f %% of the frames uneven, off by %.2f mm, %.0f at most\n", c.play.name, 1000 * behind, 100 * uneven, 1000 * off, 1000 * s.most_off);
            CHECK_MSG(behind < c.behind && uneven < c.uneven && off < c.off, "seed %d", int(seed));
        }
    }
}
