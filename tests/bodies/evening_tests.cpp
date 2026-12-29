// Players come, are shot, die, start again, change the scene, take the headset off and leave, in every order that
// a bad network can make of it.
#include "evening.hpp"
#include "game/panel/text.hpp"
#include "game/panel/toasts.hpp"
#include "game/scene/shows.hpp"

namespace coop::bodies {

namespace {

const rep::Way kWire{0.01, 0.005}, kFar{0.06, 0.03, 0.03, 0.01, 0.02, 0.15}, kAwful{0.15, 0.05, 0.1, 0.05, 0.05, 0.4};

Hurt shot(const Seat& at, float amount) {
    return {Hurt::By::Bullet, amount, at.player.eyes.p + Vec3{0.05f, -0.5f, 0.3f}, {0, 0, -400}};
}

}  // namespace

TEST(Evening_TwoPlayersMeet) {
    Evening e{1, 2, kWire};
    e.run(1);
    e.seats[0]->player.worn[local::kOutfit] = 12;
    e.seats[0]->player.worn[local::kBelt] = 13;
    e.seats[0]->player.worn[local::kLeftGlove] = 14;
    e.seats[0]->arrive({0, 0, 0});
    e.seats[1]->arrive({3, 0, 0});
    e.run(3);
    e.settled();
    Seat &host = *e.seats[0], &guest = *e.seats[1];
    Doll* seen = guest.scene.body(0);
    REQUIRE(seen);
    CHECK_EQ(int(seen->outfit[local::kBelt]), int(local::kNothing));  // nobody sees the belt
    CHECK_EQ(int(seen->outfit[local::kLeftGlove]), 14);
    CHECK(near(seen->wrists[1].p, host.player.hand[1].wrist.p, 0.03f));
    CHECK(guest.core.lives().alive == 2);
    Pose head;
    CHECK(guest.core.part_pose(0, kHead, head) && near(head.p, seen->links[puppet::kHead].p));
    CHECK(host.core.part_pose(0, kHead, head));  // my own, for who has a knife in me
    CHECK(guest.core.player_of(host.core.me.entity()) == 0 && host.core.entity_of(1) == guest.core.me.entity());
    // He puts something else on.
    host.player.worn[local::kHat] = 99;
    e.run(1);
    CHECK_EQ(int(guest.scene.body(0)->outfit[local::kHat]), 99);
    e.settled();
}

/// He hangs in a tube, and the others see it let him out, with what he wears; nothing can hit him before all of him is out.
TEST(Evening_OutOfATube) {
    Evening e{41, 2, kWire};
    e.run(1.5);
    Seat &viewer = *e.seats[0], &he = *e.seats[1];
    viewer.arrive({0, 0, 0});
    e.run(2);
    for (int life = 0; life < 2; life++) {
        const Pose exit{{3, 2.5f, 1}, {}};
        he.at = exit.p - Vec3{0, he.height + 0.2f, 0};
        he.going = {};
        he.player.alive = true;
        he.player.health = 100;
        he.core.me.set_life(Life::Arriving);
        e.run(0.1);
        const RemotePlayer* seen = viewer.core.cast.find(1);
        REQUIRE(seen);
        // Where he is is known, and which tube lets him out not yet.
        CHECK(seen->life == Life::Arriving && seen->here && !seen->shown && !seen->comes && !viewer.scene.body(1));
        CHECK(near(seen->eyes.p, exit.p - Vec3{0, 0.2f, 0}, 0.03f));
        float lowest = 0;
        for (int i = 0; i <= 50; i++) {
            const float out = float(i) / 50;
            viewer.scene.births[1] = {exit, out};
            if (i == 45) he.core.me.set_life(Life::Alive);  // his word comes before the picture
            e.frame();
            Doll* body = viewer.scene.body(1);
            REQUIRE(body);
            seen = viewer.core.cast.find(1);
            CHECK(seen->shown && seen->comes && !seen->can_be_hit());
            CHECK(!viewer.scene.around[1].shapes && !viewer.scene.around[1].tag && !viewer.scene.around[1].blocker.on);
            Pose chest;
            CHECK(viewer.core.part_pose(1, puppet::kTorso, chest) && chest == body->links[puppet::kTorso]);  // for what hangs on him
            for (const Pose& link : body->links) CHECK(link.p.y < exit.p.y + puppet::kInTheOpening + 0.001f);
            CHECK(body->wrists[1].p.y < exit.p.y + puppet::kInTheOpening + 0.001f);
            lowest = exit.p.y - body->links[puppet::kLowerLegs].p.y;
            CHECK_MSG(std::fabs(lowest - (1.8f * out - puppet::kInTheOpening)) < 0.25f, "%.2f of him: his legs are %.2f m below the opening", out, lowest);
        }
        CHECK(viewer.core.lives().alive == 2);
        viewer.scene.births.clear();
        e.frame();
        seen = viewer.core.cast.find(1);
        CHECK(seen->shown && !seen->comes && seen->can_be_hit() && viewer.scene.around[1].shapes);
        he.at = {3, 0, 1};
        e.run(1.5);
        e.settled();
        // And once more, after a death: what comes out of the tube is a clean body, and the old one lies where it was.
        if (life) break;
        he.core.me.hurt(shot(he, 60), e.net.now);
        he.die();
        e.run(9);
        CHECK(viewer.scene.corpses().size() == 1 && !viewer.scene.body(1));
    }
    CHECK(viewer.scene.corpses().size() == 1 && viewer.scene.body(1)->paint.empty());
}

/// The game puts him into it from above, and his hands stay on top of it until he has fallen: that is not to be seen.
TEST(Evening_HisHandsLieOnTheTube) {
    Evening e{43, 2, kWire};
    e.run(1.5);
    Seat &viewer = *e.seats[0], &he = *e.seats[1];
    viewer.arrive({0, 0, 0});
    e.run(2);
    const Pose exit{{3, 2.5f, 1}, {}};
    he.at = exit.p - Vec3{0, he.height + 0.2f, 0};
    he.reach = {0, 1.55f, -0.2f};  // the right one: a metre above his eyes
    he.player.alive = true;
    he.player.health = 100;
    he.core.me.set_life(Life::Arriving);
    e.run(0.1);
    Vec3 before{};
    const auto look_at_him = [&](const char* when) {
        e.frame();
        const Doll* body = viewer.scene.body(1);
        REQUIRE(body);
        const Vec3 right = body->wrists[1].p, middle = body->links[puppet::kTorso].p;
        CHECK_MSG(distance(right, middle) < 1.1f, "%s his hand is %.2f m from him", when, distance(right, middle));
        if (length_sq(before) > 0) CHECK_MSG(distance(right, before) < 0.2f, "%s his hand jumps by %.2f m", when, distance(right, before));
        before = right;
        return right;
    };
    for (int i = 0; i <= 50; i++) {
        viewer.scene.births[1] = {exit, float(i) / 50};
        if (i == 46) he.core.me.set_life(Life::Alive);
        const Vec3 hand = look_at_him("on his way out");
        // What he has in it goes with it.
        Vec3 moved;
        REQUIRE(viewer.core.cast.in_tube(1, 1, moved) == InTube::Comes);
        CHECK(distance(he.player.hand[1].wrist.p + moved, hand) < 0.05f);
    }
    viewer.scene.births.clear();
    // He falls, and after a third of a second they are let go.
    for (int i = 0; i < 40; i++) {
        he.at.y = std::max(he.at.y - 0.03f, 0.0f);
        if (i == 20) he.reach = {};
        look_at_him("falling");
    }
    e.run(1.5);
    e.settled();
    CHECK(near(viewer.scene.body(1)->wrists[1].p, he.player.hand[1].wrist.p, 0.03f));
    Vec3 moved;
    CHECK(viewer.core.cast.in_tube(1, 1, moved) == InTube::No);
}

namespace {

/// The game hangs him in the tube by his feet, or puts him on the floor below it.
struct Hangs {
    const char* how;
    float eyes_below = puppet::kEyesBelow, height = 1.7f;
    Vec3 reach{};         // of his right hand
    bool caught = false;  // only until it is free: something solid of the tube has held it up
};

/// His tube begins to let him out while he is still dead: a clean body, that nobody takes for his old one and that is none if he does not come.
void born_again(const Hangs& hangs) {
    Evening e{42, 2, kWire};
    e.run(1.5);
    Seat &viewer = *e.seats[0], &he = *e.seats[1];
    he.player.worn[local::kOutfit] = 12;
    viewer.arrive({0, 0, 0});
    he.arrive({30, -8, 20});  // somewhere else, and deeper
    e.run(3);
    he.core.me.hurt(shot(he, 60), e.net.now);
    he.die();
    e.run(8.8);
    REQUIRE(viewer.scene.corpses().size() == 1);
    const Pose exit{{3, 2.5f, 1}, {}};  // the game turns him to where it lets him out
    const auto comes = [&](float out) -> Doll* {
        viewer.scene.births[1] = {exit, out};
        e.frame();
        return viewer.scene.body(1);
    };
    // For nothing at first.
    for (int i = 0; i <= 30; i++) CHECK(comes(float(i) * 0.02f));
    viewer.scene.births.clear();
    e.run(0.1);
    CHECK(!viewer.scene.body(1) && viewer.scene.corpses().size() == 1);

    // From frame to frame: how far his links and his hands go. His hands stay with him, also when he says for the first time where he has them.
    puppet::Links before{};
    Pose hands_before[local::kHands];
    const auto even = [&](const Doll& body, float out) {
        for (int i = 0; i < puppet::kLinks && out > 0; i++) {
            const float moves = distance(before[size_t(i)].p, body.links[size_t(i)].p);
            CHECK_MSG(moves < 0.08f, "%s, %.2f of him are out: link %d jumps by %.2f m", hangs.how, out, i, moves);
        }
        for (int h = 0; h < local::kHands; h++) {
            const Pose hand = body.wrists[h];
            const float off = distance(hand.p, puppet::upper_joint(body.links[puppet::kTorso]));
            const float moves = distance(hands_before[h].p, hand.p), turns = degrees_between(hands_before[h].q, hand.q);
            CHECK_MSG(off < 0.85f, "%s, %.2f of him are out: a hand is %.2f m from his shoulders", hangs.how, out, off);
            if (out > 0) CHECK_MSG(moves < 0.08f && turns < 30, "%s, %.2f of him are out: a hand jumps by %.2f m and %.0f degrees", hangs.how, out, moves, turns);
            hands_before[h] = hand;
        }
        before = body.links;
    };
    const auto look_at_him = [&](float out) {
        Doll* body = comes(out);
        REQUIRE(body);
        CHECK(body->paint.empty() && body->outfit[local::kOutfit] == 12);
        const RemotePlayer* seen = viewer.core.cast.find(1);
        CHECK(seen->comes && !seen->can_be_hit() && viewer.scene.corpses().size() == 1);
        CHECK(!viewer.scene.around[1].shapes && !viewer.scene.around[1].tag && !viewer.scene.around[1].blocker.on);
        for (int i = 0; i < puppet::kLinks; i++)  // (Who crouches has his legs before him.)
            CHECK_MSG(std::hypot(body->links[size_t(i)].p.x - exit.p.x, body->links[size_t(i)].p.z - exit.p.z) < (hangs.height < 1 && out > 0.7f ? 1.15f : 0.5f), "%s: link %d is not at the tube", hangs.how, i);
        even(*body, out);
    };
    // Two seconds, as an enemy; after 1.2 he is up again, and some frames later in his tube.
    int frames = 0;
    for (; frames <= 86; frames++) look_at_him(float(frames) / 144);
    CHECK(viewer.core.lives().dead == 1);
    he.player.alive = true;
    he.player.health = 100;
    he.height = hangs.height;
    he.reach = hangs.reach;
    he.turns = look(40, 60);
    he.at = exit.p - Vec3{0, he.height + hangs.eyes_below, 0};
    he.core.me.set_life(Life::Waiting);
    for (int i = 0; i < 3; i++) look_at_him(0.6f);
    he.core.me.set_life(Life::Arriving);
    // The tube lets him go, and he falls. Whoever has his head in it is pulled out of it by the game at once.
    float speed = 0;
    const auto falls = [&] {
        if (he.at.y + he.height > exit.p.y - puppet::kEyesBelow + 0.01f) return void(he.at.y -= 0.25f);
        speed += 9.81f / 72;
        he.at.y = std::max(he.at.y - speed / 72, 0.0f);
    };
    for (const int in = frames; frames < 144; frames++) {
        if (hangs.caught && frames == in + 13) he.reach = {};
        if (frames == 140) he.core.me.set_life(Life::Alive);
        if (frames >= 140) falls();
        look_at_him(float(frames) / 144);
    }
    viewer.scene.births.clear();
    for (int i = 0; i < 50; i++) {
        falls();
        e.frame();
        Doll* body = viewer.scene.body(1);
        REQUIRE(body);
        even(*body, 1);
        const RemotePlayer* seen = viewer.core.cast.find(1);
        CHECK(seen->shown && seen->can_be_hit() && viewer.scene.around[1].shapes);
        CHECK_MSG(viewer.scene.around[1].tag == (i >= 29), "%s: his name %d frames after he is out: %d", hangs.how, i, int(viewer.scene.around[1].tag));
        if (i >= 10) CHECK_MSG(near(seen->eyes.p, he.player.eyes.p, 0.35f), "%s: he is drawn %.2f m from where he is", hangs.how, distance(seen->eyes.p, he.player.eyes.p));
    }
    he.at = {3, 0, 1};
    e.run(1.5);
    e.settled();
    CHECK(viewer.scene.corpses().size() == 1 && viewer.scene.around[1].tag);
}

}  // namespace

TEST(Evening_BornAgain) {
    for (const Hangs& hangs : {Hangs{"standing"}, Hangs{"crouched with the stick", 1.2f, 0.6f}, Hangs{"moving by teleport", 0.8f}, Hangs{"playing sitting", -0.25f, 1.6f},
                               Hangs{"with a hand before his eyes", puppet::kEyesBelow, 1.7f, {-0.1f, 0.45f, 0.1f}}, Hangs{"sitting, with a hand held up by the tube", -0.25f, 1.6f, {-0.2f, 0.5f, -0.2f}, true}})
        born_again(hangs);
}

/// The feature that says how much of him is out (scene::Show) before the one that draws him, over lines as they are between two homes: from the first
/// moment on he is seen without a gap, goes evenly and looks to where the tube lets him out, falls like anybody, and when he can be hit he is whole.
TEST(Evening_OutOfATubeOverALine) {
    const rep::Way lines[] = {{.latency = 0.003, .jitter = 0.002, .loss = 0.002}, {.latency = 0.03, .jitter = 0.015, .loss = 0.005}, {.latency = 0.06, .jitter = 0.05, .loss = 0.03}, {.latency = 0.12, .jitter = 0.08, .loss = 0.05}};
    for (const rep::Way& line : lines)
        for (u64 seed = 1; seed <= 24; seed++) {
            const bool sits = seed % 2;  // his head is in the tube, and the game pulls it out of it when he has fallen a little already
            Evening e{seed, 2, line};
            Seat &viewer = *e.seats[0], &he = *e.seats[1];
            if (sits) he.height = 1.6f;
            e.run(2);
            viewer.arrive({0, 0, 0});
            he.arrive({1.5f, 0, 6});
            e.run(3);
            const Pose exit{{3, 2.5f, 1}, {}};
            scene::Show show;
            float jumps = 0, twists = 0;
            int hidden = 0, whole = 0;
            puppet::Links before{};
            bool seen_before = false;
            const auto frame = [&] {
                const RemotePlayer* seen = viewer.core.cast.find(1);
                constexpr scene::Life kAs[] = {scene::Life::Waiting, scene::Life::Arriving, scene::Life::Alive, scene::Life::Dead, scene::Life::Leaving};
                show.update(seen ? kAs[int(seen->life)] : scene::Life::None, Evening::kFrame);
                if (show.in_a_tube() ? seen->here && std::hypot(seen->feet.x - exit.p.x, seen->feet.z - exit.p.z) < 0.5f : show.back_soon(1)) show.comes_out_of(exit);
                viewer.scene.births.clear();
                if (show.birth()) viewer.scene.births[1] = *show.birth();
                e.frame();
                const Doll* body = viewer.scene.body(1);
                if (show.birth() && body)
                    for (const puppet::Links& links = body->links; const Pose& link : links) twists = std::max(twists, degrees_between(yaw_towards(link.q * kZ), {}));
                if (seen_before && body)
                    for (size_t i = 0; i < before.size(); i++) jumps = std::max(jumps, distance(before[i].p, body->links[i].p));
                hidden += seen_before && !body;
                whole += viewer.scene.around[1].shapes;
                seen_before = body != nullptr;
                if (body) before = body->links;
            };
            he.die();
            for (int i = 0; i < 600; i++) frame();
            CHECK(!viewer.scene.body(1));
            hidden = whole = 0, jumps = twists = 0;
            for (int i = 0; i < 120; i++) frame();
            he.player.alive = true, he.player.health = 100;
            he.at = exit.p - Vec3{0, he.height + (sits ? -0.25f : puppet::kEyesBelow), 0};
            he.stuck_in_tube = sits;
            he.core.me.set_life(Life::Waiting);
            for (int i = 0; i < 3; i++) frame();
            he.core.me.set_life(Life::Arriving);
            for (int i = 0; i < 58; i++) frame();
            CHECK_EQ(whole, 0);
            he.core.me.set_life(Life::Alive);
            float speed = 0;
            for (int i = 0; i < 60; i++) {
                speed += 9.81f / 72;
                he.at.y = std::max(he.at.y - speed / 72 - (sits && i == 9 ? 0.4f : 0), 0.0f);
                if (i == 11 && seed % 4 == 1) e.outage(1, 0.1);  // and what he does after that is late
                frame();
            }
            CHECK_MSG(hidden == 0 && jumps < 0.12f && twists < 40, "%.0f ms, seed %llu: he is gone for %d frames, jumps by %.2f m, is turned by %.0f degrees", line.latency * 1000, static_cast<unsigned long long>(seed), hidden, jumps, twists);
            CHECK_MSG(whole > 15, "%.0f ms, seed %llu: he can be hit for %d of the 60 frames after he is out", line.latency * 1000, static_cast<unsigned long long>(seed), whole);
        }
}

TEST(Evening_TornApart) {
    Evening e{4, 2, kWire};
    e.run(1.5);
    for (int p = 0; p < 2; p++) e.seats[size_t(p)]->arrive({float(p) * 3, 0, 0});
    e.run(3);
    Seat &viewer = *e.seats[0], &victim = *e.seats[1];
    const auto into = [&](int link, float energy, float amount) {
        Pose at;
        REQUIRE(victim.core.part_pose(1, link, at));
        victim.core.me.hurt({Hurt::By::Bullet, amount, at.p + Vec3{0, 0, 0.15f}, {0, 0, -600}, {{at.p + Vec3{0, 0, 0.15f}, {0, 0, -600}, energy}}}, e.net.now);
    };
    const auto dies = [&] {
        victim.player.health = 0;
        victim.die();
    };
    // Shot at the whole evening, and healed again each time. Then he falls from a roof: in one piece.
    for (int i = 0; i < 12; i++) {
        into(puppet::kHead, 2000, 40);
        victim.player.health = i % 3 ? 60.0f : 80.0f;
        e.run(0.2);
        victim.player.health = i % 3 ? 85.0f : 100.0f;
        e.run(0.2);
    }
    e.run(1);
    dies();
    e.run(0.5);
    REQUIRE(viewer.scene.corpses().size() == 1);
    CHECK_EQ(int(viewer.scene.corpses()[0]->burst), 0);

    // He steps on a mine. The pressure kills him, and in the same frame its fragments reach somebody who is dead already.
    e.run(8);
    victim.arrive({3, 0, 0});
    e.run(3);
    for (int i = 0; i < 2; i++) victim.core.me.hurt({Hurt::By::Blast, 250, {}, {0, 1, 0.2f}}, e.net.now);
    dies();
    into(puppet::kLowerLegs, 10000, 0);
    into(puppet::kUpperLegs, 10000, 0);
    e.run(0.5);
    REQUIRE(viewer.scene.corpses().size() == 2);
    const Doll& corpse = *viewer.scene.corpses()[1];
    CHECK_EQ(int(corpse.burst), 1 << puppet::kLowerLegs | 1 << puppet::kUpperLegs);
    CHECK_MSG(corpse.motions[puppet::kTorso].velocity.y > 0.3f, "%.2f m/s", corpse.motions[puppet::kTorso].velocity.y);  // and it throws him: not his last fragment
    e.run(1);
    REQUIRE(victim.scene.corpses().size() == 2);
    CHECK_EQ(victim.scene.corpses()[1]->burst, corpse.burst);

    // A step away from his face. Its fragments meet the shape of his head and that of his body, and both of them reach up to the
    // same link: that has to bear this grenade once, and holds.
    e.run(8);
    victim.arrive({3, 0, 0});
    e.run(3);
    Pose head;
    REQUIRE(victim.core.part_pose(1, puppet::kHead, head));
    const Vec3 grenade = head.p + Vec3{0, 0, 0.8f};
    const auto fragment = [&](float up) {
        const Vec3 at = head.p + Vec3{0, up, 0.15f};
        victim.core.me.hurt({Hurt::By::Bullet, 60, at, {0, 0, -600}, {{at, normalized(at - grenade), 400, grenade, 196000}}}, e.net.now);
    };
    for (int i = 0; i < 2; i++) victim.core.me.hurt({Hurt::By::Blast, 250, {}, {0, 0, -1}}, e.net.now);
    fragment(-0.2f);
    fragment(0.05f);
    dies();
    e.run(0.5);
    REQUIRE(viewer.scene.corpses().size() == 2);  // the first one is gone
    CHECK_EQ(int(viewer.scene.corpses()[1]->burst), 0);
    // The next one comes at once after it. That is another one.
    e.run(8);
    victim.arrive({3, 0, 0});
    e.run(3);
    REQUIRE(victim.core.part_pose(1, puppet::kHead, head));
    fragment(0);
    e.frame();
    e.frame();
    fragment(0);
    dies();
    e.run(0.5);
    CHECK_EQ(int(viewer.scene.corpses().back()->burst), 1 << puppet::kHead);
    e.run(20);
    e.settled();
}

TEST(Evening_DeathAndASecondLife) {
    // Something is sent in every second frame: he dies in one of these, and in one between them.
    for (int round = 0; round < 4; round++) {
        Evening e{2, 3, round < 2 ? kWire : kFar};
        e.run(1.5);
        for (int p = 0; p < 3; p++) e.seats[size_t(p)]->arrive({float(p) * 3, 0, 0});
        e.run(3);
        Seat& victim = *e.seats[1];
        victim.going = {0, 0, 2};
        e.run(1);
        if (round % 2) e.frame();
        // A rifle: a wound at first, then the end of him.
        for (int i = 0; i < 2; i++) {
            victim.core.me.hurt(shot(victim, 60), e.net.now);
            victim.player.health -= 50;
            if (victim.player.health <= 0) {
                victim.core.me.strain(puppet::kUpperLegs, 120, 0);
                victim.die();
            }
            e.run(0.5);
        }
        CHECK(victim.core.me.life() == Life::Dead);
        for (int p : {0, 2}) {
            Seat& viewer = *e.seats[size_t(p)];
            CHECK(!viewer.scene.body(1));
            REQUIRE(viewer.scene.corpses().size() == 1);
            const Doll& corpse = *viewer.scene.corpses()[0];
            CHECK_EQ(corpse.paint.size(), size_t(3));  // with the wound that killed him, and the stump
            CHECK(corpse.burst == 1 << puppet::kUpperLegs && corpse.shot_off == corpse.burst);
            const float along = corpse.motions[puppet::kHead].velocity.z;
            CHECK_MSG(along > 1.2f && along < 2.4f, "%.2f m/s", along);  // he was walking
            const float chest = corpse.motions[puppet::kTorso].velocity.z;  // the bullet came from the front
            CHECK_MSG(along - chest > 0.12f && along - chest < 0.4f, "%.2f m/s slower", along - chest);
            CHECK(!viewer.scene.around[1].shapes && !viewer.scene.around[1].tag && !viewer.scene.around[1].blocker.on);
        }
        // On his own machine his body lies there too, once it is built.
        e.run(1);
        REQUIRE(victim.scene.corpses().size() == 1);
        CHECK(victim.scene.corpses()[0]->as == Figure::As::Fallen && victim.scene.corpses()[0]->paint.size() == 3);
        // Somebody shoots it to pieces: only here.
        for (int i = 0; i < 3; i++) {
            puppet::Hit hit;
            hit.leaf = puppet::Leaf::DamageIntegrity;
            hit.link = puppet::kHead;
            hit.amount = 40;
            victim.scene.corpses()[0]->hits = {hit};
            CHECK(!(victim.scene.corpses()[0]->burst >> puppet::kHead & 1));
            e.frame();
            victim.scene.corpses()[0]->hits.clear();
        }
        CHECK_EQ(int(victim.scene.corpses()[0]->shot_off), 1 << puppet::kUpperLegs | 1 << puppet::kHead);
        CHECK(!(e.seats[0]->scene.corpses()[0]->burst >> puppet::kHead & 1));
        CHECK(e.seats[0]->core.lives().dead == 1 && e.seats[0]->core.lives().alive == 2);
        // The game's own figures of him show what he has died of until he lives again. One of them he is just looking at.
        MadeUpLikeness& wrist = victim.scene.wrist();
        wrist.open(true);
        e.run(0.1);
        CHECK_EQ(wrist.skin.size(), size_t(2));
        const int wiped = wrist.wipes;
        e.run(8);
        e.settled();
        victim.arrive({3, 0, -20});
        CHECK(e.seats[0]->scene.corpses().size() == 1);
        e.run(2);
        e.settled();  // a clean body at the new place
        CHECK(wrist.skin.empty() && wrist.wipes == wiped + 1);
        CHECK(e.seats[0]->scene.corpses().size() == 1 && e.seats[0]->scene.body(1)->paint.empty());
        e.run(16);
        e.each([](Seat& s) { CHECK_EQ(s.scene.corpses().size(), size_t(0)); });
        e.settled();
    }
}

TEST(Evening_WhoComesLateSeesWoundsButNoOldDeaths) {
    Evening e{3, 3, kFar};
    e.run(1.5);
    e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}); });
    e.run(2);
    Seat &hurt = *e.seats[1], &dead = *e.seats[2];
    for (int i = 0; i < 5; i++) hurt.core.me.hurt(shot(hurt, 10), e.net.now), hurt.player.health -= 10;
    dead.die();
    e.run(2);
    e.join(3);
    e.run(4);
    Seat& late = *e.seats[3];
    late.arrive({-4, 0, 0});
    e.run(1);
    e.settled();
    CHECK_EQ(late.scene.body(1)->paint.size(), size_t(5));
    CHECK_EQ(late.scene.body(1)->splashes, 0);
    CHECK_EQ(e.seats[0]->scene.body(1)->splashes, 5);
    CHECK(late.scene.corpses().empty());
    CHECK(late.core.cast.find(2)->life == Life::Dead);
    // Healed: no wounds anywhere.
    hurt.player.health = 100;
    e.run(1);
    CHECK(late.scene.body(1)->paint.empty() && e.seats[0]->scene.body(1)->paint.empty());
    e.settled();
}

