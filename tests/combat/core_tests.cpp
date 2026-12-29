// Each path through the core by itself.
#include "base/log.hpp"
#include "game/puppet/recorder.hpp"
#include "net/random.hpp"
#include "script_port.hpp"

using namespace coop;
using namespace coop::combat;
namespace schema = coop::game;

namespace {

constexpr i32 kHeadOf2 = 11, kTorsoOf2 = 12, kMyTorso = 13, kEnemy = 14, kItem = 15, kWing = 16, kMerchant = 17, kHisGun = 18;
constexpr i32 kLegsOf2 = 19, kHandOf2 = 20, kMyLegs = 21, kMyHand = 22, kMyBox = 23, kMyHead = 24;

void set_the_table(ScriptPort& p) {
    p.colliders[kHeadOf2] = {.thing = Thing::Player, .here = false, .player = 2, .part = Part::Head, .frame = {{5, 1.6f, 0}, axis_angle({0, 1, 0}, 1)}};
    p.colliders[kTorsoOf2] = {.thing = Thing::Player, .here = false, .player = 2, .part = Part::Torso, .frame = {{5, 1.1f, 0}, axis_angle({0, 1, 0}, 1)}};
    p.colliders[kLegsOf2] = {.thing = Thing::Player, .here = false, .player = 2, .part = Part::UpperLegs, .frame = {{5, 0.7f, 0}, axis_angle({0, 1, 0}, 1)}};
    p.colliders[kHandOf2] = {.thing = Thing::Player, .here = false, .player = 2, .part = Part::LeftHand, .frame = {{5, 1.1f, -0.4f}, {}}};
    p.colliders[kMyTorso] = {.thing = Thing::Player, .here = true, .player = p.me, .part = Part::Torso, .frame = p.body[puppet::kTorso]};
    p.colliders[kMyLegs] = {.thing = Thing::Player, .here = true, .player = p.me, .part = Part::LowerLegs, .frame = p.body[puppet::kLowerLegs]};
    p.colliders[kMyHand] = {.thing = Thing::Player, .here = true, .player = p.me, .part = Part::RightHand, .frame = {p.hands[1], {}}};
    p.colliders[kMyBox] = {.thing = Thing::Player, .here = true, .player = p.me, .boxed = true};
    p.colliders[kMyHead] = {.thing = Thing::Player, .here = true, .player = p.me, .part = Part::Head, .frame = p.body[puppet::kHead]};
    p.colliders[kEnemy] = {Thing::Enemy, p.me == 0};
    p.colliders[kMerchant] = {.thing = Thing::Enemy, .here = true, .person = true};
    p.colliders[kItem] = {Thing::Loose, false};
    p.colliders[kHisGun] = {.thing = Thing::Enemy, .here = false, .holder = 9, .hand = 1};
    p.colliders[kWing] = {Thing::Drone, p.me == 0};
    p.colliders[kWing].drone = 9;
    p.colliders[kWing].piece = 3;
    p.colliders[kWing].frame = {{5, 1, 0}, axis_angle({0, 0, 1}, 1)};
}

Shot my_gun() {
    Shot s;
    s.gun = 20;
    s.ammo = 21;
    s.muzzle = {0, 1, 0};
    return s;
}

/// Pulls the trigger; returns the number of the projectile.
u64 shoot(Desk& d, Vec3 velocity = {0, 0, 800}) {
    static u64 id = 100;
    d.core.shot_begins(3, my_gun());
    d.core.projectile_made(++id, velocity);
    d.core.recorder().sound(false, false);
    d.core.shot_ends();
    return id;
}

Contact contact_at(Vec3 at, float speed = 700) {
    Contact c;
    c.velocity = c.after_shell = {0, 0, speed};
    c.mass = c.mass_after_shell = c.mass_after = 0.004f;
    c.at = at;
    c.normal = {0, 0, -1};
    return c;
}

PlayerHit hit_from(int attacker, int victim, Part part = Part::Head, u32 number = 1) {
    PlayerHit h;
    h.number = number;
    h.attacker = rep::PeerId(attacker);
    h.victim = rep::PeerId(victim);
    h.bullets.push_back({part, 21, 20, 800, {contact_at({0, 0, 0.1f})}});
    return h;
}

puppet::Hit call_of(puppet::Leaf leaf, u32 stroke, float amount, puppet::Blow blow = puppet::Blow::Bullet, int link = 2) {
    puppet::Hit h;
    h.blow = blow;
    h.leaf = leaf;
    h.stroke = stroke;
    h.link = link;
    h.amount = amount;
    h.normal = {0, 0, 1};
    if (leaf == puppet::Leaf::TookDamage) {
        h.integrity = amount * 0.25f;
        h.mustard = amount * 0.5f;
        h.bleeding = amount * 0.125f;
    }
    return h;
}

std::vector<puppet::Hit> bullet_stroke(u32 stroke, float amount, int link = 2) {
    using puppet::Leaf;
    return {call_of(Leaf::DamageIntegrity, stroke, amount * 0.25f, puppet::Blow::Bullet, link), call_of(Leaf::DepleteMustard, stroke, amount * 0.5f, puppet::Blow::Bullet, link),
            call_of(Leaf::AddBleeding, stroke, amount * 0.125f, puppet::Blow::Bullet, link), call_of(Leaf::TookDamage, stroke, amount, puppet::Blow::Bullet, link)};
}

puppet::Mark mark_at(Vec3 at) {
    puppet::Mark m;
    m.at = at;
    m.radius = 0.05f;
    m.damage = 1;
    return m;
}

}  // namespace

// ---- my bullet on another player

TEST(Core_MyBulletOnAPlayerIsToldToTheHost) {
    Desk d;
    set_the_table(d.port);
    const u64 id = shoot(d);
    const Struck head = d.port.colliders[kHeadOf2];
    const auto v = d.core.judge(id, kHeadOf2, contact_at(head.frame.point({0.1f, 0.05f, 0})));
    CHECK(!v.keep && v.show);
    d.core.judge(shoot(d), kTorsoOf2, contact_at({5.1f, 1, 0}));
    d.frame();
    const auto sent = d.port.take(schema::kPlayerHit);
    CHECK_EQ(sent.size(), size_t(1));
    CHECK(sent[0].to.peer == rep::kHost && sent[0].how == rep::Delivery::Ordered);
    const PlayerHit h = sent[0].as<PlayerHit>();
    CHECK_EQ(int(h.attacker), 1);
    CHECK_EQ(int(h.victim), 2);
    CHECK_EQ(h.bullets.size(), size_t(2));
    CHECK(h.bullets[0].part == Part::Head && h.bullets[0].ammo == 21 && h.bullets[0].gun == 20 && h.bullets[0].speed == 800);
    CHECK(distance(h.bullets[0].contacts[0].at, {0.1f, 0.05f, 0}) < 1e-5f);
    CHECK(h.bullets[0].contacts[0].velocity == Vec3(0, 0, 700));  // in the world, untouched
    CHECK(h.bullets[1].part == Part::Torso && std::fabs(h.bullets[1].contacts[0].at.y + 0.1f) < 1e-5f);
    CHECK_EQ(d.core.counts().claims_sent, 1u);
    d.frame();
    CHECK(d.port.take(schema::kPlayerHit).empty());
}

// Two links that meet have a crease, and there a bullet touches both at once: the game then makes two contacts of it, each with its share.
TEST(Core_OneBulletIsOneHit) {
    Desk d;
    set_the_table(d.port);
    const Vec3 crease{5, 0.9f, 0.1f};
    // Through his hand, and into the place where his chest meets his legs.
    const u64 id = shoot(d);
    d.core.judge(id, kHandOf2, contact_at({5, 1.1f, -0.3f}));
    d.core.judge(id, kTorsoOf2, contact_at(crease, 700));
    d.core.judge(id, kLegsOf2, contact_at(crease + Vec3{0, 0.0002f, 0}, 500));
    // It does not go on from there: whatever it meets behind that is no hit any more, and is not seen.
    const auto beyond = d.core.judge(id, kLegsOf2, contact_at({5, 0.7f, 0.15f}, 300));
    CHECK(!beyond.keep && !beyond.show);
    d.core.judge(shoot(d), kLegsOf2, contact_at({5, 0.7f, 0.15f}, 200));  // another bullet is another hit
    d.frame();
    PlayerHit h = d.port.take(schema::kPlayerHit)[0].as<PlayerHit>();
    CHECK_EQ(h.bullets.size(), size_t(3));
    CHECK(h.bullets[0].part == Part::LeftHand && h.bullets[0].contacts.size() == 1);
    CHECK(h.bullets[1].part == Part::Torso && h.bullets[1].contacts.size() == 2);
    CHECK(distance(h.bullets[1].contacts[1].at, h.bullets[1].contacts[0].at) < 0.001f);
    CHECK(h.bullets[2].part == Part::UpperLegs && h.bullets[2].contacts.size() == 1);

    // The same on me.
    const u64 mine = shoot(d);
    const auto shin = d.core.judge(mine, kMyLegs, contact_at({0, 0.3f, 0.05f})), chest = d.core.judge(mine, kMyTorso, contact_at({0, 1, 0.05f}));
    CHECK(shin.keep && shin.told && !chest.keep && !chest.show && !chest.told);
    CHECK_EQ(d.port.really.size(), size_t(1));
    // It glances off his forehead and goes in at the throat: still one hit, of what it has met first.
    const u64 twice = shoot(d);
    const Pose head = d.port.body[puppet::kHead];
    Contact glances = contact_at(head.point({0, 0.2f, 0.15f}));
    glances.type = Contact::Type::Ricochet;
    const auto first = d.core.judge(twice, kMyHead, glances), then = d.core.judge(twice, kMyHead, contact_at(head.point({0, -0.2f, 0.15f}), 400));
    CHECK(first.told && then.told && first.told->box == Box::Head && then.told->box == Box::Head && then.told->at == first.told->at);
    const u64 low = shoot(d);
    CHECK(d.core.judge(low, kMyHead, contact_at(head.point({0, -0.2f, 0.15f}))).told->box == Box::Torso);
    // In the next frame its number can stand for another one.
    d.frame();
    CHECK(d.core.judge(mine, kMyTorso, contact_at({0, 1, 0.05f})).keep);
}

// ---- what meets my own body

TEST(Core_WhatMeetsMyBodyIsToldAsAHitOnABox) {
    Desk d;
    // He crouches, and his legs lie behind him on the ground, where the game has nothing of him.
    d.port.stand({{0, 0.9f, 0}, {}});
    set_the_table(d.port);
    const Pose legs = d.port.body[puppet::kLowerLegs], chest = d.port.body[puppet::kTorso];
    CHECK(legs.p.z < -0.6f);
    const auto share = [&](Vec3 told) {  // Player.ProjectileHit
        const Shape box = d.port.my_box(Box::Torso);
        const float t = clamp01((inverse(box.frame).point(told).y - 0.2f) / (box.height - 0.4f));
        return 0.8f * (0.25f + 0.75f * t * t);
    };
    const auto shot = [&](i32 collider, Vec3 at, Tag tag) {
        d.core.enter(tag);
        static u64 id = 9000;
        d.core.projectile_made(++id, {0, 0, 800});
        d.core.leave();
        return d.core.judge(id, collider, contact_at(at));
    };
    for (Tag tag : {Tag::Own, Tag::Shared}) {
        const auto leg = shot(kMyLegs, legs.point({0, -0.1f, 0.15f}), tag);
        CHECK(leg.keep && !leg.show && leg.told && leg.told->box == Box::Torso);
        CHECK_MSG(std::fabs(share(leg.told->at) - 0.2f) < 1e-4f, "%.3f", share(leg.told->at));
        CHECK(d.port.really.back().part == Part::LowerLegs && distance(d.port.really.back().at, {0, -0.1f, 0.15f}) < 1e-5f && d.port.really.back().told == leg.told->at);
        const auto breast = shot(kMyTorso, chest.point({0, 0.2f, 0.15f}), tag), belly = shot(kMyTorso, chest.point({0, 0, 0.15f}), tag);
        CHECK_MSG(std::fabs(share(breast.told->at) - 0.8f) < 0.01f && std::fabs(share(belly.told->at) - 0.64f) < 0.01f, "%.3f %.3f", share(breast.told->at), share(belly.told->at));
        const auto hand = shot(kMyHand, {1, 1, 0.1f}, tag);
        CHECK(hand.told && hand.told->box == Box::RightHand && hand.told->at == Vec3(1, 1, 0.1f));
        // While it is not his body that bullets meet, the game's own box is told nothing: it is what was hit.
        const auto box = shot(kMyBox, {0, 0.5f, 0.2f}, tag);
        CHECK(box.keep && !box.told);
    }
    // A picture of a friend's bullet does nothing at all, and what comes out of me is no hit.
    const size_t before = d.port.really.size();
    CHECK(!shot(kMyLegs, legs.p, Tag::Ghost).keep);
    Contact out = contact_at(legs.p);
    out.type = Contact::Type::Exit;
    CHECK(!d.core.judge(shoot(d), kMyLegs, out).told);
    CHECK_EQ(d.port.really.size(), before);
}

TEST(Core_PelletsInSeveralLinksAreOneDamage) {
    // Nine pellets of one load, spread from his neck to his knees, and one in the face. The formula of the game is not a sum.
    Desk d(2);
    PlayerHit h;
    h.number = 1;
    h.attacker = 1;
    h.victim = 2;
    for (int i = 0; i < 9; i++) add_bullet(h, Part(i % 3), contact_at({0, 0, 0.15f}, 400.0f - float(i)), Item(21), Item(20), 400);
    add_bullet(h, Part::UpperLegs, contact_at({0, 0, 0.15f}, 90), Item(31), Item(30), 100);  // a slower one, of another gun
    add_bullet(h, Part::Head, contact_at({0, 0, 0.15f}, 400), Item(21), Item(20), 400);
    add_bullet(h, Part::RightHand, contact_at({0, 0, 0.1f}, 400), Item(21), Item(20), 400);
    d.receive(0, schema::kPlayerHit, h);
    d.frame();
    CHECK_EQ(d.port.hits.size(), size_t(3));
    CHECK(d.port.boxes == std::vector<Box>({Box::RightHand, Box::Torso, Box::Head}));
    CHECK_EQ(d.port.hits[1].contacts.size(), size_t(10));
    CHECK(d.port.hits[1].ammo == 31 && d.port.hits[1].gun == 30 && d.port.hits[1].speed == 100);  // as the game takes it from the weakest
    CHECK_EQ(d.port.really.size(), size_t(12));
    CHECK_EQ(d.port.take(schema::kHitResult)[0].as<HitResult>().damage.size(), size_t(3));
}

TEST(Core_HisThroatIsUnderHisVest) {
    // A friend's shots into the forehead and into the throat, and a blow on the throat: the game counts two of them on the torso.
    Desk d(2);
    PlayerHit h;
    h.number = 1;
    h.attacker = 1;
    h.victim = 2;
    add_bullet(h, Part::Head, contact_at({0, 0.2f, 0.15f}, 400), Item(21), Item(20), 400);
    add_bullet(h, Part::Head, contact_at({0, -0.2f, 0.15f}, 300), Item(21), Item(20), 400);
    add_bullet(h, Part::Torso, contact_at({0, 0.1f, 0.15f}, 350), Item(21), Item(20), 400);
    h.blows.push_back({Part::Head, 30, 40, {0, -0.2f, 0.15f}, {1, 0, 0}});
    d.receive(0, schema::kPlayerHit, h);
    d.frame();
    CHECK(d.port.boxes == std::vector<Box>({Box::Torso, Box::Head, Box::Torso}));
    CHECK(d.port.hits[0].contacts.size() == 2 && d.port.hits[1].contacts.size() == 1);
    // The wounds stay at the link that was hit.
    CHECK_EQ(d.port.really.size(), size_t(4));
    int heads = 0;
    for (const auto& r : d.port.really) heads += r.part == Part::Head;
    CHECK_EQ(heads, 3);
}

TEST(Core_NobodyIsHitWhoIsNotThere) {
    Desk d;
    set_the_table(d.port);
    d.port.hittable[2] = false;  // dead, away or in his tube
    CHECK(d.core.judge(shoot(d), kHeadOf2, contact_at({5, 1.6f, 0})).show);
    d.frame();
    CHECK(d.port.take(schema::kPlayerHit).empty());
}

TEST(Core_TheHostSendsHisOwnHitsToTheVictim) {
    Desk d(0);
    set_the_table(d.port);
    d.core.judge(shoot(d), kHeadOf2, contact_at({5, 1.6f, 0}));
    d.frame();
    const auto sent = d.port.take(schema::kPlayerHit);
    CHECK_EQ(sent.size(), size_t(1));
    CHECK_EQ(int(sent[0].to.peer), 2);
}

