// What the interface promises when nothing special happens.
#include "table.hpp"

using namespace coop;
using namespace coop::rep;

TEST(Basic_SpawnedStateStreamsAndTheEndReachEverybody) {
    Table t(3);
    const FieldValue state[] = {{1, bytes("red")}, {2, bytes("full")}}, stream[] = {{1, bytes("p0")}};
    const EntityId id = t[1]->spawn(kThing, bytes("gun"), state, stream);
    CHECK_EQ(id, make_entity_id(1, 1));
    const Entity* mine = t[1]->find(id);
    REQUIRE(mine);
    CHECK_EQ(mine->owner, 1);
    CHECK(!mine->confirmed);
    CHECK(text(mine->state(1)) == "red" && text(mine->stream(1)) == "p0" && text(mine->info()) == "gun");
    t.run(0.2);
    CHECK(mine->confirmed);
    CHECK_SAID(t[0], "spawned 1:1");
    CHECK_SAID(t[1]);
    CHECK_SAID(t[2], "spawned 1:1");
    t.check_equal();

    const FieldValue both[] = {{2, bytes("empty")}, {3, bytes("open")}};
    CHECK(t[1]->set_state(id, both));
    CHECK(t[1]->set_state(id, 1, {}));
    CHECK(t[1]->set_stream(id, 1, bytes("p1"), t[1]->host_time()));
    t.run(0.2);
    CHECK_SAID(t[0], "state 1:1.2 = empty", "state 1:1.3 = open", "state 1:1.1 = ", "stream 1:1.1 = p1");
    CHECK_SAID(t[2], "state 1:1.2 = empty", "state 1:1.3 = open", "state 1:1.1 = ", "stream 1:1.1 = p1");
    CHECK_SAID(t[1]);
    t.check_equal();
    CHECK(t[2]->find(id)->state(1).empty());

    CHECK(t[1]->despawn(id));
    CHECK(!t[1]->find(id));
    t.run(0.2);
    CHECK_SAID(t[0], "despawned 1:1");
    CHECK_SAID(t[1]);
    CHECK_SAID(t[2], "despawned 1:1");
    CHECK_EQ(t[0]->stats().entities, size_t(0));
}

