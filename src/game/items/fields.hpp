// What the fields of an item entity say, and how it is written: info, kPlace, kContent and kPose of
// game/schema.hpp, and the arguments of claims, gifts and events about items. Every decoder refuses what the
// encoder cannot have written.
#pragma once

#include <vector>

#include "base/math.hpp"
#include "game/stores/stores.hpp"
#include "rep/types.hpp"

namespace coop::items {

using rep::EntityId;
using rep::PeerId;

// ---- info: what it is, for good

struct Info {
    u16 def = 0xFFFF;   // number in the table of definitions (content::Index)
    u64 key = 0;        // of a thing that every machine has made for itself; 0: it has to be built
    u64 original = 0;   // with a key: identity of its content before anybody had touched it
    friend bool operator==(const Info&, const Info&) = default;
};
void write(std::vector<u8>& out, const Info&);
bool read(Bytes, Info&);

// ---- kPlace: where it is

/// The holster to which its wearer has locked something: wherever that is, his game brings it back there, and nobody else gets it. It counts as long as it belongs to him.
struct Tie {
    PeerId who = rep::kNoPeer;  // kNoPeer: it is locked to none
    u8 at = 0;                  // his slot and the pocket of it, as in Place
    u8 pocket = 0;
    explicit operator bool() const { return who != rep::kNoPeer; }
    friend bool operator==(const Tie&, const Tie&) = default;
};

struct Place {
    enum class Kind : u8 {
        Nowhere,    // nobody has said yet. Never written
        Free,       // lies, flies, rolls
        Hand,       // a player holds it, or is busy with it
        Slot,       // in a holster or on the shoulder of a player
        EnemyHand,
        EnemyBody,
        Part,       // joined to another item, which says where both are
        Kept,       // a guest has it in his bag, and it must not be lost with him: nobody sees it, nobody can have it
    };
    Kind kind = Kind::Nowhere;
    /// Hand, Slot, Kept: the player who has it. Somebody else owns it: the new owner has not yet said where it is.
    PeerId who = rep::kNoPeer;
    /// Hand: bit 0 left, bit 1 right. None: he works on it, or it has just left his hand; it cannot be taken without asking.
    u8 hands = 0;
    /// Part: the item that leads the group. EnemyHand, EnemyBody: the enemy.
    EntityId of = rep::kNoEntity;
    /// Slot: which (local::Worn or kShoulder). EnemyHand: which hand. EnemyBody: which link.
    u8 at = 0;
    /// Slot: which pocket of the belt or the vest, counted as the game finds them on what he wears.
    u8 pocket = 0;
    /// Slot: the game makes a copy for whoever takes it, the item stays.
    bool copies = false;
    /// Slot, EnemyBody: relative to where that hangs.
    Pose pose;
    float scale = 1;
    /// Not for a Part, whose whole has one, and not for what is Kept. With Free: it sits in a socket. Anywhere else what is locked never lies about.
    Tie tied;
    /// Free, Hand: goods of this store, which nobody has paid for yet. 0: none.
    u8 unpaid = 0;
    /// Hand: a bag that he has opened, or is just opening: everybody sees what is in it, and can reach into it. And that he has fixed in the air besides.
    bool open = false, fixed = false;

    static Place free() { return {Kind::Free}; }
    static Place hand(PeerId who, u8 hands) { return {Kind::Hand, who, hands}; }
    static Place part(EntityId root) { return {Kind::Part, rep::kNoPeer, 0, root}; }
    static Place kept(PeerId who) { return {Kind::Kept, who}; }

    bool at_enemy() const { return kind == Kind::EnemyHand || kind == Kind::EnemyBody; }
    bool can_be_tied() const { return kind != Kind::Nowhere && kind != Kind::Part && kind != Kind::Kept; }
    bool can_be_unpaid() const { return kind == Kind::Free || kind == Kind::Hand; }
    /// It hangs in the very holster to which its wearer has locked it.
    bool locked() const { return kind == Kind::Slot && tied == Tie{who, at, pocket}; }
    /// The same place as far as anybody can see.
    bool same_as(const Place&) const;
};
void write(std::vector<u8>& out, const Place&);
bool read(Bytes, Place&);

// ---- kContent: everything that is needed to make the real thing, on the item that leads a group

struct Content {
    /// Equal for equal things in the same state, whoever saved them. Never 0.
    u64 identity = 0;
    /// The items of the group in the order in which building it brings them out.
    std::vector<EntityId> members;
    /// How to build it: payload.hpp.
    Bytes payload;

