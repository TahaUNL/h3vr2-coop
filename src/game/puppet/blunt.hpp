// A link of a puppet is moved by hand: the physics cannot push it, and whatever strikes it is thrown back harder than from
// a sosig that gives way. The game takes the strength of a blow from that impulse, so here is what it would have been.
#pragma once

#include <array>
#include <cmath>

#include "game/puppet/figure.hpp"

namespace coop::puppet {

/// How heavy a link is for what strikes it in the middle: itself, and a quarter of what hangs on each end. A rod that is
/// pushed at its end has a quarter of its mass.
inline float struck_mass(int link, const std::array<bool, kLinks>& gone, const std::array<bool, kLinks>& cut) {
    const auto hangs = [&](int upper) { return !gone[size_t(upper)] && !gone[size_t(upper - 1)] && !cut[size_t(upper)]; };
    float mass = kLinkMass[size_t(link)];
    if (link + 1 < kLinks && hangs(link + 1)) mass += 0.25f * kLinkMass[size_t(link + 1)];
    if (link > 0 && hangs(link)) mass += 0.25f * kLinkMass[size_t(link - 1)];
    return mass;
}

/// So much of the push would have been left if the link had given way. `weapon`: kg; `struck`: struck_mass().
inline float push_share(float weapon, float struck) { return weapon > 0 && struck > 0 ? struck / (weapon + struck) : 1; }

/// `strength`, `impulse` (N s): as the game has measured them. `weapon`: kg; `link`: of its own body, kg; `struck`:
/// struck_mass(). 0: the game would not have noticed this blow.
inline float strength_of_blow(float strength, float impulse, float weapon, float link, float struck) {
    if (!(weapon > 0) || !(link > 0) || !(struck > 0) || !(impulse > 0)) return strength;
    // MeleeWeapon.OnCollisionEnter and HandCollider.OnCollisionEnter.
    const float lighter = std::min(weapon, link);
    const auto bang = [](float speed) { return std::sqrt(speed + 0.5f) - 1; };
    const float measured = bang(impulse / lighter);
    if (!(measured > 0)) return strength;
    return strength * std::max(bang(impulse * push_share(weapon, struck) / lighter) / measured, 0.0f);
}

}  // namespace coop::puppet
