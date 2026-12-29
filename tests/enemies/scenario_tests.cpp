// Single stories that the model meets too seldom, or that need a closer look.
#include <limits>

#include "model.hpp"

using namespace enemies_test;

namespace {

/// One enemy, clients that see him, and nothing that happens by itself.
struct Story {
    Model model;
    explicit Story(int clients, int sosigs = 1, int bots = 0, u32 seed = 11) : model(plan(clients, sosigs, bots, seed)) {
        for (auto& s : model.scene.sosigs) s->nobody = false, s->body = Body::InControl;
        model.scene.frozen = true;
        model.run(3, false);
        for (auto& m : model.machines) REQUIRE(int(m->shown.size()) == sosigs);
    }
    static Plan plan(int clients, int sosigs, int bots, u32 seed) {
        Plan p;
        p.seed = seed;
        p.clients = clients, p.sosigs = sosigs, p.bots = bots;
        p.quality = {0.03, 0.0, 0, 0};
        p.come_and_go = p.worlds = false;
        return p;
    }
    Sosig& he() { return *model.scene.sosigs[0]; }
    Machine& client(int i) { return *model.machines[size_t(i)]; }
    Shown* seen_by(int i) {
        const auto it = client(i).shown.find(he().entity);
        return it == client(i).shown.end() ? nullptr : it->second;
    }
    /// A piece of clothes with these rules, on somebody who comes anew.
    Sosig& dressed(bool may_steal) {
        Sosig& s = model.scene.spawn_sosig();
        s.nobody = false;
        s.clothes.clear(), s.info.clothes.clear();
        Piece p;
        p.object = &model.scene.new_object();
        p.item = 300, p.link = 3, p.may_steal = may_steal;
        s.clothes.push_back(p);
        s.info.clothes.push_back(p.item);
        model.run(1, false);
        return s;
    }
    void grab(int who, Sosig& s) {
        Machine& m = client(who);
        m.eyes.p = s.links[puppet::kHead].p + Vec3{0.5f, 0, 0};
        m.hand[1] = {s.entity, 0, model.now};
    }
    /// He takes him by this link and wants it there.
    void hold(int who, int with, int link, Vec3 to, bool strong = false) {
        Machine& m = client(who);
        m.eyes.p = he().links[size_t(link)].p + Vec3{0.5f, 0, 0};
        m.body[with] = {he().entity, link, {to, {}}, strong};
    }
};

}  // namespace

TEST(Story_KilledAndGoneInTheSameFrame) {
    Story story(2);
    story.model.scene.explode_link(story.he(), puppet::kHead, 50, 1);  // by a hit of the first client
    story.model.scene.destroy(story.he());                             // and into the pit with him
    const EntityId who = story.he().entity;
    story.model.run(1, false);
    CHECK_EQ(story.he().counted[1], 1);
    CHECK_EQ(story.client(0).deaths[who], 1);
    CHECK_EQ(story.client(1).deaths[who], 1);
    CHECK_EQ(story.model.bursts_seen, 2);  // both have seen his head burst before he was gone
    CHECK(story.client(0).shown.empty() && story.client(1).shown.empty());
}

TEST(Story_KilledInTheLastFrameOfAWorld) {
    Story story(1);
    story.client(0).silent = true;  // his machine hangs for a moment: the kill and the new world arrive together
    story.model.scene.die(story.he(), 1);
    Sosig& he = story.he();
    story.model.frame();
    story.model.open_world();
    for (auto& s : story.model.scene.sosigs) s->nobody = false;
    story.model.run(0.2, false);
    story.client(0).silent = false;
    story.model.run(4, false);
    CHECK_EQ(he.counted[1], 1);
    CHECK_EQ(story.client(0).deaths[he.entity], 1);
    CHECK_EQ(story.client(0).without_body, 0);  // his picture stands there until its scene goes
}

TEST(Story_WhatHeWasIsKnownWithoutHisPicture) {
    // Score, statistics and quests go by his profile. Whoever dies while he is still being built has no body here.
    Story story(1, 1, 1);
    Machine& m = story.client(0);
    m.can_build = false;
    Sosig& s = story.model.scene.spawn_sosig();
    s.nobody = false;
    Bot& b = story.model.scene.spawn_bot();
    story.model.run(1, false);
    REQUIRE(m.shown.contains(s.entity) && m.bots.contains(b.entity));
    story.model.scene.die(s, 1);
    story.model.scene.destruct(b, 1);
    story.model.run(1, false);
    CHECK_EQ(m.without_body, 2);  // Machine::died() has compared what they were
    CHECK_EQ(s.counted[1], 1);
    CHECK_EQ(b.counted[1], 1);
}

