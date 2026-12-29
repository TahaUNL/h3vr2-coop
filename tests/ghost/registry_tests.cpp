// The same game over the real registry: several players take the item from each other, also in the same moment, one drops
// out and comes back. What the features do between registry and ghost is what docs/REP-LAYER.md asks of them.
#include "game/schema.hpp"
#include "play.hpp"
#include "rep/memory_link.hpp"
#include "rep/replicator.hpp"

using namespace coop;
using namespace coop::ghost;
using namespace coop::ghost::test;

namespace {

constexpr rep::KindRules kRules[] = {{.kind = coop::game::kItem, .name = "item", .anyone_creates = true, .claimable = true}};

int g_refused = 0;  // claims that came too late

class RegistryPort final : public FieldPort {
public:
    RegistryPort(rep::Replicator& registry, rep::EntityId entity) : registry_(registry), entity_(entity) {}
    Bytes state(rep::FieldId f) override {
        const rep::Entity* e = registry_.find(entity_);
        return e ? e->state(f) : Bytes{};
    }
    Bytes stream(rep::FieldId f) override {
        const rep::Entity* e = registry_.find(entity_);
        return e ? e->stream(f) : Bytes{};
    }
    bool set_state(std::span<const rep::FieldValue> fields) override { return registry_.set_state(entity_, fields); }
    bool set_stream(rep::FieldId f, Bytes value, double time) override { return registry_.set_stream(entity_, f, value, time); }

private:
    rep::Replicator& registry_;
    rep::EntityId entity_;
};

/// One player's machine.
class Seat final : public rep::Listener {
public:
    Seat(Props& props, rep::MemoryNet& net, rep::PeerId id)
        : props_(props), net_(net), link_(id == rep::kHost ? net.host() : net.join(id)), registry(rep::Replicator::create(*link_, *this, kRules)) {}

    ~Seat() { g_refused += int(registry->stats().refused); }

    void frame() {
        registry->receive(net_.now);
        if (opened_) opened_ = false, registry->world_ready(registry->world());
        const rep::Entity* e = registry->find(item);
        if (viewer && e) viewer->frame(registry->playback(e->owner));
        if (watcher && e && e->owner == registry->self() && registry->network_tick()) {
            RegistryPort port(*registry, item);
            watcher->writer.write(watcher->capture.read(watcher->item), registry->host_time(), port);
            // A hand is never still: its pose keeps the clock running.
            const u8 pose[] = {u8(beat_), u8(beat_++ >> 8)};
            if (props_.random.chance(0.98)) registry->set_stream(item, coop::game::item_stream::kPose, pose, registry->host_time());
        }
        registry->flush(net_.now);
    }
    bool claim() {
        if (watcher || !registry->find(item) || !registry->claim({&item, 1})) return false;
        take_up();
        return true;
    }
    void take_up() {
        viewer.reset();
        watcher = std::make_unique<Watcher>(props_.scene, props_.model, props_.item);
    }
    void let_go() {
        RegistryPort port(*registry, item);
        watcher->writer.stop(registry->host_time(), port);
        watcher.reset();
    }

    std::unique_ptr<Watcher> watcher;
    std::unique_ptr<Viewer> viewer;

private:
    void read(const rep::Entity& e) {
        viewer->picture.forget_fields();
        e.each_state([&](rep::FieldId f, Bytes b) { viewer->picture.take_state(f, b); });
        e.each_stream([&](rep::FieldId f, Bytes b, double time) { viewer->picture.take_stream(f, b, time); });
    }
    void show(const rep::Entity& e) {
        if (!viewer) viewer = std::make_unique<Viewer>(props_.store);
        if (watcher) viewer->first = watcher->capture.state();
        watcher.reset();
        read(e);
    }
    void world_opened() override { opened_ = true, watcher.reset(), viewer.reset(), item = rep::kNoEntity; }
    void spawned(rep::Entity& e) override { item = e.id, show(e); }
    void owner_changed(rep::Entity& e, rep::PeerId, Bytes) override {
        if (e.owner == registry->self()) take_up();  // its owner has left
        else show(e);
    }
    void state_changed(rep::Entity& e, rep::FieldId f) override {
        if (viewer) viewer->picture.take_state(f, e.state(f));
    }
    void streamed(rep::Entity& e, rep::FieldId f) override {
        if (viewer) viewer->picture.take_stream(f, e.stream(f), e.stream_time(f));
    }
    void refused(std::span<rep::Entity* const> group, Bytes) override {
        for (rep::Entity* e : group) {
            if (e->owner != registry->self()) show(*e);
            else if (watcher) watcher->writer.restart();
        }
    }
    void resynced() override { CHECK_MSG(false, "the registry had gone wrong"); }

