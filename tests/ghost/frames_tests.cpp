// The frames of an open bag as one mesh for each paint: every box where the game would put an object of its own.
#include <cmath>

#include "game/ghost/frames.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::ghost;

namespace {

/// A square of size 1 with a corner in each of its corners.
Sheet square() {
    Sheet s;
    s.corners = {{-0.5f, -0.5f, 0}, {0.5f, -0.5f, 0}, {0.5f, 0.5f, 0}, {-0.5f, 0.5f, 0}};
    s.normals.assign(4, {0, 0, -1});
    s.picture = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    s.triangles = {0, 2, 1, 0, 3, 2};
    return s;
}

const std::vector<Grid> kPockets{{"left", {}, 3, 4, 0.07f, 0.01f}, {"right", {{{0.2f, 0, 0}, {}}}, 2, 2, 0.07f, 0.01f}};

Frame cells(int pocket) {
    const Grid& g = kPockets[size_t(pocket)];
    Frame f;
    f.at = g.at;
    f.across = g.across, f.up = g.up;
    f.box = {g.cell, g.cell, 0};
    f.gap = g.gap;
    f.edge = 0.02f;
    f.pocket = pocket;
    return f;
}

bool near(Vec3 a, Vec3 b) { return distance(a, b) < 1e-5f; }

}  // namespace

TEST(Frames_EveryCellIsWhereTheGamePutsIt) {
    Sheet s;
    draw(s, square(), cells(0), kPockets, {}, {});
    REQUIRE(s.corners.size() == 3 * 4 * 4);
    CHECK_EQ(s.triangles.size(), size_t(3 * 4 * 6));
    CHECK_EQ(s.normals.size(), s.corners.size());
    CHECK_EQ(s.picture.size(), s.corners.size());
    CHECK_EQ(s.gleam.size(), s.corners.size());
    // The first is at the lower left; each is a cell without half of the gap.
    CHECK(near(s.corners[0], {-0.07f - 0.0325f, -0.105f - 0.0325f, 0}));
    CHECK(near(s.corners[2], {-0.07f + 0.0325f, -0.105f + 0.0325f, 0}));
    CHECK(near(s.corners.back(), {0.07f - 0.0325f, 0.105f + 0.0325f, 0}));
    // The triangles of the last one are its own.
    CHECK_EQ(s.triangles.back(), i32(s.corners.size()) - 4 + 2);
}

TEST(Frames_TheRimIsAsWideOnALargeBox) {
    // Corners further in belong to the rim.
    Sheet pattern = square();
    pattern.corners.push_back({0.3f, 0.3f, 0});
    Frame f;
    f.box = {0.23f, 0.37f, 0};
    f.edge = 0.03f;
    Sheet s;
    draw(s, pattern, f, {}, {}, {});
    REQUIRE(s.corners.size() == 5);
    CHECK(near(s.corners[2], {0.115f, 0.185f, 0}));
    CHECK(near(s.corners[2] - s.corners[4], {0.2f * 0.03f, 0.2f * 0.03f, 0}));
}

TEST(Frames_CellsAreSmallUnderWhatLiesThere) {
    const std::vector<Lies> lies{{"left", 1, 2, 2, 1}};
    Sheet s, other;
    draw(s, square(), cells(0), kPockets, lies, {});
    int small = 0;
    for (size_t i = 0; i < s.corners.size(); i += 4) {
        const float wide = s.corners[i + 1].x - s.corners[i].x;
        if (wide > 0.06f) {
            CHECK(std::fabs(s.corners[i].z) < 1e-6f);
            continue;
        }
        small++;
        CHECK(std::fabs(wide - 0.0325f) < 1e-5f);
        CHECK(std::fabs(s.corners[i].z + 0.0175f) < 1e-6f);
        // Columns 1 and 2 of row 2.
        CHECK(std::fabs((s.corners[i].y + s.corners[i + 2].y) / 2 - 0.035f) < 1e-5f);
        CHECK((s.corners[i].x + s.corners[i + 2].x) / 2 > -0.01f);
    }
    CHECK_EQ(small, 2);
    // Nothing of that is about the pocket beside it.
    draw(other, square(), cells(1), kPockets, lies, {});
    for (size_t i = 0; i < other.corners.size(); i += 4) CHECK(other.corners[i + 1].x - other.corners[i].x > 0.06f);
}

TEST(Frames_AroundWhatLiesThere) {
    Frame like;
    like.edge = 0.02f;
    const Lies l{"left", 1, 2, 2, 1};
    REQUIRE(pocket_of(l, kPockets) == 0);
    Sheet s;
    draw(s, square(), around(l, kPockets[0], like), {}, {}, {});
    REQUIRE(s.corners.size() == 4);
    CHECK(near((s.corners[0] + s.corners[2]) * 0.5f, {0.035f, 0.035f, 0}));
    CHECK(near(s.corners[2] - s.corners[0], {0.13f, 0.06f, 0}));
}

/// What somebody else has written is not believed.
TEST(Frames_NothingLiesOutsideOfAPocket) {
    for (const Lies& l : {Lies{"left", -1, 0, 1, 1}, Lies{"left", 0, 0, 4, 1}, Lies{"left", 2, 3, 1, 2}, Lies{"left", 0, 0, 0, 1}, Lies{"middle", 0, 0, 1, 1}, Lies{"left", 1 << 20, 0, 1 << 20, 1}})
        CHECK_EQ(pocket_of(l, kPockets), -1);
    CHECK_EQ(pocket_of({"right", 1, 1, 1, 1}, kPockets), 1);
}

TEST(Frames_StayWithTheBagWhenItBends) {
    // The mesh hangs on the open bag, and that is not in the middle of the item.
    const Pose bag{{0.1f, 0.2f, 0.3f}, axis_angle({0, 1, 0}, 1)};
    Frame f = cells(1);
    f.at.pose = bag * Pose{{0, 0, -0.2f}, axis_angle({1, 0, 0}, 0.5f)};
    Sheet s;
    draw(s, square(), f, kPockets, {}, bag);
    const Pose inside = relative(bag, f.at.pose);
    CHECK(near(s.corners[0], inside.point({-0.0675f, -0.0675f, 0})));
    CHECK(near(s.normals[0], inside.q * Vec3{0, 0, -1}));
}

/// The light runs over each box in the same way: a turned square, half as large as what it is a part of.
TEST(Frames_TheLightIsTurned) {
    Frame f;
    f.box = {1, 1, 0};
    f.edge = 1;
    f.turn = -45;
    f.gleam = 0.3f;
    Sheet s;
    draw(s, square(), f, {}, {}, {});
    const float half = std::sqrt(0.5f);
    CHECK(near({s.gleam[2].x, s.gleam[2].y, 0}, {(0.225f + 0.225f) * half, (0.225f - 0.225f) * half, 0}));
    CHECK(near({s.gleam[1].x, s.gleam[1].y, 0}, {(0.225f + 0.075f) * half, (0.075f - 0.225f) * half, 0}));
}
