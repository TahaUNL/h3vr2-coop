// When a level ends and when a run is lost.
#include <algorithm>
#include <vector>

#include "game/run/referee.hpp"
#include "net/random.hpp"
#include "testing.hpp"

using namespace coop;
using run::Contender;
using run::Referee;
using run::Standing;
using Verdict = run::Referee::Verdict;

namespace {

constexpr Contender alive(rep::PeerId peer, bool at_exit = false) { return {.peer = peer, .in_world = true, .at_exit = at_exit}; }
constexpr Contender dead(rep::PeerId peer) { return {.peer = peer, .in_world = true, .dead = true}; }
constexpr Contender loading(rep::PeerId peer, double seconds) { return {.peer = peer, .loading = seconds}; }
constexpr Contender silent(Contender c, double seconds) {
    c.silent = seconds;
    return c;
}
constexpr Contender out(Contender c) {
    c.out = true;
    return c;
}
constexpr Contender spared(Contender c, double seconds) {
    c.spared = seconds;
    return c;
}

const run::Exit kUp{.to_hub = false, .stage = {0, 1}}, kHome{.to_hub = true};

/// Runs the referee with the same picture for a while. Stops at a verdict.
Verdict watch(Referee& r, const std::vector<Contender>& all, double& now, double seconds) {
    for (const double end = now + seconds; now < end;) {
        now += 0.05;
        if (const Verdict v = r.update(all, now, 0.05); v != Verdict::GoesOn) return v;
    }
    return Verdict::GoesOn;
}

}  // namespace

TEST(Referee_WhoCounts) {
    CHECK(run::standing(alive(1)) == Standing::Up);
    CHECK(run::standing(dead(1)) == Standing::Down);
    CHECK(run::standing(loading(1, 0)) == Standing::Up);  // he is on his way
    CHECK(run::standing(loading(1, 59)) == Standing::Up);
    CHECK(run::standing(loading(1, 61)) == Standing::Gone);
    // A gap in the network, or a headset on somebody's forehead, changes nothing: the network gives somebody up after a minute.
    CHECK(run::standing(silent(alive(1), 50)) == Standing::Up);
    CHECK(run::standing(silent(dead(1), 50)) == Standing::Down);
    // Who is out by the book is down wherever he is, and who gets up again is up.
    CHECK(run::standing(out(alive(1))) == Standing::Down);  // he has come in, and is not laid down yet
    CHECK(run::standing(out(loading(1, 5))) == Standing::Down);
    CHECK(run::standing(out(loading(1, 61))) == Standing::Gone);
    CHECK(run::standing(spared(dead(1), 0)) == Standing::Up && run::standing(spared(dead(1), 59)) == Standing::Up);
    CHECK(run::standing(spared(dead(1), 61)) == Standing::Down);
    // He has died and does not know himself yet for which time.
    Contender fresh = dead(1);
    fresh.no_number = 0.1;
    CHECK(run::standing(fresh) == Standing::Up);
    fresh.no_number = 1;
    CHECK(run::standing(fresh) == Standing::Down);
}

TEST(Referee_ARunIsLostByADeathOnly) {
    using Case = std::pair<std::vector<std::vector<Contender>>, Verdict>;
    constexpr Verdict on = Verdict::GoesOn, lost = Verdict::Lost, relief = Verdict::Relief;
    for (const auto& [all, verdict] : std::vector<Case>{
             {{{alive(0)}}, on},
             {{{dead(0)}}, lost},  // nobody knows who was up last
             {{{dead(0), alive(1)}}, on},
             {{{dead(0), alive(1)}, {dead(0), dead(1)}}, lost},
             {{{alive(0), alive(1)}, {dead(0), dead(1)}}, lost},
             {{{dead(0), alive(1)}, {dead(0)}}, relief},
             {{{dead(0), silent(alive(1), 30)}, {dead(0)}}, relief},
             {{{dead(0), alive(1), dead(2)}, {dead(0), dead(2)}}, relief},
             {{{dead(0), alive(1), alive(2)}, {dead(0), dead(2)}}, lost},  // one has gone, and the other one has died
             {{{dead(0), alive(1), alive(2)}, {dead(0), alive(2)}, {dead(0), dead(2)}}, lost},
             {{{dead(0), alive(1), alive(2)}, {dead(0), dead(1), alive(2)}, {dead(0), dead(1)}}, relief},
             {{{dead(0), loading(1, 50)}, {dead(0), loading(1, 70)}}, relief},
             {{{dead(0), out(loading(1, 5))}}, lost},
             {{{dead(0), alive(1)}, {dead(0)}, {spared(dead(0), 0)}}, on},
             {{{dead(0), alive(1)}, {spared(dead(0), 0)}, {spared(dead(0), 61)}}, lost},  // he does not get up after all
         }) {
        Referee r;
        Verdict last = on;
        for (const auto& frame : all) last = r.update(frame, 1, 0.1);
        CHECK_MSG(last == verdict, "case %d: %d instead of %d", int(last), int(last), int(verdict));
    }
}