TEST(Evening_MyKnifeInHim) {
    Evening e{4, 3, kFar};
    e.run(1.5);
    e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}); });
    e.run(2);
    Seat &victim = *e.seats[1], &attacker = *e.seats[2];
    puppet::Mark cut;
    cut.line = true;
    cut.at = {-0.1f, 0, 0.1f};
    cut.to = {0.1f, 0.05f, 0.1f};
    cut.radius = cut.to_radius = 0.06f;
    cut.damage = 1;
    cut.bleeding = 5;
    Doll* here = attacker.scene.body(1);
    here->paint.push_back(cut);  // by the game, at once
    attacker.core.cast.painted_here(1, cut, e.net.now);
    e.run(0.1);
    {
        const puppet::Mark marks[] = {cut};
        const Wounds known{marks};
        victim.core.me.hurt({Hurt::By::Blow, 20, victim.player.eyes.p, {0, 0, 1}}, e.net.now);
        victim.player.health = 80;
    }
    e.run(1);
    CHECK_EQ(here->paint.size(), size_t(1));
    CHECK(here->bleeds > 3);
    CHECK_EQ(e.seats[0]->scene.body(1)->paint.size(), size_t(1));
    e.settled();
}

/// The network stops, and he is shot in that moment. The others see him stand, and hear of it a while later: he falls like
/// somebody who was walking.
TEST(Evening_ShotWhileNothingIsHeard) {
    for (int p = 0; p < 3; p += 2) {
        Evening e{7, 3, kWire};
        e.run(1.5);
        for (int s = 0; s < 3; s++) e.seats[size_t(s)]->arrive({float(s) * 3, 0, 0});
        e.run(3);
        Seat &victim = *e.seats[1], &viewer = *e.seats[size_t(p)];
        victim.going = {0, 0, 2};
        e.run(1);
        e.outage(1, 0.35);
        e.run(0.05);
        victim.core.me.hurt(shot(victim, 100), e.net.now);
        victim.die();
        e.run(0.2);
        CHECK(viewer.scene.body(1) && viewer.scene.corpses().empty());  // he stands there
        e.run(0.8);
        REQUIRE(viewer.scene.corpses().size() == 1);
        const float along = viewer.scene.corpses()[0]->motions[puppet::kHead].velocity.z;
        CHECK_MSG(along > 1.2f && along < 2.4f, "player %d: %.2f m/s", p, along);
    }
}