TEST(Core_TheHostLooksAtAClaimAndPassesItOn) {
    Desk d(0);
    PlayerHit h = hit_from(3, 2);  // it says it was player 3, but it comes from 1
    d.receive(1, schema::kPlayerHit, h);
    auto sent = d.port.take(schema::kPlayerHit);
    CHECK_EQ(sent.size(), size_t(1));
    CHECK_EQ(int(sent[0].to.peer), 2);
    CHECK_EQ(int(sent[0].as<PlayerHit>().attacker), 1);
    // The same again counts once.
    d.receive(1, schema::kPlayerHit, h);
    CHECK(d.port.take(schema::kPlayerHit).empty());
    CHECK_EQ(d.core.counts().repeated, 1u);
    // Nonsense ends here, and the attacker learns why.
    h.number = 2;
    h.bullets[0].contacts[0].at = {0, 9, 0};
    d.receive(1, schema::kPlayerHit, h);
    CHECK(d.port.take(schema::kPlayerHit).empty());
    sent = d.port.take(schema::kHitResult);
    CHECK_EQ(sent.size(), size_t(1));
    const HitResult r = sent[0].as<HitResult>();
    CHECK_EQ(int(sent[0].to.peer), 1);
    CHECK_EQ(r.claim, 2u);
    CHECK(Refusal(r.refusal) == Refusal::TooFar);
    CHECK_EQ(d.core.counts().refused[size_t(Refusal::TooFar)], 1u);
}

TEST(Core_ALoopThatShootsEndsAtTheHost) {
    Desk d(0);
    for (u32 n = 1; n <= 500; n++) d.receive(1, schema::kPlayerHit, hit_from(1, 2, Part::Head, n));
    CHECK_EQ(d.port.take(schema::kPlayerHit).size(), size_t(60));
    CHECK_EQ(d.core.counts().refused[size_t(Refusal::TooMany)], 440u);
    // The others are not held responsible for it.
    d.receive(3, schema::kPlayerHit, hit_from(3, 2));
    CHECK_EQ(d.port.take(schema::kPlayerHit).size(), size_t(1));
}

TEST(Core_AfterAHoleInTheNetworkEverythingCounts) {
    // Two guns for twelve seconds, all in one packet. He did not shoot faster than he can.
    Desk d(0);
    u32 number = 0;
    for (double age = 12; age > 0; age -= 1.0 / 30) {
        number++;
        d.receive(1, schema::kPlayerHit, hit_from(1, 2, Part::Head, number), rep::kNoEntity, age);
        EnemyHit h;
        h.number = 10000 + number;
        for (u32 link = 0; link < 3; link++)
            for (const puppet::Hit& c : bullet_stroke(link, 40, int(link))) h.calls.push_back(c);
        d.receive(1, schema::kEnemyHit, h, 9, age);
    }
    d.frame();
    CHECK_EQ(d.port.take(schema::kPlayerHit).size(), size_t(number));
    CHECK_EQ(d.port.calls.size(), size_t(number) * 12);
    CHECK_EQ(d.core.counts().refused[size_t(Refusal::TooMany)], 0u);
    CHECK(d.core.counts().text().find("passed on") != std::string::npos);
}

TEST(Core_TheVictimSuffersWithHisOwnBody) {
    Desk d(2);
    d.port.stand({{3, 0.9f, 4}, axis_angle({0, 1, 0}, 2)}, 0, 2);  // he has crouched since, and turned round
    PlayerHit h = hit_from(1, 2, Part::LowerLegs);
    h.bullets[0].contacts[0].at = {0.1f, 0.1f, 0.1f};
    d.receive(0, schema::kPlayerHit, h);
    CHECK(d.port.hits.empty());  // not from inside receive()
    d.frame();
    CHECK_EQ(d.port.hits.size(), size_t(1));
    CHECK(d.port.boxes[0] == Box::Torso);
    const Contact& c = d.port.hits[0].contacts[0];
    // The leg stays a leg, and the front of it the front, although it lies on the ground behind him.
    const Vec3 told = inverse(d.port.my_box(Box::Torso).frame).point(c.at);
    CHECK_MSG(told.y < 0.28f && told.z > 0, "%.2f %.2f %.2f", told.x, told.y, told.z);
    CHECK_EQ(d.port.really.size(), size_t(1));
    CHECK(d.port.really[0].told == c.at && d.port.really[0].part == Part::LowerLegs && distance(d.port.really[0].at, {0.1f, 0.1f, 0.1f}) < 1e-5f);
    CHECK(c.velocity == Vec3(0, 0, 700));
    CHECK_EQ(int(d.port.culprits[0].player), 1);
    CHECK_EQ(int(d.port.culprits[0].weapon), 20);
    const auto sent = d.port.take(schema::kHitResult);
    CHECK_EQ(sent.size(), size_t(1));
    CHECK_EQ(int(sent[0].to.peer), 1);
    const HitResult r = sent[0].as<HitResult>();
    CHECK(r.claim == 1 && r.refusal == 0 && r.damage.size() == 1 && r.damage[0] == 10 && r.health == 90 && !r.dead);
}

TEST(Core_ADeadOneIsNotHit) {
    Desk d(2);
    d.port.alive = false;
    d.receive(0, schema::kPlayerHit, hit_from(1, 2));
    d.frame();
    CHECK(d.port.hits.empty());
    CHECK(Refusal(d.port.take(schema::kHitResult)[0].as<HitResult>().refusal) == Refusal::NotInPlay);
    // And it does not wait for him to come back.
    d.port.alive = true;
    d.frame();
    CHECK(d.port.hits.empty());
}

TEST(Core_DamageIsNeverTooLate) {
    Desk d(2);
    d.receive(0, schema::kPlayerHit, hit_from(1, 2), rep::kNoEntity, 40);
    d.frame();
    CHECK_EQ(d.port.hits.size(), size_t(1));
}

TEST(Core_AFailureOfTheGameCostsOneClaim) {
    Desk d(2);
    d.port.throws = 1;
    d.receive(0, schema::kPlayerHit, hit_from(1, 2, Part::Head, 1));
    d.receive(0, schema::kPlayerHit, hit_from(3, 2, Part::Head, 1));
    CHECK_THROWS(d.frame(), std::runtime_error);
    d.frame();
    d.frame();
    CHECK_EQ(d.port.hits.size(), size_t(1));
    CHECK_EQ(int(d.port.culprits.back().player), 3);
}

TEST(Core_OnlyTheHostSpeaksForOthers) {
    Desk d(2);
    d.receive(1, schema::kPlayerHit, hit_from(1, 2));  // around the host
    d.receive(0, schema::kPlayerHit, hit_from(1, 3));  // for somebody else
    Shot s = my_gun();
    s.enemy = 5;
    s.count = 1;
    d.receive(1, schema::kShot, s);                    // only the host has enemies
    d.receive(1, schema::kSwing, Swing{1, 2, 3, 0, 1, 50}, 5);
    d.receive(1, schema::kEnemyHit, EnemyHit{});
    for (int i = 0; i < 80; i++) d.frame();
    CHECK(d.port.hits.empty() && d.port.fired.empty() && d.port.calls.empty() && d.port.blows.empty());
}

// ---- blows

namespace {

puppet::Hit blow_on(puppet::Blow blow, float strength, int link = 2) {
    static int weapons[64];
    static int next = 0;
    puppet::Hit h = call_of(puppet::Leaf::TookDamage, u32(++next), 1, blow, link);
    h.strength = strength;
    h.weapon = reinterpret_cast<::game::Component*>(&weapons[next % 64]);
    h.at = {0.1f, 0.2f, 0};
    h.way = {4, 0, 0};
    h.direction = {-4, 0, 0};
    return h;
}

}  // namespace

TEST(Core_ABlowOnAPlayerTakesItsMarksAlong) {
    Desk d;
    d.port.other_body = {{5, 0, 0}, axis_angle({0, 1, 0}, 1)};
    d.port.in_use = {30, 60};
    puppet::Hit hits[] = {blow_on(puppet::Blow::Blunt, 12), {}, {}};
    hits[1].leaf = puppet::Leaf::Paint;
    hits[1].mark = mark_at({0.1f, 0.2f, 0});
    hits[2] = call_of(puppet::Leaf::DamageIntegrity, 1, 7, puppet::Blow::Blunt, 2);
    d.core.player_struck(2, hits);
    d.frame(1.0 / 72, false);  // damage does not wait for the network tick
    const auto sent = d.port.take(schema::kPlayerHit);
    CHECK_EQ(sent.size(), size_t(1));
    const PlayerHit h = sent[0].as<PlayerHit>();
    CHECK_EQ(h.blows.size(), size_t(1));
    CHECK(h.blows[0].amount == 60 && h.blows[0].weapon == 30 && h.blows[0].part == Part::Torso);
    CHECK(distance(h.blows[0].at, {0.1f, 0.2f, 0}) < 1e-5f);
    CHECK(distance(h.blows[0].direction, d.port.other_body.q * Vec3{4, 0, 0}) < 1e-5f);
    CHECK_EQ(h.marks.size(), size_t(1));
    CHECK_EQ(h.strain[2].integrity, 7.0f);
    CHECK_EQ(d.port.count("painted player 1"), 1);
}

// A friend crouches, and his legs lie folded behind him, up to more than a metre from where he stands. A knife in his shin is an honest blow like
// any other, and on his own machine it is his shin as well.
TEST(Core_ABlowOnFoldedLegsCounts) {
    for (const float eyes : {1.6f, 1.1f, 0.9f, 0.6f}) {
        Desk mine, his(2);
        his.port.stand({{0, eyes, 0}, {}});
        for (int link = 0; link < puppet::kLinks; link++)
            for (const Vec3 at : {Vec3{0, -0.15f, 0.15f}, Vec3{0.15f, 0.1f, 0}, Vec3{0, -0.3f, 0}, Vec3{0, 0.15f, -0.15f}}) {
                mine.port.other_body = his.port.body[size_t(link)];
                puppet::Hit h = blow_on(puppet::Blow::BladeIn, 0, link);
                h.at = at;
                mine.frame(0.5);
                mine.core.player_struck(2, {&h, 1});
                mine.frame();
                const auto sent = mine.port.take(schema::kPlayerHit);
                CHECK_MSG(sent.size() == 1, "eyes at %.1f m, link %d: nothing is said", eyes, link);
                if (sent.empty()) continue;
                const PlayerHit hit = sent[0].as<PlayerHit>();
                CHECK(hit.blows.size() == 1 && hit.blows[0].part == Part(link) && distance(hit.blows[0].at, at) < 1e-5f);
                his.port.blows.clear(), his.port.really.clear();
                his.frame(0.5);
                his.receive(0, schema::kPlayerHit, hit);
                his.frame();
                CHECK_EQ(his.port.blows.size(), size_t(1));
                CHECK(his.port.really.size() == 1 && his.port.really[0].part == Part(link) && distance(his.port.really[0].at, at) < 1e-3f);
            }
        CHECK_EQ(mine.core.counts().rejected[size_t(Refusal::TooFar)], 0u);
    }
}

TEST(Core_ATouchIsNoBlowAndASwingIsOne) {
    Desk d;
    puppet::Hit h = blow_on(puppet::Blow::Blunt, 2);
    d.core.player_struck(2, {&h, 1});
    d.frame();
    CHECK(d.port.take(schema::kPlayerHit).empty());
    h.strength = 12;
    for (int i = 0; i < 10; i++) {
        d.core.player_struck(2, {&h, 1});
        d.frame();
    }
    CHECK_EQ(d.port.take(schema::kPlayerHit).size(), size_t(1));
    d.frame(0.4);
    d.core.player_struck(2, {&h, 1});
    d.frame();
    CHECK_EQ(d.port.take(schema::kPlayerHit).size(), size_t(1));
}

TEST(Core_WhatIsPushedOnAfterABlow) {
    // The shaft of a crowbar has met him, and the hand goes on. A touch is no blow, and a blade that is in him already is none either.
    Desk d;
    puppet::Hit h = blow_on(puppet::Blow::Blunt, 2);
    const auto struck = [&] { d.core.player_struck(2, {&h, 1}), d.frame(0.1); };
    struck();
    CHECK(!d.core.pushed_on(h.weapon, 2));
    h.strength = 12;
    d.core.player_struck(2, {&h, 1});
    CHECK(!d.core.pushed_on(h.weapon, 2));  // with the blow itself its claw may go in
    d.frame(0.1);
    CHECK(d.core.pushed_on(h.weapon, 2) && !d.core.pushed_on(h.weapon, 1));
    struck(), struck();
    CHECK(d.core.pushed_on(h.weapon, 2));
    d.frame(0.3);
    CHECK(!d.core.pushed_on(h.weapon, 2));
    h.blow = puppet::Blow::BladeIn;
    struck();
    CHECK(!d.core.pushed_on(h.weapon, 2));
}

TEST(Core_AHandInFrontTakesTheBlow) {
    Desk d;
    d.port.other_hands[1] = {0.15f, 0.2f, 0};
    const puppet::Hit h = blow_on(puppet::Blow::BladeIn, 0);
    d.core.player_struck(2, {&h, 1});
    d.frame();
    const PlayerHit hit = d.port.take(schema::kPlayerHit)[0].as<PlayerHit>();
    CHECK(hit.blows[0].part == Part::RightHand);
    CHECK_EQ(hit.blows[0].amount, kBladeGoesIn / 2);
}

TEST(Core_ABlowAlwaysSaysWhereItCameFrom) {
    // How a killed player falls is worked out from it.
    Desk d;
    puppet::Hit h = blow_on(puppet::Blow::Blunt, 12, puppet::kHead);
    h.way = {};
    h.normal = {0, 0, 1};
    d.core.player_struck(2, {&h, 1});
    d.frame();
    const PlayerHit hit = d.port.take(schema::kPlayerHit)[0].as<PlayerHit>();
    CHECK(hit.blows[0].part == Part::Head);
    CHECK(distance(hit.blows[0].direction, {0, 0, -1}) < 1e-5f);
}

TEST(Core_TheLogNamesEveryHoleThatIMake) {
    static std::string said;
    said.clear();
    coop::log::set_sink([](coop::log::Level, const char* line) { said += line; });
    Desk d;
    puppet::Hit paint;
    paint.leaf = puppet::Leaf::Paint, paint.blow = puppet::Blow::Blunt;
    paint.mark = mark_at({0, 0.1f, 0.1f});
    paint.mark.damage = 0;
    d.core.player_struck(2, {&paint, 1}), d.frame();
    CHECK(said.find("hole") == std::string::npos);
    // Nothing blunt opens anybody. If it ever does it is to be seen at once.
    paint.mark.damage = 1;
    d.core.player_struck(2, {&paint, 1}), d.frame();
    CHECK(said.find("my BLOW makes a hole in player 2") != std::string::npos);
    said.clear();
    // A blade paints lines while it is in him, and leaves a round hole where it comes out.
    puppet::Hit out;
    out.leaf = puppet::Leaf::AddBleeding, out.blow = puppet::Blow::BladeOut, out.link = 2, out.at = {0, 0.1f, 0.1f}, out.amount = 9;
    d.core.player_struck(2, {&out, 1}), d.frame();
    CHECK(said.find("my blade makes a hole in player 2: link 2, 0.040 m, 0.50 open") != std::string::npos);
    said.clear();
    // Of bullets nothing is painted here at all: his own game does that.
    set_the_table(d.port);
    const auto met = [&](i32 collider, Vec3 at) { d.core.judge(shoot(d), collider, contact_at(at)); };
    met(kTorsoOf2, {5, 1.1f, -0.15f}), met(kTorsoOf2, {5, 1.2f, -0.15f}), met(kLegsOf2, {5, 0.7f, -0.15f}), met(kHandOf2, {5, 1.1f, -0.45f}), d.frame();
    CHECK_MSG(said.find("my bullets make holes in player 2: 2 in link 2, 1 in link 1") != std::string::npos, "%s", said.c_str());
    said.clear();
    met(kHandOf2, {5, 1.1f, -0.45f}), d.frame();
    CHECK(said.find("hole") == std::string::npos);
    coop::log::set_sink(nullptr);
}

/// A gun strikes somebody with its muzzle, and in the same tick the shot goes off there; a claw strikes and is out again at once. The hole is not as wide as the dent.
TEST(Core_AHoleInADentGoesOutSmall) {
    puppet::Hit dent;
    dent.leaf = puppet::Leaf::Paint, dent.blow = puppet::Blow::Blunt, dent.link = 2, dent.stroke = 1, dent.strength = 5;
    dent.mark = mark_at({0, 0.05f, 0.14f});
    dent.mark.link = 2, dent.mark.radius = 0.1f, dent.mark.damage = 0, dent.mark.deform = 0.17f;
    const auto small = [](std::span<const puppet::Mark> marks) {
        REQUIRE(marks.size() == 2);
        CHECK(!puppet::is_hole(marks[0]) && marks[0].radius > 0.09f);
        CHECK_MSG(puppet::is_hole(marks[1]) && marks[1].radius < 0.045f, "%s", puppet::in_words(marks[1]).c_str());
    };
    Desk d;
    puppet::Hit shot = dent;
    shot.blow = puppet::Blow::Bullet, shot.stroke = 2, shot.mark.at.x = 0.003f, shot.mark.radius = 0.03f, shot.mark.damage = 2, shot.mark.deform = 1;
    d.core.enemy_struck(9, {&dent, 1}), d.frame(1.0 / 72, false);
    d.core.enemy_struck(9, {&shot, 1}), d.frame();
    const auto enemy = d.port.take(schema::kEnemyHit);
    REQUIRE(enemy.size() == 1);
    small(enemy[0].as<EnemyHit>().marks);

    puppet::Hit out;
    out.leaf = puppet::Leaf::AddBleeding, out.blow = puppet::Blow::BladeOut, out.link = 2, out.at = {0, 0.05f, 0.14f}, out.amount = 9;
    d.core.player_struck(2, {&dent, 1}), d.frame(1.0 / 72, false);
    d.core.player_struck(2, {&out, 1}), d.frame();
    const auto player = d.port.take(schema::kPlayerHit);
    REQUIRE(player.size() == 1);
    small(player[0].as<PlayerHit>().marks);
}

