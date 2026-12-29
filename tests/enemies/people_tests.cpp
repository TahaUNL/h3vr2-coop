// The people one can talk to: every machine has made them by itself, and all of them are one person. Which rules break it when they are missing: mutants.ps1.
#include <cmath>
#include <deque>

#include "model.hpp"

using namespace enemies_test;

namespace {

constexpr double kDelays[] = {0.0025, 0.02, 0.06, 0.12};

/// The hub, or a level: nobody but people. The first ones stay dead, and the last ones come out of their tubes again.
struct Street {
    Model model;
    /// Where the torso of the first one was at the host's.
    std::deque<std::pair<double, Vec3>> track;

    explicit Street(int guests, double delay = 0.0025, bool hub = true, int others = 0, int merchants = 0) : model(plan(guests, delay, hub, others, merchants)) {
        model.run(2, false);
        for (auto& m : model.machines) REQUIRE(m->shown.size() == model.scene.places.size());
    }
    static Plan plan(int guests, double delay, bool hub, int others, int merchants) {
        Plan p;
        p.seed = 5;
        p.clients = guests, p.sosigs = others, p.bots = others;
        p.people = 6, p.come_back = hub ? 2 : 0, p.hub = hub, p.merchants = merchants;
        p.quality = {delay, delay * 0.3, 0, 0};
        p.come_and_go = p.worlds = false;
        return p;
    }
    Sosig& he(int i) { return *model.scene.places[size_t(i)].he; }
    Machine& guest(int i) { return *model.machines[size_t(i)]; }
    CopyPlace& place(int g, int i) { return *guest(g).people.places[size_t(i)]; }
    Copy& copy(int g, int i) { return *place(g, i).he; }
    ShownCopy* picture(int g, const Sosig& s) {
        const auto it = guest(g).shown.find(s.entity);
        return it == guest(g).shown.end() ? nullptr : static_cast<ShownCopy*>(it->second);
    }
    void knock_down(Sosig& s, double seconds, Vec3 push = {}) {
        s.body = Body::KnockedDown;
        s.up_at = model.now + seconds;
        for (Vec3& v : s.loose) v = push;
    }
    void frame(int i = 0) {
        model.frame();
        track.push_back({model.now, he(i).links[puppet::kTorso].p});
        if (track.size() > 200) track.pop_front();
    }
    void run(double seconds) {
        for (int i = 0; i < int(seconds * kSecond); i++) frame();
    }
    /// How far the copy is from every place where the host's has been lately.
    float beside_the_track(const Copy& c) const {
        float least = 1e9f;
        for (const auto& [t, at] : track) least = std::min(least, distance(at, c.links[puppet::kTorso].p));
        return least;
    }
    void hit(Sosig& s, PeerId by, float mustard = 5) {
        Hit h;
        h.link = puppet::kTorso, h.mustard = mustard, h.bleeding = 3;
        h.marks.push_back(random_mark(model.random, puppet::kTorso));
        const Body before = s.body;
        model.scene.hit(s, h, by);
        if (s.body == Body::KnockedDown) s.body = before;  // this one is not to fall by chance
    }
    void grab(int g, int hand, Sosig& s, int piece) {
        guest(g).eyes.p = s.links[puppet::kHead].p + Vec3{0.5f, 0, 0};
        guest(g).hand[hand] = {s.entity, piece, model.now};
    }
};

}  // namespace

TEST(People_WhileTheyStandNothingIsSaid) {
    Street street(2);
    const auto poses = [&] { return street.model.host_registry->stats().values; };
    const auto words = [&] { return street.guest(0).registry->stats().operations + street.guest(1).registry->stats().operations; };
    const u64 poses_before = poses(), words_before = words();
    street.model.run(600, false);
    CHECK_EQ(poses(), poses_before);
    CHECK_EQ(words(), words_before);
    for (int g = 0; g < 2; g++)
        for (int i = 0; i < 6; i++) {
            const Copy& c = street.copy(g, i);
            CHECK_MSG(c.taken_over == 0 && !c.touched && c.lent, "guest %d, person %d: taken over %d times", g, i, c.taken_over);
        }
}

