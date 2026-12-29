// A small table of sounds that no game has, with every mixture of roles that the real one has.
#pragma once

#include "game/sound/table.hpp"

namespace coop::sound {

/// Places in kMadeUp.
enum Made_ : int {
    kGrip,      // my hand takes something
    kBolt,      // a part of a gun
    kClack,     // two things meet
    kClonk,     // the same two, as the other one sounds
    kStab,
    kReload,    // an enemy, at the host
    kVoice,     // of an enemy; goes on
    kStepping,  // an enemy's foot
    kGunshot,
    kRicochet,
    kArmour,    // a bullet on metal, and my player's own armour
    kBoom,
    kCapsule,   // crushed in my hand, and an explosion of the same sound
    kLever,
    kSliding,   // doors, and the shelf of a vending machine; goes on
    kButton,
    kCoin,
    kSelect,    // a lock of a bag, a cash machine, my menus
    kTick,      // screens and menus
    kMenu,
    kSong,      // goes on
    kHorn,      // in my hand, and of a drone; goes on
    kTear,      // a box; goes on
    kTrigger,   // the parts of an automatic gun
    kHammer,
    kBack,
    kForward,
    kGrinding,  // an enemy goes into a machine, or a player; goes on
    kPain,      // only for the ears of the one who is hurt
    kDying,
    kHighFive,  // the same, but the others hear a slap
    kSlap,      // a small blow on a body
    kScanner,   // of a store
    kStrange,   // not in the table: must be last
    kMadeUpSounds = kStrange
};

inline constexpr Event made_up(int i) { return {{0x100u + u32(i), 0xCAFE, 7, u32(i) * 77777u}}; }

inline constexpr Row kMadeUp[] = {
    {made_up(kGrip), kHandling, false, "event:/grip"},
    {made_up(kBolt), kHandling, false, "event:/bolt"},
    {made_up(kClack), kClash, false, "event:/clack"},
    {made_up(kClonk), kClash, false, "event:/clonk"},
    {made_up(kStab), kBlow, false, "event:/stab"},
    {made_up(kReload), kMind, false, "event:/reload"},
    {made_up(kVoice), kMind | kPrivate, true, "event:/voice"},
    {made_up(kStepping), kFigure, false, "event:/step"},
    {made_up(kGunshot), kShot, false, "event:/shot"},
    {made_up(kRicochet), kImpact, false, "event:/ricochet"},
    {made_up(kArmour), kImpact | kHandling, false, "event:/armour"},
    {made_up(kBoom), kBlast, false, "event:/boom"},
    {made_up(kCapsule), kBlast | kHandling, false, "event:/capsule"},
    {made_up(kLever), kLevel, false, "event:/lever"},
    {made_up(kSliding), kLevel | kWorked, true, "event:/sliding"},
    {made_up(kButton), kWorked, false, "event:/button"},
    {made_up(kCoin), kWorked, false, "event:/coin"},
    {made_up(kSelect), kHandling | kWorked | kPrivate, false, "event:/select"},
    {made_up(kTick), kWorked | kPrivate, false, "event:/tick"},
    {made_up(kMenu), kPrivate, false, "event:/menu"},
    {made_up(kSong), kPrivate, true, "event:/song"},
    {made_up(kHorn), kHandling | kMind, true, "event:/horn"},
    {made_up(kTear), kHandling, true, "event:/tear"},
    {made_up(kTrigger), kHandling, false, "event:/trigger"},
    {made_up(kHammer), kHandling, false, "event:/hammer"},
    {made_up(kBack), kHandling, false, "event:/back"},
    {made_up(kForward), kHandling, false, "event:/forward"},
    {made_up(kGrinding), kMind | kLevel, true, "event:/grinding"},
    {made_up(kPain), kPrivate, false, "event:/Sfx/Player/pc_Damage", kNothing},
    {made_up(kDying), kPrivate, false, "event:/Sfx/Player/pc_Death", kNothing},
    {made_up(kHighFive), kHandling, false, "event:/Sfx/Player/Foley/pc_HighFive", kSlap, 0.3f},
    {made_up(kSlap), kBlow, false, "event:/Sfx/Imp/Sosig/imp_Meat_Dent_Small"},
    {made_up(kScanner), kWorked, false, "event:/scanner"},
};
static_assert(std::size(kMadeUp) == size_t(kMadeUpSounds));

inline const Table& made_up_table() {
    static const Table table{kMadeUp};
    return table;
}

}  // namespace coop::sound
