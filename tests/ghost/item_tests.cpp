// The whole way: somebody plays with an item, the fields cross a bad network, ghosts are drawn. When he has stopped and
// the network is quiet, every ghost looks like the item.
#include "fake_net.hpp"
#include "play.hpp"

using namespace coop;
using namespace coop::ghost;
using namespace coop::ghost::test;

namespace {

struct World : Props {
    FakeNet net;
    std::vector<std::unique_ptr<Watcher>> watchers;  // by machine
    std::vector<std::unique_ptr<Viewer>> viewers;
    bool held = true;
    double now = 0, last_claim = 0;
    int frame = 0;
    bool uneven = false;  // two looks of the network come in two frames now and then, or a frame late

    World(u32 seed, const Weather& weather, int most_parts) : Props(seed, most_parts), net(random, weather) {}

    static void read(Viewer& v, Machine& m) {
        v.picture.forget_fields();
        for (auto& [field, bytes] : m.states) v.picture.take_state(field, bytes);
        for (auto& [field, value] : m.streams) v.picture.take_stream(field, value.bytes, value.time);
    }
    void add_machine() {
        Machine& m = net.join();
        watchers.emplace_back();
        viewers.emplace_back();
        const size_t i = size_t(m.id);
        m.on_state = [this, i, &m](rep::FieldId f) {
            if (viewers[i]) viewers[i]->picture.take_state(f, m.states[f]);
        };
        m.on_stream = [this, i, &m](rep::FieldId f) {
            if (viewers[i]) viewers[i]->picture.take_stream(f, m.streams[f].bytes, m.streams[f].time);
        };
        m.on_owner = [this, i, &m] {
            if (!viewers[i]) viewers[i] = std::make_unique<Viewer>(store);
            if (watchers[i]) viewers[i]->first = watchers[i]->capture.state();
            watchers[i].reset();
            read(*viewers[i], m);
        };
        if (i == 0) return;
        viewers[i] = std::make_unique<Viewer>(store);
        read(*viewers[i], m);
    }
    void take(int i) {
        Machine& m = *net.machines[size_t(i)];
        viewers[size_t(i)].reset();
        net.claim(m);
        watchers[size_t(i)] = std::make_unique<Watcher>(scene, model, item);
        last_claim = now;
    }

    void step() {
        now += 1.0 / 72;
        const bool tick = frame++ % 2 == 0;
        if (uneven && random.chance(0.1)) frame++;
        player.step(now);
        if (tick && held)
            for (size_t i = 0; i < watchers.size(); i++)
                if (Watcher* w = watchers[i].get()) w->writer.write(w->capture.read(w->item), now, *net.machines[i]);
        net.step(now, tick);
        store.update(now);
        for (size_t i = 0; i < viewers.size(); i++)
            if (viewers[i]) viewers[i]->frame(net.machines[i]->clock.playback());
    }
    int owner() const { return net.owner; }