TEST(People_OneWhoFallsLiesAndGetsUpLikeTheHosts) {
    for (int guests = 1; guests <= 3; guests++)
        for (const double delay : kDelays) {
            Street street(guests, delay);
            Sosig& s = street.he(0);
            const auto fall = [&](Vec3 push, int time) {
                street.knock_down(s, 1.5, push);
                street.track.clear();
                bool led[3] = {};
                for (int i = 0; i < int(2.5 * kSecond); i++) {
                    street.frame();
                    for (int g = 0; g < guests; g++) {
                        const Copy& c = street.copy(g, 0);
                        led[g] |= c.rails;
                        // He may be a moment behind, but he is never where the host's has not been in this fall.
                        if (c.rails) CHECK_MSG(street.beside_the_track(c) < 0.05f, "%g ms, guest %d, time %d: %g m beside his way", delay * 1000, g, time, double(street.beside_the_track(c)));
                    }
                }
                for (int g = 0; g < guests; g++) {
                    const Copy& c = street.copy(g, 0);
                    CHECK(led[g] && !c.rails && c.body == Body::InControl);
                    CHECK_MSG(c.taken_over == time && c.let_go == time && c.falls == time, "%g ms, guest %d: %d times taken over, %d let go, %d falls, and it was number %d",
                              delay * 1000, g, c.taken_over, c.let_go, c.falls, time);
                }
            };
            fall({2, 1, 0}, 1);
            fall({0, 0, -3}, 2);  // before he is at home again
            street.run(4);
            fall({-2, 2, 0}, 3);
            street.run(8);
            for (int g = 0; g < guests; g++) CHECK(distance(street.copy(g, 0).links[puppet::kTorso].p, s.links[puppet::kTorso].p) < 0.01f);
            street.model.settle_and_compare();
        }
}

TEST(People_WhoIsFarAwayFallsAtOnceToo) {
    int least = 100;
    for (int time = 0; time < 5; time++) {
        Street street(1);
        street.guest(0).eyes.p = {90, 1.6f, 0};
        street.model.run(1 + time * 0.01, false);
        street.knock_down(street.he(0), 2, {2, 1, 0});
        int frames = 0;
        while (!street.copy(0, 0).rails && frames < 100) street.frame(), frames++;
        CHECK_MSG(frames < 15, "%d frames", frames);
        least = std::min(least, frames);
    }
    CHECK_MSG(least < 9, "never sooner than after %d frames", least);
}

TEST(People_TheFirstWordOfAFallIsLost) {
    for (int lost = 1; lost < 8; lost++) {
        Street street(2, 0.02);
        street.knock_down(street.he(0), 2, {2, 1, 0});
        street.track.clear();
        street.model.air.quality.loss = 1;
        for (int i = 0; i < lost; i++) street.frame();
        street.model.air.quality.loss = 0;
        for (int i = 0; i < 100; i++) {
            street.frame();
            for (int g = 0; g < 2; g++)
                if (street.copy(g, 0).rails) CHECK(street.beside_the_track(street.copy(g, 0)) < 0.05f);
        }
        for (int g = 0; g < 2; g++) CHECK(street.copy(g, 0).rails && street.copy(g, 0).taken_over == 1);
        street.run(3);
        for (int g = 0; g < 2; g++) CHECK(!street.copy(g, 0).rails && street.copy(g, 0).let_go == 1);
    }
}

/// Hit on the head he stays on his feet, and staggers about by chance: nobody else could know where.
TEST(People_OneWhoIsDazedStaggersTheSameWay) {
    Street street(2, 0.02);
    Sosig& s = street.he(1);
    s.dazed = true, s.clear_at = street.model.now + 1.5;
    street.model.run(1.2, false);
    for (int g = 0; g < 2; g++) {
        const Copy& c = street.copy(g, 1);
        CHECK(c.rails && c.falls == 0 && c.body == Body::InControl);
        CHECK(distance(c.links[puppet::kTorso].p, s.links[puppet::kTorso].p) < 0.2f);
    }
    street.model.run(3, false);
    for (int g = 0; g < 2; g++) CHECK(!street.copy(g, 1).rails && street.copy(g, 1).taken_over == 1 && street.copy(g, 1).let_go == 1);
    street.model.settle_and_compare();
}

