// Making claims out of what the game says about my shots and blows, and counting each claim of the others once.
#pragma once

#include <array>
#include <vector>

#include "game/combat/messages.hpp"

namespace coop::combat {

/// Adds a contact of one of my bullets with a part of him. `contact.at` and `normal` in the space of the part.
void add_bullet(PlayerHit&, Part, const Contact&, Item ammo, Item gun, float speed);
void add_bullet(DroneHit&, const Contact&, Item ammo, Item gun, float speed);
/// What meets several links in one frame is one hit for the game when they stand for the same box: `more` goes into `sum`.
void join(PlayerHit::Bullets& sum, const PlayerHit::Bullets& more);

/// Strokes with less strength than this are touches. The game does not even play a sound for them.
inline constexpr float kTouch = 3;
/// A blow never counts for more than the heaviest weapon in the hands of an enemy, a blade that goes in for as much as
/// a machete there.
inline constexpr float kHardestBlow = 75, kBladeGoesIn = 60;

/// What a blow on another player amounts to, before his armour and the difficulty. The game has no rule for blows
/// between players; this is the one for enemies' blows. `own`: what the weapon does to a player in the hands of an
/// enemy (ItemSosigHoldableDef.playerMeleeDamage), 0: it has no such number. 0: no blow.
float blow_amount(bool blade, float strength, float own, Part);

/// A weapon touches a body many times while it is swung once. Only the first counts.
class Swings {
public:
    static constexpr double kOne = 0.4, kPause = 0.25;  // seconds
    /// True: this is a new swing of that weapon against that victim. Any numbers that name the two.
    bool begins(u64 weapon, u64 victim, double now);
    /// The same against a picture, which does not give way: as long as contacts come it is still the same swing, whatever part of him they
    /// meet. True: this one belongs to its first moment, in which one club can meet two parts of him.
    bool meets(u64 weapon, u64 victim, double now);
    /// It has met him already, and longer ago than its first moment: what comes now is the hand that goes on.
    bool goes_on(u64 weapon, u64 victim, double now) const;
    void clear() { last_.clear(); }

private:
    struct Last {
        u64 weapon, victim;
        double at, began;
    };
    std::vector<Last> last_;
};

/// Blades in the pictures of enemies. A knife often comes out and is in again a step later, in the real one as well, and there it stays: that is a stab like
/// any other. But a picture does not give way: it pushes a short point out, the claw of a crowbar, and the hand that goes on drives it in anew, up to
/// a dozen times in one swing, for a step or two each. So what goes in where it has come out only just now waits, and counts when it has stayed for a moment.
class Cuts {
public:
    static constexpr double kMoment = 0.05;  // seconds: no hand stabs so fast
    /// One stroke of a blade. What counts from now on is added to `out`: this one, and those that have waited. Of all others only what they have painted:
    /// that is on the picture already.
    /// `thing`: the item whose blade it is.
    void add(rep::EntityId enemy, std::span<const puppet::Hit> stroke, double now, std::vector<puppet::Hit>& out, rep::EntityId thing = rep::kNoEntity);
    /// f(enemy, thing, strokes) for each blade that has stayed in somebody meanwhile: when it does not move there it says nothing more.
    template <class F>
    void stayed(double now, F&& f) {
        std::erase_if(cuts_, [&](const Cut& c) {
            if (!c.in || now - c.at < kMoment) return false;
            f(c.enemy, c.thing, std::span<const puppet::Hit>(c.waits));
            return true;
        });
    }
    void clear() { cuts_.clear(); }

private:
    struct Cut {
        ::game::Component* blade;
        rep::EntityId enemy;
        int link;
        double at;        // when it came out, or went in again
        bool in = false;  // again, and nobody knows yet whether it stays
        std::vector<puppet::Hit> waits;
        rep::EntityId thing = rep::kNoEntity;
    };
    std::vector<Cut> cuts_;  // the moment is not over
};

/// Collects the calls of the game's hit code on one enemy until the next network tick.
class EnemyBatch {
public:
    void add(std::span<const puppet::Hit>);
    /// A bullet on what he has in this hand: 0 left, 1 right.
    void add_on_weapon(int hand, float joules) { on_weapon_[size_t(hand)] += joules; }
    /// Pushed at this place, seen from its origin. `what`: a link, or behind them what he has in his left or right hand.
    void add_push(int what, Vec3 push, Vec3 from_origin);
    bool empty() const { return calls_.empty() && marks_.marks().empty() && on_weapon_ == std::array<float, 2>{} && pushes_ == decltype(pushes_){}; }
    /// Fills `out` and forgets everything.
    void take(EnemyHit& out);

private:
    std::vector<puppet::Hit> calls_;
    puppet::MarkBatch marks_;
    std::array<float, 2> on_weapon_{};
    std::array<EnemyHit::Push, size_t(EnemyHit::kPushed)> pushes_{};
    u32 last_stroke_ = 0;  // of the game's own numbering
};

/// Recognises the messages of one sender by their numbers. They can come out of order and more than once.
class Seen {
public:
    /// False: it has been here before.
    bool first(u32 number);
    void clear() { any_ = false; }

private:
    static constexpr u32 kWindow = 2048;
    std::array<u64, kWindow / 64> bits_{};
    u32 newest_ = 0;
    bool any_ = false;
};

}  // namespace coop::combat
