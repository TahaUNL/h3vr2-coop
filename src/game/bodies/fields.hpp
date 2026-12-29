// The fields of a player's entity (schema.hpp: player_state, player_stream): what they say and how they are
// written. His wounds are the field of puppet::MarkList. Every reader returns false for bytes that make no
// sense and leaves what it was given as it is.
#pragma once

#include <vector>

#include "base/bytes.hpp"
#include "base/math.hpp"
#include "game/bodies/bodies.hpp"
#include "game/local_player.hpp"
#include "game/puppet/figure.hpp"
#include "rep/interp.hpp"
#include "rep/types.hpp"

namespace coop::bodies {

// ---- state

/// What his body gets when it falls.
struct Push {
    static constexpr u8 kAll = 7;
    static constexpr float kMost = 80;  // along each axis
    Vec3 impulse;    // newton seconds, for each link that gets it
    u8 link = kAll;  // the one that was hit; kAll: a blast has taken all of them
    friend bool operator==(const Push&, const Push&) = default;
};

/// kLife. Which life it is and what he does in it.
struct LifeState {
    Life life = Life::Waiting;
    /// Another number: another life, in a new body without wounds.
    u8 number = 0;
    /// So often he has died in this level, as he says himself (run/deaths.hpp). 0: not at all, or he does not know yet.
    u8 deaths = 0;
    // Dead only. One bit per link for what has come off; `severed`: the joint below that link.
    u8 exploded = 0, severed = 0;
    Push push;
    friend bool operator==(const LifeState&, const LifeState&) = default;
};
void write(Writer&, const LifeState&);
bool read(Bytes, LifeState&);

/// kHealth: 0 to 1 in steps of a 255th. 0 only when nothing is left.
void write_health(Writer&, float health);
bool read_health(Bytes, float&);

/// kOutfit: what he wears, by slot. The belt is part of it although nobody sees it.
using Outfit = std::array<local::ItemIndex, local::kWornSlots>;
void write(Writer&, const Outfit&);
bool read(Bytes, Outfit&);

/// kPowers.
struct Condition {
    bool ghost = false, quad_damage = false, in_menu = false, sits = false;
    friend bool operator==(const Condition&, const Condition&) = default;
};
void write(Writer&, const Condition&);
bool read(Bytes, Condition&);

/// kTall: puppet::how_tall(), in centimetres.
void write_tall(Writer&, float tall);
bool read_tall(Bytes, float&);

// ---- streams. The sample time comes with the field. Points are within half a millimetre, rotations within a
// hundredth of a degree.

inline constexpr u8 kCuts = 8;  // numbers of jumps and lives are sent modulo 8

/// kBody
struct BodySample {
    Pose eyes;             // world
    float feet = 0;        // height, world
    float room_floor = 0;  // height of the floor of his room, world: the torso that bullets hit starts there
    float yaw = 0;         // of the torso
    /// Raised by every jump (teleport, respawn): nobody blends across it.
    u8 cut = 0;
    /// LifeState::number of the life in which this was sampled.
    u8 life = 0;
};
void write(Writer&, const BodySample&);
bool read(Bytes, BodySample&);

/// kLeftHand, kRightHand
struct HandSample {
    /// What it holds; `wrist` is relative to that. kNoEntity: nothing that the others know, and world.
    rep::EntityId on = rep::kNoEntity;
    Pose wrist;
    u8 cut = 0;  // BodySample::cut of the same moment

    // Not sent. Between two samples that are not on the same thing: `share` of the way from the first one (0)
    // to this one (1). Each has to be brought into the world by itself.
    float share = 1;
    rep::EntityId from_on = rep::kNoEntity;
    Pose from_wrist;
};
void write(Writer&, const HandSample&);
bool read(Bytes, HandSample&);

/// kLeftFingers, kRightFingers: 62 bytes, each joint within a degree.
void write(Writer&, const local::Fingers&);
bool read(Bytes, local::Fingers&);
/// Between two samples of moving fingers.
inline constexpr double kFingerInterval = 2 * rep::kNetworkTick;

// What rep::Track shows between two samples.
BodySample blend(const rep::Stretch<BodySample>&);
HandSample blend(const rep::Stretch<HandSample>&);

}  // namespace coop::bodies

namespace coop::local {
Fingers blend(const rep::Stretch<Fingers>&);
}
