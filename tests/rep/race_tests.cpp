// The table "Races" of docs/REP-LAYER.md, one test per line of it.
#include "table.hpp"

using namespace coop;
using namespace coop::rep;

TEST(Race_TwoClaimTheSameThing) {
    Table t(3);
    t.net.way[2].latency = 0.05;
    const EntityId id = thing(t, 0);
    CHECK(claim(t[1], id, "one") && claim(t[2], id, "two"));
    for (int p : {1, 2}) {
        CHECK_EQ(owner(t[p], id), p);
        CHECK(t[p]->find(id)->claiming);
    }
    CHECK(t[2]->set_state(id, kA, bytes("mine")));
    t.run(0.3);
    CHECK_SAID(t[0], "owner 0:1: 0 -> 1 (one)");
    CHECK_SAID(t[1]);
    CHECK_SAID(t[2], "owner 0:1: 2 -> 1 (one)");
    CHECK(!t[1]->find(id)->claiming);
    CHECK(state(t[2], id) == "new");
    check_quiet(t);
}

TEST(Race_ClaimAndTheHolderLetsGo) {
    Table t(3);
    t.net.way[2].latency = 0.05;
    const EntityId id = thing(t, 1, "held");
    std::string asked_at;
    t[0].approves = [&](PeerId, std::span<Entity* const> group, Bytes) {
        asked_at = text(group[0]->state(kA));
        return asked_at == "free";
    };
    CHECK(claim(t[2], id));
    CHECK(t[1]->set_state(id, kA, bytes("free")));
    t.run(0.3);
    CHECK(asked_at == "free");
    for (int p : {0, 1, 2}) CHECK_EQ(owner(t[p], id), 2);
    CHECK_SAID(t[1], "owner 1:1: 1 -> 2");
    CHECK_SAID(t[2], "state 1:1.1 = free");
    check_quiet(t);
}

TEST(Race_ClaimAndTheOwnerGivesItAway) {
    Table t(3);
    const EntityId id = thing(t, 0);
    CHECK(claim(t[2], id));
    CHECK(give(t[0], id, 1, "for you"));
    t.run(0.3);
    CHECK_SAID(t[0]);
    CHECK_SAID(t[1], "owner 0:1: 0 -> 1 (for you)");
    CHECK_SAID(t[2], "owner 0:1: 2 -> 1 (for you)");
    CHECK_EQ(t[2]->stats().refused, u64(1));
    check_quiet(t);
}

TEST(Race_ClaimAndTheEntityEnds) {
    Table t(3);
    EntityId id = thing(t, 0);
    CHECK(claim(t[1], id));
    CHECK(t[0]->despawn(id));
    t.run(0.3);
    CHECK_SAID(t[1], "despawned 0:1");
    check_quiet(t);

    // The other way round: the claim is first, and the one who has ended it gets it back to look at.
    t.net.way[1].latency = 0.05;
    id = thing(t, 1);
    int something = 0;
    t[1]->find(id)->user = &something;
    CHECK(claim(t[2], id));
    CHECK(t[1]->despawn(id));
    CHECK(!t[1]->find(id));
    CHECK(!t[1]->set_state(id, kA, bytes("x")));
    t.run(0.3);
    CHECK_SAID(t[1], "spawned 1:1");
    CHECK_EQ(owner(t[1], id), 2);
    CHECK(t[1]->find(id)->user == nullptr);
    check_quiet(t);

    // Claimed and ended in one go, and the claim is refused.
    id = thing(t, 0);
    t[0].approves = [](PeerId, std::span<Entity* const>, Bytes) { return false; };
    CHECK(claim(t[1], id) && t[1]->despawn(id));
    CHECK(!t[1]->find(id));
    t.run(0.3);
    CHECK_SAID(t[1], "spawned 0:2");
    CHECK_EQ(owner(t[1], id), 0);
    check_quiet(t);
}

TEST(Race_WhatIsBuiltOnAClaimSharesItsFate) {
    for (bool granted : {true, false}) {
        Table t(3);
        const EntityId id = thing(t, 0);
        t[0].approves = [&](PeerId, std::span<Entity* const>, Bytes args) { return granted || text(args) != "first"; };
        CHECK(claim(t[1], id, "first"));
        CHECK(t[1]->set_state(id, kA, bytes("a")));
        CHECK(claim(t[1], id, "second"));
        CHECK(t[1]->set_state(id, kB, bytes("b")));
        CHECK(stream(t[1], id, "p1"));
        CHECK(give(t[1], id, 2, "take it"));
        CHECK_EQ(owner(t[1], id), 2);
        CHECK(!t[1]->set_state(id, kA, bytes("no")));
        CHECK(!claim(t[1], id));  // not before there is an answer
        CHECK(state(t[1], id, kA) == "a" && state(t[1], id, kB) == "b" && pose(t[1], id) == "p1");
        t.run(0.4);
        if (granted) {
            CHECK_SAID(t[1]);
            CHECK_SAID(t[2], "owner 0:1: 0 -> 1 (first)", "state 0:1.1 = a", "owner 0:1: 1 -> 1 (second)", "state 0:1.2 = b",
                       "owner 0:1: 1 -> 2 (take it)");
            CHECK_EQ(t[1]->stats().refused, u64(0));
            CHECK(pose(t[2], id) == "p1");
            CHECK(claim(t[1], id));
            t.run(0.2);
            CHECK_EQ(owner(t[0], id), 1);
        } else {
            CHECK_SAID(t[1], "refused 0:1 (first)");
            CHECK_SAID(t[2]);
            CHECK_EQ(t[1]->stats().refused, u64(5));
            CHECK(state(t[1], id, kA) == "new" && state(t[1], id, kB).empty() && pose(t[1], id) == "p0");
        }
        check_quiet(t);
    }
}

