// Which projectile is whose, and what this machine lets each of its hits do. All hits of all projectiles go through
// here before the game sees them (docs/COMBAT.md, section 2).
#pragma once

#include <vector>

#include "game/combat/combat.hpp"
#include "game/combat/messages.hpp"

namespace coop::combat {

struct Projectile {
    Tag tag = Tag::Own;
    Item ammo = kNoItem, gun = kNoItem;  // what fired it, for the one who is hit
    float speed = 0;                     // at the muzzle, m/s
    rep::PeerId by = rep::kNoPeer;       // the player behind it, when it is not my own. None: an enemy, a turret, nobody
    rep::PeerId doer = rep::kNoPeer;     // of a fragment: Core::enter()
};

/// All projectiles that fly here. The game names them by a number (index and version of its entity) that is never
/// used twice.
class Projectiles {
public:
    /// The game lets none live longer than about two minutes.
    static constexpr double kLongestLife = 130;

    Projectiles();
    void add(u64 id, const Projectile&, double now);
    /// Unknown ones are my player's: whatever the game fires without a scope is his.
    const Projectile& find(u64 id) const;
    bool knows(u64 id) const { return id != 0 && slots_[place(id)].id == id; }
    /// Once per frame. Forgets the oldest, a few at a time.
    void tidy(double now);
    void clear();
    size_t size() const { return used_; }

private:
    struct Slot {
        u64 id = 0;  // 0: free. The game has no entity with version 0
        double since = 0;
        Projectile what;
    };
    size_t place(u64 id) const;
    void remove(size_t at);
    void grow();

    std::vector<Slot> slots_;  // a power of two, at most half full; a taken place moves on to the next free one
    size_t used_ = 0, next_ = 0;
};

/// What was hit, as far as it matters who decides about it.
enum class Thing : u8 {
    Scenery,  // walls, ground, and what every machine has for itself: corpses of players, menus
    Level,    // doors, breakables, targets: what my shot does to it here, the world feature passes on
    Loose,    // an item or something else that a hit can only push
    Player,   // a link of his body, a hand, or a box that the game has for my own
    Friend,   // the same, when another player has hit him and friendly fire is off
    Enemy,    // or his picture
    Drone,    // or its picture
};
inline constexpr int kThings = 7;

/// What to do with a hit, as bits.
enum Action : u8 {
    kNothing = 0,
    kKeep = 1,  // the game's own code gets it, and everything follows from that
    kShow = 2,  // the game does not get it; it is seen and heard
    kTell = 4,  // the machine that decides gets its numbers from here
    kTake = 8,  // before anything else, the thing becomes mine, so that it can be pushed here
};

/// `here`: this machine decides what happens to the thing. Without a session that is so for everything.
u8 decide(Thing, bool here, Tag);

}  // namespace coop::combat