TEST(Basic_WhatCannotBeDoneReturnsFalseAndChangesNothing) {
    Table t(3);
    const EntityId his = thing(t, 1), fixture = t[0]->spawn(kFixture, {}), body = t[2]->spawn(kBody, {});
    t.run(0.2);
    for (auto& m : t.machines)
        if (m) m->said.clear();
    const Picture before = t.picture(0);
    const u64 operations = t[0]->stats().operations;
    Machine& m = t[2];

    // Not ours.
    CHECK(!m->set_state(his, kA, bytes("x")));
    CHECK(!stream(m, his, "x"));
    CHECK(!m->despawn(his));
    CHECK(!give(m, his, 0) && !give(m, his, 2));
    // Not there.
    for (EntityId nobody : {kNoEntity, make_entity_id(1, 77), make_entity_id(3, kMaxEntityCounter), ~EntityId(0)}) {
        CHECK(!m->find(nobody) && !m->despawn(nobody) && !claim(m, nobody) && !give(m, nobody, 0) && !stream(m, nobody, "x"));
        CHECK(!m->set_state(nobody, kA, bytes("x")));
        CHECK(nobody == kNoEntity || !m->send_event(nobody, 1, {}, Audience::others(), Delivery::Loose));
    }
    // Not for this kind.
    CHECK(m->spawn(kFixture, {}) == kNoEntity && m->spawn(0, {}) == kNoEntity && m->spawn(200, {}) == kNoEntity);
    CHECK(!claim(m, body));
    // Not to them.
    CHECK(!give(m, body, 2) && !give(m, body, 3) && !give(m, body, 200));
    CHECK(!t[0]->give({&fixture, 1}, 3));
    // Not such groups.
    const EntityId twice[] = {fixture, fixture}, half[] = {fixture, make_entity_id(0, 99)};
    CHECK(!m->claim({}) && !m->claim(twice) && !m->claim(half));
    CHECK(!m->claim(std::vector<EntityId>(kMaxGroup + 1, fixture)));
    // Not to ourselves, and not to somebody who is not there.
    CHECK(!m->send_event(body, 1, {}, Audience::owner(), Delivery::Ordered));
    CHECK(!m->send_event(kNoEntity, 1, {}, Audience::owner(), Delivery::Ordered));
    CHECK(!m->send_event(kNoEntity, 1, {}, Audience::one(2), Delivery::Ordered));
    CHECK(!m->send_event(kNoEntity, 1, {}, Audience::one(3), Delivery::Ordered));
    CHECK(!m->send_event(kNoEntity, 1, {}, Audience::one(200), Delivery::Loose));
    // Not a client, not again, not another world.
    CHECK_EQ(m->open_world({}), 0);
    for (int p : {0, 2}) CHECK(!t[p]->world_ready(t[p]->world()) && !t[p]->world_ready(77) && !t[p]->world_ready(0));

    // Too large.
    const std::string large(kMaxOperation + 1, 'x');
    const auto of = [&](size_t size) { return bytes(std::string_view(large).substr(0, size)); };
    CHECK_EQ(m->spawn(kThing, of(kMaxInfo + 1)), kNoEntity);
    CHECK_EQ(t[0]->spawn(kFixture, of(9)), kNoEntity);
    CHECK(!t[0]->set_state(fixture, kA, of(5)));
    CHECK(!m->set_state(body, kA, of(kMaxStateValue + 1)));
    std::vector<FieldValue> all;
    for (FieldId f = 1; f <= 9; f++) all.push_back({f, of(kMaxStateValue)});
    CHECK(!m->set_state(body, all));
    CHECK_EQ(m->spawn(kThing, {}, all), kNoEntity);
    const FieldValue pose{kA, of(kMaxStreamValue + 1)};
    CHECK(!m->set_stream(body, kA, pose.value, m->host_time()));
    CHECK_EQ(m->spawn(kThing, {}, {}, {&pose, 1}), kNoEntity);
    CHECK(!m->send_event(kNoEntity, 1, of(kMaxEventBytes + 1), Audience::others(), Delivery::Ordered));
    CHECK(!m->claim({&fixture, 1}, of(kMaxArgs + 1)));
    CHECK(!m->give({&body, 1}, 0, of(kMaxArgs + 1)));

    t.run(0.2);
    CHECK_EQ(t[0]->stats().operations, operations);
    CHECK(t.picture(0) == before);
    for (int p : {0, 1, 2}) CHECK_SAID(t[p]);
    check_quiet(t);
}

TEST(Basic_AsMuchAsFits) {
    Table t(3);
    const std::string large(kMaxStateValue, 'x');
    std::vector<FieldValue> state;
    for (FieldId f = 1; f <= 8; f++) state.push_back({f, bytes(large)});
    const EntityId heavy = t[1]->spawn(kThing, {}, state), id = thing(t, 1);
    REQUIRE(heavy != kNoEntity);
    for (int i = 0; i < 2; i++) {
        // The second time while the first is still under way.
        state.clear();
        for (FieldId f = 1; f <= kMaxStateFields; f++) state.push_back({f, bytes(i ? "b" : "a")});
        CHECK(t[1]->set_state(id, state));
        CHECK(!t[1]->set_state(id, FieldId(kMaxStateFields + 1), bytes("x")));
    }
    CHECK(t[1]->set_state(id, 1, {}));
    const std::string value(kMaxStreamValue, 'y');
    for (FieldId f = 1; f <= kMaxStreamBytes / kMaxStreamValue; f++) CHECK(t[1]->set_stream(id, f, bytes(value), t[1]->host_time()));
    CHECK(!t[1]->set_stream(id, 99, bytes(value), t[1]->host_time()));
    for (FieldId f = 1; f <= kMaxStreamFields; f++) CHECK(t[1]->set_stream(id, f, bytes("z"), t[1]->host_time()));
    CHECK(!t[1]->set_stream(id, kMaxStreamFields + 1, bytes("z"), t[1]->host_time()));
    check_quiet(t);
    // Sixty-four of them at once, with everything they have.
    std::vector<EntityId> group{id, heavy};
    while (group.size() < kMaxGroup) {
        std::vector<FieldValue> stream;
        for (FieldId f = 1; f <= kMaxStreamBytes / kMaxStreamValue; f++) stream.push_back({f, bytes(value)});
        group.push_back(t[1]->spawn(kThing, {}, {}, stream));
    }
    CHECK(t[1]->give(group, 2, bytes(std::string(kMaxArgs, 'z'))));
    check_quiet(t);
    CHECK_EQ(owner(t[0], group.back()), 2);
}

