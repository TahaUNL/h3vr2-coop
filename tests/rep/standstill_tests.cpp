// What players see of each other after a headset was off for a while. The clock of the device can have stood still with it. When
// it was the host's, whose time is everybody's, the time jumps back by as much for all of them. Over real sessions: it is they
// that notice it.
#include <cmath>
#include <cstring>

#include "game.hpp"
#include "table.hpp"

using namespace coop;
using namespace coop::rep;

namespace {

/// Somebody moves it up and down until he lays it on the floor.
struct Knife {
    PeerId whose;
    double laid_down;
    double height(double real) const {
        const auto in_his_hand = [](double t) { return 1 + 0.3 * std::sin(2 * t); };
        return real < laid_down ? in_his_hand(real) : std::max(in_his_hand(laid_down) - 4 * (real - laid_down), 0.0);
    }
    /// So high it was a moment ago.
    bool was_there(double real, float shown) const {
        for (double t = real; t > real - 0.6; t -= 0.01)
            if (std::fabs(height(t) - double(shown)) < 0.02) return true;
        return false;
    }
};

class Player final : public Listener {
public:
    Player(Link& link, const std::vector<Knife>& knives) : rep(Replicator::create(link, *this, kRules)), knives_(knives), seen_(knives.size()) {}

    std::unique_ptr<Replicator> rep;

    void frame(double clock, double real) {
        rep->receive(clock);
        if (rep->self() == kHost && rep->world() == 0) rep->open_world({});
        for (size_t i = 0; i < knives_.size() && rep->in_world(); i++) {
            if (knives_[i].whose != rep->self()) continue;
            const float at = float(knives_[i].height(real));
            const FieldValue value{kA, {reinterpret_cast<const u8*>(&at), 4}};
            const u8 number = u8(i);
            if (seen_[i].mine == kNoEntity) seen_[i].mine = rep->spawn(kBody, {&number, 1}, {}, {&value, 1});
            else if (rep->network_tick()) rep->set_stream(seen_[i].mine, kA, value.value, rep->host_time());
        }
        for (Seen& s : seen_)
            if (!s.track.empty()) s.shown = s.track.at(rep->playback(s.whose));
        rep->flush(clock);
    }
    float shown(size_t i) const { return seen_[i].shown; }

    void world_opened() override { rep->world_ready(rep->world()); }
    void spawned(Entity& e) override { streamed(e, kA); }
    void streamed(Entity& e, FieldId) override {
        Seen& s = seen_[e.info()[0]];
        float at;
        std::memcpy(&at, e.stream(kA).data(), 4);
        s.whose = e.owner;
        s.track.push(e.stream_time(kA), at);
    }

private:
    struct Seen {
        EntityId mine = kNoEntity;
        PeerId whose = kNoPeer;
        Track<float> track;
        float shown = -1;
    };
    const std::vector<Knife>& knives_;
    std::vector<Seen> seen_;
};

/// `who` takes the headset off. All three have things in their hands, and lay some of them down before, meanwhile and afterwards.
void evening(PeerId who, bool clock_too, u64 seed) {
    net::Random random(seed);
    Setup s;
    s.seed = seed;
    s.players = 3;
    for (Way& w : s.ways) w = {.latency = random.between(0.005, 0.05), .jitter = random.between(0, 0.02), .loss = random.chance(0.5) ? 0 : random.between(0, 0.05)};
    const bool shortly = random.chance(0.3);
    const double off = 110, on = off + (shortly ? random.between(0.1, 3) : random.between(3, 55));
    std::vector<Knife> knives;
    for (PeerId p = 0; p < 3; p++)
        for (double at : {off - 5, off + 0.1, off + 3, (off + on) / 2, on - 0.02, on + 0.2, on + 5, 1e9}) knives.push_back({p, at});

    const auto wires = session_wires(s);
    std::unique_ptr<Player> all[3];
    for (PeerId p = 1; p < 3; p++) wires->join(p);
    std::vector<double> wrong(3 * knives.size(), 0.0);
    // What is quicker over than the memory of the clocks takes longer to understand.
    const double all_right = on + (shortly ? 3 : 1);
    for (double now = 100; now < on + 15; now += 1.0 / 72) {
        wires->at(now);
        const bool sleeps = now >= off && now < on;
        if (sleeps && clock_too) wires->stands_still(who, 1.0 / 72);
        for (PeerId p = 0; p < 3; p++) {
            if (p == who && sleeps) continue;
            Link* link = wires->link(p);
            if (!all[p] && link) all[p] = std::make_unique<Player>(*link, knives);
            if (all[p]) all[p]->frame(wires->clock(p, now), now);
        }
        for (size_t i = 0; i < wrong.size() && now > all_right; i++) {
            const size_t p = i / knives.size(), knife = i % knives.size();
            if (knives[knife].whose != p && !knives[knife].was_there(now, all[p]->shown(knife))) wrong[i] += 1.0 / 72;
        }
    }
    for (size_t i = 0; i < wrong.size(); i++) {
        const Knife& k = knives[i % knives.size()];
        CHECK_MSG(wrong[i] < 0.25, "seed %d, the headset is off for %.1f s: for %.1f s player %d sees the knife somewhere else that %d has laid down %.1f s after it was on again", int(seed), on - off,
                  wrong[i], int(i / knives.size()), k.whose, k.laid_down - on);
    }
    for (const auto& p : all) CHECK_EQ(p->rep->stats().resyncs, u64(0));
}

void evenings(PeerId who, bool clock_too) {
    const u64 seeds = std::strtoull(testing::option("seeds", "20"), nullptr, 10), first = std::strtoull(testing::option("first", "1"), nullptr, 10);
    for (u64 seed = first; seed < first + seeds; seed++) evening(who, clock_too, seed);
}

}  // namespace

