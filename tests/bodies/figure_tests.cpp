// The figure as geometry: how a body stands, bends, swings and looks in the mirror.
#include "game/puppet/measured.hpp"
#include "helpers.hpp"

namespace coop::puppet {

namespace {

/// A player who stands on the ground at `feet`, with his eyes `height` above it.
Stance stance(float height, Quat head = {}, float yaw = 0, float feet = 0, float tall = kStandingEyes) {
    return {{{0.4f, feet + height, -1.3f}, head}, feet, yaw, tall};
}
constexpr float kPeople[] = {1.3f, 1.45f, 1.6f, 1.75f, 1.9f};  // how tall they are
/// So much lower his eyes are when he holds his head like that: 14 cm below them and 9 behind them is his neck, and that stays where it is.
float nods(Quat head) { return 0.14f - (head * Vec3{0, 0.14f, 0.09f}).y; }

float lowest_joint(const Links& links, int up_to = kTorso) {
    float y = 1e9f;
    for (int i = 0; i <= up_to; i++) y = std::min({y, upper_joint(links[size_t(i)]).y, lower_joint(links[size_t(i)]).y});
    return y;
}

float most_moved(const Links& a, const Links& b) {
    float most = 0;
    for (size_t i = 0; i < a.size(); i++) most = std::max({most, distance(upper_joint(a[i]), upper_joint(b[i])), distance(lower_joint(a[i]), lower_joint(b[i]))});
    return most;
}

}  // namespace

TEST(Figure_FoldCurvesAreThoseOfTheMirror) {
    CHECK(std::fabs(fold(kLowerLegs, 1.15f) - 72) < 1e-3f);
    CHECK(std::fabs(fold(kUpperLegs, 0.78f) - 75) < 1e-3f);
    CHECK(std::fabs(fold(kTorso, 0.6f) - 49) < 1e-3f);
    CHECK_EQ(fold(kLowerLegs, 0), 90.0f);
    CHECK_EQ(fold(kUpperLegs, -1), 88.0f);
    CHECK_EQ(fold(kTorso, 2), 0.0f);
    CHECK_EQ(fold(kLowerLegs, std::nanf("")), 90.0f);
    for (int link : {kLowerLegs, kUpperLegs, kTorso})
        for (float height = 0.3f; height < 1.5f; height += 0.05f)
            CHECK_MSG(fold(link, height) >= fold(link, height + 0.05f) - 1, "link %d at %.2f", link, height);
}

// The numbers come from the game's own figure on the kit page (PlayerMirrorBody, bending Upright), worked out
// independently of this code for the last mod, which had them on the headset.
TEST(Figure_BendsLikeTheGamesOwn) {
    struct Case {
        const char* name;
        Quat head;
        float yaw;  // of the head, degrees: the torso has caught up
        Quat rotation[4];
        Vec3 place[4];
    };
    const Quat none{};
    const Case cases[] = {
        {"straight", none, 0, {none, none, none, none}, {{0, 0.3f, 0}, {0, 0.7f, 0}, {0, 1.1f, 0}, {0, 1.5f, 0}}},
        {"turned 50", {0, 0.422618f, 0, 0.906308f}, 50,
         {{0, 0.422618f, 0, 0.906308f}, {0, 0.422618f, 0, 0.906308f}, {0, 0.422618f, 0, 0.906308f}, {0, 0.422618f, 0, 0.906308f}},
         {{0, 0.3f, 0}, {0, 0.7f, 0}, {0, 1.1f, 0}, {0, 1.5f, 0}}},
        {"40 down", {0.342020f, 0, 0, 0.939693f}, 0,
         {none, none, {0.087156f, 0, 0, 0.996195f}, {0.342020f, 0, 0, 0.939693f}},
         {{0, 0.3f, 0}, {0, 0.7f, 0}, {0, 1.096962f, 0.034730f}, {0, 1.447132f, 0.198017f}}},
        {"30 tilted", {0, 0, 0.258819f, 0.965926f}, 0,
         {none, none, {0, 0, 0.065403f, 0.997859f}, {0, 0, 0.258819f, 0.965926f}},
         {{0, 0.3f, 0}, {0, 0.7f, 0}, {-0.026105f, 1.098289f, 0}, {-0.152210f, 1.469783f, 0}}},
        {"turned 30, 15 down, 35 tilted", {0.197406f, 0.206816f, 0.255755f, 0.923497f}, 30,
         {{0, 0.258819f, 0, 0.965926f}, {0, 0.258819f, 0, 0.965926f}, {0.050210f, 0.248288f, 0.065051f, 0.965195f},
          {0.197406f, 0.206816f, 0.255755f, 0.923497f}},
         {{0, 0.3f, 0}, {0, 0.7f, 0}, {-0.020128f, 1.097299f, 0.025845f}, {-0.118401f, 1.452846f, 0.145770f}}},
    };
    for (const Case& c : cases) {
        // Nothing folds: the joints are stretched by the same amount each when his neck is higher than upright, the rest is the shape.
        const Stance s = stance(kStandingEyes, c.head, c.yaw * kDegToRad);
        const Links links = body_links(s);
        const float stretch = distance(upper_joint(links[1]), lower_joint(links[2]));
        CHECK_MSG(stretch < 0.1f, "%s: %.3f", c.name, stretch);
        for (size_t i = 0; i < 4; i++) {
            CHECK_MSG(near(links[i].q, c.rotation[i], 0.02f), "%s, link %d: %.3f degrees", c.name, int(i), small_degrees(links[i].q, c.rotation[i]));
            if (i == 0) continue;
            const Vec3 step = links[i].p - links[i - 1].p - kY * stretch, wanted = c.place[i] - c.place[i - 1];
            CHECK_MSG(near(step, wanted, 1e-4f), "%s, link %d: (%.5f %.5f %.5f)", c.name, int(i), step.x, step.y, step.z);
        }
    }
}

TEST(Figure_HeadIsExactlyWhereItIs) {
    Random random{1};
    for (int i = 0; i < 2000; i++) {
        Stance s = stance(between(random, 0.1f, 2.2f), look(between(random, -180, 180), between(random, -80, 85), between(random, -40, 40)),
                          between(random, -4, 4), between(random, -5, 5));
        const Links links = body_links(s);
        CHECK(near(links[kHead].point(kEyes), s.eyes.p, 2e-5f));
        CHECK(near(links[kHead].q, s.eyes.q, 0.01f));
    }
}

/// He stands, crouches or lies there, and looks up or down or at his feet.
TEST(Figure_StandsOnTheGround) {
    for (float tall : kPeople)
        for (float height = 0.3f; height <= tall; height += 0.02f)
            for (float down = -60; down <= 90; down += 10)
                for (float feet : {0.0f, 3.5f}) {
                    const Links links = body_links(stance(height - nods(look(0, down)), look(0, down), 0.7f, feet, tall));
                    const float end = lower_joint(links[kLowerLegs]).y - feet;
                    CHECK_MSG(lowest_joint(links) >= feet + 0.1f - 5e-4f, "%.2f tall, eyes at %.2f, %.0f down: %.3f above the ground", tall, height, down, lowest_joint(links) - feet);
                    CHECK_MSG(end <= 0.1f + 1e-4f, "%.2f tall, eyes at %.2f, %.0f down: floats at %.3f", tall, height, down, end);
                    for (int i = kLowerLegs; i < kTorso; i++) {
                        const float gap = distance(upper_joint(links[size_t(i)]), lower_joint(links[size_t(i) + 1])), open = open_joints(tall)[size_t(i)];
                        CHECK_MSG(gap <= std::fabs(open) + 0.1f + 1e-4f, "%.2f tall, eyes at %.2f, %.0f down: joint %d is %.3f apart", tall, height, down, i, gap);
                    }
                }
}

// ---- how tall he is

namespace {

/// The rule as it is for somebody who is as tall as the figure and has not lifted his headset, written down for itself.
Links as_tall_as_the_figure(const Stance& s) {
    Links links;
    links[kHead].q = normalized(s.eyes.q);
    links[kHead].p = s.eyes.p - links[kHead].q * kEyes;
    const Vec3 neck = lower_joint(links[kHead]);
    const float height = neck.y - s.feet + kHalfLink;
    const Quat facing = axis_angle(kY, s.yaw);
    for (int i = kLowerLegs; i <= kTorso; i++) links[size_t(i)].q = normalized(facing * axis_angle(kX, fold(i, height) * kDegToRad));
    links[kTorso].q = slerp(links[kTorso].q, links[kHead].q, 0.25f);
    float reach = kLowestLink - kHalfLink;
    for (int i = kLowerLegs; i <= kTorso; i++) reach += (links[size_t(i)].q * kY).y * 2 * kHalfLink;
    const float missing = neck.y - s.feet - reach, gap = clamp(missing / 3, 0.0f, 0.1f);
    Vec3 joint = neck + kY * std::max(-missing, 0.0f);
    for (int i = kTorso; i >= kLowerLegs; i--) {
        Pose& link = links[size_t(i)];
        joint.y -= gap;
        link.p = joint - link.q * (kY * kHalfLink);
        joint = lower_joint(link);
    }
    return links;
}

/// Along his links and joints, from the upper end of his chest to the lower one of his legs.
float body_of(const Links& links) {
    float way = 2 * kHalfLink;
    for (int i = kUpperLegs; i >= kLowerLegs; i--) way += distance(lower_joint(links[size_t(i + 1)]), lower_joint(links[size_t(i)]));
    return way;
}
float neck_of(const Links& links) { return std::max(lower_joint(links[kHead]).y - upper_joint(links[kTorso]).y, 0.0f); }
/// From his neck to his lower end.
float length_of(const Links& links) { return neck_of(links) + body_of(links); }

float bent(const Pose& link) { return std::acos(clamp((link.q * kY).y, -1.0f, 1.0f)) * kRadToDeg; }

}  // namespace

TEST(Tall_IsWhatHeHasSetInTheGame) {
    CHECK_EQ(how_tall(false, 1.6f), kStandingEyes);
    CHECK_EQ(how_tall(false, 1.6249f), 1.62f);
    CHECK_EQ(how_tall(false, 1.4551f), 1.46f);
    for (int cm = 130; cm <= 190; cm++) CHECK_EQ(how_tall(false, float(cm) / 100), float(cm) / 100);
    for (float low : {0.5f, 1.1f, 1.29f}) CHECK_EQ(how_tall(false, low), kShortest);
    for (float high : {1.92f, 2.1f, 2.5f}) CHECK_EQ(how_tall(false, high), kTallest);
    // The game lifts who plays sitting until his eyes are there.
    for (float any : {1.1f, 1.6f, 1.9f, 0.0f}) CHECK_EQ(how_tall(true, any), kStandingEyes);
    // Before the game has said anything it is 0.
    for (float nonsense : {0.0f, 0.49f, 2.51f, -1.6f, 160.0f, INFINITY, -INFINITY, std::nanf("")}) CHECK_EQ(how_tall(false, nonsense), kStandingEyes);
}

/// The game takes his height when he presses a button, and he looks at that button. How far he had nodded is known as long as this height is set, in every
/// scene; and nobody takes something else for that moment.
TEST(Tall_IsTakenWhileHeLooksAtTheButton) {
    const auto head = [](float height, float down) { return Pose{{0.1f, height, -0.2f}, look(-30, down)}; };
    for (const float down : {31.0f, 0.0f, -15.0f}) {
        const float now = nods(look(0, down)), then = 1.7f - now;  // he is 1.70 m tall
        Measured measured;
        // The start screen: what the game believes of everybody, by chance as high as his eyes; then what the save says, while he looks at the button for that.
        for (int i = 0; i < 10; i++) CHECK_EQ(measured.follow(1.6f, head(1.6f, 40), 1), 0.0f);
        for (int i = 0; i < 10; i++) CHECK_EQ(measured.follow(1.55f, head(1.62f, 36), 1), 0.0f);
        // "Continue". Until the end of that frame his head goes on by some millimetres.
        float off = std::fabs(measured.follow(then, head(then + 0.004f, down), 1) - now);
        for (int i = 0; i < 100; i++) off = std::max(off, std::fabs(measured.follow(then, head(then + 0.01f * float(i % 7), float(i)), 1) - now));
        CHECK_MSG(off < 1e-5f, "looks %.0f down: %.1f cm beside what he has nodded", down, off * 100);
        // The next scenes have settings of their own, which begin as everybody's and are read from the save a moment later, a little rounded perhaps.
        for (u32 scene = 2; scene < 5; scene++) {
            CHECK_EQ(measured.follow(1.6f, head(1.6f, 60), scene), 0.0f);
            CHECK(std::fabs(measured.follow(then + 0.0001f * float(int(scene) - 3), head(then - 0.002f, 70), scene) - now) < 1e-5f);
        }
        CHECK_EQ(how_tall(false, then, measured.follow(then, head(1.7f, 0), 4)), 1.7f);
        // Sitting he is lifted by what was missing to the figure's height, and holds his head up after that.
        CHECK_EQ(how_tall(true, 1.1f, 0.05f), 1.65f);
        // At a terminal, looking ahead.
        CHECK(std::fabs(measured.follow(1.71f, head(1.71f, 0), 4)) < 1e-5f);
        // Somebody else's save, and nonsense.
        CHECK_EQ(measured.follow(1.5f, head(1.7f, 50), 4), 0.0f);
        CHECK_EQ(measured.follow(1.45f, {{0, 1.45f, 0}, {std::nanf(""), 0, 0, 1}}, 4), 0.0f);
        CHECK_EQ(measured.follow(std::nanf(""), head(1.7f, 50), 4), 0.0f);
    }
}

/// Small or tall: with his eyes where he has set them he stands upright, and his feet are on the ground.
TEST(Tall_StandsUprightAtHisOwnHeight) {
    for (float tall : kPeople)
        for (float feet : {0.0f, 3.5f}) {
            const Links links = body_links(stance(tall, look(40), 40 * kDegToRad, feet, tall));
            for (int i = 0; i < kLinks; i++) CHECK_MSG(bent(links[size_t(i)]) < 0.1f, "%.2f tall: link %d is bent by %.1f degrees", tall, i, bent(links[size_t(i)]));
            CHECK_MSG(std::fabs(lower_joint(links[kLowerLegs]).y - feet - 0.1f) < 1e-4f, "%.2f tall: his lower end is at %.3f m", tall, lower_joint(links[kLowerLegs]).y - feet);
            CHECK_MSG(std::fabs(length_of(links) - (tall - 0.4f)) < 1e-4f, "%.2f tall: %.3f m from his neck to his feet", tall, length_of(links));
            // Collar, belt and vest are where the game has them below his eyes. It is his legs that are longer or shorter.
            const float neck = lower_joint(links[kHead]).y - upper_joint(links[kTorso]).y, waist = lower_joint(links[kTorso]).y - upper_joint(links[kUpperLegs]).y,
                        knee = lower_joint(links[kUpperLegs]).y - upper_joint(links[kLowerLegs]).y;
            CHECK_MSG(std::fabs(neck - std::max(tall - 1.8f, 0.0f)) < 1e-4f && std::fabs(waist - knee) < 1e-4f, "%.2f tall: neck %.3f, waist %.3f, knee %.3f", tall, neck, waist, knee);
        }
}

/// He lifts the headset, or jumps, and looks ahead meanwhile or at himself, for that is how he would see it: he is as long as before, and his feet leave
/// the ground at once.
TEST(Tall_LiftedHeGetsNoLonger) {
    for (float tall : kPeople)
        for (float down : {-30.0f, 0.0f, 30.0f, 55.0f, 70.0f, 90.0f}) {
            const Quat head = look(20, down, 10);
            const Links stands = body_links(stance(tall - nods(head), head, 0.3f, 0, tall));
            CHECK_MSG(std::fabs(lower_joint(stands[kLowerLegs]).y - 0.1f) < 1e-4f, "%.2f tall, looks %.0f down: his lower end is at %.3f m", tall, down, lower_joint(stands[kLowerLegs]).y);
            for (float more : {0.01f, 0.1f, 0.3f, 0.8f}) {
                const Links lifted = body_links(stance(tall - nods(head) + more, head, 0.3f, 0, tall));
                for (size_t i = 0; i < kLinks; i++)
                    CHECK_MSG(near(lifted[i].p, stands[i].p + kY * more, 1e-5f) && near(lifted[i].q, stands[i].q, 0.01f), "%.2f tall, looks %.0f down, lifted by %.2f m: link %d is %.1f cm too low", tall, down, more, int(i),
                              (stands[i].p.y + more - lifted[i].p.y) * 100);
            }
        }
}

/// Lower than that he bends, from his own height on, and is never longer than when he stands. (Where he kneels low the curves of the game leave
/// one and a half centimetres to the joints, for everybody.)
TEST(Tall_BendsFromHisOwnHeightOn) {
    for (float tall : kPeople) {
        for (float down : {-30.0f, 0.0f, 30.0f, 60.0f}) {
            const float stands = length_of(body_links(stance(tall, look(0, down), 0, 0, tall)));
            for (float height = tall; height > 0.1f; height -= 0.01f) {
                const float now = length_of(body_links(stance(height, look(0, down), 0, 0, tall)));
                CHECK_MSG(now < stands + 0.016f, "%.2f tall, eyes at %.2f, %.0f down: %.3f m long, and %.3f when he stands", tall, height, down, now, stands);
            }
        }
        const Links lower = body_links(stance(tall - 0.15f, {}, 0, 0, tall));
        CHECK_MSG(bent(lower[kLowerLegs]) > 35, "%.2f tall, 15 cm lower: his lower legs are bent by %.0f degrees", tall, bent(lower[kLowerLegs]));
        const float stands = body_of(body_links(stance(tall, {}, 0, 0, tall)));
        CHECK_MSG(std::fabs(body_of(lower) - stands) < 1e-3f, "%.2f tall, 15 cm lower: %.3f m long and not %.3f", tall, body_of(lower), stands);
    }
}

TEST(Tall_AsTallAsTheFigureHeIsToTheBitTheFigure) {
    Random random{21};
    int compared = 0;
    for (int i = 0; i < 20000; i++) {
        const Stance s = stance(between(random, -0.2f, 1.6f), look(between(random, -180, 180), between(random, -80, 90), between(random, -40, 40)), between(random, -4, 4), between(random, -30, 30));
        if (s.eyes.p.y + nods(s.eyes.q) - s.feet > kStandingEyes) continue;  // he looks down and has lifted his headset
        CHECK(body_links(s) == as_tall_as_the_figure(s));
        compared++;
    }
    CHECK(compared > 18000);
    CHECK(body_links(stance(kStandingEyes)) == as_tall_as_the_figure(stance(kStandingEyes)));
}

/// From lying to a headset held up, millimetre by millimetre.
TEST(Tall_NeverJumpsOnTheWayUp) {
    for (float tall : kPeople) {
        float worst = 0, at = 0;
        for (float down : {-40.0f, 0.0f, 40.0f, 75.0f}) {
            Links before = body_links(stance(0.1f, look(0, down), 0, 0, tall));
            for (int mm = 101; mm < int(tall * 1000) + 500; mm++) {
                const Links now = body_links(stance(float(mm) / 1000, look(0, down), 0, 0, tall));
                if (const float moved = most_moved(before, now); moved > worst) worst = moved, at = float(mm) / 1000;
                before = now;
            }
        }
        std::printf("    %.2f m tall: at most %.1f mm for one, with his eyes at %.2f m\n", tall, worst * 1000, at);
        CHECK_MSG(worst < 0.007f, "%.2f tall, eyes at %.2f: a millimetre moves a joint by %.1f mm", tall, at, worst * 1000);
    }
}

/// He calibrates himself in the middle of the game.
TEST(Tall_GrowsWithinAMomentAndWithoutAJerk) {
    constexpr float kFrame = 1.0f / 72;
    Growing growing;
    CHECK_EQ(growing.follow(1.5f, kFrame, false), 1.5f);  // whoever comes is as tall as he is
    for (float tall : {1.8f, 1.31f}) {
        const Links links = body_links(stance(1.7f, {}, 0, 0, growing.follow(tall, 0, false)));
        Links before = links;
        float seconds = 0;
        for (float now = 0; now != tall; seconds += kFrame) {
            now = growing.follow(tall, kFrame, false);
            const Links next = body_links(stance(1.7f, {}, 0, 0, now));
            CHECK_MSG(most_moved(before, next) < 0.03f, "%.1f mm in one frame", most_moved(before, next) * 1000);
            before = next;
            REQUIRE(seconds < 2);
        }
        CHECK_IN_RANGE(seconds, 0.2f, 1.1f);  // from one end to the other
        CHECK(before == body_links(stance(1.7f, {}, 0, 0, tall)));
    }
    CHECK_EQ(growing.follow(1.9f, kFrame, true), 1.9f);  // he was somewhere else
    CHECK_EQ(growing.follow(1.9f, 0, false), 1.9f);
}

TEST(Figure_KneelsLikeTheMirrorsFigure) {
    for (float height : {1.45f, 1.3f, 1.1f, 0.9f, 0.8f, 0.6f}) {
        const Links links = body_links(stance(height, look(35), 35 * kDegToRad));
        for (int i = kLowerLegs; i <= kUpperLegs; i++) {
            const Vec3 up = links[size_t(i)].q * kY;
            const float bent = std::atan2(std::sqrt(up.x * up.x + up.z * up.z), up.y) * kRadToDeg;
            CHECK_MSG(std::fabs(bent - fold(i, height - 0.1f)) < 0.1f, "eyes at %.2f, link %d: %.1f", height, i, bent);
            if (bent > 1) CHECK(dot(normalized(Vec3{up.x, 0, up.z}), look(35) * kZ) > 0.999f);  // forward
        }
        // The curves were drawn for this: hardly anything is left for the joints.
        for (size_t i = 0; i < 3; i++) {
            const float gap = distance(upper_joint(links[i]), lower_joint(links[i + 1]));
            if (height > 0.7f) CHECK_MSG(gap < 0.05f, "eyes at %.2f, joint %d: %.3f", height, int(i), gap);
        }
    }
}

TEST(Figure_JumpLiftsAllOfIt) {
    const Quat head = look(20, 25, 5);
    Stance ground = stance(1.62f, head, 0.3f), air = ground;
    air.eyes.p.y += 0.4f;
    air.feet += 0.4f;
    const Links a = body_links(ground), b = body_links(air);
    for (size_t i = 0; i < 4; i++) CHECK(near(a[i].p + kY * 0.4f, b[i].p, 1e-5f));
}

TEST(Figure_FollowsWithoutJumps) {
    Random random{2};
    float worst = 0;
    for (int i = 0; i < 4000; i++) {
        const float yaw = between(random, -180, 180);
        Stance a = stance(between(random, 0.3f, 2.1f), look(yaw + between(random, -80, 80), between(random, -50, 75), between(random, -30, 30)), yaw * kDegToRad, 0, between(random, kShortest, kTallest));
        Stance b = a;
        b.eyes.p += any_point(random, 0.0005f);
        b.eyes.q = normalized(b.eyes.q * turn(any_point(random, 1), 0.1f));
        worst = std::max(worst, most_moved(body_links(a), body_links(b)));
    }
    CHECK_MSG(worst < 0.006f, "half a millimetre and a tenth of a degree moved a joint by %.1f mm", worst * 1000);
}

TEST(Figure_NearestLinkAndSkin) {
    const Links links = standing_links();
    CHECK_EQ(nearest_link(links, {0.12f, 1.52f, 0}).link, int(kHead));
    CHECK(std::fabs(nearest_link(links, {0.12f, 1.52f, 0}).distance - (0.12f - kLinkRadius)) < 1e-5f);
    CHECK_EQ(nearest_link(links, {0, 0.84f, 0.1f}).link, int(kUpperLegs));
    CHECK_EQ(nearest_link(links, {0, 0.95f, 0.1f}).link, int(kTorso));
    CHECK(nearest_link(links, {2, 1, 0}).distance > 1.5f);
    Links bent = links;
    bent[kHead].q = turn(kX, 90);  // its axis lies along +z
    CHECK_EQ(nearest_link(bent, {0, 1.5f, 0.14f}).link, int(kHead));

    Random random{3};
    for (int i = 0; i < 1000; i++) {
        const Vec3 point = Vec3{0, 0.9f, 0} + any_point(random, 1.2f), skin = nearest_skin(bent, point);
        const Nearest nearest = nearest_link(bent, point);
        CHECK(std::fabs(distance_to_link(bent[size_t(nearest.link)], skin)) < 1e-4f);
        CHECK(std::fabs(distance(point, skin) - std::fabs(nearest.distance)) < 1e-4f);
    }
}

// ---- Swing

namespace {

/// Walks along `path` (position at a time) and returns how far the lower end is off, largest and last.
struct Walk {
    float most = 0, last = 0, most_angle = 0;
    Links links{};
};
template <class Path>
Walk walk(Path&& path, float seconds, float fps, bool jump_at_start = true) {
    Swing swing;
    Walk result;
    const int frames = int(seconds * fps);
    for (int i = 0; i <= frames; i++) {
        const float t = float(i) / fps;
        Stance s = stance(1.6f);
        s.eyes.p += path(t);
        s.feet += path(t).y;
        const Links still = body_links(s);
        Links links = still;
        swing.apply(links, i == 0 ? 0 : 1 / fps, i == 0 && jump_at_start);
        CHECK(links[kTorso] == still[kTorso] && links[kHead] == still[kHead]);
        CHECK(near(upper_joint(links[kUpperLegs]), upper_joint(still[kUpperLegs]), 1e-4f));
        CHECK(near(upper_joint(links[kLowerLegs]) - lower_joint(links[kUpperLegs]), upper_joint(still[kLowerLegs]) - lower_joint(still[kUpperLegs]), 1e-4f));
        result.last = distance(lower_joint(links[kLowerLegs]), lower_joint(still[kLowerLegs]));
        result.most = std::max(result.most, result.last);
        for (int link : {kLowerLegs, kUpperLegs}) result.most_angle = std::max(result.most_angle, degrees_between(links[size_t(link)].q, still[size_t(link)].q));
        result.links = links;
    }
    return result;
}

Vec3 start_walking(float t) {  // up to 1.5 m/s within 0.4 s
    const float a = 1.5f / 0.4f;
    return kZ * (t < 0.4f ? a * t * t / 2 : a * 0.08f + 1.5f * (t - 0.4f));
}

}  // namespace

TEST(Swing_StandingStillIsStill) {
    const Walk w = walk([](float) { return Vec3{}; }, 3, 72);
    CHECK_MSG(w.most < 1e-4f, "%.4f", w.most);
    // The head of somebody who only looks around moves all the time.
    const Walk sway = walk([](float t) { return Vec3{0.02f * std::sin(t * 2), 0, 0.015f * std::sin(t * 1.3f)}; }, 10, 72);
    CHECK_MSG(sway.most < 0.02f, "%.4f", sway.most);
}

TEST(Swing_TrailsBehindAndSettles) {
    const Walk start = walk(start_walking, 0.35f, 72);
    CHECK_IN_RANGE(start.most, 0.03f, 0.25f);
    CHECK(lower_joint(start.links[kLowerLegs]).z < upper_joint(start.links[kUpperLegs]).z - 0.02f);  // behind him
    const Walk going = walk(start_walking, 6, 72);
    CHECK_MSG(going.last < 0.07f, "after six seconds at the same speed the feet are %.3f m off", going.last);
    const auto stop = [](float t) { return t < 2 ? start_walking(t) : start_walking(2); };
    const Walk stopped = walk(stop, 2.2f, 72), later = walk(stop, 6, 72);
    CHECK_IN_RANGE(stopped.most, 0.03f, 0.35f);
    CHECK_MSG(later.last < 0.003f, "%.4f", later.last);
}

TEST(Swing_LooksTheSameAtEveryFrameRate) {
    const Walk slow = walk(start_walking, 1.5f, 36), usual = walk(start_walking, 1.5f, 72), fast = walk(start_walking, 1.5f, 120);
    CHECK_MSG(std::fabs(slow.most - usual.most) < 0.02f && std::fabs(fast.most - usual.most) < 0.02f, "%.3f %.3f %.3f", slow.most, usual.most, fast.most);
}

TEST(Swing_SurvivesEverything) {
    // Dash, explosion, a frame that takes a tenth of a second, a jump that nobody has announced.
    Random random{4};
    Vec3 at;
    float next = 0;
    const Walk w = walk([&](float t) {
        if (t >= next) next = t + 0.1f, at += any_point(random, 3);
        return at;
    }, 20, 72);
    CHECK_MSG(w.most_angle < 60, "%.1f degrees", w.most_angle);
    CHECK(finite(w.links[kLowerLegs]) && finite(w.links[kUpperLegs]));
    const Walk hitch = walk(start_walking, 2, 9);
    CHECK_MSG(hitch.most_angle < 60 && finite(hitch.links[kLowerLegs]), "%.1f degrees", hitch.most_angle);
}

TEST(Swing_JumpHasNoPast) {
    Swing swing;
    Links links = standing_links();
    swing.apply(links, 0.014f);
    for (Pose& p : links) p.p += Vec3{50, 3, -20};
    const Links there = links;
    swing.apply(links, 0.014f, true);
    CHECK(links == there);
    swing.apply(links, 0.014f);
    for (size_t i = 0; i < 4; i++) CHECK(near(links[i].p, there[i].p, 1e-3f));
}

// ---- out of a tube

namespace {

/// Whoever stands hangs in a tube with his eyes 0.2 metres below its opening.
struct Birth {
    Pose exit{{3, 2.5f, -4}, look(130)};
    float tall;
    Links hangs;
    Pose wrists[2], limp[2];