TEST(Basic_TheSameBytesAgainCostNothing) {
    Table t(3);
    const EntityId id = thing(t, 1, "red");
    CHECK(stream(t[1], id, "p1"));
    t.run(1);
    const Stats before = t[1]->stats(), at_host = t[0]->stats();
    const double time = t[1]->find(id)->stream_time(kA);
    for (int i = 0; i < 100; i++) {
        CHECK(t[1]->set_state(id, kA, bytes("red")) && t[1]->set_state(id, kB, {}));
        CHECK(stream(t[1], id, "p1") && t[1]->set_stream(id, kB, {}, t[1]->host_time()));
        t.tick();
    }
    CHECK_EQ(t[1]->stats().values, before.values);
    CHECK_EQ(t[1]->stats().ordered_bytes, before.ordered_bytes);
    CHECK_EQ(t[0]->stats().values, at_host.values);
    CHECK_EQ(t[1]->find(id)->stream_time(kA), time);
}

TEST(Basic_AStreamFieldCanGoAgain) {
    Table t(3);
    const EntityId id = thing(t, 1);
    CHECK(t[1]->set_stream(id, kB, bytes("round"), t[1]->host_time()));
    t.run(0.2);
    CHECK(t[1]->set_stream(id, kB, {}, t[1]->host_time()));
    t.run(0.2);
    CHECK_SAID(t[2], "stream 1:1.2 = round", "stream 1:1.2 = ");
    t.join(3);
    t.run(0.3);
    CHECK(claim(t[2], id));
    check_quiet(t);
    for (int p : {0, 1, 2, 3}) {
        int fields = 0;
        t[p]->find(id)->each_stream([&](FieldId, Bytes, double) { fields++; });
        CHECK_EQ(fields, 1);
        CHECK(t[p]->find(id)->stream(kB).empty());
    }
}

TEST(Basic_ALoopGoneWildEndsWhereItIs) {
    Table t(2);
    int made = 0;
    for (int i = 0; i < 100; i++) made += t[1]->spawn(kShell, {}) != kNoEntity;
    CHECK_EQ(made, 30);
    CHECK_EQ(complaints.size(), size_t(70));
    t.run(1);
    for (int i = 0; i < 100; i++) made += t[1]->spawn(kShell, {}) != kNoEntity;
    CHECK_MSG(made >= 39 && made <= 41, "%d", made);
    CHECK(t[1]->spawn(kThing, {}) != kNoEntity);
    complaints.clear();
    check_quiet(t);
}