TEST(Story_EveryDeathIsToldWhoeverDidIt) {
    // Not only my own: who gets the credit is decided by whoever hears of it.
    Story story(2, 4, 3);
    const PeerId by[] = {rep::kHost, 1, 2, kNoPeer};
    for (size_t i = 0; i < 4; i++) story.model.scene.die(*story.model.scene.sosigs[i], by[i]);
    for (size_t i = 0; i < 3; i++) story.model.scene.destruct(*story.model.scene.bots[i], by[i]);
    std::vector<EntityId> who;
    for (auto& s : story.model.scene.sosigs) who.push_back(s->entity);
    for (auto& b : story.model.scene.bots) who.push_back(b->entity);
    story.model.run(1, false);
    for (int i = 0; i < 2; i++)
        for (EntityId id : who) CHECK_EQ(story.client(i).deaths[id], 1);
}

TEST(Story_KillsOfSomebodyWhoHasLeftAreNobodys) {
    Story story(1);
    Sosig& he = story.he();
    he.fail_reads = 1 << 30;  // the host cannot look at him for a while
    story.model.frame();
    story.model.scene.die(he, 1);
    story.model.frame();
    story.model.leave(story.client(0));
    story.model.join();  // somebody else, with the same number
    story.model.run(3, false);
    he.fail_reads = 0;
    story.model.run(9, false);
    REQUIRE(story.seen_by(0));
    CHECK(story.seen_by(0)->state == Body::Dead);
    CHECK_EQ(he.counted[1], 0);
}

TEST(Story_OneBurstKillsOnceHoweverTheCallsAreNested) {
    Story story(3);
    Hit h;
    h.link = puppet::kHead;
    h.integrity = 500, h.mustard = 500, h.sever = 2, h.bleeding = 5;  // DamageIntegrity, DepleteMustard: each could kill
    story.model.scene.hit(story.he(), h, 2);
    story.model.run(1, false);
    const EntityId who = story.he().entity;
    for (int i = 0; i < 3; i++) {
        CHECK_EQ(story.client(i).deaths[who], 1);
        REQUIRE(story.seen_by(i));
        CHECK_EQ(story.seen_by(i)->bursts[puppet::kHead], 1);
    }
    CHECK_EQ(story.he().counted[1], 0);
    CHECK_EQ(story.he().counted[2], 1);
    CHECK_EQ(story.he().counted[3], 0);
}

TEST(Story_AStumpIsPaintedBeforeItIsOne) {
    // More wounds than a picture gets in one frame, and the one around the stump is the last of them. Shown::burst() looks
    // whether it is there.
    Story story(1);
    for (int i = 0; i < 40; i++) {
        Mark m;
        m.link = u8(i % 2 ? puppet::kTorso : puppet::kUpperLegs);
        m.at = {0.15f * std::sin(float(i)), -0.18f + 0.009f * float(i), 0.15f * std::cos(float(i))};
        m.radius = 0.02f, m.damage = 2;
        Hit h;
        h.link = m.link;
        h.marks.push_back(m);
        story.model.scene.hit(story.he(), h, 1);
    }
    story.model.scene.explode_link(story.he(), puppet::kHead, 50, 1);
    story.model.run(1, false);
    story.model.join();
    story.model.run(4, false);
    Shown* late = story.seen_by(1);
    REQUIRE(late && late->visible);
    CHECK(late->paint_on.size() > 30);
    CHECK_EQ(int(late->burst_links), 1 << puppet::kHead);
}

TEST(Story_WhoComesLateSeesItSilently) {
    Story story(1);
    Hit h;
    h.link = puppet::kUpperLegs;
    h.integrity = 30, h.bleeding = 10;
    for (int i = 0; i < 6; i++) h.marks.push_back(random_mark(story.model.random, h.link));
    story.model.scene.hit(story.he(), h, 1);
    story.model.scene.explode_link(story.he(), puppet::kHead, 50, 1);
    story.model.scene.sever_link(story.he(), puppet::kUpperLegs, 1);
    story.model.run(1, false);
    story.model.join();
    story.model.run(4, false);
    REQUIRE(story.model.machines.size() == 2);
    Shown* late = story.seen_by(1);
    REQUIRE(late && late->visible);
    CHECK(late->state == Body::Dead && !late->dead_loud);
    CHECK_EQ(late->loud_bursts, 0);
    CHECK_EQ(int(late->burst_links), 1 << puppet::kHead);
    CHECK(late->cut_joints >> puppet::kUpperLegs & 1);
    CHECK_EQ(late->paint_on.size(), size_t(7));  // six wounds and the stump
    CHECK_EQ(story.client(1).deaths[story.he().entity], 0);
    CHECK_EQ(story.he().counted[1], 1);
    CHECK_EQ(story.he().counted[2], 0);
}

TEST(Story_WhatIsLongPastMakesNoBang) {
    Story story(1);
    Machine& m = story.client(0);
    story.model.air.silence(1, m.silent = true);  // the headset is off
    story.model.run(1, false);
    story.model.scene.explode_link(story.he(), puppet::kHead, 50, kNoPeer);
    story.model.run(6, false);
    story.model.air.silence(1, m.silent = false);
    story.model.run(2, false);
    REQUIRE(story.seen_by(0));
    CHECK_EQ(int(story.seen_by(0)->burst_links), 1 << puppet::kHead);
    CHECK_EQ(story.seen_by(0)->loud_bursts, 0);
    CHECK_EQ(m.deaths[story.he().entity], 1);
}