TEST(Core_CutsLeaveMarksWithoutDamage) {
    Desk d;
    puppet::Hit cut;
    cut.blow = puppet::Blow::BladeCuts;
    cut.leaf = puppet::Leaf::Paint;
    cut.mark = mark_at({0, 0.1f, 0.1f});
    d.core.player_struck(2, {&cut, 1});
    d.frame(1.0 / 72, false);
    CHECK(d.port.take(schema::kPlayerHit).empty());  // these wait for the tick
    puppet::Hit out = call_of(puppet::Leaf::AddBleeding, 2, 9, puppet::Blow::BladeOut);
    d.core.player_struck(2, {&out, 1});
    d.frame();
    const PlayerHit h = d.port.take(schema::kPlayerHit)[0].as<PlayerHit>();
    CHECK(h.blows.empty() && h.bullets.empty());
    CHECK_EQ(h.marks.size(), size_t(2));
    CHECK(h.marks[1].bleeding > 7 && h.marks[1].bleeding < 11);
    // The game has painted the cut here, and not the hole: that comes back with his wounds, and is on my picture of him as on everybody's.
    CHECK_EQ(d.port.count("painted player 1"), 1);
    CHECK_EQ(d.port.count("painted player"), 1);

    Desk victim(2);
    victim.receive(0, schema::kPlayerHit, h);
    victim.frame();
    CHECK_EQ(victim.port.my_marks.size(), size_t(2));
    CHECK(victim.port.blows.empty());
}

TEST(Core_TheVictimOfABlow) {
    Desk d(2);
    PlayerHit h;
    h.number = 1;
    h.attacker = 3;
    h.victim = 2;
    h.blows.push_back({Part::Head, 30, 40, {0, 0, 0.1f}, {1, 0, 0}});
    h.marks = {mark_at({0, 0, 0.1f})};
    h.strain[3] = {5, 0};
    d.receive(0, schema::kPlayerHit, h);
    d.frame();
    CHECK_EQ(d.port.blows.size(), size_t(1));
    CHECK(d.port.boxes[0] == Box::Head);
    CHECK(distance(d.port.blows[0].at, d.port.body[puppet::kHead].point({0, 0, 0.1f})) < 1e-6f);
    CHECK_EQ(d.port.blows[0].amount, 40.0f);
    CHECK_EQ(d.port.count("strike_me with 1 marks"), 1);
    CHECK_EQ(d.port.count("strain 3"), 1);
    // What he loses when he dies is decided at that moment.
    CHECK(d.port.log[0] == "strain 3");
    CHECK(d.port.my_marks.empty());
    const HitResult r = d.port.take(schema::kHitResult)[0].as<HitResult>();
    CHECK(r.dead && r.health == 0 && r.damage[0] == 50);
}

// ---- hits on enemies

TEST(Core_AHitOnAnEnemyGoesToTheHostWithTheTick) {
    Desk d;
    set_the_table(d.port);
    const auto v = d.core.judge(shoot(d), kEnemy, contact_at({}));
    CHECK(v.keep && !v.show);  // the hit code of the game runs on his picture
    d.core.enemy_struck(9, bullet_stroke(1, 40));
    d.frame(1.0 / 72, false);
    CHECK(d.port.take(schema::kEnemyHit).empty());
    d.core.enemy_struck(9, bullet_stroke(2, 80));
    d.frame();
    const auto sent = d.port.take(schema::kEnemyHit);
    CHECK_EQ(sent.size(), size_t(1));
    CHECK(sent[0].about == 9 && sent[0].to.peer == rep::kHost && sent[0].how == rep::Delivery::Ordered);
    CHECK_EQ(sent[0].as<EnemyHit>().calls.size(), size_t(8));
}

namespace {

/// My player drives blades into the picture of an enemy, one step of the physics in each frame. Every stroke takes a point of mustard and leaves a mark.
struct Blades {
    static constexpr double kStep = 1.0 / 72;
    Desk d;
    int weapon = 0, blades[2] = {};  // their addresses are their names
    u32 stroke = 0;
    // What the host hears of.
    float mustard = 0, severed = 0;
    int marks = 0;

    void frame(double seconds = kStep, bool tick = true) {
        d.frame(seconds, tick);
        for (const Sent& sent : d.port.take(schema::kEnemyHit)) {
            const EnemyHit hit = sent.as<EnemyHit>();
            marks += int(hit.marks.size());
            for (const puppet::Hit& h : hit.calls) (h.leaf == puppet::Leaf::PartiallySever ? severed : mustard) += h.amount;
        }
    }
    void pause(double seconds) {
        for (; seconds > 0; seconds -= kStep) frame();
    }
    void strike(puppet::Blow blow, int blade = 0, int link = 2) {
        std::vector<puppet::Hit> calls;
        for (puppet::Leaf leaf : {puppet::Leaf::DepleteMustard, puppet::Leaf::Paint, puppet::Leaf::PartiallySever}) {
            // As long as it cuts it severs the joint of the next link: a stroke of its own.
            const bool next = leaf == puppet::Leaf::PartiallySever;
            if (next && blow != puppet::Blow::BladeCuts) continue;
            stroke += leaf != puppet::Leaf::Paint;
            puppet::Hit h = call_of(leaf, stroke, 1, blow, next ? link + 1 : link);
            h.weapon = reinterpret_cast<::game::Component*>(&weapon);
            h.blade = reinterpret_cast<::game::Component*>(&blades[blade]);
            h.into = link;
            if (leaf == puppet::Leaf::Paint) h.mark = mark_at({0.02f * float(stroke % 7) - 0.06f, 0.03f * float(stroke % 5), 0.1f});
            calls.push_back(h);
        }
        d.core.enemy_struck(9, calls);
    }
    void step(puppet::Blow blow, int blade = 0, int link = 2) { strike(blow, blade, link), frame(); }
    /// It goes in, and so many steps later it comes out: that takes one point more than there are steps.
    void stab(int steps, int blade = 0, int link = 2) {
        step(puppet::Blow::BladeIn, blade, link);
        for (int i = 1; i < steps; i++) step(puppet::Blow::BladeCuts, blade, link);
        step(puppet::Blow::BladeOut, blade, link);
    }
    /// Since the last call.
    float heard() { return std::exchange(mustard, 0.0f); }
};

}  // namespace

/// The claw of a crowbar, by the times of a swing that was played: the picture pushes it out, and it is in again a step later, for two steps each time.
TEST(Core_APointThatIsPushedOutHasGoneInOnce) {
    Blades b;
    b.stab(3);
    CHECK_EQ(b.heard(), 4.0f);
    b.severed = 0, b.marks = 0;
    for (int i = 0; i < 11; i++) b.stab(1 + i % 3);
    b.pause(0.2);
    CHECK_EQ(b.heard(), 0.0f);
    CHECK_EQ(b.severed, 0.0f);
    CHECK_EQ(b.marks, 32);  // what every stroke has painted is seen all the same
    // In the same moment, another point of the same weapon, and another part of him.
    b.stab(2), b.stab(2, 1), b.stab(2, 0, 1);
    CHECK_EQ(b.heard(), 9.0f);
    // Whoever stabs as fast as he can is slower than that.
    for (int i = 0; i < 5; i++) b.pause(0.08), b.stab(2);
    CHECK_EQ(b.heard(), 15.0f);
    // It is a matter of 50 ms: three steps are less and four are more, in him and between two of them.
    b.pause(1), b.stab(1), b.stab(3);
    CHECK_EQ(b.heard(), 2.0f);
    b.stab(4);
    CHECK_EQ(b.heard(), 5.0f);
    for (int i = 0; i < 2; i++) b.frame();
    b.stab(1);
    CHECK_EQ(b.heard(), 0.0f);
    for (int i = 0; i < 3; i++) b.frame();
    b.stab(1);
    CHECK_EQ(b.heard(), 2.0f);
}

/// A kitchen knife that was played: it is in him for two steps, out for one, and then in for seven tenths of a second. On the host's real guard that happens as
/// often, and there all of it counts.
TEST(Core_AStabThatBouncesAtFirstIsAStab) {
    Blades b;
    b.stab(2), b.stab(50);
    CHECK_EQ(b.heard(), 54.0f);
    CHECK_EQ(b.severed, 50.0f);
    // He leaves it in there. When it does not move it says nothing more, and the host hears of it all the same, not only when somebody pulls it out.
    b.pause(1);
    b.stab(1);
    b.step(puppet::Blow::BladeIn), b.step(puppet::Blow::BladeCuts);
    CHECK_EQ(b.heard(), 2.0f);
    b.pause(0.06);
    CHECK_EQ(b.heard(), 2.0f);
    b.pause(20);
    b.step(puppet::Blow::BladeOut);
    CHECK_EQ(b.heard(), 1.0f);
    // And he turns it about in him for three seconds.
    b.stab(1), b.heard();
    b.step(puppet::Blow::BladeIn);
    for (int i = 0; i < 216; i++) b.step(puppet::Blow::BladeCuts);
    CHECK_EQ(b.heard(), 217.0f);
    b.step(puppet::Blow::BladeOut);
    // The machine stands still for a moment: it was in him for that long. And not every frame says something to the network.
    b.pause(1), b.heard();
    b.stab(1), b.strike(puppet::Blow::BladeIn), b.frame(0.06), b.step(puppet::Blow::BladeOut);
    CHECK_EQ(b.heard(), 4.0f);
    b.stab(1);
    for (int i = 0; i < 6; i++) b.strike(i ? puppet::Blow::BladeCuts : puppet::Blow::BladeIn), b.frame(Blades::kStep, false);
    b.strike(puppet::Blow::BladeOut), b.frame(Blades::kStep, false);
    CHECK_EQ(b.heard(), 0.0f);
    b.frame();
    CHECK_EQ(b.heard(), 7.0f);
    // The session ends while it waits.
    b.pause(1), b.stab(1), b.step(puppet::Blow::BladeIn), b.heard();
    b.d.core.session_ended(), b.d.core.session_started();
    b.pause(0.2);
    CHECK_EQ(b.heard(), 0.0f);
}

// A sosig that is struck gives way. His picture stands like a wall, and one swing meets it again and again.
TEST(Core_OneSwingHitsAnEnemyOnce) {
    Desk d;
    d.port.in_use = {30, 0};
    int hammer = 0, crowbar = 0;
    u32 stroke = 0;
    const auto strike = [&](void* weapon, float strength, int link) {
        std::vector<puppet::Hit> calls;
        stroke++;
        for (puppet::Leaf leaf : {puppet::Leaf::TookDamage, puppet::Leaf::Paint, puppet::Leaf::DamageIntegrity, puppet::Leaf::DepleteMustard}) {
            puppet::Hit h = call_of(leaf, stroke, strength, puppet::Blow::Blunt, link);
            h.strength = strength;
            h.weapon = reinterpret_cast<::game::Component*>(weapon);
            if (leaf == puppet::Leaf::Paint) h.mark = mark_at({0.01f * float(stroke), 0, 0.1f});
            calls.push_back(h);
        }
        d.core.enemy_struck(9, calls);
        d.frame(0.03);
        const auto sent = d.port.take(schema::kEnemyHit);
        if (sent.empty()) return std::pair{0, 0};
        const EnemyHit h = sent[0].as<EnemyHit>();
        return std::pair{int(h.calls.size()), int(h.marks.size())};
    };
    CHECK(strike(&hammer, 2, 3) == std::pair(3, 1));   // a touch is no swing
    CHECK(strike(&hammer, 12, 3) == std::pair(3, 1));
    // What it has painted on the picture is his wound all the same.
    CHECK(strike(&hammer, 60, 3) == std::pair(0, 1));
    CHECK(strike(&hammer, 25, 3) == std::pair(0, 1));
    CHECK_MSG(strike(&hammer, 25, 2) == std::pair(0, 1), "it slips off to his chest");
    CHECK(strike(&crowbar, 25, 3) == std::pair(3, 1));
    // The hand goes on pushing it against him: that can last half a second, and it is still the same swing.
    for (int i = 0; i < 6; i++) {
        d.frame(0.07);
        CHECK_MSG(strike(&hammer, 40, 3) == std::pair(0, 1), "%d tenths of a second later", i + 1);
    }
    d.frame(0.25);
    CHECK(strike(&hammer, 12, 3) == std::pair(3, 1));
    d.frame(0.3);
    // One club can meet two parts of him at once, and does it on a real one as well.
    const auto at_once = [&](int link) {
        puppet::Hit h = call_of(puppet::Leaf::DepleteMustard, ++stroke, 1, puppet::Blow::Blunt, link);
        h.strength = 20, h.weapon = reinterpret_cast<::game::Component*>(&hammer);
        d.core.enemy_struck(9, {&h, 1});
    };
    at_once(3), at_once(2);
    d.frame(0.03);
    CHECK_EQ(d.port.take(schema::kEnemyHit)[0].as<EnemyHit>().calls.size(), size_t(2));
    // A fist is quicker than that, and the game counts each of its blows.
    d.port.in_use = {};
    int fist = 0;
    for (int i = 0; i < 3; i++) CHECK(strike(&fist, 12, 3) == std::pair(3, 1));
    // The picture of a drone does not give way either.
    int blows = 0;
    for (int i = 0; i < 3; i++) {
        d.core.drone_struck(8, {}, 30, 14, 2, {}, {0, 1, 0});
        d.frame(0.03);
        blows += int(d.port.take(schema::kObjectHit).size());
    }
    CHECK_EQ(blows, 1);
    // A blade that is inside works in every step.
    puppet::Hit cut = call_of(puppet::Leaf::DepleteMustard, ++stroke, 1, puppet::Blow::BladeCuts, 3);
    d.port.in_use = {30, 0};
    for (int i = 0; i < 3; i++) {
        d.core.enemy_struck(9, {&cut, 1});
        d.frame(0.03);
        CHECK_EQ(d.port.take(schema::kEnemyHit).size(), size_t(1));
    }
}

// The host shoots a gun out of an enemy's hand with the game's own code. For a guest it is a picture.
TEST(Core_AWeaponIsShotOutOfAHand) {
    Desk d;
    set_the_table(d.port);
    const Contact c = contact_at({}, 700);
    auto v = d.core.judge(shoot(d), kHisGun, c);
    CHECK(v.keep && !v.show);  // the game shows the sparks
    d.core.judge(shoot(d), kHisGun, c);
    d.frame();
    auto sent = d.port.take(schema::kEnemyHit);
    CHECK_EQ(sent.size(), size_t(1));
    CHECK(sent[0].about == 9 && sent[0].to.peer == rep::kHost);
    const EnemyHit h = sent[0].as<EnemyHit>();
    CHECK(h.calls.empty() && h.on_weapon[0] == 0 && std::fabs(h.on_weapon[1] - 2 * energy(c)) < 0.1f);
    // Neither a friend's bullet nor that of an enemy: their machines have said it, or the host has seen it.
    for (Tag tag : {Tag::Ghost, Tag::Shared}) {
        d.core.enter(tag);
        d.core.projectile_made(900 + u64(tag), {0, 0, 700});
        d.core.leave();
        v = d.core.judge(900 + u64(tag), kHisGun, c);
        CHECK(!v.keep && v.show);
    }
    Contact leaves = c;
    leaves.type = Contact::Type::Exit;
    d.core.judge(shoot(d), kHisGun, leaves);
    d.frame();
    CHECK((d.port.take(schema::kEnemyHit)[0].as<EnemyHit>().on_weapon == std::array<float, 2>{}));  // it only pushes

    Desk host(0);
    host.receive(1, schema::kEnemyHit, h, 9);
    host.receive(1, schema::kEnemyHit, h, 9);
    host.frame();
    CHECK_EQ(host.port.count("weapon of 9 in 1 " + std::to_string(int(2 * energy(c)))), 1);
    CHECK_EQ(host.port.count("weapon of"), 1);
    CHECK_EQ(host.port.take(schema::kHitResult).size(), size_t(1));
}

