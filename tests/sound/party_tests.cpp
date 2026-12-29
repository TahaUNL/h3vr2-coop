// Everybody does everything at once, over good and bad networks, and in the end everything was heard once by everybody.
#include "party.hpp"

using namespace coop;
using namespace coop::sound;

namespace {

/// The checked build is thirty times slower.
#if defined(_DEBUG) || defined(__SANITIZE_ADDRESS__)
constexpr int kLess = 4;
#else
constexpr int kLess = 1;
#endif

rep::Way good() { return {.latency = 0.01, .jitter = 0.004}; }
rep::Way bad() { return {.latency = 0.05, .jitter = 0.03, .loss = 0.08, .repeat = 0.03, .late = 0.02, .late_by = 0.2}; }

void evening(int players, const rep::Way& way, const Rules& rules, double seconds, int seeds, double may_miss) {
    int deeds = 0, heard = 0, missing = 0, late = 0, limited = 0, repeated = 0;
    int elsewhere = 0;
    double kilobytes = 0, delay = 0;
    const int first = std::atoi(testing::option("seed", "1"));
    const int count = std::atoi(testing::option("seeds", "0"));
    if (count > 0) seeds = count;
    else seconds /= kLess, seeds = std::min(seeds, 4 / kLess + 1);
    for (int seed = first; seed < first + seeds; seed++) {
        const int before = testing::failures();
        Party p(players, u64(seed), way, rules);
        const double from = p.net.now;
        p.run(seconds, true);
        const double to = p.net.now;
        p.run(3, false);
        const Party::Result r = p.settle(from, to);
        CHECK_EQ(r.twice, 0);
        CHECK_MSG(r.missing <= int(may_miss * r.heard), "%d of %d are missing", r.missing, r.heard);
        deeds += r.deeds, heard += r.heard, missing += r.missing, late += r.late, limited += r.limited, repeated += r.repeated;
        kilobytes += r.kilobytes / seconds / players;
        elsewhere += p.account.elsewhere;
        delay = std::max(delay, p.account.worst_delay);
        if (testing::failures() != before) {
            std::printf("    seed %d\n", seed);
            return;
        }
    }
    CHECK(deeds > 100 * players / kLess);
    CHECK_MSG(elsewhere <= heard / 500, "%d of %d were heard somewhere else", elsewhere, heard);
    std::printf("    %d deeds, heard %d times; %d missing (%d too late, %d too many), %d left out because they were heard already; %d heard elsewhere; at most %.2f s late; %.2f KB/s per player\n",
                deeds, heard, missing, late, limited, repeated, elsewhere, delay, kilobytes / seeds);
}

}  // namespace

TEST(Party_GoodNetwork) { evening(4, good(), {}, 60, 3, 0); }
TEST(Party_BadNetwork) { evening(4, bad(), {.off = 1}, 60, 4, 0.02); }
TEST(Party_TwoPlayers) { evening(2, bad(), {.off = 1}, 60, 3, 0.02); }
TEST(Party_EverybodyFiresAtOnce) { evening(4, good(), {.busy = 5}, 20, 2, 0.001); }

TEST(Party_FourAutomaticGuns) {
    // The most that a fight can bring: nothing is held back, and no frame has to play too much at once.
    for (const bool ideal : {true, false}) {
        Party p(4, 3, ideal ? good() : bad(), {.play = Rules::Play::Guns, .off = 1});
        const double from = p.net.now;
        p.run(30 / kLess, true);
        const double to = p.net.now;
        p.run(2, false);
        const Party::Result r = p.settle(from, to);
        CHECK_EQ(r.twice, 0);
        CHECK_EQ(r.limited, 0);
        CHECK_MSG(r.missing <= (ideal ? 0 : r.heard / 50), "%d of %d are missing", r.missing, r.heard);
        int begun = 0, at_once = 0;
        p.each([&](Machine& m) {
            begun = std::max(begun, m.most_begun);
            at_once = std::max(at_once, m.most_at_once);
        });
        CHECK(begun <= kMostInAFrame);
        std::printf("    %s network: %d deeds, %d missing; at most %d begun in one frame, %d at once, %.1f KB/s per player\n", ideal ? "good" : "bad", r.deeds, r.missing, begun,
                    at_once, r.kilobytes * kLess / 30 / 4);
    }
}

TEST(Party_LongOnesAreHeardExactlyAsLongAsTheyGoOn) {
    const int first = std::atoi(testing::option("seed", "1"));
    const int count = std::atoi(testing::option("seeds", kLess == 1 ? "12" : "3"));
    int followed = 0, points = 0, going = 0;
    for (int seed = first; seed < first + count; seed++) {
        const int before = testing::failures();
        Party p(3, u64(seed), seed % 2 ? good() : bad(), {.play = Rules::Play::LongOnes});
        net::Random r(u64(seed) * 77);
        for (int round = 0; round < 8; round++) {
            p.run(r.between(2, 8), true);
            const char* what = "after a while";
            switch (r.below(7)) {
                case 0:
                    if (p.has(3)) p.leave(3), what = "after player 3 has left";
                    else p.join(3), what = "after player 3 has joined";
                    p.run(1.5, r.chance(0.5));
                    break;
                case 1:
                    p.net.outage(rep::PeerId(1 + r.below(2)), r.between(0.5, 8));
                    what = "after a gap in the network";
                    p.run(9, true);
                    break;
                case 2:
                    p.open_world();
                    what = "in another world";
                    p.run(2, true);
                    break;
                case 3: {
                    // Meanwhile nobody hears him, nor he the others.
                    Machine& one = p[r.below(3)];
                    one.switch_off();
                    p.run(r.between(0.1, 14), true);
                    CHECK(one.followed().empty());
                    one.switch_on();
                    what = "after one had it switched off";
                    p.run(r.between(0, 3), true);
                    break;
                }
                default: break;
            }
            // Nobody does anything any more; what has no end goes on.
            p.run(5.5, false);
            p.compare_long_ones(what);
            points++;
            p.each([&](Machine& m) { going += int(m.followed().size()); });
        }
        p.each([&](Machine& m) { followed += int(m.core.counts().followed); });
        if (testing::failures() != before) {
            std::printf("    seed %d\n", seed);
            return;
        }
    }
    CHECK(followed > 20 * count);
    CHECK(going > count);
    std::printf("    %d long sounds followed, %d quiet moments, %d were going on in these\n", followed, points, going);
}