/// A corpse stays as it was when it fell: nobody shows it later, or gives it its colours back.
TEST(Evening_HisCorpseIsSeenByWhoDidNotSeeHim) {
    // My eyes are in his head, so I do not see him. He dies, and I step back.
    for (const float apart : {0.0f, 0.1f, 1.0f}) {
        Evening e{7, 2, kWire};
        e.run(1.5);
        Seat &viewer = *e.seats[0], &he = *e.seats[1];
        viewer.arrive({0, 0, 0});
        he.arrive({apart, 0, 0});
        e.run(3);
        CHECK((viewer.scene.body(1) != nullptr) == (apart > 0.5f));
        he.core.me.hurt(shot(he, 60), e.net.now);
        he.die();
        e.run(1);
        viewer.at = {5, 0, 0};
        e.run(1);
        const auto lying = viewer.scene.corpses();
        REQUIRE(lying.size() == 1);
        CHECK_MSG(lying[0]->visible && !lying[0]->pale, "%.1f m apart: to be seen %d, grey %d", apart, lying[0]->visible, lying[0]->pale);
    }
    // Nothing is heard of him for so long that he is grey, and he dies meanwhile.
    for (u64 seed = 1; seed <= 20; seed++) {
        Evening e{seed, 3, kWire};
        e.run(1.5);
        for (int p = 0; p < 3; p++) e.seats[size_t(p)]->arrive({float(p) * 3, 0, 0});
        e.run(3);
        Seat& he = *e.seats[1];
        e.outage(1, 3.3 + double(seed) * 0.06);
        e.run(1 + double(seed % 7) * 0.3);
        he.core.me.hurt(shot(he, 60), e.net.now);
        he.die();
        e.run(8);
        for (const int viewer : {0, 2})
            for (const Doll* d : e.seats[size_t(viewer)]->scene.corpses()) CHECK_MSG(d->visible && !d->pale, "seed %d, player %d: to be seen %d, grey %d", int(seed), viewer, d->visible, d->pale);
    }
}

/// Whoever comes back into a level in which he is out is dead at once. Nothing of him falls down, with the others or with him, and nobody hears him cry. How
/// often he has died the others hear, also when it comes a frame later than the death itself.
TEST(Evening_WhoComesBackOnlyToWatchLeavesNoBody) {
    Evening e{8, 2, kWire};
    e.run(1.5);
    Seat &viewer = *e.seats[0], &he = *e.seats[1];
    viewer.arrive({0, 0, 0});
    he.at = {3, 0, 0};
    e.run(2);
    CHECK(viewer.core.cast.find(1) && viewer.core.cast.find(1)->life == Life::Waiting);
    he.player.alive = false;
    he.core.me.lie_down(4);
    e.run(2);
    const RemotePlayer* seen = viewer.core.cast.find(1);
    REQUIRE(seen);
    CHECK(seen->life == Life::Dead && seen->deaths == 4 && !seen->shown);
    CHECK(viewer.scene.corpses().empty() && he.scene.corpses().empty() && he.scene.cries.empty());
    // He gets up all the same, and dies like anybody else.
    he.arrive({3, 0, 0});
    e.run(1);
    he.die();
    e.run(0.02);
    CHECK_EQ(int(he.core.me.life()), int(Life::Dead));
    he.core.me.set_life(Life::Dead, 5);
    e.run(1);
    CHECK(viewer.scene.corpses().size() == 1 && he.scene.corpses().size() == 1 && he.scene.cries.size() == 1);
    CHECK_EQ(viewer.core.cast.find(1)->deaths, 5);
}

TEST(Evening_HeadsetOff) {
    Evening e{5, 2, kWire};
    e.run(1);
    e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}); });
    e.run(2);
    Seat &host = *e.seats[0], &away = *e.seats[1];
    away.still = true;
    e.outage(1, 20);
    e.run(5);
    CHECK(host.core.cast.find(1)->silent && host.scene.body(1)->pale);
    CHECK(!host.scene.around[1].shapes && !host.scene.around[1].blocker.on && host.scene.around[1].tag);
    CHECK(host.scene.around[1].tagged.away);
    CHECK(!host.core.cast.find(1)->targetable());
    CHECK(host.core.lives().away == 1 && host.core.lives().alive == 1);
    e.run(15.5);
    away.still = false;
    away.at = {8, 0, 0};  // he has walked about with the headset in his hand
    e.run(3);
    e.settled();
}

