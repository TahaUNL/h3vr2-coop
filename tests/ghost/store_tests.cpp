// Prefabs in memory: loaded in the background, shared, given back once and never while somebody uses them. And the table
// of the reference ids.
#include <algorithm>
#include <stdexcept>

#include "fake_game.hpp"
#include "game/ghost/ref_table.hpp"

using namespace coop;
using namespace coop::ghost;
using namespace coop::ghost::test;

namespace {

/// Watches every single release.
class StrictSource final : public PrefabSource {
public:
    struct Load {
        content::Index item = 0;
        bool ready = false, gone = false;
    };
    explicit StrictSource(Random& random) : random_(random) {}

    Ticket begin(content::Index item, content::Role role) override {
        if (item >= 100 || role == content::Role::Worn) return 0;
        if (throws && random_.chance(0.1)) throw std::runtime_error("no bundle");
        for (const Load& l : loads) CHECK_MSG(l.item != item || l.gone, "item %d is loaded twice", item);
        loads.push_back({item});
        return Ticket(loads.size());
    }
    Progress poll(Ticket t, bool insist) override {
        Load& l = loads[t - 1];
        REQUIRE(!l.gone && !l.ready);
        insisted += insist;
        if (!insist && random_.chance(slow)) return Progress::Loading;
        if (throws && random_.chance(0.1)) {
            l.gone = true;
            throw std::runtime_error("damaged bundle");
        }
        if (random_.chance(fails)) {
            l.gone = true;
            return Progress::Failed;
        }
        l.ready = true;
        return Progress::Ready;
    }
    std::unique_ptr<Template> describe(Ticket t) override {
        REQUIRE(loads[t - 1].ready && !loads[t - 1].gone);
        described++;
        if (throws && random_.chance(0.1)) throw std::runtime_error("no such field");
        return std::make_unique<Template>();
    }
    void release(Ticket t) override {
        Load& l = loads[t - 1];
        CHECK_MSG(l.ready && !l.gone, "item %d is given back, but it is not there", l.item);
        l.gone = true;
        CHECK_MSG(updates - last_use[l.item] >= kFramesAfterUse, "item %d is given back %d frames after its last use", l.item, updates - last_use[l.item]);
    }
    int in_memory() const {
        return int(std::count_if(loads.begin(), loads.end(), [](const Load& l) { return !l.gone; }));
    }