TEST(Race_ClaimOfSeveralIsLostAsAWhole) {
    Table t(3);
    t.net.way[2].latency = 0.05;
    const EntityId a = thing(t, 0), b = thing(t, 0), c = thing(t, 0);
    const EntityId all[] = {a, b, c};
    CHECK(claim(t[1], b));
    CHECK(t[2]->claim(all, bytes("gun")));
    t.run(0.3);
    CHECK_SAID(t[2], "owner 0:2: 2 -> 1", "refused 0:1 0:3 (gun)");
    for (EntityId id : {a, c}) CHECK_EQ(owner(t[2], id), 0);
    CHECK(t[2]->claim(std::array{a, c}, {}));
    t.run(0.3);
    CHECK_EQ(owner(t[0], c), 2);
    check_quiet(t);
}

TEST(Race_TheHostGivesMeWhatIAmClaiming) {
    Table t(3);
    const EntityId id = thing(t, 0);
    CHECK(claim(t[1], id, "mine"));
    CHECK(t[1]->set_state(id, kA, bytes("lost")));
    CHECK(t[0]->set_state(id, kB, bytes("told")));
    CHECK(give(t[0], id, 1, "here"));
    t.run(0.3);
    CHECK_SAID(t[1], "state 0:1.2 = told", "owner 0:1: 1 -> 1 (here)");
    CHECK(state(t[1], id) == "new");
    CHECK_EQ(owner(t[1], id), 1);
    CHECK(!t[1]->find(id)->claiming);
    check_quiet(t);
}

TEST(Race_LateFramesOfARefusedClaim) {
    Table t(3);
    const EntityId id = thing(t, 0);
    bool open = false;
    t[0].approves = [&](PeerId, std::span<Entity* const>, Bytes) { return open; };
    t.net.hold(1, 0, Channel::Unreliable);
    CHECK(claim(t[1], id));
    CHECK(stream(t[1], id, "wrong"));
    t.run(0.2);
    CHECK_SAID(t[1], "refused 0:1");
    CHECK(pose(t[1], id) == "p0");
    open = true;
    CHECK(claim(t[1], id));
    t.run(0.2);
    CHECK_EQ(owner(t[0], id), 1);
    t.net.release();
    t.run(0.2);
    CHECK_SAID(t[0], "owner 0:1: 0 -> 1");
    CHECK(pose(t[2], id) == "p0");
    check_quiet(t);
}

TEST(Race_LateFramesOfAnEarlierOwnership) {
    Table t(3);
    const EntityId id = thing(t, 1);
    LateFrame late(t, 1, "old");
    CHECK(stream(t[1], id, "old"));
    t.tick();
    CHECK(give(t[1], id, 2));
    t.run(0.2);
    CHECK(pose(t[2], id) == "old");  // the gift has brought it
    CHECK(stream(t[2], id, "his"));
    t.run(0.2);
    CHECK(pose(t[1], id) == "his");
    CHECK(claim(t[1], id));
    t.run(0.2);
    t[0].said.clear();
    late.arrives();
    t.run(0.2);
    CHECK_SAID(t[0]);
    CHECK(pose(t[0], id) == "his");
    check_quiet(t);
}

TEST(Race_GiftToAPlayerWhoLeaves) {
    Table t(3);
    const EntityId id = thing(t, 1);
    t.net.lose(2);
    CHECK(give(t[1], id, 2, "bye"));
    t.machines[2] = nullptr;
    t.run(0.3);
    CHECK_SAID(t[1], "left 2", "refused 1:1 (bye)");
    CHECK_EQ(owner(t[0], id), 1);
    check_quiet(t);

    // He has got it, and leaves before he knows.
    t.join(2);
    t.run(0.3);
    t[1].said.clear();
    CHECK(give(t[1], id, 2));
    t.run(0.03);
    CHECK_EQ(owner(t[0], id), 2);
    t.net.lose(2);
    t.machines[2] = nullptr;
    t.run(0.3);
    CHECK_SAID(t[1], "owner 1:1: 2 -> 0", "left 2");
    check_quiet(t);
}

TEST(Race_CreationIsRefused) {
    // Another table than the client's: the host is the one who decides.
    static constexpr KindRules kStrict[] = {{.kind = kThing, .name = "thing", .claimable = true}};
    MemoryNet net(1);
    Machine host(net, 0, kStrict);
    host.frame();
    host->open_world({});
    Machine guest(net, 1);
    const auto run = [&](double seconds) {
        for (const double end = net.now + seconds; net.now < end;) {
            net.now += 1.0 / 72;
            host.frame();
            guest.frame();
        }
    };
    run(0.3);
    guest.said.clear();
    const EntityId id = guest->spawn(kThing, bytes("x"));
    CHECK(id != kNoEntity);
    CHECK(guest->set_state(id, kA, bytes("a")));
    CHECK(claim(guest, id));
    CHECK(stream(guest, id, "p1"));
    run(0.3);
    CHECK_SAID(guest, "despawned 1:1");
    CHECK(!guest->find(id));
    CHECK_EQ(guest->stats().requests_waiting, size_t(0));
    CHECK_EQ(host->stats().entities, size_t(0));
    CHECK_EQ(host->stats().refused, u64(3));
}

