#include "game/enemies/people.hpp"

#include <algorithm>
#include <cmath>

#include "base/math.hpp"
#include "base/mutation.hpp"

namespace coop::enemies {

namespace {

constexpr double kLooks = 3;      // seconds that he looks the same way, on average
constexpr double kUneven = 0.6;   // how much of that the beginning may be late

/// 0 to 1, but never 1: chance number `which` of his angle `n`.
double chance(i32 seed, i64 n, u64 which) {
    return double(Digest().add(u64(u32(seed))).add(u64(n)).add(which).value() >> 11) * 0x1p-53;
}

}  // namespace

bool is_merchant(i32 seed) {
    static const auto seeds = [] {
        std::array<i32, kMerchants.size()> all{};
        std::ranges::transform(kMerchants, all.begin(), seed_of_person);
        return all;
    }();
    return std::ranges::find(seeds, seed) != seeds.end();
}

float Gaze::at(i32 seed, double host_time, float most) {
    if (COOP_MUT("all_look_ahead")) return 0;
    const auto begins = [&](i64 n) { return kLooks * (double(n) + kUneven * chance(seed, n, 0)); };
    i64 n = i64(std::floor(host_time / kLooks));
    if (host_time < begins(n)) n--;
    // The clock of the host is put right a little now and then. He does not turn back for that.
    const auto [last, first] = last_.try_emplace(seed, n);
    if (!first && n == last->second - 1 && !COOP_MUT("he_looks_back")) n = last->second;
    last->second = n;
    // GaussianRandom.Value(most / 2), with its logarithm to the base of ten.
    const double drawn = std::sin(chance(seed, n, 1) * 2 * double(kPi)) * std::sqrt(-2 * std::log10(1 - chance(seed, n, 2)));
    return std::clamp(float(drawn) * most * 0.5f, -most, most);
}

Afterwards afterwards(bool hub, bool over, const Borrowed& he) {
    if (hub) {
        if (he.dead && !he.gone && !COOP_MUT("a_dead_one_is_given_back")) return Afterwards::Another;
        if (over && he.gone && !COOP_MUT("the_gone_stay_gone_after_the_session")) return Afterwards::Another;
        if (over && !he.gone && (he.touched || he.led) && !COOP_MUT("the_wounded_stay_after_the_session")) return Afterwards::Another;
        if (over && COOP_MUT("whole_ones_are_exchanged")) return Afterwards::Another;
    }
    return he.led && !he.gone ? Afterwards::GoesOn : Afterwards::AsHeIs;
}

}  // namespace coop::enemies
