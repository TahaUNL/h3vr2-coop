// Doors, locks, lasers, fuses, breakables, levers, crates: things that every machine has because every
// machine builds the same level. They are the same for all players. Who decides what: docs/WORLD.md.
// This is all that the other features see of it.
#pragma once

#include <memory>

#include "base/types.hpp"
#include "rep/types.hpp"

namespace game {
struct Component;
struct GameObject;
}  // namespace game

namespace coop::mod {
class Module;
}

namespace coop::world {

/// For the mod: this feature.
std::unique_ptr<mod::Module> make_module();

// ---- the level

/// The things of the scene that stands here are found and have names. Both roles wait for this before they
/// call Replicator::world_ready(): what changes from then on is noticed, and who joins later gets it.
/// In the facility it takes a few frames after the generator is done, elsewhere after scene_ready().
bool ready();

/// My level compared with the host's.
enum class Level : u8 {
    Unknown,    // not ready(), or the host's list has not arrived
    Same,
    Repaired,   // things were missing or in another place: logged, and set right as far as possible
    Different,  // a generated level with other rooms or halls than the host's. Nobody can play together in it
};
Level level();
/// Host: what this client has found out about his level.
Level level_of(rep::PeerId);

/// Everything here looks as the host says, so the player can be let out of his tube. On the host and
/// without a session the same as ready(). Never true in a level that is Different.
bool level_ready();

// ---- things

/// Names a thing on every machine as long as the scene stands, also when it has been destroyed. 0: none.
using Key = u64;

/// The game's class of a thing. What is said about it in the registry: table.hpp.
enum class Class : u8 {
    None,
    Door,         // DoorSlidingPhysical, DoorSliding, DoorAnimated
    CardSlot,     // SecCardSlot
    LaserFrame,   // DoorFrameLaserGridEmitter
    FuseBox,      // SecurityNode
    Breakable,    // BreakableProp
    NaniteCube,
    Bar,          // KnockOutBar
    SoundSensor,  // SecuritySoundSensor
    CoilPort,     // Port_SynthCoil
    PlugSocket,   // DetachablePlugSocket
    ChipSocket,   // CHIPSocket
    PopTarget,
    Merchant,     // TrappedNPC: whether he is free. He himself is each machine's own
    Lever,        // InteractionAphysical with a LeverAphysical; not those of tubes and ammunition terminals
    Airlock,      // ItemDestroyerGate
    Turret,       // TurretFloorCeiling: has a name here, everything else is up to enemies
    AmmoTerminal, // TippyTerminal: its metal is a common stock (stock.hpp)
    VendingMachine,  // Vendo: which app is open, lid and tray (vending.hpp). What is asked about a part of it is about that part
    Crate,        // loot containers. Made by the host only; their entities have their own kind
};

struct Prop {
    Key key = 0;
    Class cls = Class::None;
    ::game::Component* component = nullptr;  // of the class above, here. Null: destroyed, or not there yet
    rep::EntityId entity = rep::kNoEntity;   // none as long as nothing has changed since the level was built

    explicit operator bool() const { return key != 0; }
};

/// The thing that this object is or belongs to (a collider, the button or a panel of a door).
Prop prop_of(::game::GameObject*);
inline Key key_of(::game::GameObject* part) { return prop_of(part).key; }
Prop find(Key);
Prop find(rep::EntityId);

/// Host: an entity for this thing although nothing about it has changed, for another feature's stream
/// (what a turret aims at). Ask again instead of keeping it: it can be another one after this feature was
/// switched off and on. kNoEntity on clients and for unknown keys.
rep::EntityId entity_for(Key);

/// Does to it what my player could have done by hand: here at once, and the host decides. For causes that
/// cannot be seen on the thing itself; what the game changes on this machine is noticed without a call.
/// `which`: number of the value in table.hpp. False: no such thing here.
bool propose(Key, u64 value, int which = 0);

/// My player has gone through the gate in front of the exits, which has taken his things, and has not been
/// anywhere else since. For the end of a level: who is fetched and has not, loses them then.
bool past_airlock();

/// Things of the level that the game makes with its item functions: doors, hall props, vending machines,
/// loot crates. They are not items: nobody else registers, moves or removes them.
bool is_furniture(::game::GameObject* root);

// What the other features can rely on:
// - My player's bullets, blades and hands may act on things of the level with the game's own code, on every
//   machine: whatever comes of it (broken, pressed, fallen) is passed on from here. Bullets of enemies and
//   fragments act on them at the host only, bullets of other players nowhere.
// - A lever does what it does on the machine of the hand that pulls it. The others see it move.
// - Fuses, coils and chips are items with a key (items::keyed), registered from here before ready() is true.
//   When a fuse is pulled, or a coil or chip comes out of its socket, the game makes its body dynamic on every
//   machine: whoever keeps it on rails looks at that again in the same frame.
// - Tubes, cash machines and stores are each player's own: nothing about them is known here. Of a vending machine
//   the open app, lid and tray are common (vending.hpp), and so is what is uploaded from its CHIPs in the hub
//   (uploads.hpp). What those of a level take and give, and the metal in its ammunition terminals, is one stock
//   for all (stock.hpp).

}  // namespace coop::world
