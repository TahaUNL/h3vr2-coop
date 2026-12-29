// From a place on the body that everybody sees to the box by which the game counts.
#include <cmath>

#include "game/combat/place.hpp"
#include "net/random.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::combat;

namespace {

/// My player: where his head is, and on what he stands.
struct Man {
    Pose eyes;
    float feet = 0, floor = 0;  // of his room: with the crouch button it is below the ground
    float yaw = 0;              // of the torso
    float tall = puppet::kStandingEyes;

    puppet::Links body() const { return puppet::body_links({eyes, feet, yaw, tall}); }
    Shape box(Box b) const {  // Player.Update_Hitboxes
        if (b != Box::Torso) return {eyes, 0};
        const Vec3 ahead = eyes.q * Vec3{0, 0, 1};
        return {{{eyes.p.x, floor, eyes.p.z}, axis_angle({0, 1, 0}, std::atan2(ahead.x, ahead.z))}, eyes.p.y - floor - kHeadBox};
    }
};
Man upright(float eyes, Vec3 at = {}, float tall = puppet::kStandingEyes) { return {{at + Vec3{0, eyes, 0}, {}}, 0, 0, 0, tall}; }

/// What the game leaves of the damage at this place of its torso, before armour (Player.ProjectileHit).
float share(const Shape& box, Vec3 world) {
    const float y = inverse(box.frame).point(world).y, r = kTorsoBox;
    const float top = std::max(2 * r, box.height - r), t = clamp01((y - r) / (top - r));
    return 0.8f * (0.25f + 0.75f * std::min(t * t, 1.0f));
}
/// Of a place on his body, as it is counted now.
float share_of(const Man& m, int link, Vec3 on) {
    const puppet::Links body = m.body();
    const Shape box = m.box(Box::Torso);
    const Told told = tell(Part(link), body[size_t(link)].point(on), body, m.tall, box);
    CHECK(told.box == Box::Torso);
    return share(box, told.at);
}
Vec3 skin(float y, float turn) { return {std::sin(turn) * puppet::kLinkRadius, y, std::cos(turn) * puppet::kLinkRadius}; }

}  // namespace

TEST(Place_WhoStandsIsHitWhereTheGameHasHim) {
    // However tall he is, and also when he has lifted his headset.
    net::Random r(3);
    for (int i = 0; i < 12000; i++) {
        const float tall = i % 3 ? puppet::how_tall(false, float(r.between(1.3, 1.9))) : puppet::kStandingEyes;
        const Man m = upright(tall + float(r.between(0.001, 0.5)), {float(r.between(-40, 40)), 0, float(r.between(-40, 40))}, tall);
        const puppet::Links body = m.body();
        const int link = r.below(3);
        const Vec3 at = body[size_t(link)].point(skin(float(r.between(-0.3, 0.3)), float(r.between(-0.8, 0.8)) + (i % 2 ? kPi : 0)));
        const Told told = tell(Part(link), at, body, tall, m.box(Box::Torso));
        CHECK(told.box == Box::Torso);
        CHECK_MSG(told.at == at, "%.2f m tall, link %d at %.2f m, eyes at %.2f: %.6f m off", tall, link, at.y, m.eyes.p.y, distance(told.at, at));
    }
}

TEST(Place_WhoLooksAtHisBeltStandsToo) {
    // His chest leans a little with his head, which the box of the game does not.
    net::Random r(4);
    float legs = 0, chest = 0;
    for (int i = 0; i < 6000; i++) {
        Man m = upright(float(r.between(1.62, 2.1)));
        m.eyes.q = axis_angle({1, 0, 0}, float(r.between(-0.7, 1.1)));
        const puppet::Links body = m.body();
        const int link = r.below(3);
        const Vec3 on = skin(float(r.between(-0.3, 0.3)), float(r.between(0, 6.2))), at = body[size_t(link)].point(on);
        const Shape box = m.box(Box::Torso);
        const Vec3 told = tell(Part(link), at, body, m.tall, box).at;
        float& most = link == puppet::kTorso ? chest : legs;
        most = std::max(most, std::fabs(told.y - at.y));
        // He stands behind his eyes, and the game has its box below them. Front is the front of his body.
        CHECK((inverse(box.frame).point(told).z >= 0) == (on.z >= 0));
    }
    std::printf("    %.1f cm at the legs, %.1f cm at the chest\n", legs * 100, chest * 100);
    CHECK(legs < 0.022f && chest < 0.02f);  // when he looks up his neck is lower, and he bends a little
}

