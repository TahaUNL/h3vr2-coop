// The fields of a look as bytes. Numbers are sent in whole steps, so what arrives is off by at most half a step:
//   lengths    0.05 mm, along each axis
//   rotations  0.05° about each axis: together at most 0.044° off
//   scales     1/1024 of the scale in the prefab
//   blend      0.8 of 100
// Lengths reach 3.2 m from the prefab's place (parts) or from the item (rounds); what is beyond ends there.
//
// A part is sent as its difference from the prefab, and only the axes that differ: at rest 1 byte, a slide or a hinge that
// moves along or about one axis 3, a part that moves in every way 11. A round takes 14 bytes.
#pragma once

#include <bitset>
#include <vector>

#include "base/bytes.hpp"
#include "game/ghost/state.hpp"
#include "rep/interp.hpp"

namespace coop::ghost {

inline constexpr float kLengthStep = 0.00005f;               // metres
inline constexpr float kAngleStep = 0.05f * kDegToRad;       // radians
inline constexpr float kRatioStep = 1.0f / 1024;
inline constexpr int kMostSteps = 65535;                     // of a length or a ratio, to each side

// ---- kPart

/// How a part differs from the prefab. Without changes: not at all.
struct PartChange {
    enum class Sight : u8 { AsInPrefab, Hidden, Shown };

    bool away = false;    // false: everything is exactly as in the prefab
    Sight sight = Sight::AsInPrefab;  // when it is hidden the rest does not count
    Vec3 move;            // metres, relative to the item
    Quat turn;            // in the part's own axes
    Vec3 grow{1, 1, 1};   // factor
    u16 mesh = kUnknown;  // kUnknown: as in the prefab
    u16 material = kUnknown;
    float blend = 0;      // added
    friend bool operator==(const PartChange&, const PartChange&) = default;
};

/// Everything is as in the prefab.
void write_rest(Writer& out);
/// Anything else.
void write_part(const Part& part, const PartState& state, Writer& out);
bool read_part(Bytes value, PartChange& out);
PartState apply(const Part& part, const PartChange& change);

/// Between two samples. A part never moves to a place where it is hidden, and it does not go on without news.
PartChange blend(const rep::Stretch<PartChange>&);

// ---- kRound

void write_round(const RoundState& round, Writer& out);
bool read_round(Bytes value, RoundState& out);
RoundState blend(const rep::Stretch<RoundState>&);

// ---- kMeta

/// Which fields there are. A look is complete when all of them have arrived.
struct Meta {
    /// False: the owner has stopped watching the item (it left his hands); what the fields say may be old.
    bool live = false;
    u8 look = 0;  // number of the kLook that belongs to it; 0: there is none
    std::bitset<size_t(kMostParts)> parts;
    std::bitset<size_t(kMostRounds)> rounds;
    friend bool operator==(const Meta&, const Meta&) = default;
};
void write_meta(const Meta& meta, Writer& out);
bool read_meta(Bytes value, Meta& out);

// ---- kSeats

/// Poses of the rounds in a magazine, from the top. They depend only on what is in it, and what is right for a full one
/// is right for a half empty one too; so a few of these are enough for the whole life of a magazine.
using SeatTable = std::vector<Pose>;

inline constexpr size_t kMostStacks = 8;
inline constexpr size_t kMostLabels = 32;
inline constexpr size_t kMostTables = 16;
inline constexpr size_t kMostShells = 128;

struct SeatPlan {
    u8 generation = 0;  // raised when the tables get new numbers
    std::vector<Pose> mounts;  // of the magazines, relative to the item
    std::vector<SeatTable> tables;
};
void write_seats(const SeatPlan& plan, Writer& out);
bool read_seats(Bytes value, SeatPlan& out);

// ---- kLook

struct Look {
    u8 number = 0;       // another one after somebody has started to watch the item anew; never 0
    u8 generation = 0;   // of the seat tables it means
    u32 time = 0;        // of the time that all share, in steps of 0.1 ms like the streams; goes round
    LookState state;
    std::vector<u8> tables;  // per stack: number of its seat table
};
void write_look(const Look& look, Writer& out);
bool read_look(Bytes value, Look& out);
u32 look_time(double seconds);
/// Whether `time` has come at the moment `now`.
bool is_due(u32 time, double now);

}  // namespace coop::ghost
