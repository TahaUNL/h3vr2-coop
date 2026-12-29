// The words of the co-op game in the registry: kinds, fields, events. One table for all features, so
// that no two of them use the same number. What the values contain is written next to the encoders of
// the feature named here. Every change of meaning raises kSchema: peers with another one cannot join.
#pragma once

#include "rep/types.hpp"

namespace coop::game {

inline constexpr u32 kSchema = 7;

// ---- kinds

enum : rep::Kind {
    kRun = 1,  // run: one per world, what belongs to nobody and nothing (alarm, exit vote, time)
    kPlayer,   // bodies: one per player, owned by him
    kItem,     // items
    kEnemy,    // enemies: sosigs that live on the host
    kDrone,    // enemies: flying machines and mines
    kProp,     // world: doors, locks, breakables ... that differ from their initial state
    kCrate,    // world: loot containers
};

// ---- fields. Numbers are per kind; state and stream fields have separate counts.

namespace run_state {  // game/run; kAlarm, kStock and kUploads: game/world; kStores: game/stores; kOpen: game/map; from kTimed on: game/ranges
enum : rep::FieldId { kPhase = 1, kExit, kAlarm, kSlowdown, kDifficulty, kPlaces, kRules = 8, kDeaths, kFreed, kStock = 12, kUploads, kStores, kOpen, kTimed = 16, kCourse, kTarget = 32, kCourseTarget = 96 };
inline constexpr int kMostTargets = 64;  // kTarget + number, kCourseTarget + number
}
namespace player_state {  // game/bodies
enum : rep::FieldId { kLife = 1, kHealth, kOutfit, kMarks, kPowers, kTall };
}
namespace player_stream {
enum : rep::FieldId { kBody = 1, kLeftHand, kRightHand, kLeftFingers, kRightFingers, kFist };  // kFist + hand: game/led
}
namespace item_state {  // game/items; kLook, kSeats: game/ghost
enum : rep::FieldId { kPlace = 1, kContent, kLook, kSeats, kCut };
}
namespace item_stream {  // game/ghost, except kPose: game/items, and kWish: game/led
enum : rep::FieldId { kPose = 1, kMeta, kWish, kRound = 8, kPart = 32 };  // kRound + slot (24), kPart + renderer (up to 95)
inline constexpr int kMostRounds = 24, kMostParts = 95;
}
namespace enemy_state {  // game/enemies
enum : rep::FieldId { kLook = 1, kLife, kMarks, kWound, kMood };
}
namespace enemy_stream {
enum : rep::FieldId { kLinks = 1 };
}
namespace drone_state {
enum : rep::FieldId { kLife = 1 };
}
namespace drone_stream {
enum : rep::FieldId { kPose = 1 };
}
namespace prop_state {  // game/world; + number of the value. On the entity with key 0: a piece of the list of the level
enum : rep::FieldId { kValue = 1 };
}
namespace prop_stream {
enum : rep::FieldId { kMoving = 1 };
}
namespace crate_state {
enum : rep::FieldId { kPlace = 1 };
}
namespace crate_stream {
enum : rep::FieldId { kLid = 1 };
}

// ---- events

enum : rep::EventKind {
    // items (game/items)
    kAsk = 1,        // to the owner: give me what you hold
    kClearItems,     // to the host: a clear button of the wrist menu. From him to all: he has cleared up
    kOutOfBag = 5,   // to the owner of a bag that he holds open: my hand has taken this out of it. His answer, only when it is no. 3 and 4 were used once
    // combat (game/combat)
    kShot = 10,      // to all: a gun was fired, with the finished numbers
    kBlast,          // to all: something exploded here
    kSwing,          // to all: an enemy strikes
    kPlayerHit,      // to the victim: my bullet or blow hit you
    kEnemyHit,       // to the host: what my hits did to an enemy
    kObjectHit,      // to the host: my bullet or blow hit a drone
    kHitResult,      // to the attacker: what it did
    kCapsule,        // to all: a powerup was used
    kCutOver,        // game/led. To the owner of a thing: in the host's game its blade is in nobody any more
    // enemies (game/enemies)
    kEnemyOrder = 40,  // to the host: a tool makes or removes an enemy or a drone
    kSteal,            // to the host: my hand is at this piece of an enemy
    kGrowthHit,        // to the host: my bullet or blade hit a growth on an infected enemy
    kBodyPull,         // to the host: my hand holds an enemy's body, and wants it there
    // world (game/world)
    kPropose = 50,   // to the host: my prop has changed. Back: it has been decided
    kAlarmAsk,       // to the host: an alarm was set off here
    kScanned,        // to all: somebody has scanned this
    kStockUse = 55,  // to the host: I have put something into a common stock, or taken it out
    kUploaded,       // to the host: I have uploaded this from the CHIPs of a vending machine
    // run (game/run)
    kExitAsk = 60,   // to the host: I am at an exit
    kSlowAsk,        // to the host: slow motion
    // map (game/map)
    kOpened = 65,    // to the host: I have been in a room or a square of a hall that was not open yet
    // sound (game/sound)
    kSound = 70,     // to all: a short one
    kLongSound,      // to all: one that goes on starts or stops
    kTension,        // to a player: an enemy goes for you, the music rises
    // ranges (game/ranges)
    kTargetHit = 81, // to the host: what my player has done to targets and in a course. Back: number of the last one that was dealt with
    // the mod itself (src/mod)
    kMissing = 90,   // to each of the others: these features are off here
};

}  // namespace coop::game