TEST(Race_CreatedChangedAndEndedBeforeTheAnswer) {
    Table t(3);
    const EntityId id = t[1]->spawn(kThing, bytes("x"));
    CHECK(t[1]->set_state(id, kA, bytes("a")));
    CHECK(claim(t[1], id));
    CHECK(t[1]->set_state(id, kA, bytes("b")));
    CHECK(t[1]->despawn(id));
    t.run(0.3);
    CHECK_SAID(t[1]);
    CHECK_SAID(t[2], "spawned 1:1", "state 1:1.1 = a", "owner 1:1: 1 -> 1", "state 1:1.1 = b", "despawned 1:1");
    CHECK_EQ(t[1]->stats().refused, u64(0));
    check_quiet(t);
}

TEST(Race_AFrameOvertakesWhatItNeeds) {
    Table t(3);
    // The creation.
    t.net.hold(1, 0, Channel::Ordered);
    const FieldValue p0{kA, bytes("p0")};
    const EntityId id = t[1]->spawn(kThing, {}, {}, {&p0, 1});
    CHECK(stream(t[1], id, "p1"));
    t.run(0.2);
    CHECK_SAID(t[0]);
    t.net.release();
    t.run(0.3);
    CHECK_SAID(t[0], "spawned 1:1", "stream 1:1.1 = p1");
    CHECK(pose(t[2], id) == "p1");
    // A claim.
    const EntityId other = thing(t, 0);
    t.net.hold(1, 0, Channel::Ordered);
    CHECK(claim(t[1], other));
    CHECK(stream(t[1], other, "p2"));
    t.run(0.2);
    CHECK_SAID(t[0]);
    t.net.release();
    t.run(0.3);
    CHECK_SAID(t[0], "owner 0:1: 0 -> 1", "stream 0:1.1 = p2");
    CHECK(pose(t[2], other) == "p2");
    // The other way: the host waits until the thing is known.
    t.net.hold(0, 2, Channel::Ordered);
    const EntityId third = t[0]->spawn(kThing, {}, {}, {&p0, 1});
    t.tick();
    CHECK(stream(t[0], third, "p3"));
    t.run(0.2);
    CHECK(!t[2]->find(third));
    t.net.release();
    t.run(0.3);
    CHECK(pose(t[2], third) == "p3");
    check_quiet(t);
}

TEST(Race_AnOldFrameAfterTheOwnerHasClaimedAgain) {
    Table t(2);
    const EntityId id = thing(t, 1);
    t.net.hold(1, 0, Channel::Ordered);
    CHECK(claim(t[1], id));  // what is his already
    LateFrame late(t, 1, "old");
    CHECK(stream(t[1], id, "old"));
    t.tick();
    CHECK(stream(t[1], id, "new"));
    t.run(0.3);
    t.net.release();
    t.tick();
    late.arrives();
    for (int i = 0; i < 20; i++, t.tick()) CHECK(pose(t[0], id) == "new");
    check_quiet(t);
}

TEST(Race_AFrameArrivesAfterTheChangeOfOwner) {
    Table t(3);
    // From an owner who is one no more.
    const EntityId id = thing(t, 1);
    t.net.hold(1, 0, Channel::Unreliable);
    CHECK(stream(t[1], id, "late"));
    t.tick();
    CHECK(claim(t[0], id));
    t.run(0.1);
    t.net.release();
    t.run(0.2);
    CHECK_SAID(t[0]);
    CHECK_SAID(t[1], "owner 1:1: 1 -> 0");
    CHECK(pose(t[1], id) == "p0");

    // From the host, about an entity that is ours by now.
    CHECK(stream(t[0], id, "his"));
    t.net.hold(0, 2, Channel::Unreliable);
    t.tick();
    CHECK(claim(t[2], id));
    CHECK(stream(t[2], id, "mine"));
    t.run(0.2);
    t[2].said.clear();
    t.net.release();
    t.run(0.2);
    CHECK_SAID(t[2]);
    CHECK(pose(t[2], id) == "mine");
    check_quiet(t);
}

TEST(Race_FramesInAnyOrder) {
    Table t(3, 7);
    for (int p : {1, 2}) t.net.way[p] = {.latency = 0.02, .jitter = 0.05, .loss = 0.2, .repeat = 0.2, .late = 0.1};
    const EntityId id = thing(t, 1);
    t.run(0.5);
    for (int i = 0; i < 300; i++) {
        CHECK(stream(t[1], id, testing::format("%03d", i)));
        t.tick();
    }
    t.run(2);
    for (int p : {0, 2}) {
        std::string last;
        size_t steps = 0;
        for (const std::string& s : t[p].heard()) {
            if (!s.starts_with("stream 1:1.1 = ")) continue;
            CHECK_MSG(s > last, "%s after %s", s.c_str(), last.c_str());
            last = s;
            steps++;
        }
        CHECK(last == "stream 1:1.1 = 299");
        CHECK_MSG(steps > 60, "%zu", steps);
    }
    check_quiet(t);
}

