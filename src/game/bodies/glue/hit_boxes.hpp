// What bullets, blows and beams meet of the players: copies of the boxes that the game gives my own player, with its materials (map 07,
// 4.1 and 4.6). Bullets and the blows of enemies meet the body that is drawn, on a layer of its own. The boxes themselves stand where
// the game would have them, on the layer where it has them, and are there for the beams of lasers only.
#pragma once

#include <array>
#include <span>

#include "game/bodies/glue/workshop.hpp"
#include "game/bodies/shapes.hpp"
#include "game/puppet/figure.hpp"
#include "il2/runtime.hpp"

namespace game {
struct CapsuleCollider;
struct Collider;
struct GameObject;
struct PlayerHitbox;
struct Rigidbody;
struct Transform;
}  // namespace game

namespace coop::bodies::glue {

/// A copy of one of my boxes, without what makes it mine.
struct BoxCopy {
    Own object;
    il2::Handle<::game::Transform> transform;
    il2::Handle<::game::Rigidbody> body;
    il2::Handle<::game::Collider> collider;

    /// Sleeps in the workshop. Throws when my own player lacks this box.
    void make(Workshop&, ::game::PlayerHitbox* mine, const char* name);
    /// It wakes up once, and the bullets learn what it is made of. Then it is off until it is needed.
    void finish();
    /// Counts from here on for every query, also before the next physics step.
    void put(const Pose&, bool on);
};

/// The body of a player: four links and two hands.
class HitBoxes {
public:
    /// Throws when my own player has none to copy.
    HitBoxes(Workshop&, bool mine);
    HitBoxes(const HitBoxes&) = delete;
    HitBoxes& operator=(const HitBoxes&) = delete;

    /// Null: nothing can hit him.
    void place(const HitShapes*);
    bool stand() const { return on_; }
    /// kHitLinks … kHitRightHand; -1: it is none of these.
    int part_of(const ::game::Collider*) const;

private:
    template <class F>
    void each(F&& f) {
        for (BoxCopy& link : links_) f(link);
        for (BoxCopy& hand : hands_) f(hand);
    }
    std::array<BoxCopy, puppet::kLinks> links_;
    std::array<BoxCopy, local::kHands> hands_;
    bool on_ = false;
};

/// The boxes that he has on his own machine.
class BeamBoxes {
public:
    explicit BeamBoxes(Workshop&);
    BeamBoxes(const BeamBoxes&) = delete;
    BeamBoxes& operator=(const BeamBoxes&) = delete;

    void place(const GameBoxes*);
    bool is(const ::game::Collider*) const;

private:
    enum { kHead, kTorso, kLeftHand, kRightHand, kAll };
    std::array<BoxCopy, kAll> boxes_;
    il2::Handle<::game::CapsuleCollider> torso_;
    float height_ = -1;
    bool on_ = false;
};

}  // namespace coop::bodies::glue