TEST_CASE(evenings, "Standstill_IsOverAfterASecond(the host)", kHost, false);
TEST_CASE(evenings, "Standstill_IsOverAfterASecond(the host, clock and all)", kHost, true);
TEST_CASE(evenings, "Standstill_IsOverAfterASecond(a guest)", 1, false);
TEST_CASE(evenings, "Standstill_IsOverAfterASecond(a guest, clock and all)", 1, true);

TEST(Standstill_NothingIsSaidOfALaterTime) {
    // The clock of the host has stood still, and 1 has not heard of it yet: his time is far ahead. What he does is done now for
    // everybody, whichever way he says it, and not only when that time comes.
    Table t(3);
    const EntityId streamed = thing(t, 1), given = thing(t, 1);
    t.run(0.5);
    t[1].link->clock_error = 30;
    t.tick();
    CHECK(t[1]->host_time() > t.net.now + 29);
    const FieldValue first{kA, bytes("here")};
    const EntityId made = t[1]->spawn(kThing, {}, {}, {&first, 1});
    CHECK(stream(t[1], streamed, "there") && stream(t[1], given, "with you"));
    CHECK(give(t[1], given, 2));
    for (Delivery how : {Delivery::Loose, Delivery::Ordered}) CHECK(t[1]->send_event(streamed, 7, bytes("bang"), Audience::others(), how));
    const double before = t.net.now;
    t.run(0.3);
    for (int p : {0, 2}) {
        for (EntityId id : {streamed, given, made}) {
            const Entity* e = t[p]->find(id);
            CHECK_MSG(e && e->stream_time(kA) > before - 0.001 && e->stream_time(kA) <= t.net.now, "%d has got something from %.2f s later", p, e ? e->stream_time(kA) - t.net.now : 0);
        }
        CHECK_EQ(t[p].event_times.size(), size_t(2));
        for (double time : t[p].event_times) CHECK_MSG(time > before - 0.001 && time <= t.net.now, "%d hears of something %.2f s later", p, time - t.net.now);
        CHECK(t[p]->playback(1).time <= t.net.now);
    }
    // He is always a little wrong about it. That is no reason to touch what he says: it would not go on evenly any more.
    for (double wrong : {-0.2, 0.2}) {
        t[1].link->clock_error = wrong;
        t.run(0.5);
        CHECK(stream(t[1], streamed, testing::format("%.1f", wrong)));
        const double said = t[1]->host_time();
        t.run(0.3);
        for (int p : {0, 2}) CHECK_MSG(std::fabs(t[p]->find(streamed)->stream_time(kA) - said) < 0.0001, "%d: %.4f s", p, t[p]->find(streamed)->stream_time(kA) - said);
    }
}