TEST(Basic_TheLastValuesAreThereSoon) {
    // Four machines stop moving 21 fields each. When does everybody have everything?
    constexpr struct {
        double loss, half, most;  // of the messages; seconds
    } ways[] = {{0, 0.25, 0.25}, {0.1, 0.7, 1.1}, {0.3, 1.4, 2.5}, {0.5, 3, 5.5}};
    for (const auto& way : ways) {
        std::vector<double> took;
        for (u64 seed = 1; seed <= 20; seed++) {
            Table t(4, seed);
            for (int p : {1, 2, 3}) t.net.way[p] = {.latency = 0.05, .jitter = 0.05, .loss = way.loss};
            EntityId ids[4];
            for (int p = 0; p < 4; p++) ids[p] = t[p]->spawn(kThing, {});
            for (int i = 0; i < 300; i++) {
                for (int p = 0; p < 4; p++) {
                    const std::string value = std::to_string(i);
                    CHECK(stream(t[p], ids[p], value) && t[p]->set_stream(ids[p], FieldId(2 + i % 20), bytes(value), t[p]->host_time()));
                }
                t.tick();
            }
            const double end = t.net.now;
            const auto all_know = [&] {
                const Picture picture = t.picture(0);
                return pose(t[0], ids[3]) == "299" && t.picture(1) == picture && t.picture(2) == picture && t.picture(3) == picture;
            };
            while (!all_know() && t.net.now < end + 60) t.tick();
            took.push_back(t.net.now - end);
            check_quiet(t);
        }
        std::ranges::sort(took);
        std::printf("    %2.0f %% lost: %.2f s, in one of ten cases %.2f\n", 100 * way.loss, took[10], took[18]);
        CHECK(took[10] <= way.half && took[18] <= way.most);
    }
}

TEST(Basic_NewValuesFollowANewThingAtOnce) {
    // One round trip after the thing: the host waits to hear that it is known.
    Table t(2);
    double appeared = 0, waited = 0;
    t[1].on_said = [&](const std::string& s) {
        if (s.starts_with("spawned")) appeared = t.net.now;
        if (s.starts_with("stream") && appeared > 0) waited += t.net.now - std::exchange(appeared, 0);
    };
    for (int i = 0; i < 50; i++) {
        const EntityId id = t[0]->spawn(kThing, {});
        for (int k = 0; k < 21; k++) {
            CHECK(stream(t[0], id, std::to_string(k)));
            t.tick();
        }
    }
    CHECK_MSG(waited / 50 < 0.058, "%.1f ms", 1000 * waited / 50);
}

TEST(Basic_ASmallBudgetIsSharedByPriority) {
    Table t(2);
    std::vector<EntityId> ids;
    const std::string value(100, 'x');
    for (int i = 0; i < 100; i++) ids.push_back(t[0]->spawn(kThing, {}));
    t.run(1);
    t[0].urgency = [&](const Entity& e, PeerId) { return e.id == ids[42] ? 10.0f : 1.0f; };
    std::vector<int> heard(200);
    t[1].on_said = [&](const std::string& s) {
        if (s.starts_with("stream 0:")) heard[size_t(std::stoi(s.substr(9)))]++;
    };
    t.net.rate[1] = 20000;  // of the 380,000 that they would like
    for (int i = 0; i < 720; i++) {
        for (EntityId id : ids) CHECK(stream(t[0], id, std::to_string(i) + value));
        t.tick();
    }
    const int most = heard[size_t(counter_of(ids[42]))];
    heard[size_t(counter_of(ids[42]))] = heard[1];
    const auto [least, second] = std::ranges::minmax(std::span(heard).subspan(1, 100));
    CHECK_MSG(least >= 10 && second <= 25 && most > 5 * second, "%d to %d, the important one %d", least, second, most);
    t.net.rate[1] = 0;
    check_quiet(t);
}

