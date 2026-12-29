// What is said about each class of thing in the registry, and what is special about it, as data. The loop
// (props.hpp) treats all of them alike and looks here for the differences.
//
// An entity of kind kProp stands for one thing: `info` is its key and class, state field kValue + n is
// value number n of its class. No entity: everything is as the level was built.
#pragma once

#include <span>

#include "game/world/world.hpp"

namespace coop::world {

struct ValueRules {
    const char* name;
    u64 most = 1;        // larger values are nonsense
    bool one_way = false;  // from 0 to 1 and never back (broken, used). Nobody can refuse it
    bool gone = false;   // the object is destroyed with it: a missing one counts as 1
    bool item = false;   // which item is in it: kNoItem, kFirstItem or the id of its entity. The item decides who
                         // may do that, so nobody refuses it here
    int own_part = 0;    // so many bits for each player: everybody writes his own and reads the others'. 0: one value for all
    u64 stays = 0;       // own_part: these of his bits are his as long as he may come back, for he still stands there. The others end as soon as nothing is heard of him
    bool in_hub = false;  // also shared in the hub; the others depend on the save of each player there
    bool leads = false;  // the host writes a wish down although his own object cannot follow yet
    bool for_each = false;  // the game writes it into the own save, and it counts for each player like his own deed, whoever has done it
    int blocked_by = -1;  // a wish for anything but 0 is refused while this other value is not 0
};

/// The bits of one player in a value where everybody has so many.
constexpr u64 part_of(rep::PeerId p, int bits) { return ((u64(1) << bits) - 1) << (bits * p); }

struct ClassRules {
    const char* name;
    std::span<const ValueRules> values = {};
    /// Changes by itself after a time. On clients that is switched off, they hear of it (Things::hold_still).
    bool acts_alone = false;
    /// Moved by hands: who holds it owns its entity, which is there from the start (moved.hpp).
    bool by_hand = false;
};

const ClassRules& rules_of(Class);
inline constexpr int kClasses = int(Class::Crate) + 1;
inline constexpr int kMostValues = 2;

// Value numbers and values.
namespace door {
enum : int { kOpen, kLocked };
}
namespace card_slot {
enum : int { kAccepted };
}
namespace laser_frame {
enum : int { kType };  // LaserGrid.Type: none, alarm, heavy weapon alarm, lethal, barrier
}
namespace fuse_box {
enum : int { kPulled };
}
namespace coil_port {
enum : int { kOpen };
}
namespace plug_socket {
enum : int { kPlug };
}
namespace chip_socket {
enum : int { kChip, kLocked };
}
namespace pop_target {
enum : int { kFallen };
}
namespace merchant {
enum : int { kFree };
}
namespace airlock {
enum : int { kPlayers };
enum : u64 { kInside = 1, kCleaning = 2 };  // of one player
inline constexpr int kBits = 2;
}
namespace vending_machine {
enum : int { kApp, kNeeds };  // kApp: which one is open, by the order in which the screen has them
/// Of one player: what he needs the flap of the recycler and the tray for, and that he stands before the screen.
enum : u64 { kLid = 1, kTray = 2, kHere = 4 };
inline constexpr int kBits = 3;
inline constexpr u64 kMostApp = 15;
}
/// For values that name an item.
inline constexpr u64 kNoItem = 0;
inline constexpr u64 kFirstItem = 1;  // the one it was built with
/// Only ever read: what was in it belongs to somebody else, and its object is gone here. Nobody has taken it out.
inline constexpr u64 kLostItem = ~u64(0);

/// A smaller name below a key, for what belongs to a thing: the fuse of a fuse box, the coil of a port.
Key part_key(Key, u32 part);
/// The name of something that is part of an item: a plate of a spinner, the hinge of a steel target.
Key item_part_key(rep::EntityId item, u32 path);

}  // namespace coop::world
