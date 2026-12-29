// What I see of my own body: the figure that the others see of me, brought under my eyes, from inside its head.
#include "evening.hpp"
#include "game/puppet/torso.hpp"

namespace coop::bodies {

using puppet::kEyes;
using puppet::kLinkRadius;
using puppet::Links;

namespace {

const rep::Way kLine{0.02, 0.005};

/// The eyes of a person who looks ahead at `height` and bends his neck by `down` degrees: 60 of 100 in the lower neck, the rest below
/// the skull, and from 60 degrees on the back helps. So they come forward and down, by about ten centimetres each.
Pose bent_neck(float height, float down, float yaw = 0) {
    const Vec3 lower{0, 0.20f, 0.11f}, upper{0, 0.07f, 0.09f};
    const Quat half = turn(kX, down * 0.6f), all = turn(kX, down);
    Vec3 at = half * lower - lower + all * upper - half * upper;
    if (down > 60) at.z += (down - 60) / 30 * 0.05f;
    const Quat facing = turn(kY, yaw);
    return {Vec3{0, height, 0} + facing * at, facing * all};
}

/// His body as he sees it himself, upright, turned ahead.
Links seen_from(const Pose& head, float tall = puppet::kStandingEyes) {
    const puppet::Stance s{head, 0, 0, tall};
    return puppet::under_his_eyes(puppet::body_links(s), s);
}
/// How tall somebody is, and how high his eyes are while he looks ahead.
struct Person {
    float tall, eyes;
};

/// How far away the first skin is in that direction (unit vector), 9: none. The skin of the head does not count: its inner side is not drawn.
float first_skin(const Links& links, Vec3 eye, Vec3 way, int* where = nullptr) {
    for (float gone = 0; gone < 1.7f;) {
        float room = 9;
        int link = 0;
        for (int i = 0; i < puppet::kHead; i++)
            if (const float d = puppet::distance_to_link(links[size_t(i)], eye + way * gone); d < room) room = d, link = i;
        if (room < 0.001f) {
            if (where) *where = link;
            return gone;
        }
        gone += room;
    }
    return 9;
}

/// The nearest skin that he sees through this eye, in a picture that is wider than that of a headset. `chest`: how high up on the torso link he
/// sees himself.
float nearest_in_view(const Links& links, const Pose& eye, float& chest) {
    float nearest = 9;
    for (int x = -5; x <= 5; x++)
        for (int y = -5; y <= 5; y++) {
            const Vec3 way = eye.q * normalized(Vec3{std::tan(0.2f * float(x)), std::tan(0.175f * float(y)), 1});  // 57 degrees to each side, 50 up and down
            int link = -1;
            const float gone = first_skin(links, eye.p, way, &link);
            nearest = std::min(nearest, gone);
            if (link == puppet::kTorso) chest = std::max(chest, inverse(links[puppet::kTorso]).point(eye.p + way * gone).y);
        }
    return nearest;
}

/// Somebody who is alone, sees his own body and walks about as he is told.
struct Alone {
    MadeUpScene scene{5};
    Core core{scene};
    local::Player player;
    double now = 100;
    static constexpr float kFrame = 1.0f / 72;