TEST(Story_TwoHandsAtOneHelmet) {
    Story story(2);
    Sosig& s = story.dressed(true);
    REQUIRE(story.client(0).shown.contains(s.entity) && story.client(1).shown.contains(s.entity));
    story.grab(0, s), story.grab(1, s);
    story.model.run(1.5, false);
    const size_t got[] = {story.client(0).got.size(), story.client(1).got.size()};
    CHECK_MSG(got[0] + got[1] == 1, "%zu and %zu helmets", got[0], got[1]);
    CHECK_EQ(story.client(0).opened + story.client(1).opened, 1);
    CHECK(!s.clothes[0].worn);
    for (int i = 0; i < 2; i++) CHECK_EQ(story.client(i).shown[s.entity]->worn, 0u);
}

/// My player switches off the feature that makes the bodies, and on again: with a pause, and faster than anybody can look. Nothing is wrong with them, and he sees everybody as before.
TEST(Story_TheirBodiesAreSwitchedOffAndOnAgain) {
    for (const double pause : {0.0, 3.0}) {
        Story s(1, 2);
        Hit hit;
        hit.link = puppet::kTorso, hit.mustard = 5;
        hit.marks.push_back(random_mark(s.model.random, puppet::kTorso));
        s.model.scene.hit(s.he(), hit, rep::kHost);
        s.model.run(1, false);
        REQUIRE(s.seen_by(0) && s.seen_by(0)->visible && !s.seen_by(0)->paint_on.empty());
        const size_t marks = s.seen_by(0)->paint_on.size();
        s.client(0).switch_puppets(false);
        if (pause > 0) {
            s.model.run(pause, false);
            CHECK_MSG(s.client(0).shown.empty(), "%zu of them are still there", s.client(0).shown.size());
        }
        s.client(0).switch_puppets(true);
        s.model.run(2.5, false);
        CHECK_MSG(s.client(0).failures == 0, "%d errors are written down, and nothing is wrong", s.client(0).failures);
        REQUIRE(s.client(0).shown.size() == 2 && s.seen_by(0));
        CHECK(s.seen_by(0)->visible && s.seen_by(0)->paint_on.size() == marks);
        s.model.settle_and_compare();
    }
}

/// In the game one takes hold of an enemy, dead or alive, drags him along and throws him. For a guest the host does it.
TEST(Story_AGuestTakesHoldOfABody) {
    Story story(2);
    Sosig& s = story.he();
    s.body = Body::Dead;
    const Vec3 up = s.links[puppet::kTorso].p + Vec3{0.3f, 1, 0};
    story.hold(0, 1, puppet::kTorso, up);
    story.model.run(1, false);
    CHECK_EQ(int(s.gripped), 1 << puppet::kTorso);
    CHECK_EQ(s.grips, 1);
    CHECK_MSG(s.pulls > 50, "%d physics steps", s.pulls);
    CHECK_MSG(distance(s.links[puppet::kTorso].p, up) < 2e-3f, "it has not come along");
    REQUIRE(story.seen_by(1));
    CHECK_MSG(distance(story.seen_by(1)->links[puppet::kTorso].p, up) < 0.01f, "the other one sees it as well");
    // Another part with the same hand: he has let go of the first one.
    story.hold(0, 1, puppet::kHead, up + Vec3{0, 0.5f, 0});
    story.model.run(0.5, false);
    CHECK_EQ(int(s.gripped), 1 << puppet::kHead);
    story.client(0).body[1] = {};
    story.model.run(0.2, false);
    CHECK_EQ(int(s.gripped), 0);
    CHECK_IN_RANGE(double(s.thrown), 0.49, 0.51);
    // Who walks away from somebody who does not come along: the hand slips off. Not when it only swings quickly.
    s.stuck = true;
    story.hold(0, 0, puppet::kTorso, s.links[puppet::kTorso].p + Vec3{0.5f, 0, 0});
    story.model.run(0.5, false);
    CHECK_EQ(int(s.gripped), 1 << puppet::kTorso);
    const int opened = story.client(0).opened;
    story.client(0).body[0].to.p.x += 1.5f;
    story.model.run(0.15, false);
    story.client(0).body[0].to.p.x -= 1.5f;
    story.model.run(0.5, false);
    CHECK(s.gripped != 0 && story.client(0).opened == opened);
    story.client(0).body[0].to.p.x += 1.5f;
    story.model.run(0.5, false);
    CHECK(s.gripped == 0 && story.client(0).opened == opened + 1 && story.client(0).body[0].enemy == kNoEntity);
    // Nor from the other end of the level.
    story.hold(0, 0, puppet::kTorso, s.links[puppet::kTorso].p);
    story.client(0).eyes.p.x += 30;
    story.model.run(0.5, false);
    CHECK_EQ(int(s.gripped), 0);
    // Who stands by himself is held as well, and stays where he is: the hand slips off when it goes away, sooner than from one who is limp.
    Sosig& other = story.model.scene.spawn_sosig();
    other.nobody = false, other.body = Body::InControl;
    story.model.run(1, false);
    const Vec3 stands = other.links[puppet::kTorso].p;
    story.client(0).eyes.p = stands + Vec3{0.5f, 0, 0};
    story.client(0).body[0] = {other.entity, puppet::kTorso, {stands + Vec3{0.2f, 0, 0}, {}}};
    story.model.run(0.5, false);
    CHECK(other.entity != kNoEntity && other.gripped == 1 << puppet::kTorso && other.pulls > 20);
    CHECK(distance(other.links[puppet::kTorso].p, stands) < 0.01f);
    story.client(0).body[0].to.p.x += 0.3f;
    story.model.run(0.6, false);
    CHECK(other.gripped == 0 && story.client(0).body[0].enemy == kNoEntity);
}