    // Instead of an id. The leading item cannot know its own when it is created.
    static constexpr EntityId kSelf = 1;
    static constexpr EntityId kUnknown = 2;  // comes along, but has no entity
};
inline constexpr size_t kMostMembers = 64;
void write(std::vector<u8>& out, const Content&);
/// `self`: whose content it is. The payload points into the bytes.
bool read(Bytes, EntityId self, Content&);

// ---- kPose: where it moves

struct Motion {
    enum class Space : u8 {
        None,   // its place says it all; what was streamed before counts no more
        World,
        Thing,  // relative to an entity: the item it is joined to, the link of a body it sticks in
        Person, // it sticks in one of the people one can talk to, whom not everybody has: as Thing, and `at` for those who do not see him
    };
    Space space = Space::None;
    /// Raised when it jumps: nobody shows it on its way.
    u8 cut = 0;
    EntityId of = rep::kNoEntity;  // Person: none, if he stands at the owner's alone. Then there is only `at`
    u8 part = 0;
    Pose pose;
    Pose at;  // Person: in the world
};
inline constexpr int kCuts = 64;  // the number of a cut wraps around here
/// Within a quarter of a millimetre and 0.01 degrees. Not finite: false, nothing is written.
bool write(std::vector<u8>& out, const Motion&);
bool read(Bytes, Motion&);

// ---- kCut: in whom a blade of it sticks, on the item that leads a group. Whoever grips it on another machine has it in there, too. It can be another item: the two change hands together

struct Stuck {
    EntityId body = rep::kNoEntity;  // an enemy, a player or an item. None: in nobody
    u8 link = 0;
    EntityId with = rep::kNoEntity;  // the item of the group whose blade it is, and which of its blades
    u8 blade = 0;
    bool slash = false;              // with the edge; else with the point
    explicit operator bool() const { return body != rep::kNoEntity; }
    friend bool operator==(const Stuck&, const Stuck&) = default;
};
/// In nobody: nothing is written.
void write(std::vector<u8>& out, const Stuck&);
bool read(Bytes, Stuck&);

// ---- arguments

/// Why somebody claims something. The host lets a hand have more than a push.
enum class Why : u8 {
    Grab,     // a hand has it, or wants it out of a slot
    Touch,    // something of his moves it
    UseUp,    // a machine or another item will take it in
};
struct ClaimArgs {
    Why why = Why::Grab;
};
void write(std::vector<u8>& out, const ClaimArgs&);
bool read(Bytes, ClaimArgs&);

/// The place in a bag into which somebody has put something.
struct Into {
    EntityId bag = rep::kNoEntity;
    u8 pocket = 0;               // which one, in the order in which the bag is written down
    u8 x = 0, y = 0, across = 1, up = 1;  // its cells
    Quat turned;                 // in the space of the pocket
    /// Somebody who has had the bag has looked already: it was open when that was put in there. The bag has gone on to somebody else, and this goes after it.
    bool sure = false;
};

/// Of a gift: the hand that is waiting for it. Of kAsk: the same, on the way there.
struct HandArgs {
    u8 hand = 0;
    static constexpr u8 kNone = 2;  // of a gift that nobody has asked for. Never of kAsk
    static constexpr u8 kInto = 3;  // of a gift: for no hand, but for this place in a bag that the other one holds open. Never of kAsk
    Into into;
    /// Of a gift: it is the answer to the kOutOfBag of this number. 0: to none.
    u8 number = 0;
};
/// These numbers begin again behind the last one.
inline constexpr u8 kMostWishes = 63;
void write(std::vector<u8>& out, const HandArgs&);
bool read(Bytes, HandArgs&);

/// Something in a pocket of a bag, for whoever has the same bag before him.
struct Lay {
    u8 pocket = 0;     // which one, in the order in which the bag is written down
    u8 x = 0, y = 0;   // its first cell
    u16 def = 0xFFFF;  // of the first of its things
    u8 many = 1;       // so many things have come out …
    bool one = false;  // … and it was one off a stack, the rest of which is in there still
    friend bool operator==(const Lay&, const Lay&) = default;
};
/// Of kOutOfBag, to the owner of the bag.
struct OutArgs {
    u8 number = 1;
    u8 hand = 0;
    Lay what;
};
void write(std::vector<u8>& out, const OutArgs&);
bool read(Bytes, OutArgs&);
/// Of kOutOfBag, from him: no.
struct NoArgs {
    u8 number = 1;
};
void write(std::vector<u8>& out, const NoArgs&);
bool read(Bytes, NoArgs&);

/// Of kClearItems: which button.
enum class Clear : u8 { EmptyMagazines, AllMagazines, Weapons, Everything };
struct ClearArgs {
    Clear what = Clear::Everything;
};
void write(std::vector<u8>& out, const ClearArgs&);
bool read(Bytes, ClearArgs&);

}  // namespace coop::items