TEST(Referee_AtTheExitAlone) {
    Referee r;
    double now = 10;
    CHECK(watch(r, {alive(0, true)}, now, 5) == Verdict::GoesOn);  // to stand there is not enough
    CHECK(r.pulled(0, kUp, now));
    CHECK(watch(r, {alive(0, true)}, now, 1) == Verdict::Ended);
    CHECK_IN_RANGE(now, 15, 15.2);
    CHECK(r.exit() == kUp);
}

TEST(Referee_TheOthersHaveHalfAMinute) {
    Referee r;
    double now = 100;
    r.pulled(1, kUp, now);
    CHECK(watch(r, {alive(0), alive(1, true), alive(2)}, now, 29.8) == Verdict::GoesOn);
    CHECK(r.counting() && r.who() == 1);
    CHECK_EQ(r.ends(), 130.0);
    CHECK(watch(r, {alive(0), alive(1, true), alive(2)}, now, 1) == Verdict::Ended);
    CHECK_IN_RANGE(now, 129.9, 130.2);
    CHECK(!r.counting());
}

TEST(Referee_TheLastOneWhoComesEndsIt) {
    Referee r;
    double now = 0;
    r.pulled(2, kHome, now);
    CHECK(watch(r, {alive(0), alive(1), alive(2, true)}, now, 5) == Verdict::GoesOn);
    CHECK(watch(r, {alive(0), alive(1, true), alive(2, true)}, now, 5) == Verdict::GoesOn);
    CHECK(watch(r, {alive(0, true), alive(1, true), alive(2, true)}, now, 5) == Verdict::Ended);
    CHECK_IN_RANGE(now, 10, 10.3);
}

TEST(Referee_NobodyWaitsForTheDeadTheAbsentAndThoseWhoLoad) {
    for (const Contender& other : {dead(1), silent(alive(1), 4), silent(alive(1), 30), loading(1, 3), out(alive(1)), out(loading(1, 3))}) {
        Referee r;
        double now = 0;
        r.pulled(0, kUp, now);
        CHECK(watch(r, {alive(0, true), other}, now, 1) == Verdict::Ended);
    }
}

TEST(Referee_HeCanStepBack) {
    Referee r;
    double now = 0;
    r.pulled(1, kUp, now);
    watch(r, {alive(0), alive(1, true)}, now, 10);
    CHECK(watch(r, {alive(0), alive(1, false)}, now, 0.8) == Verdict::GoesOn);  // a step too far, and back
    CHECK(r.counting());
    watch(r, {alive(0), alive(1, true)}, now, 1);
    CHECK(r.counting());
    watch(r, {alive(0), alive(1, false)}, now, 1.2);
    CHECK(!r.counting());
    CHECK(watch(r, {alive(0), alive(1, true)}, now, 60) == Verdict::GoesOn);  // he would have to pull again
    r.pulled(1, kUp, now);
    CHECK_EQ(r.ends(), now + 30);
}

TEST(Referee_SomebodyElseStaysAtTheExit) {
    for (const bool dies : {false, true}) {
        Referee r;
        double now = 0;
        r.pulled(1, kUp, now);
        watch(r, {alive(0), alive(1, true), alive(2, true)}, now, 3);
        CHECK(r.pulled(2, kUp, now));
        watch(r, {alive(0), dies ? dead(1) : alive(1, false), alive(2, true)}, now, 2);
        CHECK(r.counting() && r.who() == 2);
        CHECK_EQ(r.ends(), 30.0);  // the time goes on
        std::vector<Contender> without{alive(0), alive(2, true)};
        CHECK(watch(r, without, now, 40) == Verdict::Ended);
        CHECK_IN_RANGE(now, 29.9, 30.2);
    }
}