    Alone() {
        player.rig = 1;
        player.there = player.alive = true;
        player.health = player.most_health = 100;
        stand({0, 1.65f, 0});
        scene.scripts_have_run = true;
        core.me.show_own_body(true);
        core.me.set_life(Life::Alive);
        run(0.5);
    }
    void stand(Vec3 eyes, Quat head = {}) {
        player.eyes = {eyes, head};
        player.feet = {eyes.x, 0, eyes.z};
    }
    void frame() {
        core.late(now += kFrame, kFrame, player);
        scene.run_jobs();
    }
    void run(double seconds) {
        for (int i = int(seconds * 72 + 0.5); i > 0; i--) frame();
    }
    Doll& body() {
        const auto all = scene.of(rep::kNoPeer, Figure::As::Own);
        CHECK_EQ(all.size(), size_t(1));
        return *all.at(0);
    }
    void shot(int link, Vec3 at, float amount = 20) {
        Hurt h;
        h.by = Hurt::By::Bullet;
        h.amount = amount;
        h.at = core.me.links()[size_t(link)].point(at);
        h.direction = {0, 0, -1};
        core.me.hurt(h, now);
        player.health -= amount;
    }
};

const puppet::Mark& newest(const Doll& doll) { return doll.paint.back(); }

}  // namespace

// ---- where it stands

TEST(Own_BothEyesAreAlwaysInsideTheHead) {
    float outside = -1;
    for (float height : {1.75f, 1.62f, 1.3f, 1.0f, 0.7f, 0.45f, 0.25f})
        for (float down = -80; down <= 90; down += 5)
            for (float side = -100; side <= 100; side += 20)  // the torso looks ahead
                for (float tilt : {-45.0f, -20.0f, 0.0f, 20.0f, 45.0f}) {
                    Pose head = bent_neck(height, down, side);
                    head.q = head.q * turn(kZ, tilt);
                    const Links links = seen_from(head);
                    for (float x : {-0.036f, 0.0f, 0.036f}) outside = std::max(outside, puppet::distance_to_link(links[puppet::kHead], head.point({x, 0, 0})));
                }
    // His head may be a frame ahead of the picture, and at three metres a second that is 4 cm.
    CHECK_MSG(outside < -0.042f, "an eye is only %.1f cm below the skin", -outside * 100);
}

TEST(Own_NothingOfMeIsBeforeMyEyes) {
    float ahead = 9, usual = 9, steep = 9, ever = 9, chest = -9;
    int seen = 0;
    for (const auto [tall, height] : {Person{1.6f, 1.75f}, {1.6f, 1.62f}, {1.6f, 1.2f}, {1.6f, 0.7f}, {1.6f, 0.5f}, {1.6f, 0.3f}, {1.3f, 1.3f}, {1.3f, 0.8f}, {1.75f, 1.75f}, {1.9f, 1.9f}, {1.9f, 1.3f}})
        for (float down = -80; down <= 90; down += 10)
            for (float side : {-90.0f, -45.0f, 0.0f, 45.0f, 90.0f})
                for (float tilt : {-30.0f, 0.0f, 30.0f})
                    for (float x : {-0.036f, 0.036f}) {
                        Pose head = bent_neck(height, down, side);
                        head.q = head.q * turn(kZ, tilt);
                        if (head.p.y < 0.15f) continue;
                        const float skin = nearest_in_view(seen_from(head, tall), {head.point({x, 0, 0}), head.q}, chest);
                        ever = std::min(ever, skin);
                        if (down <= 45) ahead = std::min(ahead, skin);
                        if (std::fabs(side) < 60) (down <= 75 ? usual : steep) = std::min(down <= 75 ? usual : steep, skin);
                        if (down == 80 && side == 0 && tilt == 0 && height >= tall) seen += skin < 1.2f;
                    }
    CHECK_MSG(ahead > 0.35f, "while he looks ahead his chest is %.1f cm before his eyes", ahead * 100);
    CHECK_MSG(usual > 0.2f, "looking down, his chest is %.1f cm before his eyes", usual * 100);
    CHECK_MSG(steep > 0.15f, "looking straight down, his chest is %.1f cm before his eyes", steep * 100);
    CHECK_MSG(ever > 0.12f, "his chest comes as near as %.1f cm", ever * 100);
    CHECK_EQ(seen, 10);  // who looks down sees himself
    // Shirts and rigs end 14 to 23 cm above the middle of this link. Whoever sees as far up as that looks into them.
    CHECK_MSG(chest < 0.11f, "he sees his chest up to %.1f cm above its middle", chest * 100);
}

/// The game hangs his belt straight below his eyes, and his own belly is a hand's breadth behind that line.
TEST(Own_BodyIsUnderMyEyes) {
    for (const auto [tall, height] : {Person{1.6f, 1.62f}, {1.6f, 1.3f}, {1.6f, 1.0f}, {1.6f, 0.8f}, {1.3f, 1.3f}, {1.45f, 1.45f}, {1.45f, 0.9f}, {1.75f, 1.75f}, {1.75f, 1.2f}, {1.9f, 1.9f}})
        for (float down = 45; down <= 90; down += 5)
            for (float side : {-60.0f, -30.0f, 0.0f, 30.0f, 60.0f}) {
                const Pose head = bent_neck(height, down, side);
                const Links links = seen_from(head, tall), others = puppet::body_links({head, 0, 0, tall});
                const auto behind = [&](Vec3 at) { return std::hypot(at.x - head.p.x, at.z - head.p.z); };
                const float waist = behind(puppet::lower_joint(links[puppet::kTorso]));
                CHECK_MSG(waist > 0.15f && waist < (down <= 60 ? 0.205f : 0.295f), "%.2f m, %.0f down, %.0f aside: his waist is %.1f cm behind his eyes", height, down, side, waist * 100);
                CHECK(behind(puppet::lower_joint(others[puppet::kTorso])) > 0.29f);  // that is why
                CHECK(links[puppet::kHead] == others[puppet::kHead]);
                // It hangs where the others see it, but never higher than his neck.
                Vec3 neck = puppet::upper_joint(others[puppet::kTorso]);
                neck.y = std::min(neck.y, puppet::lower_joint(others[puppet::kHead]).y);
                CHECK(near(puppet::upper_joint(links[puppet::kTorso]), neck));
                // It hangs together as well as the others see it.
                for (int i = puppet::kTorso; i > 0; i--) {
                    const Vec3 gap = puppet::upper_joint(links[size_t(i - 1)]) - puppet::lower_joint(links[size_t(i)]);
                    CHECK(near(gap, puppet::upper_joint(others[size_t(i - 1)]) - puppet::lower_joint(others[size_t(i)])));
                }
                if (height >= tall) CHECK_IN_RANGE(puppet::lower_joint(links[puppet::kLowerLegs]).y, 0.05f, 0.16f);
            }
    // Standing he sees his legs before his belly, and so he sees them sway when he walks.
    for (float down : {50.0f, 60.0f, 70.0f}) {
        const Pose head = bent_neck(1.65f, down);
        float chest = 0, legs = 0;
        for (float angle = -40; angle < 40; angle += 0.5f) {  // from straight down
            int link = -1;
            first_skin(seen_from(head), head.p, turn(kX, 90 - angle) * kZ, &link);
            if (link >= 0) (link == puppet::kTorso ? chest : legs) += 0.5f;
        }
        CHECK_MSG(chest > 15 && legs > 7, "%.0f down: %.1f degrees of his view end at his chest, %.1f at his legs", down, chest, legs);
    }
    // While he looks ahead he is as the others see him.
    for (float down : {0.0f, 6.0f, 12.0f}) {
        const Pose head = bent_neck(1.65f, down);
        CHECK(most_apart(seen_from(head), puppet::body_links({head, 0, 0})) < 1e-5f);
    }
}

/// He crouches with the stick, which lowers him by a metre, and bends his neck; he sits on the ground, or lies. The figure cannot fold like that:
/// where the others see him its chest lies around his head. For himself it hangs on his neck and goes into the ground, so it is there all
/// the time and never around his eyes.
TEST(Own_BodyIsThereHoweverLowIAm) {
    float ahead = 9, chest = -9;
    for (float height : {0.8f, 0.6f, 0.45f, 0.3f, 0.15f})
        for (float down = -80; down <= 40; down += 10)
            for (float side = -90; side <= 90; side += 30)
                for (float tilt : {-30.0f, 0.0f, 30.0f}) {
                    Pose head = bent_neck(1, down, side);
                    head = {{head.p.x, height, head.p.z}, head.q * turn(kZ, tilt)};
                    ahead = std::min(ahead, nearest_in_view(seen_from(head), head, chest));
                }
    CHECK_MSG(ahead > 0.3f, "while he looks ahead or up something of him is %.1f cm before his eyes", ahead * 100);

    Alone me;
    for (float crouched : {0.7f, 0.6f, 0.5f}) {
        int away = 0, steep = 0, seen = 0;
        for (int i = 0; i < 72 * 6; i++) {
            const float down = 40 - 45 * std::cos(float(i) * 0.05f);
            const Pose head = bent_neck(crouched, down);
            me.stand(head.p, head.q);
            me.frame();
            away += !me.body().visible;
            if (down < 60) continue;
            // Straight down to the lower edge of his view, and only what is above the ground.
            const Vec3 way = head.q * normalized(Vec3{0, std::tan(-0.8f), 1});
            const float gone = first_skin(me.body().links, head.p, way);
            steep++, seen += gone < 9 && (head.p + way * gone).y > 0;
        }
        CHECK_MSG(away == 0, "eyes at %.1f m: his body is not there in %d frames", crouched, away);
        CHECK_MSG(steep > 100 && seen == steep, "eyes at %.1f m: he looks down in %d frames and sees himself in %d", crouched, steep, seen);
    }
}

/// On his way back to the start he has no body below his eyes. Who is hurt then does not drip out of the air, and has his wound when it is back.
TEST(Own_HiddenBodyDoesNotDrip) {
    Alone me;
    me.player.resetting = true;
    me.run(0.1);
    CHECK(!me.body().visible);
    me.shot(puppet::kLowerLegs, {0, 0, 0.15f});
    me.run(0.1);
    CHECK_EQ(me.body().splashes, 0);
    CHECK(me.body().bleeds == 0);
    CHECK(most_apart(me.core.me.drawn(), me.core.me.links()) < 0.01f);  // for the others and for bullets he is there
    me.player.resetting = false;
    me.run(0.1);
    CHECK(me.body().visible);
    CHECK_EQ(me.body().paint.size(), size_t(1));
}

TEST(Own_BodyStandsStillWhileINod) {
    for (float height : {1.65f, 1.2f, 0.9f}) {
        // In view from about 45 degrees on.
        Links first{}, before{};
        float most_ahead = 0, most_up = 0, fastest = 0, fastest_in_view = 0;
        for (float down = -30; down <= 90; down += 0.5f) {
            const Links links = seen_from(bent_neck(height, down));
            if (down > -30) fastest = std::max(fastest, most_apart(links, before) * 2);
            if (down > 45) fastest_in_view = std::max(fastest_in_view, most_apart({links[0], links[1], links[2]}, {before[0], before[1], before[2]}) * 2);
            before = links;
            if (down < 45) continue;
            if (down == 45) first = links;
            // The legs of who crouches lie on the ground behind him.
            for (int i = height > 1.5f ? puppet::kLowerLegs : puppet::kTorso; i <= puppet::kTorso; i++)
                for (float end : {-puppet::kHalfLink, puppet::kHalfLink}) {
                    const Vec3 way = links[size_t(i)].point({0, end, 0}) - first[size_t(i)].point({0, end, 0});
                    most_ahead = std::max(most_ahead, std::fabs(way.z));
                    most_up = std::max(most_up, std::fabs(way.y));
                }
        }
        CHECK_MSG(most_ahead < 0.05f, "eyes at %.2f m: %.1f cm to and fro", height, most_ahead * 100);
        CHECK_MSG(most_up < 0.13f, "eyes at %.2f m: %.1f cm up and down", height, most_up * 100);
        CHECK_MSG(fastest_in_view < 0.006f, "eyes at %.2f m: %.1f mm for one degree", height, fastest_in_view * 1000);
        CHECK_MSG(fastest < 0.02f, "eyes at %.2f m: %.1f mm for one degree, out of view", height, fastest * 1000);
    }
}

/// He looks down and round himself. His head turns about his neck, and the rest of him stays where it is. As the others see it, it swings by up
/// to 19 cm.
TEST(Own_BodyStandsStillWhileILookRound) {
    for (float down : {45.0f, 60.0f, 75.0f}) {
        const Pose head = bent_neck(1.65f, down);
        const Vec3 neck{0, 0, -0.1f};
        const auto round_himself = [&](float side) {
            const Quat round = turn(kY, side);
            return seen_from({neck + round * (head.p - neck), round * head.q});
        };
        float waist = 0, feet = 0;
        for (float side = -60; side <= 60; side += 10) {
            waist = std::max(waist, distance(puppet::lower_joint(round_himself(side)[puppet::kTorso]), puppet::lower_joint(round_himself(0)[puppet::kTorso])));
            feet = std::max(feet, distance(puppet::lower_joint(round_himself(side)[puppet::kLowerLegs]), puppet::lower_joint(round_himself(0)[puppet::kLowerLegs])));
        }
        CHECK_MSG(waist < 0.05f && feet < 0.05f, "%.0f down: his waist goes %.1f cm to the side, his feet %.1f", down, waist * 100, feet * 100);
    }
}

TEST(Own_BodyDoesNotJumpWhenICrouch) {
    // Down within a second, looking down all the time, and up again: no joint moves more than a few times as far as the eyes.
    for (float tall : {1.3f, 1.6f, 1.9f}) for (float down : {0.0f, 40.0f, 70.0f}) {
        Links before{};
        float worst = 0, at = 0;
        constexpr float kStep = 1.2f / 72;
        const float from = tall + 0.15f;
        for (float height = from; height > 0.5f; height -= kStep) {
            const Links links = seen_from(bent_neck(height, down), tall);
            if (height < from)
                if (const float way = most_apart(links, before) / kStep; way > worst) worst = way, at = height;
            before = links;
        }
        CHECK_MSG(worst < 6, "%.1f tall, looking %.0f down, eyes at %.2f m: a joint moves %.1f times as far as the eyes", tall, down, at, worst);
    }
}

/// He nods, crouches, turns and walks, all at once, with a head that trembles as every head does. His torso follows it by the law of the
/// game. What brings his body under his eyes goes along: no part of it moves more than a few times as far in a frame as his head.
TEST(Own_BodyNeverJumps) {
    using Ends = std::array<Vec3, 2 * puppet::kLinks>;
    const auto ends = [](const Links& links) {
        Ends all;
        for (size_t i = 0; i < links.size(); i++) all[2 * i] = puppet::lower_joint(links[i]), all[2 * i + 1] = puppet::upper_joint(links[i]);
        return all;
    };
    const Vec3 neck{0, 0, -0.1f};
    for (const float tall : {1.6f, 1.3f, 1.85f}) for (const bool trembles : {false, true}) {
        Random random{91};
        Alone me;
        me.player.calibrated = tall;
        puppet::Torso torso;
        Ends before{}, theirs_before{};  // before: how far everything is from where the others see it
        float worst = 0, at = 0;
        int in_view = 0;
        for (int i = 0; i < 72 * 40; i++) {
            const float t = float(i) / 72;
            Pose head = bent_neck(tall - 0.55f + 0.6f * std::cos(t * 2.7f), 40 - 52 * std::cos(t * 3.7f));  // down to the stick's crouch and lower
            const Quat round = turn(kY, 100 * std::sin(t * 2.0f));
            head = {neck + round * (head.p - neck) + Vec3{1.2f * std::sin(t * 0.9f), 0, 1.5f * std::sin(t * 1.3f)}, round * head.q};
            if (trembles) head = {head.p + any_point(random, 0.0004f), head.q * look(between(random, -0.15f, 0.15f), between(random, -0.15f, 0.15f), between(random, -0.15f, 0.15f))};
            me.stand(head.p, head.q);
            me.player.yaw = torso.follow(head.q, 0, 2 * Alone::kFrame);
            me.frame();
            Ends now = ends(me.core.me.seen());
            const Ends theirs = ends(me.core.me.drawn());
            float moved = 0, head_moved = 0.0005f;
            for (size_t k = 0; k < now.size(); k++) {
                now[k] -= theirs[k];
                moved = std::max(moved, distance(now[k], before[k]));
                if (k >= 2 * puppet::kHead) head_moved = std::max(head_moved, distance(theirs[k], theirs_before[k]));
            }
            if (i > 0 && moved / head_moved > worst) worst = moved / head_moved, at = t;
            in_view += length(now[0]) > 0.2f;
            before = now, theirs_before = theirs;
        }
        CHECK(in_view > 72 * 10);
        CHECK_MSG(worst < 4, "%.2f m tall, %s head, %.2f s: something moves %.1f times as far as his head", tall, trembles ? "trembling" : "calm", at, worst);
    }
}

/// He stands there and looks down, and only trembles.
TEST(Own_BodyDoesNotTrembleMoreThanMyHead) {
    Random random{92};
    float worst = 0, at = 0;
    for (float height : {1.65f, 1.1f, 0.8f, 0.6f, 0.45f})
        for (float down = 20; down <= 100; down += 2.5f)
            for (float side : {-60.0f, 0.0f, 40.0f}) {
                Pose head = bent_neck(height, down, side);
                Links before = seen_from(head);
                for (int i = 0; i < 20; i++) {
                    const Links links = seen_from({head.p + any_point(random, 0.0004f), head.q * look(between(random, -0.15f, 0.15f), between(random, -0.15f, 0.15f), between(random, -0.15f, 0.15f))});
                    const float moved = most_apart({links[0], links[1], links[2]}, {before[0], before[1], before[2]});
                    if (moved > worst) worst = moved, at = down;
                    before = links;
                }
            }
    CHECK_MSG(worst < 0.005f, "%.1f mm for a third of a degree, looking %.0f down", worst * 1000, at);
}

TEST(Own_BodyIsWhatTheOthersSee) {
    Evening e{41, 2, kLine};
    e.run(1);
    e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}); });
    Seat &me = *e.seats[1], &friend_ = *e.seats[0];
    me.core.me.show_own_body(true);
    e.run(2);
    const auto mine = [&]() -> const Links& { return me.scene.of(1, Figure::As::Own).at(0)->links; };
    const auto plain = [&] { return puppet::body_links({me.player.eyes, me.player.feet.y, me.player.yaw}); };
    // He looks ahead. Head, chest and all: to the last digit what is worked out for the others.
    CHECK(most_apart({mine()[2], mine()[3]}, {plain()[2], plain()[3]}) < 1e-5f);
    CHECK(me.core.me.links() == plain());
    // He walks off: the lower end stays behind, on both machines.
    me.going = {2.5f, 0, 0};
    e.run(0.25);
    const auto trails = [](const Links& drawn, const Links& still) { return puppet::lower_joint(still[0]).x - puppet::lower_joint(drawn[0]).x; };
    CHECK_IN_RANGE(trails(mine(), plain()), 0.03f, 0.35f);
    CHECK(mine() == me.core.me.drawn());
    float most_theirs = 0;
    for (int i = 0; i < 20; i++) {
        e.frame();
        const RemotePlayer* seen = friend_.core.cast.find(1);
        most_theirs = std::max(most_theirs, trails(friend_.scene.body(1)->links, puppet::body_links({seen->eyes, seen->feet.y, seen->yaw})));
    }
    CHECK_IN_RANGE(most_theirs, 0.03f, 0.35f);
    me.going = {};
    e.run(4);
    CHECK_MSG(most_apart(mine(), friend_.scene.body(1)->links) < 0.03f, "%.1f cm between my picture and his", most_apart(mine(), friend_.scene.body(1)->links) * 100);

    // He looks at himself: only for him it comes under his eyes. The others see it where it was, and there it is hit (Evening::my_own_shapes).
    me.down = 65;
    e.run(1);
    CHECK(mine() == puppet::under_his_eyes(me.core.me.drawn(), {me.player.eyes, me.player.feet.y, me.player.yaw}));
    CHECK_IN_RANGE(distance(mine()[puppet::kLowerLegs].p, me.scene.mine->links[puppet::kLowerLegs].p), 0.25f, 0.45f);
    CHECK_MSG(most_apart(me.core.me.drawn(), friend_.scene.body(1)->links) < 0.05f, "%.1f cm between where he is hit and what his friend sees", most_apart(me.core.me.drawn(), friend_.scene.body(1)->links) * 100);
    for (int link = 0; link < puppet::kLinks; link++) {
        // What sticks in me sits in what I see. Who asks where I am is told what the others see.
        Pose at;
        CHECK(me.core.seen_pose(1, link, at, me.player, Evening::kFrame) && at == mine()[size_t(link)]);
        CHECK(me.core.part_pose(1, link, at) && at == me.core.me.drawn()[size_t(link)]);
        // Of a friend there is only one picture.
        CHECK(me.core.seen_pose(0, link, at, me.player, Evening::kFrame) && at == me.scene.body(0)->links[size_t(link)]);
    }
}

