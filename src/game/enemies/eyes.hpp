// How much an enemy sees of somebody who is how far away from him. The game reckons that the wrong way round (docs/ENEMIES.md, 2).
#pragma once

#include <algorithm>

#include "base/mutation.hpp"

namespace coop::enemies {

/// Three numbers of his eyes in the game (AISensor). Distances are parts of the distance at which he sees nobody any more.
struct Fall {
    float from = 1;   // Transition: up to here he sees everything
    float over = 0;   // TransitionSlope: behind it that changes, over so much
    float least = 1;  // MinFalloff: so much is left in the end
    friend bool operator==(const Fall&, const Fall&) = default;
};

/// AISensor.GetFalloffAt: how much of the time in which he has somebody before his eyes counts. When enough of it has come together within two
/// seconds he has noticed him.
inline float share_seen(const Fall& fall, float at) {
    if (at < fall.from) return 1;
    if (at >= fall.from + fall.over) return fall.least;
    return fall.least + (1 - fall.least) * std::clamp((at - fall.from) / fall.over, 0.0f, 1.0f);
}

/// It was to fall from 1 to `least`. In truth it jumps down to `least` and rises to 1 again: he looks at somebody in the middle of his sight for
/// as long as one likes and never notices him, and sees him at once when he goes further away. The formula cannot fall, so the lowest place is
/// lifted instead: just behind the middle he sees as much as the game lets him see at three quarters of the way, and nowhere less than in the game.
/// So nobody who comes towards him is noticed later than alone, and whoever stands in the middle is noticed as well.
inline Fall without_a_hole(const Fall& fall) {
    constexpr float kEnough = 0.55f;  // even the worst of them, who wants 0.8 of two seconds, has it after one and a half
    if (!(fall.over > 0) || COOP_MUT("nobody_in_the_middle_of_his_sight")) return fall;
    if (COOP_MUT("he_sees_less_at_the_edge")) return {fall.from, 0, kEnough};
    return {fall.from, fall.over, std::max(fall.least, kEnough)};
}

}  // namespace coop::enemies