TEST(Race_ALooseEventOvertakesWhatItIsAbout) {
    Table t(3);
    t.net.hold(1, 0, Channel::Ordered);
    const EntityId id = t[1]->spawn(kThing, {});
    CHECK(t[1]->send_event(id, 7, bytes("bang"), Audience::others(), Delivery::Loose));
    t.run(0.2);
    CHECK_SAID(t[0]);
    t.net.release();
    t.net.hold(0, 2, Channel::Ordered);
    t.run(0.2);
    CHECK_SAID(t[0], "spawned 1:1", "event 7 about 1:1 from 1 (bang)");
    CHECK_SAID(t[2]);
    t.net.release();
    t.run(0.2);
    CHECK_SAID(t[2], "spawned 1:1", "event 7 about 1:1 from 1 (bang)");

    // More than a second late: nobody wants to hear it any more.
    t.net.hold(1, 0, Channel::Unordered);
    CHECK(t[1]->send_event(id, 7, bytes("late"), Audience::others(), Delivery::Loose));
    t.run(1.2);
    t.net.release();
    t.run(0.2);
    CHECK_SAID(t[0]);
    check_quiet(t);
}

TEST(Race_AWorldEndsWithRequestsUnderWay) {
    Table t(3);
    const EntityId id = thing(t, 0);
    t.net.hold(1, 0, Channel::Ordered);
    CHECK(claim(t[1], id));
    CHECK(t[1]->set_state(id, kA, bytes("a")));
    CHECK(t[1]->spawn(kThing, bytes("lost")) != kNoEntity);
    CHECK(t[1]->send_event(kNoEntity, 7, bytes("lost"), Audience::others(), Delivery::Ordered));
    t.tick();
    CHECK_EQ(t[0]->open_world(bytes("two")), 2);
    CHECK_SAID(t[0], "world 2");
    const EntityId next = t[0]->spawn(kThing, bytes("next"));
    CHECK_EQ(next, make_entity_id(0, 2));
    t.net.release();
    t.run(0.3);
    CHECK_SAID(t[0]);
    CHECK_SAID(t[1], "world 2", "spawned 0:2");
    CHECK(text(t[1]->world_description()) == "two");
    CHECK_EQ(t[1]->stats().requests_waiting, size_t(0));
    CHECK_EQ(t[1]->spawn(kThing, {}), make_entity_id(1, 2));
    check_quiet(t);
}

TEST(Race_ReadyForTheOldScene) {
    Table t(3);
    t[1].loading = 0.5;
    t[0]->open_world({});
    t.run(0.45);
    CHECK_EQ(t[1]->world(), 2);
    CHECK_EQ(int(t[1]->phase(1)), int(PeerPhase::Loading));
    const WorldId old = t[1]->world();
    t[0]->open_world({});
    CHECK(t[1]->world_ready(old));  // he cannot know better
    t.run(0.3);
    CHECK_EQ(t[1]->world(), 3);
    CHECK(!t[1]->world_ready(old));
    CHECK(!t[1]->in_world());
    CHECK(t[1]->spawn(kThing, {}) == kNoEntity);
    CHECK_EQ(int(t[0]->phase(1)), int(PeerPhase::Loading));
    CHECK_EQ(int(t[2]->phase(1)), int(PeerPhase::Loading));
    t.run(0.5);
    CHECK(t[1]->in_world());
    CHECK_EQ(int(t[2]->phase(1)), int(PeerPhase::InWorld));
    check_quiet(t);
}

TEST(Race_ThreeWorldsInARow) {
    Table t(3);
    t[2].loading = 0.1;
    for (int i = 0; i < 3; i++) {
        t[0]->open_world(bytes(std::string(1, char('a' + i))));
        CHECK(t[0]->spawn(kThing, {}) != kNoEntity);
        t.tick();
    }
    t.run(0.5);
    for (int p : {0, 1, 2}) {
        CHECK_EQ(t[p]->world(), 4);
        CHECK(text(t[p]->world_description()) == "c");
        CHECK(t[p]->in_world());
        CHECK_EQ(t[p]->stats().entities, size_t(1));
    }
    check_quiet(t);
}

namespace {
/// Makes peer 1 believe "evil" where the host has written "good", and lets the digest find it.
void corrupt(Table& t, EntityId id) {
    t.net.tap = [](PeerId, PeerId to, Channel channel, std::vector<u8>& m) {
        const std::string_view good = "good";
        if (to == 1 && channel == Channel::Ordered)
            if (auto at = std::ranges::search(m, good); !at.empty()) std::ranges::copy(std::string_view("evil"), at.begin());
        return true;
    };
    CHECK(t[0]->set_state(id, kA, bytes("good")));
    t.run(0.1);
    t.net.tap = nullptr;
    CHECK(state(t[1], id) == "evil");
}
}  // namespace