// A picture does not give way. With what the game would have pushed him goes to the host, for each link by itself.
TEST(Core_MyBulletsPushWhomTheyMeet) {
    Desk d;
    set_the_table(d.port);
    constexpr i32 kHisChest = 30, kHisHelmet = 31;
    const Pose chest{{4, 1.1f, 2}, axis_angle({0, 1, 0}, 1)}, head{{4, 1.5f, 2}, {}}, gun{{4.3f, 1, 1.7f}, axis_angle({1, 0, 0}, 1)};
    d.port.colliders[kHisChest] = {.thing = Thing::Enemy, .here = false, .frame = chest, .enemy = 9, .link = puppet::kTorso};
    d.port.colliders[kHisHelmet] = {.thing = Thing::Enemy, .here = false, .frame = head, .enemy = 9, .link = puppet::kHead};
    d.port.colliders[kHisGun].frame = gun;
    // One that stays in him, 0.1 m beside the middle: all of its momentum, and he turns.
    Contact stays = contact_at(chest.p + Vec3{0.1f, 0, -0.15f});
    stays.after = {}, stays.mass_after = 0;
    d.core.judge(shoot(d), kHisChest, stays);
    // One that goes through: a quarter of what it leaves there, as it goes in and as it comes out; the game counts it so.
    Contact goes_in = contact_at(chest.p + Vec3{0, 0.2f, -0.15f}), goes_on = goes_in, comes_out = goes_in;
    goes_in.after = {0, 0, 500};
    goes_on.type = Contact::Type::Move, goes_on.velocity = {0, 0, 500}, goes_on.after = {0, 0, 400};
    comes_out.type = Contact::Type::Exit, comes_out.velocity = {0, 0, 400}, comes_out.after = {0, 0, 380};
    const u64 through = shoot(d);
    for (const Contact& c : {goes_in, goes_on, comes_out}) d.core.judge(through, kHisChest, c);
    // On his helmet, and on what he has in his hand.
    Contact glances = contact_at(head.p + Vec3{0, 0.15f, -0.1f});
    glances.type = Contact::Type::Ricochet, glances.after = {0, 300, 400};
    d.core.judge(shoot(d), kHisHelmet, glances);
    Contact on_gun = contact_at(gun.p);
    on_gun.after = {}, on_gun.mass_after = 0;
    d.core.judge(shoot(d), kHisGun, on_gun);
    // Nobody else's bullet, and nothing that flies by.
    for (Tag tag : {Tag::Ghost, Tag::Shared}) {
        d.core.enter(tag);
        d.core.projectile_made(900 + u64(tag), {0, 0, 700});
        d.core.leave();
        d.core.judge(900 + u64(tag), kHisChest, stays);
    }
    Contact starts = stays;
    starts.type = Contact::Type::Start;
    d.core.judge(shoot(d), kHisChest, starts);
    d.frame();
    const auto sent = d.port.take(schema::kEnemyHit);
    REQUIRE(sent.size() == 1);
    const EnemyHit h = sent[0].as<EnemyHit>();
    const auto about = [](Vec3 a, Vec3 b) { return distance(a, b) < 0.003f; };
    constexpr float kKg = 0.004f;
    const EnemyHit::Push& c = h.pushes[puppet::kTorso];
    CHECK_MSG(about(c.push, {0, 0, kKg * (700 + (200 + 100 + 20) * 0.25f)}), "%g", double(c.push.z));
    CHECK_MSG(about(c.turn, Vec3{0, -0.1f, 0} * (700 * kKg) + Vec3{0.2f, 0, 0} * (320 * 0.25f * kKg)), "%g %g %g", double(c.turn.x), double(c.turn.y), double(c.turn.z));
    CHECK(about(h.pushes[puppet::kHead].push, Vec3{0, -300, 300} * (0.25f * kKg)));
    CHECK(about(h.pushes[puppet::kLinks + 1].push, {0, 0, 700 * kKg}) && about(h.pushes[puppet::kLinks + 1].turn, {}));
    CHECK(h.pushes[puppet::kLowerLegs] == EnemyHit::Push{} && h.pushes[puppet::kLinks] == EnemyHit::Push{});
    std::printf("    %zu bytes\n", sent[0].bytes.size());

    // The host's game gets it after the damage, as from a bullet of its own. A link that is gone is not pushed, somebody dead is.
    Desk host(0);
    EnemyHit all = h;
    all.number = 77, all.calls = bullet_stroke(0, 40);
    host.port.links[puppet::kHead] = false;
    host.port.enemy_alive = false;
    host.receive(1, schema::kEnemyHit, all, 9);
    host.receive(1, schema::kEnemyHit, all, 9);
    host.frame();
    REQUIRE(host.port.pushes.size() == 2);
    CHECK(host.port.pushes[0] == all.pushes[puppet::kTorso] && host.port.pushes[1] == all.pushes[puppet::kLinks + 1]);
    const auto place = [&](const char* what) { return std::find_if(host.port.log.begin(), host.port.log.end(), [&](const std::string& l) { return l.starts_with(what); }) - host.port.log.begin(); };
    CHECK(place("push 9 at 2") > place("call 0") && place("push 9 at 5") > place("weapon of 9 in 1"));
}

// Who stands beside somebody whom a guest has hit ducks as he would from the host's own bullet: it is the game that hears of it, once.
TEST(Core_EnemiesHearWhatAFriendsBulletStrikes) {
    constexpr i32 kDoor = 30, kWall = 31;
    const auto put = [&](Desk& d) {
        set_the_table(d.port);
        d.port.colliders[kDoor] = {Thing::Level, d.port.me == 0};
        d.port.colliders[kWall] = {};
    };
    const auto shot_by = [](Desk& d, Tag tag) {
        static u64 id = 5000;
        d.core.enter(tag, tag == Tag::Ghost ? rep::PeerId(2) : rep::kNoPeer);
        d.core.projectile_made(++id, {0, 0, 700});
        d.core.leave();
        return id;
    };
    Desk host(0), guest(1);
    put(host), put(guest);
    Contact deep = contact_at({}), leaves = deep, glances = deep;
    deep.depth = 3, leaves.type = Contact::Type::Exit, glances.type = Contact::Type::Ricochet;
    for (const i32 thing : {kEnemy, kDoor, kItem}) {
        const u64 id = shot_by(host, Tag::Ghost);
        const auto v = host.core.judge(id, thing, contact_at({}));
        CHECK(v.cows && !v.keep);
        CHECK(host.core.judge(id, thing, glances).cows);
        CHECK(!host.core.judge(id, thing, deep).cows && !host.core.judge(id, thing, leaves).cows);  // nor does the game's own
        CHECK(!guest.core.judge(shot_by(guest, Tag::Ghost), thing, contact_at({})).cows);            // nobody stands there who thinks
        // What the game gets it tells by itself.
        const auto mine = host.core.judge(shoot(host), thing, contact_at({}));
        CHECK(mine.keep && !mine.cows);
    }
    // A wall, a drone and a player are not among them: the first the game has heard, the second it hears of with the claim, and nobody ducks for the third.
    for (const i32 thing : {kWall, kWing, kMyTorso, kHeadOf2}) CHECK(!host.core.judge(shot_by(host, Tag::Ghost), thing, contact_at({})).cows);
    host.core.session_ended();
    CHECK(!host.core.judge(shot_by(host, Tag::Ghost), kEnemy, contact_at({})).cows);
}

TEST(Core_TheHostRepeatsWhatTheGameWantedToDo) {
    Desk d(0);
    EnemyHit h;
    h.number = 1;
    h.calls = bullet_stroke(0, 40);
    for (const puppet::Hit& c : bullet_stroke(1, 80, 1)) h.calls.push_back(c);
    h.marks = {mark_at({0, 0.1f, 0.1f})};
    d.receive(1, schema::kEnemyHit, h, 9);
    d.receive(1, schema::kEnemyHit, h, 9);
    d.frame();
    CHECK_EQ(d.port.calls.size(), size_t(8));
    CHECK_EQ(d.port.log[0], std::string("paint"));  // before a link can burst
    for (size_t i = 0; i < 8; i++) {
        CHECK(d.port.calls[i].leaf == h.calls[i].leaf);
        CHECK_EQ(d.port.calls[i].amount, h.calls[i].amount);
        CHECK_EQ(d.port.calls[i].link, h.calls[i].link);
    }
    // What the statistics of the game counted goes back to him who did it.
    const auto sent = d.port.take(schema::kHitResult);
    CHECK_EQ(sent.size(), size_t(1));
    CHECK(sent[0].about == 9 && sent[0].to.peer == 1);
    const HitResult r = sent[0].as<HitResult>();
    CHECK(r.claim == 1 && r.damage == std::vector<float>({40, 80}));
}

// A weapon in the hand of a guest can stand at the host itself, and then the game has done there what the picture has only felt (game/led).
TEST(Core_AStrokeNamesWhatHasStruck) {
    Desk d;
    int sword = 0, other = 0;
    const auto strikes = [&](const void* with, rep::EntityId thing, puppet::Blow blow, u32 stroke) {
        puppet::Hit h = call_of(puppet::Leaf::DepleteMustard, stroke, 5, blow);
        h.strength = 20, h.weapon = reinterpret_cast<::game::Component*>(const_cast<void*>(with)), h.blade = h.weapon, h.into = 2;
        d.port.in_his_hand = thing;
        d.core.enemy_struck(9, {&h, 1});
    };
    strikes(&sword, 70, puppet::Blow::BladeIn, 1);
    strikes(&other, 71, puppet::Blow::Blunt, 2);
    d.core.enemy_struck(9, bullet_stroke(3, 40));
    d.frame(0.03);
    std::map<rep::EntityId, size_t> calls;
    for (const Sent& s : d.port.take(schema::kEnemyHit)) calls[s.as<EnemyHit>().thing] += s.as<EnemyHit>().calls.size();
    CHECK((calls == std::map<rep::EntityId, size_t>{{70, 1}, {71, 1}, {0, 4}}));
    // One that waits, because the point has come out only just now, says it too.
    strikes(&sword, 70, puppet::Blow::BladeOut, 4);
    strikes(&sword, 70, puppet::Blow::BladeIn, 5);
    d.frame(0.03);
    d.port.take(schema::kEnemyHit);
    d.port.in_his_hand = rep::kNoEntity;
    d.frame(0.06);
    const auto late = d.port.take(schema::kEnemyHit);
    REQUIRE(late.size() == 1);
    CHECK_EQ(late[0].as<EnemyHit>().thing, rep::EntityId(70));
    // Somebody else has got it in this moment: whatever its blade does now is not my deed.
    strikes(&sword, 70, puppet::Blow::BladeOut, 6);
    d.port.lost = true;
    d.frame(0.03);
    CHECK(d.port.take(schema::kEnemyHit).empty());
}

TEST(Core_AFistIsNamedToo) {
    // Of either hand there can be a copy at the host, so each says which one it was.
    Desk guest(1);
    int left = 0, right = 0;
    const auto punches = [&](const void* with, u8 which, u32 stroke) {
        puppet::Hit h = call_of(puppet::Leaf::DepleteMustard, stroke, 5, puppet::Blow::Blunt);
        h.strength = 12, h.weapon = reinterpret_cast<::game::Component*>(const_cast<void*>(with));
        guest.port.with_his_fist = which;
        guest.core.enemy_struck(9, {&h, 1});
    };
    punches(&left, 1, 1), punches(&right, 2, 2);
    guest.core.enemy_struck(9, bullet_stroke(3, 40));
    guest.frame(0.03);
    std::map<int, size_t> calls;
    Desk host(0);
    host.port.of_his_fist = [](u8 fist) { return fist == 1 ? led::Stroke::Nothing : led::Stroke::Counts; };
    for (const Sent& s : guest.port.take(schema::kEnemyHit)) {
        const EnemyHit h = s.as<EnemyHit>();
        CHECK_EQ(h.thing, rep::kNoEntity);
        calls[h.fist] += h.calls.size();
        if (h.fist != 0) host.receive(1, schema::kEnemyHit, h, 9);
    }
    CHECK((calls == std::map<int, size_t>{{1, 1}, {2, 1}, {0, 4}}));
    // What the left one has done the copy has done, and the right one counts. For the game nobody is behind it.
    host.frame();
    REQUIRE(host.port.calls.size() == 1);
    CHECK(host.port.bare);
}

TEST(Core_WhatABareHandDoesNoScoreCounts) {
    // The game names nobody for a fist: its score and its statistics count what my player is named for, its work orders count everything.
    Desk host(0), guest(1);
    host.core.damage_by(1, 9, 7, true);
    host.core.damage_by(1, 9, 30);
    host.core.damage_by(1, 10, 8);
    host.core.damage_by(1, 10, 6, true);
    host.frame();
    const auto told = host.port.take(schema::kHitResult);
    REQUIRE(told.size() == 4);  // of each of them with and without
    CHECK(told[0].as<HitResult>().bare && !told[1].as<HitResult>().bare);
    std::vector<bool> named;
    for (const Sent& s : told) {
        guest.receive(0, schema::kHitResult, s.as<HitResult>(), s.about);
        guest.frame();
        named.push_back(!guest.port.bare);
    }
    CHECK((named == std::vector<bool>{false, true, true, false}));
    CHECK(guest.port.credited == std::vector<float>({7, 30, 8, 6}));
    // Whom he has killed with it: that is what has hurt him last.
    CHECK(guest.core.credits_kill(9, 1) && !guest.core.with_bare_hand(9));
    CHECK(guest.core.credits_kill(10, 1) && guest.core.with_bare_hand(10));
}

TEST(Core_WhatTheCopyDoesTheStrokeDoesNot) {
    Desk d(0);
    EnemyHit h;
    u32 number = 0;
    double age = 0.05;
    const auto told = [&](rep::EntityId thing, float amount) {
        h.number = ++number, h.thing = thing;
        h.calls = {call_of(puppet::Leaf::DepleteMustard, 0, amount, puppet::Blow::Blunt)};
        d.receive(1, schema::kEnemyHit, h, 9, age);
    };
    std::vector<double> waited;
    led::Stroke answer = led::Stroke::Nothing;
    d.port.of_the_copy = [&](rep::EntityId thing, double said, double w) {
        CHECK_EQ(thing, rep::EntityId(70));
        CHECK(said <= d.port.time);
        waited.push_back(w);
        return answer;
    };
    told(70, 5);
    told(rep::kNoEntity, 6);  // his fist
    d.frame();
    REQUIRE(d.port.calls.size() == 1);
    CHECK_EQ(d.port.calls[0].amount, 6.0f);
    // He is told all the same that it is done with.
    auto results = d.port.take(schema::kHitResult);
    REQUIRE(results.size() == 2);
    CHECK(results[0].as<HitResult>().claim == 1 && results[0].as<HitResult>().damage.empty() && results[0].as<HitResult>().refusal == 0);
    // What nobody can say yet waits, and what comes after it keeps its place behind it.
    answer = led::Stroke::Later;
    d.port.calls.clear(), waited.clear();
    told(70, 7), told(70, 8);
    for (int i = 0; i < 4; i++) d.frame(0.03);
    CHECK(d.port.calls.empty());
    CHECK(waited.size() == 8 && waited[0] < 0.031 && std::fabs(waited.back() - waited[0] - 0.09) < 0.001);
    answer = led::Stroke::Counts;
    d.frame(0.03);
    REQUIRE(d.port.calls.size() == 2);
    CHECK(d.port.calls[0].amount == 7 && d.port.calls[1].amount == 8);
    CHECK_EQ(d.port.take(schema::kHitResult).size(), size_t(2));
    // Said while the host's machine stood still together with its clock: it comes with exactly the present as its time, and nothing here has done it.
    answer = led::Stroke::Nothing, age = 0;
    d.port.calls.clear();
    told(70, 9);
    d.frame();
    REQUIRE(d.port.calls.size() == 1);
    CHECK_EQ(d.port.calls[0].amount, 9.0f);
}

TEST(Core_AProtectedEnemyTakesLess) {
    Desk d(0);
    EnemyHit h;
    h.calls = bullet_stroke(0, 40);
    h.number = 1;
    d.port.weakens_to = 0.5f;
    d.receive(1, schema::kEnemyHit, h, 9);
    d.frame();
    CHECK_EQ(d.port.calls.size(), size_t(4));
    CHECK_EQ(d.port.calls[0].amount, 5.0f);    // integrity: half of 10
    CHECK_EQ(d.port.calls[1].amount, 10.0f);   // mustard: half of 20
    CHECK_EQ(d.port.calls[2].amount, 2.5f);
    CHECK_EQ(d.port.calls[3].amount, 20.0f);
    d.port.weakens_to = 0;
    d.port.calls.clear();
    h.number = 2;
    d.receive(1, schema::kEnemyHit, h, 9);
    d.frame();
    CHECK(d.port.calls.empty());
    // A cut is not weakened: the game does not ask there.
    h.number = 3;
    h.calls = {call_of(puppet::Leaf::DepleteMustard, 0, 8, puppet::Blow::BladeCuts), call_of(puppet::Leaf::TookDamage, 0, 8, puppet::Blow::BladeCuts)};
    d.receive(1, schema::kEnemyHit, h, 9);
    d.frame();
    CHECK_EQ(d.port.calls.size(), size_t(2));
    CHECK_EQ(d.port.calls[0].amount, 8.0f);
}

TEST(Core_AMissingLinkStillCostsMustard) {
    Desk d(0);
    d.port.links[2] = false;
    EnemyHit h;
    h.number = 1;
    h.calls = bullet_stroke(0, 40, 2);
    h.marks = {mark_at({})};
    d.receive(1, schema::kEnemyHit, h, 9);
    d.frame();
    CHECK_EQ(d.port.calls.size(), size_t(1));
    CHECK(d.port.calls[0].leaf == puppet::Leaf::DepleteMustard);
    CHECK_EQ(d.port.count("paint"), 0);
    d.port.enemy_exists = false;
    h.number = 2;
    d.receive(1, schema::kEnemyHit, h, 9);
    d.frame();
    CHECK_EQ(d.port.calls.size(), size_t(1));
    CHECK(Refusal(d.port.take(schema::kHitResult).back().as<HitResult>().refusal) == Refusal::Gone);
}

TEST(Core_DamageIsCreditedToWhoeverDidIt) {
    Desk d(1);
    HitResult r;
    r.number = 5;
    r.claim = 1;
    r.damage = {40, 80};
    d.receive(0, schema::kHitResult, r, 9);
    d.receive(0, schema::kHitResult, r, 9);
    d.frame();
    CHECK(d.port.credited == std::vector<float>({40, 80}));
    CHECK_EQ(d.core.counts().answered, 1u);
    // For another player the game has no account.
    r.number = 6;
    d.receive(2, schema::kHitResult, r);
    d.frame();
    CHECK_EQ(d.port.credited.size(), size_t(2));
}

