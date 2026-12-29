// The game divides its levels into rooms and does not draw what stands in a room that cannot be seen from the player's.
// It knows nothing of our pictures, so they ask here.
#pragma once

#include <vector>

#include "base/math.hpp"
#include "il2/runtime.hpp"

namespace game {
struct PROcclusionRoom;
}

namespace coop::ghost::glue {

class Rooms {
public:
    /// Once per frame: which rooms the last picture has shown.
    void look();
    /// Nobody can see something of this size there. False when nobody knows.
    bool out_of_sight(Vec3 at, float radius) const;

private:
    struct Room {
        il2::Handle<::game::PROcclusionRoom> room;
        Vec3 center, half;
        bool visible = false;
    };
    void read_again();

    std::vector<Room> rooms_;
    int count_ = 0, age_ = 0;
    bool known_ = false;
};

}  // namespace coop::ghost::glue