/// Where the others see me and where I am hit is to the last bit what follows from my head and my feet, whatever I see of myself.
TEST(Own_WhatIsHitOfMeStaysWhereItWas) {
    Evening e{44, 2, kLine};
    e.run(1);
    e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}); });
    Seat& me = *e.seats[1];
    me.core.me.show_own_body(true);
    e.run(1);
    me.arrive({9, 0, 3});  // a jump: the swaying begins anew
    puppet::Swing swing;
    float apart = 0;
    for (int i = 0; i < 72 * 8; i++) {
        const float t = float(i) / 72;
        me.down = 45 - 50 * std::cos(t * 2);
        me.height = 1.4f + 0.3f * std::cos(t * 1.3f);
        me.going = i == 0 ? Vec3{} : Vec3{2 * std::sin(t), 0, 1.5f * std::cos(t * 1.7f)};
        e.frame();
        Links hit = puppet::body_links({me.player.eyes, me.player.feet.y, me.player.yaw});
        CHECK(me.core.me.links() == hit);
        swing.apply(hit, Evening::kFrame, i == 0);
        CHECK(me.core.me.drawn() == hit);
        REQUIRE(me.scene.mine.has_value());
        CHECK(me.scene.mine->links == hit);
        Pose at;
        for (int part = 0; part < puppet::kLinks; part++)
            CHECK(me.core.part_pose(1, part, at) && at == hit[size_t(part)] && me.core.part_pose(1, kHitLinks + part, at) && at == hit[size_t(part)]);
        apart = std::max(apart, most_apart(me.scene.of(1, Figure::As::Own).at(0)->links, hit));
    }
    CHECK_MSG(apart > 0.3f, "only %.1f cm between what he sees and what is hit: nothing is tried here", apart * 100);
}