    Props& props_;
    rep::MemoryNet& net_;
    std::unique_ptr<rep::MemoryLink> link_;
    bool opened_ = false;
    int beat_ = 0;

public:
    std::unique_ptr<rep::Replicator> registry;
    rep::EntityId item = rep::kNoEntity;
};

struct Party : Props {
    rep::MemoryNet net;
    std::array<std::unique_ptr<Seat>, 4> seats;
    double absent_until[4] = {};

    Party(u32 seed, const rep::Way& way, int players, int most_parts) : Props(seed, most_parts), net(seed) {
        for (rep::Way& w : net.way) w = way;
        net.now = 50;
        seats[0] = std::make_unique<Seat>(*this, net, rep::PeerId(0));
        seats[0]->registry->open_world({});
        for (int p = 1; p < players; p++) seats[size_t(p)] = std::make_unique<Seat>(*this, net, rep::PeerId(p));
        run(0.2);
        seats[0]->item = seats[0]->registry->spawn(coop::game::kItem, {});
        REQUIRE(seats[0]->item != rep::kNoEntity);
        seats[0]->take_up();
        run(0.5);
    }
    void step() {
        net.now += 1.0 / 72;
        player.step(net.now);
        for (auto& s : seats)
            if (s) s->frame();
        store.update(net.now);
    }
    void run(double seconds) {
        for (const double end = net.now + seconds; net.now < end;) step();
    }
};

void play(u32 seed, const rep::Way& way, int most_parts) {
    Party party(seed, way, 2 + int(seed % 3), most_parts);
    Random& random = party.random;
    for (int round = 0; round < 3; round++) {
        party.player.calm = false;
        for (const double end = party.net.now + 6; party.net.now < end;) {
            party.step();
            for (int p = 0; p < 4; p++) {
                auto& seat = party.seats[size_t(p)];
                if (!seat) {
                    if (party.absent_until[p] > 0 && party.net.now > party.absent_until[p]) seat = std::make_unique<Seat>(party, party.net, rep::PeerId(p));
                    continue;
                }
                if (random.chance(0.01)) seat->claim();
                if (seat->watcher && random.chance(0.004)) seat->let_go();
                const rep::Entity* e = seat->registry->find(seat->item);
                if (e && e->owner == seat->registry->self() && !seat->watcher && random.chance(0.05)) seat->take_up();
                if (p > 0 && random.chance(0.0007)) {
                    party.net.lose(rep::PeerId(p));
                    seat.reset();
                    party.absent_until[p] = party.net.now + random.real(0.1f, 2);
                }
            }
            // Two reach for it in the same moment.
            if (random.chance(0.01))
                for (auto& seat : party.seats)
                    if (seat && random.chance(0.7)) seat->claim();
        }
        for (int p = 0; p < 4; p++)
            if (!party.seats[size_t(p)] && party.absent_until[p] > 0) party.seats[size_t(p)] = std::make_unique<Seat>(party, party.net, rep::PeerId(p));
        party.player.calm = true;
        party.run(1.5);
        const auto owner_seat = [&]() -> Seat* {
            const rep::Entity* e = party.seats[0]->registry->find(party.seats[0]->item);
            return e && party.seats[e->owner] ? party.seats[e->owner].get() : nullptr;
        };
        REQUIRE_MSG(owner_seat() != nullptr, "seed %u: nobody has it", seed);
        if (!owner_seat()->watcher) owner_seat()->take_up();
        party.run(3);

        int watchers = 0;
        for (int p = 0; p < 4; p++) {
            Seat* s = party.seats[size_t(p)].get();
            if (!s) continue;
            watchers += s->watcher != nullptr;
            CHECK_MSG((s->watcher != nullptr) != (s->viewer != nullptr), "seed %u: machine %d has both or nothing", seed, p);
            if (s->viewer) party.check(*s->viewer, testing::format("seed %u, round %d, machine %d of the party", seed, round, p));
        }
        CHECK_EQ(watchers, 1);
    }
}

void play_many(int seeds, const rep::Way& way, int most_parts) {
    many_games(seeds, [&](u32 seed) { play(seed, way, most_parts); });
}

TEST_CASE(play_many, "Registry_LooksTheSame_GoodNetwork", 40, (rep::Way{.latency = 0.004, .jitter = 0.002}), 20);
TEST_CASE(play_many, "Registry_LooksTheSame_BadNetwork", 60, (rep::Way{.latency = 0.05, .jitter = 0.03, .loss = 0.1, .repeat = 0.05, .late = 0.02, .late_by = 0.4}), 20);

TEST(Registry_WasContested) {
    if (testing::option("filter")) return;
    CHECK_MSG(g_refused > 100, "only %d claims came too late: the players are too polite", g_refused);
}

}  // namespace
