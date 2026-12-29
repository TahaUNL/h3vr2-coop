// The places at the firing line, against the solid things of the real scene (maps/13, 1.3; content of bundle 907).
#include "party.hpp"

using namespace range_test;

namespace {

struct Box {
    const char* what;
    Vec3 lo, hi;
};
// World space. The tops of the piers and of the platform are at -6.
constexpr Box kSolid[] = {
    {"pipes on the left pier", {-5, -6, 8.49f}, {-4, -5.47f, 9.5f}}, {"pipes on the right pier", {4, -6, 8.49f}, {5, -5.47f, 9.5f}},
    {"step on the left", {-5, -6, 9.45f}, {-4, -5.5f, 9.95f}},       {"step on the right", {4, -6, 9.45f}, {5, -5.5f, 9.95f}},
    {"block on the left", {-5, -6, 9.95f}, {-4, -5, 10.95f}},        {"block on the right", {4, -6, 9.95f}, {5, -5, 10.95f}},
    {"pipes at the wall", {4, -6.68f, 6.97f}, {5, -2.81f, 7.47f}},   {"pipes at the other wall", {-5, -6.68f, 6.97f}, {-4, -2.81f, 7.47f}},
    {"folding table", {-0.75f, -5.34f, 10.26f}, {0.75f, -5.3f, 11.01f}},
};
struct Floor {
    float x0, x1, z0, z1;
};
constexpr Floor kFloors[] = {{-5, -3, 7, 11}, {-1, 1, 7, 11}, {3, 5, 7, 11}, {-5, 5, 4.8f, 7}, {0.98f, 2.94f, 6.5f, 7.41f}, {-3.02f, -1.05f, 6.5f, 7.41f}};

bool on_floor(Vec3 p, float radius) {
    for (const Floor& f : kFloors)
        if (p.x - radius >= f.x0 && p.x + radius <= f.x1 && p.z - radius >= f.z0 && p.z + radius <= f.z1) return true;
    return false;
}

}  // namespace

TEST(Stands_OnTheFloorAndNotInAnything) {
    for (int i = 0; i < rep::kMaxPeers; i++) {
        const Vec3 p = stand_of(rep::PeerId(i), Range::kBay).p;
        CHECK_MSG(std::fabs(p.y + 6) < 1e-5f && on_floor(p, 0.3f), "player %d stands beside the floor", i);
        for (const Box& b : kSolid) {
            const bool inside = p.x + 0.3f > b.lo.x && p.x - 0.3f < b.hi.x && p.z + 0.3f > b.lo.z && p.z - 0.3f < b.hi.z;
            CHECK_MSG(!inside, "player %d stands in: %s", i, b.what);
        }
        for (int k = 0; k < i; k++) CHECK(distance(p, stand_of(rep::PeerId(k), Range::kBay).p) > 1.6f);
    }
}

TEST(Stands_ThingsLieOnATableWithinReach) {
    // The four places on the host's table that the game uses.
    const Vec3 stock[] = {{-0.43f, -5.26f, 10.51f}, {0.25f, -5.25f, 10.5f}, {-0.12f, -5.2f, 10.6f}, {-0.02f, -5.2f, 10.6f}};
    for (int i = 0; i < rep::kMaxPeers; i++)
        for (const Vec3& s : stock) {
            const rep::PeerId peer = rep::PeerId(i);
            const Vec3 at = on_table_of(peer, Range::kBay, s), feet = stand_of(peer, Range::kBay).p;
            if (i == 0) CHECK(at == s);
            const float away = length(Vec3{at.x - feet.x, 0, at.z - feet.z});
            CHECK_MSG(away < 1.25f, "player %d has to go %.2f m", i, double(away));
            bool lies = i == 0;  // the game's own table
            for (const Box& b : kSolid)
                lies |= at.x > b.lo.x + 0.1f && at.x < b.hi.x - 0.1f && at.z > b.lo.z + 0.1f && at.z < b.hi.z - 0.1f && at.y > b.hi.y && at.y < b.hi.y + 0.2f;
            lies |= on_floor(at, 0.1f) && at.y > -6 && at.y < -5.8f;
            CHECK_MSG(lies, "a thing of player %d hangs in the air at %.2f %.2f %.2f", i, double(at.x), double(at.y), double(at.z));
        }
}

TEST(Stands_InABayThatLooksElsewhere) {
    const Pose bay{{100, 3, -20}, yaw_towards({1, 0, 0})};
    const Pose left = stand_of(1, bay);
    CHECK(distance(left.p, {100.3f, 3, -16.5f}) < 1e-3f);  // its left is +z
    CHECK(distance(left.q * Vec3{0, 0, 1}, {1, 0, 0}) < 1e-3f);
}

TEST(Ride_InTheDarkAndOnlyWhenNeeded) {
    Range r(0);
    Ride ride(r);
    r.feet_at = Range::kLobby;
    r.state = Body::Busy;
    ride.to(Range::kBay);
    ride.update(1);
    CHECK(!r.dark && ride.under_way());
    r.state = Body::Free;
    ride.update(2);
    CHECK(r.dark);
    ride.update(2.1);
    CHECK_EQ(r.jumps, 0);
    ride.update(2.3);
    CHECK(!r.dark && r.jumps == 1 && !ride.under_way());
    ride.to({Range::kBay.p + Vec3{2, 0, 0}, {}});  // he stands there already
    ride.update(3);
    CHECK(!r.dark && !ride.under_way());
    ride.to({Range::kLobby, {}});
    ride.update(4);
    CHECK(r.dark);
    ride.cancel();
    CHECK(!r.dark && r.jumps == 1);
    for (const std::string& p : r.problems) CHECK_MSG(false, "%s", p.c_str());
}