/// The host hears of a hand half as often as the physics moves what it holds. If it jumped from word to word it would seem to be faster than
/// it is, and with the highest of its speeds he is thrown.
TEST(Story_AHandPullsEvenly) {
    Story story(1);
    Sosig& s = story.he();
    s.body = Body::Dead;
    story.hold(0, 1, puppet::kTorso, s.links[puppet::kTorso].p);
    story.model.run(0.5, false);
    s.hands.clear();
    constexpr float kStep = 3.0f / 72;  // 3 m/s
    for (int i = 0; i < 72; i++) story.client(0).body[1].to.p.x += kStep, story.model.frame();
    REQUIRE(s.hands.size() >= 70);
    float least = 1, most = 0;
    for (size_t i = 20; i < s.hands.size(); i++) {
        const float step = distance(s.hands[i], s.hands[i - 1]);
        least = std::min(least, step), most = std::max(most, step);
    }
    CHECK_MSG(least > 0.6f * kStep && most < 1.4f * kStep, "steps of %.1f to %.1f mm, not %.1f", double(least) * 1000, double(most) * 1000, double(kStep) * 1000);
}

TEST(Story_TwoAtOneBody) {
    Story story(2);
    Sosig& s = story.he();
    s.body = Body::KnockedDown;
    s.up_at = 1e9;
    const Vec3 at = s.links[puppet::kTorso].p;
    story.hold(0, 1, puppet::kTorso, at + Vec3{0, 1, 0});
    story.hold(1, 0, puppet::kTorso, at + Vec3{0, 1, 0});
    story.model.run(0.5, false);
    CHECK_EQ(s.grips, 2);
    story.client(0).body[1] = {};
    story.model.run(0.5, false);
    CHECK_MSG(s.gripped == 1 << puppet::kTorso, "the other one still has him");
    // He is gone without a word, and gone altogether later.
    story.model.air.silence(2, story.client(1).silent = true);
    story.model.run(0.6, false);
    CHECK_MSG(s.gripped == 0, "nobody holds him any more");
    CHECK_MSG(s.thrown == 0, "and nobody has thrown him");
    story.model.air.silence(2, story.client(1).silent = false);
    story.model.run(0.5, false);
    CHECK_MSG(s.gripped == 1 << puppet::kTorso, "he is back, and his hand is still closed");
    s.thrown = -1;
    story.model.host->peer_left(2);
    CHECK(s.gripped == 0 && s.thrown == 0);
}

/// The session ends, or the feature is switched off, while guests have him in their hands. The host plays on: he must not hang in the air.
TEST(Story_TheEndFindsHimInTheirHands) {
    Story story(2);
    Sosig& s = story.he();
    s.body = Body::Dead;
    story.hold(0, 1, puppet::kTorso, s.links[puppet::kTorso].p);
    story.hold(0, 0, puppet::kHead, s.links[puppet::kHead].p);
    story.hold(1, 0, puppet::kTorso, s.links[puppet::kTorso].p);
    story.model.run(0.5, false);
    CHECK_EQ(int(s.gripped), 1 << puppet::kTorso | 1 << puppet::kHead);
    s.thrown = -1;
    story.model.host.reset();
    CHECK_MSG(s.gripped == 0, "he is still held");
    CHECK_MSG(s.thrown == 0, "somebody has thrown him");
}