/// A power, the menu, whether he plays sitting: each of it alone is known to everybody else.
TEST(Evening_WhatAPlayerSaysOfHimself) {
    Evening e{17, 3, kWire};
    e.run(1);
    e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}); });
    e.run(1);
    local::Player& he = e.seats[1]->player;
    for (const int said : {0, 1, 2, 4, 8, 15, 0}) {
        he.ghost = said & 1, he.quad_damage = said & 2, he.in_menu = said & 4, he.sits = said & 8;
        e.run(0.5);
        for (const int i : {0, 2}) {
            const RemotePlayer& seen = *e.seats[size_t(i)]->core.cast.find(1);
            CHECK_EQ(int(seen.ghost) | int(seen.quad_damage) << 1 | int(seen.in_menu) << 2 | int(seen.sits) << 3, said);
        }
    }
}

/// Everybody is as tall as he has calibrated himself, at once and on every machine. When he lifts his headset he gets no longer.
TEST(Evening_AsTallAsHeHasSet) {
    Evening e{51, 3, kWire};
    e.run(1);
    constexpr float kTalls[] = {1.45f, 1.6f, 1.8f};
    e.each([&](Seat& s) {
        s.height = s.player.calibrated = kTalls[s.id];
        s.down = 0;
        s.arrive({float(s.id) * 2, 0, 0});
    });
    e.run(2);
    // On his own machine: where the others see him and bullets meet him.
    const auto everywhere = [&](const Seat& he, auto&& f) { e.each([&](Seat& s) { f(s.id == he.id ? s.scene.mine->links : s.scene.body(he.id)->links); }); };
    const auto stands = [&](const Seat& he, float tall, float above) {
        everywhere(he, [&](const puppet::Links& links) {
            CHECK_MSG(std::fabs(legs_of(links) - (tall - 0.8f)) < 0.002f, "%.2f m tall, and his legs are %.3f m high", tall, legs_of(links));
            const float feet = puppet::lower_joint(links[puppet::kLowerLegs]).y - he.at.y - 0.1f;
            CHECK_MSG(std::fabs(feet - above) < 0.002f, "%.2f m tall: his feet are %.3f m above the ground, and not %.3f", tall, feet, above);
        });
    };
    e.each([&](Seat& he) { stands(he, kTalls[he.id], 0); });
    Seat& he = *e.seats[1];
    for (const float more : {0.01f, 0.25f, 0.6f}) {
        he.height = 1.6f + more;
        e.run(0.7);
        stands(he, 1.6f, more);
    }
    // He goes down by a hand: he bends, and stays as long as he is.
    he.height = 1.45f;
    e.run(0.7);
    everywhere(he, [&](const puppet::Links& links) { CHECK(legs_of(links) < 0.75f && puppet::lower_joint(links[puppet::kLowerLegs]).y < 0.105f); });
    // He calibrates himself again, twice, and then he sits down. His feet get there within a second, without a jerk.
    he.height = 1.75f;
    e.run(0.7);
    const auto changes = [&](float tall, float above) {
        std::vector<puppet::Links> before;
        everywhere(he, [&](const puppet::Links& links) { before.push_back(links); });
        for (int i = 0; i < 72; i++) {
            e.frame();
            size_t n = 0;
            everywhere(he, [&](const puppet::Links& links) {
                const float moved = distance(puppet::lower_joint(links[0]), puppet::lower_joint(before[n][0]));
                CHECK_MSG(moved < 0.03f, "his feet move by %.0f mm in one frame", moved * 1000);
                before[n++] = links;
            });
        }
        stands(he, tall, above);
    };
    he.player.calibrated = 1.754f;
    changes(1.75f, 0);
    he.player.calibrated = 1.4f;
    changes(1.4f, 0.35f);
    he.player.sits = true;
    changes(1.6f, 0.15f);
    he.player.sits = false;
    he.player.calibrated = 1.75f;
    changes(1.75f, 0);
    // Who comes later sees him so from the first moment on.
    e.join(3);
    for (int i = 0; i < 72 * 4 && !e.seats[3]->scene.body(1); i++) e.frame();
    REQUIRE(e.seats[3]->scene.body(1));
    CHECK_MSG(std::fabs(legs_of(e.seats[3]->scene.body(1)->links) - 0.95f) < 0.002f, "%.3f m", legs_of(e.seats[3]->scene.body(1)->links));
    // His corpse is as long as he was, and so is he who comes out of a tube before he has said how he hangs there.
    he.die();
    e.run(0.5);
    for (const int i : {0, 1, 2}) {
        REQUIRE(e.seats[size_t(i)]->scene.corpses().size() == 1);
        const float legs = legs_of(e.seats[size_t(i)]->scene.corpses()[0]->links);
        CHECK_MSG(std::fabs(legs - 0.95f) < 0.002f, "the legs of his corpse are %.3f m long at %d", legs, i);
    }
    e.run(8);
    e.seats[0]->scene.births[1] = {{{3, 2.5f, 1}, {}}, 0.999f};
    e.frame();
    REQUIRE(e.seats[0]->scene.body(1));
    CHECK_MSG(std::fabs(legs_of(e.seats[0]->scene.body(1)->links) - 0.95f) < 0.01f, "%.3f m", legs_of(e.seats[0]->scene.body(1)->links));
    e.seats[0]->scene.births.clear();
}

/// He calibrates himself anew, and is shot in the next moment, or a tube is just letting him out. He is as tall in everything as he is seen at that
/// moment: his corpse begins where he stood, here and on his own machine, and nothing of him jumps below the tube.
TEST(Evening_WhoGrowsHasOneHeight) {
    const std::pair<float, float> changes[] = {{1.3f, 1.8f}, {1.8f, 1.3f}, {1.6f, 1.75f}};
    for (const auto& [from, to] : changes) {
        Evening e{54, 2, kWire};
        e.run(1);
        Seat &he = *e.seats[1], &one = *e.seats[0];
        he.player.calibrated = from, he.height = 1.7f, he.down = 0;
        he.arrive({3, 0, 0});
        e.run(2);
        he.player.calibrated = to;
        e.run(0.1);
        const puppet::Links own = he.core.me.drawn();
        puppet::Links seen = one.scene.body(1)->links;
        he.die();
        for (int i = 0; i < 72 && (one.scene.corpses().empty() || he.scene.corpses().empty()); i++) {
            if (const Doll* body = one.scene.body(1)) seen = body->links;
            e.frame();
        }
        REQUIRE(one.scene.corpses().size() == 1 && he.scene.corpses().size() == 1);
        // Of the smallest the corpse is a little longer than he was (Figure_FallsWithClosedJoints).
        const float theirs = most_apart(seen, one.scene.corpses()[0]->links), mine = most_apart(own, he.scene.corpses()[0]->links);
        CHECK_MSG(theirs < 0.05f && mine < 0.05f, "%.2f to %.2f m: a joint of his corpse is %.0f cm from where it was, and %.0f on his own machine", from, to, theirs * 100, mine * 100);
    }
    for (const auto& [from, to] : changes) {
        Evening e{55, 2, kWire};
        e.run(1);
        Seat &he = *e.seats[1], &one = *e.seats[0];
        const Pose exit{{3, 2.5f, 1}, {}};
        he.player.calibrated = from, he.down = 0;
        he.at = exit.p - Vec3{0, he.height + 0.2f, 0};
        he.core.me.set_life(Life::Arriving);
        e.run(1);
        puppet::Links before{};
        for (int i = 0; i <= 144; i++) {
            if (i == 60) he.player.calibrated = to;
            one.scene.births[1] = {exit, float(i) / 144};
            e.frame();
            const Doll* body = one.scene.body(1);
            REQUIRE(body);
            if (i > 0) CHECK_MSG(most_apart(before, body->links) < 0.08f, "%.2f to %.2f m, %d of 144 frames: a joint jumps by %.0f cm below the tube", from, to, i, most_apart(before, body->links) * 100);
            before = body->links;
        }
    }
}

/// Everybody goes up and down between the ground and a headset held up, slowly, looks about, and calibrates himself and sits down whenever he likes. On no
/// machine does a joint of a body go further in a frame than that and his growing explain.
TEST(Evening_NobodyJumpsWhateverHeDoes) {
    float theirs = 0, mine = 0;
    int pictures = 0;
    for (u64 seed = 1; seed <= 4; seed++) {
        Evening e{seed, 3, kWire};
        Random r{seed * 77};
        e.run(1);
        e.each([&](Seat& s) { s.player.calibrated = s.height = between(r, 1.3f, 1.9f), s.arrive({float(s.id) * 3, 0, 0}); });
        const float phase = between(r, 0, 6);
        std::map<int, puppet::Links> before;
        for (int frame = -72 * 2; frame < 72 * 40; frame++) {
            const float t = float(frame) / 72;
            e.each([&](Seat& s) {
                s.height = 1.15f + std::sin(t * 0.35f + phase * float(s.id + 1));  // 5 mm in a frame at most
                s.down = 30 + 45 * std::sin(t * 0.3f + phase * float(s.id + 2));
                if (r.chance(0.004)) s.player.calibrated = between(r, 0.9f, 2.2f);
                if (r.chance(0.001)) s.player.sits = !s.player.sits;
            });
            e.frame();
            const auto look_at = [&](int key, const puppet::Links& links, float& worst) {
                if (frame > 0) worst = std::max(worst, most_apart(before[key], links)), pictures++;
                before[key] = links;
            };
            e.each([&](Seat& viewer) {
                look_at(viewer.id * 10 + viewer.id, viewer.core.me.links(), mine);
                e.each([&](Seat& he) {
                    if (he.id != viewer.id && viewer.scene.body(he.id)) look_at(viewer.id * 10 + he.id, viewer.scene.body(he.id)->links, theirs);
                });
            });
        }
    }
    CHECK(pictures > 72 * 40 * 9 * 4 * 0.9);
    CHECK_MSG(theirs < 0.05f && mine < 0.05f, "in one frame a joint goes %.1f cm for others and %.1f on his own machine", theirs * 100, mine * 100);
}

