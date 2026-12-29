// The game's sausage figure as geometry: four links, from the feet up, each 0.4 m from the next. Everything
// that has to know where a body is and how it bends asks here. No game type, no state.
#pragma once

#include <array>
#include <span>

#include "base/math.hpp"
#include "base/types.hpp"

namespace coop::puppet {

enum Link : int { kLowerLegs, kUpperLegs, kTorso, kHead, kLinks };

/// How a hand has hold of a link. Not where it wants the whole link: that would depend on how the link is turned at the moment, and
/// elsewhere it is turned a little otherwise.
struct Hold {
    Vec3 at;    // the place on the link that belongs into the hand, link space
    Vec3 hand;  // where that is wanted, world
    Quat turn;  // how the link is to be turned, world

    /// The way that the link still has to go.
    Vec3 way(const Pose& link) const { return hand - link.point(at); }
};

/// Pose of each link's middle. Which space: the name of the variable says it; world unless it does not.
using Links = std::array<Pose, kLinks>;

// Measures of the prefab. A link is a capsule along its y axis.
inline constexpr float kHalfLink = 0.2f;       // from the middle of a link to the joint with the next one
inline constexpr float kLinkRadius = 0.15f;
inline constexpr float kLinkCore = 0.15f;      // from the middle to the centre of the round end
inline constexpr float kLowestLink = 0.3f;     // height of the lowest link's middle when the figure stands
inline constexpr float kNeck = kLowestLink + 5 * kHalfLink;  // height of the joint below the head
inline constexpr float kStandingEyes = 1.6f;   // eyes above the ground when the figure stands upright
inline constexpr float kShortest = 1.3f, kTallest = 1.9f;  // the same of a player: what the joints can give and take
/// The eyes, seen from the middle of the head link.
inline constexpr Vec3 kEyes{0, 0.1f, 0.1f};
/// The eyes of a person, seen from the place about which his head turns when he nods. A neck has two such places; down to his feet this one is
/// within 3 mm of what both of them do.
inline constexpr Vec3 kEyesFromNeck{0, 0.14f, 0.09f};
/// So much lower his eyes are than while he looks ahead when he holds his head like this and his neck stays where it is: 18 cm when he looks at
/// his feet.
inline float nodded(Quat head) { return kEyesFromNeck.y - (head * kEyesFromNeck).y; }
/// Kilograms, by link, while the game runs (the prefab says something else).
inline constexpr std::array<float, kLinks> kLinkMass = {10, 10, 30, 10};

/// The figure of the prefab: upright, feet at the origin, looking along +z.
Links standing_links();

/// How tall a player is, to his eyes while he looks ahead: as he has calibrated himself in the game ("calibratedHeight" of its settings), in
/// whole centimetres. Who plays sitting is lifted by the game until his eyes are as high as those of the figure. What cannot be a height counts
/// as that too. `nodded`: so much lower his eyes were when the game took it (Measured).
float how_tall(bool sits, float calibrated, float nodded = 0);

/// Metres by which each joint is open, or closed when it is less than 0, by the link below it.
using Joints = std::array<float, kHead>;
/// Of somebody who is that tall, while he stands upright. Head and chest are for everybody where the game has them, with collar, belt and
/// vest: it is the legs that are longer or shorter. Only the tallest need the neck too.
Joints open_joints(float tall);
/// The same when he has fallen. Links that are no neighbours must not touch while he lies straight: the physics would throw them apart.
Joints joints_of_a_corpse(float tall);

/// How a player's body is made to look like him. The head link is exactly where his head is, as in the game's
/// mirror, so that his gun and his eye fit together. The rest hangs from it: the torso takes a quarter of the
/// head's turn, and when the eyes are lower than he is tall the links fold forward like in the kneeling figure of the
/// mirror. The lower end stays on the ground: what the fold does not give, the joints do, they are elastic. When his
/// neck is higher than it is while he stands (a lifted headset, a jump) he does not get longer: his feet leave the
/// ground. Not when his eyes are: they go down when he looks at himself, and that is when he would see it.
struct Stance {
    Pose eyes;         // world
    float feet = 0;    // height of the ground under him, world
    float yaw = 0;     // of the torso, radians, 0 looks along +z
    float tall = kStandingEyes;  // how_tall()
    friend bool operator==(const Stance&, const Stance&) = default;
};
Links body_links(const Stance&);

/// How tall he is shown while that changes: he has calibrated himself anew. His legs get there within moments, not from one frame to the next.
class Growing {
public:
    /// Once per frame. `at_once`: nobody has seen him before, or he was somewhere else.
    float follow(float tall, float dt, bool at_once);
    /// As he is shown: so tall is also his corpse, and what a tube lets out.
    float now() const { return now_; }

private:
    float now_ = 0;  // 0: nobody yet
};

/// The same body as he sees it himself when he looks down. It hangs from a head that goes forward then, so its waist is up to 45 cm behind
/// his eyes; his own is nearer, and the game hangs his belt straight below them. Head and neck stay where they are, his eyes are in there. The
/// torso turns about the neck until the waist is where his own is, and the legs come along and further, or his belly would hide them. So low
/// that the figure cannot fold it hangs on his neck all the same and goes into the ground, or its chest would lie around his eyes. While he
/// stands and looks ahead nothing is changed. `links`: body_links() of this stance, swinging or not.
Links under_his_eyes(const Links& links, const Stance&);
/// Metres from the vertical line through them, at most. It is a little more when his chest reaches up to his face, because he looks straight
/// down or crouches: it would be too near.
inline constexpr float kWaistBehindEyes = 0.2f;

/// Degrees that a link (kLowerLegs to kTorso) is bent forward when the middle of an upright head is `height`
/// metres above the ground: the curves of the game's mirror figure.
float fold(int link, float height);

/// Where the middle of a link and the joint above and below it are.
inline Vec3 upper_joint(const Pose& link) { return link.point({0, kHalfLink, 0}); }
inline Vec3 lower_joint(const Pose& link) { return link.point({0, -kHalfLink, 0}); }

/// The same figure with every joint as it is in his corpse: the torso stays, the others move to it and keep their turn, and nothing of it
/// goes deeper into the ground. For a figure that is about to fall: the joints of the physics are not elastic, and would pull a stretched
/// one together with a jerk.
Links joined(const Links&, float tall);

/// He comes out of a tube, as the game lets an enemy out of it: feet first and at an even speed. What has not come yet waits just above the
/// opening, one link in the place of the other, so nothing of him is to be seen above the tube. What is out hangs limp from the rest: the
/// legs kick to a side when they are let go, and are straight again before his head comes. With his head he comes to himself.
/// `hangs`: how he really hangs below the opening, when all of him is out. `exit`: the opening; its z axis is where he looks. `out`: the share
/// of him that has come. 0: nothing of him is below the opening, 1: `hangs`. `tall`: how_tall(). `seed`: for the side to which he kicks.
Links let_out(const Links& hangs, const Pose& exit, float out, float tall, u64 seed);
/// The same for one of his hands: it comes beside the body with its arm hanging down, and with his head it goes to where he has it. `hangs`: where it
/// would be when all of him is out and limp.
Pose let_out(const Pose& wrist, const Pose& hangs, const Pose& exit, float out, float tall);
/// The middle of a link when it begins to come, and when it has come: that far above and below the opening.
inline constexpr float kInTheOpening = 0.3f;
/// The eyes of somebody who hangs below it, limp and straight. His own can be anywhere: the game hangs a player there by his feet. Whoever crouches has
/// his eyes a metre lower, whoever plays sitting can have them above the opening, and whoever moves by teleport stands on the floor already.
inline constexpr float kEyesBelow = 0.2f;

/// Distance from a point to the skin of a link; negative inside.
float distance_to_link(const Pose& link, Vec3 point);
/// The link whose skin is nearest, and how far that is.
struct Nearest {
    int link = kTorso;
    float distance = 0;
};
Nearest nearest_link(const Links&, Vec3 point);
/// The nearest point on the skin of the figure.
Vec3 nearest_skin(const Links&, Vec3 point);

/// The lower two links of a player trail behind him and swing like those of the game's own figures: where he is seen, and where he can
/// be hit. What stops others does not follow this.
class Swing {
public:
    /// Changes the two lower links of `links` (world), which are to be shown `dt` seconds after the last ones.
    /// `jump`: they have no past, he was somewhere else before.
    void apply(Links& links, float dt, bool jump = false);
    void reset() { started_ = false; }

private:
    struct End {
        Vec3 at, velocity, wanted;
    };

    bool started_ = false;
    End upper_, lower_;  // the lower ends of the upper and of the lower legs
    Vec3 hip_;           // the upper end of both, in the last frame
    float walk_ = 0;     // 0: stands, 1: walks
    float stride_ = 0;   // 0 to 1: left, right
};

/// The mirror of the hub: the plane z = 0 of `mirror`. Mirrored twice is unchanged.
Vec3 mirrored(const Pose& mirror, Vec3 point);
Pose mirrored(const Pose& mirror, const Pose& pose);
/// A bone of a hand, in its parent's space, for the other hand.
inline Quat mirrored_joint(Quat q) { return {q.x, -q.y, -q.z, q.w}; }

}  // namespace coop::puppet