/// What is thrown has to fly: a word from before, overtaken on the way, must not catch it again.
TEST(Story_ALateWordHoldsNothing) {
    Story story(1);
    Sosig& s = story.he();
    s.body = Body::Dead;
    const auto say = [&](bool closed, double time) {
        BodyPull p;
        p.hand = 1, p.link = puppet::kTorso, p.closed = closed;
        p.how = {{}, s.links[puppet::kTorso].p, {}};
        std::vector<u8> buffer;
        story.model.host->event(story.model.host_registry->find(s.entity), kBodyPull, pack(buffer, p), 1, time);
    };
    story.client(0).eyes.p = s.links[puppet::kTorso].p;
    story.model.run(0.2, false);
    const double now = story.model.now;
    say(true, now), say(true, now + 0.1);
    CHECK_EQ(int(s.gripped), 1 << puppet::kTorso);
    say(false, now + 0.2);
    CHECK_EQ(int(s.gripped), 0);
    say(true, now + 0.15);
    CHECK_MSG(s.gripped == 0, "it was caught again");
    say(true, now + 0.3);
    CHECK_EQ(int(s.gripped), 1 << puppet::kTorso);
}

/// The host has taken him out of a hand and put him elsewhere: a merchant whose legs have met a pit. That hand does not know it yet and goes on saying that it has him. It gets hold of him again
/// when it has been open, and no other one takes hold of him where he was.
TEST(Story_OutOfAHandThatIsStillShut) {
    Story story(2);
    Sosig& s = story.he();
    s.body = Body::Dead;
    const Vec3 was = s.links[puppet::kTorso].p;
    const auto say = [&](PeerId who, int hand, bool closed, double time) {
        BodyPull p;
        p.hand = u8(hand), p.link = puppet::kTorso, p.closed = closed;
        p.how = {{}, was, {}};
        std::vector<u8> buffer;
        story.model.host->event(story.model.host_registry->find(s.entity), kBodyPull, pack(buffer, p), who, time);
    };
    const auto goes = [&](Vec3 way) {
        for (Pose& link : s.links) link.p = link.p + way;
        story.model.host->out_of_their_hands(s.entity);
    };
    story.client(0).eyes.p = story.client(1).eyes.p = was;
    story.model.run(0.2, false);
    const double now = story.model.now;
    say(1, 1, true, now);
    CHECK_EQ(int(s.gripped), 1 << puppet::kTorso);
    goes({1.5f, 0, 0});  // within the reach of his arm
    CHECK_EQ(int(s.gripped), 0);
    say(1, 1, true, now + 0.05);
    CHECK_MSG(s.gripped == 0, "it has him again at once");
    goes({});  // his other links meet the bottom too
    story.model.run(0.1, false);
    say(1, 1, true, now + 0.1);
    CHECK_MSG(s.gripped == 0, "it has him again when everybody sees him there");
    say(1, 1, false, now + 0.15), say(1, 1, true, now + 0.2);
    CHECK_MSG(s.gripped == 1 << puppet::kTorso, "the hand has been open, and he is there");
    goes({19, 0, 0});
    say(1, 0, true, now + 0.2), say(2, 1, true, now + 0.2);
    CHECK_MSG(s.gripped == 0, "a hand that closes where he was has him");
}

/// Muscle Meat: who stands falls at the first grip, and with both hands at him he is torn apart.
TEST(Story_TornBetweenTwoHands) {
    Story story(2);
    Sosig& s = story.he();
    const auto both = [&](int who, bool strong) {
        story.hold(who, 0, puppet::kLowerLegs, s.links[puppet::kLowerLegs].p, strong);
        story.hold(who, 1, puppet::kTorso, s.links[puppet::kTorso].p, strong);
    };
    s.body = Body::InControl;
    s.strain = 400;
    both(0, false);
    story.model.run(0.5, false);
    CHECK_MSG(s.cut == 0 && s.body == Body::InControl, "by hands without Muscle Meat");
    story.client(0).body[0] = story.client(0).body[1] = {};
    story.model.run(0.5, false);
    // One hand each: nobody has him between his hands.
    story.hold(0, 0, puppet::kLowerLegs, s.links[puppet::kLowerLegs].p, true);
    story.hold(1, 1, puppet::kTorso, s.links[puppet::kTorso].p, true);
    story.model.run(0.5, false);
    CHECK(s.cut == 0 && s.body == Body::KnockedDown);
    s.up_at = 1e9;
    story.client(1).body[1] = {};
    s.strain = 100;
    both(0, true);
    story.model.run(0.5, false);
    CHECK_MSG(s.cut == 0, "as long as he does not pull");
    s.strain = 400;
    story.model.run(0.5, false);
    CHECK_EQ(int(s.cut), 1 << puppet::kTorso);
}

TEST(Story_NotEverythingCanBeTaken) {
    Story story(1);
    Sosig& s = story.dressed(false);
    story.grab(0, s);
    story.model.run(1.5, false);
    CHECK(story.client(0).got.empty() && s.clothes[0].worn);
    CHECK_EQ(story.client(0).opened, 1);
    // Nor from the other end of the level.
    Sosig& far = story.dressed(true);
    story.grab(0, far);
    story.client(0).eyes.p.x += 30;
    story.model.run(1.5, false);
    CHECK(story.client(0).got.empty() && far.clothes[0].worn);
}