/// Small or tall, he comes out of the tube with his own legs, and what he has in his hand comes with the hand. Also while he is dead for the others and
/// has not said yet how he hangs there.
TEST(Evening_BornAsTallAsHeIs) {
    for (const float tall : {1.3f, 1.9f})
        for (const bool after_a_death : {false, true}) {
            Evening e{56, 2, kWire};
            e.run(1);
            Seat &he = *e.seats[1], &one = *e.seats[0];
            const Pose exit{{3, 2.5f, 1}, {}};
            he.player.calibrated = he.height = tall, he.down = 0;
            if (after_a_death) {
                he.arrive({30, 0, 0});
                e.run(1.5);
                he.die();
                e.run(5);
            } else {
                he.at = exit.p - Vec3{0, tall + 0.2f, 0};
                he.core.me.set_life(Life::Arriving);
                e.run(1);
            }
            for (int i = 1; i < 60; i++) {
                const float out = float(i) / 60;
                one.scene.births[1] = {exit, out};
                e.frame();
                const Doll* body = one.scene.body(1);
                REQUIRE(body);
                // The knee before his lower legs come free: with an even speed over the whole way that he has to go, 1.8 m for the figure of the game.
                const float knee = exit.p.y - puppet::upper_joint(body->links[puppet::kLowerLegs]).y, wanted = 1.3f - 1.8f * (1 - out) + (tall - 1.6f) * out;
                if (out > 0.45f && out < 0.55f) CHECK_MSG(std::fabs(knee - wanted) < 0.01f, "%.1f m tall, %.2f of him are out: his knees are %.2f m below the opening, and not %.2f", tall, out, knee, wanted);
                Vec3 moved;
                const InTube there = one.core.cast.in_tube(1, 1, moved);
                if (after_a_death) continue;  // he has nothing in his hands
                const Pose hangs{exit.p + Vec3{0.25f, -puppet::kEyesBelow - 0.75f, 0.05f}, {}};  // with its arm hanging down
                const Pose wrist = he.player.hand[1].wrist, hand = puppet::let_out(wrist, hangs, exit, out, tall);
                CHECK_MSG(distance(body->wrists[1].p, hand.p) < 0.03f, "%.1f m tall, %.2f of him are out: his hand is %.0f cm beside its place", tall, out, distance(body->wrists[1].p, hand.p) * 100);
                CHECK_MSG(there == InTube::Comes && distance(wrist.p + moved, body->wrists[1].p) < 0.03f, "%.1f m tall, %.2f of him are out: what he holds is %.0f cm beside his hand", tall, out, distance(wrist.p + moved, body->wrists[1].p) * 100);
            }
        }
}

/// Many begin the game on a sofa, and it takes that for their height. Whoever stands there for a while with his feet in the air is told once
/// what he can do.
TEST(Evening_AWordAboutHisHeight) {
    const struct {
        const char* who;
        float calibrated, eyes;
        bool sits, on_his_feet;
        size_t words;
        float down = 0;
    } cases[] = {
        {"he began on a sofa", 1.12f, 1.65f, false, true, 1},
        {"16 cm", 1.5f, 1.661f, false, true, 1},
        {"14 cm", 1.5f, 1.639f, false, true, 0},
        {"20 cm, and he looks at his gun: his eyes are 10 cm lower", 1.5f, 1.595f, false, true, 1, 45},
        {"he sat a little lower than the smallest body", 1.12f, 1.44f, false, true, 0},
        {"he plays sitting", 1.12f, 1.8f, true, true, 0},
        {"on a ladder", 1.12f, 1.65f, false, false, 0},
        {"taller than a body can be", 2.08f, 2.1f, false, true, 0},
        {"the game has said nothing", 0, 1.65f, false, true, 0},
    };
    for (const auto& c : cases) {
        Evening e{52, 2, kWire};
        e.run(1);
        Seat& he = *e.seats[1];
        he.height = c.eyes, he.down = c.down;
        he.player.calibrated = c.calibrated;
        he.player.sits = c.sits;
        he.arrive({3, 0, 0});
        he.player.on_his_feet = c.on_his_feet;
        const auto& said = he.scene.said;
        e.run(9.8);
        CHECK_MSG(said.empty(), "%s: a word too early", c.who);
        e.run(0.6);
        CHECK_MSG(said.size() == c.words, "%s: %d words", c.who, int(said.size()));
        e.run(25);
        CHECK_MSG(said.size() == c.words, "%s: %d words after a while", c.who, int(said.size()));
        CHECK(e.seats[0]->scene.said.empty());
        for (const auto& [title, text] : said) {
            CHECK_MSG(panel::width(title, 1) <= 14 && panel::width(text, 1) <= panel::Toasts::kTextRoom, "%.1f and %.1f wide: %s", panel::width(title, 1), panel::width(text, 1), text.c_str());
            CHECK_MSG(text.find("Calibrate Height") != text.npos, "%s", text.c_str());
            // It stands there for two seconds, and he hears of it for the first time.
            const auto words = std::count(title.begin(), title.end(), ' ') + std::count(text.begin(), text.end(), ' ') + 2;
            CHECK_MSG(words <= 12, "%d words: %s, %s", int(words), title.c_str(), text.c_str());
        }
    }
    Evening e{53, 2, kWire};
    e.run(1);
    Seat& he = *e.seats[1];
    he.player.calibrated = 1.2f;
    he.arrive({3, 0, 0});
    // He sits, and stands up for a moment now and then.
    for (int i = 0; i < 4; i++) {
        he.height = 1.65f, he.player.on_his_feet = true;
        e.run(8);
        he.height = 1.2f;
        e.run(0.5);
    }
    CHECK(he.scene.said.empty());
    // A step down, a jump: only the time on his feet counts.
    he.height = 1.65f;
    for (int i = 0; i < 9; i++) {
        he.player.on_his_feet = true;
        e.run(1);
        he.player.on_his_feet = false;
        e.run(0.5);
    }
    CHECK(he.scene.said.empty());
    he.player.on_his_feet = true;
    e.run(1.2);
    CHECK_EQ(he.scene.said.size(), size_t(1));
    // In the next session he hears it once more.
    he.core.session(nullptr);
    he.core.scene_leaving();
    e.run(1);
    he.core.session(he.registry.get());
    he.core.scene_ready();
    he.core.resynced();
    e.run(9);
    CHECK_EQ(he.scene.said.size(), size_t(1));
    e.run(20);
    CHECK_EQ(he.scene.said.size(), size_t(2));
}

/// Whoever walks is heard by the others, from where his feet are drawn, and by nobody else. Who does not walk is not heard.
TEST(Evening_OneHearsHimWalk) {
    Evening e{61, 3, kWire};
    e.run(1);
    e.each([](Seat& s) { s.arrive({float(s.id) * 3, 0, 0}); });
    e.run(2);
    Seat &he = *e.seats[1], &one = *e.seats[0], &other = *e.seats[2];
    using Steps = std::vector<MadeUpScene::Step>;
    /// What each of the two has heard meanwhile.
    const auto hears = [&](double seconds) {
        one.scene.steps.clear(), other.scene.steps.clear();
        for (const double until = e.net.now + seconds; e.net.now < until;) {
            const size_t before = one.scene.steps.size();
            e.frame();
            if (one.scene.steps.size() > before) CHECK(near(one.scene.steps.back().at, one.scene.body(1)->links[puppet::kLowerLegs].p));
        }
        CHECK_MSG(std::abs(int(one.scene.steps.size()) - int(other.scene.steps.size())) <= 1, "%d and %d steps", int(one.scene.steps.size()), int(other.scene.steps.size()));
        return one.scene.steps;
    };
    /// To and fro, so that he stays near.
    const auto walks = [&](float speed) {
        Steps all;
        for (int i = 0; i < 4; i++) {
            he.going = Vec3{0, 0, i % 2 ? -speed : speed};
            const Steps some = hears(2);
            all.insert(all.end(), some.begin(), some.end());
        }
        he.going = {};
        e.run(0.6);
        return all;
    };
    CHECK(hears(5).empty());  // he looks round himself
    one.scene.asked_for_ground = 0;
    const Steps slow = walks(1.2f), fast = walks(4.5f);
    CHECK_IN_RANGE(int(slow.size()), 12, 21);  // 2.5 a second by the law, and none while he turns round
    CHECK_IN_RANGE(int(fast.size()), 24, 33);  // 4
    CHECK(fast.back().intensity > slow.back().intensity + 0.1f && fast.back().pitch > slow.back().pitch);
    CHECK_MSG(one.scene.asked_for_ground <= int(slow.size() + fast.size()) + 2, "asked %d times for the ground", one.scene.asked_for_ground);
    CHECK(he.scene.steps.empty());  // the game has none for its own player
    CHECK(hears(4).empty());

    // In the air, or on a ladder.
    one.scene.ground = other.scene.ground = false;
    CHECK(walks(2.5f).empty());
    one.scene.ground = other.scene.ground = true;
    he.player.in_menu = true;
    e.run(0.3);
    CHECK(walks(2.5f).empty());
    he.player.in_menu = false;
    e.run(0.3);
    CHECK(walks(2.5f).size() > 10);
    // From one place to another, and from the other end of the hall.
    one.scene.steps.clear();
    for (int i = 0; i < 6; i++) he.at.x += i % 2 ? -8.0f : 8.0f, e.run(0.5);
    CHECK_EQ(one.scene.steps.size(), size_t(0));
    he.at.x += 60;
    e.run(0.5);
    one.scene.asked_for_ground = 0;
    CHECK(walks(2.5f).empty() && one.scene.asked_for_ground == 0);
    he.at.x -= 60;
    e.run(0.5);
    // He is about to go: until the grinder has him he is still seen.
    he.core.me.set_life(Life::Leaving);
    e.run(0.3);
    CHECK(walks(2.5f).empty());
    // In a tube, and while he falls out of it.
    he.at = {3, 0, 0};
    he.core.me.set_life(Life::Arriving);
    one.scene.births[1] = other.scene.births[1] = {{{3, 2.5f, 0}, {}}, 0.95f};
    e.run(0.5);
    he.core.me.set_life(Life::Alive);
    CHECK(walks(2.5f).empty());
    // He falls out of it for 0.4 seconds and runs on: then one hears him, and not a moment before.
    one.scene.births.clear(), other.scene.births.clear();
    he.going = {0, 0, 4.5f};
    const double lets_go = e.net.now;
    const Steps runs_on = hears(1);
    REQUIRE(!runs_on.empty());
    CHECK_IN_RANGE(runs_on[0].time - lets_go, 0.4, 0.65);
    he.going = {};
    e.run(1);
    // His headset is off, he is dead: nothing.
    he.die();
    e.run(0.5);
    CHECK(walks(2.5f).empty());
    e.settled();
}

/// Nobody is heard before he is seen.
TEST(Evening_ThereAreNoGhostlySteps) {
    Evening e{62, 2, kWire};
    e.seats[0]->scene.no_figures = true;
    e.run(1);
    e.each([](Seat& s) { s.arrive({float(s.id) * 3, 0, 0}); });
    e.seats[1]->going = {0, 0, 2.5f};
    e.run(4);
    CHECK(e.seats[0]->scene.steps.empty() && e.seats[0]->scene.asked_for_ground == 0);
    CHECK(e.seats[1]->core.me.life() == Life::Alive);
}

/// A bad network, with pauses: about as many steps as he makes, and never two at once.
TEST(Evening_StepsOverABadNetwork) {
    for (const rep::Way& way : {kFar, kAwful}) {
        Evening e{63, 2, way};
        e.run(2);
        e.each([](Seat& s) { s.arrive({float(s.id) * 3, 0, 0}); });
        e.run(3);
        Seat &he = *e.seats[1], &me = *e.seats[0];
        me.scene.steps.clear();
        for (int i = 0; i < 40; i++) {
            he.going = Vec3{0, 0, i % 2 ? -2.5f : 2.5f};
            if (i % 5 == 0) e.outage(1, 0.25);
            e.run(2);
        }
        const auto& steps = me.scene.steps;
        double closest = 9;
        float loudest = 0;
        for (size_t i = 0; i < steps.size(); i++) {
            if (i > 0) closest = std::min(closest, steps[i].time - steps[i - 1].time);
            loudest = std::max(loudest, steps[i].intensity);
        }
        CHECK_IN_RANGE(int(steps.size()), 180, 275);  // 3.3 a second for 80 seconds, less what he needs to turn round
        CHECK_MSG(closest > 0.17, "two steps within %.2f s", closest);
        CHECK_MSG(loudest < 0.72f, "%.2f: as loud as nobody walks", loudest);
    }
}

