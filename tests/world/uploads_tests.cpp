// What anybody uploads from the CHIPs in the hub is in everybody's save.
#include "party.hpp"

using namespace world_test;

namespace {

using Told = MadeUp::Read;

struct Hub : Warnings, Party {
    int m = -1;

    explicit Hub(int guests = 2, double way = 0.04) : Party(7, {.latency = way, .jitter = way / 4}) {
        host().hub = true;
        host().go_to(7);
        for (int i = 1; i <= guests; i++) join(i).hub = true;
        REQUIRE(everybody_plays());
        REQUIRE(calm());
        m = host().level.all(Class::VendingMachine).front();
    }
    /// These CHIPs are in the machine, for everybody.
    void chips(std::set<u16> items) {
        each([&](Machine& p) { p.level.things[size_t(m)].on_chips = items; });
    }
    void before_chipr(int player) {
        at(player).level.stand_before(m);
        run(0.5);
        if (at(player).level.things[size_t(m)].screen.page().app != Screen::kChipR) at(player).level.press_app(m, Screen::kChipR);
        REQUIRE(calm());
    }
    void upload(int player) { at(player).level.upload(m); }
    std::set<u16>& save(int player) { return at(player).level.save; }
    std::vector<Told>& told(int player) { return at(player).level.read_uploads; }
    int written(int player) { return std::exchange(at(player).level.saves, 0); }
    bool settled() {
        return until([&] {
            bool all = net.in_flight() == 0;
            each([&](Machine& p) { all &= p.world.uploads().at_rest(); });
            return all;
        });
    }
};

}  // namespace

TEST(World_Uploads_AreInEverybodysSave) {
    for (int who : {0, 1}) {
        Hub v;
        v.chips({10, 11, 12, 13});
        v.save(who) = {10, 11, 90};
        v.save(1 - who) = {12};
        v.save(2) = {10, 11, 12, 13};
        v.before_chipr(who);
        v.upload(who);
        CHECK(v.settled());
        v.run(1);
        CHECK(v.save(who) == (std::set<u16>{10, 11, 12, 13, 90}));
        CHECK(v.save(1 - who) == (std::set<u16>{10, 11, 12, 13}));  // also what the first one had long ago
        CHECK_EQ(v.written(who), 1);  // by his own press
        CHECK_EQ(v.written(1 - who), 1);
        CHECK_EQ(v.written(2), 0);  // he had it all
        CHECK(v.told(who).empty() && v.told(2).empty());
        REQUIRE(v.told(1 - who).size() == 1);
        CHECK(v.told(1 - who)[0] == (Told{3, PeerId(who)}));
        CHECK_EQ(v.at(1 - who).level.uploads_shown, 0);
    }
}

TEST(World_Uploads_WhoStandsThereSeesIt) {
    Hub v;
    v.chips({10, 11, 12});
    v.save(2) = {10};
    v.before_chipr(0);
    v.before_chipr(1);
    v.before_chipr(2);
    v.upload(1);
    CHECK(v.settled());
    for (int p : {0, 2}) {
        CHECK_EQ(v.at(p).level.uploads_shown, 1);
        CHECK_EQ(v.written(p), 1);
        CHECK_EQ(v.told(p).size(), size_t(1));
    }
    CHECK(v.told(2)[0] == (Told{2, 1}));
}

TEST(World_Uploads_TwoAtOnce) {
    Hub v(2, 0.1);
    v.chips({1, 2, 3, 4});
    v.save(1) = {1};
    v.save(2) = {4};
    v.before_chipr(1);
    v.before_chipr(2);
    v.upload(1);
    v.upload(2);
    CHECK(v.settled());
    v.run(1);
    for (int p : {0, 1, 2}) {
        CHECK(v.save(p) == (std::set<u16>{1, 2, 3, 4}));
        CHECK_EQ(v.written(p), 1);
    }
    CHECK_EQ(v.told(0).size(), size_t(1));
    CHECK(v.told(1).empty() && v.told(2).empty());
    CHECK_EQ(v.host().world.uploads().size(), size_t(4));
}