TEST(Core_FragmentsOfAGuestsGrenadeCountForHim) {
    Desk d(0);
    d.core.damage_by(2, 9, 15);
    d.core.damage_by(2, 9, 16);
    d.core.damage_by(2, 10, 17);
    d.core.damage_by(0, 9, 18);              // my own: the game has counted it
    d.core.damage_by(rep::kNoPeer, 9, 19);   // nobody's
    d.frame(1.0 / 72, false);
    CHECK(d.port.sent.empty());
    d.frame();
    const auto sent = d.port.take(schema::kHitResult);
    CHECK_EQ(sent.size(), size_t(2));
    CHECK(sent[0].about == 9 && sent[0].to.peer == 2 && sent[0].as<HitResult>().damage == std::vector<float>({15, 16}));
    CHECK(sent[1].about == 10 && sent[1].as<HitResult>().claim == 0);
}

TEST(Core_WhatHasKilledHimIsToldBeforeHisDeath) {
    // Between two network ticks: the state of an enemy goes out at once, and what a guest hears after it does not count for him any more.
    Desk d(0);
    d.core.damage_by(2, 9, 15);
    d.core.damage_by(1, 9, 3);
    d.core.damage_by(2, 10, 17);
    d.core.dies(9);
    const auto sent = d.port.take(schema::kHitResult);
    CHECK_EQ(sent.size(), size_t(2));
    CHECK(sent[0].about == 9 && sent[0].to.peer == 2 && sent[0].as<HitResult>().damage == std::vector<float>({15}));
    CHECK(sent[1].about == 9 && sent[1].to.peer == 1);
    d.frame();
    const auto later = d.port.take(schema::kHitResult);
    CHECK_EQ(later.size(), size_t(1));  // the other one, and nothing twice
    CHECK(later[0].about == 10);
}

TEST(Core_AKillCountsOnceOnOneMachine) {
    Desk killer(1), other(2), host(0);
    CHECK(killer.core.credits_kill(9, 1));
    CHECK(!killer.core.credits_kill(9, 1));  // the state is looked at again and again
    CHECK(killer.core.credits_kill(10, 1));
    CHECK(!killer.core.credits_kill(11, 2));
    CHECK(!killer.core.credits_kill(12, rep::kNoPeer));
    CHECK(!other.core.credits_kill(9, 1));
    CHECK(!host.core.credits_kill(9, 0));    // the game does it there
    killer.core.world_opened();
    CHECK(killer.core.credits_kill(9, 1));   // another world, another enemy
}

TEST(Core_WhatCountsForMe) {
    using What = Deed::What;
    CHECK(counts_for_me({What::Harm, false, 1}, 1));
    CHECK(!counts_for_me({What::Harm, false, 2}, 1));               // a friend's kill on my machine
    CHECK(counts_for_me({What::Harm, true, 2}, 1));                 // but what he does to me I have suffered
    CHECK(counts_for_me({What::Harm, false, rep::kNoPeer}, 1));     // a trap: as in the stock game
    {
        const schema::Applying others;
        CHECK(!counts_for_me({What::Other}, 1));
        CHECK(!counts_for_me({What::Harm, false, 1}, 1));
        CHECK(counts_for_me({What::Shot}, 1));
    }
    const schema::Applying mine(schema::Applying::Credit::LocalPlayer);
    CHECK(counts_for_me({What::Harm, false, 1}, 1));
}

// ---- people

TEST(Core_MyPeopleAreSafeFromTheOthers) {
    constexpr rep::PeerId kFriend = 2;
    for (const int me : {0, 1}) {
        Desk d(me);
        set_the_table(d.port);
        u64 id = 700;
        const auto meets = [&](i32 collider, Tag tag, rep::PeerId by) {
            d.core.enter(tag, by);
            CHECK_EQ(d.core.foreign(), by == kFriend);
            d.core.projectile_made(++id, {0, 0, 900});
            d.core.leave();
            CHECK(!d.core.foreign());
            return d.core.judge(id, collider, contact_at({}));
        };
        const auto untouched = [](const Core::Verdict& v) { return !v.keep && v.show; };
        // What I do to him he feels, and what an enemy does.
        CHECK(d.core.judge(shoot(d), kMerchant, contact_at({})).keep);
        CHECK(meets(kMerchant, Tag::Shared, rep::kNoPeer).keep);
        CHECK(meets(kMerchant, Tag::Shared, rep::PeerId(me)).keep);  // my own grenade
        // A friend's bullet and a fragment of a friend's grenade.
        CHECK(untouched(meets(kMerchant, Tag::Ghost, kFriend)));
        CHECK(untouched(meets(kMerchant, Tag::Shared, kFriend)));
        // The enemies of the host and my own player are no such people.
        CHECK_EQ(meets(kEnemy, Tag::Shared, kFriend).keep, me == 0);
        CHECK(meets(kMyTorso, Tag::Shared, kFriend).keep);
        // The game has thrown inside of an explosion: with the next frame it is over.
        d.core.enter(Tag::Shared, kFriend);
        d.frame();
        CHECK(!d.core.foreign() && Scope::current() == Tag::Own);
    }
}

/// What a guest does to a merchant costs him nothing (game/enemies), and for that this has to say whose deed it is: of an explosion, of its fragments when it is over, of what a guest has told.
/// Who has had it in his hand last goes before who has thrown it first.
TEST(Core_KnowsWhoseDeedItIs) {
    Desk d(0);
    set_the_table(d.port);
    CHECK_EQ(int(d.core.deed()), int(rep::kNoPeer));
    u64 id = 900;
    for (const auto& [by, doer, whose] : {std::tuple{rep::PeerId(2), rep::kNoPeer, rep::PeerId(2)}, {rep::PeerId(0), rep::PeerId(2), rep::PeerId(2)}, {rep::PeerId(2), rep::PeerId(0), rep::PeerId(0)}, {rep::kNoPeer, rep::PeerId(2), rep::PeerId(2)}, {rep::kNoPeer, rep::kNoPeer, rep::kNoPeer}}) {
        d.core.enter(Tag::Shared, by, doer);
        CHECK_EQ(int(d.core.deed()), int(whose));
        d.core.projectile_made(++id, {0, 0, 900});
        d.core.leave();
        CHECK_EQ(int(d.core.deed()), int(rep::kNoPeer));
        d.core.strikes(id);
        CHECK_EQ(int(d.core.deed()), int(whose));
        d.core.acts(rep::kNoPeer);
    }
    // My own bullet has a source of its own.
    d.core.strikes(shoot(d));
    CHECK_EQ(int(d.core.deed()), int(rep::kNoPeer));
    // The game has thrown inside of it: with the next frame it is over.
    d.core.acts(2);
    d.frame();
    CHECK_EQ(int(d.core.deed()), int(rep::kNoPeer));
}

// ---- friendly fire is off

namespace {

/// Everything that a player can do to another one.
PlayerHit everything_from(int attacker, int victim, u32 number) {
    PlayerHit h = hit_from(attacker, victim, Part::Torso, number);
    h.blows.push_back({Part::Head, 30, 40, {0, 0, 0.1f}, {1, 0, 0}});
    h.marks = {mark_at({0, 0, 0.1f})};
    h.strain[3] = {5, 0.5f};
    return h;
}
/// Nothing at all has reached my player.
bool unhurt(const ScriptPort& p) { return p.hits.empty() && p.blows.empty() && p.really.empty() && p.my_marks.empty() && p.count("str") == 0; }

/// Blows of my club and my fist, a blade that goes in, cuts and comes out again, each with what it has painted on him.
std::vector<puppet::Hit> all_blows() {
    std::vector<puppet::Hit> all;
    for (puppet::Blow blow : {puppet::Blow::Blunt, puppet::Blow::BladeIn, puppet::Blow::BladeCuts, puppet::Blow::BladeOut})
        for (puppet::Leaf leaf : {puppet::Leaf::TookDamage, puppet::Leaf::Paint, puppet::Leaf::DamageIntegrity, puppet::Leaf::PartiallySever, puppet::Leaf::AddBleeding}) {
            puppet::Hit h = blow_on(blow, 20);
            h.leaf = leaf;
            h.amount = 0.2f;
            h.mark = mark_at({0, 0.05f, 0.1f});
            all.push_back(h);
        }
    return all;
}

}  // namespace

TEST(Core_WithFriendlyFireOffIMakeNoClaim) {
    for (const int me : {0, 1}) {
        Desk d(me);
        set_the_table(d.port);
        const auto struck = [&] {
            for (const i32 part : {kHeadOf2, kTorsoOf2, kLegsOf2, kHandOf2}) {
                const auto v = d.core.judge(shoot(d), part, contact_at(d.port.colliders[part].frame.p));
                CHECK(!v.keep && v.show && !v.told && v.harmless == !d.port.friendly);  // one sees that it has met him, and that it was for nothing
            }
            d.core.player_struck(2, all_blows());
            d.frame();
            return d.port.take(schema::kPlayerHit);
        };
        d.port.friendly = false;
        for (int i = 0; i < 40; i++) CHECK(struck().empty());
        CHECK_EQ(d.port.count("painted player"), 0);
        CHECK_EQ(d.core.counts().claims_sent, 0u);
        // Nothing has changed for everything else, whose turn it always was.
        const auto enemy = d.core.judge(shoot(d), kEnemy, contact_at({})), item = d.core.judge(shoot(d), kItem, contact_at({})), wing = d.core.judge(shoot(d), kWing, contact_at({5, 1, 0}));
        CHECK(enemy.keep && !enemy.harmless && item.keep && !item.harmless);
        CHECK(wing.keep == (me == 0) && wing.show == (me == 1) && !wing.harmless);
        d.core.enemy_struck(9, bullet_stroke(1, 40));
        d.frame();
        CHECK_EQ(d.port.take(schema::kEnemyHit).size() + d.port.take(schema::kObjectHit).size(), size_t(me == 0 ? 0 : 2));
        // Switched on it is all there again.
        d.port.friendly = true;
        const auto sent = struck();
        CHECK_EQ(sent.size(), size_t(1));
        const PlayerHit h = sent[0].as<PlayerHit>();
        CHECK(h.bullets.size() == 4 && h.blows.size() == 2 && h.strain[2].integrity > 0 && h.strain[2].severed > 0);
        CHECK_EQ(h.marks.size(), size_t(2));  // all of them in one place, and the hole that the blade has left
        CHECK_EQ(int(sent[0].to.peer), me == 0 ? 2 : 0);
    }
}

TEST(Core_WithFriendlyFireOffTheHostPassesNothingOn) {
    Desk d(0);
    d.port.friendly = false;
    d.receive(1, schema::kPlayerHit, everything_from(1, 2, 1));  // his machine has not heard of it yet
    d.receive(1, schema::kPlayerHit, everything_from(1, 0, 2));  // and this one is for the host
    d.frame();
    CHECK(d.port.take(schema::kPlayerHit).empty() && unhurt(d.port));
    const auto sent = d.port.take(schema::kHitResult);
    CHECK_EQ(sent.size(), size_t(2));
    for (size_t i = 0; i < 2; i++) CHECK(sent[i].to.peer == 1 && sent[i].as<HitResult>().claim == i + 1 && Refusal(sent[i].as<HitResult>().refusal) == Refusal::Friend);
    CHECK(d.core.counts().text().find("2 refused: friendly fire is off") != std::string::npos);
    d.port.friendly = true;
    d.receive(1, schema::kPlayerHit, everything_from(1, 2, 3));
    CHECK_EQ(d.port.take(schema::kPlayerHit).size(), size_t(1));
    d.frame();
    CHECK(unhurt(d.port));  // what was refused does not come back
}

TEST(Core_WhatIsOnItsWayWhenItIsSwitchedOffDoesNothing) {
    Desk d(2);
    d.receive(0, schema::kPlayerHit, everything_from(1, 2, 1));
    d.port.friendly = false;
    d.frame();
    d.receive(0, schema::kPlayerHit, everything_from(1, 2, 2), rep::kNoEntity, 3);
    d.frame();
    CHECK(unhurt(d.port));
    for (const auto& answer : d.port.take(schema::kHitResult)) CHECK(answer.to.peer == 1 && Refusal(answer.as<HitResult>().refusal) == Refusal::Friend);
    d.port.friendly = true;
    d.frame();
    CHECK(unhurt(d.port));
    d.receive(0, schema::kPlayerHit, everything_from(1, 2, 3));
    d.frame();
    CHECK(d.port.hits.size() == 1 && d.port.blows.size() == 1 && d.port.count("strain 3") == 1 && d.port.count("strike_me with 1 marks") == 1);
    CHECK_EQ(int(d.port.take(schema::kHitResult)[0].as<HitResult>().refusal), 0);
}

// Whose is it, and whom does it meet? A fragment flies on every machine, and each looks after its own player.
TEST(Core_WhatExplodesAsksWhoseItIs) {
    constexpr rep::PeerId kNobody = rep::kNoPeer;
    for (const int me : {0, 1})
        for (const bool on : {true, false}) {
            Desk d(me);
            set_the_table(d.port);
            d.port.friendly = on;
            CHECK(d.core.spares(3, rep::PeerId(me)) == !on && d.core.spares(rep::PeerId(me), 3) == !on && d.core.spares(3, 2) == !on);
            CHECK(!d.core.spares(3, 3) && !d.core.spares(kNobody, 3) && !d.core.spares(3, kNobody));
            u64 id = 700;
            const auto fragment = [&](rep::PeerId by) {
                d.core.enter(Tag::Shared, by);
                // The pressure asks for no shape: it is the game's function for all damage to its player that is stopped.
                CHECK_EQ(d.core.spares_me(), !on && by != kNobody && by != me);
                d.core.projectile_made(++id, {0, 0, 900});
                d.core.leave();
                CHECK(!d.core.spares_me());
                return id;
            };
            const Vec3 on_me = d.port.body[puppet::kTorso].point({0, 0, 0.15f});
            // An enemy's and nobody's hurt everybody, and my own grenade hurts me.
            for (const rep::PeerId by : {kNobody, rep::PeerId(me)}) {
                const auto v = d.core.judge(fragment(by), kMyTorso, contact_at(on_me));
                CHECK(v.keep && v.told && !v.harmless);
            }
            // A friend's: with friendly fire off my machine sees nothing of it, like a picture of his bullet.
            auto v = d.core.judge(fragment(3), kMyTorso, contact_at(on_me));
            CHECK(v.keep == on && v.told.has_value() == on && !v.show && v.harmless == !on);
            CHECK_EQ(d.port.really.size(), size_t(on ? 3 : 2));
            // Player 2 as he is seen here. His own machine hurts him, or does not; what is seen goes by the same question.
            for (const auto& [by, hurts] : {std::pair{kNobody, true}, {rep::PeerId(2), true}, {rep::PeerId(me), on}, {rep::PeerId(3), on}}) {
                v = d.core.judge(fragment(by), kTorsoOf2, contact_at({5, 1, 0}));
                CHECK_MSG(!v.keep && v.show && !v.told && v.harmless == !hurts, "thrown by %d", int(by));
            }
            // What it does to enemies and to my people does not depend on it.
            CHECK_EQ(d.core.judge(fragment(3), kEnemy, contact_at({})).keep, me == 0);
            CHECK(!d.core.judge(fragment(3), kMerchant, contact_at({})).keep && d.core.judge(fragment(rep::PeerId(me)), kMerchant, contact_at({})).keep);
            // In the air when the switch is turned.
            const u64 flies = fragment(3);
            d.port.friendly = !on;
            CHECK_EQ(d.core.judge(flies, kMyTorso, contact_at(on_me)).keep, !on);
        }
}

TEST(Core_APictureOfAFriendsShotShowsWhatItDoes) {
    for (const bool on : {true, false}) {
        Desk d;
        set_the_table(d.port);
        d.port.friendly = on;
        Shot s = my_gun();
        s.count = 1;
        s.velocity[0] = {0, 0, 800};
        d.receive(3, schema::kShot, s, 3, 0.2);
        d.frame();
        CHECK_EQ(d.port.fired.size(), size_t(1));
        auto v = d.core.judge(d.port.fired[0], kTorsoOf2, contact_at({5, 1, 0}));
        CHECK(!v.keep && v.show && v.harmless == !on);
        v = d.core.judge(d.port.fired[0], kMyTorso, contact_at({}));
        CHECK(!v.keep && !v.show);
    }
}

TEST(Core_EnemiesHurtEverybodyAllTheTime) {
    for (const bool on : {true, false}) {
        Desk d;
        set_the_table(d.port);
        d.port.friendly = on;
        Shot s = my_gun();
        s.enemy = 9;
        s.ammo = kNoItem;
        s.count = 1;
        s.velocity[0] = {0, 0, 800};
        d.receive(0, schema::kShot, s, 3, 0.2);
        // One of their grenades that a friend has thrown back stays theirs.
        Blast b;
        b.number = 5;
        b.item = 20;
        b.enemy = 9;
        b.launch = 4;
        d.receive(0, schema::kBlast, b, rep::kNoEntity, 0.2);
        d.frame();
        CHECK(d.port.fired.size() == 1 && d.port.culprits.back().player == rep::kNoPeer);
        auto v = d.core.judge(d.port.fired[0], kMyTorso, contact_at({}));
        CHECK(v.keep && v.told);
        v = d.core.judge(d.port.fired[0], kTorsoOf2, contact_at({5, 1, 0}));
        CHECK(!v.keep && v.show && !v.harmless);
        // A turret has no scope but its own, and a club none at all.
        d.core.enter(Tag::Shared);
        CHECK(!d.core.spares_me());
        d.core.leave();
        d.port.weapon_at = {{0, 1, 0}, {0, 1, 0}, 0.1f};
        d.receive(0, schema::kSwing, Swing{1, 4, 30, 0, 0.3f, 60}, 9);
        for (int i = 0; i < 40; i++) d.frame();
        CHECK_EQ(d.port.blows.size(), size_t(1));
    }
}

