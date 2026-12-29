// My own player as a target. The game has boxes for him, upright and stiff; the others see a body that folds and sways. While there is
// somebody who sees it, bullets and blows meet that body on this machine too. So the same shot does the same, whoever has fired it
// and whichever machine works it out. Alone he is what the game has made of him.
#pragma once

#include "game/bodies/port.hpp"

namespace coop::bodies {

class Target {
public:
    explicit Target(Stage& stage) : stage_(stage) {}

    /// Once per frame, after Me. `drawn`: his body as the others see it. `seen`: there are others.
    void late(const local::Player&, const puppet::Links& drawn, rep::EntityId me, bool seen);
    void scene_leaving() { stands_ = false; }
    /// kHitLinks …. False: there is none.
    bool part_pose(int part, Pose& out) const { return stands_ && pose_of_shape(shapes_, part, out); }

private:
    Stage& stage_;
    HitShapes shapes_;
    bool stands_ = false;
};

}  // namespace coop::bodies