/// He cries when it costs him something, as often as a figure of the game would, and once more when he dies. That is said on his own machine, for
/// all others.
TEST(Evening_HeCriesWhenHeIsHurt) {
    Evening e{77, 2, kWire};
    e.run(1);
    Seat& he = *e.seats[1];
    e.seats[0]->arrive({0, 0, 0});
    he.arrive({3, 0, 0});
    e.run(2);
    auto& cries = he.scene.cries;
    const auto loses = [&](float health) { he.player.health -= health; };
    CHECK(cries.empty());

    // A handful of shot at once is one thing.
    for (int pellet = 0; pellet < 9; pellet++) loses(4);
    e.frame();
    REQUIRE(cries.size() == 1);
    CHECK(!cries[0].dying && cries[0].from == he.core.me.entity());
    CHECK(near(cries[0].head, he.core.me.drawn()[puppet::kHead].p, 0.05f));
    // A blow that costs him nothing, and getting well.
    e.run(2);
    he.core.me.hurt(shot(he, 0), e.net.now);
    e.run(0.5);
    he.player.health = 100;
    e.run(2);
    CHECK_EQ(cries.size(), size_t(1));

    // What kills him is not two cries, and what he has borne before dies with him.
    loses(2.5f);
    e.run(1);
    CHECK_EQ(cries.size(), size_t(1));
    loses(100);
    he.player.alive = false;
    e.frame();
    REQUIRE(cries.size() == 2);
    CHECK(cries[1].dying && cries[1].from == he.core.me.entity());
    he.core.me.hurt(shot(he, 50), e.net.now);
    e.run(5);
    CHECK_EQ(cries.size(), size_t(2));
    // Another life begins with everything that he can bear.
    he.arrive({3, 0, 0});
    e.run(1);
    loses(2.5f);
    e.run(1);
    CHECK_EQ(cries.size(), size_t(2));
    loses(1);
    e.frame();
    CHECK_EQ(cries.size(), size_t(3));
    // The other machine has only seen it: nobody cries for somebody else.
    CHECK(e.seats[0]->scene.cries.empty());
}

/// A pit in a level, or the plane below it (Facility.LenientRespawnCoroutine). It is no death, but it takes 99 of his 100, and in the same moment he is in
/// his tube. The others hear him where he has fallen.
TEST(Evening_HeCriesWhenHeFallsIntoAPit) {
    Evening e{79, 2, kWire};
    e.run(1);
    e.seats[0]->arrive({0, 0, 0});
    Seat& he = *e.seats[1];
    he.arrive({3, 0, 0});
    e.run(2);
    auto& cries = he.scene.cries;
    const auto is_put_back = [&](float seconds, Vec3 to, float health) {
        he.player.resetting = true;
        he.core.me.set_life(Life::Waiting);
        e.run(seconds);
        he.at = to, he.going = {};
        he.player.health = health;
        he.player.resetting = false;
        he.core.me.set_life(Life::Arriving);
        e.frame();
    };
    he.going = {0, -6, 0};
    e.run(0.3);
    is_put_back(0.1f, {40, 0, 0}, 1);
    REQUIRE(cries.size() == 1);
    CHECK(cries[0].dying && cries[0].from == he.core.me.entity());
    CHECK_MSG(cries[0].head.x < 4 && cries[0].head.y < 0, "from %.1f %.1f %.1f", double(cries[0].head.x), double(cries[0].head.y), double(cries[0].head.z));
    e.run(1);
    he.core.me.set_life(Life::Alive);
    e.run(2);
    CHECK_EQ(cries.size(), size_t(1));
    // Once more, with the one that he has left: it costs him nothing now, and he falls all the same.
    is_put_back(0.1f, {40, 0, 0}, 1);
    he.core.me.set_life(Life::Alive);
    e.run(2);
    CHECK_EQ(cries.size(), size_t(2));

    // "Return to origin" in a sandbox and the plane below the hub make him well.
    is_put_back(0.2f, {3, 0, 0}, 100);
    he.core.me.set_life(Life::Alive);
    e.run(1);
    is_put_back(0.2f, {3, 0, 0}, 100);
    he.core.me.set_life(Life::Alive);
    e.run(1);
    CHECK_EQ(cries.size(), size_t(2));

    // Who is dead is put back too, and has cried already.
    he.die();
    e.run(1);
    CHECK_EQ(cries.size(), size_t(3));
    he.player.resetting = true;
    e.run(0.2);
    he.player.alive = true, he.player.health = 100;
    e.frame();
    he.player.resetting = false;
    he.arrive({3, 0, 0});
    e.run(1);
    CHECK_EQ(cries.size(), size_t(3));
    CHECK(e.seats[0]->scene.cries.empty());
}

/// Less health than in the frame before is no wound when the game gives him back, in the tube of the next level, what he had in the last one.
TEST(Evening_HeComesIntoTheNextLevelHurt) {
    Evening e{81, 2, kWire};
    e.run(1);
    e.seats[0]->arrive({0, 0, 0});
    Seat& he = *e.seats[1];
    he.arrive({3, 0, 0});
    e.run(2);
    he.player.health = 40;
    e.frame();
    CHECK_EQ(he.scene.cries.size(), size_t(1));
    e.open_world();
    e.run(0.5);
    he.player.health = 100;
    e.run(1);
    he.core.me.set_life(Life::Arriving);
    he.player.health = 40;
    e.run(1);
    he.core.me.set_life(Life::Alive);
    e.run(2);
    CHECK_EQ(he.scene.cries.size(), size_t(1));
}

TEST(Evening_AloneNobodyCries) {
    MadeUpScene scene(5);
    Core core(scene);
    local::Player me;
    me.there = me.alive = true;
    me.rig = 1;
    me.eyes.p = {0, 1.65f, 0};
    me.health = me.most_health = 100;
    core.me.set_life(Life::Alive);
    for (int i = 0; i < 20; i++) {
        me.health = std::max(me.health - 10, 0.0f);
        me.alive = me.health > 0;
        core.late(100 + i, 1.0f / 72, me);
    }
    CHECK(scene.cries.empty());
}

TEST(Evening_HostAway) {
    Evening e{13, 3, kWire};
    e.run(1);
    e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}); });
    e.run(2);
    e.seats[0]->still = true;
    for (rep::PeerId p : {rep::PeerId(1), rep::PeerId(2)}) e.outage(p, 8);
    e.run(5);
    // Nothing is heard of anybody: both stand pale, and nobody can be shot meanwhile.
    for (const RemotePlayer& other : e.seats[1]->core.cast.others()) {
        CHECK_MSG(other.silent, "player %d", int(other.peer));
        CHECK(e.seats[1]->scene.body(other.peer)->pale && !e.seats[1]->scene.around[other.peer].shapes);
    }
    CHECK(e.seats[1]->core.lives().away == 2);
    e.run(3.1);
    e.seats[0]->still = false;
    e.run(3);
    e.settled();
}

TEST(Evening_TheSceneChanges) {
    Evening e{6, 4, kFar};
    e.run(1.5);
    for (int round = 0; round < 4; round++) {
        e.each([&](Seat& s) { s.arrive({float(s.id) * 2, 0, float(round) * 50}); });
        e.run(3);
        e.settled();
        if (round == 1) e.seats[2]->die();
        e.run(0.4);
        e.each([](Seat& s) {
            if (s.core.me.life() == Life::Alive) s.core.me.set_life(Life::Leaving);
        });
        e.run(0.7);
        e.each([](Seat& s) {
            for (const RemotePlayer& p : s.core.cast.others()) CHECK(!s.scene.around[p.peer].tag);
        });
        e.seats[1]->loading = 2.5;
        e.open_world();
        e.run(4);
        e.each([](Seat& s) { CHECK(s.scene.corpses().empty()); });
    }
}

TEST(Evening_NoFigureInThisScene) {
    Evening e{7, 2, kWire};
    e.each([](Seat& s) { s.scene.no_figures = true; });
    e.run(1);
    e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}); });
    e.run(3);
    e.each([](Seat& s) {
        CHECK(s.scene.dolls.empty() && !s.scene.around[1 - s.id].shapes);
        CHECK(s.core.lives().alive == 2);  // they count all the same
        s.scene.no_figures = false;
    });
    e.run(4);
    e.settled();
}

TEST(Evening_WhatCannotBeBuiltIsTriedAgain) {
    Evening e{8, 2, kWire};
    e.seats[0]->scene.step_fails = 1;
    e.run(1);
    e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}); });
    const int before = e.seats[0]->scene.failures;
    e.run(40);
    const int tries = e.seats[0]->scene.failures - before;
    CHECK_MSG(tries >= 3 && tries <= 6, "%d tries in 40 seconds", tries);  // after 2, 4, 8, 16 seconds
    CHECK(e.seats[1]->scene.body(0));                                      // the other one is not concerned
    e.seats[0]->scene.step_fails = 0;
    e.seats[1]->player.worn[local::kHat] = 3;
    e.run(40);
    e.settled();
    CHECK_EQ(int(e.seats[0]->scene.body(1)->outfit[local::kHat]), int(local::kNothing));  // it could be the hat
    e.seats[1]->player.worn[local::kHat] = 4;
    e.run(1);
    CHECK_EQ(int(e.seats[0]->scene.body(1)->outfit[local::kHat]), 4);
    // The game takes a body away: a new one with the same wounds.
    e.seats[1]->core.me.hurt(shot(*e.seats[1], 10), e.net.now);
    e.seats[1]->player.health = 90;
    e.run(1);
    e.seats[0]->scene.body(1)->gone = true;
    e.run(2);
    e.settled();
    CHECK_EQ(e.seats[0]->scene.body(1)->paint.size(), size_t(1));
    // Something about him throws in every frame: he is left alone for a while, and the frame goes on.
    e.seats[0]->scene.call_fails = 1;
    e.run(5);
    CHECK(e.seats[0]->core.cast.others().size() == 1);
    e.seats[0]->scene.call_fails = 0;
    e.run(20);
    e.settled();
}

TEST(Evening_TheHostGoes) {
    Evening e{9, 3, kFar};
    e.run(1.5);
    e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}); });
    e.run(3);
    for (rep::PeerId p : {rep::PeerId(1), rep::PeerId(2)}) e.net.lose(p);
    e.seats[0].reset();
    e.run(1);
    e.each([](Seat& s) {
        CHECK(s.scene.dolls.empty() && s.scene.around.empty());
        CHECK(s.core.cast.others().empty() && s.core.me.entity() == rep::kNoEntity);
    });
}