/// Knocked down and dazed at once, by a stun grenade: he gets up and staggers about. In the game he can be talked to as soon as he stands, dazed or not.
TEST(People_OneWhoHasFallenAndStaggersStands) {
    for (const double delay : kDelays) {
        Street street(2, delay);
        Sosig& s = street.he(1);
        street.knock_down(s, 1, {1, 1, 0});
        s.dazed = true, s.clear_at = street.model.now + 6;
        while (s.body == Body::KnockedDown) street.model.frame();
        // It takes him a moment to get up.
        street.model.run(1, false);
        for (int g = 0; g < 2; g++) CHECK_MSG(street.copy(g, 1).body == Body::KnockedDown, "%g ms, guest %d: he stands sooner than alone", delay * 1000, g);
        street.model.run(0.7, false);
        for (int g = 0; g < 2; g++) {
            const Copy& c = street.copy(g, 1);
            CHECK_MSG(c.rails && c.body == Body::InControl, "%g ms, guest %d: he counts as somebody who lies there", delay * 1000, g);
            CHECK(distance(c.links[puppet::kTorso].p, s.links[puppet::kTorso].p) < 0.4f);
        }
        // Struck again he falls again.
        street.knock_down(s, 0.5);
        street.model.run(0.4, false);
        for (int g = 0; g < 2; g++) CHECK(street.copy(g, 1).body == Body::KnockedDown && street.copy(g, 1).falls == 2);
        street.model.run(6, false);
        for (int g = 0; g < 2; g++) CHECK(!street.copy(g, 1).rails && street.copy(g, 1).body == Body::InControl && street.copy(g, 1).let_go == 1);
        street.model.settle_and_compare();
    }
}

TEST(People_HeDoesNotGetUpInSomebodysHand) {
    Street street(2, 0.02);
    Sosig& s = street.he(0);
    street.knock_down(s, 1);
    street.model.run(0.3, false);
    Machine& m = street.guest(0);
    const Vec3 at = s.links[puppet::kTorso].p;
    m.eyes.p = at + Vec3{0.5f, 0, 0};
    m.body[1] = {s.entity, puppet::kTorso, {at + Vec3{1, 0.5f, 0}, {}}};
    street.model.run(3, false);
    CHECK(s.body == Body::KnockedDown && s.gripped != 0);
    for (int g = 0; g < 2; g++) CHECK_MSG(distance(street.copy(g, 0).links[puppet::kTorso].p, at + Vec3{1, 0.5f, 0}) < 0.02f, "guest %d does not see where he is dragged", g);
    m.body[1] = {};
    street.model.run(1, false);
    CHECK(s.body == Body::InControl && !street.copy(0, 0).rails && !street.copy(1, 0).rails);
    street.model.settle_and_compare();
}

/// The first one is a merchant. A guest has him between two hands with Muscle Meat, and then at the muzzle of the gun that removes enemies. The second one is nobody in particular.
TEST(People_AGuestNeitherTearsAMerchantNorTakesHimAway) {
    Street street(1, 0.02, false, 0, 1);
    Machine& m = street.guest(0);
    for (const int who : {0, 1}) {
        Sosig& s = street.he(who);
        CHECK_EQ(street.model.host->is_merchant(s.entity), who == 0);
        street.knock_down(s, 1e9);
        s.strain = 400;
        m.eyes.p = s.links[puppet::kTorso].p + Vec3{0.5f, 0, 0};
        m.body[0] = {s.entity, puppet::kLowerLegs, s.links[puppet::kLowerLegs], true};
        m.body[1] = {s.entity, puppet::kTorso, s.links[puppet::kTorso], true};
        street.model.run(1.5, false);
        CHECK_MSG(who ? s.cut != 0 : s.cut == 0 && s.gripped != 0, "person %d: cut %d, gripped %d", who, int(s.cut), int(s.gripped));
        m.body[0] = m.body[1] = {};
        street.model.run(0.3, false);
        Order away;
        away.what = Order::What::Remove;
        std::vector<u8> bytes;
        const auto taken_away = [&] {
            const int before = street.model.host_side.orders;
            CHECK(m.registry->send_event(s.entity, kOrder, pack(bytes, away), rep::Audience::host(), rep::Delivery::Ordered));
            street.model.run(0.3, false);
            return street.model.host_side.orders - before;
        };
        CHECK_EQ(taken_away(), who);
        if (who) continue;
        street.hit(s, 0, 1000);  // the host has killed him: as every other body from now on
        street.model.run(0.3, false);
        CHECK_EQ(taken_away(), 1);
    }
}