// ---- drones and loose things

TEST(Core_ADroneIsHitWhereItLives) {
    Desk d;
    set_the_table(d.port);
    const Pose frame = d.port.colliders[kWing].frame;
    // Its picture is a real drone of the game or a real mine: it must not see the bullet.
    const auto v = d.core.judge(shoot(d), kWing, contact_at(frame.point({0.1f, 0, 0})));
    CHECK(!v.keep && v.show);
    d.core.judge(shoot(d), kWing, contact_at(frame.point({0.1f, 0, 0}), 500));
    d.core.drone_struck(9, frame, 30, 14, 2, frame.point({0, 0.2f, 0}), {0, 1, 0});
    d.frame();
    const auto sent = d.port.take(schema::kObjectHit);
    CHECK_EQ(sent.size(), size_t(2));
    const DroneHit shot = sent[0].as<DroneHit>(), blow = sent[1].as<DroneHit>();
    CHECK(sent[0].about == 9 && sent[0].to.peer == 0);
    CHECK(shot.piece == 3 && shot.ammo == 21 && shot.gun == 20 && shot.speed == 800 && shot.contacts.size() == 2);
    CHECK(distance(shot.contacts[0].at, {0.1f, 0, 0}) < 1e-5f);
    CHECK(blow.contacts.empty() && blow.strength == 14 && blow.sound == 2 && blow.gun == 30);

    Desk host(0);
    host.receive(1, schema::kObjectHit, shot, 9);
    host.receive(1, schema::kObjectHit, blow, 9);
    host.frame();
    CHECK_EQ(host.port.drone_hits.size(), size_t(2));
    Pose there;
    host.port.piece_pose(9, 3, there);
    CHECK(distance(host.port.drone_hits[0].contacts[0].at, there.point({0.1f, 0, 0})) < 1e-5f);
    CHECK(distance(host.port.drone_hits[1].at, there.point({0, 0.2f, 0})) < 1e-5f);
    host.port.drone_exists = false;
    DroneHit again = shot;
    again.number = 99;
    host.receive(1, schema::kObjectHit, again, 9);
    host.frame();
    CHECK(Refusal(host.port.take(schema::kHitResult).back().as<HitResult>().refusal) == Refusal::Gone);
}

TEST(Core_WhatIPushBecomesMine) {
    Desk d;
    set_the_table(d.port);
    const u64 id = shoot(d);
    for (int i = 0; i < 3; i++) CHECK(d.core.judge(id, kItem, contact_at({})).keep);
    CHECK_EQ(d.port.count("wake"), 1);
    CHECK_EQ(d.port.count("what_is"), 1);
    d.frame();
    d.core.judge(id, kItem, contact_at({}));
    CHECK_EQ(d.port.count("wake"), 2);  // in another frame it can be somebody else's again
}

// ---- shots of the others

TEST(Core_AShotOfAnotherPlayerIsAPicture) {
    Desk d;
    set_the_table(d.port);
    Shot s = my_gun();
    s.number = 1;
    s.count = 2;
    s.velocity[0] = {0, 0, 800};
    s.velocity[1] = {1, 0, 800};
    s.loud = true;
    d.receive(2, schema::kShot, s, 3, 0);
    d.frame(0.05);
    CHECK(d.port.fired.empty());  // he is shown a tenth of a second behind
    d.frame(0.06);
    CHECK_EQ(d.port.fired.size(), size_t(2));
    CHECK_EQ(d.port.count("show_shot"), 1);
    CHECK(d.port.fired_from[0] == s.muzzle);  // the picture of the gun is a metre away: not from there
    CHECK(d.port.culprits[0].player == 2 && d.port.culprits[0].weapon == 20);
    CHECK_EQ(d.port.count("noise"), 0);
    // It does nothing to me and nothing to things.
    auto v = d.core.judge(d.port.fired[0], kMyTorso, contact_at({}));
    CHECK(!v.keep && !v.show);
    v = d.core.judge(d.port.fired[1], kEnemy, contact_at({}));
    CHECK(!v.keep && v.show);
    d.core.judge(d.port.fired[1], kTorsoOf2, contact_at({5, 1, 0}));
    d.frame();
    CHECK(d.port.take(schema::kPlayerHit).empty());
    CHECK(Scope::current() == Tag::Own);

    d.port.shown_muzzle = s.muzzle + Vec3{0.1f, 0, 0};
    s.number = 2;
    d.receive(2, schema::kShot, s, 3, 0.2);
    d.frame();
    CHECK(d.port.fired_from[2] == d.port.shown_muzzle);
}

TEST(Core_APictureIsKnownEvenWhenTheHookIsSilent) {
    Desk d;
    set_the_table(d.port);
    d.port.hook_works = false;
    Shot s = my_gun();
    s.count = 1;
    s.velocity[0] = {0, 0, 800};
    d.receive(2, schema::kShot, s, 3, 0.2);
    d.frame();
    CHECK(!d.core.judge(d.port.fired[0], kMyTorso, contact_at({})).keep);
}

TEST(Core_AShotOfAnEnemyCanHurtMe) {
    Desk d;
    set_the_table(d.port);
    Shot s = my_gun();
    s.enemy = 9;
    s.ammo = kNoItem;
    s.count = 1;
    s.velocity[0] = {0, 0, 800};
    s.loud = true;
    d.port.shown_muzzle = s.muzzle + Vec3{0.1f, 0, 0};
    d.receive(0, schema::kShot, s, 3, 0.6);  // rather late
    d.frame();
    CHECK_EQ(d.port.fired.size(), size_t(1));
    CHECK(d.port.fired_from[0] == s.muzzle);  // the same line on every machine
    CHECK(d.port.culprits[0].enemy == 9 && d.port.culprits[0].player == rep::kNoPeer);
    CHECK(d.core.judge(d.port.fired[0], kMyTorso, contact_at({})).keep);
    CHECK(!d.core.judge(d.port.fired[0], kEnemy, contact_at({})).keep);
}

namespace {

/// An enemy ten metres in front of me has seen my head at `aimed` and fires two bullets: one exactly there, one a little beside.
Shot meant_for(int player, Vec3 aimed) {
    static u32 number = 0;
    Shot s = my_gun();
    s.number = ++number;
    s.enemy = 9;
    s.ammo = kNoItem;
    s.muzzle = {0, 1.4f, 10};
    s.target = rep::PeerId(player);
    s.aimed = aimed;
    s.count = 2;
    s.velocity[0] = normalized(aimed - s.muzzle) * 800;
    s.velocity[1] = axis_angle({0, 1, 0}, 0.02f) * s.velocity[0];
    return s;
}
float angle(Vec3 a, Vec3 b) { return std::atan2(length(cross(a, b)), dot(a, b)); }
/// How far from this place the last but `back` bullet passes.
float passes(const ScriptPort& p, Vec3 place, size_t back = 0) {
    const size_t i = p.fired_at.size() - 1 - back;
    const Vec3 way = normalized(p.fired_at[i]), to = place - p.fired_from[i];
    return length(to - way * dot(to, way));
}

}  // namespace

// The host shows me to his enemies where I was, and I see their shots later still. Both times I have gone on.
TEST(Core_WhatIsMeantForMeFliesToWhereIAm) {
    Desk d;
    Vec3& head = d.port.eyes;
    const Vec3 seen = head - Vec3{0.3f, 0, 0};
    d.frame();
    d.receive(0, schema::kShot, meant_for(1, seen), 3, 0.2);
    d.frame();
    CHECK_EQ(d.port.fired.size(), size_t(2));
    CHECK(d.port.fired_from[0] == Vec3(0, 1.4f, 10));
    CHECK(passes(d.port, head, 1) < 1e-3f);
    // As far beside as he has shot, and as fast.
    CHECK(std::fabs(angle(d.port.fired_at[0], d.port.fired_at[1]) - 0.02f) < 1e-4f);
    CHECK(std::fabs(length(d.port.fired_at[1]) - 800) < 0.1f);
    // Who stands still is shot at exactly as the enemy has done it.
    d.receive(0, schema::kShot, meant_for(1, head), 3, 0.2);
    d.frame();
    CHECK(distance(d.port.fired_at[2], meant_for(1, head).velocity[0]) < 0.1f);
    // The game moves me after the shot has been made and the bullet after me: it is one step ahead.
    for (int i = 0; i < 5; i++) head.x += 0.03f, d.frame();
    d.receive(0, schema::kShot, meant_for(1, seen), 3, 0.2);
    head.x += 0.03f;
    d.frame();
    CHECK(passes(d.port, head + Vec3{0.03f, 0, 0}, 1) < 1e-3f);
    // Somebody who is put elsewhere has not walked there.
    head.x += 1;
    d.receive(0, schema::kShot, meant_for(1, seen), 3, 0.2);
    d.frame();
    CHECK(passes(d.port, head, 1) < 1e-3f);
}

TEST(Core_OnlyWhoIsMeantSeesAnotherShot) {
    const Vec3 seen{-0.3f, 1.6f, 0};
    const auto unchanged = [&](Desk& d, int player) {
        const Shot s = meant_for(player, seen);
        d.port.fired_at.clear();
        d.receive(0, schema::kShot, s, 3, 0.2);
        d.frame();
        CHECK_EQ(d.port.fired_at.size(), size_t(2));
        return d.port.fired_at[0] == s.velocity[0] && d.port.fired_at[1] == s.velocity[1];
    };
    {
        Desk d(2);
        CHECK(unchanged(d, 1));
        CHECK(!unchanged(d, 2));
        CHECK(unchanged(d, rep::kNoPeer));
    }
    Desk d;
    CHECK(!unchanged(d, 1));
    // Who has just got behind a wall is safe there: it flies through the door in which he was seen.
    d.port.wall = true;
    CHECK(unchanged(d, 1));
    d.port.wall = false;
    // Dead, or in his tube.
    d.port.alive = false;
    CHECK(unchanged(d, 1));
    d.port.alive = true;
    // Somewhere else altogether.
    d.port.eyes.x += 3;
    CHECK(unchanged(d, 1));
}

TEST(Core_EnemiesHearTheGunsOfGuests) {
    Desk d(0);
    Shot s = my_gun();
    s.count = 1;
    s.velocity[0] = {0, 0, 800};
    for (u32 n = 1; n <= 3; n++) {
        s.number = n;
        s.loud = n != 2;  // the second one of the same frame is not heard
        d.receive(1, schema::kShot, s, 3, 0.2);
    }
    d.frame();
    CHECK_EQ(d.port.fired.size(), size_t(3));
    CHECK_EQ(d.port.count("noise"), 2);
}

TEST(Core_AGunIsRecordedAndTheLoadIsKept) {
    Desk d;
    d.core.shot_begins(3, my_gun());
    for (int i = 0; i < 202; i++) d.core.projectile_made(1000 + u64(i), {float(i % 7), float(i % 5), 390});
    d.core.recorder().sound(false, false);
    d.core.shot_ends();
    d.frame(1.0 / 72, false);
    const auto sent = d.port.take(schema::kShot);
    CHECK_EQ(sent.size(), size_t(1));
    CHECK(sent[0].about == 3 && sent[0].how == rep::Delivery::Loose && sent[0].to.to == rep::Audience::To::Others);
    const Shot s = sent[0].as<Shot>();
    CHECK(s.cone() && s.count == 202 && s.gun == 20 && s.ammo == 21 && s.loud);
    CHECK(sent[0].bytes.size() < 60);
}

TEST(Core_AMissingEndDoesNoHarm) {
    // The hook of a function that throws is not told that it is over.
    Desk d(0);
    Shot enemys = my_gun();
    enemys.enemy = 9;
    d.core.shot_begins(3, enemys);
    d.core.projectile_made(1, {0, 0, 800});
    CHECK(Scope::current() == Tag::Shared);
    d.core.enter(Tag::Shared);
    d.frame();
    CHECK(Scope::current() == Tag::Own);
    CHECK_EQ(d.port.take(schema::kShot).size(), size_t(1));  // the projectile flies
    d.core.shot_begins(3, enemys);
    d.core.shot_begins(4, my_gun());
    CHECK(Scope::current() == Tag::Own);
    d.core.shot_ends();
    d.core.leave();
    d.core.leave();
    CHECK(Scope::current() == Tag::Own);
}

// ---- explosions

TEST(Core_AThingExplodesOnce) {
    Desk d;
    Blast b;
    b.item = 5;
    CHECK(d.core.explodes(1, b));
    CHECK(!d.core.explodes(1, b));  // a hand grenade can do it twice in one frame
    CHECK(d.core.explodes(2, b));
    d.frame();
    const auto sent = d.port.take(schema::kBlast);
    CHECK_EQ(sent.size(), size_t(2));
    // It must come, and also when the grenade is already gone.
    CHECK(sent[0].how == rep::Delivery::Ordered && sent[0].about == rep::kNoEntity);
    CHECK(sent[0].as<Blast>().number != sent[1].as<Blast>().number);
}

/// He has struck it away, or picked it up and thrown it on, and so it goes off on his machine. He tells it, and says whose it is.
TEST(Core_AGrenadeStaysHisWhoHasThrownIt) {
    Desk last(1), another(3);
    Blast b;
    b.item = 5;
    b.by = 2;
    CHECK(last.core.explodes(1, b));
    last.frame();
    const auto sent = last.port.take(schema::kBlast);
    REQUIRE(sent.size() == 1);
    CHECK_EQ(int(sent[0].as<Blast>().by), 2);
    another.receive(1, schema::kBlast, sent[0].as<Blast>(), rep::kNoEntity, 0.2);
    another.frame();
    REQUIRE(another.port.blasts.size() == 1);
    CHECK(another.port.blasts[0].by == 2 && another.port.culprits[0].player == 1);  // the accounts go by who has had it last
}

/// In whose hand a grenade has been last is known as long as it exists, and that is over when its moment comes.
TEST(Core_InWhoseHandItHasBeenIsAskedInTime) {
    Desk d(0);
    Blast b;
    b.item = 5, b.entity = 60, b.by = 2;
    d.port.last_hand = 1;
    d.receive(1, schema::kBlast, b, rep::kNoEntity, 0.2);
    d.port.last_hand = rep::kNoPeer;
    d.frame();
    // A drone has been in nobody's.
    d.port.last_hand = 1;
    b.number = 2, b.enemy = 60;
    d.receive(1, schema::kBlast, b, rep::kNoEntity, 0.2);
    d.frame();
    REQUIRE(d.port.last_hands.size() == 2);
    CHECK_EQ(int(d.port.last_hands[0]), 1);
    CHECK_EQ(int(d.port.last_hands[1]), int(rep::kNoPeer));
}

TEST(Core_TheFiguresShowWhatWouldBeWrongInTheGame) {
    Desk d;
    set_the_table(d.port);
    // Every projectile is seen being made ...
    d.core.judge(shoot(d), kEnemy, contact_at({}));
    CHECK_EQ(d.core.counts().strangers, 0u);
    CHECK(d.core.counts().text().find("UNKNOWN") == std::string::npos);
    // ... and if the number in a hit were another one, this would grow.
    d.core.judge(123456, kEnemy, contact_at({}));
    CHECK_EQ(d.core.counts().strangers, 1u);
    CHECK(d.core.counts().text().find("1 HITS OF UNKNOWN PROJECTILES") != std::string::npos);
    Blast b;
    b.item = 5;
    CHECK(d.core.explodes(77, b));
    CHECK(!d.core.explodes(77, b));
    CHECK_EQ(d.core.counts().blasts_told, 1u);
}

TEST(Core_OnlyAGrenadeKeepsItsPictureUntilItExplodes) {
    Desk d;
    Blast b;
    b.number = 3;
    b.item = 5;
    b.entity = b.enemy = 34;  // a drone is no item, and how it goes is told elsewhere
    d.receive(2, schema::kBlast, b, rep::kNoEntity, 0);
    CHECK_EQ(d.port.count("coming 34"), 0);
    b.number = 4;
    b.entity = 35;
    b.enemy = rep::kNoEntity;
    d.receive(2, schema::kBlast, b, rep::kNoEntity, 0);
    CHECK_EQ(d.port.count("coming 35"), 1);
}

TEST(Core_AnExplosionIsSeenAfterWhatHasLedToIt) {
    // He shoots at something that explodes. Both messages arrive at once.
    Desk d;
    Shot s = my_gun();
    s.number = 1;
    s.count = 1;
    s.velocity[0] = {0, 0, 800};
    Blast b;
    b.number = 2;
    b.item = 5;
    b.entity = 33;
    d.receive(2, schema::kBlast, b, rep::kNoEntity, 0);
    // The end of its entity follows at once, and its picture must stay until then.
    CHECK_EQ(d.port.count("coming 33"), 1);
    d.receive(2, schema::kShot, s, 3, 0.02);
    while (d.port.count("explode") == 0) {
        d.frame();
        CHECK(d.port.count("explode") <= d.port.count("show_shot"));
        CHECK(d.port.time < 101);
    }
    CHECK_IN_RANGE(d.port.time, 100.1, 100.15);
}

