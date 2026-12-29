// Everybody shoots at everything over a bad network, and afterwards every hit has counted exactly once, where it is
// decided, with the numbers it was found with.
#include "base/log.hpp"
#include "event_net.hpp"
#include "made_up_game.hpp"
#include "registry_net.hpp"

using namespace coop;
using namespace coop::combat;

namespace {

/// Of a whole battle nobody reads each hole.
struct OnlyTrouble {
    OnlyTrouble() { coop::log::set_min_level(coop::log::Level::Warn); }
    ~OnlyTrouble() { coop::log::set_min_level(coop::log::Level::Debug); }
};

struct Sum {
    u64 found = 0, lost = 0, claims = 0, credits = 0, shown = 0, missed = 0, repeated = 0, bytes = 0, kills = 0, moves = 0, taken_away = 0;
    u64 spared = 0, too_late = 0, turned = 0;  // with friendly fire off; claims that were on their way when it was switched off
    double seconds = 0;

    void print() const {
        std::printf("    %llu hits, blows and explosions (%llu without a decision), %llu claims, %llu damages and %llu kills credited; %llu shots shown, "
                    "%llu missed; %llu repeated; %.1f KB/s\n",
                    n(found), n(lost), n(claims), n(credits), n(kills), n(shown), n(missed), n(repeated), double(bytes) / 1000 / seconds);
    }
    static unsigned long long n(u64 v) { return v; }
};

/// 72 frames a second.
void run(World& w, double seconds, const Script* act) {
    for (double t = 0; t < seconds; t += 1.0 / 72) w.frame(1.0 / 72, act);
}

/// Everything has arrived: look at the account.
void settle(World& w, double seconds, Sum& sum) {
    w.account.settle();
    CHECK_EQ(w.account.wrong, 0);
    for (const auto& m : w.machines) {
        const Counts& c = m->core.counts();
        sum.shown += c.shots_shown;
        sum.missed += c.shots_missed;
        sum.repeated += c.repeated;
        sum.claims += c.claims_sent;
        sum.credits += u64(m->credits);
        sum.moves += u64(m->moves);
        sum.taken_away += u64(m->taken_away);
        sum.bytes += m->sent_bytes;
        CHECK_EQ(c.unreadable, 0u);
        for (size_t r = 0; r < c.refused.size(); r++)
            if (Refusal(r) != Refusal::NotInPlay && Refusal(r) != Refusal::Gone && (Refusal(r) != Refusal::Friend || w.turned == 0))
                CHECK_MSG(c.refused[r] == 0, "%u claims were refused: %s", c.refused[r], name_of(Refusal(r)));
        sum.too_late += c.refused[size_t(Refusal::Friend)];
        CHECK_MSG(m->copies.empty(), "%d things that enemies have thrown are still there", int(m->copies.size()));
    }
    for (const auto& [enemy, k] : w.kills) {
        // The host's own kills are counted by the game itself.
        CHECK_MSG(k.counted == (k.killer > 0 && k.seen), "the kill of %u by %d was counted %d times", enemy, k.killer, k.counted);
        sum.kills += u64(k.counted);
    }
    sum.spared += u64(w.spared);
    sum.turned += u64(w.turned);
    sum.found += u64(w.account.found);
    sum.lost += u64(w.account.lost);
    sum.seconds += seconds;
}

template <class F>
void seeds(int count, F&& play) {
    const int first = std::atoi(testing::option("seed", "1"));
    count = std::atoi(testing::option("seeds", std::to_string(count).c_str()));
    Sum sum;
    const OnlyTrouble log;
    for (int seed = first; seed < first + count; seed++) {
        const int before = testing::failures();
        play(u64(seed), sum);
        if (testing::failures() == before) continue;
        std::printf("    seed %d\n", seed);
        return;
    }
    CHECK(sum.found > 1000 && sum.claims > 100 && sum.credits > 100 && sum.moves > 50 && sum.taken_away > 5);
    CHECK(sum.lost < sum.found / 4);
    sum.print();
}

net::LinkQuality bad() {
    net::LinkQuality q;
    q.min_latency = 0.04;
    q.max_latency = 0.09;
    q.loss = 0.1;
    q.duplicate = 0.05;
    q.late = 0.02;
    q.late_by = 0.3;
    q.burst = 0.002;
    q.burst_end = 0.1;
    return q;
}

void over_transport(int machines, const net::LinkQuality& quality, double repeats, double seconds, int count) {
    seeds(count, [&](u64 seed, Sum& sum) {
        World w(machines, std::make_unique<EventNet>(machines, seed, quality, repeats));
        const Script script;
        w.failures = true;
        run(w, seconds, &script);
        w.failures = false;
        run(w, 20, nullptr);
        CHECK_EQ(w.account.lost, 0);
        settle(w, seconds, sum);
        for (const auto& m : w.machines)
            for (u32 n : m->core.counts().refused) CHECK_EQ(n, 0u);
    });
}

}  // namespace

