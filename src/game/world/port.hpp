// What the core of this feature needs of the game. The glue implements it with the game's classes, the tests
// with a made-up level.
//
// Things are named by their number in the survey of this machine, crates and parts of items by numbers the
// core gives them. An object can have been destroyed since the core last looked: then a call does nothing.
// Nothing here may throw: what goes wrong in the game is booked by the glue and comes back as Failed. While
// the core calls something that shows what others have done, `game::Applying` is active.
#pragma once

#include <span>
#include <string_view>
#include <vector>

#include "base/math.hpp"
#include "game/world/survey.hpp"
#include "rep/types.hpp"

namespace coop::world {

enum class Applied : u8 {
    Done,
    Later,   // something is not there yet, for example the item that goes in
    Never,   // the game does not do this, or it cannot be undone
    Failed,  // an error; worth another try after a while
    Asleep,  // a screen that is off because my player does not stand before it. Not touched; see Props::wake()
};

struct How {
    bool instantly = false;               // as if it had been so for long: no sound, no movement
    rep::PeerId by = rep::kNoPeer;        // host: on the wish of this player; enemies may have seen him do it
};

class ThingPort {
public:
    /// The level that was surveyed is still there. Asked before anything is read: when a scene goes, all
    /// its things look destroyed.
    virtual bool standing() = 0;
    virtual Vec3 head() = 0;

    /// What it says now, or false: it has been destroyed. Values that are not shared may stay as they are.
    /// Reading must cost next to nothing.
    virtual bool read(int thing, Values& out) = 0;
    /// Does it with the game's own function, with sound and effect.
    virtual Applied apply(int thing, int which, u64 value, const How&) = 0;
    /// Client: it does not change by itself any more (doors do not close, cubes do not take their neighbours
    /// along). False: everything as it was before the first call.
    virtual void hold_still(int thing, bool still) = 0;

protected:
    ~ThingPort() = default;
};

/// Levers and lids. Where they are is a number from 0 to 1.
class HandPort {
public:
    /// In a hand of my player.
    virtual bool held(int thing) = 0;
    virtual float where(int thing) = 0;
    /// Somebody else has moved it there. Every frame while it moves; the game leaves it alone meanwhile and
    /// nothing comes of it (a lever that is moved like this does nothing).
    virtual void drive(int thing, float where) = 0;
    /// It belongs to the game again, from where it is.
    virtual void release(int thing) = 0;
    /// My hand opens: somebody else has it.
    virtual void open_hand(int thing) = 0;
    /// Crates: bit n: latch n is open.
    virtual u8 latches(int crate) = 0;
    virtual void open_latches(int crate, u8 latches, bool instantly) = 0;

protected:
    ~HandPort() = default;
};

/// A loot container. It stands where it was put for as long as the level stands.
struct CrateInfo {
    u16 item = 0xFFFF;  // content::Index
    Pose at;
};

class CratePort {
public:
    /// Host: the crate with this number of the survey.
    virtual CrateInfo crate(int thing) = 0;
    /// Client: makes one like it, empty. It may take a while: built() says when it stands.
    virtual void build(int crate, const CrateInfo&) = 0;
    virtual bool built(int crate) = 0;
    virtual void remove(int crate) = 0;
    /// Host: its lid was opened: what is in it appears, once.
    virtual void put_out_loot(int crate) = 0;

protected:
    ~CratePort() = default;
};

class AlarmPort {
public:
    struct Alarm {
        bool there = false;   // this scene has an alarm system
        bool active = false;
        u32 started = 0;      // changes with every alert that the game accepted, and only then
        bool has_position = false;
        Vec3 position;
        float left = 0;       // seconds of game time
    };
    virtual Alarm alarm() = 0;
    /// Host: somebody else has tripped it. The game decides whether that counts, as always.
    virtual void alert(bool has_position, Vec3 position) = 0;
    /// Client: an alert as the game makes it, but without its rule about the last one and without reinforcements.
    virtual void show_alarm(bool has_position, Vec3 position) = 0;
    virtual void set_alarm_left(float seconds) = 0;
    virtual void end_alarm() = 0;
    /// This level has had an alarm: my player gets no points for none, whoever has tripped it, as alone. It counts nowhere else. False: not now, ask again.
    virtual bool note_alarm() = 0;

protected:
    ~AlarmPort() = default;
};

/// The gate in front of the exit: whoever is in it loses his things, then the way to the exit opens.
class AirlockPort {
public:
    struct Doors {
        int front = -1, back = -1;  // numbers of its two doors in the survey
    };
    virtual Doors doors(int airlock) = 0;
    /// My player's head is in it.
    virtual bool inside(int airlock) = 0;
    /// It takes things away from my player at this moment.
    virtual bool cleaning(int airlock) = 0;
    /// Does to my player what happens when he walks in: takes his things, then opens the back door.
    virtual void clean(int airlock) = 0;
    /// Only the picture and the sound of it, for as long as it takes: somebody else is in it. The doors stay as
    /// they are when it ends, and nobody loses anything.
    virtual void show_cleaning(int airlock) = 0;
    /// The game does not close the front door behind my player for so long.
    virtual void wait(int airlock, float seconds) = 0;

protected:
    ~AirlockPort() = default;
};

/// Meat, metal and mustard.
struct Units {
    i32 meat = 0, metal = 0, mustard = 0;
    friend bool operator==(const Units&, const Units&) = default;
};

/// What the machines of a level work with.
class StockPort {
public:
    /// Instead of the number of a machine: all vending machines together. They have one stock.
    static constexpr int kVending = -1;

