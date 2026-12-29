#include "gen/Footlong/PROcclusionCamera.hpp"
#include "gen/Footlong/PROcclusionRoom.hpp"
#include "gen/UnityEngine.CoreModule/Bounds.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/il2.hpp"

#include "game/ghost/glue/rooms.hpp"

#include <cmath>

namespace coop::ghost::glue {

namespace {
constexpr int kLooksAgain = 240;  // frames: a level can be put together after its rooms are there

/// Where the player is in no room, or nobody culls, the marks of the rooms are those of some time ago.
bool marks_are_fresh() {
    auto* cameras = ::game::PROcclusionCamera::All().get();
    if (!cameras) return false;
    for (::game::PROcclusionCamera* c : *cameras)
        if (il2::alive(c) && il2::alive(c->currentRoom_backing().get())) return true;
    return false;
}
}  // namespace

void Rooms::read_again() {
    age_ = 0;
    count_ = 0;
    rooms_.clear();
    auto* all = ::game::PROcclusionRoom::rooms().get();
    if (!all) return;
    count_ = all->size();
    for (::game::PROcclusionRoom* room : *all) {
        if (!il2::alive(room)) continue;
        const ::game::Bounds& b = room->bounds();
        rooms_.push_back({room, il2::fast::position(room->get_transform()) + b.m_Center, b.m_Extents, false});
    }
}

void Rooms::look() {
    auto* all = ::game::PROcclusionRoom::rooms().get();
    bool same = count_ == (all ? all->size() : 0) && ++age_ <= kLooksAgain;
    for (const Room& r : rooms_) same &= r.room.live() != nullptr;
    if (!same) read_again();
    known_ = false;
    if (rooms_.empty() || !marks_are_fresh()) return;
    for (Room& r : rooms_) {
        r.visible = r.room->visible();
        known_ |= r.visible;  // the player's own at least
    }
}

bool Rooms::out_of_sight(Vec3 at, float radius) const {
    if (!known_) return false;
    bool inside = false;
    for (const Room& r : rooms_) {
        const Vec3 off = at - r.center;
        if (std::fabs(off.x) > r.half.x + radius || std::fabs(off.y) > r.half.y + radius || std::fabs(off.z) > r.half.z + radius) continue;
        if (r.visible) return false;
        inside = true;
    }
    return inside;
}

}  // namespace coop::ghost::glue
