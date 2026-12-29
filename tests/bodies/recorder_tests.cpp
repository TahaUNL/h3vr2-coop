// What is written down of the hits on puppets, played as the hit code of the game calls its leaves.
#include "game/puppet/recorder.hpp"
#include "helpers.hpp"

namespace coop::puppet {

namespace {

::game::Component* weapon(uintptr_t number) { return reinterpret_cast<::game::Component*>(number); }

Hit leaf(Leaf what, float amount, int link = -1) {
    Hit h;
    h.leaf = what;
    h.amount = amount;
    h.link = link;
    if (what != Leaf::PartiallySever && what != Leaf::Paint) h.at = {0, 0.1f, 0.15f}, h.normal = {0, 0, 1};
    return h;
}

/// A bullet: SosigLink.TakeHitDamage.
void bullet(Recorder& r, u32 puppet, int link, float amount) {
    r.begin(puppet, {Blow::Bullet, link, nullptr, 0, {}});
    Hit h = leaf(Leaf::DamageIntegrity, amount / 2, link);
    h.direction = {0, 0, -400};
    r.add(puppet, h);
    h.leaf = Leaf::DepleteMustard, h.link = -1;
    r.add(puppet, h);
    h.leaf = Leaf::TookDamage, h.link = link, h.amount = amount;
    r.add(puppet, h);
    r.add(puppet, leaf(Leaf::Paint, 0, link));
    r.end();
}

}  // namespace

TEST(Recorder_AStrokeForEveryCallAndLink) {
    Recorder r;
    bullet(r, 1, kTorso, 60);
    bullet(r, 1, kTorso, 50);  // another pellet on the same link
    bullet(r, 1, kHead, 40);   // which has gone through it
    bullet(r, 2, kHead, 30);
    // A step of a cut between chest and head: it works on the joint of the one and on the skin of the other.
    r.begin(1, {Blow::BladeCuts, kTorso, weapon(7), 2, {1, 0, 0}});
    r.add(1, leaf(Leaf::PartiallySever, 0.1f, kHead));
    r.add(1, leaf(Leaf::Paint, 0, kTorso));
    r.add(1, leaf(Leaf::TookDamage, 5, kTorso));
    r.add(1, leaf(Leaf::DepleteMustard, 5));
    r.end();
    CHECK(r.on(1).empty());  // not before all of them are there
    r.publish();

    const std::span<const Hit> hits = r.on(1);
    REQUIRE(hits.size() == 16);
    CHECK_EQ(r.on(2).size(), size_t(4));
    CHECK(r.on(3).empty());
    int strokes = 1;
    for (size_t i = 1; i < hits.size(); i++) {
        const bool goes_on = hits[i].stroke == hits[i - 1].stroke;
        strokes += !goes_on;
        CHECK(!goes_on || (hits[i].link == hits[i - 1].link && hits[i].blow == hits[i - 1].blow));
        CHECK_EQ(goes_on, i % 4 != 0 && i != 13);
    }
    CHECK_EQ(strokes, 5);
    CHECK(r.on(2)[0].stroke != hits[0].stroke);
    CHECK(hits[1].leaf == Leaf::DepleteMustard && hits[1].link == kTorso);  // of the body: the link that was hit
    CHECK_EQ(hits[2].amount, 60.0f);
    CHECK_EQ(int(hits[11].mark.link), int(kHead));
}

TEST(Recorder_BlowsSayWhereTheyGo) {
    Recorder r;
    const auto last = [&] {
        r.end();
        r.publish();
        const std::span<const Hit> hits = r.on(1);
        CHECK(!hits.empty());
        return hits.empty() ? Hit{} : hits.back();
    };
    // A fist: nobody is the attacker in the numbers of the game, and it has no direction.
    r.begin(1, {Blow::Blunt, kHead, weapon(3), 12, {0, 0, -4}});
    r.add(1, leaf(Leaf::TookDamage, 9, kHead));
    Hit h = last();
    CHECK(near(normalized(h.direction), {0, 0, -1}));
    CHECK(h.weapon == weapon(3) && h.strength == 12 && h.blow == Blow::Blunt && h.amount == 9);
    CHECK(near(h.way, {0, 0, -4}));
    // The game says where a club goes: that counts. Its own way is known all the same.
    r.begin(1, {Blow::Blunt, kHead, weapon(4), 30, {0, 0, -4}});
    Hit club = leaf(Leaf::TookDamage, 20, kHead);
    club.direction = {3, 0, 0};
    r.add(1, club);
    h = last();
    CHECK(near(h.direction, {3, 0, 0}) && h.weapon == weapon(4) && h.strength == 30 && near(h.way, {0, 0, -4}));
    // A blade in all its functions, also when it rests: then into the skin.
    for (Blow blow : {Blow::BladeIn, Blow::BladeCuts, Blow::BladeOut})
        for (Vec3 way : {Vec3{}, Vec3{std::nanf(""), 0, 0}}) {
            r.begin(1, {blow, kTorso, weapon(5), 1, way, weapon(6)});
            r.add(1, leaf(blow == Blow::BladeOut ? Leaf::AddBleeding : Leaf::TookDamage, 3));
            r.add(1, leaf(Leaf::DepleteMustard, 3));
            h = last();
            CHECK(near(h.direction, {0, 0, -1}) && h.weapon == weapon(5) && h.blade == weapon(6) && h.blow == blow && h.link == kTorso && near(h.way, {}));
            CHECK(near(r.on(1)[0].direction, h.direction) && r.on(1)[0].stroke == h.stroke);  // one place for the whole stroke
            // High up in his chest it severs his neck.
            r.begin(1, {blow, kTorso, weapon(5), 1, way, weapon(6)});
            r.add(1, leaf(Leaf::PartiallySever, 0.1f, kHead));
            h = last();
            CHECK(h.link == kHead && h.into == kTorso && h.blade == weapon(6));
        }
    // Bullets have their own.
    r.begin(1, {Blow::Bullet, kTorso, nullptr, 0, {1, 0, 0}});
    r.add(1, leaf(Leaf::TookDamage, 3, kTorso));
    h = last();
    CHECK(near(h.direction, {}) && near(h.way, {1, 0, 0}));
}

/// The game says where a blade is when it comes out. That is metres away when he who holds it, or he in whom it is, has been put somewhere else meanwhile.
TEST(Recorder_ABladeComesOutOfHim) {
    Recorder r;
    const Vec3 wound{0.05f, 0.1f, 0.14f}, nowhere{std::nanf(""), 0, 0};
    const auto pulled = [&](Vec3 tip, Vec3 went_in, Blow blow = Blow::BladeOut) {
        r.begin(1, {blow, kTorso, weapon(5), 1, {1, 0, 0}, weapon(6), went_in});
        Hit h = leaf(Leaf::AddBleeding, 3);
        h.at = tip;
        r.add(1, h);
        h.leaf = Leaf::TookDamage, h.link = kTorso;
        r.add(1, h);
        r.end();
        r.publish();
        const std::span<const Hit> hits = r.on(1);
        CHECK_EQ(hits.size(), size_t(2));
        CHECK(hits.size() == 2 && near(hits[0].at, hits[1].at) && hits[0].amount == 3);
        return hits.empty() ? Vec3{9, 9, 9} : hits[0].at;
    };
    // Mostly the tip is right in front of him, after a quick pull a hand's breadth away: that is where the game has it, for whoever plays alone too.
    for (Vec3 tip : {Vec3{0.05f, 0.1f, 0.16f}, Vec3{0, 0.1f, 0.4f}, Vec3{-0.3f, -0.3f, 0}}) CHECK(near(pulled(tip, wound), tip));
    for (Vec3 tip : {Vec3{-3.8f, 0.4f, 9}, Vec3{0, 1.4f, 0}, Vec3{0, 0, -300}, nowhere}) {
        CHECK(near(pulled(tip, wound), wound));
        // Nobody knows where it had gone in: in the middle of him.
        for (Vec3 unknown : {Vec3{}, Vec3{0, 40, 0}, nowhere}) CHECK(near(pulled(tip, unknown), {}));
    }
    // Only then. What else is far away from him is a mistake, and combat says so (combat/limits.hpp).
    CHECK(near(pulled({0, 1.4f, 0}, wound, Blow::BladeCuts), {0, 1.4f, 0}));
}

TEST(Recorder_BlastsAreNoHits) {
    Recorder r;
    // ForceExplosion.Explode goes straight to the leaves.
    r.add(1, leaf(Leaf::DepleteMustard, 10));
    r.add(1, leaf(Leaf::DamageIntegrity, 5, kHead));
    // One beside somebody who is being hit is no hit either.
    r.begin(2, {Blow::Bullet, kHead, nullptr, 0, {}});
    r.add(1, leaf(Leaf::DamageIntegrity, 5, kHead));
    r.add(2, leaf(Leaf::DamageIntegrity, 5, kHead));
    r.end();
    r.add(2, leaf(Leaf::DamageIntegrity, 50, kTorso));
    // The function throws: nobody closes the stroke. The next one begins anew, and at the end of the frame it is over.
    r.begin(3, {Blow::Blunt, kHead, weapon(1), 5, {}});
    r.begin(2, {Blow::Blunt, kTorso, weapon(2), 6, {}});
    r.add(3, leaf(Leaf::TookDamage, 5, kHead));
    r.add(2, leaf(Leaf::TookDamage, 5, kTorso));
    r.publish();
    r.add(2, leaf(Leaf::DamageIntegrity, 50, kTorso));
    CHECK(r.on(1).empty() && r.on(3).empty());
    REQUIRE(r.on(2).size() == 2);
    CHECK(r.on(2)[1].weapon == weapon(2) && r.on(2)[0].weapon == nullptr);
    r.publish();
    CHECK(r.on(2).empty());
    int struck = 0;
    r.each([&](u32, std::span<const Hit>) { struck++; });
    CHECK_EQ(struck, 0);
}

TEST(Recorder_NothingIsLostAndNothingComesTwice) {
    Recorder r;
    Random random{4};
    size_t given = 0, read = 0;
    for (int frame = 0; frame < 3000; frame++) {
        for (int part = 0; part < 2; part++) {
            // Before `late`, and after it: what comes then is for the next one.
            for (int i = random.below(4); i > 0; i--, given += 4) bullet(r, 1 + u32(random.below(5)), random.below(kLinks), 10);
            if (part == 0) {
                r.publish();
                r.each([&](u32 puppet, std::span<const Hit> hits) {
                    CHECK(!hits.empty() && hits.data() == r.on(puppet).data());
                    read += hits.size();
                });
            }
        }
    }
    r.publish();
    r.each([&](u32, std::span<const Hit> hits) { read += hits.size(); });
    CHECK_EQ(given, read);
    // What is no number stays outside, alone.
    for (int bad = 0; bad < 3; bad++) {
        r.begin(1, {Blow::Blunt, kHead, weapon(1), bad == 0 ? INFINITY : 1, {0, 0, 1}});
        Hit h = leaf(Leaf::TookDamage, bad == 1 ? std::nanf("") : 1.0f, bad == 2 ? 4 : int(kHead));
        r.add(1, h);
        r.end();
    }
    bullet(r, 1, kHead, 5);
    r.publish();
    CHECK_EQ(r.on(1).size(), size_t(4));
}

}  // namespace coop::puppet