TEST(Basic_AnEntityLargerThanItsShareGoesOnWhereItStopped) {
    for (double rate : {30000.0, 100000.0}) {
        Table t(3);
        const EntityId id = t[1]->spawn(kThing, {});
        t.run(0.2);
        t.net.rate[0] = t.net.rate[2] = rate;
        const std::string value(60, 'x');
        for (int i = 0; i < 720; i++) {
            for (FieldId f = 1; f <= 60; f++) CHECK(t[1]->set_stream(id, f, bytes(std::to_string(i) + value), t[1]->host_time()));
            t.tick();
            if (i < 200) continue;
            // All fields together are about 4 KB. None of them waits for more than a few rounds, on two ways.
            for (FieldId f = 1; f <= 60; f++)
                CHECK_MSG(t.net.now - t[2]->find(id)->stream_time(f) < 0.2 + 8 * 4200 / rate, "field %d is %.2f s old", f, t.net.now - t[2]->find(id)->stream_time(f));
        }
        t.net.rate[0] = t.net.rate[2] = 0;
        check_quiet(t);
    }
}

TEST(Basic_SomebodyWhoJoinsLateFindsEverything) {
    Table t(2);
    // More than one part of a snapshot, and things that have not moved for long.
    const std::string value(500, 'x');
    for (int i = 0; i < 2000; i++) {
        const std::string name = std::to_string(i);
        const FieldValue state[] = {{kA, bytes(value)}, {kB, bytes(name)}}, pose[] = {{kA, bytes(name)}};
        CHECK(t[i % 2]->spawn(kThing, bytes(name), state, pose) != kNoEntity);
    }
    t.run(20);
    Machine& m = t.join(2);
    int found = 0;
    m.on_said = [&](const std::string& s) { found += s.starts_with("spawned"); };
    m.loading = 3;
    t.run(1);
    CHECK_EQ(t[0]->phase(2), PeerPhase::Loading);
    CHECK_EQ(t[1]->phase(2), PeerPhase::Loading);
    CHECK(text(m->world_description()) == "one" && !m->in_world() && !m->find(make_entity_id(0, 1)));
    CHECK_EQ(m->spawn(kThing, {}), kNoEntity);
    CHECK(!give(t[0], make_entity_id(0, 1), 2));
    t.run(3);
    CHECK_EQ(found, 2000);
    for (int p : {0, 1, 2}) CHECK_EQ(t[p]->phase(2), PeerPhase::InWorld);
    CHECK_EQ(m->phase(1), PeerPhase::InWorld);
    check_quiet(t);
}

TEST(Basic_NobodyIsHereYet) {
    MemoryNet net(1);
    Machine host(net, kHost), guest(net, 1);
    const auto run = [&](double seconds) {
        for (const double end = net.now + seconds; net.now < end; net.now += 1.0 / 72) host.frame(), guest.frame();
    };
    run(1);
    // The guest is connected, but there is no world.
    CHECK(!host->in_world() && host->world() == 0 && host->phase(1) == PeerPhase::Joining && host->phase(2) == PeerPhase::Absent);
    CHECK(!guest->in_world() && guest->world() == 0 && !guest->world_ready(0));
    CHECK(host->spawn(kThing, {}) == kNoEntity && guest->spawn(kThing, {}) == kNoEntity);
    CHECK(!host->send_event(kNoEntity, 1, {}, Audience::others(), Delivery::Ordered));
    CHECK_SAID(host, "joined 1");
    CHECK_SAID(guest);
    host->open_world(bytes("one"));
    CHECK(host->in_world() && host->spawn(kThing, {}) != kNoEntity);
    run(1);
    CHECK(guest->in_world() && guest->find(make_entity_id(0, 1)));
    CHECK_SAID(host, "world 1");
    CHECK_SAID(guest, "world 1", "spawned 0:1");
}

TEST(Basic_TheSessionIsOver) {
    Table t(3);
    const EntityId id = thing(t, 1, "red");
    t.net.lose(1);
    t.run(0.1);
    Machine& m = t[1];
    CHECK_SAID(m, "ended");
    CHECK_SAID(t[0], "owner 1:1: 1 -> 0", "left 1");
    CHECK_SAID(t[2], "owner 1:1: 1 -> 0", "left 1");
    // It can still be read, and nothing can be changed.
    CHECK(state(m, id) == "red" && !m->in_world());
    CHECK(!m->set_state(id, kA, bytes("x")) && !stream(m, id, "x") && !claim(m, id) && !give(m, id, 0) && !m->despawn(id));
    CHECK(m->spawn(kThing, {}) == kNoEntity && !m->send_event(id, 1, {}, Audience::host(), Delivery::Loose));
    m.link->flush(0);
    t.run(0.5);
    CHECK_SAID(m);
    CHECK_EQ(t[0]->phase(1), PeerPhase::Absent);
    t.machines[1] = nullptr;
    check_quiet(t);
}

