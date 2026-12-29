// My own player as he is in this frame. Read from the game once, after its scripts: he has moved, his hands and
// what they hold are drawn. Whatever is sent about him is taken from here, so that it all belongs to one moment.
#pragma once

#include <array>
#include <memory>

#include "base/math.hpp"
#include "base/types.hpp"

namespace coop::mod {
class Module;
}

namespace game {
struct InteractionHand;
struct Player;
struct Transform;
}  // namespace game

namespace coop::local {

enum Hand : int { kLeft, kRight, kHands };

/// The joints of a hand that turn, by bone number of the glove: thumb 2 to 4, then the four bones of each finger.
inline constexpr int kFingerJoints = 19;
inline constexpr std::array<int, kFingerJoints> kFingerBones = {2,  3,  4,  6,  7,  8,  9,  11, 12, 13,
                                                               14, 16, 17, 18, 19, 21, 22, 23, 24};
struct Fingers : std::array<Quat, kFingerJoints> {};  // each in the space of the bone before it

/// The slots of the game for clothes. One pair of gloves fills both hands.
enum Worn : int { kHat, kFace, kEars, kOutfit, kChest, kBelt, kBackpack, kLeftGlove, kRightGlove, kWornSlots };
/// Index of the item table of game/content.hpp.
using ItemIndex = u16;
inline constexpr ItemIndex kNothing = 0xFFFF;

struct HandState {
    Pose wrist;            // world, as drawn: on the thing it holds, not where the controller is
    Vec3 palm;             // world; the middle of what can be hit
    bool fingers_known = false;  // only read while there is somebody to be told
    Fingers fingers{};
};

struct Player {
    /// His rig stands in this scene and is alive. If not, nothing below means anything.
    bool there = false;
    /// Another number: another rig. Nothing that was taken from the old one lives any more.
    u32 rig = 0;

    Pose eyes;         // world
    Vec3 feet;         // the root of the rig: on the ground (or in the air) below the eyes
    /// Height of the floor of his room. Not the same as feet.y when he sits or uses the crouch button.
    float room_floor = 0;
    float yaw = 0;     // of the torso; follows the head slowly, as the game's does (puppet/torso.hpp). Radians, 0 looks along +z
    HandState hand[kHands];

    bool alive = false;
    /// On his way back to the point where he starts again.
    bool resetting = false;
    float health = 0, most_health = 100;
    bool in_menu = false;  // the pause menu is open; the world goes on
    bool ghost = false, quad_damage = false;  // powerups
    bool sits = false;     // he plays sitting: the game lifts his belt and his vest out of his lap
    /// Height of his eyes above the floor of his room, as he has set it in the game ("Calibrate Height"), whatever it is worth, and by how
    /// much it is too low because he looked at the button (puppet::Measured). How tall his body is: puppet::how_tall().
    float calibrated = 1.6f, nodded = 0;
    bool on_his_feet = false;  // there is something under him, and he hangs on no ladder

    std::array<ItemIndex, kWornSlots> worn = no_clothes();
    /// Where nothing is said to be worn, and he wears something that only his game has: content::number_here(). Nobody is told of it.
    std::array<ItemIndex, kWornSlots> only_here = no_clothes();
    /// All of it, for what he alone sees of himself.
    std::array<ItemIndex, kWornSlots> all_worn() const {
        std::array<ItemIndex, kWornSlots> all = worn;
        for (size_t i = 0; i < all.size(); i++)
            if (all[i] == kNothing) all[i] = only_here[i];
        return all;
    }

    static constexpr std::array<ItemIndex, kWornSlots> no_clothes() {
        std::array<ItemIndex, kWornSlots> none{};
        none.fill(kNothing);
        return none;
    }
};

/// Of the last `late`. Never null; look at `there`.
const Player& player();

/// The game's objects behind it. Null while he is not there.
::game::Player* rig();
::game::InteractionHand* hand(Hand);

/// Where a slot of his hangs at this moment, world. What is in it keeps its place relative to this, on all machines
/// (bodies::part_pose(), kSlots). For Worn slots; `kShoulder` is the sling. While he is not there: nowhere, Pose{}.
inline constexpr int kShoulder = kWornSlots;
Pose slot_pose(int slot);

/// The module that reads him: the first `late` of all features but content.
std::unique_ptr<mod::Module> make_module();

}  // namespace coop::local