TEST(Evening_OwnBody) {
    Evening e{10, 2, kWire};
    e.run(1);
    Seat& me = *e.seats[1];
    me.core.me.show_own_body(true);
    me.player.worn[local::kOutfit] = 5;
    me.player.worn[local::kHat] = 6;
    e.run(1);
    REQUIRE(me.scene.of(1, Figure::As::Own).size() == 1);
    Doll* own = me.scene.of(1, Figure::As::Own)[0];
    CHECK(!own->visible);  // not before he has arrived
    me.arrive({5, 0, 5});
    e.run(0.5);
    CHECK(own->visible && int(own->outfit[local::kHat]) == int(local::kNothing) && own->outfit[local::kOutfit] == 5);
    CHECK(own->links[puppet::kTorso].p.y < me.player.eyes.p.y - 0.4f);
    me.scene.hidden.insert(1);  // that is asked about others only
    e.run(0.1);
    CHECK(own->visible);
    me.core.me.set_life(Life::Leaving);
    e.run(0.1);
    CHECK(!own->visible);
    me.core.me.set_life(Life::Alive);
    e.run(0.1);
    CHECK(own->visible);
    me.die();
    e.run(0.1);
    CHECK(!own->visible);
    me.arrive({5, 0, 5});
    e.run(0.1);
    CHECK(own->visible);
    me.core.me.show_own_body(false);
    e.run(0.1);
    CHECK(me.scene.of(1, Figure::As::Own).empty());
    // Without a session too.
    me.core.me.show_own_body(true);
    me.core.session(nullptr);
    me.scene.scripts_have_run = true;
    const auto alone = [&](int frames) {
        for (int i = 0; i < frames; i++) me.core.late(e.net.now += 1 / 72.0, 1.0f / 72, me.player), me.scene.run_jobs();
    };
    alone(60);
    REQUIRE(me.scene.of(rep::kNoPeer, Figure::As::Own).size() == 1);
    CHECK(me.scene.of(rep::kNoPeer, Figure::As::Own)[0]->visible);
    me.core.me.set_life(Life::Leaving);
    alone(1);
    CHECK(!me.scene.of(rep::kNoPeer, Figure::As::Own)[0]->visible);
}

TEST(Evening_NotMoreCorpsesThanTheGameCanBear) {
    Evening e{17, 4, kWire};
    e.run(1);
    for (int i = 0; i < 12; i++) {
        e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}); });
        e.run(0.4);  // long enough to be seen
        e.each([](Seat& s) { s.die(); });
        e.run(0.4);
        e.each([&](Seat& s) { CHECK_MSG(s.scene.corpses().size() <= 12, "%d corpses in round %d", int(s.scene.corpses().size()), i); });
    }
    e.each([](Seat& s) { CHECK(s.scene.corpses().size() >= 10); });
}

TEST(Evening_BackOnHisFeetWithoutAWord) {
    Evening e{14, 2, kWire};
    e.run(1);
    e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}); });
    e.run(2);
    Seat &viewer = *e.seats[0], &he = *e.seats[1];
    he.die();
    e.run(5);
    CHECK(he.core.me.life() == Life::Dead && !viewer.scene.body(1));  // as long as the game has him dead
    he.player.alive = true;
    he.player.health = 100;
    e.run(2);
    CHECK(he.core.me.life() == Life::Dead);  // whoever is in charge of it is given some time
    e.run(3);
    CHECK(he.core.me.life() == Life::Alive);
    e.settled();
}

TEST(Evening_SwitchedOffAndOnAgain) {
    Evening e{15, 3, kFar};
    e.run(1.5);
    e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}); });
    e.run(2);
    Seat& s = *e.seats[1];
    s.core.me.hurt(shot(s, 10), e.net.now);
    s.player.health = 90;
    e.run(1);
    const rep::EntityId before = s.core.me.entity();
    // The guard of the mod has had enough of this feature; the player switches it on again.
    s.core.session(nullptr);
    s.core.scene_leaving();
    CHECK(s.scene.dolls.empty() && s.core.cast.others().empty());
    s.core.session(s.registry.get());
    s.core.scene_ready();
    s.core.resynced();
    s.player.worn[local::kHat] = 4;
    e.run(3);
    CHECK_EQ(s.core.me.entity(), before);
    int mine = 0;
    e.seats[2]->registry->each(game::kPlayer, [&](rep::Entity& p) { mine += p.owner == 1; });
    CHECK_EQ(mine, 1);
    e.settled();
}

TEST(Evening_Bleeding) {
    Evening e{18, 2, kWire};
    e.run(1);
    e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}); });
    e.run(2);
    Seat& victim = *e.seats[1];
    const auto hit = [&](float amount) {
        victim.core.me.hurt(shot(victim, amount), e.net.now);
        victim.player.health -= amount;
        e.run(0.3);
    };
    Doll* body = e.seats[0]->scene.body(1);
    hit(40);
    CHECK_MSG(std::fabs(body->bleeds - 4) < 0.25f, "%.2f", body->bleeds);  // the field has 64 steps for it
    // The next one comes on top of what is left of the first: by the law of the game 4 has become about 2.2 after a second.
    e.run(0.7);
    hit(40);
    CHECK_MSG(body->bleeds > 5.9f && body->bleeds < 6.5f, "%.2f", body->bleeds);
    // Who falls bleeds on; who is healed does not, and neither does a new body.
    victim.player.health = 100;
    e.run(0.3);
    CHECK(body->bleeds == 0 && body->paint.empty());
    hit(20);
    CHECK_MSG(std::fabs(body->bleeds - 2) < 0.25f, "%.2f", body->bleeds);
    body->gone = true;
    e.run(2.5);
    REQUIRE(e.seats[0]->scene.body(1));
    CHECK(e.seats[0]->scene.body(1)->bleeds == 0 && e.seats[0]->scene.body(1)->paint.size() == 1);
}

TEST(Evening_TheHostEndsMyEntity) {
    Evening e{19, 2, kWire};
    e.run(1);
    e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}); });
    e.run(1);
    Seat &host = *e.seats[0], &guest = *e.seats[1];
    const rep::EntityId first = guest.core.me.entity();
    int spawned = 0;
    rep::EntityId last = first;
    REQUIRE(host.registry->despawn(first));
    for (int i = 0; i < 72 * 3; i++) {
        e.frame();
        const rep::EntityId now = guest.core.me.entity();
        spawned += now != last && now != rep::kNoEntity;
        last = now;
    }
    CHECK_EQ(spawned, 1);
    CHECK(guest.core.me.entity() != first);
    e.settled();
}

TEST(Evening_OneBlowOneWound) {
    Evening e{16, 2, kWire};
    e.run(1);
    e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}); });
    e.run(2);
    Seat& victim = *e.seats[1];
    puppet::Mark cut;
    cut.link = puppet::kTorso;
    cut.at = {0, 0, 0.15f};
    cut.radius = cut.to_radius = 0.05f;
    cut.damage = 1;
    {
        // The game takes it for a hit on the head and one on the torso. And another one inside of it is another one.
        const puppet::Mark marks[] = {cut};
        Wounds known{marks};
        victim.core.me.hurt({Hurt::By::Blow, 10, victim.player.eyes.p, {0, 0, 1}}, e.net.now);
        victim.core.me.hurt({Hurt::By::Blow, 10, victim.player.eyes.p, {0, 0, 1}}, e.net.now);
        CHECK_EQ(victim.core.me.wounds(), size_t(1));
        {
            Wounds none{{}};
            victim.core.me.hurt({Hurt::By::Blow, 10, victim.player.eyes.p, {0, 0, 1}}, e.net.now);
        }
        CHECK_EQ(victim.core.me.wounds(), size_t(1));
    }
    CHECK(Wounds::current() == nullptr);
    victim.player.health = 70;
    victim.core.me.hurt({Hurt::By::Blow, 10, victim.player.eyes.p, {0, 0, 1}}, e.net.now);  // by an enemy: the game's rule
    victim.core.me.hurt({Hurt::By::Other, 10, {}, {}}, e.net.now);                          // a fall leaves nothing
    CHECK_EQ(victim.core.me.wounds(), size_t(2));
    e.run(1);
    e.settled();
}

TEST(Evening_InTheMirror) {
    Evening e{11, 2, kWire};
    e.run(1);
    Seat& me = *e.seats[0];
    me.scene.glass = Mirror{{{0, 0, 2}, look(180)}, {{{0, 0, 2}, look(180)}, {0, 1.5f, 2.3f}, {1.5f, 1.5f, 2.3f}}, true};
    e.seats[0]->arrive({0.5f, 0, 0});
    e.seats[1]->player.worn[local::kLeftGlove] = 7;
    e.seats[1]->arrive({12, 0, 0});
    e.run(2);
    CHECK(me.scene.of(1, Figure::As::Image).empty());
    e.seats[1]->going = {-2, 0, 0};
    e.run(5);  // to x = 2
    e.seats[1]->going = {};
    e.run(1);
    REQUIRE(me.scene.of(1, Figure::As::Image).size() == 1);  // near, but not in front of it yet
    CHECK(!me.scene.of(1, Figure::As::Image)[0]->visible);
    e.seats[1]->at = {-0.6f, 0, 0.4f};
    e.run(1);
    Doll *image = me.scene.of(1, Figure::As::Image)[0], *body = me.scene.body(1);
    REQUIRE(image->visible && body);
    CHECK_EQ(int(image->outfit[local::kRightGlove]), 7);
    const Vec3 head = body->links[puppet::kHead].p;
    CHECK(near(image->links[puppet::kHead].p, {head.x, head.y, 4 - head.z}, 0.01f));
    CHECK(near(image->wrists[1].p, {body->wrists[0].p.x, body->wrists[0].p.y, 4 - body->wrists[0].p.z}, 0.01f));
    // Wounds are seen there too, on the side where he has them: what is in his right shoulder is on the right of the figure in the mirror as
    // he sees it, and that is its left.
    Hurt in_the_shoulder{Hurt::By::Bullet, 10, {}, {0, 0, -600}, {{{}, {0, 0, -600}, 500}}};
    in_the_shoulder.pieces[0].spot = {puppet::kTorso, {0.12f, 0.15f, 0.09f}};
    e.seats[1]->core.me.hurt(in_the_shoulder, e.net.now);
    e.seats[1]->player.health = 90;
    e.run(1);
    CHECK(image->paint.size() == 1 && body->paint.size() == 1);
    CHECK(body->paint[0].at.x > 0.1f && distance(image->paint[0].at, {-body->paint[0].at.x, body->paint[0].at.y, body->paint[0].at.z}) < 1e-6f);
    const Vec3 there = body->links[puppet::kTorso].point(body->paint[0].at), reflected = image->links[puppet::kTorso].point(image->paint[0].at);
    CHECK_MSG(near(reflected, {there.x, there.y, 4 - there.z}, 0.01f), "%.2f %.2f %.2f and %.2f %.2f %.2f", there.x, there.y, there.z, reflected.x, reflected.y, reflected.z);
    me.scene.glass->on = false;
    e.run(0.1);
    CHECK(!image->visible);
}

