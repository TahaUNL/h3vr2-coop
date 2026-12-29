// The contact of two sticks, against trying many points of both.
#include "game/combat/touch.hpp"
#include "net/random.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::combat;

TEST(Touch_AgainstManyPoints) {
    net::Random r(8);
    const auto point = [&] { return Vec3{float(r.between(-1, 1)), float(r.between(-1, 1)), float(r.between(-1, 1))}; };
    for (int run = 0; run < 2000; run++) {
        Stick a{point(), point(), 0.1f}, b{point(), point(), 0.2f};
        if (run % 5 == 0) a.b = a.a;           // a ball
        if (run % 7 == 0) b.b = b.a;
        if (run % 11 == 0) b.b = b.a + (a.b - a.a);  // side by side
        float nearest = 1e9f;
        constexpr int kSteps = 60;
        for (int i = 0; i <= kSteps; i++)
            for (int k = 0; k <= kSteps; k++) nearest = std::min(nearest, distance(lerp(a.a, a.b, float(i) / kSteps), lerp(b.a, b.b, float(k) / kSteps)));
        const Closest c = closest(a, b);
        CHECK_MSG(c.distance <= nearest + 1e-4f && c.distance >= nearest - 0.04f, "%f instead of %f", c.distance, nearest);
        CHECK(std::fabs(distance(c.on_first, c.on_second) - c.distance) < 1e-5f);
        CHECK_EQ(touch(a, b), c.distance <= 0.3f);

        const Vec3 p = point();
        const Vec3 in = nearest_in(a, p);
        CHECK(closest(a, {in, in, 0}).distance <= a.radius + 1e-4f);
        CHECK(distance(in, p) <= std::max(0.0f, closest(a, {p, p, 0}).distance - a.radius) + 1e-4f);
    }
}
