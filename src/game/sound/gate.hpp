// The one gate: every sound that the game is about to make on this machine goes through here (docs/SOUND.md, section 1).
// Whether the others are told follows from what kind of sound it is and from what it comes from.
#pragma once

#include "game/sound/table.hpp"
#include "rep/types.hpp"

namespace coop::sound {

/// What a sound comes from, as far as it matters who tells it. Facts only, found by walking up from the object in the
/// parameters of the sound to the first thing that somebody knows.
struct Source {
    enum class Is : u8 {
        Nowhere,  // the game has given a place and no object
        Unknown,  // an object that nobody knows: explosions, splinters, effects
        Own,      // people whom only this machine has, and goods and scanners of theirs: nobody else sees them, and nobody else hears what becomes of them
        Me,       // the rig of my player: his hands, his head, his menus
        Item,
        Enemy,    // or a drone: the real one, or its picture
        Player,   // the body of another player
        Machine,  // what is worked by one player and makes its sounds for him: a cash machine, a screen, a button
        Level,    // any other thing of the level
    };
    static constexpr int kIs = int(Is::Level) + 1;

    Is is = Is::Unknown;
    /// Me: my own. An item that is not in the open (in a bag, on a shelf) has none. Unknown: of the thing whose doing it is.
    rep::EntityId entity = rep::kNoEntity;
    int part = 0;           // as for app::pose_of()
    /// Item, Enemy: this machine decides what happens to it. Level: it happens on this machine alone, for everybody (the
    /// host: an enemy comes out of a tube).
    bool mine = false;
    bool carried = false;   // Item: in a hand, a holster or a bag of my player, also when it is not mine yet
    bool settling = false;  // Item: the mod has just made it or moved it, its parts are finding their places
    // Enemy: one of the people one can talk to. Every machine has made him by itself, and there he greets, trades, talks and walks by himself.
    bool person = false;
    bool cry = false;       // his body has made him say it: pain, death. That is so on all of them
    u8 store = 0;           // Machine: the scanner of this one, which sells to everybody who has found its merchant
};

enum class Verdict : u8 {
    Play,     // the game plays it, and that is all
    Tell,     // the game plays it, and the others are told
    Ask,      // whose it is can only be seen from what is near
    Swallow,  // it is not played: who has done it tells it, or nobody has done anything
};

/// Who makes the game do what it does right now.
enum class Because : u8 {
    OfPlay,      // the player, or the game by itself
    OfRegistry,  // game::Applying: something that was decided elsewhere happens here too
    OfUs,        // sound::Quiet
};

/// `roles`: of its row in the table; 0 when it has none.
Verdict decide(u16 roles, const Source&, Because);

/// The same for a collision, for the thing whose script reports it (ObjectImpacts.QueueObjectImpactSound). Never Ask.
Verdict decide_clash(const Source&);

}  // namespace coop::sound