/// A blade that a friend has left in me is put in its place before my own turn in the frame: where my body will be, not where it was.
TEST(Own_BladeGoesAlongWithMe) {
    Alone me;
    float worst = 0, without = 0;
    Vec3 at = me.player.eyes.p, speed;
    float turned = 0;
    for (int i = 0; i < 72 * 6; i++) {
        // He walks off, stops, walks to the side, turns meanwhile, and looks at himself and up again.
        const Vec3 wish = i < 100 ? Vec3{0, 0, 3.5f} : i < 200 ? Vec3{} : i < 330 ? Vec3{-3, 0, 0} : Vec3{};
        speed = speed + (wish - speed) * 0.15f;
        at = at + speed * Alone::kFrame;
        turned += i > 250 ? 0.02f : 0;
        me.stand(at, look(turned * kRadToDeg, 40 - 40 * std::cos(float(i) * 0.05f)));
        me.player.yaw = turned;
        Pose told[puppet::kLinks];
        for (int k = 0; k < puppet::kLinks; k++) REQUIRE(me.core.seen_pose(rep::kNoPeer, k, told[k], me.player, Alone::kFrame));
        const Links old = me.body().links;
        me.frame();
        for (int k = 0; k < puppet::kLinks; k++) {
            const Vec3 wound{0.05f, 0.1f, 0.15f}, seen = me.body().links[size_t(k)].point(wound);
            worst = std::max(worst, distance(told[k].point(wound), seen));
            without = std::max(without, distance(old[size_t(k)].point(wound), seen));
        }
        // Who asks after my turn is told what is drawn.
        for (int k = 0; k < puppet::kLinks; k++) CHECK(me.core.seen_pose(rep::kNoPeer, k, told[k], me.player, Alone::kFrame) && told[k] == me.body().links[size_t(k)]);
    }
    // Only who stands still to the last bit is told the swaying of the last frame.
    CHECK_MSG(worst < 0.001f, "it slides by %.3f mm in its wound", worst * 1000);
    CHECK_MSG(without > 0.03f, "%.1f mm: he hardly moves in this test", without * 1000);
}

/// Alone nobody sees his feet but he himself, and the game stays as it is: not a word.
TEST(Own_AloneNothingIsSaidAboutMyHeight) {
    Alone me;
    me.player.calibrated = 1.2f;
    me.player.on_his_feet = true;
    me.run(30);
    CHECK(me.scene.said.empty());
}