TEST(Place_WhereHeLooksDoesNotMatter) {
    // The same place of him in the world takes the same, whether he looks ahead or at his belt. (He bends his neck: his eyes stay.)
    for (const float eyes : {1.62f, 1.75f, 1.9f, 2.05f})
        for (const float down : {-0.6f, 0.4f, 0.8f, 1.1f}) {
            Man ahead = upright(eyes), looks = ahead;
            looks.eyes.q = axis_angle({1, 0, 0}, down);
            const Shape box = ahead.box(Box::Torso);
            for (float y = 0.15f; y < eyes - 0.4f; y += 0.07f) {
                const Vec3 at{0, y, -0.2f};
                const auto of = [&](const Man& m) {
                    const puppet::Links body = m.body();
                    int link = puppet::nearest_link(body, at).link;
                    if (link == puppet::kHead) link = puppet::kTorso;
                    return share(m.box(Box::Torso), tell(Part(link), at, body, m.tall, m.box(Box::Torso)).at);
                };
                CHECK_MSG(std::fabs(of(looks) - share(box, at)) < 0.025f, "eyes at %.2f, looks %.1f down, at %.2f m: %.3f, the game %.3f", eyes, down, y, of(looks), share(box, at));
            }
        }
}

/// Small or tall, a leg is a leg, however far it is folded: each place of him takes what it takes when he stands.
TEST(Place_SmallAndTallAreCountedAlike) {
    for (const float tall : {1.3f, 1.45f, 1.75f, 1.9f}) {
        const Man stands = upright(tall, {}, tall);
        for (float eyes = tall; eyes > 0.4f; eyes -= 0.05f)
            for (int link = 0; link < 3; link++)
                for (const float y : {-0.3f, -0.2f, 0.0f, 0.2f}) {
                    const float now = share_of(upright(eyes, {}, tall), link, skin(y, 0)), upright_too = share_of(stands, link, skin(y, 0));
                    CHECK_MSG(std::fabs(now - upright_too) < 0.02f, "%.2f m tall, link %d at %.1f, eyes at %.2f m: %.3f instead of %.3f", tall, link, y, eyes, now, upright_too);
                }
        // From the neck, of which the tallest has more than others, down to the feet.
        const float neck = share_of(stands, puppet::kTorso, skin(0.2f, 0)), feet = share_of(stands, puppet::kLowerLegs, skin(-0.2f, 0));
        CHECK_MSG(neck > (tall < 1.8f ? 0.78f : 0.65f) && feet < 0.201f, "%.2f m tall: %.3f and %.3f", tall, neck, feet);
    }
}

TEST(Place_AFoldedLegIsALeg) {
    const Man stands = upright(puppet::kStandingEyes);
    std::printf("    eyes   lower legs           upper legs           torso: at -0.3, -0.2, 0, 0.2 m of each\n");
    for (const float eyes : {1.6f, 1.2f, 0.9f, 0.6f, 0.4f}) {
        std::printf("    %.1f m", eyes);
        for (int link = 0; link < 3; link++) {
            for (const float y : {-0.3f, -0.2f, 0.0f, 0.2f}) {
                const float now = share_of(upright(eyes), link, skin(y, 0)), upright_too = share_of(stands, link, skin(y, 0));
                CHECK_MSG(std::fabs(now - upright_too) < 0.015f, "link %d at %.1f, eyes at %.1f m: %.3f instead of %.3f", link, y, eyes, now, upright_too);
                CHECK_MSG(now >= 0.2f - 1e-5f, "link %d at %.1f takes %.3f", link, y, now);  // a hit in the legs always takes something
                std::printf(" %.2f", now);
            }
            std::printf(" ");
        }
        std::printf("\n");
        CHECK(share_of(upright(eyes), puppet::kTorso, skin(0.2f, 0)) > 0.78f);
        CHECK(share_of(upright(eyes), puppet::kLowerLegs, skin(-0.2f, 0)) < 0.201f);
    }
}