TEST(Basic_EventsReachWhomTheyAreFor) {
    for (Delivery how : {Delivery::Ordered, Delivery::Loose}) {
        Table t(4);
        const EntityId id = thing(t, 1);
        const auto hear = [&](std::array<const char*, 4> expected) {
            t.run(0.2);
            for (int p = 0; p < 4; p++) {
                if (expected[size_t(p)])
                    CHECK_SAID(t[p], expected[size_t(p)]);
                else
                    CHECK_SAID(t[p]);
            }
        };
        CHECK(t[1]->send_event(id, 7, bytes("bang"), Audience::others(), how));
        const char* bang = "event 7 about 1:1 from 1 (bang)";
        hear({bang, nullptr, bang, bang});
        CHECK(t[2]->send_event(id, 8, {}, Audience::owner(), how));
        hear({nullptr, "event 8 about 1:1 from 2", nullptr, nullptr});
        CHECK(t[2]->send_event(kNoEntity, 9, {}, Audience::one(3), how));
        hear({nullptr, nullptr, nullptr, "event 9 from 2"});
        CHECK(t[3]->send_event(kNoEntity, 9, {}, Audience::host(), how));
        hear({"event 9 from 3", nullptr, nullptr, nullptr});
        CHECK(t[0]->send_event(kNoEntity, 9, {}, Audience::others(), how));
        hear({nullptr, "event 9 from 0", "event 9 from 0", "event 9 from 0"});
        check_quiet(t);
    }
}

TEST(Basic_TheNetworkTickAtAnyFrameRate) {
    net::Random random(3);
    for (int rate : {20, 30, 36, 60, 72, 80, 90, 120}) {
        for (double shaking : {0.0, 0.3}) {
            MemoryNet net(1);
            Machine host(net, kHost);
            host.busy = 0.8 / rate;
            net.now = 100;
            const double start = net.now;
            int ticks = 0, since = 0, longest = 0, shortest = 1000;
            for (int i = 0; i < 20 * rate; i++) {
                net.now = start + (i + shaking * random.between(-0.5, 0.5)) / rate;
                host.frame();
                since++;
                if (!host->network_tick()) continue;
                if (ticks++ > 0) longest = std::max(longest, since), shortest = std::min(shortest, since);
                since = 0;
            }
            const double per_second = ticks / 20.0, frames = rate / 36.0;
            CHECK_MSG(std::fabs(per_second - std::min(rate, 36)) < 1, "%d Hz: %.1f ticks", rate, per_second);
            const int slack = shaking > 0 && rate % 36 != 0 ? 1 : 0;
            CHECK_MSG(shortest >= std::max(1, int(frames) - slack) && longest <= int(std::ceil(frames)) + slack, "%d Hz: every %d to %d frames", rate, shortest, longest);
        }
    }
}

TEST(Basic_AListCanChangeWhileItIsVisited) {
    Table t(2);
    for (int i = 0; i < 10; i++) CHECK(t[1]->spawn(kThing, {}) != kNoEntity);
    t.run(0.2);
    for (int p : {1, 0}) {
        int visited = 0;
        std::vector<EntityId> made;
        t[p]->each(kThing, [&](Entity& e) {
            visited++;
            t[p]->each(kThing, [&](Entity& other) {
                if (counter_of(other.id) == counter_of(e.id) + 1) t[p]->despawn(other.id);
            });
            // One for each: whoever met them as well would never come to an end.
            CHECK(std::find(made.begin(), made.end(), e.id) == made.end());
            if (made.size() < 50) made.push_back(t[p]->spawn(kThing, {}));
        });
        CHECK_MSG(visited >= 3 && visited <= 13, "%d", visited);
        t.run(0.2);
    }
    check_quiet(t);
}

