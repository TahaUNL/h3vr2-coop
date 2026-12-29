// How the others are seen on my map: who, where, how large, in which colour, and what becomes of them at the edge of what it shows.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

#include "game/map/colours.hpp"
#include "game/map/marks.hpp"
#include "net/random.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::map;
using bodies::Life;
using bodies::RemotePlayer;

namespace {

RemotePlayer player(rep::PeerId peer, Life life = Life::Alive, Vec3 feet = {12, 3, -18}) {
    RemotePlayer p;
    p.peer = peer;
    p.life = life;
    p.here = true;
    p.feet = feet;
    p.eyes.p = feet + Vec3{0, 1.6f, 0};
    p.yaw = 0.7f;
    return p;
}

/// The game's own figure: an upright capsule that stands on its origin.
constexpr Figure kFigure{{0, 0.89f, 0}, {0.273f, 0.89f, 0.273f}};

/// As the game draws one at a place, zoomed as far as this.
Drawn drawn(float zoom, Vec3 middle_of_window, Vec3 origin) {
    Drawn d;
    d.origin = origin;
    d.shifted = origin - middle_of_window;
    d.zoom = zoom;
    d.half = {0.15f, 0.1f, 0.15f};
    d.fade = 0.05f;
    d.cell = 6;
    d.size = std::max(1.0f, 0.01f / zoom) / 6;
    return d;
}


}  // namespace

TEST(Marks_WhoIsSeen) {
    for (const Life life : {Life::Waiting, Life::Arriving, Life::Alive, Life::Dead, Life::Leaving})
        for (const bool silent : {false, true})
            for (const bool here : {false, true}) {
                RemotePlayer p = player(2, life);
                p.silent = silent;
                p.here = here;
                const Marks marks = marks_of({&p, 1});
                const bool there = here && (life == Life::Alive || life == Life::Dead);
                CHECK_EQ(marks[2].there, there);
                for (size_t i : {0, 1, 3}) CHECK(!marks[i].there);
                if (!there) continue;
                CHECK_EQ(marks[2].lies, life == Life::Dead);
                const float full = tone_of(2).light.r, share = marks[2].light.r / full;
                CHECK(silent ? share > 0.3f && share < 0.6f : share == 1);
                CHECK_EQ(marks[2].light.g / tone_of(2).light.g, share);
                CHECK_EQ(marks[2].light.b / tone_of(2).light.b, share);
            }
    CHECK(!marks_of({})[0].there);
}

TEST(Marks_PlaceAndSize) {
    net::Random random(4);
    for (int i = 0; i < 200; i++) {
        const Vec3 feet{float(random.between(-200, 200)), float(random.between(-12, 12)), float(random.between(-200, 200))};
        const RemotePlayer p = player(1, Life::Alive, feet);
        const float zoom = float(random.between(0.002, 0.1));
        const Drawn map = drawn(zoom, {}, {0.1f, -0.2f, 0.3f});
        const Stand s = stand_of(marks_of({&p, 1})[1], map, kFigure);
        CHECK(distance(s.at.p, feet / 6) < 1e-4f);  // his feet, on his floor, in cells
        CHECK(s.at.q == Quat{});                    // never turned
        CHECK_EQ(s.size, map.size);                 // as large as mine
    }
}

TEST(Marks_Lying) {
    for (const float yaw : {0.0f, 0.7f, -2.5f})
        for (const float zoom : {0.003f, 0.01f, 0.1f}) {
            RemotePlayer p = player(3, Life::Dead);
            p.yaw = yaw;
            const Drawn map = drawn(zoom, {}, {});
            const Stand s = stand_of(marks_of({&p, 1})[3], map, kFigure);
            const Vec3 up = s.at.q * Vec3{0, 1, 0};
            CHECK(std::fabs(up.y) < 1e-5f);  // flat
            CHECK(std::fabs(cross(up, Vec3{std::sin(yaw), 0, std::cos(yaw)}).y) < 1e-4f);  // along the way he looked
            const Vec3 middle = s.at.p + s.at.q * kFigure.middle * s.size, died = p.feet / 6;
            CHECK(std::fabs(middle.x - died.x) < 1e-4f && std::fabs(middle.z - died.z) < 1e-4f);
            CHECK(std::fabs(middle.y - kFigure.half.z * s.size - died.y) < 1e-4f);  // on the floor, not in it
        }
}