TEST(Own_TeleportHasNoSway) {
    Alone me;
    me.stand({40, 1.65f, 7});
    me.frame();
    CHECK(most_apart(me.body().links, me.core.me.links()) < 1e-4f);
    me.run(0.2);
    CHECK(most_apart(me.body().links, me.core.me.links()) < 0.01f);
    // Another rig, another scene: he stands there as if he had always done.
    me.core.scene_leaving();
    me.player.there = false;
    me.run(0.1);
    me.player.rig++;
    me.player.there = true;
    me.stand({-3, 1.65f, 0});
    me.run(0.5);
    CHECK(most_apart(me.body().links, me.core.me.links()) < 1e-3f);
}

/// He looks at himself and lifts the headset with his hands. As he sees himself, and as his friend sees him, he gets no longer.
TEST(Own_LiftedIGetNoLonger) {
    const auto length = [](const Links& links) {  // from his neck to his lower end, along his joints
        float way = 0;
        for (int i = puppet::kTorso; i >= 0; i--) way += distance(puppet::lower_joint(links[size_t(i) + 1]), puppet::lower_joint(links[size_t(i)]));
        return way;
    };
    for (const float tall : {1.45f, 1.6f, 1.7f, 1.85f})
        for (const float down : {0.0f, 45.0f, 55.0f, 70.0f}) {
            Evening e{45, 2, kLine};
            e.run(1);
            Seat &me = *e.seats[1], &friend_ = *e.seats[0];
            me.player.calibrated = tall, me.down = down;
            me.height = bent_neck(tall, down).p.y;
            me.arrive({3, 0, 0});
            e.run(2);
            const float mine = length(me.core.me.seen()), his = length(friend_.scene.body(1)->links);
            for (const float more : {0.1f, 0.25f}) {
                me.height = bent_neck(tall, down).p.y + more;
                e.run(1);
                const float longer = std::max(length(me.core.me.seen()) - mine, length(friend_.scene.body(1)->links) - his), feet = puppet::lower_joint(friend_.scene.body(1)->links[puppet::kLowerLegs]).y - 0.1f;
                CHECK_MSG(longer < 0.01f && std::fabs(feet - more) < 0.01f, "%.2f m tall, looks %.0f down and lifts the headset by %.0f cm: he gets %.1f cm longer, and his feet are %.1f cm above the ground", tall, down, more * 100, longer * 100,
                          feet * 100);
            }
        }
}

/// The game takes his height at every start, when he presses "Continue", and at a terminal, and he looks down at the button. When he looks ahead again he
/// stands on the ground, for himself and for his friend, standing and on a chair, and in the next scene too.
TEST(Own_MyHeightIsTakenWhileILookAtTheButton) {
    for (const float eyes : {1.45f, 1.7f, 1.8f})
        for (const float down : {15.0f, 31.0f})
            for (const bool sits : {false, true}) {
                Evening e{46, 2, kLine};
                e.run(1);
                Seat &me = *e.seats[1], &friend_ = *e.seats[0];
                me.arrive({3, 0, 0});
                const float level = sits ? eyes - 0.45f : eyes, lower = bent_neck(level, down).p.y;
                me.height = lower, me.down = down;
                e.run(0.5);
                me.player.calibrated = lower, me.player.sits = sits;
                me.room = sits ? puppet::kStandingEyes - lower : 0;
                e.run(1.5);
                me.height = level, me.down = 0;
                for (int scene = 0; scene < 2; scene++) {
                    e.run(1);
                    for (const Links& links : {me.core.me.links(), friend_.scene.body(1)->links}) {
                        const float feet = puppet::lower_joint(links[puppet::kLowerLegs]).y - me.at.y - 0.1f, tall = legs_of(links) + 0.8f;
                        CHECK_MSG(std::fabs(feet) < 0.015f && std::fabs(tall - (me.room + level)) < 0.015f, "eyes at %.2f m, %s, looked %.0f down: his feet are %.1f cm above the ground, and he is %.2f m tall", level, sits ? "sits" : "stands",
                                  down, feet * 100, tall);
                    }
                    e.open_world();
                    e.run(1);
                    e.each([](Seat& s) { s.arrive({float(s.id) * 3, 0, 0}); });
                }
            }
}

/// The headset may say nonsense for a moment: that must not get into anything that remembers.
TEST(Own_NonsenseIsForgotten) {
    const float nan = std::nanf("");
    for (int what = 0; what < 4; what++) {
        Alone me;
        const local::Player right = me.player;
        if (what == 0) me.player.yaw = nan;
        else if (what == 1) me.player.eyes.p.y = nan;
        else if (what == 2) me.player.eyes.q = {nan, 0, 0, 1};
        else me.player.feet.x = nan;
        Pose at;
        for (int k = 0; k < puppet::kLinks; k++) CHECK(!me.core.seen_pose(rep::kNoPeer, k, at, me.player, Alone::kFrame) || finite(at));
        me.frame();
        me.player = right;
        me.run(0.2);
        CHECK_MSG(me.body().visible && most_apart(me.body().links, me.core.me.links()) < 0.01f, "nonsense %d", what);
        for (const Pose& link : me.core.me.drawn()) CHECK_MSG(finite(link), "nonsense %d", what);
    }
}

// ---- what he wears

TEST(Own_BodyWearsWhatIsBelowMyEyes) {
    Alone me;
    for (int slot = 0; slot < local::kWornSlots; slot++) me.player.worn[size_t(slot)] = local::ItemIndex(10 + slot);
    me.run(0.5);
    const Outfit& on = me.body().outfit;
    for (int slot = 0; slot < local::kWornSlots; slot++) {
        const bool seen = slot == local::kOutfit || slot == local::kChest;
        CHECK_MSG(on[size_t(slot)] == (seen ? 10 + slot : int(local::kNothing)), "slot %d", slot);
    }
}

/// Out of a pack that the others need not have: he sees it on himself, and nobody is told a number that means something else to him, or nothing.
TEST(Own_BodyWearsWhatOnlyHisGameHas) {
    Evening e{42, 2, kLine};
    e.run(1);
    e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}); });
    Seat &me = *e.seats[1], &friend_ = *e.seats[0];
    me.core.me.show_own_body(true);
    me.player.only_here[local::kOutfit] = 900;
    me.player.worn[local::kChest] = 12;
    e.run(1.5);
    const Outfit& mine = me.scene.of(1, Figure::As::Own).at(0)->outfit;
    CHECK(mine[local::kOutfit] == 900 && mine[local::kChest] == 12);
    const Outfit& his = friend_.scene.of(1, Figure::As::Other).at(0)->outfit;
    CHECK(his[local::kOutfit] == local::kNothing && his[local::kChest] == 12);
}

// ---- wounds