TEST(Battle_GoodNetwork) { over_transport(4, {}, 0, 30, 2); }
TEST(Battle_BadNetwork) { over_transport(4, bad(), 0, 60, 3); }
TEST(Battle_BadNetworkAndEverythingTwice) { over_transport(4, bad(), 0.3, 60, 3); }
TEST(Battle_TwoMachines) { over_transport(2, bad(), 0.2, 60, 2); }

// Every three seconds the host turns friendly fire off or on, and everybody hears of it at another time. What players do to others counts as long as
// the machine of the one who is hit thinks that it is on, and not a moment longer; everything else goes on as if nothing had happened.
TEST(Battle_TheHostTurnsFriendlyFireOffAndOn) {
    seeds(3, [&](u64 seed, Sum& sum) {
        World w(4, std::make_unique<EventNet>(4, seed, bad(), 0.2));
        Script script;
        script.switches = 0.35;
        w.failures = true;
        run(w, 60, &script);
        w.failures = false;
        // (Not before everybody has heard of the last time: the registry keeps the order, and this does not.)
        while (!w.friendly_known()) run(w, 1.0 / 72, nullptr);
        if (!w.friendly[0]) w.turn_friendly_fire();
        run(w, 20, nullptr);
        settle(w, 60, sum);
        // Nothing of the time before is left over: from now on everything counts again.
        const int lost = w.account.lost;
        const Script again;
        run(w, 5, &again);
        run(w, 20, nullptr);
        w.account.lost = 0;
        w.account.settle();
        CHECK_EQ(w.account.lost, lost);
        if (seed != 3) return;
        std::printf("    turned %llu times: %llu hits were spared, %llu claims came too late\n", Sum::n(sum.turned), Sum::n(sum.spared), Sum::n(sum.too_late));
        CHECK(sum.turned > 30 && sum.spared > 1000 && sum.too_late > 5);
    });
}

namespace {

rep::Way bad_way() {
    rep::Way w;
    w.latency = 0.06;
    w.jitter = 0.04;
    w.loss = 0.1;
    w.repeat = 0.05;
    w.late = 0.02;
    return w;
}

}  // namespace

// The same with the real registry: events are about real entities, the clocks follow real streams. Players and enemies die.
TEST(Battle_OverTheRegistry) {
    seeds(3, [&](u64 seed, Sum& sum) {
        auto carrier = std::make_unique<RegistryNet>(4, seed, bad_way());
        RegistryNet& net = *carrier;
        World w(4, std::move(carrier));
        Script script;
        script.players_die = 0.05;
        script.enemies_die = 0.5;
        net.open_world();
        w.add_things();
        run(w, 4, nullptr);
        w.failures = true;
        run(w, 60, &script);
        w.failures = false;
        run(w, 20, nullptr);
        settle(w, 60, sum);
        CHECK_EQ(net.resyncs(), u64(0));
    });
}

// And with everything that can happen to a session: the host goes somewhere else, somebody leaves and comes back, a
// network that is gone for a while. Hits that were on their way then may get lost, but none counts twice, none counts in
// another world, and afterwards everything counts again.
TEST(Battle_WorldsAndPlayersComeAndGo) {
    seeds(4, [&](u64 seed, Sum& sum) {
        auto carrier = std::make_unique<RegistryNet>(4, seed, bad_way());
        RegistryNet& net = *carrier;
        World w(4, std::move(carrier));
        Script script;
        script.players_die = 0.05;
        script.enemies_die = 0.3;
        net.open_world();
        w.add_things();
        run(w, 4, nullptr);
        net::Random r(seed ^ 0xBEEF);
        for (int part = 0; part < 12; part++) {
            run(w, 2 + 5 * r.unit(), &script);
            const rep::PeerId p = rep::PeerId(1 + r.below(3));
            switch (r.below(4)) {
                case 0: {  // another scene
                    w.account.excuse([](const std::string&, const Due&) { return true; });
                    net.open_world();
                    w.add_things();
                    break;
                }
                case 1: {  // he goes, and comes back after a while
                    w.account.excuse([&](const std::string&, const Due& d) { return d.machine == p || d.by == p; });
                    net.leave(p);
                    w.machines[p]->in_session = false;
                    w.machines[p]->core.session_ended();
                    run(w, 1 + 3 * r.unit(), &script);
                    net.join(p);
                    w.machines[p]->core.session_started();
                    w.machines[p]->in_session = true;
                    w.machines[p]->visit++;
                    break;
                }
                case 2: net.outage(p, 4 * r.unit()); break;
                default: break;
            }
        }
        run(w, 10, nullptr);
        // Whatever has happened before: now nothing gets lost any more.
        const size_t before = w.account.due.size();
        w.account.excuse([](const std::string&, const Due&) { return true; });
        script.players_die = script.enemies_die = 0;
        for (int i = 0; i < 4; i++) CHECK_MSG(net.present(rep::PeerId(i)), "%d is not back", i);
        run(w, 10, &script);
        run(w, 15, nullptr);
        CHECK(w.account.due.size() > before + 500);
        settle(w, 80, sum);
        CHECK_EQ(net.resyncs(), u64(0));
    });
}
