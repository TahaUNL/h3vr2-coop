// The model: after every quiet moment each client's pictures equal the host's enemies, and every kill was
// counted once. Which rules break it when they are missing: mutants.ps1.
#include <chrono>
#include <cstdio>
#include <cstdlib>

#include "model.hpp"

using namespace enemies_test;

namespace {

int runs(int normal) {
    const char* n = testing::option("seeds");
    return n ? std::atoi(n) : normal;
}

void play(Plan plan, int rounds, const char* what) {
    int kills = 0, player_kills = 0, thefts = 0, bodies = 0, got = 0, pulled = 0, bursts = 0, joins = 0, worlds = 0;
    // --seeds 300: more of them. --seed 217: this one only.
    const char* one = testing::option("seed");
    const u32 first = one ? u32(std::atoi(one)) : plan.seed;
    if (one) rounds = 1;
    const int before = testing::failures();
    for (int i = 0; i < runs(rounds) && testing::failures() - before < 10; i++) {
        plan.seed = first + u32(i);
        plan.clients = 1 + int(plan.seed % 3);
        // In half of the evenings there are people one can talk to, and in half of these it is the hub.
        plan.hub = plan.seed % 4 == 3;
        plan.people = plan.seed % 2 ? 6 : 0, plan.come_back = plan.hub ? 2 : 0;
        Model model(plan);
        model.run(1, false);
        for (int part = 0; part < 4; part++) {
            model.run(12, true);
            model.settle_and_compare();
        }
        kills += model.kills, player_kills += model.player_kills, thefts += model.thefts, bodies += model.bodies, pulled += model.pulled;
        bursts += model.bursts_seen, joins += model.joins, worlds += model.worlds;
        for (auto& m : model.machines) got += int(m->got.size());
    }
    std::printf("  %s: %d kills (%d by players), %d bursts seen, %d hands at clothes, %d things taken, %d pulled out of hands, %d joins, %d worlds\n", what,
                kills, player_kills, bursts, thefts, got, pulled, joins, worlds);
}

}  // namespace

TEST(Model_NothingLost) {
    Plan plan;
    plan.quality = {0.02, 0.0, 0, 0};
    plan.come_and_go = plan.worlds = false;
    play(plan, 6, "good network");
}
TEST(Model_BadNetwork) {
    Plan plan;
    plan.seed = 100;
    plan.quality = {0.06, 0.05, 0.1, 0.05};
    plan.come_and_go = plan.worlds = false;
    play(plan, 8, "bad network");
}
TEST(Model_PlayersComeAndGoAndTheHostChangesTheScene) {
    Plan plan;
    plan.seed = 200;
    play(plan, 16, "joins, losses, silence, worlds");
}
TEST(Model_ManyHitsAtOnce) {
    Plan plan;
    plan.seed = 300;
    plan.hits_per_second = 40;
    plan.sosigs = 10;
    play(plan, 8, "firefight");
}
TEST(Model_TheGameThrowsNowAndThen) {
    Plan plan;
    plan.seed = 400;
    plan.break_things = true;
    play(plan, 8, "errors in the game's code");
}