TEST(Own_WoundsAreSeenOnMe) {
    Evening e{42, 2, kLine};
    e.run(1);
    e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}); });
    Seat &me = *e.seats[1], &friend_ = *e.seats[0];
    me.core.me.show_own_body(true);
    e.run(1.5);
    const auto mine = [&]() -> Doll& { return *me.scene.of(1, Figure::As::Own).at(0); };
    CHECK(mine().paint.empty());

    Hurt h;
    h.by = Hurt::By::Bullet;
    h.amount = 25;
    h.at = me.core.me.links()[puppet::kUpperLegs].point({0.02f, 0.05f, 0.15f});
    h.direction = {0, 0, -1};
    me.core.me.hurt(h, e.net.now);
    me.player.health = 75;
    e.frame();
    // In the same frame, at the same place as for the others.
    REQUIRE(mine().paint.size() == 1);
    CHECK_EQ(int(newest(mine()).link), int(puppet::kUpperLegs));
    CHECK_EQ(mine().splashes, 1);
    CHECK(mine().bleeds > 0);
    e.run(0.5);
    const Doll& theirs = *friend_.scene.body(1);
    REQUIRE(theirs.paint.size() == 1);
    CHECK(newest(theirs).link == newest(mine()).link && near(newest(theirs).at, newest(mine()).at, 1e-6f) && newest(theirs).radius == newest(mine()).radius &&
          newest(theirs).damage == newest(mine()).damage && newest(theirs).bleeding == newest(mine()).bleeding);

    // Marks of a friend's blade come as they are.
    puppet::Mark cut;
    cut.link = puppet::kTorso, cut.line = true, cut.at = {-0.1f, 0, 0.11f}, cut.to = {0.1f, 0.05f, 0.11f}, cut.radius = cut.to_radius = 0.04f, cut.damage = 1;
    me.core.me.add_wounds({&cut, 1});
    e.frame();
    REQUIRE(mine().paint.size() == 2);
    CHECK(newest(mine()).line);

    // Healed: clean for everybody.
    me.player.health = 100;
    e.frame();
    CHECK(mine().paint.empty() && mine().bleeds == 0);
    e.run(0.5);
    CHECK(friend_.scene.body(1)->paint.empty());
}

TEST(Own_NewBodyHasMyOldWounds) {
    Alone me;
    me.shot(puppet::kTorso, {0, 0, 0.15f});
    me.shot(puppet::kLowerLegs, {0, 0.1f, 0.15f});
    me.run(0.1);
    CHECK_EQ(me.body().paint.size(), size_t(2));
    // Switched off and on again, and shot once more in between.
    me.core.me.show_own_body(false);
    me.run(0.1);
    CHECK(me.scene.of(rep::kNoPeer, Figure::As::Own).empty());
    me.shot(puppet::kUpperLegs, {0.1f, 0, 0.11f});
    me.core.me.show_own_body(true);
    me.run(0.5);
    CHECK_EQ(me.body().paint.size(), size_t(3));
    CHECK_EQ(me.body().splashes, 0);  // that was a while ago
    CHECK(me.body().bleeds == 0);
    me.shot(puppet::kUpperLegs, {-0.1f, 0, 0.11f});
    me.frame();
    CHECK_EQ(me.body().paint.size(), size_t(4));
    CHECK_EQ(me.body().splashes, 1);
}

TEST(Own_ManyWoundsAndNoneTwice) {
    Alone me;
    Random random{77};
    me.player.most_health = me.player.health = 1e6f;
    me.run(0.05);
    int shots = 0;
    for (int i = 0; i < 150; i++) {  // more than a list has room for
        me.shot(int(random.below(3)), {between(random, -0.1f, 0.1f), between(random, -0.15f, 0.15f), 0.14f}, 5);
        shots++;
        if (i % 3 == 0) me.frame();
    }
    me.frame();
    // What two old ones have become is not painted again: it is on the skin.
    CHECK_EQ(int(me.body().paint.size()), shots);
    CHECK(me.core.me.wounds() <= 64);
    CHECK_EQ(me.body().wipes, 0);
}

/// A wound dents the skin by up to 6 cm, and my eyes are less than that below the skin of my own head.
TEST(Own_NoWoundIsBeforeMyEyes) {
    Alone me;
    me.shot(puppet::kHead, {0, 0.1f, 0.15f});
    me.frame();
    CHECK_EQ(me.core.me.wounds(), size_t(1));  // the others see it
    CHECK(me.body().paint.empty());
    CHECK_EQ(me.body().splashes, 0);
    CHECK(me.body().bleeds == 0);
    me.shot(puppet::kTorso, {0, 0, 0.15f});
    me.shot(puppet::kHead, {0.1f, 0, 0.1f});
    me.shot(puppet::kUpperLegs, {0, 0, 0.15f});
    me.frame();
    REQUIRE(me.body().paint.size() == 2);  // what comes after it is not forgotten
    for (const puppet::Mark& mark : me.body().paint) CHECK(mark.link != puppet::kHead);
    CHECK_EQ(me.body().splashes, 2);
    CHECK(me.body().bleeds > 0);
    // Neither does a body that is made anew get it.
    me.core.me.show_own_body(false);
    me.run(0.2);
    me.core.me.show_own_body(true);
    me.run(0.5);
    CHECK_EQ(me.body().paint.size(), size_t(2));
}

/// Each hole is in the log, and by what it came: on my machine, and on that of whoever sees me. A dent is none, and neither is a cut.
TEST(Own_TheLogNamesEveryHole) {
    Evening e{46, 2, kLine};
    e.run(1);
    e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}); });
    Seat& me = *e.seats[1];
    e.run(1);
    const auto struck = [&](std::vector<puppet::Mark> painted) {
        const Wounds by_him{painted};
        me.core.me.hurt({Hurt::By::Blow, 7, me.core.me.drawn()[puppet::kTorso].point({0, 0, 0.15f}), {0, 0, -3}}, e.net.now);
    };
    puppet::Mark dent;
    dent.link = puppet::kHead, dent.at = {0, 0.05f, 0.14f}, dent.radius = 0.1f, dent.deform = 0.3f;
    puppet::Mark cut = dent;
    cut.line = true, cut.to = {0.05f, 0.05f, 0.14f}, cut.damage = 1;
    QuietLog log;
    struck({dent}), struck({cut}), struck({});
    e.run(0.5);
    CHECK(!log.says("hole"));
    puppet::Mark out = dent;
    out.radius = 0.04f, out.damage = 0.5f;
    struck({out});
    CHECK(log.says("I have a hole by what a player has painted: link 3, 0.040 m, 0.50 open"));
    e.run(0.5);
    CHECK(log.says("player 1 says that he has a hole: link 3, 0.0"));
    me.core.me.hurt({Hurt::By::Blow, 7, me.core.me.drawn()[puppet::kTorso].point({0, 0, 0.15f}), {0, 0, -3}}, e.net.now);
    CHECK(log.says("I have a hole by a blow, by the game's rule: link 2, 0.034 m, 1.40 open"));
    const auto times = [](const char* what) {
        int n = 0;
        for (size_t at = QuietLog::text.find(what); at != std::string::npos; at = QuietLog::text.find(what, at + 1)) n++;
        return n;
    };
    // Several in one message: none goes unsaid.
    e.run(0.5);
    QuietLog::text.clear();
    puppet::Mark other = out;
    other.link = puppet::kTorso, other.radius = 0.02f;
    struck({out, dent, other});
    e.run(0.5);
    CHECK_EQ(times("I have a hole"), 2);
    CHECK_EQ(times("says that he has a hole"), 2);
    // So many that nobody reads them.
    QuietLog::text.clear();
    struck(std::vector<puppet::Mark>(20, out));
    e.run(0.5);
    CHECK_EQ(times("player 1 says that he has a hole: "), 8);
    CHECK(log.says("player 1 says that he has 12 holes more"));
    // Harm that leaves no wound on a body is a hole on the game's own figures of him, one of which stands behind the glass.
    QuietLog::text.clear();
    Hurt fall{Hurt::By::Other, 20, me.player.feet, {0, -1, 0}};
    fall.cost = 7;
    me.core.me.hurt(fall, e.net.now);
    CHECK(log.says("only my own figures get a hole, by a fall or a laser: link 0, 0.034 m, 1.40 open"));
    Hurt hand{Hurt::By::Blow, 20, me.core.me.drawn()[puppet::kTorso].point({0, 0, 0.3f}), {0, 0, -3}};
    hand.cost = 7, hand.spot.link = Spot::kHand;
    me.core.me.hurt(hand, e.net.now);
    CHECK(log.says("only my own figures get a hole, by what has hit my hand: link 2, 0.034 m"));
    e.run(0.5);
    CHECK_EQ(times("player 1"), 0);
}