// Alone he is what the game has made of him. With somebody else there his body is what is hit, from the moment when that one comes until
// he has gone, whatever happens to himself meanwhile.
TEST(Evening_MyBodyIsATargetWhileSomebodySeesIt) {
    Evening e{21, 1, kWire};
    e.run(1);
    Seat& me = *e.seats[0];
    me.arrive({0, 0, 0});
    e.run(1);
    CHECK(!me.scene.mine);
    e.join(1);
    e.run(3);
    e.seats[1]->arrive({3, 0, 0});
    e.run(1);
    REQUIRE(me.scene.mine.has_value() && e.seats[1]->scene.mine.has_value());
    // He runs, and stops: his legs go on, for me as for him.
    e.seats[1]->going = {0, 0, 3};
    e.run(1);
    e.seats[1]->going = {};
    float most = 0;
    for (int i = 0; i < 40; i++) {
        e.frame();
        const puppet::Links straight = puppet::body_links({e.seats[1]->player.eyes, e.seats[1]->player.feet.y, e.seats[1]->player.yaw});
        most = std::max(most, distance(e.seats[1]->scene.mine->links[puppet::kLowerLegs].p, straight[puppet::kLowerLegs].p));
    }
    CHECK_MSG(most > 0.05f, "%.3f m", most);
    // Whoever is dead is not there: a bullet flies through the place where he stands and watches, and nobody bars his way. In a tube he has it again.
    e.seats[1]->at = {0.9f, 0, 0};
    e.run(1);
    CHECK(me.scene.around[1].blocker.on);
    me.die();
    e.run(0.5);
    CHECK(!me.scene.mine && !me.scene.around[1].blocker.on && me.scene.around[1].shapes);
    me.arrive({0, 0, 0});
    e.run(0.5);
    CHECK(me.scene.mine.has_value() && me.scene.around[1].blocker.on);
    e.leave(1);
    e.run(15);
    CHECK(!me.scene.mine);
}

// A gun lies eight metres away. The guest pulls it into his hand, which he moves all the time. Whether he gets it or
// not, whoever looks at him sees his hand where it is, and never where the gun lay.
TEST(Evening_HandsHoldOnlyWhatIsHisForAll) {
    const QuietLog quiet;  // a refused claim is written down
    for (bool granted : {true, false}) {
        Evening e{12, 3, kFar};
        e.run(1.5);
        e.each([](Seat& s) { s.arrive({float(s.id) * 2, 0, 0}); });
        e.run(2);
        e.seats[0]->denies = !granted;
        const rep::EntityId gun = e.seats[0]->registry->spawn(game::kItem, Bytes{});
        e.run(0.5);
        Seat& taker = *e.seats[1];
        const Pose on_floor{{2, 0, 8}, {}};
        REQUIRE(taker.registry->claim({&gun, 1}));
        taker.gun_in_hand = gun;
        std::vector<std::pair<double, Vec3>> hand;  // where it really was
        float worst = 0;
        for (int i = 0; i < 72; i++) {
            taker.reach = {0, 0.4f * std::sin(float(i) * 0.12f), 0};
            e.each([&](Seat& s) {
                // Each machine draws it in his hand as soon as it knows that it is his, for the moment that it shows of him.
                const rep::Entity* item = s.registry->find(gun);
                Vec3 there = taker.player.hand[1].wrist.p;
                if (s.id != 1)
                    for (const auto& [time, p] : hand)
                        if (time <= s.registry->playback(1).time + Evening::kFrame) there = p;
                s.scene.items[gun] = {item->owner, item->owner == 1 ? Pose{there + Vec3{0, 0.05f, 0.1f}, {}} : on_floor};
            });
            e.frame();
            hand.push_back({taker.registry->host_time(), taker.player.hand[1].wrist.p});
            e.each([&](Seat& s) {
                const Doll* body = s.id == 1 ? nullptr : s.scene.body(1);
                const double shown = s.registry->playback(1).time;
                if (!body || shown < hand.front().first) return;
                float off = 1e9f;
                for (const auto& [time, p] : hand)
                    if (std::fabs(time - shown) < 0.03) off = std::min(off, distance(p, body->wrists[1].p));
                worst = std::max(worst, off);
            });
        }
        CHECK_MSG(worst < 0.1f, "his hand was drawn %.2f m beside its place", worst);
        CHECK_EQ(taker.was_refused, !granted);
        HandSample sample;
        CHECK(read(e.seats[2]->registry->find(taker.core.me.entity())->stream(game::player_stream::kRightHand), sample));
        CHECK_EQ(sample.on, granted ? gun : rep::kNoEntity);  // in the end they hold together, or not at all
    }
}

// Each change of a life, with the words about it held back or the pictures held back, or neither.
TEST(Evening_EveryOrderOfWordsAndPictures) {
    int runs = 0;
    for (int words = 0; words < 3; words++)
        for (int pictures = 0; pictures < 3; pictures++)
            for (int change = 0; change < 7; change++) {
                Evening e{u64(100 + runs++), 2, kWire};
                e.run(1);
                Seat &viewer = *e.seats[0], &he = *e.seats[1];
                viewer.arrive({-3, 0, 0});
                if (change != 0) he.arrive({3, 0, 0});
                e.run(2);
                constexpr double kDelays[] = {0, 0.08, 0.6};
                const double held_words = kDelays[words], held_pictures = kDelays[pictures];
                if (held_words > 0) e.net.hold(1, 0, rep::Channel::Ordered);
                if (held_pictures > 0) e.net.hold(1, 0, rep::Channel::Unreliable);
                size_t corpses = 0;
                switch (change) {
                    case 0: he.arrive({20, 0, 0}); break;
                    case 1: he.die(), corpses = 1; break;
                    case 2: he.die(), e.run(0.02), he.arrive({40, 0, 0}), corpses = 1; break;  // back at once
                    case 3: he.core.me.set_life(Life::Leaving); break;
                    case 4: he.arrive({60, 0, 0}); break;                                       // through the tube without a death
                    case 5: he.at = {80, 0, 0}; break;                                          // teleport
                    case 6: he.core.me.hurt(shot(he, 30), e.net.now), he.player.health = 70; break;
                }
                for (double t = 0; t < 0.7; t += Evening::kFrame) {
                    e.frame();
                    if (t >= std::max(held_words, held_pictures)) e.net.release();
                }
                e.net.release();
                e.run(1.5);
                CHECK_MSG(viewer.scene.corpses().size() == corpses || (change == 2 && viewer.scene.corpses().size() <= 1), "change %d, words %.2f, pictures %.2f: %d corpses",
                          change, held_words, held_pictures, int(viewer.scene.corpses().size()));
                if (change != 3) e.settled();
                else CHECK(viewer.scene.body(1) && !viewer.scene.around[1].shapes);  // until the grinder has him
                // And he goes.
                e.leave(1);
                e.run(0.5);
                CHECK(viewer.core.cast.others().empty() && !viewer.scene.body(1));
                CHECK(viewer.scene.of(1, Figure::As::Other).size() == viewer.scene.corpses().size());
            }
}

namespace {

/// "--evening 7" on the command line: only the evening with this seed, and what happens is printed.
bool told() { return testing::option("evening") != nullptr; }
#define TELL(...) (told() ? (void)(std::printf("%.2f  ", e.net.now), std::printf(__VA_ARGS__), std::printf("\n")) : (void)0)

int random_evening(u64 seed) {
    int deaths = 0;
    const rep::Way way = seed % 3 == 0 ? kAwful : seed % 3 == 1 ? kFar : kWire;
    Evening e{seed, 2 + int(seed % 3), way};
    Random& r = e.random;
    e.run(2);
    if (seed % 4 == 0)
        e.each([](Seat& s) { s.scene.step_fails = 0.01, s.scene.call_fails = 0.0002; });
    double back_at[rep::kMaxPeers] = {}, awake_at[rep::kMaxPeers] = {}, joins_at[rep::kMaxPeers] = {};
    Random menus{seed ^ 0x3E4B};
    for (const double until = e.net.now + 60; e.net.now < until;) {
        const double now = e.net.now;
        for (rep::PeerId p = 0; p < rep::kMaxPeers; p++) {
            if (!e.seats[p]) {
                if (joins_at[p] > 0 && now > joins_at[p]) TELL("%d joins", p), e.join(p), joins_at[p] = 0;
                continue;
            }
            Seat& s = *e.seats[p];
            if (s.still) {
                if (now > awake_at[p]) TELL("%d is back", p), s.still = false;
                continue;
            }
            if (!s.scene_stands) continue;
            for (const auto& likeness : s.scene.likenesses)
                if (menus.chance(0.01)) likeness->open(!likeness->is_open());
            const Life life = s.core.me.life();
            if ((life == Life::Waiting && r.chance(0.02)) || (life == Life::Dead && now > back_at[p])) {
                s.arrive(any_point(r, 5) * 2);
                TELL("%d arrives at %.1f %.1f %.1f", p, s.at.x, s.at.y, s.at.z);
            }
            if (life != Life::Alive) continue;
            if (r.chance(0.02)) s.going = Vec3{between(r, -2, 2), 0, between(r, -2, 2)};
            if (r.chance(0.002)) s.at += any_point(r, 10), TELL("%d jumps to %.1f %.1f %.1f", p, s.at.x, s.at.y, s.at.z);
            if (r.chance(0.01)) {
                const float loss = between(r, 5, 60);
                Hurt hurt{Hurt::By(r.below(4)), loss, s.player.eyes.p + any_point(r, 0.5f), any_point(r, 1)};
                hurt.cost = loss;
                s.core.me.hurt(hurt, now);
                s.player.health -= loss;
                if (s.player.health <= 0) {
                    if (r.chance(0.3)) s.core.me.strain(r.below(4), between(r, 50, 150), between(r, 0, 1.5f));
                    s.die();
                    back_at[p] = now + r.between(0.02, 5);
                    deaths++;
                    TELL("%d dies", p);
                }
            }
            if (r.chance(0.001)) s.player.health = 100;
            if (r.chance(0.001)) s.player.calibrated = between(r, 0.9f, 2.2f), s.player.sits = r.chance(0.2);
            if (r.chance(0.002)) s.player.worn[size_t(r.below(local::kWornSlots))] = local::ItemIndex(r.below(5) ? r.below(800) : int(local::kNothing));
            if (r.chance(0.0005)) {
                s.still = true;
                const double pause = r.between(0.2, 8);
                awake_at[p] = now + pause;
                if (p != 0) e.outage(p, pause);
                TELL("%d is away for %.1f s", p, pause);
            }
            if (p != 0 && r.chance(0.0004)) TELL("%d leaves", p), e.leave(p), joins_at[p] = now + r.between(0.5, 5);
        }
        if (r.chance(0.0004) && !e.seats[0]->still) TELL("another scene"), e.open_world();
        for (auto& s : e.seats)
            if (s && r.chance(0.0003))
                for (auto& d : s->scene.dolls) d->gone = d->gone || (d->built && r.chance(0.3));
        e.frame();
    }
    // It gets quiet.
    for (auto& s : e.seats)
        if (s) s->still = false, s->scene.step_fails = s->scene.call_fails = 0;
    for (rep::PeerId p = 0; p < rep::kMaxPeers; p++)
        if (joins_at[p] > 0) e.join(p);
    e.run(9);
    e.each([](Seat& s) {
        if (s.core.me.life() == Life::Waiting) s.arrive({float(s.id) * 2, 0, 0});
        s.going = {};
        for (const auto& likeness : s.scene.likenesses) likeness->open(true);
    });
    e.run(seed % 4 == 0 ? 80 : 6);  // the longest pause after failures is over a minute
    e.settled();
    return deaths;
}

}  // namespace

TEST(Evening_Random) {
    if (const char* one = testing::option("evening")) {
        random_evening(std::strtoull(one, nullptr, 10));
        return;
    }
    const OnlyTrouble log;
#ifdef _DEBUG
    constexpr u64 kEvenings = 4;  // forty times slower
#else
    constexpr u64 kEvenings = 40;
#endif
    int deaths = 0;
    for (u64 seed = 1; seed <= kEvenings; seed++) deaths += random_evening(seed);
    CHECK_MSG(deaths > int(kEvenings) * 5, "%d deaths", deaths);
}

}  // namespace coop::bodies
