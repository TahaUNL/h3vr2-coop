// The hand of a guest in the host's game, as numbers. What he holds stands here as a body of the host's physics, and in every step it is pulled
// to where his hand wants it, as the game pulls at a thing in the hand of its own player. The game then finds by itself what that does.
//
// He strikes at where he saw somebody, a moment ago, and that one has gone on since. So the wanted place is moved (never turned) by the way that
// the nearest place on him has made meanwhile: whatever the guest sees his weapon do to the picture, the copy does to the man. Once it has met
// him, what he does is also the work of the weapon, and a hand that went along with that would push nobody. From then on it goes by the way
// that he has made on his own legs.
//
// Knows no class of the game. Everything is in world space unless it says otherwise.
#pragma once

#include <array>
#include <optional>
#include <span>

#include "game/led/record.hpp"
#include "game/led/wish.hpp"
#include "rep/types.hpp"

namespace coop::led {

/// A solid part of the thing, in its space.
struct Box {
    Pose at;
    Vec3 half;
};

struct Moves {
    Vec3 velocity, spin;  // m/s, rad/s
};

/// Somebody who is within kNear of the thing, in this step.
struct Near {
    rep::EntityId who = rep::kNoEntity;
    const Record* record = nullptr;      // never empty; its newest is now
    std::array<Moves, kLinks> links{};
    /// The copy touches something of his: a link, what he wears, what he holds. A helmet is a body of its own, and he goes with it all the same.
    bool touched = false;
    /// A blade of it is in him.
    bool in = false;
};
inline constexpr float kNear = 1.5f;     // metres from the thing
inline constexpr size_t kMostNear = 8;   // of those who are further away nobody asks

/// The place on him that is nearest to the thing.
struct Place {
    int link = -1;   // none: nothing is left of him
    Vec3 at;         // in the space of the link, on its skin or inside
    float gap = 0;   // metres; less than 0 when they are in each other
};
Place nearest(const Stand&, const Pose& thing, std::span<const Box>);

/// How the game pulls at what a hand holds (Throwable.OnFixedUpdate), and at the bare hand itself (HandCollider.ExecuteFixedUpdate).
struct Hold {
    float responsiveness = 1;
    float force = 10000, torque = 10000;  // so much more or less speed in a second, at most
    bool gently = true;                   // less than half a degree is turned more gently; not by a bare hand
};
/// How the thing is to move from now on, to be where it is wanted when this step is over. `grip`: the point of it, in its space, that is brought to its place, and round which it turns
/// meanwhile. While somebody keeps it from being turned as it is wanted its origin is somewhere else by much.
Moves pull(const Pose& is, const Moves&, const Pose& wanted, const Hold&, float dt, Vec3 grip = {});

/// Of one thing, from the moment at which it is led until it is not.
class Law {
public:
    void begins() { *this = {}; }
    /// Asked between two steps, for that is where the game does it: he has been put somewhere else, and what he holds goes from here to there at once, with whatever hangs on it
    /// (Throwable.OnHoldingCharacterInstantMove). Said once; until it is asked it is wanted where it was.
    std::optional<Wish::Leap> leap(const Wish&);
    /// Once in every step of the physics, before it: where it is wanted. `boxes`: none, and he goes by the middle of the thing. Of those who are near the nearest first.
    Pose step(const Wish&, std::span<const Box> boxes, std::span<const Near>, float dt);
    /// Whether it has touched him since it began.
    bool has_met(rep::EntityId) const;
    /// So far lies the way that it would go for his sake alone from the one that it goes, metres. Who is not near it: very far.
    float another_way(rep::EntityId) const;
    /// So far from where the hand of the guest wants it.
    Vec3 aside() const { return aside_; }

private:
    struct Him {
        rep::EntityId who = rep::kNoEntity;
        Vec3 way;           // that the wanted place is moved by because of him
        float gap = 0, closing = 0;
        bool met = false, asked = false;
        u32 near = 0;       // the last step in which he was near
    };
    Him* find(rep::EntityId);
    Him& known(rep::EntityId);
    float weight(Him&, const Near&, float gap, bool in_somebody, float dt) const;

    std::array<Him, kMostNear> them_{};
    u32 steps_ = 0;
    Vec3 aside_;
    Pose wanted_;
    u8 leaps_ = 0;
    bool begun_ = false;
};

}  // namespace coop::led
