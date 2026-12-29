#include "game/enemies/more.hpp"

#include <algorithm>
#include <numeric>
#include <utility>

#include "base/hash.hpp"
#include "base/mutation.hpp"
#include "game/run/size.hpp"
#include "net/random.hpp"

namespace coop::enemies {

namespace {

std::vector<int> shuffled(int count, net::Random& random) {
    std::vector<int> order(size_t(count), 0);
    std::iota(order.begin(), order.end(), 0);
    if (!COOP_MUT("always_the_first_halls"))
        for (int i = count; i > 1; i--) std::swap(order[size_t(i - 1)], order[size_t(random.below(i))]);
    return order;
}

/// Drawing for one level must not follow another: neighbours have seeds that differ by one.
net::Random chance(const More::Level& level, u64 what) { return net::Random(Digest().add(u64(u32(level.seed))).add(what).value()); }

}  // namespace

float More::wanted(const Level& level) {
    const int fighters = run::fighters(level.stage, level.players);
    return float(fighters * chance(level, 1).between(1 - run::kFightersSpread, 1 + run::kFightersSpread));
}

i32 More::luck_of_next_hall(i32 seed) const {
    if (COOP_MUT("one_luck_for_all_halls")) return seed;
    return i32(u32(Digest().add(u64(u32(seed))).add(u64(u32(halls_))).value()));
}

void More::plan(const Level& level) {
    net::Random random = chance(level, 2);
    const std::vector<int> halls = shuffled(halls_, random);
    for (int round = 0; round < run::kPatrolsOnTop; round++)
        for (const int hall : halls) patrols_.push_back({hall, COOP_MUT("the_same_luck_for_all") ? level.seed : i32(u32(random.next()))});
}

std::optional<More::Patrol> More::next(const Level& level, const Census& now) {
    if (!run::grows_for(level.players) || level.stage < 0 || level.stage >= run::kGrowing) return {};
    if (!std::exchange(planned_, true)) plan(level);
    if (float(now.fighters) >= wanted(level) && !COOP_MUT("does_not_count_the_games_own")) return {};
    if (now.with_a_brain() >= run::of(run::kMostAlive, level.players) && !COOP_MUT("civilians_are_nobody")) return {};
    // A patrol seldom brings drones, and in the halls of stage 3 never. The rooms of that stage alone can have enough of them for three
    // players, and it must not have fewer fighters for that than for one.
    if (now.drones >= run::kMostDrones && !COOP_MUT("drones_are_nobody")) {
        if (drones_ == 0) drones_ = now.drones;
        if (now.drones > drones_) return {};
    }
    if (done_ == patrols_.size()) return {};
    return patrols_[done_++];
}

}  // namespace coop::enemies