TEST(Core_AnExplosionWaitsForItsPrefab) {
    Desk d;
    d.port.explosion_not_ready = 10;
    Blast b;
    b.item = 5;
    d.receive(2, schema::kBlast, b, rep::kNoEntity, 2);  // it may be late
    for (int i = 0; i < 10; i++) d.frame();
    CHECK_EQ(d.port.count("explode"), 0);
    d.frame();
    d.frame();
    CHECK_EQ(d.port.count("explode"), 1);
    CHECK(d.port.culprits[0].player == 2 && d.port.culprits[0].weapon == 5);
    // A prefab that never comes is not asked for for ever.
    d.port.explosion_not_ready = 1000000;
    b.number = 2;
    d.receive(2, schema::kBlast, b);
    for (int i = 0; i < 72 * 6; i++) d.frame();
    const int left = d.port.explosion_not_ready;
    d.frame();
    CHECK_EQ(d.port.explosion_not_ready, left);
}

// His headset was off for a minute. Nobody could hit him, so nothing of what has happened around him meanwhile may hurt him now.
TEST(Core_WhoWasAwayHasMissedWhatHappened) {
    const auto blast = [](u32 number, u32 launch = 0) {
        Blast b;
        b.number = number;
        b.item = 5;
        b.launch = launch;
        return b;
    };
    const auto swing = [](u32 number) { return Swing{number, 4, 30, 0, 0.3f, 60}; };
    for (const bool stood_still : {false, true}) {  // his clock, together with the machine
        Desk d;
        d.port.weapon_at = {{0, 1, 0}, {0, 1, 0}, 0.1f};
        const double back = stood_still ? -60 : 0;
        for (u32 n = 1; n <= 6; n++) {
            d.receive(2, schema::kBlast, blast(n), rep::kNoEntity, back + 60 - n * 9);
            d.receive(0, schema::kSwing, swing(n), 9, back + 60 - n * 9);
        }
        // These have just happened when he is back, and they are his.
        d.receive(2, schema::kBlast, blast(7), rep::kNoEntity, stood_still ? -61 : 1);
        d.receive(0, schema::kSwing, swing(7), 9, stood_still ? -61 : 1);
        for (int i = 0; i < 72; i++) d.frame();
        CHECK_EQ(d.port.count("explode"), 1);
        CHECK_EQ(d.core.counts().blasts_lost, 6u);
        CHECK_EQ(d.port.blows.size(), size_t(1));
        CHECK_EQ(d.port.count("spare"), 0);
    }
    // The host decides what a guest's grenade does to enemies and things, also that of her absence. Herself it does not hurt.
    for (const bool stood_still : {false, true}) {
        Desk host(0);
        host.receive(2, schema::kBlast, blast(1), rep::kNoEntity, stood_still ? 0 : 20);
        for (int i = 0; i < 40; i++) host.frame();
        CHECK(host.port.count("explode") == 1 && host.port.count("spare") == 1);
        host.receive(2, schema::kBlast, blast(2));
        for (int i = 0; i < 40; i++) host.frame();
        CHECK(host.port.count("explode") == 2 && host.port.count("spare") == 1);
    }
}

// Every host has her own time. The second one of this evening has started her game later, so her time is far behind the first one's: nothing of
// what she says is old for that.
TEST(Core_ANewSessionHasItsOwnTime) {
    for (const bool somebody_else_in_his_place : {false, true}) {
        Desk d;
        const auto it_happens = [&](u32 number) {
            Blast b;
            b.number = number;
            b.item = 5;
            d.port.weapon_at = {{0, 1, 0}, {0, 1, 0}, 0.1f};
            const int explosions = d.port.count("explode");
            const size_t blows = d.port.blows.size();
            d.receive(2, schema::kBlast, b);
            d.receive(0, schema::kSwing, Swing{number, 4, 30, 0, 0.3f, 60}, 9);
            for (int i = 0; i < 40; i++) d.frame();
            CHECK_EQ(d.port.count("explode"), explosions + 1);
            CHECK_EQ(d.port.blows.size(), blows + 1);
        };
        it_happens(1);
        if (somebody_else_in_his_place) {
            d.core.peer_left(2);
            d.core.peer_left(0);
        } else {
            d.core.session_ended();
            d.core.session_started();
        }
        d.port.time -= 60;
        it_happens(1);
    }
}

// The grenade of an enemy's launcher that has exploded while he was away: its copy goes without a word, and nothing about it is believed any more.
TEST(Core_ALaunchedGrenadeOfHisAbsenceIsGone) {
    Desk d;
    const auto pass = [&] { for (int i = 0; i < 40; i++) d.frame(); };
    const auto removed = [&] { return std::count_if(d.port.log.begin(), d.port.log.end(), [](const std::string& line) { return line.starts_with("remove "); }); };
    Shot thrown = my_gun();
    thrown.enemy = 9;
    thrown.launched = true;
    thrown.count = 0;
    thrown.number = 40;
    d.receive(0, schema::kShot, thrown, 3);
    pass();
    CHECK(d.port.count("launch") == 1 && removed() == 0);
    Blast b;
    b.number = 41;
    b.item = 5;
    b.launch = 40;
    d.receive(0, schema::kBlast, b, rep::kNoEntity, 20);
    pass();
    CHECK(d.port.count("explode") == 0 && removed() == 1);
    // Whatever still comes about it brings no copy back.
    thrown.number = 42;
    thrown.launch = 40;
    d.receive(0, schema::kShot, thrown, 3);
    pass();
    CHECK_EQ(d.port.count("launch"), 1);
}

TEST(Core_WhatAnEnemyHasThrown) {
    Desk host(0);
    Shot start = my_gun();
    start.enemy = 9;
    host.core.shot_begins(3, start);
    host.core.launched(500, {{{0, 1, 0}, {}}, {0, 5, 20}, {3, 0, 0}});
    host.core.shot_ends();
    host.frame();
    const Shot shot = host.port.take(schema::kShot)[0].as<Shot>();
    CHECK(shot.launched && shot.launch == 0 && shot.count == 0 && shot.flight.velocity == Vec3(0, 5, 20) && shot.flight.spin == Vec3(3, 0, 0));
    // It bounces around for seconds: everybody is told where it is.
    host.port.real_one = {{{7, 0, 0}, {}}, {1, 0, 0}, {}};
    for (int i = 0; i < 36; i++) host.frame();
    auto flights = host.port.take(schema::kShot);
    CHECK_IN_RANGE(int(flights.size()), 7, 8);
    const Shot flight = flights[0].as<Shot>();
    CHECK(flight.launch == shot.number && flight.number != shot.number && flight.flight.pose.p == Vec3(7, 0, 0) && flight.gun == 20 && flight.enemy == 9);
    CHECK(flights[0].about == rep::kNoEntity && flights[0].how == rep::Delivery::Loose);
    CHECK(host.core.launched_explodes(500, {{1, 2, 3}, {}}));
    host.frame();
    for (int i = 0; i < 36; i++) host.frame();
    CHECK(host.port.take(schema::kShot).empty());
    const Blast blast = host.port.take(schema::kBlast)[0].as<Blast>();
    CHECK(blast.launch == shot.number && blast.item == 20 && blast.pose.p == Vec3(1, 2, 3));

    // The usual order: it flies, then it explodes and its picture goes.
    Desk guest(1);
    guest.receive(0, schema::kShot, shot, 3, 0.3);
    guest.frame();
    CHECK_EQ(guest.port.count("launch"), 1);
    CHECK(guest.port.fired.empty());
    // A copy that nobody corrects would be metres away after a few bounces.
    guest.receive(0, schema::kShot, flight, rep::kNoEntity, 0.2);
    guest.frame();
    CHECK_EQ(guest.port.count("move 77"), 1);
    CHECK(guest.port.flights.back().pose.p == Vec3(7, 0, 0));
    CHECK_EQ(guest.port.count("show_shot"), 1);
    Shot older = flight;
    older.number = 12345;
    guest.receive(0, schema::kShot, older, rep::kNoEntity, 0.25);  // overtaken on the way
    guest.frame();
    CHECK_EQ(guest.port.count("move 77"), 1);
    guest.receive(0, schema::kBlast, blast, rep::kNoEntity, 0);
    guest.frame(0.05);
    CHECK_EQ(guest.port.count("explode"), 0);  // its picture has not got there yet
    guest.frame(0.06);
    CHECK_EQ(guest.port.count("remove 77"), 1);
    CHECK_EQ(guest.port.count("explode"), 1);
    CHECK(guest.port.culprits[0].player == rep::kNoPeer);

    // The message about the shot comes after the explosion: then it is not thrown any more.
    Desk late(1);
    late.receive(0, schema::kBlast, blast, rep::kNoEntity, 0.2);
    late.frame();
    CHECK_EQ(late.port.count("explode"), 1);
    late.receive(0, schema::kShot, shot, 3, 0.4);
    late.receive(0, schema::kShot, flight, rep::kNoEntity, 0.3);
    for (int i = 0; i < 20; i++) late.frame();
    CHECK_EQ(late.port.count("explode"), 1);
    CHECK_EQ(late.port.count("launch"), 0);
    CHECK_EQ(late.port.count("show_shot"), 1);

    // Its end is never told, for example because it has fallen into a pit.
    Desk lost(1);
    lost.receive(0, schema::kShot, shot, 3, 0.2);
    for (int i = 0; i < 72 * 16; i++) lost.frame();
    CHECK_EQ(lost.port.count("remove 77"), 1);

    // The message about the shot was lost: any later one will do.
    Desk half(1);
    half.receive(0, schema::kShot, flight, rep::kNoEntity, 0.2);
    half.frame();
    CHECK_EQ(half.port.count("launch"), 1);
    CHECK_EQ(half.port.count("show_shot"), 0);
}

/// It lies before somebody's feet for up to four seconds, and in the game he picks it up and throws it back. Whoever has gripped it last
/// says where it is, and it goes out of the hand of whoever had it before.
TEST(Core_ALaunchedGrenadeGoesFromHandToHand) {
    Desk host(0), anna(1), ben(2);
    Desk* const all[] = {&host, &anna, &ben};
    Shot start = my_gun();
    start.enemy = 9;
    host.core.shot_begins(3, start);
    host.core.launched(500, {{{0, 1, 0}, {}}, {0, 5, 20}, {}});
    host.core.shot_ends();
    int said[3] = {};
    const auto time_passes = [&](double seconds) {
        std::fill(std::begin(said), std::end(said), 0);
        for (int i = 0; i < int(seconds * 72); i++) {
            for (Desk* d : all) d->frame();
            for (int from = 0; from < 3; from++)
                for (const auto& m : all[from]->port.take(schema::kShot)) {
                    said[from]++;
                    for (Desk* to : all)
                        if (to != all[from]) to->receive(rep::PeerId(from), schema::kShot, m.as<Shot>(), m.about, 0);
                }
        }
    };
    const auto last = [](Desk& d) { return d.port.flights.empty() ? Flight{} : d.port.flights.back(); };
    const auto is_at = [&](Desk& d, Vec3 p) { return last(d).pose.p == p; };
    const auto grips = [](Desk& d, Vec3 there) { d.port.in_my_hand = true, d.port.real_one = {{there, {}}, {0, 1, 0}, {}}; };
    host.port.real_one = {{{3, 0, 3}, {}}, {}, {}};
    time_passes(0.6);
    CHECK(is_at(anna, {3, 0, 3}) && is_at(ben, {3, 0, 3}));
    CHECK(said[0] >= 4 && said[1] == 0 && said[2] == 0);
    CHECK(!last(ben).held);
    const auto hand = [&] { return int(host.core.hand_of_launched(500)); };
    CHECK_EQ(hand(), int(rep::kNoPeer));

    grips(anna, {5, 1, 5});
    time_passes(0.6);
    CHECK_MSG(is_at(host, {5, 1, 5}) && is_at(ben, {5, 1, 5}), "the real one is in Anna's hand, the pictures too");
    CHECK(host.port.count("move 500") > 0 && host.port.count("launch") == 0);
    CHECK_MSG(said[0] <= 2, "the host has said %d times where it is", said[0]);
    CHECK_MSG(said[1] >= 40, "a hand moves: it was told %d times", said[1]);  // every frame is a tick here
    CHECK(anna.port.in_my_hand && is_at(anna, {3, 0, 3}));  // nobody pulls at hers
    CHECK_MSG(last(ben).held && last(host).held, "for the others it hangs in her hand");
    CHECK_EQ(hand(), 1);
    CHECK_EQ(anna.port.count("free 77"), 1);

    grips(ben, {6, 1, 6});
    time_passes(0.6);
    CHECK_MSG(!anna.port.in_my_hand && anna.port.count("let go 77") == 1, "Ben has taken it out of her hand");
    CHECK(ben.port.in_my_hand && is_at(host, {6, 1, 6}) && is_at(anna, {6, 1, 6}) && ben.port.count("free 77") == 1);

    ben.port.in_my_hand = false, ben.port.real_one = {{{9, 2, 9}, {}}, {0, 3, 9}, {}};  // he throws it
    time_passes(1);
    CHECK(is_at(host, {9, 2, 9}) && is_at(anna, {9, 2, 9}) && last(host).velocity == Vec3(0, 3, 9));
    CHECK(!last(host).held && !last(anna).held);
    CHECK_EQ(hand(), 2);
    CHECK_MSG(said[0] == 0 && said[1] == 0 && said[2] >= 13 && said[2] <= 17, "said %d, %d, %d times", said[0], said[1], said[2]);

    grips(host, {1, 1, 1});
    time_passes(0.6);
    CHECK(host.port.in_my_hand && is_at(anna, {1, 1, 1}) && is_at(ben, {1, 1, 1}));
    CHECK_EQ(hand(), 0);

    // Two at once: it stays with one of them, the same one for everybody.
    host.port.in_my_hand = false;
    time_passes(0.3);
    grips(ben, {7, 1, 7}), grips(anna, {8, 1, 8});
    time_passes(0.6);
    CHECK(anna.port.in_my_hand && !ben.port.in_my_hand && is_at(host, {8, 1, 8}) && is_at(ben, {8, 1, 8}));

    // She is gone with it. For the host it goes on where it is.
    host.core.peer_left(1), ben.core.peer_left(1);
    host.port.real_one = {{{4, 0, 4}, {}}, {}, {}};
    anna.port.real_one_gone = true;
    time_passes(0.6);
    CHECK(is_at(ben, {4, 0, 4}) && said[0] >= 4 && said[1] == 0);
    CHECK_MSG(hand() == 1, "she has thrown it, also when she has left");
    CHECK_MSG(host.port.count("free 500") == 2, "it falls out of the hand of who is gone");

    // Its fuse is the host's: it explodes in Ben's hand, once.
    grips(ben, {2, 1, 2});
    time_passes(0.6);
    CHECK(host.core.launched_explodes(500, {{2, 1, 2}, {}}));
    host.frame();
    const Blast blast = host.port.take(schema::kBlast)[0].as<Blast>();
    ben.receive(0, schema::kBlast, blast, rep::kNoEntity, 0);
    ben.port.in_my_hand = false;  // it goes, and out of his hand first
    time_passes(1);
    CHECK_EQ(ben.port.count("explode"), 1);
    CHECK_EQ(ben.port.count("remove 77"), 1);
    CHECK_EQ(ben.port.count("launch"), 1);
    CHECK_EQ(host.port.count("launch"), 0);
}

/// Only the host has enemies. A guest says where one of their grenades is, but he cannot throw one of theirs.
TEST(Core_AGuestLaunchesNothing) {
    Desk host(0), ben(2);
    Shot made_up = my_gun();
    made_up.enemy = 9;
    made_up.launched = true;
    made_up.number = 71;
    for (Desk* d : {&host, &ben}) d->receive(1, schema::kShot, made_up, 3, 0.2), d->frame();
    made_up.number = 72, made_up.enemy = rep::kNoEntity;
    for (Desk* d : {&host, &ben}) d->receive(1, schema::kShot, made_up, 3, 0.2), d->frame();
    made_up.number = 73, made_up.enemy = 9, made_up.launch = 70;
    host.receive(1, schema::kShot, made_up, rep::kNoEntity, 0.2);
    for (int i = 0; i < 20; i++) host.frame(), ben.frame();
    CHECK_EQ(host.port.count("launch") + ben.port.count("launch"), 0);
}

// ---- an enemy's blow

namespace {

/// The weapon moves along x, 4 m/s fast and `beside` my chest: at x = 0 in the middle of the time in which it hurts.
void swing_frame(Desk& d, double started, float beside = 0) {
    const double t = d.port.time + 1.0 / 72 - d.port.delay - started;
    const float x = float((t - 0.4) * 4);
    d.port.weapon_at = {{x, 1, beside - 0.2f}, {x, 1, beside + 0.2f}, 0.1f};
    d.frame();
}

}  // namespace

TEST(Core_AnEnemysBlowLandsOnce) {
    Desk d;
    const double started = d.port.time;
    d.receive(0, schema::kSwing, Swing{1, 4, 30, 0.25f, 0.55f, 60}, 9, 0);
    while (d.port.time < started + 1) {
        swing_frame(d, started);
        if (d.port.time - d.port.delay - started < 0.25) CHECK(d.port.blows.empty());
    }
    CHECK_EQ(d.port.blows.size(), size_t(1));
    CHECK_EQ(d.port.count("blade_sound"), 1);
    CHECK(d.port.blows[0].amount == 60 && d.port.blows[0].weapon == 30);
    CHECK_EQ(d.port.culprits[0].enemy, 9u);
    CHECK_IN_RANGE(d.port.blows[0].direction.x, 3.9f, 4.1f);  // the speed of the weapon
    CHECK(d.port.boxes[0] == Box::Torso && std::fabs(d.port.blows[0].at.x) <= 0.21f);
}