TEST(People_OneHatAndTwoHands) {
    for (const double delay : kDelays) {
        Street street(2, delay);
        Sosig& s = street.he(1);
        street.grab(0, 1, s, 1), street.grab(1, 0, s, 1);
        street.model.run(1.5, false);
        const size_t got[] = {street.guest(0).got.size(), street.guest(1).got.size()};
        CHECK_MSG(got[0] + got[1] == 1, "%zu and %zu hats", got[0], got[1]);
        CHECK_EQ(street.guest(0).opened + street.guest(1).opened, 1);
        for (int g = 0; g < 2; g++) CHECK_EQ(street.copy(g, 1).worn, 5u);
        // Off the first one the game lets nobody take anything.
        street.grab(0, 1, street.he(0), 1);
        street.model.run(1.5, false);
        CHECK(street.he(0).clothes[1].worn && street.copy(0, 0).worn == 7);
        street.model.settle_and_compare();
    }
}

/// What falls off him when his head bursts falls once, and there is not another one on his copies.
TEST(People_HisHeadBurstsWithTheHatOnIt) {
    Street street(2, 0.02);
    Sosig& s = street.he(1);
    street.model.scene.explode_link(s, puppet::kHead, 50, 1);
    street.model.run(1.5, false);
    for (int g = 0; g < 2; g++) {
        const Copy& c = street.copy(g, 1);
        CHECK(c.burst == 1 << puppet::kHead && c.worn == 1 && c.body == Body::Dead && c.rails);
    }
    CHECK(s.clothes[1].object->entity != kNoEntity && s.clothes[2].object->entity != kNoEntity);
    CHECK_EQ(s.counted[1], 1);
    CHECK_EQ(s.counted[2], 0);
    street.model.settle_and_compare();
}

/// He comes out of his tube again while he still lies there.
TEST(People_ADeadQuestGiverBesideTheNewOne) {
    Street street(2, 0.02);
    Sosig& old = street.he(5);
    street.model.scene.die(old, 2);
    street.model.run(3, false);
    Sosig& fresh = street.he(5);
    REQUIRE(&fresh != &old && fresh.entity != kNoEntity);
    for (int g = 0; g < 2; g++) {
        ShownCopy *dead = street.picture(g, old), *alive = street.picture(g, fresh);
        REQUIRE(dead && alive && dead->copy != alive->copy);
        CHECK(dead->copy->body == Body::Dead && dead->copy->rails && alive->copy->body == Body::InControl && !alive->copy->rails);
        CHECK(alive->copy == street.place(g, 5).he.get());
    }
    // The game of who comes now has made only the new one, and it is not the one who dies. The dead one he sees like an enemy.
    street.model.join();
    street.model.run(3, false);
    REQUIRE(!old.destroyed);
    const auto corpse = street.guest(2).shown.find(old.entity);
    REQUIRE_MSG(corpse != street.guest(2).shown.end(), "who comes later does not see the dead one");
    CHECK(corpse->second->visible && corpse->second->state == Body::Dead && !corpse->second->dead_loud);
    CHECK(street.picture(2, fresh) != nullptr);
    CHECK(street.copy(2, 5).body == Body::InControl && street.copy(2, 5).taken_over == 0);
    CHECK_MSG(street.place(2, 5).made == 1, "his own one has died for the dead one, and another one had to come");
    street.model.run(12, false);
    CHECK(old.destroyed);
    for (int g = 0; g < 3; g++) CHECK(street.place(g, 5).whole() || street.copy(g, 5).lent);
    street.model.settle_and_compare();
}

