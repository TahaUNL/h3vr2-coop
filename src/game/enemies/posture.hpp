// How an enemy stands or lies at one moment: the poses of his links, as they are sent and as they are shown
// between two samples. As long as his joints hold, a link is where its neighbour ends; only what is different
// from that is sent, and between two samples the joints stay closed.
#pragma once

#include "base/bytes.hpp"
#include "game/puppet/figure.hpp"
#include "rep/interp.hpp"

namespace coop::enemies {

/// How often the others get a new sample of something while it moves. `Own`: no other one follows. He is one of the people whom every machine
/// has, and from here on each game moves its own; the next sample says that he is led again.
enum class Pace : u8 { Fast, Medium, Slow, Own };
inline constexpr int kPaces = 3;  // of what moves
constexpr int ticks(Pace p) { return p == Pace::Medium ? 4 : p == Pace::Slow ? 12 : 2; }  // of the network
constexpr double seconds(Pace p) { return ticks(p) * rep::kNetworkTick; }

inline constexpr u8 kAllLinks = (1u << puppet::kLinks) - 1;

struct Posture {
    puppet::Links links;    // world. Of links that are not there: whatever was there last
    u8 there = kAllLinks;   // bit per link: it has not burst
    u8 cut = 0;             // 0 to 3. Another number: he was put somewhere else, nobody saw him go there
    Pace pace = Pace::Fast; // so long after this one the next sample comes, if he moves
};

/// Between two samples; found by rep::Track.
Posture blend(const rep::Stretch<Posture>&);

/// 14 bytes for one link, about 30 for a whole body, more when he is in pieces. Off by at most a millimetre and
/// 0.3 degrees.
void write(Writer&, const Posture&);
bool read(Reader&, Posture&);

/// `now` is worth a new sample for somebody who has `sent`: 2 mm or 0.4 degrees at any link.
bool differs(const Posture& sent, const Posture& now);
/// He cannot have come from there to here in this time by himself.
bool jumped(const Posture& before, const Posture& now, double seconds);

/// The middle of what is left of him; the torso as long as there is one.
Vec3 middle(const Posture&);
/// Puts the links that are not there where they would be if they still hung on him: nobody sees them, but wounds
/// around the stump are painted from there.
void hang_missing(Posture&);

}  // namespace coop::enemies
