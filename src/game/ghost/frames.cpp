#include "game/ghost/frames.hpp"

#include <algorithm>
#include <cmath>

#include "base/mutation.hpp"

namespace coop::ghost {

namespace {

// GridStorage.UpdateAnimations: a cell under something is half as large, and a quarter of a cell further in.
constexpr float kUnderSomething = 0.5f, kFurtherIn = -0.25f;

/// A corner of the pattern on a box of this size: what is left of the middle moves with the left side.
Vec3 stretched(Vec3 corner, Vec3 size, float edge) {
    const auto side = [&](float at, float whole) { return at * edge + (at > 0 ? 0.5f : -0.5f) * (whole - edge); };
    return {side(corner.x, size.x), side(corner.y, size.y), size.z > 0 ? side(corner.z, size.z) : corner.z * edge};
}

}  // namespace

int pocket_of(const Lies& l, std::span<const Grid> pockets) {
    for (size_t i = 0; i < pockets.size(); i++) {
        const Grid& g = pockets[i];
        if (g.name != l.pocket) continue;
        const bool fits = l.x >= 0 && l.y >= 0 && l.across > 0 && l.up > 0 && l.x <= g.across - l.across && l.y <= g.up - l.up;
        return fits ? int(i) : -1;
    }
    return -1;
}

void draw(Sheet& to, const Sheet& pattern, const Frame& f, std::span<const Grid> pockets, std::span<const Lies> lies, const Pose& from) {
    const Vec3 size{f.box.x - (f.across > 1 ? f.gap / 2 : 0), f.box.y - (f.up > 1 ? f.gap / 2 : 0), f.box.z};
    const float angle = f.turn * kDegToRad, sine = std::sin(angle), cosine = std::cos(angle);
    const Pose placed = relative(from, f.at.pose);
    for (int x = 0; x < f.across; x++)
        for (int y = 0; y < f.up; y++) {
            const bool covered = f.pocket >= 0 && !COOP_MUT("cells_stay_large") && std::any_of(lies.begin(), lies.end(), [&](const Lies& l) {
                return x >= l.x && x < l.x + l.across && y >= l.y && y < l.y + l.up && pocket_of(l, pockets) == f.pocket;
            });
            Vec3 middle{f.middle.x + (float(x) - float(f.across - 1) / 2) * f.box.x, f.middle.y + (float(y) - float(f.up - 1) / 2) * f.box.y, f.middle.z};
            if (covered) middle.z = kFurtherIn * pockets[size_t(f.pocket)].cell;
            const i32 first = i32(to.corners.size());
            for (size_t i = 0; i < pattern.corners.size(); i++) {
                const Vec3 corner = stretched(pattern.corners[i], size, f.edge);
                to.corners.push_back(placed.point(scale(f.at.scale, middle + corner * (covered ? kUnderSomething : 1.0f))));
                to.normals.push_back(placed.q * (i < pattern.normals.size() ? pattern.normals[i] : Vec3{0, 0, -1}));
                to.picture.push_back(i < pattern.picture.size() ? pattern.picture[i] : Vec2{});
                const float u = (corner.x / size.x / 2 + 0.5f) * f.gleam, v = (corner.y / size.y / 2 + 0.5f) * f.gleam;
                to.gleam.push_back({cosine * u - sine * v, sine * u + cosine * v});
            }
            for (i32 t : pattern.triangles) to.triangles.push_back(first + t);
        }
}

Frame around(const Lies& l, const Grid& g, const Frame& like) {
    Frame f = like;
    f.at = g.at;
    f.across = f.up = 1;
    f.pocket = -1;
    f.middle = {g.cell * (float(l.x) + float(l.across) / 2 - float(g.across) / 2), g.cell * (float(l.y) + float(l.up) / 2 - float(g.up) / 2), 0};
    f.box = {g.cell * float(l.across) - g.gap, g.cell * float(l.up) - g.gap, 0};
    return f;
}

}  // namespace coop::ghost