/// Nothing but fists: any number in a message, strong and soft, on every link, more than the list holds, while he is silent and after he was healed. Nobody is open on any picture.
TEST(Own_FistsOpenNobodyHoweverManyTheyAre) {
    for (u64 seed = 1; seed <= 8; seed++) {
        Evening e{100 + seed, 3, rep::Way{0.04, 0.02}};
        e.run(1);
        e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}), s.core.me.show_own_body(true); });
        e.run(1.5);
        Seat& me = *e.seats[1];
        me.scene.wrist().open(true);
        Random r{seed};
        size_t most = 0;
        for (int i = 0; i < 160; i++) {
            std::vector<puppet::Mark> painted;
            for (int k = r.below(4); k > 0; k--) {
                puppet::Mark dent;
                dent.link = u8(r.below(4)), dent.at = {between(r, -0.07f, 0.07f), between(r, -0.1f, 0.1f), 0.13f}, dent.radius = 0.1f, dent.deform = between(r, 0, 1);
                painted.push_back(dent);
            }
            if (r.chance(0.33)) me.core.me.add_wounds(painted);  // so soft that it costs him nothing
            else {
                const Wounds by_him{painted};
                me.core.me.hurt({Hurt::By::Blow, 0.5f, me.core.me.drawn()[puppet::kTorso].point({0, 0, 0.15f}), {0, 0, -3}}, e.net.now), me.player.health -= 0.5f;
            }
            if (r.chance(0.025)) me.still = true, e.run(3), me.still = false;
            if (r.chance(0.02)) me.player.health = 100;
            e.run(between(r, 0, 0.25f));
            most = std::max(most, me.core.me.wounds());
            for (Seat* s : {e.seats[0].get(), e.seats[2].get()})
                if (const Doll* doll = s->scene.body(1))
                    for (const puppet::Mark& m : doll->paint) CHECK_MSG(m.damage == 0, "seed %d, player %d sees %s", int(seed), int(s->id), puppet::in_words(m).c_str());
            for (const puppet::Mark& m : me.scene.wrist().skin) CHECK_MSG(m.damage == 0, "seed %d, on his wrist %s", int(seed), puppet::in_words(m).c_str());
        }
        CHECK_MSG(most > 30, "only %zu wounds", most);
    }
}

TEST(Own_DeathTakesTheWoundsAlong) {
    Evening e{43, 2, kLine};
    e.run(1);
    e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}); });
    Seat& me = *e.seats[1];
    me.core.me.show_own_body(true);
    e.run(1.5);
    puppet::Mark wound;
    wound.link = puppet::kTorso, wound.at = {0, 0, 0.15f}, wound.radius = 0.1f, wound.damage = wound.deform = 2;
    me.core.me.add_wounds({&wound, 1});
    e.frame();
    CHECK_EQ(me.scene.of(1, Figure::As::Own).at(0)->paint.size(), size_t(1));
    const Links stood = me.core.me.drawn();
    me.die();
    e.run(0.4);
    CHECK(!me.scene.of(1, Figure::As::Own).at(0)->visible);
    REQUIRE(me.scene.corpses().size() == 1);
    CHECK_EQ(me.scene.corpses()[0]->paint.size(), size_t(1));
    CHECK(near(me.scene.corpses()[0]->links[puppet::kTorso].p, stood[puppet::kTorso].p, 0.03f));  // where I have seen it stand
    me.arrive({6, 0, 6});
    e.run(0.2);
    CHECK(me.scene.of(1, Figure::As::Own).at(0)->visible);
    CHECK(me.scene.of(1, Figure::As::Own).at(0)->paint.empty());
}

// ---- the figures that the game draws of me itself: in the menu on my wrist, and behind the glass

namespace {

bool same(const puppet::Mark& a, const puppet::Mark& b) {
    return a.link == b.link && a.line == b.line && a.at == b.at && a.to == b.to && a.radius == b.radius && a.damage == b.damage && a.deform == b.deform;
}
/// All that is on it is what the others see on me. Behind the glass the sides are the other way round.
bool shows(const MadeUpLikeness& figure, const std::vector<puppet::Mark>& theirs) {
    bool right = figure.skin.size() == theirs.size();
    for (size_t i = 0; right && i < theirs.size(); i++) {
        puppet::Mark is = figure.skin[i];
        if (figure.mirrored()) is.at.x = -is.at.x, is.to.x = -is.to.x;
        right = same(is, theirs[i]);
    }
    return right;
}
puppet::Mark dent(float x) {
    puppet::Mark mark;
    mark.link = puppet::kTorso, mark.at = {x, 0.05f, 0.14f}, mark.radius = 0.095f, mark.deform = 0.97f;
    return mark;
}
/// By a friend: what he has painted on his picture of me.
void struck(Seat& me, float amount, std::span<const puppet::Mark> marks, double now) {
    const Wounds by_him{marks};
    me.core.me.hurt({Hurt::By::Blow, amount, me.core.me.drawn()[puppet::kTorso].point({0, 0, 0.15f}), {0, 0, -3}}, now);
    me.player.health -= amount;
}

}  // namespace