TEST(Repair_KeepsWhatGoesOn) {
    Table t(3);
    const EntityId wrong = thing(t, 0), mine = thing(t, 1);
    int something = 0;
    t[1]->find(wrong)->user = t[1]->find(mine)->user = &something;
    corrupt(t, wrong);
    CHECK(complaints.empty());
    // His own values are newer than what the host can put into the snapshot, and stay.
    t.net.way[1].latency = 0.1;
    for (int i = 0; t[1]->stats().resyncs == 0 && i < 1000; i++) {
        CHECK(stream(t[1], mine, testing::format("%04d", i)));
        t.tick();
    }
    CHECK_EQ(t[1]->stats().resyncs, u64(1));
    const std::string last = pose(t[1], mine);
    CHECK(last >= "0100");
    CHECK(state(t[1], wrong) == "good");
    CHECK(t[1]->find(wrong)->user == &something && t[1]->find(mine)->user == &something);
    CHECK(t[1].said.back() == "resynced");
    CHECK_EQ(complaints.size(), size_t(2));
    t.run(0.5);
    CHECK(pose(t[2], mine) == last);
    t.check_equal();
    t.run(12);
    CHECK_EQ(t[1]->stats().resyncs, u64(1));
}

TEST(Race_ARepairWithPredictionsUnderWay) {
    Table t(3);
    const EntityId wrong = thing(t, 0), hidden = thing(t, 1), wanted = thing(t, 0), given = thing(t, 1);
    corrupt(t, wrong);
    t.net.way[1].latency = 0.1;
    // The host makes the snapshot when the wish for it arrives. What he does now arrives after that.
    bool asked = false;
    t.net.tap = [&](PeerId from, PeerId, Channel channel, std::vector<u8>& m) {
        if (from == 1 && channel == Channel::Ordered && m.back() == 8) asked = true;
        return true;
    };
    while (!asked && t.net.now < 200) t.tick();
    REQUIRE(asked);
    t.net.tap = nullptr;
    t[1].said.clear();
    CHECK(t[1]->despawn(hidden));
    CHECK(claim(t[1], wanted));
    CHECK(t[1]->set_state(wanted, kA, bytes("no")));
    CHECK(give(t[1], given, 2));
    CHECK(stream(t[1], given, "no") == false);
    const EntityId created = t[1]->spawn(kThing, {});
    t.run(0.15);
    CHECK_EQ(t[1]->stats().resyncs, u64(0));
    t.run(0.2);
    CHECK_EQ(t[1]->stats().resyncs, u64(1));
    CHECK_SAID(t[1], "despawned 1:3", "spawned 1:1", "resynced");
    CHECK(!t[1]->find(created));
    CHECK_EQ(owner(t[1], wanted), 0);
    CHECK_EQ(owner(t[1], given), 1);
    CHECK(state(t[1], wanted) == "new");
    t.run(0.5);
    t.check_equal();
    CHECK_EQ(t[1]->stats().requests_waiting, size_t(0));
    // And he can go on.
    CHECK(claim(t[1], wanted) && t[1]->despawn(hidden) && t[1]->spawn(kThing, {}) != kNoEntity);
    t.run(0.5);
    CHECK_EQ(owner(t[0], wanted), 1);
    t.check_equal();
}

TEST(Race_APlayerLeavesWithClaimsUnderWay) {
    Table t(3);
    const EntityId id = thing(t, 0), body = t[1]->spawn(kBody, {});
    t.run(0.2);
    t[2].said.clear();
    CHECK(claim(t[1], id));
    t.tick();
    t.net.lose(1);
    t.machines[1] = nullptr;
    t.run(0.3);
    CHECK_EQ(owner(t[0], id), 0);
    CHECK(!t[0]->find(body));
    CHECK_SAID(t[2], "despawned 1:1", "left 1");
    check_quiet(t);
}

TEST(Race_OthersClaimTheThingsOfALeaver) {
    Table t(3);
    const EntityId id = thing(t, 1);
    t.net.lose(1);
    t.machines[1] = nullptr;
    CHECK(claim(t[2], id));
    t.run(0.3);
    CHECK_SAID(t[2], "owner 1:1: 2 -> 0", "left 1");
    CHECK(claim(t[2], id));
    t.run(0.3);
    CHECK_EQ(owner(t[0], id), 2);
    check_quiet(t);
}

TEST(Race_HeComesBackUnderTheSameNumber) {
    Table t(3);
    const EntityId id = thing(t, 1), second = thing(t, 1);
    CHECK_EQ(counter_of(second), 2u);
    t.join(1);
    t.run(0.3);
    CHECK_SAID(t[0], "owner 1:1: 1 -> 0", "owner 1:2: 1 -> 0", "left 1", "joined 1");
    CHECK_SAID(t[2], "owner 1:1: 1 -> 0", "owner 1:2: 1 -> 0", "left 1", "joined 1");
    CHECK_EQ(owner(t[1], id), 0);
    CHECK(pose(t[1], id) == "p0");
    CHECK_EQ(t[1]->spawn(kThing, {}), make_entity_id(1, 3));
    check_quiet(t);
}