/// In each moment of what happens to them somebody comes who has made them all alive and whole.
TEST(People_WhoComesLateSeesThemAsTheyAre) {
    for (int moment = 0; moment < 14; moment++) {
        Street street(1, 0.02);
        Scene& scene = street.model.scene;
        Sosig &falls = street.he(0), &robbed = street.he(1), &dies = street.he(2), &back = street.he(4);
        for (int step = 0; step <= 14; step++) {
            if (step == moment) street.model.join();
            if (step == 1) street.knock_down(falls, 1.4, {2, 1, 0});
            if (step == 2) street.grab(0, 0, robbed, 1);
            if (step == 3) street.hit(robbed, 1), scene.die(dies, 1), scene.die(back, 1);
            if (step == 6) scene.sever_link(back, puppet::kUpperLegs, 1);
            if (step == 8) scene.destroy(dies);  // into the pit with him
            street.model.run(0.25, false);
        }
        street.model.run(4, false);
        REQUIRE(street.model.machines.size() == 2);
        for (int g = 0; g < 2; g++) {
            CHECK_MSG(!street.copy(g, 2).exists, "moment %d, guest %d: one who is gone stands there", moment, g);
            CHECK_MSG(street.copy(g, 1).worn == 5, "moment %d, guest %d: he wears %x", moment, g, street.copy(g, 1).worn);
            CHECK_MSG(!street.copy(g, 0).rails && street.copy(g, 3).taken_over == 0, "moment %d, guest %d", moment, g);
            CHECK_EQ(street.guest(g).failures, 0);
        }
        street.model.settle_and_compare();
    }
}

/// Before the host opens his game somebody has been robbed, and somebody is dead and gone.
TEST(People_WhatHasHappenedBeforeAnybodyWasThere) {
    Street street(0);
    Model& model = street.model;
    model.open_world();
    Sosig &robbed = street.he(1), &gone = street.he(2);
    robbed.clothes.erase(robbed.clothes.begin() + 1), robbed.info.clothes.erase(robbed.info.clothes.begin() + 1);
    model.scene.destroy(gone);
    model.run(1, false);
    model.join(), model.join();
    model.run(3, false);
    for (int g = 0; g < 2; g++) {
        CHECK_MSG(street.copy(g, 1).worn == 5, "guest %d: he wears %x", g, street.copy(g, 1).worn);
        CHECK_MSG(!street.copy(g, 2).exists, "guest %d: he is there again", g);
        for (int i : {0, 3, 4, 5}) CHECK(street.copy(g, i).lent && street.copy(g, i).worn == 7 && street.copy(g, i).taken_over == 0);
    }
    // Nothing of this is anybody's kill.
    for (auto& m : model.machines) CHECK(m->deaths.empty());
}

/// The gun that removes enemies, or a pit: he is gone for all, and nobody has killed him.
TEST(People_TakenAwayWithoutADeath) {
    Street street(2, 0.02);
    Sosig& s = street.he(3);
    const EntityId entity = s.entity;
    street.model.scene.destroy(s);
    street.model.run(2, false);
    street.model.join();
    street.model.run(3, false);
    for (int g = 0; g < 3; g++) CHECK_MSG(!street.copy(g, 3).exists, "guest %d still has him", g);
    CHECK_MSG(street.model.bursts_seen == 0, "he has burst for the guests, and at the host's he has only gone");
    for (int p = 0; p < rep::kMaxPeers; p++) CHECK_EQ(s.counted[p], 0);
    CHECK(street.model.host_registry->find(entity) != nullptr);
}

