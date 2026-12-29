// Where the torso of my player faces. The game turns it towards eulerAngles.y of his head, by twice the angle per second
// (Player.Update_TorsoTransform), and hangs belt and vest on it. That angle is where his eyes look. On the way to his feet it trembles with
// every small movement of the head, and past straight down it is behind him: the game's torso turns round then. The body that is seen of
// him and that can be hit goes the same way as the game's, but towards where he really faces.
#pragma once

#include "base/math.hpp"
#include "base/mutation.hpp"

namespace coop::puppet {

inline float yaw_of(Quat q) {
    const Vec3 ahead = q * Vec3{0, 0, 1};
    return std::atan2(ahead.x, ahead.z);
}

/// The yaw of somebody who holds his head like this: where his eyes look, as in the game, and the steeper that is up or down the more how far
/// his head is turned about the vertical, without its bending and its tilting. That is the same for a head that is not tilted.
inline float faces(Quat head) {
    constexpr float kFrom = 0.85f, kTo = 0.98f;  // sines of 58 and 78 degrees
    const float eyes = yaw_of(head), turned = 2 * std::atan2(head.y, head.w);
    const float steep = std::fabs((head * Vec3{0, 0, 1}).y), upside_down = -(head * Vec3{0, 1, 0}).y;
    const float share = COOP_MUT("torso_turns_round") ? 0.0f : std::max(clamp01((steep - kFrom) / (kTo - kFrom)), clamp01(4 * upside_down));
    return eyes + std::remainder(turned - eyes, 2 * kPi) * share;
}

class Torso {
public:
    /// He faces there, in a room that is turned like that.
    void start(float yaw, float room) { yaw_ = yaw - room; }
    /// `share`: how much of the way he goes in this frame. Snap turns turn his room, and his torso along with it.
    float follow(Quat head, float room, float share) {
        // A headset may say nonsense for a moment. It must not stay.
        const float next = std::remainder(yaw_ + std::remainder(faces(head) - room - yaw_, 2 * kPi) * clamp01(share), 2 * kPi);
        if (std::isfinite(next) || COOP_MUT("nonsense_stays")) yaw_ = next;
        return std::remainder(room + yaw_, 2 * kPi);
    }

private:
    float yaw_ = 0;  // in his room
};

}  // namespace coop::puppet