/// The paint cuts off what lies outside of the window, and lets it fade over `fade`. A mark that goes on or off while there is still light of it would
/// be there, or gone, at one blow.
TEST(Marks_Window) {
    net::Random random(9);
    int seen = 0, unseen = 0;
    for (int i = 0; i < 20000; i++) {
        const float zoom = float(random.between(0.002, 0.1));
        // Around the edge of the window, on every side.
        const Vec3 origin{float(random.between(-1, 1)), float(random.between(-1, 1)), float(random.between(-1, 1))}, middle{float(random.between(-1, 1)), 1.2f, 0.4f};
        const Drawn map = drawn(zoom, middle, origin);
        const Vec3 at = middle + Vec3{float(random.between(-0.3, 0.3)), float(random.between(-0.25, 0.25)), float(random.between(-0.3, 0.3))};
        RemotePlayer p = player(1, random.chance(0.5) ? Life::Dead : Life::Alive, (at - origin) / zoom * 6);
        p.yaw = float(random.between(-3, 3));
        const Stand s = stand_of(marks_of({&p, 1})[1], map, kFigure);
        // Of the box around it in the world, the point next to the window.
        Vec3 low{1e9f, 1e9f, 1e9f}, high{-1e9f, -1e9f, -1e9f};
        for (int corner = 0; corner < 8; corner++) {
            const Vec3 c = kFigure.middle + Vec3{corner & 1 ? kFigure.half.x : -kFigure.half.x, corner & 2 ? kFigure.half.y : -kFigure.half.y, corner & 4 ? kFigure.half.z : -kFigure.half.z};
            const Vec3 w = origin + s.at.point(c * s.size) * zoom - middle;
            low = {std::min(low.x, w.x), std::min(low.y, w.y), std::min(low.z, w.z)};
            high = {std::max(high.x, w.x), std::max(high.y, w.y), std::max(high.z, w.z)};
        }
        const auto outside = [](float lo, float hi, float half) { return lo > half ? lo - half : hi < -half ? -half - hi : 0; };
        const float away = std::max({outside(low.x, high.x, map.half.x), outside(low.y, high.y, map.half.y), outside(low.z, high.z, map.half.z)});
        const float light = 1 - std::min(away / map.fade, 1.0f);
        if (!s.seen) CHECK_MSG(light < 1e-4f, "it goes out with %.0f %% of its light", double(light * 100));
        else CHECK(light > -1e-4f && away <= map.fade * 1.001f);
        (s.seen ? seen : unseen)++;
    }
    CHECK(seen > 5000 && unseen > 5000);
}

TEST(Marks_TheSameForEverybodyWhoeverComesAndGoes) {
    // Host 0 and the players 1 and 3 are there; to each of them the others come in another order.
    const auto light = [](std::vector<rep::PeerId> order, rep::PeerId of) {
        std::vector<RemotePlayer> all;
        for (const rep::PeerId p : order) all.push_back(player(p));
        return marks_of(all)[of].light;
    };
    CHECK(light({1, 3}, 3) == light({0, 3, 1}, 3));
    CHECK(light({3}, 3) == light({1, 2, 3}, 3));
    CHECK(light({0}, 0) == light({2, 0}, 0));
    for (rep::PeerId a = 0; a < rep::kMaxPeers; a++)
        for (rep::PeerId b = 0; b < a; b++) CHECK(!(light({a}, a) == light({b}, b)));
}

// ---- the colours

namespace {

struct Lab {
    double l = 0, a = 0, b = 0;
};
/// Of light, as far as the display can show it (OKLab).
Lab lab(double r, double g, double b) {
    r = std::clamp(r, 0.0, 1.0), g = std::clamp(g, 0.0, 1.0), b = std::clamp(b, 0.0, 1.0);
    const double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b), m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b),
                 s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    return {0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s, 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
            0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s};
}
double apart(const Lab& a, const Lab& b) { return std::sqrt((a.l - b.l) * (a.l - b.l) + (a.a - b.a) * (a.a - b.a) + (a.b - b.b) * (a.b - b.b)); }

/// Eyes that see all colours, and those without the red or the green ones (Machado, Oliveira and Fernandes, 2009).
constexpr double kEyes[3][3][3] = {
    {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}},
    {{0.152286, 1.052583, -0.204868}, {0.114503, 0.786281, 0.099216}, {-0.003882, -0.048116, 1.051998}},
    {{0.367322, 0.860646, -0.227968}, {0.280085, 0.672501, 0.047413}, {-0.011820, 0.042940, 0.968881}},
};
/// `share` of this light with some light behind it.
Lab seen_as(int eyes, Color c, double share, Color behind = {0, 0, 0}, double of_it = 0) {
    const double r = std::min(c.r * share + behind.r * of_it, 1.0), g = std::min(c.g * share + behind.g * of_it, 1.0), b = std::min(c.b * share + behind.b * of_it, 1.0);
    const auto& m = kEyes[eyes];
    return lab(m[0][0] * r + m[0][1] * g + m[0][2] * b, m[1][0] * r + m[1][1] * g + m[1][2] * b, m[2][0] * r + m[2][1] * g + m[2][2] * b);
}

constexpr Color kMine{0.045f, 0.836f, 1.72f}, kRooms{0.44f, 1.72f, 0.045f}, kUnexplored{10.2f, 2.1f, 0.0f};
/// The signs that the game puts on its map, in the same paint: flat pictures, where a mark is a figure.
struct Sign {
    const char* name;
    Color light;
};
constexpr Sign kSigns[] = {
    {"entrance", {0.269f, 0.478f, 0.071f}}, {"exit", {0.717f, 0.717f, 0.717f}},   {"Vend-O", {0.208f, 0.448f, 0.742f}},
    {"ammunition", {0.150f, 0.198f, 0.692f}}, {"extraction", {0.581f, 0.717f, 0.133f}}, {"ATM", {0.233f, 0.591f, 0.128f}},
};
constexpr double kShares[] = {0.2, 1 / 3.0, 1};  // how much of its light one sees of a small mark, a larger one, and of its rim