TEST(Story_BleedingIsToldOnceAndRunsDryEverywhere) {
    Story story(1);
    story.he().mustard = 1e6f;
    story.model.scene.add_bleeding(story.he(), 40, puppet::kTorso, {0.1f, 0.1f, 0}, 1);
    for (int i = 0; i < 12; i++) {
        story.model.run(1, false);
        REQUIRE(story.seen_by(0));
        const Shown& p = *story.seen_by(0);
        const float theirs = bled(p.wound.rate, story.model.now - p.wound_at), ours = story.he().bleed_rate;
        CHECK_MSG(std::fabs(theirs - ours) < 1.2f, "after %d s: %g, not %g", i + 1, double(theirs), double(ours));
    }
    CHECK_IN_RANGE(story.seen_by(0)->bleeds, 1, 3);
    // A healer closes the wound: that is another way than the rule's.
    story.model.scene.add_bleeding(story.he(), 60, puppet::kTorso, {0.1f, 0.1f, 0}, 1);
    story.model.run(0.5, false);
    story.he().bleed_rate = 0;
    story.model.run(0.5, false);
    CHECK_EQ(story.seen_by(0)->wound.rate, 0.0f);
}

TEST(Story_HealingTakesThePaintOff) {
    Story story(1);
    for (int i = 0; i < 5; i++) story.model.scene.add_damage(story.he(), random_mark(story.model.random, 2));
    story.model.run(1, false);
    CHECK_EQ(story.seen_by(0)->paint_on.size(), size_t(5));
    for (int i = 0; i < 72 * 3; i++) story.model.host->healed(&story.he(), 0.4f / 72), story.model.frame();
    story.model.run(1, false);
    CHECK_EQ(story.seen_by(0)->paint_on.size(), size_t(0));
}

TEST(Story_NobodyHearsOfOneWithoutAProfile) {
    Story story(1);
    Sosig& s = story.model.scene.spawn_sosig();
    s.nobody = true;
    story.model.run(3, false);
    CHECK_EQ(s.entity, kNoEntity);
    CHECK_EQ(story.client(0).shown.size(), size_t(1));
    story.model.scene.die(s, 0);
    story.model.run(1, false);
    CHECK_EQ(story.model.host->enemies(), size_t(1));
}

TEST(Story_SpawnerGunsHaveALimit) {
    Story story(1);
    Machine& m = story.client(0);
    const auto shoot = [&] {
        Order order;
        order.profile = "extref://footlong.base/Blank Sosig Profile";
        std::vector<u8> buffer;
        m.registry->send_event(kNoEntity, kOrder, pack(buffer, order), rep::Audience::host(), rep::Delivery::Ordered);
        story.model.run(0.1, false);
    };
    for (int i = 0; i < 20; i++) shoot();
    CHECK_EQ(story.model.host->enemies(), size_t(1 + Host::kMostFromGuns));
    CHECK(!story.model.host->gun_may_make());
    // The dead make room.
    int killed = 0;
    for (auto& s : story.model.scene.sosigs)
        if (s->from_gun && killed < 3) story.model.scene.die(*s, kNoPeer), killed++;
    story.model.run(0.5, false);
    for (int i = 0; i < 10; i++) shoot();
    CHECK_EQ(story.model.host->enemies(), size_t(1 + Host::kMostFromGuns + 3));
    // An order without a profile would throw in the game.
    Order nameless;
    std::vector<u8> buffer;
    const int before = story.model.host_side.orders;
    m.registry->send_event(kNoEntity, kOrder, pack(buffer, nameless), rep::Audience::host(), rep::Delivery::Ordered);
    story.model.run(0.5, false);
    CHECK_EQ(story.model.host_side.orders, before);
}

TEST(Story_ADroneBlowsUpWhereItWas) {
    Story story(2, 1, 1);
    Bot& b = *story.model.scene.bots[0];
    b.velocity = {8, 0, 0};
    for (int i = 0; i < 72; i++) b.pose.p += b.velocity * kDt, story.model.frame();
    story.model.scene.destruct(b, 2);
    story.model.run(1, false);
    CHECK_EQ(story.model.destructions, 2);
    CHECK_EQ(b.counted[2], 1);
    CHECK_EQ(b.counted[1], 0);
    CHECK(story.client(0).bots.empty() && story.client(1).bots.empty());
}

TEST(Story_OneWhoAlwaysFailsDoesNotStopTheOthers) {
    Story story(1, 3);
    story.model.scene.sosigs[1]->fail_reads = 1 << 30;
    for (int i = 0; i < 72 * 5; i++) {
        for (auto& s : story.model.scene.sosigs)
            for (Pose& link : s->links) link.p.x += kDt;
        story.model.frame();
    }
    story.model.run(1, false);
    for (int i : {0, 2}) {
        const Sosig& s = *story.model.scene.sosigs[size_t(i)];
        CHECK(distance(story.client(0).shown[s.entity]->links[2].p, s.links[2].p) < 0.005f);
    }
    // And he is asked less and less often.
    CHECK_IN_RANGE(story.model.host_side.failures, 2, 5);
    story.model.scene.sosigs[1]->fail_reads = 0;
    story.model.run(9, false);
    const Sosig& s = *story.model.scene.sosigs[1];
    CHECK(distance(story.client(0).shown[s.entity]->links[2].p, s.links[2].p) < 0.005f);
}