TEST(Place_GrowsFromTheFeetToTheNeck) {
    net::Random r(8);
    for (int i = 0; i < 300; i++) {
        // However tall he is, he stands, looks, leans, and whether his feet or the floor of his room are lower.
        Man m = upright(float(r.between(0.3, 2.1)), {}, i % 2 ? puppet::kStandingEyes : float(r.between(puppet::kShortest, puppet::kTallest)));
        m.eyes.q = axis_angle({0, 1, 0}, float(r.between(-3, 3))) * axis_angle({1, 0, 0}, float(r.between(-1, 1.5)));
        m.yaw = float(r.between(-3, 3));
        m.floor = float(r.between(-1, 0));
        const puppet::Links body = m.body();
        float last = 0;
        for (int link = 0; link < 3; link++) {
            // The links of a small one stand one in the other.
            if (link > 0) last += std::min(puppet::open_joints(m.tall)[size_t(link - 1)], 0.0f);
            for (float y = -puppet::kHalfLink; y <= puppet::kHalfLink; y += 0.05f) {
                const float now = height_upright(body, m.tall, link, y);
                CHECK_MSG(now >= last - 1e-4f, "link %d: %.3f after %.3f", link, now, last);
                last = now;
            }
        }
        CHECK_IN_RANGE(last, m.tall - 0.4f, m.tall - 0.29f + 3 * 0.11f);
        for (int link = 0; link < 3; link++) CHECK_IN_RANGE(share_of(m, link, skin(float(r.between(-0.3, 0.3)), float(r.between(0, 6)))), 0.2f - 1e-4f, 0.8f + 1e-4f);
    }
}

TEST(Place_TheSideIsThatOfHisBody) {
    // He looks over his shoulder. The plate on his chest is on his chest.
    for (const float eyes : {1.7f, 1.0f})
        for (const float look : {0.0f, 2.0f, -2.5f}) {
            Man m = upright(eyes);
            m.eyes.q = axis_angle({0, 1, 0}, look);
            const puppet::Links body = m.body();
            const Shape box = m.box(Box::Torso);
            for (int link = 0; link < 3; link++)
                for (const float turn : {-1.2f, 0.0f, 1.2f}) {
                    const auto side = [&](float at) { return inverse(box.frame).point(tell(Part(link), body[size_t(link)].point(skin(0.05f, at)), body, m.tall, box).at).z; };
                    CHECK_MSG(side(turn) > 0 && side(turn + kPi) < 0, "eyes at %.1f, looks %.1f, link %d: %.2f and %.2f", eyes, look, link, side(turn), side(turn + kPi));
                }
        }
}

TEST(Place_TheHeadIsCountedFromTheEyes) {
    // PlayerHitbox: above the eyes the helmet, before them the face, behind them the back of the head.
    for (const float down : {0.0f, 0.6f, 1.5f}) {
        Man m = upright(1.7f);
        m.eyes.q = axis_angle({0, 1, 0}, 1) * axis_angle({1, 0, 0}, down);
        const puppet::Links body = m.body();
        const Pose& head = body[puppet::kHead];
        const auto told = [&](Vec3 on) {
            const Told t = tell(Part::Head, head.point(on), body, m.tall, m.box(Box::Head));
            CHECK(t.box == Box::Head);
            return inverse(m.eyes).point(t.at);
        };
        CHECK(told({0, 0.29f, 0.02f}).y > 0);
        CHECK(told({0, 0.02f, 0.15f}).y < 0 && told({0, 0.02f, 0.15f}).z >= 0);
        CHECK(told({0, 0.02f, -0.15f}).y < 0 && told({0, 0.02f, -0.15f}).z < 0);
    }
}