// He crouches in front of an enemy with a club. What lies behind him on the ground is he, and so is the box that the game has for him: it is
// thicker than his body, and no enemy is to miss him more often than he does alone.
TEST(Core_ABlowMeetsTheBodyOrTheBox) {
    Desk d;
    d.port.stand({{0, 0.9f, 0}, {}});
    const Vec3 legs = d.port.body[puppet::kLowerLegs].p, neck = d.port.body[puppet::kHead].p;
    const auto strikes = [&](Vec3 at) {
        static u32 number = 0;
        d.port.blows.clear(), d.port.boxes.clear(), d.port.really.clear();
        d.port.weapon_at = {at - Vec3{0.3f, 0, 0}, at + Vec3{0.3f, 0, 0}, 0.05f};
        d.receive(0, schema::kSwing, Swing{++number, 4, 30, 0, 0.3f, 60}, 9, 0);
        for (int i = 0; i < 40; i++) d.frame();
        const bool body = !d.port.really.empty();
        const auto struck = d.core.struck_by(d.port.weapon_at);  // the host's own player is struck by the game's code, and it asks this
        CHECK_EQ(struck.has_value(), !d.port.blows.empty());
        if (struck) CHECK(struck->box == d.port.boxes[0] && struck->at.has_value() == body && (!body || distance(*struck->at, d.port.blows[0].at) < 1e-5f));
        return body ? int(d.port.really[0].part) : struck ? 10 + int(struck->box) : -1;
    };
    CHECK_EQ(strikes(legs + Vec3{0, 0.18f, 0}), int(Part::LowerLegs));
    CHECK(d.port.boxes[0] == Box::Torso);
    CHECK(inverse(d.port.my_box(Box::Torso).frame).point(d.port.blows[0].at).y < 0.35f);
    CHECK_EQ(strikes(neck + Vec3{0, 0.1f, 0.18f}), int(Part::Head));
    CHECK(d.port.boxes[0] == Box::Head);
    // Before his knees there is nothing of him to be seen, but the game has its box there: it gets a blow as it has always got it.
    CHECK_EQ(strikes({0, 0.3f, 0.12f}), 10 + int(Box::Torso));
    CHECK_MSG(distance(d.port.blows[0].at, {0, 0.3f, 0.12f}) < 0.001f, "%.2f %.2f %.2f", d.port.blows[0].at.x, d.port.blows[0].at.y, d.port.blows[0].at.z);
    CHECK_EQ(strikes(legs + Vec3{0, 0.5f, 0}), -1);
    CHECK_EQ(strikes({0, 0.3f, 0.4f}), -1);
    CHECK_EQ(strikes(d.port.hands[0]), int(Part::LeftHand));

    // Wherever a weapon meets what it meets in the game, it meets him; and nowhere where there is neither body nor box.
    net::Random r(6);
    int by_box = 0, by_body = 0;
    for (int i = 0; i < 6000; i++) {
        const float eyes = float(r.between(0.5, 1.9));
        d.port.stand({{0, eyes, 0}, axis_angle({0, 1, 0}, float(r.between(-3, 3)))}, 0, float(r.between(-3, 3)));
        const Vec3 at{float(r.between(-0.9, 0.9)), float(r.between(0, 2)), float(r.between(-0.9, 0.9))}, along{float(r.between(-0.3, 0.3)), float(r.between(-0.3, 0.3)), float(r.between(-0.3, 0.3))};
        const Stick weapon{at - along, at + along, 0.06f};
        const auto touches = [&](const Stick& mine) { return closest(mine, weapon).distance < mine.radius + weapon.radius - 1e-4f; };
        bool box = false, body = false;
        for (int b = 0; b < kBoxes; b++) box |= touches(stick_of(Box(b), d.port.my_box(Box(b))));
        for (int l = 0; l < puppet::kLinks; l++) body |= touches(stick_of(Part(l), d.port.body[size_t(l)]));
        for (Vec3 hand : d.port.hands) body |= touches(stick_of(Part::LeftHand, {hand, {}}));
        const auto struck = d.core.struck_by(weapon);
        CHECK_EQ(struck.has_value(), box || body);
        if (struck) CHECK_EQ(struck->at.has_value(), body);
        by_box += box && !body, by_body += body && !box;
    }
    CHECK_MSG(by_box > 100 && by_body > 100, "%d %d", by_box, by_body);
}

TEST(Core_AnEnemysBlowMisses) {
    Desk d;
    double started = d.port.time;
    d.receive(0, schema::kSwing, Swing{1, 4, 30, 0.25f, 0.55f, 60}, 9, 0);
    while (d.port.time < started + 1) swing_frame(d, started, 0.6f);
    CHECK(d.port.blows.empty());
    // When it does not hurt any more it may touch me.
    d.port.weapon_at = {{0, 1, -0.2f}, {0, 1, 0.2f}, 0.1f};
    for (int i = 0; i < 20; i++) d.frame();
    CHECK(d.port.blows.empty());
    // Dead, or in my tube.
    d.port.alive = false;
    started = d.port.time;
    d.receive(0, schema::kSwing, Swing{2, 4, 30, 0.25f, 0.55f, 60}, 9, 0);
    while (d.port.time < started + 1) swing_frame(d, started);
    d.port.alive = true;
    for (int i = 0; i < 20; i++) d.frame();
    CHECK(d.port.blows.empty());
}

TEST(Core_AFastWeaponDoesNotJumpOverMe) {
    // 25 m/s and a hitch: from one side of him to the other between two frames.
    Desk d;
    const double started = d.port.time;
    d.receive(0, schema::kSwing, Swing{1, 4, 30, 0.25f, 0.55f, 60}, 9, 0);
    d.port.weapon_at = {{-0.6f, 1, 0}, {-0.6f, 1, 0}, 0.1f};
    while (d.port.time - d.port.delay - started < 0.38) d.frame();
    CHECK(d.port.blows.empty());
    d.port.weapon_at = {{0.6f, 1, 0}, {0.6f, 1, 0}, 0.1f};
    d.frame(0.05);
    CHECK_EQ(d.port.blows.size(), size_t(1));
}

TEST(Core_ASwingThatPassedInAHitchIsLookedAtOnce) {
    Desk d;
    d.port.weapon_at = {{0, 1, 0}, {0, 1, 0}, 0.1f};
    d.receive(0, schema::kSwing, Swing{1, 4, 30, 0.25f, 0.55f, 60}, 9, 0);
    d.frame(2);
    CHECK_EQ(d.port.blows.size(), size_t(1));
    d.frame();
    CHECK_EQ(d.port.blows.size(), size_t(1));
}

// ---- life

TEST(Core_WithoutASessionTheGameIsAsItWas) {
    ScriptPort port(0);
    Core core(port, 1);
    port.core = &core;
    set_the_table(port);
    port.colliders[kEnemy].here = port.colliders[kItem].here = true;
    core.update(1);
    core.shot_begins(3, my_gun());
    core.projectile_made(1, {0, 0, 800});
    core.shot_ends();
    for (i32 c : {kMyTorso, kEnemy, kItem}) CHECK(core.judge(1, c, contact_at({})).keep);
    CHECK_EQ(port.count("what_is"), 0);  // not even asked
    CHECK(core.explodes(1, {}));
    CHECK(core.explodes(1, {}));
    core.crushed({});
    core.enemy_struck(9, bullet_stroke(1, 40));
    CHECK(!core.credits_kill(9, 0));
    core.late(true);
    CHECK(port.sent.empty());
}

TEST(Core_APictureStaysHarmlessWhenTheSessionEnds) {
    Desk d;
    set_the_table(d.port);
    Shot s = my_gun();
    s.count = 1;
    s.velocity[0] = {0, 0, 800};
    d.receive(2, schema::kShot, s, 3, 0.2);
    d.frame();
    d.core.session_ended();
    d.frame();
    CHECK(!d.core.judge(d.port.fired[0], kMyTorso, contact_at({})).keep);
    // When the game counts its projectiles anew, the number can be a real bullet's.
    d.core.other_ballistics();
    CHECK(d.core.judge(d.port.fired[0], kMyTorso, contact_at({})).keep);
}

TEST(Core_DamageIsCreditedBeforeTheKill) {
    // Some work orders begin anew with every damage. In the game the damage to an enemy never comes after his death.
    Desk d(1);
    HitResult r;
    r.number = 5;
    r.claim = 1;
    r.damage = {40, 80};
    d.receive(0, schema::kHitResult, r, 9);
    CHECK(d.port.credited.empty());
    CHECK(d.core.credits_kill(9, 1));  // the enemies are looked at first
    CHECK(d.port.credited == std::vector<float>({40, 80}));
    r.number = 6;
    d.receive(0, schema::kHitResult, r, 9);
    r.number = 7;
    r.damage = {7};
    d.receive(0, schema::kHitResult, r, 10);
    d.frame();
    CHECK(d.port.credited == std::vector<float>({40, 80, 7}));
}

TEST(Core_ANewWorldBeginsClean) {
    Desk d;
    set_the_table(d.port);
    d.core.judge(shoot(d), kHeadOf2, contact_at({5, 1.6f, 0}));
    d.core.enemy_struck(9, bullet_stroke(1, 40));
    d.core.crushed({});
    Shot s = my_gun();
    s.count = 1;
    d.receive(2, schema::kShot, s, 3, 0);
    d.receive(0, schema::kSwing, Swing{1, 4, 30, 0, 1, 60}, 9, 0);
    d.core.world_opened();
    d.port.weapon_at = {{0, 1, 0}, {0, 1, 0}, 0.1f};
    for (int i = 0; i < 40; i++) d.frame();
    CHECK(d.port.sent.empty() && d.port.fired.empty() && d.port.blows.empty());
}

TEST(Core_MyOwnNonsenseStaysHere) {
    Desk d;
    set_the_table(d.port);
    coop::log::set_sink([](coop::log::Level, const char*) {});
    d.core.judge(shoot(d), kHeadOf2, contact_at({50, 1.6f, 0}));
    std::vector<puppet::Hit> broken = bullet_stroke(1, 40);
    broken[1].amount = std::numeric_limits<float>::quiet_NaN();
    d.core.enemy_struck(9, broken);
    d.core.enemy_struck(10, bullet_stroke(2, 40));
    d.frame();
    coop::log::set_sink(nullptr);
    CHECK(d.port.take(schema::kPlayerHit).empty());
    CHECK_EQ(d.port.take(schema::kEnemyHit).size(), size_t(1));  // one bad number stops its own claim only
    CHECK_EQ(d.core.counts().rejected[size_t(Refusal::TooFar)], 1u);
}

/// My blade has painted something on a picture here, and nobody will ever call it his wound. The picture is told of the marks all the same: it
/// takes away what does not come back.
TEST(Core_WhatIsPaintedForNothingGoesAgain) {
    enum class Why { TooFar, NotANumber, TooMany, HeIsDead };
    for (const auto& [me, why] : {std::pair{0, Why::TooFar}, {1, Why::TooFar}, {1, Why::NotANumber}, {0, Why::TooMany}, {1, Why::HeIsDead}, {0, Why::HeIsDead}}) {
        Desk d(me);
        set_the_table(d.port);
        coop::log::set_sink([](coop::log::Level, const char*) {});
        std::vector<puppet::Hit> blows = all_blows();
        if (why == Why::TooFar)
            for (puppet::Hit& h : blows) h.at.x += 50;
        if (why == Why::NotANumber) blows[2].amount = std::numeric_limits<float>::quiet_NaN();
        if (why == Why::HeIsDead) d.port.hittable[2] = false;
        if (why == Why::TooMany)
            for (int i = 0; i < 400; i++) d.core.player_struck(2, all_blows()), d.core.late(true);
        d.port.take(schema::kPlayerHit);
        d.port.log.clear();
        d.core.player_struck(2, blows);
        d.core.late(true);
        coop::log::set_sink(nullptr);
        CHECK_MSG(d.port.take(schema::kPlayerHit).empty(), "player %d, reason %d: it was sent", me, int(why));
        CHECK_MSG(d.port.count("painted player") == 1, "player %d, reason %d: %d", me, int(why), d.port.count("painted player"));
    }
    // The same of an enemy.
    Desk d;
    std::vector<puppet::Hit> broken = all_blows();
    broken[0].amount = std::numeric_limits<float>::quiet_NaN();
    coop::log::set_sink([](coop::log::Level, const char*) {});
    d.core.enemy_struck(9, broken);
    d.frame();
    coop::log::set_sink(nullptr);
    CHECK(d.port.take(schema::kEnemyHit).empty());
    CHECK_EQ(d.port.count("painted enemy"), 1);
}

/// Whoever is put somewhere else (a teleport, a tube) while his blade is in somebody pulls it out metres away from him, and the game says that the wound is there. From the
/// hooks on: what he has done to him until then counts all the same, and so does the wound, which is where the blade was.
TEST(Core_ABladePulledOutFarFromHimUndoesNothing) {
    int club = 0, knife = 0, edge = 0;
    const auto thing = [](int& one) { return reinterpret_cast<::game::Component*>(&one); };
    const Vec3 wound{0.1f, 0.2f, 0.05f};
    // The club in his other hand strikes in the same tick.
    const auto struck = [&](puppet::Recorder& r, Vec3 tip) {
        r.begin(7, {puppet::Blow::Blunt, puppet::kTorso, thing(club), 20, {4, 0, 0}});
        r.add(7, call_of(puppet::Leaf::TookDamage, 0, 5));
        r.end();
        r.begin(7, {puppet::Blow::BladeOut, puppet::kTorso, thing(knife), 1, {4, 0, 0}, thing(edge), wound});
        for (const puppet::Leaf leaf : {puppet::Leaf::AddBleeding, puppet::Leaf::TookDamage}) {
            puppet::Hit h = call_of(leaf, 0, 7);
            h.at = tip;
            r.add(7, h);
        }
        r.publish();
        return r.on(7);
    };
    for (const bool far_away : {false, true}) {
        const Vec3 tip = far_away ? Vec3{-3.8f, 0.4f, 9} : Vec3{0.1f, 0.2f, 0.2f}, there = far_away ? wound : tip;
        puppet::Recorder r;
        Desk d;
        d.core.enemy_struck(9, struck(r, tip));
        d.frame();
        const auto sent = d.port.take(schema::kEnemyHit);
        CHECK_MSG(sent.size() == 1, "an enemy, the blade comes out %s: %zu claims", far_away ? "metres away" : "on him", sent.size());
        CHECK_EQ(d.core.counts().rejected[size_t(Refusal::TooFar)], 0u);
        if (!sent.empty()) {
            const EnemyHit h = sent[0].as<EnemyHit>();
            REQUIRE(h.calls.size() == 3);
            CHECK(h.calls[0].blow == puppet::Blow::Blunt && h.calls[0].amount == 5);
            CHECK(h.calls[1].leaf == puppet::Leaf::AddBleeding && h.calls[1].blow == puppet::Blow::BladeOut && h.calls[1].amount == 7);
            for (int i : {1, 2}) CHECK(distance(h.calls[size_t(i)].at, there) < 1e-5f);
            // And the host has him bleed.
            Desk host(0);
            host.receive(1, schema::kEnemyHit, h, 9);
            host.frame();
            CHECK_EQ(host.core.counts().claims_applied, 1u);
            CHECK_EQ(host.port.calls.size(), size_t(3));
        }
        for (const int me : {0, 1}) {
            Desk mine(me);
            set_the_table(mine.port);
            mine.core.player_struck(2, struck(r, tip));
            mine.core.late(true);
            const auto told = mine.port.take(schema::kPlayerHit);
            CHECK_MSG(told.size() == 1, "a player, the blade comes out %s: %zu claims", far_away ? "metres away" : "on him", told.size());
            CHECK_EQ(mine.core.counts().rejected[size_t(Refusal::TooFar)], 0u);
            if (told.empty()) continue;
            const PlayerHit h = told[0].as<PlayerHit>();
            CHECK_EQ(h.blows.size(), size_t(1));
            CHECK_EQ(h.marks.size(), size_t(1));  // the hole, which bleeds
            CHECK(h.marks.size() == 1 && h.marks[0].bleeding > 6 && distance(h.marks[0].at, there) < 0.01f);
        }
    }
}

/// Another feature shows an explosion. It has no time of anybody: it is now.
TEST(Core_AnExplosionOfAnotherFeatureIsNow) {
    for (const int me : {0, 1}) {
        Desk d(me);
        d.port.time += 3000;
        Blast b;
        b.item = 5;
        d.core.show(b, rep::PeerId(me));
        d.frame();
        CHECK(d.port.count("explode") == 1 && d.port.count("spare") == 0);
        CHECK_EQ(d.core.counts().blasts_lost, 0u);
    }
}

TEST(Core_ACapsuleIsSeenByTheOthers) {
    Desk d;
    d.core.crushed({0, 12, 13, 1, {{1, 2, 3}, {}}});
    d.frame();
    const auto sent = d.port.take(schema::kCapsule);
    CHECK_EQ(sent.size(), size_t(1));
    d.receive(2, schema::kCapsule, sent[0].as<Capsule>());
    d.receive(2, schema::kCapsule, sent[0].as<Capsule>());
    d.frame();
    CHECK_EQ(d.port.count("crush"), 1);
}