TEST(Story_NoStreamOfNonsense) {
    Story story(1);
    const Vec3 before = story.he().links[2].p;
    story.he().links[2].p.x = std::numeric_limits<float>::quiet_NaN();
    story.model.run(1, false);
    CHECK(finite(story.seen_by(0)->links[2]) && distance(story.seen_by(0)->links[2].p, before) < 0.005f);
    story.he().links[2].p = before + Vec3{0, 0.1f, 0};
    story.model.run(1, false);
    CHECK(distance(story.seen_by(0)->links[2].p, before) > 0.09f);
}

TEST(Story_WhoIsPutSomewhereElseDoesNotFlyThere) {
    Story story(1);
    const Vec3 way{25, 0, 0}, from = story.he().links[2].p;
    for (Pose& link : story.he().links) link.p += way;
    // Nothing else is said in this world, so the clock of the host is only guessed: it takes a while.
    for (int i = 0; i < 144; i++) {
        story.model.frame();
        const float x = story.seen_by(0)->links[2].p.x - from.x;
        CHECK_MSG(x < 0.01f || x > 24.99f, "seen %g m on the way", double(x));
    }
    CHECK(story.seen_by(0)->links[2].p.x > from.x + 24.9f);
    CHECK_EQ(story.seen_by(0)->jumps, 1);  // his steps are not counted across it
}

TEST(Story_SlowDriftIsNotLost) {
    // Every single step is too small to be sent.
    Story story(1);
    for (int i = 0; i < 72 * 20; i++) {
        for (Pose& link : story.he().links) link.p.x += 0.00004f;
        story.model.frame();
    }
    story.model.run(1, false);
    const float off = distance(story.seen_by(0)->links[2].p, story.he().links[2].p);
    CHECK_MSG(off < 0.004f, "%g mm behind", double(off) * 1000);
}

TEST(Story_TheFeatureWasAwayForAWhile) {
    // It had failed too often and was switched off; the player has switched it on again.
    Story story(2, 5, 2);
    Model& model = story.model;
    model.host->begin_again();
    model.by_entity.clear(), model.bot_by_entity.clear();
    for (auto& s : model.scene.sosigs) s->entity = kNoEntity;
    for (auto& b : model.scene.bots) b->entity = kNoEntity;
    model.run(3, false);
    CHECK_EQ(model.host->enemies(), size_t(5));
    for (int i = 0; i < 2; i++) {
        CHECK_EQ(story.client(i).shown.size(), size_t(5));
        CHECK_EQ(story.client(i).bots.size(), size_t(2));
    }
    // The same on a client.
    Machine& m = story.client(0);
    m.client->scene_leaving();
    m.client = std::make_unique<Client>(*m.registry, m);
    m.client->resynced();
    model.run(2, false);
    CHECK_EQ(m.shown.size(), size_t(5));
    CHECK_EQ(m.bots.size(), size_t(2));
}

/// The items were switched off and on again and have forgotten who has what. An enemy who still holds the same as before says
/// nothing by himself, and his gun would lie there for everybody to take.
TEST(Story_TheItemsWereAwayForAWhile) {
    Story story(1, 4);
    Model& model = story.model;
    for (auto& s : model.scene.sosigs)
        if (!s->hand[0]) s->hand[0] = &model.scene.new_object();
    model.run(1, false);
    model.host_side.compare("before");
    model.host_side.forget_who_has_what();
    model.run(1, false);
    model.host->tell_belongings_again();
    model.run(0.1, false);
    model.host_side.compare("afterwards");
    CHECK(model.host_side.faults.empty());
}

TEST(Story_WhatHeCarriesGoesWithHim) {
    Story story(1);
    const EntityId he = story.he().entity;
    int due = 0, ticks_seen = 0;
    for (int i = 0; i < 720; i++) {
        story.model.frame();
        if (!story.model.host_registry->network_tick()) continue;
        ticks_seen++;
        due += story.model.host->due(he);
    }
    CHECK_IN_RANGE(double(due) * story.model.host->interval(he), 9.0, 11.0);
    CHECK_EQ(story.client(0).client->interval(he), story.model.host->interval(he));
    Pose real, shown;
    CHECK(story.model.host->pose_of(he, 2, real) && story.client(0).client->pose_of(he, 2, shown));
    CHECK(distance(real.p, shown.p) < 0.005f);
    CHECK(!story.model.host->pose_of(he, 7, real) && !story.model.host->pose_of(kNoEntity, 2, real));
}