    struct Stock {
        Units units;
        Units most;     // it holds no more
        u32 begun = 0;  // another number: the game has begun it anew, and nobody has used anything up
    };
    /// False: there is no such machine here. Reading must cost next to nothing.
    virtual bool stock(int machine, Stock& out) = 0;
    /// Together with the screens that show it. stock() says so right after the call.
    virtual void set_stock(int machine, const Units&) = 0;

protected:
    ~StockPort() = default;
};

/// The vending machines. Their apps have numbers, in the order in which the screen has them; 0 is the home page.
class VendingPort {
public:
    struct Apps {
        int recycler = -1, shop = -1;  // the one that opens the lid, and the one that puts out the tray. -1: this machine has none
    };
    /// Also when nobody has ever stood before it.
    virtual Apps apps(int machine) = 0;

    struct Machine {
        bool on = false;  // its screen: my player stands before it
        bool lid_open = false, tray_out = false;
        /// Something is in there, lies there or is held there. The bodies of players do not count.
        bool in_the_chute = false, on_the_tray = false;
        bool cubes = false;  // come out of it, by my player's doing
    };
    /// False: it is gone. Reading must cost next to nothing.
    virtual bool machine(int machine, Machine& out) = 0;
    /// Seconds. In slow motion things take longer to fall.
    virtual double game_time() = 0;

protected:
    ~VendingPort() = default;
};

/// What was uploaded from the CHIPs, in the save of my player. Items are numbers of the content table.
class UploadPort {
public:
    /// Which of these it does not have. False: it cannot be asked now.
    virtual bool not_uploaded(std::span<const u16> items, std::vector<u16>& out) = 0;
    /// My player stands before the button that uploads, and it works: what it would upload. False: he does not.
    virtual bool offered(std::vector<u16>& out) = 0;
    /// As if he had pressed it. False: it has failed.
    virtual bool press_upload() = 0;
    /// The game writes these down, and the pages that show it are made anew. False: it has failed.
    virtual bool write_down(std::span<const u16> items) = 0;
    /// So many of them are new for him. `by`: who has uploaded them; kNoPeer: several, or somebody who has gone.
    virtual void tell_upload(int how_many, rep::PeerId by) = 0;

protected:
    ~UploadPort() = default;
};

class Port : public ThingPort, public HandPort, public CratePort, public AlarmPort, public AirlockPort, public StockPort, public VendingPort, public UploadPort {
public:
    /// Another player has scanned this (reference id of a ScannableDef): it counts for my player too.
    virtual void scanned(std::string_view ref_id) = 0;

protected:
    ~Port() = default;
};

}  // namespace coop::world
