// What the payload of a content says: how to build a group of things. Either there is nothing to say but its definition,
// or it is the text of the game's own save format, packed; and in both cases a table of what that format forgets
// (docs/ITEMS.md, section 4). The glue fills it from the game and builds from it. The registry and the core pass the
// bytes on without looking into them.
#pragma once

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "base/pack.hpp"
#include "base/types.hpp"

namespace coop::items {

/// State that the game does not save. It is written into a fresh object in the order of this list, before its first
/// Start(), except for the fuses: Start() of a grenade rolls new ones.
enum class What : u8 {
    // the action of a gun; index: which bolt catch, round on the bolt, handle, chamber
    BoltCatch,             // holds the bolt open
    RoundInExtractor,      // the round on an open bolt is thrown out when that is pulled back
    ChargingHandle,        // 0 to 1, as all positions that are no angle
    HandleLockedBack,
    SpentOnLifter,         // the round (its definition) whose case lies on the lifter; it cannot be loaded there
    BlockPosition,         // falling or rolling block
    BlockOpen,
    BlockEjectorReset,
    TrapdoorPosition,
    TrapdoorOpen,
    BarrelOpen,            // of one that slides forward: how far. Without an entry it is locked
    EjectorSpent,          // of a gun that breaks open: it has thrown out what was in it, and what is in it now stays
    NextBarrel,            // which one fires next
    RoundHeight,           // in a cylinder
    CraneUnlocked,
    CylinderEjector,

    // a magazine that is not locked in its well; index: the well. Without an entry it is
    MagazineDepth,
    MagazineComesOutAt,
    ClipDepth,

    // sights and other parts
    Laser,
    MagnificationWheel,
    PrismLever,
    SightRange,            // where a tangent sight is going
    BagOpen,
    BagHangs,              // its owner has fixed it in the air
    Stuck,                 // a dart in a wall

    // grenades; index: which pin
    PinPulled,
    CapTurns,
    CapOff,
    LeverAngle,
    LeverOff,
    RibbonOff,
    FuseBurns,
    GoesOffAt,             // host time, so that a burning one does not change all the time
    ArmedAt,               // the same for one that goes off when it hits something
    ThrownBy,              // the player whose explosion it will be, from the moment on that nothing holds it back but a hand

    // guns made for enemies, toys
    RoundsLeft,

    // everything
    NeverStored,           // the game leaves it lying when it puts what lies about into the stash

    // a box in a store that nobody has paid for. Always there, whatever they say
    ForSale,               // index: (number of the store - 1) << 4 | which of its inventories, 15: none of them; the price without anybody's discount
    Home,                  // index: 0 to 2 position, 3 to 6 rotation, world: there it flies when it leaves the store

    Last = Home,
};
const char* name_of(What);

struct Extra {
    u8 part = 0;   // which object of the group, in the order of the content
    What what{};
    u8 index = 0;  // where a part has several of these
    float value = 0;
    friend bool operator==(const Extra&, const Extra&) = default;
};

struct Payload {
    /// Built from its definition: one object, and nothing about it that the game would save. For most of the junk, for
    /// rounds, for tools, for what the game cannot save at all.
    bool plain = false;
    i32 seed = 0;         // plain: the game's random number of this object, by which a machine pays for it
    bool spent = false;   // plain: a round that was fired
    std::string text;     // else: the save text (JSON, UTF-8)
    std::vector<Extra> extras;
    friend bool operator==(const Payload&, const Payload&) = default;
};

/// Keeps its work memory.
class PayloadCoder {
public:
    PayloadCoder();
    /// Appends. False when there is a number in it that is none (such an object cannot be made anywhere), or when it is too
    /// large; nothing is written then.
    bool write(const Payload&, std::vector<u8>& out);
    /// False when the bytes are damaged. `out` keeps its memory.
    bool read(Bytes, Payload& out);

private:
    Packer packer_;
    std::vector<u8> raw_;
};

/// Nobody could tell the one from the other: numbers that are not whole may differ by their noise. An object is written
/// down again and again, and the others keep theirs only if that gives the same.
bool same_state(const Payload&, const Payload&);
/// The two halves of that.
bool same_text(std::string_view, std::string_view);
bool same_extras(std::span<const Extra>, std::span<const Extra>);

/// For Content::identity.
u64 identity_of(const Payload&);

}  // namespace coop::items