/// A guest who is out until the next level stands beside the host. What goes on there he gets as often as somebody who lives, and not as seldom as where he has died.
TEST(Story_WhoWatchesSeesItLikeWhoIsThere) {
    Story story(1);
    Machine& m = story.client(0);
    const Vec3 there = story.he().links[2].p;
    m.eyes.p = there + Vec3{80, 0, 0};
    const EntityId he = story.he().entity;
    story.model.run(2, false);
    const double far = story.model.host->interval(he);
    const float nobody = story.model.host->priority(*m.registry->find(he), 1);
    story.model.host_side.watches[1] = true;
    story.model.host_side.hosts_eyes = Pose{there + Vec3{2, 0, 0}, {}};
    story.model.run(2, false);
    const double beside = story.model.host->interval(he);
    CHECK_MSG(beside < far * 0.6, "every %.3f s instead of every %.3f", beside, far);
    CHECK(story.model.host->priority(*m.registry->find(he), 1) > 2 * nobody);
    // The host is dead too: nobody is there.
    story.model.host_side.hosts_eyes.reset();
    story.model.run(2, false);
    CHECK_MSG(story.model.host->interval(he) > 0.9 * far, "every %.3f s", story.model.host->interval(he));
}

TEST(Story_WhoIsShotFarAwayFallsAtOnce) {
    Story story(1);
    Machine& m = story.client(0);
    m.eyes.p = story.he().links[2].p + Vec3{80, 0, 0};  // three samples a second are enough for somebody who walks there
    story.model.run(1, false);
    story.model.scene.frozen = false;
    story.model.scene.die(story.he(), 1);
    story.he().despawn_at = 1e9;
    const rep::Entity* e = m.registry->find(story.he().entity);
    double last = e->stream_time(enemy_stream::kLinks);
    int samples = 0;
    for (int i = 0; i < 36; i++) {
        story.model.frame();
        if (e->stream_time(enemy_stream::kLinks) != last) last = e->stream_time(enemy_stream::kLinks), samples++;
    }
    CHECK_MSG(samples >= 4, "%d samples in half a second", samples);
}

/// The hand that holds a blade in him is seen where he is seen: with three samples a second of him that hand would be a third of a second behind for a friend 80 m away.
TEST(Story_WhoIsLedByABladeIsToldAsOftenAsWhoFights) {
    Story story(1);
    Machine& m = story.client(0);
    m.eyes.p = story.he().links[2].p + Vec3{80, 0, 0};
    story.model.run(1, false);
    const EntityId he = story.he().entity;
    const rep::Entity* e = m.registry->find(he);
    const auto samples = [&](bool led) {
        double last = e->stream_time(enemy_stream::kLinks);
        int n = 0;
        for (int i = 0; i < 2 * int(kSecond); i++) {
            for (Pose& link : story.he().links) link.p.x += (i / 36 % 2 ? 0.5f : -0.5f) * kDt;  // he is dragged to and fro
            if (led) story.model.host->led_by_a_blade(he);
            story.model.frame();
            if (e->stream_time(enemy_stream::kLinks) != last) last = e->stream_time(enemy_stream::kLinks), n++;
        }
        return n;
    };
    const int before = samples(false), led = samples(true);
    samples(false);  // the hand has let go
    const int after = samples(false);
    std::printf("  in two seconds: %d samples, %d with a blade in him, %d afterwards\n", before, led, after);
    CHECK(before <= 8 && after <= 8);
    CHECK_IN_RANGE(led, 16, 20);
}

TEST(Story_NobodyStaysWhenHisLastLookFails) {
    struct Failing {
        Story& story;
        explicit Failing(Story& s) : story(s) { story.model.host_side.fail_let_go = true; }
        ~Failing() { story.model.host_side.fail_let_go = false; }
    };
    Story story(1);
    story.he().hand[0] = &story.model.scene.new_object();
    story.model.run(0.5, false);
    {
        Failing failing(story);
        story.model.scene.destroy(story.he());
        story.model.run(1, false);
    }
    CHECK(story.client(0).shown.empty());
    CHECK_EQ(story.model.host->enemies(), size_t(0));
}

TEST(Story_MyOwnPaintIsNotPaintedTwice) {
    Story story(1);
    Machine& m = story.client(0);
    Shown& seen = *story.seen_by(0);
    const EntityId he = story.he().entity;
    const auto cut = [&](bool counts) {
        const Mark mark = random_mark(story.model.random, puppet::kTorso);
        seen.paint_on.push_back(as_sent(mark));  // the game has painted it here, in the moment of the blow
        m.client->painted_here(he, std::span(&mark, 1), story.model.now);
        if (counts) story.model.scene.add_damage(story.he(), mark);
    };
    for (int i = 0; i < 3; i++) cut(true), story.model.run(0.3, false);
    story.model.run(1, false);
    CHECK_EQ(seen.paint_on.size(), size_t(3));
    CHECK_EQ(seen.wipes, 0);
    // One that did not count at the host goes again, and the others stay.
    cut(false);
    story.model.run(1, false);
    CHECK_EQ(seen.paint_on.size(), size_t(4));
    story.model.run(4, false);
    CHECK_EQ(seen.paint_on.size(), size_t(3));
}