    /// He puts it down and takes it up again; meanwhile it changes and nobody watches.
    void let_go() {
        for (size_t i = 0; i < watchers.size(); i++)
            if (watchers[i]) watchers[i]->writer.stop(now, *net.machines[i]);
        held = false;
    }
    void take_up() {
        held = true;
        for (auto& w : watchers)
            if (w) w = std::make_unique<Watcher>(scene, model, item);
    }
};

void play(u32 seed, const Weather& weather, int most_parts, double seconds) {
    World w(seed, weather, most_parts);
    for (int i = w.random.from(2, 3); i > 0; i--) w.add_machine();
    w.take(w.random.below(int(w.net.machines.size())));
    for (int round = 0; round < 3; round++) {
        w.player.calm = false;
        for (double end = w.now + seconds; w.now < end;) {
            w.step();
            if (w.now - w.last_claim > 1 && w.random.chance(0.01)) w.take((w.owner() + 1) % int(w.net.machines.size()));
            if (w.net.machines.size() < 4 && w.random.chance(0.003)) w.add_machine();
            if (w.held && w.random.chance(0.004)) w.let_go();
            else if (!w.held && w.random.chance(0.05)) w.take_up();
        }
        w.player.calm = true;
        if (!w.held) w.take_up();
        const double limit = w.now + 20;
        while ((!w.net.quiet() || w.now < limit - 19) && w.now < limit) w.step();
        REQUIRE_MSG(w.net.quiet(), "seed %u: the network does not come to rest", seed);
        for (int i = 0; i < 72; i++) w.step();
        for (size_t i = 0; i < w.viewers.size(); i++)
            if (w.viewers[i]) w.check(*w.viewers[i], testing::format("seed %u, round %d, machine %d", seed, round, int(i)));
    }
}

void play_many(int seeds, const Weather& weather, int most_parts) {
    many_games(seeds, [&](u32 seed) { play(seed, weather, most_parts, 5); });
}

/// Somebody fires, by himself or on full automatic. Everybody else sees each case fall, once, whatever the network does. The spent round is
/// in the chamber or on the bolt for as long as the gun needs, and nobody else sees that when it is less than a frame.
void fire(int seeds, const Weather& weather, bool two_owners) {
    constexpr int kChamber = 0, kBolt = 1;
    int all = 0;
    many_games(seeds, [&](u32 seed) {
        World w(seed, weather, 12);
        w.uneven = true;
        w.player.calm = true;
        for (int i = 0; i < 3; i++) w.add_machine();
        std::array<int, 3> seen{};
        std::vector<SpentCase> cases;
        const auto put = [&](int place, bool there, bool fired) {
            w.item.rounds[size_t(place)] = there ? Instance::Loose{kFirstRound, fired, w.item.root, {{0, 0.02f, 0.01f * float(place)}, {}}} : Instance::Loose{};
        };
        const auto frames = [&](int n) {
            for (; n > 0; n--) {
                w.step();
                for (size_t i = 0; i < w.viewers.size(); i++)
                    if (w.viewers[i]) w.viewers[i]->picture.take_cases(cases), seen[i] += int(cases.size());
            }
        };
        put(kChamber, true, false), put(kBolt, false, false);
        int shooter = w.random.below(3);
        w.take(shooter);
        for (int magazine = 0; magazine < (two_owners ? 3 : 1); magazine++) {
            if (magazine > 0) {
                do shooter = w.random.below(3);
                while (shooter == w.owner());
                w.take(shooter);
            }
            frames(72 * 3);
            seen.fill(0);
            const bool automatic = w.random.chance(0.5);
            const int shots = w.random.from(1, 30);
            for (int shot = 0; shot < shots; shot++) {
                int between = automatic ? w.random.from(4, 5) : w.random.from(10, 40);
                for (int place : {kChamber, kBolt}) {
                    const int stays = w.random.from(0, automatic ? 1 : 4);
                    put(place, true, true), put(1 - place, false, false);
                    frames(stays), between -= stays;
                }
                w.watchers[size_t(shooter)]->capture.throws_out(kBolt, {kFirstRound, true, {{0, 0.02f, 0}, {}}});
                put(kBolt, false, false), put(kChamber, true, false);
                frames(std::max(between, 1));
            }
            frames(72 * 4);
            all += shots;
            for (int i = 0; i < 3; i++)
                if (i != shooter) CHECK_MSG(seen[size_t(i)] == shots, "seed %u, magazine %d: machine %d has seen %d cases of %d, %s", seed, magazine, i, seen[size_t(i)], shots, automatic ? "on full automatic" : "one by one");
        }
    });
    std::printf("    %d shots\n", all);
}
TEST_CASE(fire, "Cases_EverybodySeesEach_GoodNetwork", 150, Weather{0.02, 0.004}, false);
TEST_CASE(fire, "Cases_EverybodySeesEach_BadNetwork", 150, (Weather{0.06, 0.04, 0.15}), false);
TEST_CASE(fire, "Cases_EverybodySeesEach_AfterTheLastOwners", 100, (Weather{0.03, 0.02, 0.05}), true);

/// Somebody takes a gun out of the hand that fires it, and fires at once. He goes on from the count that he knows, and the others have heard of one or two more.
/// What the last owner has fired just before that can be missing; that a case falls which nobody has fired cannot be.
void changes_hands(int seeds, const Weather& weather, int most_missing) {
    constexpr int kChamber = 0, kBolt = 1;
    int games = 0, exact = 0, least = 0;
    many_games(seeds, [&](u32 seed) {
        World w(seed + 31000, weather, 12);
        w.uneven = true;
        w.player.calm = true;
        for (int i = 0; i < 3; i++) w.add_machine();
        std::array<int, 3> seen{};
        std::vector<SpentCase> cases;
        const auto frames = [&](int n) {
            for (; n > 0; n--) {
                w.step();
                for (size_t i = 0; i < w.viewers.size(); i++)
                    if (w.viewers[i]) w.viewers[i]->picture.take_cases(cases), seen[i] += int(cases.size());
            }
        };
        const auto fires = [&](int who, int shots) {
            for (int i = 0; i < shots; i++) {
                w.watchers[size_t(who)]->capture.throws_out(kBolt, {kFirstRound, true, {{0, 0.02f, 0}, {}}});
                frames(w.random.from(4, 5));
            }
        };
        w.item.rounds[kChamber] = {kFirstRound, false, w.item.root, {}};
        const int last = w.random.below(3), next = (last + w.random.from(1, 2)) % 3, third = 3 - last - next;
        w.take(last);
        frames(72 * 3);
        seen.fill(0);
        const int first = w.random.from(3, 25), second = w.random.from(3, 25), quiet = w.random.chance(0.5) ? 0 : w.random.from(0, 40);
        fires(last, first);
        frames(quiet);
        w.take(next);
        frames(w.random.chance(0.5) ? 0 : w.random.from(0, 72));
        fires(next, second);
        frames(72 * 4);
        const int more = seen[size_t(third)] - first - second;
        games++, exact += more == 0, least = std::min(least, more);
        CHECK_MSG(more <= 0 && more >= -most_missing, "seed %u: %d and %d shots, and the third player sees %d cases", seed, first, second, seen[size_t(third)]);
        CHECK_MSG(seen[size_t(last)] <= second + 1, "seed %u: %d shots of the new owner, and the last one sees %d cases", seed, second, seen[size_t(last)]);
    });
    std::printf("    %d games, every case in %d of them, %d at the least\n", games, exact, least);
}
TEST_CASE(changes_hands, "Cases_OutOfTheHandThatFires_Home", 200, (Weather{0.005, 0.002}), 2);
TEST_CASE(changes_hands, "Cases_OutOfTheHandThatFires_GoodNetwork", 200, (Weather{0.04, 0.012, 0.01}), 3);
TEST_CASE(changes_hands, "Cases_OutOfTheHandThatFires_BadNetwork", 200, (Weather{0.06, 0.04, 0.15}), 5);

TEST_CASE(play_many, "Item_LooksTheSame_GoodNetwork", 60, Weather{0.005}, 20);
TEST_CASE(play_many, "Item_LooksTheSame_BadNetwork", 100, (Weather{0.06, 0.04, 0.15}), 20);
TEST_CASE(play_many, "Item_LooksTheSame_ManyParts", 25, (Weather{0.03, 0.02, 0.05}), 85);

}  // namespace
