// What belongs to another player besides his figure: the shapes that bullets meet, the boxes that the game would give him, what
// keeps me from walking through him, the places of his slots, the tag above his head. All of it follows from his picture.
#pragma once

#include "base/math.hpp"
#include "game/local_player.hpp"
#include "game/puppet/figure.hpp"

namespace coop::bodies {

// ---- what bullets and the blows of enemies meet: what one sees of him

inline constexpr float kHandShape = 0.1f;  // radius. Those of the links: puppet::kLinkRadius, kLinkCore
/// Middle of the palm, seen from the wrist: the same in every hand pose of the game. Mirrored for the left hand.
inline constexpr Vec3 kPalm[local::kHands] = {{0.0201f, -0.0627f, 0.1159f}, {-0.0201f, -0.0627f, 0.1159f}};

struct HitShapes {
    puppet::Links links{};       // as they are drawn in this frame
    Vec3 hand[local::kHands];
};
/// `part`: kHitLinks …. False: it is none of these.
bool pose_of_shape(const HitShapes&, int part, Pose& out);

// ---- the boxes that the game gives its own player (Player.Update_Hitboxes), for somebody who is not here. Bullets do not meet them:
// a laser that would find him on his machine is seen to end at them here

inline constexpr float kHeadBox = 0.15f, kTorsoBox = 0.2f;  // radii

struct GameBoxes {
    Pose head;         // a ball around the eyes
    Pose torso;        // the foot of an upright capsule, turned like the head
    float height = 0;  // of the capsule
    Vec3 hand[local::kHands];
};
/// `room_floor`: height of the floor of his room, which is not always the ground.
GameBoxes game_boxes(const Pose& eyes, float room_floor, const Pose (&wrists)[local::kHands]);

/// Unity's eulerAngles.y in radians: the direction of a look, also straight up and down.
float euler_yaw(Quat);

// ---- what stops me

/// An upright capsule that only my own mover feels (layer PlayerBarrier). It never touches me, so the game never
/// has to push me out of it: when he comes to me it gets thinner here, and I stop him on his machine; when we
/// overlap it is gone, and we can both walk away in every direction.
struct Blocker {
    bool on = false;
    float radius = 0;
    Vec3 foot;         // lowest point
    float height = 0;
};
/// `me`: root of my rig. `solid`: he stands here, is alive, and not in a tube or a grinder.
Blocker blocker(Vec3 me, Vec3 his_feet, float his_eyes, bool solid);

inline constexpr float kMoverRadius = 0.2f;    // of the capsule with which the game moves a player
inline constexpr float kMoverKeepsOff = 0.01f; // it stops that far before an obstacle

// ---- slots

/// Where a slot (local::Worn or local::kShoulder) hangs on a body, world: on a figure that stands upright just
/// where the game has it on the player himself, and on one that bends it goes along with the torso.
Pose slot_place(const puppet::Links&, const Pose& eyes, int slot);

// ---- tag

inline constexpr float kTagWidth = 0.3f, kTagHeight = 0.12f;  // metres
/// Middle of the tag, seen by somebody whose eyes are at `viewer`: above his head, upright, readable.
Pose tag_place(Vec3 his_eyes, Vec3 viewer);
/// Image.fillAmount of the health bar; `empty` and `full` are PlayerHealthDisplay.fillMinMax.
float bar_fill(float health, float empty, float full);

// ---- rules of what is drawn

/// My eye is about to look into him from inside.
bool too_close(const puppet::Links&, Vec3 my_eyes);

/// The box in front of the mirror in the hub; who stands in it is seen in the mirror.
struct Box {
    Pose at;
    Vec3 middle, half;
    bool contains(Vec3 point, float margin = 0) const;
};
/// `was`: his image is there already. A step to and fro at the edge does not make it flicker.
inline bool seen_in_mirror(const Box& box, bool i_look, Vec3 his_eyes, bool was) { return i_look && box.contains(his_eyes, was ? 0.3f : 0.0f); }

}  // namespace coop::bodies