TEST(Referee_TheFirstExitCounts) {
    Referee r;
    CHECK(r.pulled(1, kUp, 0));
    CHECK(!r.pulled(2, kHome, 1));
    CHECK(r.pulled(2, kUp, 1));
    CHECK(r.exit() == kUp && r.who() == 1);
}

TEST(Referee_DeathEndsTheCountdownOnlyIfNobodyIsLeft) {
    Referee r;
    double now = 0;
    r.pulled(1, kUp, now);
    watch(r, {alive(0), alive(1, true)}, now, 1);
    CHECK(watch(r, {alive(0), dead(1)}, now, 1) == Verdict::GoesOn);
    CHECK(!r.counting());
    r.pulled(0, kUp, now);
    CHECK(watch(r, {dead(0), dead(1)}, now, 1) == Verdict::Lost);
    CHECK(!r.counting());
}

/// Against the rule written down once more in the plainest way.
TEST(Referee_ByChance) {
    int verdicts[4] = {};
    for (u64 seed = 1; seed <= 300; seed++) {
        net::Random random(seed);
        Referee r;
        std::vector<Contender> all;
        for (int p = 0; p < 1 + random.below(4); p++) all.push_back(alive(rep::PeerId(p)));
        std::vector<double> away(4, 0);
        std::vector<int> pullers;
        std::vector<int> last_up;
        double now = 0, ends = 0;
        run::Exit exit;
        for (int step = 0; step < 3000; step++) {
            now += 0.05;
            for (Contender& c : all) {
                if (random.chance(0.01)) c.at_exit = !c.at_exit;
                if (random.chance(0.004)) c.dead = !c.dead;
                if (random.chance(0.003)) c.silent = c.silent > 0 ? 0 : 0.01;
                if (c.silent > 0) c.silent += 0.05;
                if (c.peer != 0 && random.chance(0.002)) c.in_world = !c.in_world;
                c.loading = c.in_world ? 0 : c.loading + 0.05;
            }
            if (random.chance(0.02)) {
                const Contender& c = all[size_t(random.below(int(all.size())))];
                const run::Exit wanted = random.chance(0.8) ? kUp : kHome;
                if (c.at_exit && c.in_world && !c.dead && c.silent == 0) {
                    const bool free = pullers.empty();
                    CHECK_EQ(r.pulled(c.peer, wanted, now), free || wanted == exit);
                    if (free) exit = wanted, ends = now + 30;
                    if ((free || wanted == exit) && std::find(pullers.begin(), pullers.end(), c.peer) == pullers.end()) pullers.push_back(c.peer), away[c.peer] = 0;
                }
            }
            bool down = false, all_there = true;
            std::vector<int> up;
            for (const Contender& c : all) {
                if (c.in_world ? !c.dead : c.loading < 60) up.push_back(c.peer);
                down |= c.in_world && c.dead;
                if (c.in_world && !c.dead && c.silent == 0 && !c.at_exit) all_there = false;
                const bool stands_there = c.in_world && !c.dead && c.silent == 0 && c.at_exit;
                away[c.peer] = stands_there ? 0 : away[c.peer] + 0.05;
            }
            std::erase_if(pullers, [&](int p) { return all[size_t(p)].dead || away[size_t(p)] >= 1; });
            const bool somebody_died = last_up.empty() || std::any_of(last_up.begin(), last_up.end(), [&](int p) { return all[size_t(p)].in_world && all[size_t(p)].dead; });
            const Verdict expected = up.empty() && down ? (somebody_died ? Verdict::Lost : Verdict::Relief) : !pullers.empty() && (all_there || now >= ends) ? Verdict::Ended : Verdict::GoesOn;
            if (!(up.empty() && down)) last_up = up;
            const Verdict v = r.update(all, now, 0.05);
            REQUIRE_MSG(v == expected, "seed %llu step %d: %d instead of %d", static_cast<unsigned long long>(seed), step, int(v), int(expected));
            if (v != Verdict::GoesOn) {  // the next level
                verdicts[size_t(v)]++;
                r.reset();
                pullers.clear();
                last_up.clear();
                for (Contender& c : all) c.dead = c.at_exit = false;
                continue;
            }
            REQUIRE(r.counting() == !pullers.empty());
            if (r.counting()) REQUIRE(r.who() == pullers.front() && r.exit() == exit);
        }
    }
    CHECK(verdicts[size_t(Verdict::Ended)] > 1000 && verdicts[size_t(Verdict::Lost)] > 1000 && verdicts[size_t(Verdict::Relief)] > 10);
}