TEST(Race_SilentForFortySeconds) {
    Table t(3);
    const EntityId his = thing(t, 1), touched = thing(t, 1), body = t[1]->spawn(kBody, {});
    t.run(0.2);
    t[0].said.clear();
    t[2].said.clear();
    t.net.outage(1, 40);
    t.run(1);
    CHECK(claim(t[2], touched));
    CHECK(t[1]->set_state(his, kA, bytes("still his")));
    CHECK(t[1]->set_state(touched, kA, bytes("too late")));
    CHECK(stream(t[1], his, "p1"));
    CHECK(stream(t[1], body, "b1"));
    t.run(1);
    CHECK_SAID(t[0], "owner 1:2: 1 -> 2");
    CHECK_EQ(owner(t[2], touched), 2);
    t.run(3);
    CHECK(t[2]->silent(1) && t[0]->silent(1) && t[1]->silent(0));
    CHECK_SAID(t[2], "silent 1");
    CHECK(stream(t[2], touched, "p2"));
    CHECK(t[2]->send_event(kNoEntity, 7, bytes("loose"), Audience::others(), Delivery::Loose));
    CHECK(t[2]->send_event(kNoEntity, 7, bytes("kept"), Audience::others(), Delivery::Ordered));
    t.run(37);
    CHECK(!t[2]->silent(1) && !t[0]->silent(1) && !t[1]->silent(0));
    CHECK_SAID(t[1], "silent 0", "back 0", "owner 1:2: 1 -> 2", "event 7 from 2 (kept)", "stream 1:2.1 = p2");
    CHECK_SAID_IN_ANY_ORDER(t[2], "back 1", "state 1:1.1 = still his", "stream 1:1.1 = p1", "stream 1:3.1 = b1");
    CHECK_EQ(owner(t[0], his), 1);
    CHECK(state(t[0], touched) == "new");
    check_quiet(t);
}

TEST(Race_ACallbackChangesWhatTheNextOneIsAbout) {
    Table t(3);
    const EntityId a = thing(t, 1), b = thing(t, 1), c = thing(t, 1);
    // One of a group ends in the callback for the first of them.
    t[0].on_said = [&](const std::string& s) {
        if (s.starts_with("owner 1:1")) CHECK(t[0]->despawn(b));
    };
    CHECK(t[2]->claim(std::array{a, b, c}, {}));
    t.run(0.3);
    t[0].on_said = nullptr;
    CHECK_SAID(t[0], "owner 1:1: 1 -> 2", "owner 1:3: 1 -> 2");
    CHECK_SAID(t[2], "despawned 1:2");
    CHECK_SAID(t[1], "owner 1:1: 1 -> 2", "owner 1:2: 1 -> 2", "owner 1:3: 1 -> 2", "despawned 1:2");
    check_quiet(t);

    // The host goes to another world because somebody has left.
    CHECK(give(t[2], a, 1) && give(t[2], c, 1));
    t.run(0.3);
    t[0].said.clear();
    t[0].on_said = [&](const std::string& s) {
        if (s.starts_with("owner 1:1")) t[0]->open_world(bytes("two"));
    };
    t.net.lose(1);
    t.machines[1] = nullptr;
    t.run(0.3);
    t[0].on_said = nullptr;
    CHECK_SAID(t[0], "owner 1:1: 1 -> 0", "world 2", "left 1");
    check_quiet(t);
}

// ---- what the feature designs rely on

TEST(Playback_OldValuesDoNotMoveTheClock) {
    Table t(3);
    const EntityId at_rest = thing(t, 1), body = thing(t, 1);
    CHECK(stream(t[1], at_rest, "it rests"));
    for (int i = 0; i < 200; i++) {
        CHECK(stream(t[1], body, testing::format("%d", i)));
        t.tick();
    }
    // After a claim the host gets the value from three seconds ago again, and nothing else.
    double before = t[0]->playback(1).time;
    CHECK(claim(t[1], at_rest));
    for (int i = 0; i < 20; i++) {
        t.tick();
        const double time = t[0]->playback(1).time;
        CHECK_MSG(time >= before && time > t.net.now - 0.2, "%.3f after %.3f, now %.3f", time, before, t.net.now);
        before = time;
    }
}

TEST(Playback_ALateFrameDoesNotSetTheClockBack) {
    Table t(2);
    t.net.way[1] = {.latency = 0.02, .late = 0.03, .late_by = 1.7};
    double before[2] = {};
    for (int i = 0; i < 3000; i++) {
        t.tick();
        for (int at = 0; at < 2; at++) {
            const double time = t[at]->playback(PeerId(1 - at)).time;
            CHECK_MSG(time >= before[at], "%d: %.3f s back", at, before[at] - time);
            before[at] = time;
        }
    }
}

TEST(Playback_WhoRestsIsHeardAllTheSame) {
    Table t(4);
    const EntityId id = thing(t, 1);
    CHECK(stream(t[1], id, "it has moved"));
    t.run(2);
    // Nothing moves anywhere. The time of each goes on evenly for all others.
    for (int i = 0; i < 300; i++) {
        double before[kMaxPeers][kMaxPeers];
        for (int at = 0; at < 4; at++)
            for (PeerId of = 0; of < 4; of++) before[at][of] = t[at]->playback(of).time;
        t.tick();
        for (int at = 0; at < 4; at++)
            for (PeerId of = 0; of < 4; of++) {
                const Playback p = t[at]->playback(of);
                const double passed = p.time - before[at][of];
                CHECK_MSG(passed > 0.9 / 72 && passed < 1.1 / 72 && p.time > t.net.now - 0.2 && p.newest >= p.time, "%d of %d: %.4f s later, %.3f s behind", at, of, passed, t.net.now - p.time);
                CHECK_MSG(of == at || p.known[0] - p.known[1] < 1.5 * kNetworkTick, "%d does not know what %d did for %.3f s", at, of, p.known[0] - p.known[1]);
            }
    }
}