TEST(Basic_WhatHasEndedCanBeReadInTheCallback) {
    Table t(2);
    const EntityId id = thing(t, 1, "red");
    const Entity* e = t[0]->find(id);
    std::string last;
    t[0].on_said = [&](const std::string& s) {
        if (s == "despawned 1:1") last = text(e->state(kA)) + text(e->stream(kA)) + (t[0]->find(id) ? "" : " gone");
    };
    CHECK(t[1]->despawn(id));
    t.run(0.2);
    CHECK_EQ(last, "redp0 gone");
}

TEST(Basic_WhatTheHostHasSaidLast) {
    // What a client has done and not heard back about can be read at once, and beside it what counts if everything ends now: that is the same for all.
    for (const bool world_ends : {false, true}) {
        Table t(3);
        const EntityId given = thing(t, 1, "red"), taken = thing(t, 1, "green");
        t.run(0.3);
        const Entity *hers = t[1]->find(given), *his = t[2]->find(taken);
        CHECK(t[1]->set_state(given, kA, bytes("blue")) && give(t[1], given, 2) && claim(t[2], taken));
        const auto as_done = [&] { return hers->owner == 2 && text(hers->state(kA)) == "blue" && his->owner == 2; };
        const auto as_told = [&] { return hers->told_owner() == 1 && text(hers->told_state(kA)) == "red" && his->told_owner() == 1 && text(his->told_state(kA)) == "green"; };
        CHECK(as_done() && as_told());
        if (!world_ends) {
            t.run(0.3);
            CHECK(as_done() && hers->told_owner() == 2 && text(hers->told_state(kA)) == "blue" && his->told_owner() == 2);
            CHECK(hers->told_state(77).empty());
            continue;
        }
        // In the same moment the host has opened the next world. In the callback the old one can still be read.
        t[0]->open_world(bytes("two"));
        int heard = 0;
        for (int p : {1, 2})
            t[p].on_said = [&, p](const std::string& s) {
                if (s != "world 2") return;
                heard++;
                if (p == 1) CHECK(hers->owner == 2 && hers->told_owner() == 1 && text(hers->told_state(kA)) == "red");
                else CHECK(his->owner == 2 && his->told_owner() == 1);
            };
        t.run(0.3);
        CHECK_EQ(heard, 2);
    }
}

TEST(Basic_WhatALeaverHasNotHeard) {
    // She claims something of the host's, and a moment later her connection is gone for good. When her things are passed on the host can still ask whether she has known that it was hers.
    int knew = 0, never_heard = 0;
    for (int frames = 0; frames < 14; frames++) {
        Table t(2);
        const EntityId id = thing(t, 0);
        t.net.way[1].latency = 0.04;
        CHECK(claim(t[1], id));
        Epoch hers = 0;
        for (int i = 0; i < frames; i++) {
            t.tick();
            if (owner(t[0], id) == 1) hers = t[0]->find(id)->epoch;
        }
        const bool has_heard = t[1]->find(id)->told_owner() == 1;
        t[0].on_said = [&](const std::string& s) {
            if (s != "owner 0:1: 1 -> 0") return;
            const bool said_so = t[0]->seen_by(1) >= hers;
            CHECK_MSG(has_heard || !said_so, "%d frames: she has not heard of it", frames);
            (said_so ? knew : never_heard)++;
        };
        t.net.lose(1);
        t.run(0.1);
        CHECK_EQ(owner(t[0], id), 0);
        CHECK_EQ(t[0]->seen_by(1), OpNumber(0));
    }
    CHECK_MSG(knew > 2 && never_heard > 2, "%d times she has known it, and %d times not", knew, never_heard);
}