    explicit Birth(float height = 1.6f, Quat head = {}, float tall = kStandingEyes, float eyes_below = kEyesBelow) : tall(tall) {
        const Stance s{{exit.p - kY * eyes_below, exit.q * head}, exit.p.y - eyes_below - height, 130 * kDegToRad, tall};
        hangs = body_links(s);
        for (int h = 0; h < 2; h++) {
            wrists[h] = {s.eyes.p + exit.q * Vec3{h ? 0.3f : -0.3f, -0.5f, 0.3f}, exit.q};
            limp[h] = {exit.p - kY * kEyesBelow + exit.q * Vec3{h ? 0.25f : -0.25f, -0.75f, 0.05f}, exit.q};
        }
    }
    Pose hand(int h, float out) const { return let_out(wrists[h], limp[h], exit, out, tall); }
    float below(Vec3 at) const { return exit.p.y - at.y; }
    float beside(Vec3 at) const { return length(Vec3{at.x - exit.p.x, 0, at.z - exit.p.z}); }
};

}  // namespace

/// Where the middles of the links of an enemy are, below the opening, at some moments of the two seconds in which the game lets him out:
/// taken down in the lab.
TEST(Tube_LetsHimOutAsTheGameLetsAnEnemyOut) {
    struct Then {
        float out, below[kLinks];
    };
    constexpr Then kEnemy[] = {{0.01f, {-0.29f, -0.30f, -0.30f, -0.30f}}, {0.12f, {-0.09f, -0.30f, -0.30f, -0.30f}}, {0.26f, {0.16f, -0.24f, -0.30f, -0.30f}},
                               {0.40f, {0.59f, 0.01f, -0.30f, -0.30f}},   {0.51f, {0.75f, 0.21f, -0.19f, -0.30f}},   {0.62f, {0.90f, 0.56f, 0.01f, -0.30f}},
                               {0.73f, {1.08f, 0.69f, 0.21f, -0.19f}},    {0.84f, {1.31f, 0.92f, 0.52f, 0.01f}},      {0.95f, {1.48f, 1.09f, 0.69f, 0.21f}}};
    const Birth birth;
    for (const Then& then : kEnemy) {
        const Links links = let_out(birth.hangs, birth.exit, then.out, birth.tall, 5);
        for (int i = 0; i < kLinks; i++) {
            const float below = birth.below(links[size_t(i)].p);
            // What has come hangs from a joint of the physics there, which gives by some centimetres.
            const float give = then.below[i] > 0.3f ? 0.2f : 0.03f;
            CHECK_MSG(std::fabs(below - then.below[i]) < give, "%.2f of him are out: link %d is %.2f m below the opening instead of %.2f", then.out, i, below, then.below[i]);
        }
    }
    // The legs are kicked aside, one more than the other, and hang straight before his head comes.
    float most[kLinks] = {}, last[kLinks] = {};
    for (int step = 0; step <= 200; step++) {
        const Links links = let_out(birth.hangs, birth.exit, float(step) / 200, birth.tall, 5);
        for (int i = 0; i < kLinks; i++) {
            const float tilt = degrees_between(links[size_t(i)].q, birth.hangs[size_t(i)].q);
            most[i] = std::max(most[i], birth.below(links[size_t(i)].p) > kInTheOpening ? tilt : 0);
            if (step == 190) last[i] = tilt;
        }
    }
    CHECK_MSG(most[kLowerLegs] > 35 && most[kLowerLegs] < 70 && most[kUpperLegs] > 10 && most[kUpperLegs] < 30, "%.0f and %.0f degrees", most[kLowerLegs], most[kUpperLegs]);
    CHECK_MSG(last[kLowerLegs] < 10 && last[kUpperLegs] < 10, "%.0f and %.0f degrees at the end", last[kLowerLegs], last[kUpperLegs]);
}

TEST(Tube_NothingOfHimIsSeenAboveOrBesideIt) {
    Random random{7};
    for (int i = 0; i < 3000; i++) {
        const Birth birth(between(random, 0.8f, 1.95f), look(between(random, -60, 60), between(random, -60, 80), between(random, -20, 20)), between(random, kShortest, kTallest));
        const float out = i % 10 ? between(random, 0, 1) : 0;
        const Links links = let_out(birth.hangs, birth.exit, out, birth.tall, random.next());
        for (const Pose& link : links) {
            const float below = birth.below(link.p);
            CHECK_MSG(below >= -kInTheOpening - 0.001f, "a link sticks out by %.2f m at the top", -below);
            // He comes through the opening, however he crouches and wherever he looks.
            if (below < 0) CHECK_MSG(birth.beside(link.p) < 0.1f, "%.2f m beside the middle of the tube", birth.beside(link.p));
            if (out == 0) CHECK_MSG(below <= -kLinkCore - kLinkRadius + 0.001f, "he is seen before he comes: %.2f", below);
        }
        for (int h = 0; h < 2; h++) {
            const Pose hand = birth.hand(h, out);
            CHECK(birth.below(hand.p) >= -kInTheOpening - 0.001f);
            if (birth.below(hand.p) < 0) CHECK_MSG(birth.beside(hand.p) < 0.01f, "a hand is %.2f m beside the middle of the tube", birth.beside(hand.p));
        }
    }
}

TEST(Tube_EndsWhereHeIsAndNeverJumps) {
    Random random{8};
    for (int i = 0; i < 300; i++) {
        const Birth birth(between(random, 0.8f, 1.95f), look(between(random, -60, 60), between(random, -60, 80), between(random, -20, 20)), between(random, kShortest, kTallest));
        const u64 seed = random.next();
        CHECK(let_out(birth.hangs, birth.exit, 1, birth.tall, seed) == birth.hangs && birth.hand(0, 1) == birth.wrists[0]);
        // In 0.8 seconds, at 72 frames.
        constexpr int kFrames = 58;
        Links before = let_out(birth.hangs, birth.exit, 0, birth.tall, seed);
        Pose hand_before = birth.hand(1, 0);
        for (int f = 1; f <= kFrames; f++) {
            const float out = float(f) / kFrames;
            const Links links = let_out(birth.hangs, birth.exit, out, birth.tall, seed);
            const Pose hand = birth.hand(1, out);
            // Who is longer comes faster.
            CHECK_MSG(most_moved(before, links) < (birth.tall > kStandingEyes ? 0.16f : 0.13f), "%.2f m tall, %.2f of him are out, and a joint moves by %.0f mm in one frame", birth.tall, out, most_moved(before, links) * 1000);
            CHECK_MSG(distance(hand_before.p, hand.p) < 0.1f, "%.2f of him are out, and a hand moves by %.0f mm in one frame", out, distance(hand_before.p, hand.p) * 1000);
            // Downwards: nobody goes back into it.
            CHECK(links[kHead].p.y <= before[kHead].p.y + 1e-4f && links[kTorso].p.y <= before[kTorso].p.y + 0.02f);
            before = links;
            hand_before = hand;
        }
    }
}

/// However the game hangs him there: his hands come after his legs and before his chest, as arms do that hang down, and stay with him.
TEST(Tube_HisHandsComeBesideHim) {
    struct How {
        const char* name;
        float eyes_below, tall;  // of the opening, above his feet
    };
    for (const auto& [name, eyes_below, tall] : {How{"stands", 0.2f, 1.6f}, How{"moves by teleport", 0.8f, 1.7f}, How{"moves by teleport and is small", 1.1f, 1.4f}, How{"has crouched with the stick", 1.2f, 0.6f},
                                                 How{"has crouched and moves by teleport", 1.9f, 0.6f}, How{"plays sitting", -0.25f, 1.6f}, How{"plays lying down", -0.8f, 1.6f}}) {
        const Birth birth(tall, {}, kStandingEyes, eyes_below);
        for (int h = 0; h < 2; h++) {
            float hand_out = 2, chest_out = 2, legs_out = 2;
            for (int i = 200; i >= 0; i--) {
                const float out = float(i) / 200;
                const Vec3 hand = birth.hand(h, out).p;
                const Links links = let_out(birth.hangs, birth.exit, out, birth.tall, 5);
                if (birth.below(hand) > 0) hand_out = out;
                if (birth.below(links[kTorso].p) > 0) chest_out = out;
                if (birth.below(links[kUpperLegs].p) > 0) legs_out = out;
                const float away = distance(hand, upper_joint(links[kTorso]));
                CHECK_MSG(away < 0.8f, "%s, %.2f of him are out: a hand is %.2f m from his shoulder", name, out, away);
            }
            CHECK_MSG(hand_out > legs_out && hand_out < chest_out, "%s: his legs come through the opening when %.2f of him are out, his hand when it is %.2f, his chest when it is %.2f", name, legs_out, hand_out, chest_out);
        }
    }
}

TEST(Tube_HeHangsTogether) {
    for (float tall : kPeople) {
        const Birth birth(tall, {}, tall);
        for (int step = 0; step <= 100; step++) {
            const Links links = let_out(birth.hangs, birth.exit, float(step) / 100, birth.tall, 9);
            for (size_t i = 0; i + 1 < kLinks; i++) {
                if (birth.below(links[i + 1].p) < 0) continue;  // that one waits in the tube, in the same place as those after it
                const float gap = distance(upper_joint(links[i]), lower_joint(links[i + 1])), usual = distance(upper_joint(birth.hangs[i]), lower_joint(birth.hangs[i + 1]));
                CHECK_MSG(gap < usual + 0.03f, "%.2f m tall, %d of 100 are out: joint %d is open by %.3f m", tall, step, int(i), gap);
            }
        }
    }
}

// ---- mirror

TEST(Mirror_TwiceIsUnchanged) {
    Random random{5};
    for (int i = 0; i < 1000; i++) {
        const Pose mirror{any_point(random, 20), any_rotation(random)}, pose{any_point(random, 20), any_rotation(random)};
        const Pose back = mirrored(mirror, mirrored(mirror, pose));
        CHECK(near(back.p, pose.p, 1e-4f));
        CHECK(near(back.q, pose.q, 0.05f));
        const Quat joint = any_rotation(random);
        CHECK(mirrored_joint(mirrored_joint(joint)) == joint);
    }
}

TEST(Mirror_IsTheRuleOfTheGame) {
    Random random{6};
    for (int i = 0; i < 1000; i++) {
        const Pose mirror{any_point(random, 20), any_rotation(random)}, pose{any_point(random, 20), any_rotation(random)};
        const Pose image = mirrored(mirror, pose);
        // PlayerMirrorBody.MirrorRotation
        const Quat local = inverse(mirror.q) * pose.q;
        Vec3 forward = local * kZ, up = local * kY;
        forward.z = -forward.z;
        up.z = -up.z;
        CHECK(near(image.q, mirror.q * look_rotation(forward, up), 0.1f));
        const Vec3 before = relative(mirror, pose).p, after = relative(mirror, image).p;
        CHECK(near(after, {before.x, before.y, -before.z}, 1e-4f));
    }
}

TEST(Mirror_ShowsTheBodyOnTheOtherSide) {
    // The mirror looks along +z; he stands 1.5 m in front of it, a little to the right, and looks into it.
    const Pose mirror{{2, 0, 5}, look(180)};
    Stance s = stance(1.6f, look(0, 10), 0);
    s.eyes.p = {2.3f, 1.6f, 3.5f};
    const Links links = body_links(s);
    Links image;
    for (size_t i = 0; i < 4; i++) image[i] = mirrored(mirror, links[i]);
    CHECK(near(image[kHead].point(kEyes), {2.3f, 1.6f, 6.5f}, 1e-3f));
    CHECK(dot(image[kHead].q * kZ, -kZ) > 0.95f);            // looks back at him
    CHECK(dot(image[kLowerLegs].q * kY, kY) > 0.999f);       // stands upright
}

TEST(Figure_FallsWithClosedJoints) {
    Random random{31};
    float most_moved = 0, most_down = 0;
    for (int i = 0; i < 8000; i++) {
        // Anybody in any pose, from standing to lying nearly on the ground, looking anywhere.
        const float tall = i % 2 ? kStandingEyes : between(random, kShortest, kTallest), height = between(random, 0.5f, 2.1f);
        const Links links = body_links({{{1, 2 + height, 3}, look(between(random, -180, 180), between(random, -80, 80), between(random, -30, 30))}, 2, between(random, -3, 3), tall});
        const Links closed = joined(links, tall);
        const Joints open = joints_of_a_corpse(tall);
        // The torso stays, unless he was so small that his corpse is longer.
        CHECK(near(closed[kTorso].p, links[kTorso].p, tall < 1.4f ? 0.13f : 0) && near(closed[kTorso].q, links[kTorso].q, 0.01f));
        float lowest = 1e9f, was = 1e9f;
        for (int l = 0; l < kLinks; l++) {
            CHECK(near(closed[size_t(l)].q, links[size_t(l)].q, 0.01f));
            if (l) CHECK(near(lower_joint(closed[size_t(l)]), closed[size_t(l - 1)].point({0, kHalfLink + open[size_t(l - 1)], 0}), 1e-4f));
            most_moved = std::max(most_moved, distance(closed[size_t(l)].p, links[size_t(l)].p));
            lowest = std::min(lowest, std::min(upper_joint(closed[size_t(l)]).y, lower_joint(closed[size_t(l)]).y));
            was = std::min(was, std::min(upper_joint(links[size_t(l)]).y, lower_joint(links[size_t(l)]).y));
        }
        most_down = std::max(most_down, was - lowest);
    }
    CHECK_MSG(most_moved < 0.35f, "a link moves by %.2f m", most_moved);
    CHECK_MSG(most_down < 0.03f, "%.2f m into the ground", most_down);  // what is stretched closes upwards
    // Straight on the ground no link touches the one after the next: two round ends would.
    for (float tall = kShortest; tall <= kTallest; tall += 0.01f) {
        const Joints open = joints_of_a_corpse(tall);
        for (size_t i = 0; i + 2 < kLinks; i++) CHECK_MSG(4 * kHalfLink + open[i] + open[i + 1] > 2 * (kLinkCore + kLinkRadius) - 1e-4f, "%.2f tall: links %d and %d overlap", tall, int(i), int(i) + 2);
        if (tall >= 1.4f) CHECK(open == open_joints(tall));  // he is as long as he was
    }
}

}  // namespace coop::puppet