/// `m` takes it that everything is here that `of` has said at that moment.
static bool knows(Machine& m, PeerId of, double moment) {
    return std::ranges::any_of(m->playback(of).known, [&](double t) { return std::abs(t - moment) < 0.0001; });
}

TEST(Playback_ATickIsKnownWhenAllOfItIsHere) {
    enum { First, Second, Third, None, NoRoom };
    for (int late = First; late <= NoRoom; late++) {
        Table t(3);
        for (Way& w : t.net.way) w.latency = 0;
        std::vector<EntityId> things;
        for (int i = 0; i < 12; i++) things.push_back(thing(t, 1));
        if (late == NoRoom) t.net.rate[kHost] = 8000;  // room for two of the three frames that it takes

        const std::string there(250, 'x');
        double moved = 0;
        t[1].plays = [&] {
            if (moved > 0 || !t[1]->network_tick()) return;
            moved = t[1]->host_time();
            for (EntityId id : things) CHECK(t[1]->set_stream(id, kA, bytes(there), moved));
        };
        std::vector<std::vector<u8>> frames;
        t.net.tap = [&](PeerId from, PeerId, Channel, std::vector<u8>& frame) {
            if (late == NoRoom || from != 1 || frame.size() < 500) return true;
            frames.push_back(frame);
            return false;
        };
        while (moved == 0) t.tick();
        t.net.tap = nullptr;

        if (late == NoRoom) {
            const auto all = [&](int at) { return std::ranges::all_of(things, [&](EntityId id) { return pose(t[at], id) == there; }); };
            t.tick();
            CHECK(pose(t[0], things[0]) == there && !all(0));
            for (int i = 0; i < 30; i++) {
                t.tick();
                for (int at : {0, 2}) CHECK_MSG(t[at]->playback(1).newest < moved - 0.0001 || all(at), "%d takes it that something rests", at);
            }
            CHECK(t[0]->playback(1).newest > moved && t[2]->playback(1).newest > moved);
            continue;
        }
        CHECK_EQ(frames.size(), size_t(3));
        for (int i : {2, 1, 0})
            if (i != late) t[1].link->send(kHost, Channel::Unreliable, frames[size_t(i)]);
        t.tick();
        CHECK_MSG(knows(t[0], 1, moved) == (late == None) && knows(t[2], 1, moved) == (late == None), "late: %d", late);
        if (late == None) continue;
        t[1].link->send(kHost, Channel::Unreliable, frames[size_t(late)]);
        t.tick();
        // The other one has got it in two parts, and could not tell if one of them was missing.
        CHECK_MSG(knows(t[0], 1, moved) && !knows(t[2], 1, moved), "late: %d", late);
        t.run(0.1);
        CHECK(t[2]->playback(1).newest > moved);
    }
}

TEST(Playback_ATimeIsPassedOnOnce) {
    Table t(3);
    for (Way& w : t.net.way) w.latency = 0;
    const EntityId id = thing(t, 1), other = thing(t, 1);
    LateFrame late(t, 1, "early");
    CHECK(stream(t[1], other, "early"));
    t.tick();
    // What moves then is lost on the way from the host to the other one.
    t.net.tap = [](PeerId from, PeerId, Channel, std::vector<u8>& frame) { return from != kHost || text(frame).find("it moves") == std::string::npos; };
    double moved = 0;
    t[1].plays = [&] {
        if (moved > 0 || !t[1]->network_tick()) return;
        moved = t[1]->host_time();
        CHECK(stream(t[1], id, "it moves"));
    };
    while (moved == 0) t.tick();
    t.tick();
    CHECK(knows(t[0], 1, moved) && pose(t[0], id) == "it moves");
    late.arrives();
    t.tick();
    CHECK(pose(t[2], other) == "early");
    CHECK(!knows(t[2], 1, moved) && pose(t[2], id) == "p0");
}

TEST(Give_PassesOnWhatTheGiverHasWritten) {
    Table t(3);
    const EntityId id = thing(t, 1);
    t.net.hold(1, 0, Channel::Unreliable);
    CHECK(stream(t[1], id, "last"));
    CHECK(t[1]->set_stream(id, 2, bytes("new field"), t[1]->host_time()));
    CHECK(give(t[1], id, 2));
    std::string at_once;
    t[2].on_said = [&](const std::string&) { at_once += pose(t[2], id) + "/" + text(t[2]->find(id)->stream(2)); };
    t.run(0.2);
    CHECK(at_once == "last/new field");
    CHECK_SAID(t[0], "owner 1:1: 1 -> 2");
    CHECK_SAID(t[2], "owner 1:1: 1 -> 2");
    CHECK(pose(t[0], id) == "last" && pose(t[1], id) == "last");
    t.net.release();
    check_quiet(t);
}

TEST(Give_TwiceInARowLosesNothing) {
    Table t(4);
    const EntityId id = thing(t, 0);
    // Nobody writes a value again: it sleeps.
    CHECK(give(t[0], id, 1) && give(t[0], id, 2) && give(t[0], id, 3));
    t.run(0.3);
    for (int p : {0, 1, 2, 3}) CHECK(pose(t[p], id) == "p0");
    CHECK(claim(t[1], id));
    while (owner(t[2], id) != 1) t.tick();
    CHECK(claim(t[2], id));
    t.run(0.3);
    for (int p : {0, 1, 2, 3}) CHECK(pose(t[p], id) == "p0");
    CHECK_EQ(owner(t[0], id), 2);
    t.net.lose(2);
    t.machines[2] = nullptr;
    t.run(0.1);
    t.join(2);
    t.run(0.3);
    CHECK(pose(t[2], id) == "p0");
    check_quiet(t);
}

