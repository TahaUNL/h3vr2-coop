// Making claims out of contacts and blows, and recognising repeated messages.
#include <algorithm>
#include <set>

#include "game/combat/claims.hpp"
#include "net/random.hpp"
#include "random_messages.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::combat;

namespace {

Contact contact_of(float speed, float mass = 0.004f) {
    Contact c;
    c.velocity = c.after_shell = {0, 0, speed};
    c.mass = c.mass_after_shell = c.mass_after = mass;
    return c;
}

}  // namespace

TEST(Claims_AllContactsOfAFrameWithOnePartAreOneHit) {
    // Nine pellets into the chest are one damage in the game, and the formula is not a sum.
    PlayerHit h;
    for (int i = 0; i < 9; i++) add_bullet(h, Part::Torso, contact_of(300), 1, 2, 390);
    add_bullet(h, Part::LeftHand, contact_of(300), 1, 2, 390);
    CHECK_EQ(h.bullets.size(), size_t(2));
    CHECK_EQ(h.bullets[0].contacts.size(), size_t(9));
    CHECK(h.bullets[1].part == Part::LeftHand);
}

TEST(Claims_TheWeakestContactNamesTheRound) {
    // The game sorts the contacts of a hit from weak to strong and takes settings and source from the first.
    net::Random r(3);
    for (int run = 0; run < 200; run++) {
        PlayerHit h;
        float weakest = 1e9f;
        Item expected = kNoItem;
        for (int i = 0; i < 1 + r.below(6); i++) {
            const float speed = float(r.between(100, 900)), mass = float(r.between(0.002, 0.03));
            const Contact c = contact_of(speed, mass);
            const Item round = Item(10 + i);
            if (energy(c) < weakest) weakest = energy(c), expected = round;
            add_bullet(h, i % 2 ? Part::Torso : Part::UpperLegs, c, round, Item(100 + i), float(1000 + i));
        }
        // Whichever of the links they have met: for the game it is one hit.
        PlayerHit::Bullets sum;
        size_t contacts = 0;
        for (const PlayerHit::Bullets& b : h.bullets) join(sum, b), contacts += b.contacts.size();
        CHECK_EQ(sum.contacts.size(), contacts);
        CHECK_EQ(int(sum.ammo), int(expected));
        CHECK_EQ(int(sum.gun), int(expected) + 90);
        CHECK_EQ(sum.speed, float(expected) + 990);
    }
}

TEST(Claims_BirdshotFitsAndMoreThanThatIsCutOff) {
    PlayerHit h;
    for (int i = 0; i < 202; i++) add_bullet(h, i % 5 ? Part::Torso : Part::Head, contact_of(200, 0.0002f), 1, 2, 390);
    CHECK_EQ(h.bullets[0].contacts.size() + h.bullets[1].contacts.size(), size_t(202));
    for (int i = 0; i < 202; i++) add_bullet(h, Part::Torso, contact_of(200, 0.0002f), 1, 2, 390);
    CHECK_EQ(h.bullets[0].contacts.size() + h.bullets[1].contacts.size(), kMostContacts);
}

// ---- blows

TEST(Blows_WhatTheyAmountTo) {
    CHECK_EQ(blow_amount(false, 2.9f, 0, Part::Torso), 0);     // a touch
    CHECK_EQ(blow_amount(false, 2.9f, 50, Part::Torso), 0);    // also with a nightstick
    CHECK_EQ(blow_amount(false, 12, 0, Part::Torso), 12);      // a fist
    CHECK_EQ(blow_amount(false, 12, 0, Part::LeftHand), 6);    // on the hand
    CHECK_EQ(blow_amount(false, 12, 50, Part::Head), 50);      // the weapon has a number of its own
    CHECK_EQ(blow_amount(false, 400, 0, Part::Torso), kHardestBlow);
    CHECK_EQ(blow_amount(true, 0, 0, Part::Torso), kBladeGoesIn);
    CHECK_EQ(blow_amount(true, 0, 75, Part::RightHand), 37.5f);
    CHECK_EQ(blow_amount(false, std::numeric_limits<float>::quiet_NaN(), 50, Part::Torso), 0);
}

TEST(Blows_OneSwingOneBlow) {
    Swings s;
    CHECK(s.begins(1, 2, 10.0));
    CHECK(!s.begins(1, 2, 10.1));
    CHECK(!s.begins(1, 2, 10.39));
    CHECK(s.begins(1, 3, 10.1));  // the next one stands in the way, too
    CHECK(s.begins(9, 2, 10.1));  // the other hand
    CHECK(s.begins(1, 2, 10.41));
    CHECK(!s.begins(1, 2, 10.5));
}

TEST(Blows_TheHandGoesOnAfterTheFirstMoment) {
    Swings s;
    CHECK(!s.goes_on(1, 2, 10));
    CHECK(s.meets(1, 2, 10));
    CHECK(!s.goes_on(1, 2, 10) && !s.goes_on(1, 2, 10.04));
    CHECK(s.goes_on(1, 2, 10.07) && !s.goes_on(1, 3, 10.07) && !s.goes_on(9, 2, 10.07));
    CHECK(!s.meets(1, 2, 10.2));
    CHECK(s.goes_on(1, 2, 10.4));   // as long as it meets him it is the same swing
    CHECK(!s.goes_on(1, 2, 10.46));
    CHECK(s.meets(1, 2, 10.5));     // the next one, with a first moment of its own
    CHECK(!s.goes_on(1, 2, 10.52));
}

// ---- hits on enemies