    std::vector<Load> loads;
    std::map<content::Index, int> last_use;  // when a user has gone, as number of updates
    int updates = 0, described = 0, insisted = 0;
    double slow = 0.7, fails = 0;
    bool throws = false;

private:
    Random& random_;
};

void use_prefabs(bool with_errors) {
    for (u32 seed = 0; seed < 300; seed++) {
        Random random(seed);
        StrictSource source(random);
        source.throws = with_errors;
        source.fails = with_errors ? 0.1 : 0;
        PrefabStore store(source);
        std::vector<std::pair<content::Index, PrefabRef>> users;
        double now = 0;
        int errors = 0;
        const auto attempt = [&](auto&& f) {
            try {
                f();
            } catch (const std::runtime_error&) {
                errors++;
            }
        };
        const auto drop = [&](size_t i) {
            source.last_use[users[i].first] = source.updates;
            if (random.chance(0.5)) users[i].second.reset();
            users.erase(users.begin() + i64(i));
        };
        for (int step = 0; step < 1500; step++) {
            const int what = random.below(10);
            if (what < 3) {
                const content::Index item = content::Index(random.chance(0.05) ? 200 : random.below(15));
                attempt([&] { users.emplace_back(item, store.get(item)); });
            } else if (what < 6 && !users.empty()) {
                drop(size_t(random.below(int(users.size()))));
            } else if (what == 6 && !users.empty()) {
                attempt([&] { random.of(users).second.ready() ? void(const_cast<PrefabRef&>(random.of(users).second).describe()) : void(); });
            } else if (what == 7 && random.chance(0.05)) {
                store.keep_unused(random.chance(0.7));
            } else {
                source.updates++;
                attempt([&] { store.update(now += random.chance(0.02) ? 30 : 0.02); });
            }
            for (auto& [item, ref] : users) {
                const auto ticket = ref.ticket();
                CHECK(ref.ready() == (ticket != 0 && !ref.failed()));
                if (ticket) CHECK_MSG(!source.loads[ticket - 1].gone && source.loads[ticket - 1].item == item, "seed %u: item %d is used and gone", seed, item);
                if (item == 200) CHECK(ref.failed());
            }
            CHECK(store.count() == source.in_memory());
        }
        while (!users.empty()) drop(users.size() - 1);
        store.keep_unused(false);
        for (int i = 0; i < 60; i++) {
            source.updates++;
            attempt([&] { store.update(now += 0.02); });
        }
        CHECK_MSG(source.in_memory() == 0, "seed %u: %d prefabs stay in memory", seed, source.in_memory());
        CHECK_EQ(store.count(), 0);
        CHECK(with_errors || errors == 0);
    }
}

TEST_CASE(use_prefabs, "Store_GivesBackOnceAndNeverWhatIsUsed", false);
TEST_CASE(use_prefabs, "Store_HoldsWhenTheGameFails", true);

struct Quick {
    Random random{1};
    StrictSource source{random};
    PrefabStore store{source};
    double now = 0;
    Quick() { source.slow = 0; }
    void wait(double seconds) {
        for (double end = now + seconds; now < end;) source.updates++, store.update(now += 0.05);
    }
    void use(content::Index item) {
        PrefabRef ref = store.get(item);
        wait(0.1);
        CHECK(ref.ready() && ref.describe());
        source.last_use[item] = source.updates;
    }
};

TEST(Store_WhatComesBackSoonIsNotLoadedAgain) {
    Quick q;
    for (int i = 0; i < 10; i++) {
        q.use(3);
        q.wait(20);
    }
    CHECK_EQ(q.source.loads.size(), 1u);
    CHECK_MSG(q.source.described == 1, "it is read once, however many use it");
    q.wait(kKeepUnused + 1);
    CHECK_EQ(q.source.in_memory(), 0);
    q.use(3);
    CHECK_EQ(q.source.loads.size(), 2u);
}

TEST(Store_KeepsOnlyAFewThatNobodyUses) {
    Quick q;
    PrefabRef used = q.store.get(99);
    for (content::Index i = 0; i < 40; i++) q.use(i);
    q.wait(1);
    CHECK_EQ(q.source.in_memory(), kMostUnused + 1);
    CHECK(used.ready());
    // The last ones are still there.
    for (content::Index i = 30; i < 40; i++) q.use(i);
    CHECK_EQ(q.source.loads.size(), 41u);
}

TEST(Store_TriesAFewTimesAndThenGivesUp) {
    Quick q;
    q.source.fails = 1;
    PrefabRef ref = q.store.get(5);
    q.wait(1);
    CHECK(!ref.ready() && !ref.failed());
    q.wait(200);
    CHECK(ref.failed());
    CHECK_EQ(q.source.loads.size(), 3u);
    // Whoever comes later begins anew.
    ref.reset();
    q.source.fails = 0;
    q.wait(1);
    PrefabRef again = q.store.get(5);
    q.wait(1);
    CHECK(again.ready());
}

TEST(Store_InsistsWhenALoadNeverEnds) {
    Quick q;
    q.source.slow = 1;
    PrefabRef ref = q.store.get(5);
    q.wait(kLongestLoad - 1);
    CHECK(!ref.ready() && !ref.failed() && q.source.insisted == 0);
    q.wait(2);
    CHECK(ref.ready() && q.source.insisted == 1);
}

TEST(Store_ReferencesMayOutliveIt) {
    Random random(1);
    StrictSource source(random);
    source.slow = 0;
    PrefabRef ref;
    {
        PrefabStore store(source);
        ref = store.get(1);
        store.update(1);
    }
    CHECK(ref.ready() && ref.ticket() != 0);
    CHECK_EQ(source.in_memory(), 1);
}

// ---- reference ids

TEST(RefTable_IsTheSameInEveryOrder) {
    Random random(2);
    std::vector<std::string> ids;
    for (int i = 0; i < 845; i++) ids.push_back("extref://footlong.base/" + std::to_string(random.below(1 << 30)) + "_" + std::to_string(i));
    const content::RefTable table(ids);
    CHECK_EQ(table.size(), 845);
    for (int i = 0; i < 20; i++) {
        for (size_t k = ids.size(); k > 1; k--) std::swap(ids[k - 1], ids[size_t(random.below(int(k)))]);
        std::vector<std::string> more = ids;
        more.push_back(ids[3]);
        more.push_back("");
        const content::RefTable other(more);
        CHECK(other.hash() == table.hash() && other.size() == table.size());
        for (const std::string& id : ids) CHECK(other.find(id) == table.find(id));
    }
    for (const std::string& id : ids) CHECK(table.at(table.find(id)) == id);
    CHECK_EQ(table.find("extref://footlong.base/none"), 0xFFFF);
    CHECK_EQ(table.find(""), 0xFFFF);
    CHECK(table.at(845).empty() && table.at(0xFFFF).empty());
    ids.pop_back();
    CHECK(content::RefTable(ids).hash() != table.hash());
    CHECK(content::RefTable().hash() == 0 && content::RefTable(std::vector<std::string>()).size() == 0);
}

TEST(RefTable_OrderIsByBytes) {
    const std::string game = "extref://footlong.base/";
    const content::RefTable table({game + "b", game + "\xC3\xA4", game + "B", game + "a_", game + "a", game + "aB"});
    const std::vector<std::string> expected = {"B", "a", "aB", "a_", "b", "\xC3\xA4"};
    for (u16 i = 0; i < 6; i++) CHECK(table.at(i) == game + expected[i]);
}

/// Somebody has ordered the game early and has a pack more than his friend, whose things are sorted before ours and behind them, and are read before ours and between them.
TEST(RefTable_KnowsNothingOfOtherPacks) {
    const std::vector<std::string> game = {"extref://footlong.base/B", "extref://footlong.base/A", "extref://footlong.base/Item/C"};
    const content::RefTable without(game);
    for (const char* id : {"extref://a.pack/A", "extref://footlong.base", "extref://footlong.base.more/A", "extref://footlong.baseA", "extref://footlong.preorder_meta/A", "extref://zoo/Z", "A", ""}) {
        CHECK_MSG(!content::of_the_game(id), "%s", id);
        for (size_t at = 0; at <= game.size(); at++) {
            std::vector<std::string> all = game;
            all.insert(all.begin() + std::ptrdiff_t(at), id);
            const content::RefTable with(all);
            CHECK_MSG(with.hash() == without.hash() && with.size() == 3, "with %s it is another game", id);
            for (const std::string& ours : game) CHECK(with.find(ours) == without.find(ours));
            CHECK_EQ(with.find(id), 0xFFFF);
        }
    }
    for (const std::string& ours : game) CHECK(content::of_the_game(ours));
}

}  // namespace