TEST(Claim_BringsWhatTheFormerOwnerHadStreamedLast) {
    Table t(3);
    const EntityId id = thing(t, 1);
    CHECK(t[1]->set_stream(id, 2, bytes("bolt 0"), t[1]->host_time()));
    t.run(0.2);
    t[2].said.clear();
    // The host has a newer value than the one who claims; one field he writes himself.
    t.net.hold(0, 2, Channel::Unreliable);
    CHECK(stream(t[1], id, "p1"));
    CHECK(t[1]->set_stream(id, 2, bytes("bolt 1"), t[1]->host_time()));
    t.run(0.1);
    CHECK(claim(t[2], id));
    CHECK(stream(t[2], id, "mine"));
    t.run(0.2);
    CHECK_SAID(t[2], "stream 1:1.2 = bolt 1");
    for (int p : {0, 1, 2}) CHECK(pose(t[p], id) == "mine" && text(t[p]->find(id)->stream(2)) == "bolt 1");
    t.net.release();
    check_quiet(t);
}

TEST(Claim_OfOnesOwnThatIsRefusedKeepsTheStreams) {
    Table t(3);
    const EntityId id = thing(t, 1);
    t[0].approves = [](PeerId, std::span<Entity* const>, Bytes) { return false; };
    CHECK(stream(t[1], id, "before"));
    CHECK(claim(t[1], id));
    CHECK(t[1]->set_state(id, kA, bytes("undone")));
    CHECK(stream(t[1], id, "after"));
    CHECK(t[1]->set_stream(id, 2, bytes("more"), t[1]->host_time()));
    t.run(0.2);
    CHECK_SAID(t[1], "refused 1:1");
    CHECK(state(t[1], id) == "new" && pose(t[1], id) == "after");
    check_quiet(t);
}

TEST(Host_MayTakeAndEndWhatIsNotHis) {
    Table t(3);
    const EntityId a = thing(t, 1), b = thing(t, 1);
    CHECK(t[1]->set_state(a, kA, bytes("mine")));
    CHECK(stream(t[1], a, "p1"));
    CHECK(give(t[0], a, 0, "tidy"));
    CHECK(t[0]->despawn(b));
    CHECK_EQ(owner(t[0], a), 0);
    t.run(0.3);
    CHECK_SAID(t[0]);
    CHECK_SAID(t[1], "owner 1:1: 1 -> 0 (tidy)", "despawned 1:2");
    CHECK(state(t[1], a) == "new");
    CHECK_EQ(t[1]->stats().refused, u64(1));
    // From one client to another.
    CHECK(give(t[0], a, 1) && give(t[0], a, 2));
    t.run(0.3);
    CHECK_EQ(owner(t[1], a), 2);
    CHECK_SAID(t[1], "owner 1:1: 0 -> 1", "owner 1:1: 1 -> 2");
    // Nobody else may.
    CHECK(!give(t[1], a, 1) && !give(t[1], a, 0) && !t[1]->despawn(a) && !t[1]->set_state(a, kA, bytes("x")) && !stream(t[1], a, "x"));
    check_quiet(t);
}

TEST(Order_StateBeforeAChangeOfOwnerIsReadableWithIt) {
    Table t(3);
    const EntityId id = thing(t, 1);
    std::vector<std::string> seen;
    for (int p : {0, 1, 2})
        t[p].on_said = [&, p](const std::string& s) {
            if (s.starts_with("owner")) seen.push_back(testing::format("%d: %s | %s", p, s.c_str(), state(t[p], id).c_str()));
        };
    CHECK(t[1]->set_state(id, kA, bytes("in his hand")));
    CHECK(give(t[1], id, 2));
    t.run(0.2);
    CHECK(seen == (std::vector<std::string>{"0: owner 1:1: 1 -> 2 | in his hand", "2: owner 1:1: 1 -> 2 | in his hand"}));
    seen.clear();
    CHECK(t[2]->set_state(id, kA, bytes("back")));
    CHECK(give(t[2], id, 0));
    t.run(0.2);
    CHECK(seen == (std::vector<std::string>{"0: owner 1:1: 2 -> 0 | back", "1: owner 1:1: 2 -> 0 | back"}));
    seen.clear();
    CHECK(t[0]->set_state(id, kA, bytes("given")));
    CHECK(give(t[0], id, 1));
    t.run(0.2);
    CHECK(seen == (std::vector<std::string>{"1: owner 1:1: 0 -> 1 | given", "2: owner 1:1: 0 -> 1 | given"}));
    seen.clear();
    // State, then a claim of what is his already: it settles who was first.
    CHECK(t[1]->set_state(id, kA, bytes("kept")));
    CHECK(claim(t[1], id));
    CHECK(t[1]->set_state(id, kA, bytes("later")));
    t.run(0.2);
    CHECK(seen == (std::vector<std::string>{"0: owner 1:1: 1 -> 1 | kept", "2: owner 1:1: 1 -> 1 | kept"}));
    for (int p : {0, 1, 2}) CHECK(state(t[p], id) == "later");
    check_quiet(t);
}