/// In a level somebody is dead and gone: before the host opens his game, or while his feature is off for a moment.
TEST(People_DeadAndGoneInALevel) {
    for (const bool before : {true, false}) {
        Street street(before ? 0 : 1, 0.02, false);
        Model& model = street.model;
        if (before) model.open_world();
        Sosig &dead = street.he(1), &left = street.he(2);
        left.ground = true;  // freed, and he has gone home
        model.scene.destroy(dead), model.scene.destroy(left);
        model.run(1, false);
        if (!before) {
            model.host->begin_again();
            model.by_entity.clear();
            for (auto& s : model.scene.sosigs) s->entity = kNoEntity;
            model.run(1, false);
        }
        model.join();
        model.run(3, false);
        for (size_t g = 0; g < model.machines.size(); g++) CHECK_MSG(!street.copy(int(g), 1).exists, "%s: guest %zu finds him alive in his cell", before ? "before" : "off and on", g);
        CHECK_MSG(street.place(int(model.machines.size()) - 1, 2).whole(), "whoever has left at the host's goes home by himself in every other game");
    }
}

/// Freed in a level each of them goes to the grinder on his own machine, one a little earlier than the other.
TEST(People_ThroughTheGrinder) {
    for (const bool hosts_first : {false, true}) {
        Street street(2, 0.02, false);
        Sosig& s = street.he(0);
        const auto here = [&](int g) { street.copy(g, 0).exists = false; };
        const auto there = [&] { s.ground = true, street.model.run(0.5, false), street.model.scene.destroy(s); };
        if (hosts_first) there();
        else here(0), here(1);
        street.model.run(1, false);
        for (int g = 0; g < 2; g++) {
            CHECK_MSG(street.picture(g, s) == nullptr, "guest %d still shows him", g);
            if (hosts_first) CHECK_MSG(street.copy(g, 0).exists && !street.copy(g, 0).lent && !street.copy(g, 0).rails, "he is his own for the rest of the way");
        }
        if (!hosts_first) there();
        street.model.run(1, false);
        CHECK(street.model.host_registry->find(s.entity) == nullptr);
        // Who comes now meets his own one, locked up as the level has made him.
        street.model.join();
        street.model.run(3, false);
        CHECK(street.copy(2, 0).exists && !street.copy(2, 0).lent);
        for (auto& m : street.model.machines) CHECK_EQ(m->failures, 0);
    }
}

/// The host has not found one of them, and a guest not another one.
TEST(People_WhomOnlyOneHasFound) {
    Street street(0);
    Model& model = street.model;
    model.open_world();
    // As if he had never been made there.
    std::erase_if(model.scene.sosigs, [&](const auto& s) { return s.get() == model.scene.places[0].he; });
    model.scene.places[0].he = nullptr;
    model.join(), model.join();
    street.guest(1).people.not_found = {model.scene.places[1].like.seed};
    model.run(3, false);
    CHECK(street.place(0, 0).whole() && street.guest(0).shown.size() == 5);
    CHECK(street.guest(1).people.places.size() == 5 && street.guest(1).shown.size() == 4);
    model.scene.die(street.he(1), 2);
    // His own costs him what it costs alone.
    Copy& own = street.copy(0, 0);
    own.body = Body::Dead;
    model.run(3, false);
    CHECK_EQ(street.he(1).counted[2], 1);  // score and statistics do not ask whether he has seen him
    CHECK(own.exists && own.body == Body::Dead && !own.rails);
    CHECK(street.copy(1, 0).body == Body::InControl);
    street.guest(0).session_over();
    CHECK_MSG(street.guest(0).people.exchanged == 1 && street.copy(0, 1).body == Body::InControl, "%d were exchanged", street.guest(0).people.exchanged);
    CHECK_MSG(&street.copy(0, 0) == &own && own.body == Body::Dead, "the session has given him back whom he has killed alone");
}