TEST(World_Uploads_WhoComesLaterHasThem_AndNothingElse) {
    Hub v(1);
    v.chips({1, 2, 3});
    v.before_chipr(1);
    v.upload(1);
    CHECK(v.settled());
    // By now other CHIPs are in the machine, and nobody has pressed the button for them.
    v.chips({3, 7, 8});
    Machine& he = v.join(2);
    he.hub = true;
    he.level.has_save = false;
    REQUIRE(v.everybody_plays());
    he.level.things[size_t(v.m)].on_chips = {3, 7, 8};
    v.run(0.5);
    CHECK(v.save(2).empty());  // his save cannot be asked yet
    v.before_chipr(2);
    he.level.has_save = true;
    v.run(3);
    CHECK(v.save(2) == (std::set<u16>{1, 2, 3}));
    CHECK_EQ(he.level.uploads_shown, 0);
    CHECK_EQ(v.written(2), 1);
    REQUIRE(v.told(2).size() == 1);
    CHECK(v.told(2)[0] == (Told{3, 1}));
    // The next world has the list too, wherever it is.
    v.save(2).erase(2);
    he.hub = v.host().hub = v.at(1).hub = false;
    v.host().go_to(9);
    REQUIRE(v.everybody_plays());
    CHECK(v.settled());
    v.run(0.5);
    CHECK(v.save(2) == (std::set<u16>{1, 2, 3}));
}

TEST(World_Uploads_BehindBlackNobodyReads) {
    Hub v(1);
    v.at(1).black = true;
    v.chips({1});
    v.before_chipr(0);
    v.upload(0);
    v.run(2);
    CHECK(v.told(1).empty());
    v.at(1).black = false;
    v.run(0.5);
    CHECK_EQ(v.told(1).size(), size_t(1));
}

TEST(World_Uploads_AreSaidAgainUntilTheHostKnows) {
    Hub v(2);
    v.chips({1, 2});
    v.before_chipr(1);
    v.host().deaf = true;
    v.upload(1);
    v.run(3);
    CHECK(v.save(0).empty());
    v.host().deaf = false;
    CHECK(v.until([&] { return v.save(0).size() == 2 && v.save(2).size() == 2; }, 3));
    CHECK(v.settled());
    CHECK_EQ(v.told(0).size(), size_t(1));
    // The host goes on before he has heard of it.
    v.chips({5});
    v.host().deaf = true;
    v.before_chipr(1);
    v.upload(1);
    v.run(0.2);
    v.host().go_to(8);
    v.host().deaf = false;
    REQUIRE(v.everybody_plays());
    v.run(3);
    CHECK(v.save(0).contains(5) && v.save(2).contains(5));
}

TEST(World_Uploads_SomebodyElseHasHisNumber) {
    Hub v(2);
    v.chips({1, 2});
    v.before_chipr(1);
    v.upload(1);
    CHECK(v.settled());
    v.leave(1);
    v.run(1);
    Machine& he = v.join(1);
    he.hub = true;
    REQUIRE(v.everybody_plays());
    CHECK(v.settled());
    v.run(0.5);
    REQUIRE(v.told(1).size() == 1);
    CHECK(v.told(1)[0] == (Told{2, rep::kNoPeer}));
    v.leave(2);
    v.run(1);
    Machine& third = v.join(2);
    third.hub = true;
    REQUIRE(v.everybody_plays());
    v.run(0.5);
    REQUIRE(v.told(2).size() == 1);
    CHECK(v.told(2)[0] == (Told{2, rep::kNoPeer}));  // not the one who has his number now
}

TEST(World_Uploads_OfSeveral) {
    Hub v(2);
    v.at(2).black = true;
    v.chips({1, 2});
    v.before_chipr(0);
    v.upload(0);
    v.run(1);
    v.chips({3});
    v.before_chipr(1);
    v.upload(1);
    v.run(1);
    v.at(2).black = false;
    v.run(1);
    REQUIRE(v.told(2).size() == 1);
    CHECK(v.told(2)[0] == (Told{3, rep::kNoPeer}));
}

/// The table of the content has 845 items that can be bought. All of them, one after the other and by everybody.
TEST(World_Uploads_EverythingThatThereIs) {
    Hub v(3);
    std::set<u16> all;
    u16 next = 100;
    for (int round = 0; all.size() < 845; round++) {
        std::set<u16> some;
        while (some.size() < 60 && all.size() < 845) {
            all.insert(next);
            some.insert(next);
            next = u16(next + 3);
        }
        v.chips(some);
        v.before_chipr(round % 4);
        v.upload(round % 4);
        CHECK(v.settled());
    }
    v.run(1);
    for (int p : {0, 1, 2, 3}) CHECK_EQ(v.save(p).size(), size_t(845));
    CHECK_EQ(v.host().world.uploads().size(), size_t(845));
    CHECK_EQ(Warnings::with("uploads"), 0);
    // And at once.
    Hub w(1);
    w.chips(all);
    w.before_chipr(1);
    w.upload(1);
    CHECK(w.settled());
    CHECK(w.save(0) == all);
}

