// The rules of a life: its beginnings and its end, the push, the limbs, who counts, how long a corpse lies.
#include "game/bodies/life.hpp"
#include "helpers.hpp"

namespace coop::bodies {

namespace {

float speed_of(const Push& push, int link) {
    puppet::Motions motions{};
    add_push(motions, push);
    return length(motions[size_t(link)].velocity);
}

}  // namespace

TEST(Life_NumbersBeginWithEachLife) {
    OwnLife life;
    CHECK(life.state() == LifeState{});
    CHECK(!life.set(Life::Dead) && !life.set(Life::Leaving));  // he is not there yet
    CHECK(life.set(Life::Arriving) && life.state().number == 1);
    CHECK(!life.set(Life::Arriving));
    CHECK(life.set(Life::Alive) && life.state().number == 1);
    CHECK(life.set(Life::Dead) && life.state().number == 1);
    CHECK(!life.set(Life::Leaving));                           // a corpse goes nowhere
    CHECK(life.set(Life::Alive) && life.state().number == 2);  // back on his feet without a tube
    CHECK(life.set(Life::Dead) && life.set(Life::Arriving) && life.state().number == 3);
    CHECK(life.set(Life::Leaving) && life.state().number == 3);
    CHECK(life.set(Life::Waiting) && life.state().number == 3);  // the next scene
    CHECK(life.set(Life::Alive) && life.state().number == 4);
    for (int i = 0; i < 600; i++) life.set(i % 2 ? Life::Alive : Life::Dead);
    CHECK(life.state().life == Life::Alive);
}

/// He comes back into a level in which he is out: dead before he has lived in it, and he falls nowhere.
TEST(Life_WhoIsLaidDown) {
    OwnLife life;
    life.set(Life::Alive);
    life.set(Life::Waiting);  // the next scene
    const u8 number = life.state().number;
    life.lie_down();
    life.count(4);
    CHECK(life.state().life == Life::Dead && life.laid_down() && life.state().number == number && life.state().deaths == 4);
    life.strain(puppet::kHead, 200, 2);
    life.settle(true);
    CHECK(life.state().exploded == 0 && life.state().severed == 0);
    CHECK(!life.set(Life::Dead) && life.laid_down());
    CHECK(life.set(Life::Arriving) && !life.laid_down() && life.state().number == u8(number + 1));
    life.set(Life::Alive);
    life.set(Life::Dead);
    CHECK(!life.laid_down());
}

TEST(Life_WhatComesOff) {
    OwnLife life;
    life.set(Life::Alive);
    life.strain(puppet::kHead, 60, 0.4f);
    life.strain(puppet::kLowerLegs, 130, 5);
    life.strain(puppet::kTorso, 99, 0.99f);
    life.strain(7, 1000, 1000);
    life.strain(puppet::kUpperLegs, -500, std::nanf(""));
    CHECK(life.state().exploded == 0 && life.state().severed == 0);  // nobody loses a leg and lives
    life.strain(puppet::kHead, 45, 0.7f);
    life.set(Life::Dead);
    life.settle(true);
    CHECK_EQ(int(life.state().exploded), 0b1001);
    CHECK_EQ(int(life.state().severed), 0b1000);
    life.set(Life::Alive);
    life.set(Life::Dead);
    life.settle(true);
    CHECK(life.state().exploded == 0 && life.state().severed == 0);  // a new body
}

// By the numbers of DamageCalculator.CalculateBallisticSosigDamage for a plain sosig: head 2, torso 1, upper legs 0.7, lower legs 0.6.
TEST(Life_WhatAHitTakesFromHisLimbs) {
    const puppet::Links body = puppet::standing_links();
    const auto metal = [&](int link, float energy, float beside = 0) { return Piece{body[size_t(link)].p + Vec3{beside, 0, 0.15f}, {0, 0, -700}, energy}; };
    const auto bullet = [](std::vector<Piece> pieces, float armour = 1, float round = 1) { return Hurt{Hurt::By::Bullet, 50, {}, {0, 0, -700}, std::move(pieces), armour, round}; };
    const auto only = [&](const Hurt& hurt, int link, float lost) {
        const auto all = strain_of(hurt, body);
        for (int i = 0; i < puppet::kLinks; i++)
            CHECK_MSG(std::fabs(all[size_t(i)] - (i == link ? lost : 0)) < 0.02f * lost + 0.01f, "link %d loses %.2f, wanted %.2f at %d", i, all[size_t(i)], lost, link);
    };
    // An assault rifle at 2000 joules takes a fifth of a head; the same into a leg is little more than a wound. A heavy one takes it off.
    only(bullet({metal(puppet::kHead, 2000)}), puppet::kHead, 20.71f);
    only(bullet({metal(puppet::kTorso, 2000)}), puppet::kTorso, 10.35f);
    only(bullet({metal(puppet::kUpperLegs, 2000)}), puppet::kUpperLegs, 7.25f);
    only(bullet({metal(puppet::kLowerLegs, 2000)}), puppet::kLowerLegs, 6.21f);
    only(bullet({metal(puppet::kHead, 9000)}), puppet::kHead, 231.5f);
    only(bullet({metal(puppet::kHead, 240)}), puppet::kHead, 0);  // a small pistol
    // A frangible round, and one that has gone through a helmet. A third of the damage is a quarter of the energy.
    only(bullet({metal(puppet::kHead, 2000)}, 1, 0.6f), puppet::kHead, 12.42f);
    only(bullet({metal(puppet::kHead, 2000)}, 1 / 3.0f), puppet::kHead, 0.89f);
    // Not through the middle: he turns his shoulder to it.
    CHECK(strain_of(bullet({metal(puppet::kTorso, 2000, 0.13f)}), body)[puppet::kTorso] < 7);
    CHECK(strain_of(bullet({metal(puppet::kTorso, 2000, 0.6f)}), body)[puppet::kTorso] < 1);

    // A charge of buckshot: one shape of his meets it all at once, and each limb loses what has hit it.
    const auto torn = strain_of(bullet({metal(puppet::kLowerLegs, 5000), metal(puppet::kLowerLegs, 6000), metal(puppet::kUpperLegs, 3000), metal(puppet::kTorso, 240)}), body);
    CHECK_IN_RANGE(torn[puppet::kLowerLegs], 91, 95);  // of 11,000 joules together
    CHECK_IN_RANGE(torn[puppet::kUpperLegs], 14, 15);
    CHECK(torn[puppet::kTorso] == 0 && torn[puppet::kHead] == 0);

    // The pressure of a grenade, as it is told for the head and for the torso: half of it each. A link of the game loses 25 at most.
    for (const float loss : strain_of({Hurt::By::Blast, 250, {}, {0, 0, 1}}, body)) CHECK_EQ(loss, 12.5f);
    // What a friend's club and blade do to his limbs his friend says himself. A fall takes nothing off.
    for (const Hurt::By by : {Hurt::By::Blow, Hurt::By::Other})
        for (const float loss : strain_of({by, 75, body[puppet::kHead].p, {0, 0, 1}}, body)) CHECK_EQ(loss, 0.0f);
    // Nonsense takes nothing off either.
    const float none = std::nanf("");
    for (const Piece& p : {Piece{{none, 0, 0}, {0, 0, 1}, 5000}, Piece{body[3].p, {none, 0, 1}, 5000}, Piece{body[3].p, {0, 0, 1}, none}, Piece{body[3].p, {}, 5000}, Piece{body[3].p, {0, 0, 1}, -5000}})
        for (const float loss : strain_of(bullet({p}), body)) CHECK(loss >= 0 && loss < 5);
}

// The numbers of FragExplosion.Explode for the grenades of the game: 1000 fragments of 196 joules in all directions.
TEST(Life_WhatAGrenadeTakesFromHisLimbs) {
    const puppet::Links body = puppet::standing_links();
    constexpr float kThrown = 1000 * 196.0f;
    CHECK_IN_RANGE(share_aimed_at(body[puppet::kTorso], body[puppet::kTorso].p + Vec3{1, 0, 0}), 0.0118f, 0.0121f);
    CHECK_EQ(share_aimed_at(body[puppet::kTorso], body[puppet::kTorso].p), 1.0f);
    CHECK_IN_RANGE(share_aimed_at({{}, turn(kX, 90)}, {0, 1, 0}), 0.0118f, 0.0121f);  // he lies there: the box turns with him
    // One fragment has found each limb that is to be looked at. How strong it was does not matter.
    const auto from = [&](Vec3 grenade, std::initializer_list<int> found) {
        Hurt hurt{Hurt::By::Bullet, 100};
        for (const int link : found) {
            const Vec3 middle = body[size_t(link)].p, way = normalized(middle - grenade);
            for (int i = 0; i < 2; i++) hurt.pieces.push_back({middle - Vec3{way.x, 0, way.z} * 0.15f, way, 400, grenade, kThrown});
        }
        return strain_of(hurt, body);
    };
    // Beside his foot: that costs an enemy his legs, up to the knee.
    const auto foot = from({0.2f, 0, 0.1f}, {0, 1, 2, 3});
    CHECK_MSG(foot[puppet::kLowerLegs] > 150 && foot[puppet::kUpperLegs] < 60 && foot[puppet::kTorso] < 20 && foot[puppet::kHead] < 20, "%.0f %.0f %.0f %.0f", foot[0], foot[1], foot[2], foot[3]);
    // In front of his chest: there is not much left of him.
    const auto chest = from({0, 1.25f, 0.4f}, {0, 1, 2, 3});
    CHECK_MSG(chest[puppet::kLowerLegs] < 30 && chest[puppet::kTorso] > 150 && chest[puppet::kHead] > 150, "%.0f %.0f %.0f %.0f", chest[0], chest[1], chest[2], chest[3]);
    // Three steps away, and behind a low wall.
    for (const float loss : from({0, 0.1f, 2.5f}, {0, 1, 2, 3})) CHECK_MSG(loss < 10, "%.1f", loss);
    const auto covered = from({0.2f, 0, 0.1f}, {puppet::kTorso, puppet::kHead});
    CHECK(covered[puppet::kLowerLegs] == 0 && covered[puppet::kUpperLegs] == 0);
}

// ---- where the wounds are

TEST(Wounds_AreWhereHeWasHit) {
    // He crouches, and his legs lie behind him. A bullet that is known to have met his knee leaves its wound at the knee, whatever is
    // nearer to the place in the world where the game has its box.
    const puppet::Links body = puppet::body_links({{{0, 0.9f, 0}, {}}, 0, 0});
    const Vec3 knee{0.03f, 0.1f, 0.147f};
    Hurt h{Hurt::By::Bullet, 40, {0, 0.7f, 0.2f}, {0, 0, -700}, {{{0, 0.7f, 0.2f}, {0, 0, -700}, 2000}}};
    h.pieces[0].spot = {puppet::kLowerLegs, knee};
    auto wounds = wounds_of(h, body);
    CHECK(wounds.size() == 1 && wounds[0].link == puppet::kLowerLegs);
    CHECK_MSG(distance(wounds[0].at, knee) < 0.002f, "%.3f %.3f %.3f", wounds[0].at.x, wounds[0].at.y, wounds[0].at.z);
    CHECK_EQ(link_pushed(h, body), int(puppet::kLowerLegs));
    CHECK(strain_of(h, body)[puppet::kLowerLegs] > 0 && strain_of(h, body)[puppet::kTorso] == 0);
    const puppet::Mark whole = puppet::wound_of(puppet::kLowerLegs, knee, 40);
    CHECK(wounds[0].damage == whole.damage && wounds[0].bleeding == puppet::bleeding_of_bullet(40));

    // A load of shot in the chest and in the thigh: each link has its own wound, as deep as its share, in the middle of what it has got.
    h.pieces.clear();
    for (const float x : {-0.05f, 0.05f, 0.0f}) h.pieces.push_back({{}, {0, 0, -400}, 300, {}, 0, {puppet::kTorso, {x, 0.1f, 0.14f}}});
    h.pieces.push_back({{}, {0, 0, -400}, 300, {}, 0, {puppet::kUpperLegs, {0, -0.1f, 0.15f}}});
    wounds = wounds_of(h, body);
    CHECK_EQ(wounds.size(), size_t(2));
    CHECK(wounds[0].link == puppet::kUpperLegs && wounds[1].link == puppet::kTorso);
    CHECK_EQ(wounds[0].damage, puppet::wound_of(puppet::kUpperLegs, {}, 10).damage);
    CHECK_EQ(wounds[1].damage, puppet::wound_of(puppet::kTorso, {}, 30).damage);
    CHECK(distance(wounds[1].at, {0, 0.1f, 0.15f}) < 1e-4f);  // on the skin
    CHECK_EQ(link_pushed(h, body), int(puppet::kTorso));

    // Of a hand nothing can be painted. He is pushed all the same.
    Hurt hand{Hurt::By::Bullet, 20, body[puppet::kTorso].p + Vec3{0, 0, 0.3f}, {0, 0, -700}};
    hand.spot.link = Spot::kHand;
    CHECK(wounds_of(hand, body).empty());
    CHECK_EQ(link_pushed(hand, body), int(puppet::kTorso));
    hand.by = Hurt::By::Blow;
    CHECK(wounds_of(hand, body).empty());

    // A blow goes by its place too.
    Hurt club{Hurt::By::Blow, 30, {0, 0.7f, 0.2f}, {0, 0, -5}};
    club.spot = {puppet::kLowerLegs, {0, 0.05f, -0.15f}};
    CHECK(wounds_of(club, body).size() == 1 && distance(wounds_of(club, body)[0].at, {0, 0.05f, -0.15f}) < 1e-4f && wounds_of(club, body)[0].bleeding == 0);
}

TEST(Wounds_OfWhoIsAloneAreAtTheNearestPlace) {
    // Nobody has said where it was: the game has hit its box, and the wound is at the place of his body that is nearest.
    const puppet::Links body = puppet::standing_links();
    Random random{5};
    for (int i = 0; i < 500; i++) {
        const Vec3 at{between(random, -0.3f, 0.3f), between(random, 0, 1.9f), between(random, -0.3f, 0.3f)};
        const Hurt h{i % 2 ? Hurt::By::Bullet : Hurt::By::Blow, 25, at, {0, 0, -1}};
        const auto wounds = wounds_of(h, body);
        CHECK(wounds.size() == 1);
        const Vec3 there = body[wounds[0].link].point(wounds[0].at);
        CHECK_MSG(distance(there, puppet::nearest_skin(body, at)) < 1e-3f, "%.2f %.2f %.2f", at.x, at.y, at.z);
    }
    // A blast is on the side from which it came, a fall leaves nothing, and neither does nonsense.
    const auto blast = wounds_of({Hurt::By::Blast, 60, {}, {0, 0, -3}}, body);
    CHECK(blast.size() == 1 && blast[0].at.z > 0.1f);
    CHECK(wounds_of({Hurt::By::Other, 60, {}, {0, -1, 0}}, body).empty());
    CHECK(wounds_of({Hurt::By::Bullet, 0, {}, {0, 0, 1}}, body).empty());
    const float none = std::nanf("");
    for (const Hurt::By by : {Hurt::By::Bullet, Hurt::By::Blow, Hurt::By::Blast})
        for (const puppet::Mark& m : wounds_of({by, 20, {none, 0, 0}, {none, 0, 0}, {{{none, 0, 0}, {none, 0, 0}, none}}}, body)) CHECK(finite(m.at) && m.link < puppet::kLinks);
}

TEST(Wounds_ThatOnlyHeSeesAreAtTheNearestPlaceToo) {
    // The game paints whatever costs him something on its own figures of him, by one rule: what it has really cost him, at the skin that is nearest.
    const puppet::Links body = puppet::standing_links();
    const Vec3 at{0.4f, 1.1f, 0.5f};
    Hurt hand{Hurt::By::Bullet, 60, at, {0, 0, -700}, {{at, {0, 0, -700}, 0}}};
    hand.spot.link = Spot::kHand;
    CHECK(wounds_of(hand, body).empty());
    CHECK(!only_for_me(hand, body));  // it has cost him nothing
    hand.cost = 21;
    const auto mark = only_for_me(hand, body);
    REQUIRE(mark.has_value());
    CHECK(distance(body[mark->link].point(mark->at), puppet::nearest_skin(body, at)) < 1e-3f);
    const puppet::Mark game = puppet::wound_of(mark->link, mark->at, 21);
    CHECK(mark->radius == game.radius && mark->damage == game.damage && mark->deform == game.deform && mark->bleeding == 0);
    Hurt nowhere{Hurt::By::Other, 60, {std::nanf(""), 0, 0}, {}};
    nowhere.cost = 60;
    CHECK(!only_for_me(nowhere, body));
}

TEST(Life_LimbsMendWithHim) {
    OwnLife life;
    life.set(Life::Alive);
    life.strain(puppet::kHead, 90, 0.9f);
    life.strain(puppet::kTorso, 90, 0);
    life.mend(0.3f);
    life.strain(puppet::kHead, 30, 0.3f);
    life.strain(puppet::kUpperLegs, 300, 3);  // more than anybody can take: only who is as new gets over it
    life.mend(0.9f);
    life.mend(1);
    life.strain(puppet::kTorso, 50, 0.5f);
    life.set(Life::Dead);
    life.settle(true);
    CHECK(life.state().exploded == 0 && life.state().severed == 0);
}

// The game can report the death from inside the blow, before anybody knows how strong it was.
TEST(Life_BlowAndDeathInAnyOrder) {
    const Push push{{1, 2, 3}, puppet::kTorso}, late{{9, 9, 9}, puppet::kHead};
    LifeState both[2];
    for (int order = 0; order < 2; order++) {
        OwnLife life;
        life.set(Life::Alive);
        if (order == 0) life.set(Life::Dead);
        life.pushed(push);
        life.strain(puppet::kHead, 150, 0);
        if (order == 1) life.set(Life::Dead);
        life.settle(true);
        both[order] = life.state();
        // What hits him afterwards hits a corpse, and that is not his any more.
        life.pushed(late);
        life.strain(puppet::kTorso, 150, 5);
        life.settle(true);
        CHECK(life.state() == both[order]);
    }
    CHECK(both[0] == both[1]);
    CHECK(both[0].push == push && both[0].exploded == 0b1000);
    // He has fallen from a roof, a minute after somebody had shot at him.
    OwnLife life;
    life.set(Life::Alive);
    life.pushed(push);
    life.settle(false);
    life.set(Life::Dead);
    life.settle(false);
    CHECK(life.state().push == Push{});
}

TEST(Life_ThePushThatKills) {
    // A rifle bullet into the chest, a pistol bullet into the head, a grenade beside him, a fall.
    const Hurt rifle{Hurt::By::Bullet, 89, {}, {0, 0, 850}}, pistol{Hurt::By::Bullet, 28, {}, {350, 0, 0}};
    const Hurt grenade{Hurt::By::Blast, 200, {}, {0, 1, 1}}, far{Hurt::By::Blast, 12, {}, {0, 0, 1}};
    CHECK(push_of(rifle, puppet::kTorso).link == puppet::kTorso);
    CHECK_IN_RANGE(length(push_of(rifle, puppet::kTorso).impulse), 6, 20);  // 10 g at 850 m/s: 8.5 Ns
    CHECK_IN_RANGE(length(push_of(pistol, puppet::kHead).impulse), 1, 4);   // 7.5 g at 350 m/s: 2.6 Ns
    CHECK(push_of(grenade, puppet::kTorso).link == Push::kAll);
    CHECK_IN_RANGE(length(push_of(grenade, puppet::kTorso).impulse), 10, 20);
    CHECK(near(normalized(push_of(grenade, 0).impulse), normalized(Vec3{0, 1, 1}), 1e-4f));
    CHECK_EQ(length(push_of(far, 0).impulse), 0.0f);
    CHECK(push_of({Hurt::By::Other, 1000, {}, {0, -1, 0}}, 0) == Push{});
    CHECK_EQ(length(push_of({Hurt::By::Bullet, 50, {}, {}}, 0).impulse), 0.0f);  // from nowhere
    CHECK_EQ(length(push_of({Hurt::By::Blast, 50, {}, {std::nanf(""), 0, 0}}, 0).impulse), 0.0f);

    // Only the link that was hit, or all of them; and never faster than a body can be believed to fly.
    CHECK(speed_of(push_of(rifle, puppet::kTorso), puppet::kTorso) > 0.2f && speed_of(push_of(rifle, puppet::kTorso), puppet::kHead) == 0);
    for (int i = 0; i < puppet::kLinks; i++) CHECK(speed_of(push_of(grenade, 0), i) > 0.3f);
    for (float amount : {1e3f, 1e6f, INFINITY})
        for (Hurt::By by : {Hurt::By::Bullet, Hurt::By::Blow, Hurt::By::Blast})
            CHECK_IN_RANGE(speed_of(push_of({by, amount, {}, {1, 0, 0}}, puppet::kHead), puppet::kHead), 1, 8.01f);
}

TEST(Life_WhoCounts) {
    const Counted alive{true, false, Life::Alive}, dead{true, false, Life::Dead}, silent{true, true, Life::Alive}, arriving{true, false, Life::Arriving},
        waiting{true, false, Life::Waiting}, leaving{true, false, Life::Leaving}, silent_dead{true, true, Life::Dead}, loading{};
    const auto lost = [](std::initializer_list<Counted> all) { return count_lives({all.begin(), all.size()}).lost(); };
    CHECK(!lost({}));
    CHECK(!lost({alive, dead}));
    CHECK(lost({dead}) && lost({dead, dead, dead}));
    CHECK(lost({dead, silent}) && lost({dead, loading, waiting}));  // nobody waits for who is not there
    CHECK(!lost({silent, silent_dead}) && !lost({loading}));        // and he does not lose the run either
    CHECK(!lost({dead, arriving}));                                 // he is on his feet in a second
    CHECK(!lost({dead, leaving}));
    const Counted all[] = {alive, dead, silent, waiting};
    const Lives lives = count_lives(all);
    CHECK(lives.alive == 1 && lives.dead == 1 && lives.away == 2);
}

TEST(Corpse_LiesAsLongAsTheGames) {
    float shortest = 100, longest = 0;
    for (u64 seed = 0; seed < 300; seed++) {
        CorpseClock clock{50, seed}, elsewhere{9000, seed};
        CHECK(std::fabs((clock.ends() - 50) - (elsewhere.ends() - 9000)) < 1e-6);  // the same on every machine
        const float lies = float(clock.ends() - 50);
        shortest = std::min(shortest, lies);
        longest = std::max(longest, lies);
        CHECK_EQ(clock.burst(clock.ends() - 0.001, 0b1111), -1);
        // Then all of it goes, one link after the other.
        u8 there = 0b1101;
        double now = clock.ends(), last = 0, first = now;
        int count = 0;
        for (; there && now < clock.ends() + 1; now += 1.0 / 240)
            if (const int link = clock.burst(now, there); link >= 0) {
                CHECK(there >> link & 1);
                there &= u8(~(1 << link));
                if (count++) CHECK_IN_RANGE(now - last, 0.009, 0.036);
                last = now;
            }
        CHECK_EQ(count, 3);
        CHECK(last - first < 0.08);
        CHECK_EQ(clock.burst(now + 1, 0), -1);
    }
    CHECK_IN_RANGE(shortest, 15, 15.5f);
    CHECK_IN_RANGE(longest, 24.5f, 25);
}

}  // namespace coop::bodies