/// The feature was off at the host's, and meanwhile a guest has hurt what were his own people then.
TEST(People_HurtWhileNobodyWasTold) {
    Street street(2, 0.02);
    Model& model = street.model;
    model.scene.destroy(street.he(3));
    model.run(1, false);
    model.host->begin_again();
    model.by_entity.clear();
    for (auto& s : model.scene.sosigs) s->entity = kNoEntity;
    // It takes a moment to arrive, and in this moment he belongs to nobody.
    for (int i = 0; i < 40 && street.copy(0, 0).lent; i++) model.frame();
    REQUIRE(!street.copy(0, 0).lent);
    street.copy(0, 0).worn = 1;
    street.copy(0, 1).body = Body::Dead;
    model.run(3, false);
    for (int i : {0, 1}) CHECK_MSG(street.copy(0, i).worn == 7 && street.copy(0, i).body == Body::InControl && street.copy(0, i).serial == 2, "person %d is not the host's", i);
    CHECK(street.copy(0, 2).serial == 1 && !street.copy(0, 3).exists && !street.copy(1, 3).exists);
    for (int i : {2, 4, 5}) CHECK_MSG(street.copy(0, i).taken_over == 0 && !street.copy(0, i).touched, "person %d has only stood there", i);
    street.model.settle_and_compare();
}

TEST(People_TheHubTellsOfNobodyElse) {
    Street street(1, 0.0025, true, 3);
    for (auto& s : street.model.scene.sosigs) CHECK_MSG(s->person == (s->entity != kNoEntity), "sosig %d", s->serial);
    for (auto& b : street.model.scene.bots) CHECK(b->entity == kNoEntity);
    CHECK_EQ(street.guest(0).shown.size(), size_t(6));
}

/// His bullet is not my copy's business but in the moment when it hits: he flinches at once, and not once more when it is told. Those of others make him flinch too.
TEST(People_AWoundOfAnotherIsFelt) {
    Street street(2, 0.02);
    street.hit(street.he(0), rep::kHost);
    street.model.run(1, false);
    for (int g = 0; g < 2; g++) CHECK_EQ(street.copy(g, 0).flinches, 1);
    street.model.join();
    street.model.run(3, false);
    CHECK_MSG(street.copy(2, 0).flinches == 0 && street.copy(2, 0).paint.size() == 1, "of a wound that is old nobody flinches");
}

// ---- the end

namespace {

/// What happens to them, so many frames before the end.
void something_happens(Street& street, int what) {
    Scene& scene = street.model.scene;
    switch (what) {
        case 0: street.hit(street.he(1), 1); break;
        case 1: street.knock_down(street.he(1), 0.4, {2, 1, 0}); break;
        case 2: street.grab(0, 1, street.he(1), 1); break;
        case 3: scene.explode_link(street.he(1), puppet::kHead, 50, 1); break;
        case 4: scene.die(street.he(4), 1); break;
        case 5: scene.destroy(street.he(1)); break;
        case 6: street.he(1).dazed = true, street.he(1).clear_at = street.model.now + 0.4; break;
    }
}
constexpr int kThings = 7;

}  // namespace

/// The session ends, or the connection is lost, in every frame around what happens to them. In that very moment he has his own people, alive, whole and dressed, and
/// nobody was exchanged to whom nothing had happened.
TEST(People_TheEndInTheHub) {
    int exchanged = 0;
    for (int what = 0; what < kThings; what++)
        for (int after = 0; after < 70; after += after < 20 ? 1 : 5) {
            Street street(2, 0.02);
            something_happens(street, what);
            for (int i = 0; i < after; i++) street.model.frame();
            Machine& m = street.guest(0);
            m.session_over();
            for (int i = 0; i < 6; i++) {
                const CopyPlace& p = *m.people.places[size_t(i)];
                const bool in_the_tube = p.again_at >= 0;
                CHECK_MSG(p.whole() || (in_the_tube && !p.he), "thing %d, frame %d: person %d is not whole", what, after, i);
                CHECK_MSG(p.before.empty(), "thing %d, frame %d: a dead one still lies there", what, after);
                if (i != 1 && i != 4) CHECK_MSG(p.made == 1, "thing %d, frame %d: person %d was exchanged, and nothing had happened to him", what, after, i);
            }
            exchanged += m.people.exchanged;
        }
    CHECK(exchanged > 100);
}