namespace {

puppet::Hit call_of(puppet::Blow blow, puppet::Leaf leaf, u32 stroke, float amount, int link = 2, const void* weapon = nullptr) {
    puppet::Hit h;
    h.blow = blow;
    h.leaf = leaf;
    h.stroke = stroke;
    h.amount = amount;
    h.link = link;
    h.weapon = reinterpret_cast<::game::Component*>(const_cast<void*>(weapon));
    if (leaf == puppet::Leaf::TookDamage) h.mustard = amount;
    return h;
}

}  // namespace

TEST(EnemyBatch_BulletsStayApartAndInOrder) {
    using puppet::Blow, puppet::Leaf;
    EnemyBatch b;
    std::vector<puppet::Hit> hits;
    // Two bullets in one link, one that went through two links; numbers of the game's own counting.
    for (u32 stroke : {40u, 41u, 42u, 43u})
        for (Leaf leaf : {Leaf::DamageIntegrity, Leaf::DepleteMustard, Leaf::AddBleeding, Leaf::TookDamage})
            hits.push_back(call_of(Blow::Bullet, leaf, stroke, float(stroke), stroke == 43 ? 1 : 2));
    b.add(std::span(hits).first(8));
    b.add(std::span(hits).subspan(8));
    EnemyHit h;
    b.take(h);
    CHECK_EQ(h.calls.size(), size_t(16));
    for (size_t i = 0; i < h.calls.size(); i++) {
        CHECK_EQ(h.calls[i].stroke, u32(i / 4));
        CHECK(h.calls[i].leaf == hits[i].leaf);
        CHECK_EQ(h.calls[i].amount, hits[i].amount);
    }
    CHECK(b.empty());
    b.take(h);
    CHECK(h.calls.empty() && h.marks.empty());
}

TEST(EnemyBatch_ABladeThatIsInsideIsOneCallPerTick) {
    using puppet::Blow, puppet::Leaf;
    EnemyBatch b;
    int knife = 0, sword = 0;
    b.add({{call_of(Blow::BladeIn, Leaf::TookDamage, 1, 0.2f, 2, &knife)}});
    for (u32 step = 0; step < 4; step++) {
        const u32 stroke = 2 + step * 2;
        const puppet::Hit hits[] = {
            call_of(Blow::BladeCuts, Leaf::PartiallySever, stroke, 0.125f, 1, &knife), call_of(Blow::BladeCuts, Leaf::TookDamage, stroke, 3, 2, &knife),
            call_of(Blow::BladeCuts, Leaf::DepleteMustard, stroke, 3, 2, &knife),      call_of(Blow::BladeCuts, Leaf::DepleteMustard, stroke + 1, 7, 2, &sword)};
        b.add(hits);
    }
    EnemyHit h;
    b.take(h);
    CHECK_EQ(h.calls.size(), size_t(5));
    CHECK(h.calls[0].blow == Blow::BladeIn);
    CHECK_EQ(h.calls[1].amount, 0.5f);
    CHECK(h.calls[2].leaf == Leaf::TookDamage);
    CHECK_EQ(h.calls[2].mustard, 12.0f);
    CHECK_EQ(h.calls[3].amount, 12.0f);
    CHECK_EQ(h.calls[4].amount, 28.0f);
    // The three calls of the knife are one stroke, the sword has its own.
    CHECK_EQ(h.calls[1].stroke, h.calls[3].stroke);
    CHECK(h.calls[4].stroke != h.calls[3].stroke && h.calls[1].stroke != h.calls[0].stroke);
    for (const puppet::Hit& c : h.calls) CHECK(c.weapon == nullptr);
}

TEST(EnemyBatch_LinesOfACutBecomeFew) {
    EnemyBatch b;
    for (int i = 0; i < 72; i++) {
        puppet::Hit h = call_of(puppet::Blow::BladeCuts, puppet::Leaf::Paint, u32(i), 0);
        h.mark.line = true;
        h.mark.at = {-0.1f, 0.001f * float(i), 0};
        h.mark.to = {0.1f, 0.001f * float(i), 0};
        h.mark.radius = h.mark.to_radius = 0.05f;
        h.mark.damage = 0.2f;
        b.add({&h, 1});
    }
    EnemyHit h;
    b.take(h);
    CHECK(h.calls.empty());
    CHECK(!h.marks.empty() && h.marks.size() < 8);
}

// ---- repeated messages

TEST(Seen_EachNumberOnceInAnyOrder) {
    net::Random r(11);
    for (int run = 0; run < 20; run++) {
        Seen s;
        const u32 start = u32(r.next());  // also shortly before the numbers wrap around
        std::set<u32> had;
        u32 newest = run == 0 ? 0xFFFFFF00u : start;
        for (int i = 0; i < 20000; i++) {
            // Mostly the next one, sometimes one of the last thousand, again or for the first time.
            const u32 n = r.chance(0.6) ? newest += 1 + u32(r.below(3)) : newest - u32(r.below(1000));
            CHECK_EQ(s.first(n), had.insert(n).second);
        }
    }
}

TEST(Seen_ASenderWhoStartsAnewIsHeard) {
    Seen s;
    for (u32 n = 5000; n < 5300; n++) CHECK(s.first(n));
    // He was away and has other numbers now. If his messages were taken for old ones he could never hurt anybody again.
    for (u32 n = 1; n < 300; n++) CHECK(s.first(n));
    for (u32 n = 1; n < 300; n++) CHECK(!s.first(n));
    for (u32 n = 3000000000u; n < 3000000300u; n++) CHECK(s.first(n));
}
