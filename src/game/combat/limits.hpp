// The host looks at every claim before it counts. This is not against cheats: a mistake somewhere, a number that is
// none, a loop that shoots, ends here and not in somebody's health.
#pragma once

#include <array>

#include "game/combat/messages.hpp"

namespace coop::combat {

/// Why a claim did not count. Goes back to the attacker for his log.
enum class Refusal : u8 {
    None,
    Nonsense,  // cannot be read, or says something about nobody
    TooMany,   // more in a second than any weapon can do
    TooFar,    // the place is not on the body
    TooMuch,   // more than any weapon can do
    Gone,      // what was hit is not there any more
    NotInPlay, // the player is dead, in a tube, loading
    Friend,    // friendly fire is off
    Failed,    // the game threw an exception while it was applied
    kCount
};
const char* name_of(Refusal);

/// `None`: possible. Looks at the numbers only.
Refusal check(const PlayerHit&);
Refusal check(const EnemyHit&);
Refusal check(const DroneHit&);

// The strongest round of the game (.50 BMG) takes 278 health at the muzzle, a full load of buckshot 115. There is room
// for several at once.
inline constexpr float kFastest = 2000;           // m/s; the fastest round leaves with 1026
inline constexpr float kHeaviest = 0.2f;          // kg; the heaviest has 0.047
inline constexpr float kMostBulletDamage = 1000;  // of one HitSummary, before armour and part
inline constexpr float kMostCall = 50000;         // any number of one call on an enemy: there a bullet can count 48 times
inline constexpr float kHardestPush = 600;        // N s in one network tick; the heaviest round gives 42 when it stays in him, a load of buckshot 13
inline constexpr float kReach = 0.5f;             // metres between a place and the body that it is said to be on

/// The damage of one HitSummary to a player as the game computes it, before armour, part and settings of the round.
float bullet_damage(std::span<const Contact>);

/// So much per second, and as much at once. Counted by the time at which he did it and not by the time at which it
/// arrives: after a hole in the network the hits of many seconds come together.
class Rate {
public:
    explicit Rate(double per_second) : per_second_(per_second), left_(per_second) {}
    bool take(double time, double amount = 1);

private:
    double per_second_, left_, at_ = 0;
};

/// Of one attacker.
struct Rates {
    Rate hits{60};     // on players and drones. Two guns of 900 rounds a minute give 30
    Rate calls{2000};  // on enemies: each bullet makes four for each link that it goes through
    Rate shots{300};   // the host fires for all enemies
};
/// What a claim takes from `hits`: cuts that only leave marks come with every network tick.
double weight(const PlayerHit&);

}  // namespace coop::combat