/// In a level he is given back as he is: what he is worth to the save the door decides.
TEST(People_TheEndInALevel) {
    for (int what : {0, 1, 2, 3, 6})
        for (int after = 0; after < 70; after += 3) {
            Street street(2, 0.02, false);
            something_happens(street, what);
            for (int i = 0; i < after; i++) street.model.frame();
            Machine& m = street.guest(0);
            const Body before = street.copy(0, 1).body;
            m.session_over();
            CHECK_EQ(m.people.exchanged, 0);
            for (int i = 0; i < 6; i++) CHECK_MSG(!street.copy(0, i).rails && !street.copy(0, i).lent && street.copy(0, i).exists, "thing %d, frame %d: person %d", what, after, i);
            CHECK(street.copy(0, 1).body == before);
        }
}

/// The feature of the pictures goes off and on again, and that of the enemies fails while somebody lies dead: he is never there for a moment as nobody's picture, because
/// then his store would write into this save that its merchant has died.
TEST(People_ADeadOneIsNobodysForNoMoment) {
    for (const bool fails : {false, true}) {
        Street street(2, 0.02);
        street.model.scene.explode_link(street.he(1), puppet::kHead, 50, 2);
        street.he(1).despawn_at = 1e9;
        street.model.run(1, false);
        REQUIRE(street.copy(0, 1).body == Body::Dead && street.copy(0, 1).lent);
        Machine& m = street.guest(0);
        if (fails) {
            street.hit(street.he(1), 2);
            m.fail_next = 1;
        } else {
            m.switch_puppets(false);
            CHECK(street.place(0, 1).whole());
        }
        for (int i = 0; i < 30; i++) {
            street.model.frame();
            const Copy& c = street.copy(0, 1);
            CHECK_MSG(c.body != Body::Dead || c.lent, "frame %d: a dead one stands in his store", i);
        }
        if (fails) CHECK_EQ(m.failures, 1);
        else CHECK_EQ(m.failures, 0);
        m.switch_puppets(true);
        street.model.run(3, false);
        CHECK(street.copy(0, 1).body == Body::Dead && street.copy(0, 1).lent);
        street.model.settle_and_compare();
    }
}

// ---- where they look

TEST(People_LookTheSameWayEverywhere) {
    Gaze here, there;
    double sum = 0, squares = 0;
    int turns = 0, n = 0, far = 0;
    float before = 0;
    for (int seed = 1; seed <= 20; seed++)
        for (double t = 0; t < 600; t += 0.2, n++) {
            const float a = here.at(seed, t, 120);
            // Another machine asks at other times, and its clock is put right by some milliseconds now and then.
            const float b = there.at(seed, t, 120);
            CHECK(a == b);
            CHECK(std::fabs(a) <= 120);
            turns += a != before;
            before = a;
            sum += double(a), squares += double(a) * double(a);
            far += std::fabs(a) > 60;
        }
    const double mean = sum / n, spread = std::sqrt(squares / n - mean * mean), every = 20 * 600.0 / turns;
    std::printf("  they look %.1f degrees to one side on average, spread over %.0f, another way every %.1f s\n", mean, spread, every);
    CHECK_IN_RANGE(mean, -4.0, 4.0);
    CHECK_IN_RANGE(spread, 30.0, 45.0);  // of the game: 60 by a logarithm to the base of ten
    CHECK_IN_RANGE(every, 2.5, 3.5);
    CHECK(far > n / 50);
    // Not all of them the same way.
    CHECK(here.at(1, 100, 120) != here.at(2, 100, 120));
}

TEST(People_DoNotTurnBackWhenTheClockIsPutRight) {
    Gaze gaze;
    Random r(3);
    float before = gaze.at(7, 0, 120), before_that = before;
    int turns = 0;
    for (double t = 0; t < 300; t += 0.01) {
        const float now = gaze.at(7, t + r.d(-0.02, 0.02), 120);
        if (now == before) continue;
        CHECK_MSG(now != before_that, "he has looked back at %.2f s", t);
        before_that = before, before = now;
        turns++;
    }
    CHECK_IN_RANGE(turns, 60, 140);
    // Another world has another clock.
    const float again = gaze.at(7, 1, 120);
    Gaze fresh;
    CHECK_EQ(again, fresh.at(7, 1, 120));
}
