// What anybody has explored is open for all: who joins late, who was gone, who sits in his tube, who was away when the level ended, the next level, the feature
// off and on.
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <new>

#include "party.hpp"

namespace {
std::atomic<long long> g_allocations{0};
}  // namespace

// New memory is full of rubbish, so that what was never set does not happen to be zero.
void* operator new(std::size_t size) {
    g_allocations++;
    void* p = std::malloc(size ? size : 1);
    if (!p) throw std::bad_alloc();
    std::memset(p, 0xA5, size);
    return p;
}
void operator delete(void* p) noexcept { std::free(p); }
void* operator new[](std::size_t size) { return operator new(size); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

using namespace map_test;

namespace {

/// Some evenings with other dice.
template <class F>
void evenings(int count, F&& f) {
    for (u64 seed = 1; seed <= u64(count); seed++) f(seed);
}

}  // namespace

TEST(Open_WhereAnybodyWentIsOpenForAll) {
    evenings(20, [](u64 seed) {
        In p(2 + int(seed % 3), seed % 2 ? kHome : kFarAway, seed, {seed, {}, i32(seed)});
        p.walk_about(20);
        p.same("after a walk");
        CHECK(p.at(0).open_.count() > 20);
    });
}

TEST(Open_MineAtOnce) {
    In p(2, kFarAway);
    p.each_frame = [&] {
        for (auto& m : p.machines) CHECK(m->book.open_.has(m->book.at));
    };
    p.walk_about(10);
    // A place that a friend has opened long ago is not new for my game: it reckons nothing.
    p.each_frame = {};
    p.walk(0, 30), p.run(2);
    const int sums = p.at(1).sums;
    p.walk(1, 30), p.run(2);
    CHECK_EQ(p.at(1).sums, sums);
}

TEST(Open_LateJoinerInOneGo) {
    Party p(3);
    p[0].open_session(), p[1].join();
    p[0].go_to(kFirst);
    REQUIRE(p.everybody_plays());
    for (int place = 0; place < 60; place++) p.walk(place % 2, place);
    p.run(1);
    p[2].join();
    REQUIRE(p.until([&] { return p[2].plays(); }));
    p.run(0.5);
    p.same("he has come late");
    CHECK_EQ(p.at(2).opened, 1);
    CHECK_EQ(p.at(2).sums, 2);  // and one for the start room, which his own game opens
}

TEST(Open_NotBeforeHeIsOut) {
    // (Book::open says it when there is no record.)
    Party p(2);
    p[0].open_session(), p[1].join();
    p[1].stays_in = true;
    p[0].go_to(kFirst);
    REQUIRE(p.until([&] { return p[0].plays(); }));
    for (int place = 0; place < 30; place++) p.walk(0, place);
    p.run(2);
    CHECK_EQ(p.at(1).opened, 0);
    p[1].stays_in = false;
    p.same("he is out");
    CHECK_EQ(p.at(1).opened, 1);
}

TEST(Open_TheHostIsStillInHisTube) {
    Party p(2);
    p[0].open_session(), p[1].join();
    p[0].stays_in = true;
    p[0].go_to(kFirst);
    REQUIRE(p.until([&] { return p[1].plays(); }));
    for (int place = 0; place < 30; place++) p.walk(1, place);
    p.run(1);
    CHECK_EQ(p[0].heard > 0, true);
    p[0].stays_in = false;
    p.run(1);
    CHECK_EQ(p.at(0).open_.count(), 30);
    CHECK(p[0].heard <= 30);  // nobody had to say anything twice
    p.same("the host is out");
}

TEST(Open_BringsAlongWhatHeFoundAlone) {
    evenings(6, [](u64 seed) {
        In p(3, kHome, seed);
        p.walk_about(5);
        // His connection is gone. He walks on for a minute, and so do the others.
        p[1].lose();
        for (int place = p.at(1).size - 15; place < p.at(1).size; place++) p.walk(1, place);
        const Bits alone = p.at(1).walked;
        p.walk_about(5);
        const Bits before = p.at(1).walked | alone;
        // He is back: his game makes the level anew, and it is closed.
        p[1].join();
        REQUIRE(p.until([&] { return p[1].plays(); }));
        CHECK_EQ(p.at(1).opened, 0);
        p.run(6);
        for (auto& m : p.machines) CHECK_MSG(!(before - m->book.open_).any(), "machine %d lacks %d of what he had found", m->number, (before - m->book.open_).count());
        p.same("he is back", false);
    });
}

/// The connection is gone again before the world is open for him: the first time that he comes, or when he comes back. He is let out of his tube after a while and
/// looks around alone.
TEST(Open_LostBeforeTheWorldWasOpen) {
    for (const bool was_here : {false, true}) {
        Party p(2);
        p[0].open_session();
        if (was_here) p[1].join();
        p[0].go_to(kFirst);
        REQUIRE(p.everybody_plays());
        p.run(0.5);
        if (was_here) p.walk(1, 10), p.run(1), p[1].lose(), p.run(0.2);
        const Bits before = p.at(1).walked;
        const u32 visit = p[1].visit();
        p[1].join();
        // He hears of the world and loads its level. Nothing more comes.
        REQUIRE(p.until([&] { return p[1].registry->world() != 0; }));
        p.net.outage(1, 60);
        REQUIRE(p.until([&] { return p[1].visit() != visit && p.at(1).record; }));
        p.run(0.5);
        CHECK(!p[1].plays());
        CHECK_MSG(!(before - p.at(1).open_).any(), "what he had found before is shut for him");
        for (int place = 30; place < 36; place++) p.walk(1, place);
        p.run(1);
        const Bits found = p.at(1).walked;
        p[1].lose();
        for (int place = 36; place < 40; place++) p.walk(1, place);
        const Bits alone = before | found | p.at(1).walked;
        p.net.outage(1, 0);
        p[1].join();
        REQUIRE(p.until([&] { return p[1].plays(); }, 90));
        p.run(6);
        for (auto& m : p.machines) CHECK_MSG(!(alone - m->book.open_).any(), "was here before %d: machine %d lacks %d of the %d that he had found", was_here, m->number, (alone - m->book.open_).count(), alone.count());
    }
}

/// Everybody goes through the end of a level by himself, and his game reckons his results out of its own book. Whoever comes to it later than the host has all of
/// it open that they have seen together.
TEST(Open_WhoComesLaterToTheEndOfTheLevel) {
    enum class He { SleptThroughIt, WasCutOff, HadLostTheConnection, WasStillLoading, WasInHisTube, StoodBesideHim };
    for (const He he : {He::SleptThroughIt, He::WasCutOff, He::HadLostTheConnection, He::WasStillLoading, He::WasInHisTube, He::StoodBesideHim})
        for (const rep::Way way : {kHome, kFarAway}) {
            Party p(2, way);
            Machine& m = p[1];
            m.loads = he == He::WasStillLoading ? 8 : 1;
            m.stays_in = he == He::WasInHisTube;
            p[0].open_session(), m.join();
            p[0].go_to(kFirst);
            REQUIRE(p.until([&] { return p[0].plays() && (he == He::WasStillLoading || !m.registry->world() || m.stands_in() == kFirst); }));
            p.run(1.5);
            const int all = p.at(0).size;
            for (int place = 0; place < all / 2; place++) p.walk(m.book.record ? place % 2 : 0, place);
            p.run(1);
            if (he == He::SleptThroughIt) m.frozen = true;
            if (he == He::SleptThroughIt || he == He::WasCutOff) p.net.outage(1, 5);
            if (he == He::HadLostTheConnection) m.lose();
            for (int place = all / 2; place < all; place++) p.walk(0, place);
            CHECK_EQ(p.at(0).open_.count(), all);
            p[0].go_to(kSecond);  // in the same frame as his last step
            p.run(1.5);
            CHECK(!m.results || he == He::StoodBesideHim);
            m.frozen = m.stays_in = false;
            if (he == He::HadLostTheConnection) m.join();
            REQUIRE_MSG(p.until([&] { return m.results.has_value(); }), "case %d", int(he));
            CHECK_MSG(m.results->open.count() == all, "case %d: he goes through the end of the level with %d of its %d places open", int(he), m.results->open.count(), all);
            // The next one is shut for him too.
            REQUIRE(p.everybody_plays());
            p.run(2);
            for (auto& each : p.machines) CHECK_EQ(each->book.open_.count(), 1);
            CHECK_EQ(m.book.opened, 0);
        }
}

/// What the host says at the end counts for that level alone, and only when he keeps what is open.
TEST(Open_TheLastWordAboutALevel) {
    In p(2);
    p.walk_about(4);
    p.run(1);
    const int open = p.at(0).open_.count();
    REQUIRE(open > 5);
    const std::vector<u8> all = p[0].core.at_the_end();
    Bits said;
    const map::Level first{kFirst.run, kFirst.stage, p[0].plan(), p.at(0).size};
    CHECK(map::read(all, first, said) == map::Heard::Good && said == p.at(0).open_);
    CHECK(p[1].core.at_the_end().empty());  // that is for the host to say
    // Of the same stage of another run, of another plan, and nothing at all.
    p[1].lose();
    p[1].core.ended({kFirst.run + 1, kFirst.stage}, all);
    p[1].core.ended({kFirst.run, {0, 3}}, all);
    p.at(1).open_ = {}, p[1].core.ended({kFirst.run, kFirst.stage}, {});
    std::vector<u8> other = all;
    other[0] ^= 1;
    p[1].core.ended({kFirst.run, kFirst.stage}, other);
    CHECK_EQ(p.at(1).opened + p.at(1).open_.count(), p.at(1).opened);
    p[0].switch_off();
    CHECK(p[0].core.at_the_end().empty());
    p[0].switch_on();
    CHECK(p[0].core.at_the_end().empty());  // before he has begun again
    p.run(0.1);
    CHECK(p[0].core.at_the_end() == all);
}

/// His game throws while it opens what somebody else has explored. It is tried again, without a step of his own.
TEST(Open_OnceMoreAfterAFailure) {
    In p(2);
    p.at(1).fails = 2;
    p.walk(0, 20);
    p.run(1);
    CHECK_EQ(p[1].failures, 2);
    CHECK(p.at(1).open_.has(20));
    CHECK_EQ(p.at(1).opened, 1);
}

TEST(Open_AWatcherBringsNothingAlong) {
    In p(2);
    p[1].lose();
    p.at(1).may = false;  // he is dead, and walks about
    for (int place = 20; place < 40; place++) p.walk(1, place);
    p[1].join();
    REQUIRE(p.until([&] { return p[1].plays(); }));
    p.run(6);
    CHECK_EQ(p.at(0).open_.count(), 1);
}

TEST(Open_WhereHeLiesDeadCountsWhenHeIsUpAgain) {
    In p(2);
    p.at(1).may = false;
    p.walk(1, 25), p.run(1);
    CHECK(!p.at(0).open_.has(25) && !p.at(1).open_.has(25));
    p.at(1).may = true;  // here, and he has not moved
    p.run(1);
    CHECK(p.at(0).open_.has(25) && p.at(1).open_.has(25));
}

TEST(Open_NextLevelIsClosed) {
    evenings(4, [](u64 seed) {
        In p(3, seed % 2 ? kHome : kFarAway, seed);
        p.walk_about(6);
        if (seed == 2) p[0].loads = 0.001;  // the host has no frame between the two levels
        if (seed == 3) p[1].loads = 3;
        p[0].go_to(kSecond);
        // Until the last one is there nobody has gone anywhere.
        REQUIRE(p.everybody_plays());
        p.run(3);
        for (auto& m : p.machines) {
            CHECK_MSG(m->book.open_.count() == 1, "machine %d has %d places open at the start of the second level", m->number, m->book.open_.count());
            CHECK_EQ(m->book.opened, 0);
        }
        p.walk_about(6);
        p.same("in the second level");
    });
}

TEST(Open_NextLevelOfTheSameShapeIsClosed) {
    // Two stages can have the same number of places, and even the same plan: with the dice of a test, or the bridge.
    In p(2);
    p.walk_about(6);
    p[0].go_to({kFirst.run, {0, 1}, kFirst.seed});
    REQUIRE(p.everybody_plays());
    p.run(2);
    for (auto& m : p.machines) CHECK_EQ(m->book.open_.count(), 1);
}

TEST(Open_ARunBegunAnewIsClosed) {
    In p(2);
    p.walk_about(6);
    p[0].go_to({kFirst.run + 1, kFirst.stage, kFirst.seed});
    REQUIRE(p.everybody_plays());
    p.run(2);
    for (auto& m : p.machines) CHECK_EQ(m->book.open_.count(), 1);
    p.walk_about(6);
    p.same("the run was begun anew");
}

TEST(Open_AnotherPlan) {
    // That should never be: whoever has built another level is sent home. Until then nothing is opened by a list that is not his.
    Party p(3);
    p[2].builds_another = true;
    p[0].open_session(), p[1].join(), p[2].join();
    p[0].go_to(kFirst);
    REQUIRE(p.everybody_plays());
    for (int place = 0; place < 20; place++) p.walk(place % 2, place), p.walk(2, 40 + place);
    p.run(6);
    CHECK_EQ(p.at(0).open_.count(), 20);
    CHECK_EQ(p.at(1).open_.count(), 20);
    CHECK_EQ(p.at(2).opened, 0);
    CHECK_EQ(g_warnings.size(), 1u);  // once, whatever comes
    g_warnings.clear();
}

TEST(Open_OffAndOnAtTheHost) {
    In p(3);
    p.walk_about(5);
    p.same("before");
    const int messages = p[0].heard;
    p[0].switch_off();
    p.run(1);
    CHECK_EQ(p[1].field().size(), 0u);  // so they know that nobody listens
    CHECK(!p[1].core.shared());
    p.walk_about(5);
    CHECK_EQ(p[0].heard, messages);
    p[0].switch_on();
    p.run(1);
    CHECK(p[1].core.shared());
    p.same("it is on again");
}

TEST(Open_OffAndOnAtAGuest) {
    In p(3);
    p.walk_about(5);
    p.same("before");
    p[1].switch_off();
    p.run(0.1);
    const Bits had = p.at(1).open_;
    p.walk_about(5);
    p.run(2);
    CHECK(!(p.at(1).open_ - had - p.at(1).walked).any());  // what he sees is his own now
    p[1].switch_on();
    p.same("it is on again");
}

TEST(Open_ANewWorldForTheLevelThatStands) {
    // "scene" goes off and on at the host: a new world and a new run entity, for the level in which everybody stands. The guests load it again.
    In p(2);
    p.walk_about(5);
    p.same("before");
    const Bits had = p.at(0).open_;
    p[0].go_to(kFirst, true);
    p.run(0.3);
    CHECK(p[0].field().size() > 0);  // the host has said it all to the new one
    REQUIRE(p.everybody_plays());
    p.same("in the new world", false);
    CHECK(!(had - p.at(1).open_).any());
}

TEST(Open_TheHostHadGoneThroughItAlone) {
    // He opens his game in the middle of a level that he has begun alone.
    Party p(2);
    p[0].open_session();
    p[0].go_to(kFirst);
    REQUIRE(p.everybody_plays());
    p[0].lose();
    for (int place = 0; place < 40; place++) p.walk(0, place);
    p[0].open_session();
    p[0].go_to(kFirst, true);
    p[1].join();
    REQUIRE(p.everybody_plays());
    p.run(2);
    CHECK_EQ(p.at(1).open_.count(), 40);
}

TEST(Open_SaidOnce) {
    In p(3);
    p.walk_about(20);
    p.run(6);
    const int walked = p.at(1).walked.count() + p.at(2).walked.count();
    CHECK_MSG(p[0].heard <= walked, "%d messages for %d places", p[0].heard, walked);
    CHECK(p[0].heard > 10);
    // At rest nobody says anything.
    const int before = p[0].heard;
    const u64 operations = p[0].registry->stats().operations;
    p.run(20);
    CHECK_EQ(p[0].heard, before);
    CHECK_EQ(p[0].registry->stats().operations, operations);
}

TEST(Open_AskedAgain) {
    // What he has said is lost, whatever the reason: he says it again until he sees it among what is open.
    In p(2);
    p[0].off = true;  // (for the messages only: its field stays, as with a host who is stuck)
    p.walk(1, 20), p.run(1);
    CHECK(!p.at(0).open_.has(20));
    p[0].off = false;
    p.run(3.5);
    CHECK(p.at(0).open_.has(20));
    p.same("he has said it again");
}

/// The host's "scene" has given up: his level belongs to no world any more, and he does not hear what is said about it. He takes the field away, or they would
/// say the same every three seconds.
TEST(Open_NobodyAsksAHostWhoDoesNotListen) {
    In p(2);
    p.walk_about(3);
    p.run(4);
    p[0].scene_off = true;
    p.run(1);
    CHECK_EQ(p[1].field().size(), 0u);
    const int before = p[0].heard;
    p.walk(1, 40);
    p.run(30);
    CHECK_EQ(p[0].heard, before);
    CHECK(p.at(1).open_.has(40));
    p[0].scene_off = false;
    p.same("it is on again");
}

TEST(Open_AHeadsetThatIsOffIsNotAskedAgainAndAgain) {
    In p(2);
    const int before = p[0].heard;
    p[0].frozen = true;
    p.net.outage(1, 20);
    p.walk(1, 20);
    p.run(20);
    p[0].frozen = false;
    p.run(3);
    CHECK_MSG(p[0].heard - before <= 2, "%d messages for one place", p[0].heard - before);
    p.same("he has put it on again");
}

TEST(Open_Repaired) {
    // The registry was replaced as a whole: what was on its way can be gone.
    In p(2);
    p.walk(1, 20);
    p[1].core.repaired();
    p.run(0.5);
    p.same("repaired");
}

TEST(Open_DamagedBytes) {
    Book book;
    book.build(90);
    Level level{.run = 1, .stage = {}, .plan = 0x12345678, .size = 90};
    Bits some;
    for (int i : {0, 7, 8, 63, 64, 89}) some.add(i);
    const map::Message message(level, some);
    const Bytes good = message;
    CHECK_EQ(good.size(), 4u + 12u);
    Bits back;
    CHECK(map::read(good, level, back) == map::Heard::Good && back == some);
    CHECK(map::read({}, level, back) == map::Heard::Nothing && !back.any());

    // Too short, too long, places behind the end, another plan.
    for (size_t n = 1; n < good.size(); n++) CHECK(map::read(good.subspan(0, n), level, back) == map::Heard::Wrong && !back.any());
    std::vector<u8> bytes(good.begin(), good.end());
    bytes.push_back(0);
    CHECK(map::read(bytes, level, back) == map::Heard::Wrong);
    bytes.pop_back();
    bytes.back() |= 0x04;  // place 90
    CHECK(map::read(bytes, level, back) == map::Heard::Wrong && !back.any());
    bytes.assign(good.begin(), good.end());
    bytes[2] ^= 1;
    CHECK(map::read(bytes, level, back) == map::Heard::Wrong);

    // Anything at all: never a place that the level does not have.
    net::Random random(3);
    for (int i = 0; i < 20000; i++) {
        bytes.resize(size_t(random.below(40)));
        for (u8& b : bytes) b = u8(random.next());
        if (bytes.size() >= 4 && random.chance(0.8)) std::memcpy(bytes.data(), good.data(), 4);
        if (map::read(bytes, level, back) != map::Heard::Good) CHECK(!back.any());
        else
            for (int k = level.size; k < Bits::kMost; k++) CHECK(!back.has(k));
    }

    // From a guest over the network: it changes nothing, and one line says it.
    In p(2);
    p[1].registry->send_event(rep::kNoEntity, game::kOpened, bytes = {1, 2, 3}, rep::Audience::host(), rep::Delivery::Ordered);
    p[1].registry->send_event(rep::kNoEntity, game::kOpened, bytes = {}, rep::Audience::host(), rep::Delivery::Ordered);
    p.run(1);
    CHECK_EQ(p.at(0).open_.count(), 1);
    CHECK_EQ(g_warnings.size(), 1u);
    g_warnings.clear();
}

TEST(Open_TheLargestLevelFits) {
    Level level{.run = 1, .stage = {}, .plan = 9, .size = Bits::kMost};
    Bits all;
    for (int i = 0; i < Bits::kMost; i++) all.add(i);
    CHECK_EQ(all.count(), Bits::kMost);
    Bits back;
    CHECK(map::read(map::Message(level, all), level, back) == map::Heard::Good && back == all);
    CHECK_EQ(Bytes(map::Message(level, all)).size(), 132u);
}

TEST(Open_NoAllocation) {
    In p(2);
    p.walk_about(5);
    p.run(6);
    for (auto& m : p.machines) {
        const long long before = g_allocations;
        for (int i = 0; i < 500; i++) {
            m->core.update(m->now() + i * Party::kFrame, m->visit(), m->here(), m->says());
            m->core.late();
        }
        CHECK_EQ(g_allocations - before, 0);
    }
}

TEST(Open_AloneNothingIsTouched) {
    Party p(1);
    p[0].book.build(80);
    p[0].book.out = true;
    for (int place = 0; place < 40; place++) p.walk(0, place);
    CHECK_EQ(p.at(0).opened, 0);
    CHECK_EQ(p.at(0).sums, 40);
    CHECK_EQ(p[0].core.open().count(), 0);
}

/// The host's session is over, or his network was gone, and he opens a new one in the level that stands. The others have explored alone meanwhile, and so has he.
TEST(Open_TheHostOpensAgainInTheSameLevel) {
    evenings(20, [](u64 seed) {
        In p(3, seed % 2 ? kHome : kFarAway, seed);
        p.walk_about(4);
        for (int i : {1, 2, 0}) p[i].lose();
        p.walk_about(3);
        Bits all;
        for (auto& m : p.machines) all |= m->book.walked;
        p[0].open_session();
        p[0].go_to(kFirst, true);
        p[1].join();
        p.walk_about(1);
        p[2].join();
        REQUIRE(p.everybody_plays());
        p.run(8);
        for (auto& m : p.machines) {
            CHECK_MSG(m->book.open_ == p.at(0).open_, "evening %d: machine %d has %d places open, the host %d", int(seed), m->number, m->book.open_.count(), p.at(0).open_.count());
            CHECK_MSG(!(all - m->book.open_).any(), "evening %d: machine %d lacks %d places", int(seed), m->number, (all - m->book.open_).count());
        }
    });
}

/// Whatever happens in an evening, in any order: at rest all have the same, and nothing that anybody has walked in this level is lost.
TEST(Open_ByChance) {
    evenings(60, [](u64 seed) {
        net::Random dice(seed * 977);
        const int count = 2 + dice.below(3);
        rep::Way way{.latency = dice.between(0.003, 0.12), .jitter = dice.between(0, 0.03), .loss = dice.between(0, 0.05)};
        In p(count, way, seed, {seed << 8, {}, i32(seed)});
        Where where = p[0].stands_in();
        Bits all;  // of this level
        for (int step = 0; step < 14; step++) {
            p.walk_about(dice.between(0.05, 4));
            for (auto& m : p.machines)
                if (m->stands_in() == where && !m->off) all |= m->book.walked;
            const int who = 1 + dice.below(count - 1);
            switch (dice.below(7)) {
                case 0:
                    p[who].lose();
                    p.walk_about(dice.between(0, 3));
                    if (p[who].stands_in() == where && !p[who].off) all |= p.at(who).walked;
                    p[who].join();
                    if (dice.chance(0.5)) p.until([&] { return p[who].plays(); });
                    break;
                case 1:
                    if (!p.everybody_plays()) break;
                    if (dice.chance(0.3)) where.run++;
                    where.stage.stage++, where.seed += 100;
                    all = {};
                    p[0].go_to(where);
                    if (dice.chance(0.5)) p.until([&] { return p[0].plays(); });
                    break;
                case 2: {
                    // While it is off he explores for himself: on again, that counts too.
                    Machine& m = p[dice.below(count)];
                    m.switch_off();
                    p.walk_about(dice.between(0, 2));
                    m.switch_on();
                    break;
                }
                case 3: p.net.outage(rep::PeerId(who), dice.between(0.1, 6)); break;
                case 4: p.at(dice.below(count)).may = dice.chance(0.6); break;
                default: break;
            }
        }
        for (auto& m : p.machines) m->book.may = true;
        REQUIRE_MSG(p.everybody_plays(), "evening %d: not everybody is there", int(seed));
        p.walk_about(2);
        for (auto& m : p.machines) all |= m->book.walked;
        p.run(12);
        for (auto& m : p.machines) {
            CHECK_MSG(m->book.open_ == p.at(0).open_, "evening %d: machine %d has %d places open, the host %d", int(seed), m->number, m->book.open_.count(), p.at(0).open_.count());
            CHECK_MSG(!(all - m->book.open_).any(), "evening %d: machine %d lacks %d places", int(seed), m->number, (all - m->book.open_).count());
        }
    });
}

/// The same with headsets that are off, repairs of the registry, the dead, networks that are gone and the feature off, all of it at once: and whoever goes through
/// the end of a level has all that the host had when it ended.
TEST(Open_ByChanceAllAtOnce) {
    int ends = 0;
    const int count = std::atoi(testing::option("evenings", "150"));
    evenings(count, [&ends](u64 seed) {
        net::Random dice(seed * 31337);
        const int count = 2 + dice.below(3);
        rep::Way way{.latency = dice.between(0.003, 0.15), .jitter = dice.between(0, 0.05), .loss = dice.between(0, 0.1)};
        In p(count, way, seed, {seed << 8, {}, i32(seed)});
        Where where = p[0].stands_in();
        Bits all;  // of this level
        const auto note = [&] {
            for (int i = 0; i < count; i++)
                if (p[i].stands_in() == where && !p[i].off) all |= p.at(i).walked;
        };
        run::LevelId ended;
        Bits then;  // what the host had
        for (int step = 0; step < 25; step++) {
            p.walk_about(dice.between(0.02, 2));
            note();
            for (int i = 0; i < count; i++) {
                if (p[i].frozen && dice.chance(0.5)) p[i].frozen = false;
                if (p[i].off && !p[i].frozen && dice.chance(0.5)) p[i].switch_on();
                if (auto& r = p[i].results; r && ended.run && r->level == ended) {
                    CHECK_MSG(!(then - r->open).any(), "evening %d: machine %d has gone through the end of the level without %d places that the host had", int(seed), i, (then - r->open).count());
                    r.reset();
                    ends++;
                }
            }
            p.frame();
            note();
            const int who = 1 + dice.below(count - 1), any = dice.below(count);
            switch (dice.below(9)) {
                case 0:
                    if (p[who].frozen) break;
                    p[who].lose();
                    p.walk_about(dice.between(0, 2));
                    note();
                    p[who].join();
                    break;
                case 1: {
                    if (p[0].frozen || p[0].off) break;
                    // (Whoever has the feature switched off has only his own.)
                    const bool on = std::none_of(p.machines.begin(), p.machines.end(), [](const auto& m) { return m->off; }) && p[0].plays();
                    ended = on ? p[0].level_here() : run::LevelId{};
                    then = p.at(0).open_;
                    where.stage.stage++, where.seed += 100;
                    all = {};
                    p[0].go_to(where);
                    break;
                }
                case 2:
                    if (p[any].frozen || p[any].off) break;
                    p[any].switch_off();
                    ended = {};
                    break;
                case 3:
                    if (!p[any].frozen) p[any].frozen = true, p.net.outage(rep::PeerId(any), dice.between(0.1, 3));
                    break;
                case 4:
                    if (!p[any].off) p[any].core.repaired();
                    break;
                case 5: p.at(any).may = dice.chance(0.6); break;
                case 6: p.net.outage(rep::PeerId(who), dice.between(0.1, 6)); break;
                default: break;
            }
        }
        for (int i = 0; i < count; i++) {
            p[i].frozen = false;
            if (p[i].off) p[i].switch_on();
            p.at(i).may = true;
        }
        REQUIRE_MSG(p.everybody_plays(), "evening %d: not everybody is there", int(seed));
        p.walk_about(1);
        note();
        p.run(15);
        for (auto& m : p.machines) {
            CHECK_MSG(m->book.open_ == p.at(0).open_, "evening %d: machine %d has %d places open, the host %d", int(seed), m->number, m->book.open_.count(), p.at(0).open_.count());
            CHECK_MSG(!(all - m->book.open_).any(), "evening %d: machine %d lacks %d places", int(seed), m->number, (all - m->book.open_).count());
        }
    });
    std::printf("    %d times somebody has gone through the end of a level\n", ends);
    CHECK(ends > count);
}