/// They have what all others see on me, whatever it has cost me: a dent of a club is no hole, and the line of a blade is there. Nobody pays for it while nobody looks.
TEST(Own_TheGamesFiguresShowWhatTheOthersSee) {
    Evening e{44, 2, kLine};
    e.run(1);
    e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}); });
    Seat &me = *e.seats[1], &friend_ = *e.seats[0];
    e.run(1.5);
    MadeUpLikeness &wrist = me.scene.wrist(), &glass = me.scene.behind_the_glass();
    const auto theirs = [&]() -> const std::vector<puppet::Mark>& { return friend_.scene.body(1)->paint; };

    // The menu is closed, and has been open once: the game would paint on that figure now, by its own rule.
    wrist.open(true), e.frame(), wrist.open(false);
    const puppet::Mark club = dent(0.05f);
    struck(me, 12, {&club, 1}, e.net.now);
    puppet::Mark cut;
    cut.link = puppet::kTorso, cut.line = true, cut.at = {-0.1f, 0, 0.11f}, cut.to = {0.1f, 0.05f, 0.11f}, cut.radius = cut.to_radius = 0.04f, cut.damage = 1;
    me.core.me.add_wounds({&cut, 1});
    e.run(0.5);
    REQUIRE(theirs().size() == 2);
    CHECK(theirs()[0].damage == 0 && theirs()[0].deform > 0.9f && theirs()[1].line);
    CHECK(wrist.skin.empty() && glass.skin.empty());

    wrist.open(true), glass.open(true);
    e.frame();
    CHECK(shows(wrist, theirs()) && shows(glass, theirs()));
    CHECK(glass.skin[0].at.x < 0 && wrist.skin[0].at.x > 0);

    // While he looks each new one is there in the same frame, and once. One that has no mark of its own leaves none.
    const puppet::Mark another = dent(-0.08f);
    struck(me, 12, {&another, 1}, e.net.now);
    struck(me, 12, {}, e.net.now);
    e.frame();
    CHECK_EQ(wrist.skin.size(), size_t(3));
    e.run(0.5);
    CHECK_EQ(theirs().size(), size_t(3));
    CHECK(shows(wrist, theirs()) && shows(glass, theirs()));
    for (const puppet::Mark& mark : wrist.skin) CHECK(mark.line || mark.damage == 0);

    // A frame without a new wound asks nothing of them.
    const int asked = wrist.asked + glass.asked;
    e.run(1);
    CHECK_EQ(wrist.asked + glass.asked, asked);

    // Healed while the menu is closed: when he opens it, it is clean.
    wrist.open(false);
    me.player.health = 100;
    e.run(0.5);
    CHECK(glass.skin.empty() && wrist.skin.size() == 3);
    wrist.open(true);
    e.frame();
    CHECK(wrist.skin.empty() && theirs().empty());
}

/// Before a session and after it they are the game's: nothing of ours touches them. Whatever the game would have painted in between is on them when it is over.
TEST(Own_TheGamesFiguresAreTheGamesAlone) {
    Alone me;
    for (const auto& likeness : me.scene.likenesses) likeness->open(true), likeness->skin.push_back(dent(0));
    me.shot(puppet::kTorso, {0, 0, 0.15f});
    me.run(0.5);
    me.player.health = 100;
    me.run(0.5);
    CHECK(!me.core.me.paints_my_images());
    for (const auto& likeness : me.scene.likenesses) CHECK(likeness->skin.size() == 1 && likeness->wipes == 0 && likeness->asked == 0);

    Evening e{45, 2, kLine};
    e.run(1);
    e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}); });
    Seat& he = *e.seats[1];
    MadeUpLikeness &wrist = he.scene.wrist(), &glass = he.scene.behind_the_glass();
    wrist.open(true), wrist.skin.push_back(dent(0)), wrist.open(false);  // of an earlier time: nobody else sees that on him
    e.run(1.5);
    CHECK(he.core.me.paints_my_images());
    for (int i = 0; i < 20; i++) {
        const puppet::Mark mark = dent(-0.1f + 0.01f * float(i));
        struck(he, 1, {&mark, 1}, e.net.now);
        e.frame();
    }
    CHECK_EQ(wrist.skin.size(), size_t(1));
    e.leave(0);
    he.core.session(nullptr);
    // The one at which he has looked before has them all, at once. The other one the game would not have painted either: it sleeps.
    CHECK_EQ(wrist.skin.size(), size_t(20));
    CHECK(glass.skin.empty() && glass.wipes == 0);
    CHECK(!he.core.me.paints_my_images());
}

/// His game is open and nobody is there: he plays the stock game. A friend comes, and goes again.
TEST(Own_WithNobodyThereTheFiguresStayTheGames) {
    Evening e{46, 1, kLine};
    e.run(1);
    Seat& me = *e.seats[0];
    me.arrive({});
    e.run(0.1);
    MadeUpLikeness& wrist = me.scene.wrist();
    wrist.open(true), wrist.skin.push_back(dent(0));  // by the game itself
    const puppet::Mark before = dent(0.02f), with = dent(0.06f);
    me.core.me.add_wounds({&before, 1});
    e.run(1);
    CHECK(!me.core.me.paints_my_images());
    CHECK(wrist.skin.size() == 1 && wrist.wipes == 0 && wrist.asked == 0);

    e.join(1);
    e.run(1);
    e.seats[1]->arrive({2, 0, 0});
    e.run(1);
    CHECK(me.core.me.paints_my_images());
    const Doll* seen = e.seats[1]->scene.body(0);
    REQUIRE(seen != nullptr);
    CHECK(wrist.wipes == 1 && shows(wrist, seen->paint) && wrist.skin.size() == 1);

    // While the menu is shut he is struck, and then the friend goes: what is missing is on it at once, and from then on it is the game's.
    wrist.open(false);
    struck(me, 5, {&with, 1}, e.net.now);
    e.run(0.2);
    CHECK_EQ(wrist.skin.size(), size_t(1));
    e.leave(1);
    e.run(15);
    CHECK(!me.core.me.paints_my_images());
    CHECK(wrist.skin.size() == 2 && wrist.wipes == 1);
    const int asked = wrist.asked;
    me.player.health = 100;
    wrist.open(true);
    e.run(1);
    CHECK(wrist.skin.size() == 2 && wrist.asked == asked);  // the game never cleans it
}

/// A hit on my hand, a fall and a laser leave nothing on my body and nothing for the others. The game paints them on its figures of me all the same, and so do they stay.
TEST(Own_WhatLeavesNoWoundIsOnTheGamesFigures) {
    Evening e{47, 2, kLine};
    e.run(1);
    e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}); });
    Seat& me = *e.seats[1];
    me.core.me.show_own_body(true);
    e.run(1.5);
    MadeUpLikeness& wrist = me.scene.wrist();
    wrist.open(true);
    const puppet::Mark club = dent(0.05f);
    struck(me, 5, {&club, 1}, e.net.now);
    Hurt fall{Hurt::By::Other, 20, me.player.feet, {0, -1, 0}};
    fall.cost = 20;
    me.core.me.hurt(fall, e.net.now), me.player.health -= 20;
    Hurt hand{Hurt::By::Blow, 20, me.player.hand[1].palm, {0, 0, -1}};
    hand.spot.link = Spot::kHand, hand.cost = 7;
    me.core.me.hurt(hand, e.net.now), me.player.health -= 7;
    e.run(0.5);
    REQUIRE(wrist.skin.size() == 3);
    CHECK(wrist.skin[1].link == puppet::kLowerLegs && std::fabs(wrist.skin[1].damage - 2) < 0.15f);
    CHECK_MSG(std::fabs(wrist.skin[2].damage - 7 / 5.0f) < 0.15f, "%.2f", double(wrist.skin[2].damage));
    CHECK_EQ(e.seats[0]->scene.body(1)->paint.size(), size_t(1));
    CHECK_EQ(me.scene.of(1, Figure::As::Own).at(0)->paint.size(), size_t(1));
    CHECK_EQ(me.core.me.wounds(), size_t(1));
    e.settled();
    // Healed they go with the others.
    me.player.health = 100;
    e.run(0.5);
    CHECK(wrist.skin.empty());
}

}  // namespace coop::bodies