TEST(World_Uploads_SwitchedOffAndOn) {
    for (int who : {0, 1}) {
        Hub v(2);
        v.chips({1, 2});
        v.before_chipr(2);
        v.at(who).switch_off();
        v.run(0.3);
        v.upload(2);
        v.run(3);
        CHECK(v.save(who).empty());
        v.at(who).switch_on();
        CHECK(v.until([&] { return v.save(who).size() == 2; }, 5));
        CHECK(v.settled());
        // The host's list is still there afterwards.
        v.host().switch_off();
        v.run(0.5);
        v.host().switch_on();
        v.save(1).clear();
        REQUIRE(v.everybody_plays());
        v.run(1);
        CHECK_EQ(v.save(1).size(), size_t(2));
    }
}

/// It is off for a while at the host, who stays where he is or goes on meanwhile. Whoever comes after that gets all the same what was uploaded before.
TEST(World_Uploads_TheListOutlivesOffAndOnAtTheHost) {
    for (const bool goes_on : {false, true}) {
        Hub v(1);
        v.chips({1, 2, 3});
        v.before_chipr(1);
        v.upload(1);
        CHECK(v.settled());
        v.host().switch_off();
        v.run(0.5);
        if (goes_on) {
            v.host().go_to(9);
            REQUIRE(v.everybody_plays());
        }
        v.host().switch_on();
        REQUIRE(v.everybody_plays());
        v.run(1);
        v.m = v.host().level.all(Class::VendingMachine).front();
        v.chips({7});
        v.before_chipr(1);
        v.upload(1);
        CHECK(v.settled());
        v.join(2).hub = true;
        REQUIRE(v.everybody_plays());
        CHECK(v.settled());
        CHECK_MSG(v.save(2) == (std::set<u16>{1, 2, 3, 7}), "goes on %d: who comes later has %d of the 4 things", goes_on, int(v.save(2).size()));
        v.host().go_to(11);
        v.join(3).hub = true;
        REQUIRE(v.everybody_plays());
        CHECK(v.settled());
        CHECK_MSG(v.save(3) == (std::set<u16>{1, 2, 3, 7}), "goes on %d: who comes into the next world has %d of the 4 things", goes_on, int(v.save(3).size()));
    }
}

TEST(World_Uploads_AnotherGameBeginsWithoutThem) {
    for (const bool off : {false, true}) {  // this feature, from before the end of the one game until after the beginning of the other
        Hub v(1);
        v.chips({1, 2, 3});
        v.before_chipr(1);
        v.upload(1);
        CHECK(v.settled());
        if (off) v.host().switch_off();
        v.leave(1);
        v.run(1);
        v.throw_out(0);
        v.comes_back(0, 0);
        v.host().go_to(9);
        v.run(1);
        if (off) v.host().switch_on();
        v.join(1).hub = true;
        REQUIRE(v.everybody_plays());
        v.run(1);
        CHECK_EQ(v.host().world.uploads().size(), size_t(0));
        CHECK_MSG(v.save(1).empty(), "off %d: somebody has %d things out of a game in which he was not", off, int(v.save(1).size()));
    }
}

/// The host does not hear of it yet when the guest who has pressed the button switches this feature off and on.
TEST(World_Uploads_StillUnsaidWhenSwitchedOff) {
    Hub v(2);
    v.chips({1, 2});
    v.before_chipr(1);
    v.host().deaf = true;
    v.upload(1);
    v.run(0.5);
    v.at(1).switch_off();
    v.run(0.5);
    v.at(1).switch_on();
    REQUIRE(v.everybody_plays());
    v.run(1);
    v.host().deaf = false;
    CHECK(v.until([&] { return v.save(0).size() == 2 && v.save(2).size() == 2; }, 5));
    CHECK(v.settled());
}

TEST(World_Uploads_NonsenseIsRefused) {
    std::vector<u8> bytes;
    const std::vector<UploadGroup> groups{{0, {1, 2, 3}}, {3, {}}, {rep::kNoPeer, {500}}};
    write_uploads(groups, bytes);
    std::vector<UploadGroup> back;
    CHECK(read_uploads(bytes, back) && back == groups);
    for (size_t n = 1; n < bytes.size(); n++) {
        const std::vector<u8> cut(bytes.begin(), bytes.begin() + std::ptrdiff_t(n));
        if (n != 8 && n != 10) CHECK(!read_uploads(cut, back));
    }
    bytes[0] = 7;  // no such player
    CHECK(!read_uploads(bytes, back));
    std::vector<u16> items;
    bytes.assign(3, 1);
    CHECK(!read_uploaded(bytes, items));
    CHECK(read_uploads({}, back) && back.empty());
}