TEST(Place_AtEveryHeightWhatTheGameGivesHimThere) {
    // The link of his head reaches down to his chest, the head of the game to his chin. Below that is the torso, with the vest that he wears.
    net::Random r(12);
    int heads = 0, throats = 0;
    for (int i = 0; i < 4000; i++) {
        Man m = upright(float(r.between(1.62, 2.05)));
        m.eyes.q = axis_angle({0, 1, 0}, float(r.between(-0.8, 0.8))) * axis_angle({1, 0, 0}, float(r.between(-0.6, 0.9)));
        const puppet::Links body = m.body();
        const Vec3 on = skin(float(r.between(-0.3, 0.3)), float(r.between(0, 6.2))), at = body[puppet::kHead].point(on);
        const float below = m.eyes.p.y - at.y;
        if (std::fabs(below - kHeadBox) < 0.001f) continue;
        const Box box = box_for(Part::Head, at, body);
        CHECK_MSG(box == (below > kHeadBox ? Box::Torso : Box::Head), "%.2f m below his eyes", below);
        const Shape shape = m.box(box);
        const Told told = tell(Part::Head, at, body, m.tall, shape);
        CHECK(told.box == box);
        if (box == Box::Head) {
            heads++;
            continue;
        }
        throats++;
        // As high as he is hit, on the side of him that was hit, and all that a torso can take.
        CHECK_MSG(std::fabs(told.at.y - at.y) < 0.002f, "%.4f m too high", told.at.y - at.y);
        CHECK((inverse(shape.frame).point(told.at).z >= 0) == (on.z >= 0));
        CHECK_MSG(std::fabs(share(shape, told.at) - share(shape, at)) < 0.002f && (below > kHeadBox + kTorsoBox || std::fabs(share(shape, told.at) - 0.8f) < 1e-4f), "%.3f, the game %.3f", share(shape, told.at), share(shape, at));
    }
    CHECK(heads > 1000 && throats > 500);
    // Who sits on the ground has a throat too, and it takes the same.
    for (const float eyes : {1.2f, 0.9f, 0.6f}) {
        const Man m = upright(eyes);
        const puppet::Links body = m.body();
        const Vec3 at = body[puppet::kHead].point({0, -0.2f, 0.15f});
        CHECK(box_for(Part::Head, at, body) == Box::Torso);
        CHECK_MSG(std::fabs(share(m.box(Box::Torso), tell(Part::Head, at, body, m.tall, m.box(Box::Torso)).at) - 0.8f) < 0.005f, "eyes at %.1f", eyes);
    }
}

TEST(Place_AHandIsWhereItIs) {
    const Man m = upright(1);
    const Vec3 at{0.3f, 0.8f, 0.4f};
    const Told left = tell(Part::LeftHand, at, m.body(), m.tall, {}), right = tell(Part::RightHand, at, m.body(), m.tall, {});
    CHECK(box_for(Part::LeftHand, at, m.body()) == Box::LeftHand && box_for(Part::RightHand, at, m.body()) == Box::RightHand);
    CHECK(left.box == Box::LeftHand && right.box == Box::RightHand && left.at == at && right.at == at);
}

TEST(Place_SwayingLegsAreLegs) {
    // He has just stopped running: the lower links are still on their way.
    Man m = upright(1.7f);
    puppet::Links body = m.body();
    puppet::Swing swing;
    swing.apply(body, 1 / 72.0f);
    for (int i = 0; i < 40; i++) {
        m.eyes.p.x += 0.06f;
        body = m.body();
        swing.apply(body, 1 / 72.0f);
    }
    CHECK(angle_between(body[0].q, m.body()[0].q) > 0.1f);
    const Shape box = m.box(Box::Torso);
    for (int link = 0; link < 3; link++)
        for (const float y : {-0.2f, 0.0f, 0.2f}) {
            const Vec3 on = skin(y, 0.5f);
            const float swaying = share(box, tell(Part(link), body[size_t(link)].point(on), body, m.tall, box).at);
            CHECK_MSG(std::fabs(swaying - share_of(m, link, on)) < 0.005f, "link %d: %.3f", link, swaying);
        }
}
