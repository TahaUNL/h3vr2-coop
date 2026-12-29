#include "game/ghost/cases.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "base/mutation.hpp"

namespace coop::ghost {

namespace {
constexpr double kWait = 0.03;    // for news from the place where it could have gone
constexpr double kMemory = 0.12;
constexpr double kCounted = 0.5;  // both, of a gun that counts: there a chamber is hardly ever emptied by hand
}  // namespace

void CaseWatch::look(double time, const std::array<RoundState, size_t(kMostRounds)>& rounds, std::vector<SpentCase>& thrown) {
    const double since = time - std::exchange(looked_at_, time);
    if (!known_) {
        // The gun has just come to somebody else. What its last owner has thrown out before that has been heard of and not been shown yet.
        const bool goes_on = since >= 0 && since < kCounted && !COOP_MUT("his_last_cases_are_lost");
        for (size_t i = 0; goes_on && i < rounds.size(); i++)
            for (int n = thrown_since(before_[i].thrown.count, rounds[i].thrown.count); n > 0; n--) thrown.push_back({rounds[i].thrown.type, int(i), rounds[i].thrown.from});
        before_ = rounds;
        gone_.clear();
        come_.clear();
        known_ = true;
        return;
    }
    if (gone_.empty() && come_.empty() && rounds == before_) return;
    for (size_t i = 0; i < rounds.size(); i++) {
        const RoundState &was = before_[i], &is = rounds[i];
        const bool same = was.type == is.type;
        const int counted = COOP_MUT("nobody_counts") ? 0 : thrown_since(was.thrown.count, is.thrown.count);
        for (int n = 0; n < counted; n++) {
            thrown.push_back({is.thrown.type, int(i), is.thrown.from});
            come_.push_back({thrown.back(), time});
        }
        counts_ |= counted > 0;
        if (counted == 0 && was.type != kNoItem && was.fired && !(same && is.fired)) gone_.push_back({{was.type, int(i), was.pose}, time});
        if (is.type != kNoItem && is.fired && !same) come_.push_back({{is.type, int(i), is.pose}, time});
    }
    before_ = rounds;
    const double wait = counts_ ? kCounted : kWait, memory = counts_ ? kCounted : kMemory;

    std::erase_if(gone_, [&](const Move& g) {
        const auto there = std::find_if(come_.begin(), come_.end(), [&](const Move& c) {
            return c.round.type == g.round.type && c.round.place != g.round.place && std::fabs(c.time - g.time) <= memory;
        });
        if (there != come_.end() && !COOP_MUT("case_leaves_with_every_step")) {
            come_.erase(there);
            return true;
        }
        if (time - g.time < wait) return false;
        thrown.push_back(g.round);
        return true;
    });
    std::erase_if(come_, [&](const Move& c) { return time - c.time > memory; });
}

}  // namespace coop::ghost