double nearest(int eyes, Color a, Color b, double room = 0) {
    double least = 9;
    for (const double share : kShares) least = std::min(least, apart(seen_as(eyes, a, share, kRooms, room), seen_as(eyes, b, share, kRooms, room)));
    return least;
}
/// To every shade that the map itself has: of its rooms, of where the explored ends, and between the two.
double nearest_to_the_map(int eyes, Color a) {
    double least = 9;
    for (const double share : kShares)
        for (int mix = 0; mix <= 20; mix++)
            for (int k = 0; k <= 60; k++) {
                const float t = float(mix) / 20;
                const Color c{kRooms.r + (kUnexplored.r - kRooms.r) * t, kRooms.g + (kUnexplored.g - kRooms.g) * t, kRooms.b + (kUnexplored.b - kRooms.b) * t};
                least = std::min(least, apart(seen_as(eyes, a, share), seen_as(eyes, c, double(k) / 60)));
            }
    return least;
}

/// To a sign, however much of its light one sees of either.
double nearest_to_a_sign(int eyes, Color a, Color sign) {
    double least = 9;
    for (const double share : kShares)
        for (int k = 4; k <= 20; k++) least = std::min(least, apart(seen_as(eyes, a, share), seen_as(eyes, sign, double(k) / 20)));
    return least;
}

}  // namespace

/// 0.02 is just seen.
TEST(Marks_Colours) {
    struct One {
        const char* name;
        Color light;
    };
    std::vector<One> all{{"my own", kMine}};
    for (const Tone& t : kTones) all.push_back({t.name, t.light});
    for (size_t a = 0; a < all.size(); a++)
        for (size_t b = 0; b < a; b++) {
            const double ordinary = nearest(0, all[a].light, all[b].light), others = std::min(nearest(1, all[a].light, all[b].light), nearest(2, all[a].light, all[b].light));
            const double room = nearest(0, all[a].light, all[b].light, 0.2), others_room = std::min(nearest(1, all[a].light, all[b].light, 0.2), nearest(2, all[a].light, all[b].light, 0.2));
            std::printf("    %-7s %-7s %.3f / %.3f, before a room %.3f / %.3f\n", all[a].name, all[b].name, ordinary, others, room, others_room);
            const bool yellow = a == 4;
            CHECK_MSG(ordinary > (yellow ? 0.05 : 0.15) && others > (yellow ? 0.05 : 0.075), "%s and %s are too much alike", all[a].name, all[b].name);
            CHECK_MSG(room > (yellow ? 0.03 : 0.10) && others_room > (yellow ? 0.03 : 0.06), "%s and %s are too much alike before a room", all[a].name, all[b].name);
        }
    for (size_t i = 0; i < std::size(kTones); i++) {
        const double ordinary = nearest_to_the_map(0, kTones[i].light), others = std::min(nearest_to_the_map(1, kTones[i].light), nearest_to_the_map(2, kTones[i].light));
        std::printf("    %-7s and the map itself %.3f / %.3f\n", kTones[i].name, ordinary, others);
        if (i < 3) CHECK_MSG(ordinary > 0.06 && others > 0.05, "%s is too much like a shade of the map", kTones[i].name);
    }
    // The signs. Ivory is near to that of the exit, as near as the game's own light blue is to that of the Vend-O; for eyes without red or green rose cannot be told
    // from either of these two by its colour. There the form tells them apart, a figure and a flat picture. That is known, and none may come nearer.
    double mine = 9;
    for (const Sign& s : kSigns) mine = std::min(mine, nearest_to_a_sign(0, kMine, s.light));
    std::printf("    my own  and the signs %.3f\n", mine);
    for (const Tone& t : kTones)
        for (const Sign& s : kSigns) {
            const double ordinary = nearest_to_a_sign(0, t.light, s.light), others = std::min(nearest_to_a_sign(1, t.light, s.light), nearest_to_a_sign(2, t.light, s.light));
            if (ordinary < 0.1 || others < 0.05) std::printf("    %-7s and the sign of the %s %.3f / %.3f\n", t.name, s.name, ordinary, others);
            CHECK_MSG(ordinary > 0.04, "%s is too much like the sign of the %s", t.name, s.name);
        }
    // His name is written in a light tint of it, to be read before any wall, and each looks like its light.
    for (size_t i = 0; i < std::size(kTones); i++) {
        const Color ink = kTones[i].ink;
        const auto linear = [](float v) { return v <= 0.04045f ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
        const Lab name = lab(linear(ink.r), linear(ink.g), linear(ink.b));
        CHECK_MSG(name.l > 0.75, "%s: the name is too dark", kTones[i].name);
        for (size_t k = 0; k < i; k++) {
            const Color o = kTones[k].ink;
            CHECK_MSG(apart(name, lab(linear(o.r), linear(o.g), linear(o.b))) > 0.03, "the names in %s and %s are too much alike", kTones[i].name, kTones[k].name);
        }
    }
}
