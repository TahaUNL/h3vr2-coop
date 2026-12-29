#include "game/enemies/pace.hpp"

#include <algorithm>

#include "base/mutation.hpp"

namespace coop::enemies {

namespace {
constexpr float kNear = 15, kMiddle = 40;

constexpr float cost(Pace p) { return 1.0f / float(ticks(p)); }
/// Whoever fights counts as half as far away.
float rank(const Mover& m) { return m.busy ? m.distance * 0.5f : m.distance; }
}  // namespace

Pace wanted(float distance, bool busy) {
    if (distance <= kNear) return Pace::Fast;
    if (distance <= kMiddle) return busy ? Pace::Fast : Pace::Medium;
    return busy ? Pace::Medium : Pace::Slow;
}

void share_out(std::span<Mover*> movers, float budget) {
    float all = 0;
    for (Mover* m : movers) all += cost(m->pace = wanted(m->distance, m->busy));
    if (all <= budget || COOP_MUT("pace_no_budget")) return;

    std::sort(movers.begin(), movers.end(), [](const Mover* a, const Mover* b) { return rank(*a) > rank(*b); });
    for (Pace from : {Pace::Fast, Pace::Medium})
        for (Mover* m : movers) {
            if (all <= budget) return;
            if (m->pace != from) continue;
            const Pace less = Pace(u8(from) + 1);
            all += cost(less) - cost(from);
            m->pace = less;
        }
}

float priority(float distance, bool busy) { return (busy ? 2.0f : 1.0f) / (1 + std::max(distance, 0.0f) * 0.1f); }

}  // namespace coop::enemies
