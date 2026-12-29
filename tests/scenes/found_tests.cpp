// Who has found whom: those who can be locked up in a level are in it as long as one of the players lacks them, and whoever is freed is found for
// everybody who has been in that run, wherever he is at that moment.
#include <algorithm>

#include "real_party.hpp"

using namespace made_up;
using Step = scene::Journey::Step;

namespace {

run::Exit to_level(int stage) { return {.to_hub = false, .stage = {0, stage}}; }
constexpr run::Exit kToHub{.to_hub = true};
/// The first in whose level each of them can be, by the made-up game.
const std::pair<int, std::string> kCells[] = {{0, kMerchant}, {1, kPocket}, {1, kFashion}, {2, kCanned}, {4, kHoarding}};

/// Each of the players has a save of his own.
struct Hunt : Party {
    Hunt(int machines, u64 seed, int all_have = 2) : Party(machines, seed) {
        for (auto& m : all)
            for (auto& [who, value] : m->game.flags) value = all_have;
    }
    Game& game(int i) { return (*this)[i].game; }
    int& has(int i, const std::string& who) { return game(i).flags[who]; }
    bool everybody(const std::string& who, int value) {
        return std::all_of(all.begin(), all.end(), [&](auto& m) { return m->game.flags[who] == value; });
    }

    void into_the_hub(int players = 9) {
        open_session();
        for (int i = 1; i < std::min(size(), players); i++) join(i);
        REQUIRE_MSG(until(20, [&] { return all_ready(); }), "in the hub:%s", describe().c_str());
        run(1.2);  // everybody has said who he is
    }
    void set_out() { host().game.start_run(new_run(random, true)); }
    void in_the_level() {
        run(2);
        REQUIRE_MSG(until(90, [&] { return host().game.level == LevelState::Playing && host().game.in_control() && (!host().in_session() || all_ready()); }), "in the level:%s", describe().c_str());
    }
    void into_a_level(int players = 9) {
        into_the_hub(players);
        set_out();
        in_the_level();
    }
    void to_the_results(const run::Exit& exit) {
        for (auto& m : all)
            if (m->game.level == LevelState::Playing && (m->number == 0 || m->in_session())) m->game.walk_to_exit(exit.to_hub);
        run(0.3);
        host().game.pull_exit(exit);
        REQUIRE_MSG(until(40, [&] { return host().game.kind() == Kind::Scoreboard && !host().game.loading(); }), "at the results:%s", describe().c_str());
        run(0.5);
    }
    void on() {
        host().game.press(Game::Button::Continue);
        in_the_level();
    }
    void on_to(int stage) {
        to_the_results(to_level(stage));
        on();
        CHECK_EQ(host().game.run->info.stage.stage, stage);
    }
    void home() {
        to_the_results(kToHub);
        host().game.press(Game::Button::Continue);
        REQUIRE_MSG(until(30, [&] { return host().game.scene == kHub && host().game.in_control() && all_ready(); }), "home:%s", describe().c_str());
    }

    /// Everybody who is there has built the same, and he is in it, or not.
    void check_cell(const std::string& who, bool there, const char* when) {
        for (auto& m : all) {
            if (m->number > 0 && !m->in_session()) continue;
            const auto told = m->game.told.find(who);
            CHECK_MSG(told != m->game.told.end() && (told->second == 1) == there && m->game.layout == host().game.layout, "%s: machine %d was told %d about %s, and has the level%s of the host", when, m->number,
                      told == m->game.told.end() ? -1 : told->second, who.c_str(), m->game.layout == host().game.layout ? "" : ", which is not the one,");
        }
        check_no_mistakes();
    }
    /// He is found for each of them, by one event of his own.
    void check_found(const std::string& who, int machine, const char* when) {
        CHECK_MSG(has(machine, who) == 2 && game(machine).counted[who] == 1, "%s: machine %d has %d of %s, counted %d times:%s", when, machine, has(machine, who), who.c_str(), game(machine).counted[who], describe().c_str());
    }
    int times_said(int i, const char* text) {
        const auto& lines = game(i).said;
        return int(std::count_if(lines.begin(), lines.end(), [&](const std::string& s) { return s.find(text) != std::string::npos; }));
    }
};

constexpr const char* kStarterIsFree = "Starter Meat is free, and in your hub from now on.";
constexpr const char* kStarterComes = "Starter Meat is free, and in your hub when you come back.";  // it is the hub in which he stands

}  // namespace

// ---- the rule

TEST(People_ForAll) {
    int cases = 0;
    for (int players = 1; players <= 4; players++)
        for (int number = 0; number < 3 << (2 * (players - 1)); number++) {
            const int hosts = number % 3;
            std::vector<run::About> guests;
            int least = hosts, most = hosts;
            for (int rest = number / 3, i = 1; i < players; i++, rest /= 4) {
                run::About& guest = guests.emplace_back();
                guest.said = rest % 4 < 3;
                guest.values = {2, u8(rest % 4 % 3), 0, 2, 1};  // the others are none of this one's business
                if (guest.said) least = std::min(least, rest % 4), most = std::max(most, rest % 4);
            }
            const int told = run::for_all(1, hosts, guests);
            CHECK_MSG(told == (least < 2 && most > 0 ? 1 : hosts), "case %d of %d players: %d", number, players, told);
            cases++;
        }
    CHECK_EQ(cases, 255);
    // Nobody but a host is asked by a game that nobody has joined: every answer is what it would be alone.
    for (int hosts = 0; hosts <= 2; hosts++)
        for (int who = 0; who < 5; who++) CHECK_EQ(run::for_all(who, hosts, {}), hosts);
    // Nobody can find Canned Meat in this version of the game: he is in no level, unless somebody brings a save in which he is known.
    run::About never{.said = true}, once{.said = true, .values = {1, 0, 0, 0, 0}};
    CHECK(run::for_all(0, 0, {{never, never}}) == 0 && run::for_all(0, 0, {{never, once}}) == 1);
}

TEST(People_AreSorted) {
    CHECK(std::is_sorted(run::kPeople.begin(), run::kPeople.end(), [](const run::Person& a, const run::Person& b) { return a.flag < b.flag; }));
    for (int i = 0; i < int(run::kPeople.size()); i++) CHECK_EQ(run::person_of(run::kPeople[size_t(i)].flag), i);
    CHECK(run::person_of("") == -1 && run::person_of("extref://footlong.base/FacilityFlag/FoundMerchant_4") == -1);
}

/// The runs that somebody has been in: the last five, and of those in which nobody was freed the oldest goes first. Everything comes back out of the file, and what
/// is damaged says nothing.
TEST(People_TheRunsThatHeHasBeenIn) {
    run::Been been;
    CHECK(been.last() == nullptr && been.told().count == 0 && been.hears({7, 1}) == 0);
    been.enter({.number = 7, .own = true, .key = 70});
    CHECK(been.hears({7, 0b00110}) == 0b00110 && been.hears({7, 0b01110}) == 0b01000 && been.hears({7, 0b01110}) == 0 && been.hears({8, 1}) == 0);
    been.enter({.number = 8, .key = 80});
    been.frees(4);
    been.enter({.number = 7});  // again: what was known stays
    CHECK((*been.last() == run::Been::Run{.number = 7, .freed = 0b01110, .own = true, .key = 70}));
    CHECK(been.with(80)->number == 8 && been.of(8)->freed == 0b10000 && been.with(90) == nullptr);
    for (u32 number = 20; number < 26; number++) {
        been.enter({.number = number, .key = number});
        CHECK(been.of(7) && been.of(8) && been.of(number) && been.runs().count == std::min<size_t>(number - 20 + 3, 5));
        CHECK_EQ(been.told().count, size_t(3));  // the last one, and the two that have freed somebody
        CHECK_EQ(been.told().items[0].run, number);
    }
    for (u32 number = 30; number < 34; number++) been.enter({.number = number, .freed = 1});
    CHECK(been.of(7) && been.of(8) == nullptr && been.of(25) == nullptr);
    been.enter({.number = 40, .freed = 1});
    been.enter({.number = 41, .freed = 1});
    CHECK(been.of(30) == nullptr && been.of(31) && been.last()->number == 41);  // nobody is left in whom nothing has happened
    CHECK(been.without(1).of(31)->freed == 0 && been.of(31)->freed == 1);

    for (const u64 key : {70, 80, 90}) been.sets_at_home.add(key);
    std::vector<u8> bytes;
    encode(been, bytes);
    CHECK(run::decode_been(bytes) == been && bytes.size() <= mod::Notes::kMostKept);
    for (size_t n = 0; n < bytes.size(); n++) CHECK(run::decode_been(Bytes(bytes).first(n)) == run::Been{});
    bytes.push_back(0);
    CHECK(run::decode_been(bytes) == run::Been{} && run::decode_been({}) == run::Been{});
}

// ---- the level

/// The host has them all, and one of his guests has not: in every stage, from the hub and from the results, whether he stands there, is still loading or waits at
/// home because the host is at the results. And the other way round, and when everybody has him.
TEST(Found_AGuestMissesHim) {
    for (const auto& [stage, who] : kCells)
        for (const int lacks : {1, 2, 0, -1}) {
            Hunt p(3, 400 + u64(stage));
            if (lacks >= 0) p.has(lacks, who) = 1;
            p.into_a_level(stage == 0 ? 9 : 2);
            if (stage > 0) {
                p.to_the_results(to_level(stage));
                p.join(2);  // he cannot come to the results: he waits in his hub
                p.run(3);
                CHECK(p[2].core.step() == Step::Wait);
                p.on();
            }
            p.check_cell(who, lacks >= 0, testing::format("stage %d, machine %d lacks him", stage, lacks).c_str());
            if (stage == 1) p.check_cell(who == kPocket ? kFashion : kPocket, false, "the other one of this level");
            for (int i = 0; i < 3; i++) CHECK_MSG(p.has(i, who) == (i == lacks ? 1 : 2), "a level that is only built changes nobody's save");
        }
    // He comes into the hub in the very moment in which the host sets out, and is loading.
    Hunt p(2, 410);
    p.has(1, kMerchant) = 1;
    p.game(1).pace = {.load = 6, .load_spread = 0};
    p.open_session();
    p.join(1);
    REQUIRE(p.until(3, [&] { return p.host().registry->phase(1) != rep::PeerPhase::Absent; }));
    CHECK(p.host().registry->phase(1) != rep::PeerPhase::InWorld);
    p.set_out();
    p.in_the_level();
    p.check_cell(kMerchant, true, "he was loading when it was decided");
}

/// Canned Meat begins with "never heard of", and this version of the game never says anything else.
TEST(Found_WhomNobodyKnows) {
    for (const int knows : {-1, 0, 1}) {
        Hunt p(2, 415);
        for (int i = 0; i < 2; i++) p.has(i, kCanned) = 0;
        if (knows >= 0) p.has(knows, kCanned) = 2;
        p.into_a_level();
        p.on_to(2);
        p.check_cell(kCanned, knows >= 0, testing::format("machine %d knows him", knows).c_str());
    }
}

/// A guest who cannot say anything about himself is left out, and nobody else has to do without for that.
TEST(Found_WhoSaysNothing) {
    Hunt p(3, 416);
    p.has(1, kMerchant) = p.has(2, kMerchant) = 1;
    p.host().game.hears_about = [](rep::PeerId) { return Bytes(); };
    p.into_a_level();
    p.check_cell(kMerchant, false, "nobody has said anything");
    Hunt q(3, 417);
    q.has(2, kMerchant) = 1;
    q.host().game.hears_about = [&](rep::PeerId id) { return id == 1 ? Bytes() : Bytes(q.game(0).heard_about[id]); };
    q.into_a_level();
    q.check_cell(kMerchant, true, "one of them has");
}

TEST(Found_WhoGoesAndWhoComes) {
    // Who needs him goes before the host sets out, or after: then he is there all the same.
    for (const bool before : {true, false}) {
        Hunt p(3, 420);
        p.has(2, kMerchant) = 1;
        p.into_the_hub();
        if (before) p.leave(2), p.run(1);
        p.set_out();
        p.run(1.5);
        if (!before) p.leave(2);
        p.in_the_level();
        p.check_cell(kMerchant, !before, before ? "gone before" : "gone after");
    }
    // Who needs him comes when the level is made: he builds what the others have, and the next one is made with him in mind.
    Hunt p(3, 421);
    p.has(2, kMerchant) = p.has(2, kPocket) = 1;
    p.into_a_level(2);
    p.join(2);
    REQUIRE_MSG(p.until(60, [&] { return p.together(2) && p.all_ready(); }), "%s", p.describe().c_str());
    p.check_cell(kMerchant, false, "too late for this one");
    p.on_to(1);
    p.check_cell(kPocket, true, "the next one");
    CHECK_EQ(p.has(2, kMerchant), 1);
}

/// Whoever stands in the cell of the last one is gone when the same level comes again: it is the level that it was.
TEST(Found_TheSameLevelOnceMore) {
    enum Case { Dropped, ByTheFrontDoor, LoadedByItself, SwitchedOffAndOn, SomebodyHostsOn };
    for (const Case how : {Dropped, ByTheFrontDoor, LoadedByItself, SwitchedOffAndOn, SomebodyHostsOn}) {
        Hunt p(3, 430 + u64(how));
        p.has(1, kMerchant) = 1;
        p.into_the_hub();
        if (how == Dropped) p.host().game.drops_next = true;
        p.set_out();
        p.run(2);
        CHECK_EQ(p.host().game.dropped, int(how == Dropped));
        p.in_the_level();
        p.check_cell(kMerchant, true, "the first time");
        const u64 layout = p.host().game.layout;
        p.game(1).open_the_cell(kMerchant);
        p.run(1.5);  // the host has heard by now that nobody lacks him any more
        REQUIRE(p.everybody(kMerchant, 2));
        if (how == ByTheFrontDoor) {
            p.host().game.transition(kFacility, Keep::Player, true);
            p.in_the_level();
        } else if (how == LoadedByItself) {
            p.host().game.raw_reload();
            p.in_the_level();
        } else if (how == SwitchedOffAndOn) {
            for (const int who : {0, 1}) {
                p.switch_off(who);
                p.run(1);
                p.switch_on(who);
                p.run(1);
                REQUIRE_MSG(p.until(60, [&] { return p.all_ready(); }), "%s", p.describe().c_str());
            }
        } else if (how == SomebodyHostsOn) {
            p.leave(0);
            p.step(p.frame);
            p.open_session_of(1);
            p.run(1);
            const scene::WorldInfo* here = p[1].core.destination();
            REQUIRE(here && here->run && here->run->flags.size() == 1);
            CHECK(here->run->flags[0].flag == kMerchant && here->run->flags[0].value == 1);  // and not what his save says by now
            CHECK(here->freed.items[0].run != p.host().core.freed().run && here->freed.items[0].who == run::bit_of(1));
            continue;
        }
        p.check_cell(kMerchant, true, testing::format("again (%d)", int(how)).c_str());
        CHECK_EQ(p.host().game.layout, layout);
        for (int i = 0; i < 3; i++) CHECK(p.has(i, kMerchant) == 2 && p.game(i).counted[kMerchant] == (i == 1));
    }
}

/// The friend has the level ready, and nobody has used it, when he hears that somebody else is locked up in it.
TEST(Found_AnUnusedLevelWithoutHim) {
    Hunt p(2, 440);
    p.open_session();
    p.set_out();
    p.in_the_level();
    p.game(1).pace = {.load = 0.5, .load_spread = 0, .build = 1, .build_spread = 0, .loot = 30};
    p.join(1);
    REQUIRE(p.until(20, [&] { return p.game(1).level == LevelState::Built; }));
    CHECK_EQ(p.game(1).told[kMerchant], 2);
    scene::WorldInfo another = *p.host().core.destination();
    REQUIRE(another.run->flags.size() == 1);
    another.run->flags[0].value = 1;
    std::vector<u8> bytes;
    encode(another, bytes);
    const u32 visit = p.game(1).visit;
    p.host().registry->open_world(bytes);
    REQUIRE(p.until(20, [&] { return p.game(1).visit != visit && p.game(1).level != LevelState::None; }));
    CHECK_EQ(p.game(1).told[kMerchant], 1);
}

TEST(Found_WithoutRun) {
    // At the host: his generator asks nobody, so he promises nothing that it would not make.
    {
        Hunt p(2, 450);
        p.host().game.stock_levels = true;
        p.has(1, kMerchant) = 1;
        p.into_a_level();
        p.check_cell(kMerchant, false, "the host is without it");
        CHECK(p[1].left_because.empty());
    }
    // At a guest: he comes into a level for one, and his own generator goes by his own save. Somebody is free in it already: he gets him, but not
    // before he has made it, or it would be another level.
    for (const bool differs : {false, true}) {
        Hunt p(2, 451);
        p.has(0, kMerchant) = 1;
        p.has(1, kMerchant) = differs ? 2 : 1;
        p.game(1).stock_levels = true;
        p.set_out();
        p.in_the_level();
        p.host().game.free_the_merchants();
        p.open_session();
        p.join(1);
        p.run(2);
        if (differs) {
            REQUIRE(p.until(60, [&] { return !p[1].in_session() && p.game(1).scene == kHub && p.game(1).in_control(); }));
            REQUIRE(p[1].left_because.size() == 1);
            CHECK_MSG(p[1].left_because[0].find("differs from the host's") != std::string::npos, "%s", p[1].left_because[0].c_str());
            continue;
        }
        REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.all_ready(); }), "%s", p.describe().c_str());
        p.check_cell(kMerchant, true, "the guest is without it");
        p.run(0.5);
        p.check_found(kMerchant, 1, "when his level stands");
        // It is off when the word comes and he stands in the level: at once.
        p.to_the_results(to_level(1));
        CHECK(p[1].in_session());
    }
}

/// The host knows of each guest whom he has not found, and what does not see him: also when he finds him.
TEST(Found_WhomAGuestHasNotFound) {
    Hunt p(3, 71, 2);
    p.has(1, kMerchant) = 1, p.has(1, kHoarding) = 0;
    p.into_the_hub();
    const auto lacks = [&](int i, const std::string& who) { return p.host().core.has_not_found(rep::PeerId(i), who); };
    CHECK(lacks(1, kMerchant) && lacks(1, kHoarding) && !lacks(1, kPocket));
    CHECK(!lacks(2, kMerchant) && !lacks(2, kHoarding));
    CHECK_MSG(!lacks(1, "extref://footlong.base/FacilityFlag/SomethingElse"), "that is about nobody");
    CHECK_MSG(!lacks(3, kMerchant), "nobody is there who could lack him");
    p.has(1, kMerchant) = 2;
    p.run(1.5);
    CHECK_MSG(!lacks(1, kMerchant) && lacks(1, kHoarding), "he has found him since");
}

// ---- the run frees him

/// Whoever opens the door, whatever the others are doing, and however long the way is.
TEST(Freed_ForEverybody) {
    enum State { Plays, Dead, Loads, Sleeps, WithoutWorld };
    for (const double latency : {0.0025, 0.02, 0.06, 0.12})
        for (const int opener : {0, 1, 2})  // the host, a guest, both of them in the same frame
            for (const State state : {Plays, Dead, Loads, Sleeps, WithoutWorld}) {
                const std::string when = testing::format("%.1f ms, opened by %d, the third %d", latency * 1e3, opener, int(state));
                Hunt p(3, 460, 1);
                for (int i = 1; i < 3; i++) p.set_line(i, latency, latency / 4, 0.02);
                for (int i = 0; i < 3; i++) p.game(i).shares_doors = i < 2 || state != WithoutWorld;
                if (state == Loads) p.game(2).pace = {.load = 1, .load_spread = 0, .build = 50, .build_spread = 0};
                p.into_the_hub();
                p.set_out();
                p.run(2);
                REQUIRE(p.until(60, [&] { return p.host().game.in_control() && p.game(1).in_control() && p.together(1) && (state == Loads || p.all_ready()); }));
                p.run(1.5);
                if (state == Dead) p.game(2).die(), p.run(2);
                if (state == Sleeps) p.put_to_sleep(2, 8), p.run(0.5);
                for (int i = 0; i < 3; i++) p.game(i).said.clear();
                p.game(opener % 2).near_him = {1};
                if (opener != 1) p.host().game.open_the_cell(kMerchant);
                if (opener != 0) p.game(1).near_him = {1}, p.game(1).open_the_cell(kMerchant);
                p.run(1.4 + 4 * latency);
                for (int i = 0; i < 2; i++) p.check_found(kMerchant, i, when.c_str());
                if (state == Sleeps) p.run(7), p[2].asleep = false, p.run(0.5);
                if (state == Loads) {
                    CHECK(p.has(2, kMerchant) == 1 && !p.together(2));
                    REQUIRE(p.until(90, [&] { return p.together(2); }));
                    p.run(0.3 + 4 * latency);
                }
                p.check_found(kMerchant, 2, when.c_str());
                // Who stands beside him sees it. The others read it once.
                for (int i = 0; i < 3; i++) CHECK_MSG(p.times_said(i, kStarterIsFree) == !p.game(i).near_him.count(1), "%s: machine %d has read it %d times", when.c_str(), i, p.times_said(i, kStarterIsFree));
                p.check_cell(kMerchant, true, when.c_str());
                p.run(3);
                for (int i = 0; i < 3; i++) p.check_found(kMerchant, i, "and nothing comes of it later");
            }
}

/// Who had him already gets nothing, loses nothing and reads nothing, also when his own door opens. And alone nobody reads anything.
TEST(Freed_WhoHadHimAlready) {
    Hunt p(3, 470);
    for (auto& m : p.all) m->game.shares_doors = true;
    p.has(1, kMerchant) = 1;
    p.into_a_level();
    p.host().game.open_the_cell(kMerchant);
    p.run(2);
    p.check_found(kMerchant, 1, "the one who lacked him");
    for (const int i : {0, 2}) CHECK(p.has(i, kMerchant) == 2 && p.game(i).counted[kMerchant] == 0 && p.times_said(i, "is free") == 0);
    Hunt alone(1, 471, 1);
    alone.set_out();
    alone.in_the_level();
    alone.host().game.open_the_cell(kMerchant);
    alone.run(1);
    CHECK(alone.has(0, kMerchant) == 2 && alone.host().game.said.empty());
}

/// Something ends in the moment in which the door opens, or some frames before or after it.
TEST(Freed_AtTheEnd) {
    enum End { TheOpenersConnection, TheOthersConnection, TheSession, TheLevel, TheRun };
    for (const End end : {TheOpenersConnection, TheOthersConnection, TheSession, TheLevel, TheRun})
        for (int frames = -6; frames <= 90; frames += frames < 12 ? 1 : 13) {
            const std::string when = testing::format("end %d, %d frames after the door", int(end), frames);
            Hunt p(3, 480, 1);
            for (auto& m : p.all) m->game.shares_doors = frames % 2 == 0;
            p.into_a_level();
            const auto ends = [&] {
                switch (end) {
                    case TheOpenersConnection: return p.lose(1, 0.05, true);
                    case TheOthersConnection: return p.lose(2, 0.05, true);
                    case TheSession: return p.leave(0);
                    case TheLevel:
                        for (auto& m : p.all) m->game.walk_to_exit();
                        return p.host().game.pull_exit(to_level(1));
                    case TheRun:
                        for (auto& m : p.all) m->game.die();
                        return;
                }
            };
            for (int i = 0; i > frames; i--) {
                if (i == 0) ends();
                p.step(p.frame);
            }
            const bool open = p.game(1).level == LevelState::Playing || p.game(1).level == LevelState::Finished;
            if (open) p.game(1).open_the_cell(kMerchant);
            for (int i = 0; i < frames; i++) p.step(p.frame);
            if (frames >= 0) ends();
            if (!open) continue;
            CHECK_EQ(p.has(1, kMerchant), 2);  // his own door, in his own game
            if (end == TheOpenersConnection || end == TheOthersConnection) {
                p.run(4);
                p[1].game.coming_back = p[2].game.coming_back = false;
                p.join(end == TheOpenersConnection ? 1 : 2);
                REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.together(2) && p.all_ready(); }), "%s:%s", when.c_str(), p.describe().c_str());
            } else if (end == TheSession) {
                // Whoever has not heard of it lacks him, until the host opens his game again in that level.
                p.run(6);
                p.open_session();
                p.join(1), p.join(2);
                REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.together(2) && p.all_ready(); }), "%s:%s", when.c_str(), p.describe().c_str());
            } else {
                REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() == Kind::Scoreboard && p.all_together(); }), "%s:%s", when.c_str(), p.describe().c_str());
            }
            p.run(2);
            for (int i = 0; i < 3; i++) p.check_found(kMerchant, i, when.c_str());
            p.check_no_mistakes();
        }
}

/// The last word of the host and the end of his game come to a guest in one heap, because his headset was off for some seconds.
TEST(Freed_TogetherWithTheEndOfTheSession) {
    RealParty p(2, 490);
    for (auto& m : p.all)
        for (auto& [who, value] : m->game.flags) value = 1;
    p.open_with_everybody();
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    p.host().game.start_run(new_run(p.random, true));
    p.run(2);
    REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }), "%s", p.describe().c_str());
    p[1].asleep = true;
    p.host().game.open_the_cell(kMerchant);
    p.run(0.1);
    p.leave(0);  // the host's machine waits three seconds for an answer to his last words
    p.run(5);
    p[1].asleep = false;
    CHECK_EQ(p[1].game.flags[kMerchant], 1);
    p.run(0.2);
    CHECK(!p[1].in_session());
    CHECK_EQ(p[1].game.flags[kMerchant], 2);
    REQUIRE(p.until(20, [&] { return p[1].game.scene == kHub && p[1].game.in_control(); }));
    CHECK_EQ(p[1].game.stores[kMerchant], 2);
    p.check_no_mistakes();
}

/// He has not come into the level before it ends. The host goes home, and in the hub of each of them the store is open the first time that he sees it.
TEST(Freed_BeforeHeLoadsTheHub) {
    for (const bool to_the_hub : {true, false}) {
        Hunt p(3, 500, 1);
        p.game(2).pace = {.load = 1, .load_spread = 0, .build = 50, .build_spread = 0};
        p.into_the_hub();
        p.set_out();
        REQUIRE(p.until(60, [&] { return p.host().game.in_control() && p.host().game.level == LevelState::Playing && p.together(1) && p.game(1).in_control(); }));
        p.game(1).open_the_cell(kMerchant);
        p.run(1.5);
        CHECK(p.has(2, kMerchant) == 1 && p.game(2).level == LevelState::Building);
        p.to_the_results(to_the_hub ? kToHub : to_level(1));
        p.host().game.press(to_the_hub ? Game::Button::Continue : Game::Button::ExitToHub);
        REQUIRE_MSG(p.until(90, [&] { return p.host().game.scene == kHub && p.all_ready(); }), "%s", p.describe().c_str());
        for (int i = 0; i < 3; i++) {
            p.check_found(kMerchant, i, "home");
            CHECK_MSG(p.game(i).stores[kMerchant] == 2, "machine %d stands before a store that is shut", i);
        }
        p.check_no_mistakes();
    }
}

/// A word can come while the old scene is gone and the next is not there: then nobody can be asked, and it waits.
TEST(Freed_BetweenTwoScenes) {
    int too_early = 0;
    for (int frames = 0; frames < 120; frames += 4) {
        Hunt p(2, 510, 1);
        p.open_session();
        p.set_out();
        p.in_the_level();
        p.host().game.walk_to_exit();
        p.game(1).pace = {.load = 1.5, .load_spread = 0, .build = 3, .build_spread = 0};
        p.join(1);
        REQUIRE(p.until(10, [&] { return p.game(1).loading(); }));
        for (int i = 0; i < frames; i++) p.step(p.frame);
        p.host().game.free_the_merchants();
        p.host().game.pull_exit(to_level(1));  // he is alone in it, and it ends at once
        REQUIRE(p.until(20, [&] { return p.host().game.kind() == Kind::Scoreboard; }));
        p.run(3);
        p.check_found(kMerchant, 1, testing::format("%d frames", frames).c_str());
        too_early += p.game(1).asked_too_early;
        p.check_no_mistakes();
    }
    CHECK_MSG(too_early > 0, "it has never come between two scenes");
}

// ---- whom the word is for

/// He had lost the connection when somebody was freed. He has been in that run, so he gets him: in the run, in the hub after it, or when he has been away for longer
/// than anybody keeps his number.
TEST(Freed_ComesBackLater) {
    enum Where { IntoTheRun, IntoTheHub, AfterSixMinutes };
    for (const Where where : {IntoTheRun, IntoTheHub, AfterSixMinutes}) {
        Hunt p(3, 520, 1);
        p.into_a_level();
        p.lose(1, 0, false);
        p.run(1);
        p.game(2).open_the_cell(kMerchant);
        p.run(2);
        CHECK(p.has(1, kMerchant) == 1 && p.has(0, kMerchant) == 2);
        if (where != IntoTheRun) p.home();
        if (where == AfterSixMinutes) p.run(360);
        REQUIRE(p.until(20, [&] { return p.game(1).in_control() && p.game(1).scene == kHub; }));
        p.join(1);
        REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.all_ready(); }), "%s", p.describe().c_str());
        for (int i = 0; i < 3; i++) p.check_found(kMerchant, i, testing::format("back %d", int(where)).c_str());
        if (where != IntoTheRun) CHECK_EQ(p.game(1).stores[kMerchant], 2);  // before he loads it
        CHECK_EQ(p.times_said(1, where == IntoTheRun ? kStarterIsFree : kStarterComes), 1);  // by where he is when he hears of it
        CHECK_EQ(p.times_said(1, "is free"), 1);
        p.check_no_mistakes();
    }
}

/// He comes back when that run is over and the others are in another one: the next, or the same begun anew because everybody was dead, or the one after some
/// more. They tell him of the last runs too, and he knows in which of them he was.
TEST(Freed_BackInTheNextRun) {
    enum Next { TheNext, BegunAnew, AfterThreeMore };
    for (const Next next : {TheNext, BegunAnew, AfterThreeMore}) {
        Hunt p(3, 525, 1);
        p.into_a_level();
        p.lose(1, 0, false);
        p.run(1);
        p.game(2).open_the_cell(kMerchant);
        p.run(2);
        CHECK(p.has(1, kMerchant) == 1 && p.has(0, kMerchant) == 2 && p.has(2, kMerchant) == 2);
        if (next == BegunAnew) {
            p.host().game.die(), p.game(2).die();
            REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() == Kind::Scoreboard && !p.host().game.loading(); }), "%s", p.describe().c_str());
            p.run(1);
            p.host().game.press(Game::Button::Restart);
            p.in_the_level();
        }
        for (int i = 0; i < (next == TheNext ? 1 : next == AfterThreeMore ? 4 : 0); i++) {
            p.home();
            p.set_out();
            p.in_the_level();
        }
        REQUIRE(p.until(20, [&] { return p.game(1).in_control() && p.game(1).scene == kHub; }));
        p.join(1);
        REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.all_ready(); }), "%s", p.describe().c_str());
        p.run(1);
        for (int i = 0; i < 3; i++) p.check_found(kMerchant, i, testing::format("next %d", int(next)).c_str());
        p.check_no_mistakes();
    }
}

/// The other way round: it is he who has opened the door, and the others have never heard of it. They hear of it whenever he is back.
TEST(Freed_HeHasDoneItAndIsBackInTheNextRun) {
    for (const bool the_host_crashes : {false, true}) {
        Hunt p(3, 526, 1);
        p.into_a_level();
        p.lose(1, 0, true);  // he still stands there, and looks for his host
        p.game(1).open_the_cell(kMerchant);
        p.run(0.5);
        p.give_up(1);
        p.run(1);
        CHECK(p.has(1, kMerchant) == 2 && p.has(0, kMerchant) == 1 && p.has(2, kMerchant) == 1);
        p.home();
        if (the_host_crashes) {
            p.restart(0);
            p.run(0.5);
            p.host().game.continue_game();
            REQUIRE(p.until(30, [&] { return p.host().game.scene == kHub && p.host().game.in_control() && p.game(2).in_control() && p.game(2).scene == kHub; }));
            p.open_session();
            p.join(2);
            REQUIRE_MSG(p.until(30, [&] { return p.together(2) && p.all_ready(); }), "%s", p.describe().c_str());
        }
        p.set_out();
        p.in_the_level();
        REQUIRE(p.until(20, [&] { return p.game(1).in_control() && p.game(1).scene == kHub; }));
        p.join(1);
        REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.all_ready(); }), "%s", p.describe().c_str());
        p.run(1);
        for (int i = 0; i < 3; i++) p.check_found(kMerchant, i, the_host_crashes ? "the host was started again" : "the next run");
        p.check_no_mistakes();
    }
}

/// His own game has crashed in the run. He starts it again and comes back: into that run, into the hub after it, or after days, when the others have been closed too.
TEST(Freed_HisGameHasCrashed) {
    enum Where { IntoTheRun, IntoTheHub, AfterDays };
    for (const Where where : {IntoTheRun, IntoTheHub, AfterDays}) {
        Hunt p(3, 527, 1);
        p.into_a_level();
        p.restart(1);
        p.run(1);
        p.game(2).open_the_cell(kMerchant);
        p.run(2);
        if (where != IntoTheRun) p.home();
        if (where == AfterDays) {
            p.leave(2);
            p.restart(0);
            p.run(0.5);
            p.host().game.continue_game();
            REQUIRE(p.until(20, [&] { return p.host().game.scene == kHub && p.host().game.in_control(); }));
            p.open_session();
        }
        p.game(1).continue_game();
        REQUIRE(p.until(20, [&] { return p.game(1).scene == kHub && p.game(1).in_control(); }));
        p.join(1);
        REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.all_ready(); }), "%s", p.describe().c_str());
        p.run(1);
        for (int i = 0; i < 3; i++) p.check_found(kMerchant, i, testing::format("crashed %d", int(where)).c_str());
        if (where != IntoTheRun) CHECK_EQ(p.game(1).stores[kMerchant], 2);
        p.check_no_mistakes();
    }
}

/// It ends before it could be written into his save: "run" is off, so that has to wait until his level stands. He hears of it again.
TEST(Freed_HisGameCrashesBeforeItIsInHisSave) {
    Hunt p(2, 530, 1);
    p.game(1).stock_levels = true;
    p.set_out();
    p.in_the_level();
    p.host().game.open_the_cell(kMerchant);
    p.open_session();
    p.join(1);
    REQUIRE(p.until(20, [&] { return p.game(1).level == LevelState::Building; }));
    p.run(0.5);
    CHECK_EQ(p.has(1, kMerchant), 1);
    p.restart(1);
    p.run(0.5);
    p.game(1).continue_game();
    REQUIRE(p.until(20, [&] { return p.game(1).scene == kHub && p.game(1).in_control(); }));
    p.join(1);
    REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.all_ready(); }), "%s", p.describe().c_str());
    p.run(1);
    p.check_found(kMerchant, 1, "he was not in his save yet");
}

/// Another profile of the same game has other saves, and has been in none of these runs. The first one has its own again when it is played again.
TEST(Freed_AnotherProfile) {
    Hunt p(2, 528, 1);
    p.into_a_level();
    p.lose(1, 0, false);
    p.run(1);
    p.host().game.open_the_cell(kMerchant);
    p.run(1);
    p.home();
    REQUIRE(p.until(20, [&] { return p.game(1).in_control() && p.game(1).scene == kHub; }));
    const auto comes_again = [&] {
        p.game(1).start_scene_for_test(kHub);
        p.run(1);
        p.join(1);
        REQUIRE(p.until(20, [&] { return p.together(1) && p.all_ready(); }));
        p.run(2);
    };
    std::vector<u8> elsewhere = std::exchange(p.game(1).runs_kept, {});
    comes_again();
    CHECK(p.has(1, kMerchant) == 1 && p.times_said(1, "is free") == 0);
    p.leave(1);
    p.run(1);
    p.game(1).runs_kept = std::move(elsewhere);
    comes_again();
    p.check_found(kMerchant, 1, "his own profile");
}

/// He joins at the results and waits in his own hub, whose store has asked his save already. What he reads is true there.
TEST(Freed_WhatHeReadsInAHub) {
    Hunt p(2, 529, 1);
    p.open_session();
    p.set_out();
    p.in_the_level();
    p.host().game.open_the_cell(kMerchant);
    p.to_the_results(to_level(1));
    p.join(1);
    p.run(3);
    CHECK(p[1].core.step() == Step::Wait && p.game(1).scene == kHub && p.has(1, kMerchant) == 2);
    CHECK(p.times_said(1, kStarterComes) == 1 && p.times_said(1, "is free") == 1);
}

/// His headset is off from before the door opens until the host has begun another run. When he puts it on he hears all of it within one frame.
TEST(Freed_SleepsIntoTheNextRun) {
    Hunt p(3, 530, 1);
    p.into_a_level();
    p.put_to_sleep(1, 45);
    p.run(0.5);
    p.host().game.open_the_cell(kMerchant);
    p.run(1);
    p.to_the_results(to_level(1));
    p.host().game.press(Game::Button::ExitToHub);
    REQUIRE(p.until(20, [&] { return p.host().game.scene == kHub && p.host().game.in_control(); }));
    p.set_out();
    REQUIRE(p.until(20, [&] { return p.host().game.kind() == Kind::Facility; }));
    CHECK(p.host().core.freed().who == 0);  // it is another run
    REQUIRE(p.net.now < p.net.restored());
    while (p.net.now < p.net.restored()) p.step(p.frame);
    p[1].asleep = false;
    p.run(1);
    p.check_found(kMerchant, 1, "when he wakes up");
    REQUIRE_MSG(p.until(60, [&] { return p.all_ready(); }), "%s", p.describe().c_str());
    p.check_no_mistakes();
}

/// The same with the mod's own sessions: they are not over when he wakes up.
TEST(Freed_SleepsIntoTheNextRunWithRealSessions) {
    RealParty p(3, 531);
    for (auto& m : p.all)
        for (auto& [who, value] : m->game.flags) value = 1;
    p.open_with_everybody();
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    p.host().game.start_run(new_run(p.random, true));
    p.run(2);
    REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready() && p.host().game.level == LevelState::Playing; }), "%s", p.describe().c_str());
    p[1].asleep = true;
    p.run(0.5);
    p.host().game.open_the_cell(kMerchant);
    p.run(1);
    for (int i : {0, 2}) p[i].game.walk_to_exit(true);
    p.run(0.3);
    p.host().game.pull_exit(kToHub);
    REQUIRE_MSG(p.until(45, [&] { return p.host().game.kind() == Kind::Scoreboard && !p.host().game.loading(); }), "%s", p.describe().c_str());
    p.run(0.5);
    p.host().game.press(Game::Button::ExitToHub);
    REQUIRE(p.until(20, [&] { return p.host().game.scene == kHub && p.host().game.in_control(); }));
    p.host().game.start_run(new_run(p.random, true));
    REQUIRE(p.until(20, [&] { return p.host().game.kind() == Kind::Facility; }));
    CHECK(p[1].in_session() && p[1].game.flags[kMerchant] == 1 && p.host().core.freed().who == 0);
    p[1].asleep = false;
    REQUIRE_MSG(p.until(90, [&] { return p.all_ready() && p.together(1); }), "%s", p.describe().c_str());
    p.run(2);
    for (int i = 0; i < 3; i++) CHECK_MSG(p[i].game.flags[kMerchant] == 2 && p[i].game.counted[kMerchant] == 1, "machine %d has %d", i, p[i].game.flags[kMerchant]);
    p.check_no_mistakes();
}

/// Whoever joins in the hub and was not in the run gets nobody for nothing, also when his number was that of somebody who was in it.
TEST(Freed_AStrangerInTheHub) {
    for (const bool old_number : {false, true}) {
        Hunt p(3, 540, 1);
        p.into_a_level(2);
        p.host().game.open_the_cell(kMerchant);
        p.run(1.5);
        p.check_found(kMerchant, 1, "he was there");
        p.home();
        const int who = old_number ? 1 : 2;
        if (old_number) {
            p.restart(1);  // the number is that of somebody else's machine now
            p.game(1).runs_kept.clear();
            p.game(1).note_.reset();
            p.has(1, kMerchant) = 1;
            p.game(1).counted.clear();
            p.game(1).said.clear();
            p.run(0.5);
            p.game(1).continue_game();
            REQUIRE(p.until(20, [&] { return p.game(1).scene == kHub && p.game(1).in_control(); }));
        }
        p.join(who);
        REQUIRE(p.until(20, [&] { return p.together(who) && p.all_ready(); }));
        p.run(5);
        CHECK(p.has(who, kMerchant) == 1 && p.game(who).counted[kMerchant] == 0 && p.times_said(who, "is free") == 0);
        // So he can be locked up in the next one again.
        p.set_out();
        p.in_the_level();
        p.check_cell(kMerchant, true, "for the stranger");
        p.host().game.open_the_cell(kMerchant);
        p.run(1.5);
        p.check_found(kMerchant, who, "now he was there");
        CHECK(p.has(0, kMerchant) == 2 && p.host().game.counted[kMerchant] == 1);
        p.check_no_mistakes();
    }
}

/// The host has freed him while he was alone in the run. Whoever comes into it gets him, and whoever comes only into the hub does not.
TEST(Freed_BeforeAnybodyWasThere) {
    for (const bool open : {false, true}) {
        Hunt p(3, 550, 1);
        if (open) p.open_session();
        p.set_out();
        p.in_the_level();
        p.host().game.open_the_cell(kMerchant);
        p.run(5);
        if (!open) p.open_session();
        p.join(1);
        REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.all_ready(); }), "%s", p.describe().c_str());
        p.check_cell(kMerchant, true, "as it was built");
        p.run(0.5);
        p.check_found(kMerchant, 1, "in the run");
        p.home();
        p.join(2);
        REQUIRE(p.until(20, [&] { return p.together(2) && p.all_ready(); }));
        p.run(3);
        CHECK_EQ(p.has(2, kMerchant), 1);
    }
    // At the results he cannot come to the host, but into the run he has come.
    Hunt p(2, 551, 1);
    p.open_session();
    p.set_out();
    p.in_the_level();
    p.host().game.open_the_cell(kMerchant);
    p.to_the_results(to_level(1));
    p.join(1);
    p.run(2);
    CHECK(p[1].core.step() == Step::Wait && p.game(1).scene == kHub);
    p.check_found(kMerchant, 1, "while he waits for the next level");
}

/// The host kills him in the hub, so he has to find him again. The word about the last run does not bring him back, whatever is switched off or opened anew.
TEST(Freed_NotAfterHisDeath) {
    Hunt p(2, 560, 1);
    p.into_a_level();
    p.game(1).open_the_cell(kMerchant);
    p.run(1.5);
    p.home();
    p.has(0, kMerchant) = 1;
    p.run(5);
    CHECK_EQ(p.has(0, kMerchant), 1);
    p.switch_off(0);
    p.run(1);
    p.switch_on(0);
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    p.run(3);
    CHECK_EQ(p.has(0, kMerchant), 1);
    p.leave(0);
    p.run(3);
    p.open_session();
    p.join(1);
    REQUIRE(p.until(20, [&] { return p.together(1) && p.all_ready(); }));
    p.run(3);
    CHECK(p.has(0, kMerchant) == 1 && p.has(1, kMerchant) == 2);
    // The next run can hold him again, and gives him back.
    p.set_out();
    p.in_the_level();
    p.check_cell(kMerchant, true, "after his death");
    p.game(1).open_the_cell(kMerchant);
    p.run(1.5);
    CHECK(p.has(0, kMerchant) == 2 && p.host().game.counted[kMerchant] == 2 && p.game(1).counted[kMerchant] == 1);
    p.check_no_mistakes();
}

/// The same when the run goes on another day: he is still in that run, and everybody who has been in it has got him.
TEST(Freed_NotAfterHisDeathAnotherDay) {
    Hunt p(2, 561, 1);
    p.lookout = true;
    p.into_a_level();
    p.game(1).open_the_cell(kMerchant);
    p.run(1.5);
    p.to_the_results(to_level(1));
    p.host().game.quit_from_scoreboard();
    p.run(10);
    p.has(1, kMerchant) = 1;  // in his own hub meanwhile
    p.game(1).said.clear();
    p.restart(0);
    p.restart(1);
    p.run(0.5);
    p.host().game.continue_game();
    p.game(1).continue_game();
    REQUIRE_MSG(p.until(90, [&] { return p.together(1) && p.all_ready() && p.host().game.level == LevelState::Playing; }), "%s", p.describe().c_str());
    p.run(3);
    CHECK_EQ(int(p.host().core.freed().who), int(run::bit_of(1)));
    CHECK(p.has(1, kMerchant) == 1 && p.game(1).counted[kMerchant] == 1 && p.times_said(1, "is free") == 0);
}

/// Each run has a word of its own, and what was said about the last one does no harm to it.
TEST(Freed_AgainInTheNextRun) {
    Hunt p(3, 570, 1);
    p.into_a_level(2);
    p.host().game.open_the_cell(kMerchant);
    p.run(1.5);
    p.on_to(1);
    p.join(2);  // he has not seen the first level, but he is in the run
    REQUIRE_MSG(p.until(60, [&] { return p.together(2) && p.all_ready(); }), "%s", p.describe().c_str());
    p.run(0.5);
    p.check_found(kMerchant, 2, "a level later");
    p.check_cell(kPocket, true, "two in one level"), p.check_cell(kFashion, true, "two in one level");
    p.game(2).open_the_cell(kPocket);
    p.run(1.5);
    p.game(1).open_the_cell(kFashion);
    p.run(1.5);
    for (int i = 0; i < 3; i++)
        for (const std::string& who : {kMerchant, kPocket, kFashion}) p.check_found(who, i, "three of them");
    CHECK_EQ(int(p.host().core.freed().who), 0b01110);
    p.home();
    p.set_out();
    p.in_the_level();
    p.check_cell(kMerchant, false, "everybody has him by now");
    CHECK(p.host().core.freed().who == 0 && p[1].core.freed().who == 0);
    p.check_no_mistakes();
}

/// The host's game has crashed, and each of them goes on with the run by himself. From there on these are two runs: whom one of them frees is not free in the other.
TEST(Freed_EachGoesOnByHimself) {
    Hunt p(2, 575, 1);
    p.into_a_level();
    p.on_to(1);
    p.restart(0);
    REQUIRE(p.until(30, [&] { return p.game(1).scene == kHub && p.game(1).in_control(); }));
    CHECK_EQ(p[1].core.set_out(p.game(1).note_->world), std::string());
    REQUIRE(p.until(30, [&] { return p.game(1).level == LevelState::Playing && p.game(1).in_control(); }));
    p.game(1).open_the_cell(kPocket);
    p.run(1);
    p.host().game.continue_game();
    REQUIRE(p.until(20, [&] { return p.host().game.scene == kHub && p.host().game.in_control(); }));
    CHECK_EQ(p.host().core.set_out(p.host().game.note_->world), std::string());
    REQUIRE(p.until(30, [&] { return p.host().game.level == LevelState::Playing && p.host().game.in_control(); }));
    p.join(1);
    REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.all_ready(); }), "%s", p.describe().c_str());
    p.run(3);
    CHECK(p.has(0, kPocket) == 1 && p.host().game.told[kPocket] == 1 && p.has(1, kPocket) == 2);
    p.check_no_mistakes();
}

/// The guest is cut off, stops waiting and hosts on in the level where he stands, while the host is still in hers. Or he goes on alone from the results. From there
/// on it is a run of his own: whom he frees there is still locked up in hers. Who is with him has him.
TEST(Freed_HeGoesOnWhileTheHostPlaysOn) {
    for (const bool from_the_results : {false, true}) {
        Hunt p(3, 576, 1);
        p.into_a_level();
        const std::string who = from_the_results ? kPocket : kMerchant;
        if (from_the_results) p.to_the_results(to_level(1));
        p.lose(1, 0, from_the_results);
        p.step(p.frame);
        if (from_the_results) {
            p.game(1).press(Game::Button::Continue);
            p.on();
        }
        if (!from_the_results) p.open_session_of(1);
        REQUIRE_MSG(p.until(60, [&] { return p.game(1).level == LevelState::Playing && p.game(1).in_control(); }), "%s", p.describe().c_str());
        CHECK_EQ(p[1].core.saves_run(), from_the_results);
        const u32 hers = p.host().core.freed().run;
        p.game(1).open_the_cell(who);
        p.run(2);
        CHECK(p.has(1, who) == 2 && p.has(0, who) == 1);
        CHECK(p[1].core.freed().run != hers && p[1].core.freed().who == run::bit_of(run::person_of(who)));
        p.leave(1);
        REQUIRE_MSG(p.until(60, [&] { return p.game(1).in_control(); }), "%s", p.describe().c_str());
        p.join(1);
        REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.all_ready(); }), "%s", p.describe().c_str());
        p.run(3);
        CHECK(p.has(0, who) == 1 && p.has(2, who) == 1 && p[1].core.freed().run == hers);
        // In hers he is free as soon as somebody opens his door there, also for him who has him.
        p.game(1).open_the_cell(who);
        p.run(2);
        for (int i = 0; i < 3; i++) p.check_found(who, i, "in hers");
        p.check_no_mistakes();
    }
}

/// The same with the mod's own sessions: he waits for his host, stops waiting, and hosts on in the level where he stands.
TEST(Freed_StopsWaitingAndHostsOn) {
    RealParty p(2, 577);
    for (auto& m : p.all)
        for (auto& [who, value] : m->game.flags) value = 1;
    p.open_with_everybody();
    REQUIRE(p.until(20, [&] { return p.all_ready(); }));
    p.host().game.start_run(new_run(p.random, true));
    p.run(2);
    REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready() && p.host().game.level == LevelState::Playing; }), "%s", p.describe().c_str());
    p.outage(1, 90);
    p.run(80);
    REQUIRE(p.state(1) == mod::session::State::Connected && p[1].core.status() == "The host is away");
    p.give_up(1);
    p.step(p.frame);
    p.step(p.frame);
    REQUIRE(p.state(1) == mod::session::State::Idle);
    p[1].game.wants_session = true;
    p.run(1);
    CHECK_MSG(p.state(1) == mod::session::State::Hosting, "%s", p.describe().c_str());
    REQUIRE_MSG(p.until(20, [&] { return p[1].game.level == LevelState::Playing && p[1].game.in_control(); }), "%s", p.describe().c_str());
    p[1].game.open_the_cell(kMerchant);
    p.run(30);
    p.leave(1);
    REQUIRE_MSG(p.until(60, [&] { return p.state(1) == mod::session::State::Idle && p[1].game.in_control(); }), "%s", p.describe().c_str());
    p.join(1);
    REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.all_ready(); }), "%s", p.describe().c_str());
    p.run(3);
    CHECK(p[1].game.flags[kMerchant] == 2 && p.host().game.flags[kMerchant] == 1);
}

// ---- another day

/// The level is made before anybody has come. The note says who will, and whom he has found.
TEST(Found_AnotherDay) {
    enum Case { OneLacksHim, NobodyDoes, HeHasFoundHimAtHome };
    for (const Case how : {OneLacksHim, NobodyDoes, HeHasFoundHimAtHome}) {
        Hunt p(3, 580 + u64(how));
        p.lookout = true;
        if (how != NobodyDoes) p.has(1, kPocket) = 1;
        p.into_a_level();
        REQUIRE(p.host().game.note_ && p.host().game.note_->about.size() == 2);
        CHECK_EQ(int(run::decode_about({reinterpret_cast<const u8*>(p.host().game.note_->about[0].data()), p.host().game.note_->about[0].size()}).values[2]), how == NobodyDoes ? 2 : 1);
        p.to_the_results(to_level(1));
        p.host().game.quit_from_scoreboard();
        p.run(10);
        p.restart(0);
        p.run(0.5);
        if (how == HeHasFoundHimAtHome) p.has(1, kPocket) = 2;  // by a run of his own: the host's game cannot know it before he is there
        p.host().game.continue_game();
        REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.together(2) && p.all_ready(); }), "%d:%s", int(how), p.describe().c_str());
        p.check_cell(kPocket, how != NobodyDoes, testing::format("another day %d", int(how)).c_str());
        CHECK_EQ(p.host().game.made_for, 3);
    }
}

/// After a crash of the host's game the level is made anew, by what the note says and by what those say who are with him already. The note has everybody's last word.
TEST(Found_AfterACrash) {
    for (const bool since : {false, true})
        for (const bool waits_with_him : {false, true}) {
            Hunt p(3, 590);
            p.lookout = !waits_with_him;
            p.has(1, kPocket) = 1;
            p.into_a_level();
            p.on_to(1);
            p.check_cell(kPocket, true, "before the crash");
            if (since) p.has(1, kPocket) = 2;
            p.run(1.5);
            p.restart(0);
            p.run(0.5);
            p.host().game.continue_game();
            REQUIRE(p.until(30, [&] { return p.host().game.scene == kHub && p.host().game.in_control() && p.game(1).in_control() && p.game(1).scene == kHub; }));
            if (waits_with_him) {
                p.open_session();
                p.join(1);
                REQUIRE(p.until(20, [&] { return p.together(1) && p.all_ready(); }));
            }
            CHECK_EQ(p.host().core.set_out(p.host().game.note_->world), std::string());
            p.run(1);
            REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.all_ready() && p.host().game.level == LevelState::Playing; }), "%s", p.describe().c_str());
            p.check_cell(kPocket, !since, "after the crash");
        }
}

/// Whom the run has freed is free in it another day too, for who was away when it happened and for who comes into it then. The game of the host has been
/// closed at the results, or has crashed in the level; and a host with whom nobody has ever been has no note about her run.
TEST(Freed_GoesOnAnotherDay) {
    enum Case { Saved, Crashed, SavedAlone };
    for (const Case how : {Saved, Crashed, SavedAlone}) {
        Hunt p(4, 595 + u64(how), 1);
        p.lookout = true;
        if (how == SavedAlone) {
            p.open_session();
            p.set_out();
            p.in_the_level();
        } else {
            p.into_a_level(3);
            p.lose(1, 0, false);
            p[1].stopped = true;  // nobody fetches him meanwhile
            p.run(1);
        }
        const int opener = how == SavedAlone ? 0 : 2;
        p.game(opener).open_the_cell(kMerchant);
        p.run(2);
        CHECK(p.has(1, kMerchant) == 1 && p.has(0, kMerchant) == 2);
        if (how == Crashed) {
            p.on_to(1);
        } else {
            p.to_the_results(to_level(1));
            p.host().game.quit_from_scoreboard();
            p.run(10);
        }
        p.restart(0);
        p.run(0.5);
        p[1].stopped = false;
        p.host().game.continue_game();
        if (how == Crashed) {
            REQUIRE(p.until(30, [&] { return p.host().game.scene == kHub && p.host().game.in_control(); }));
            CHECK_EQ(p.host().core.set_out(p.host().game.note_->world), std::string());
            p.run(2);
        }
        REQUIRE_MSG(p.until(90, [&] { return p.host().game.level == LevelState::Playing && p.host().game.in_control(); }), "%s", p.describe().c_str());
        CHECK_EQ(p.host().game.run->info.stage.stage, 1);
        if (how == SavedAlone) p.open_session();
        for (const int i : {1, 2, 3})  // the last one has never been in it
            if (!p[i].in_session()) p.join(i);
        REQUIRE_MSG(p.until(90, [&] { return p.together(1) && p.together(2) && p.together(3) && p.all_ready(); }), "%s", p.describe().c_str());
        p.run(3);
        for (int i = 0; i < 4; i++) p.check_found(kMerchant, i, testing::format("another day %d", int(how)).c_str());
        p.check_no_mistakes();
    }
}

/// Somebody has left levels ago and lacks one whom the host has. The level with which the run goes on another day is made for those who were in the last one, as
/// for their number: alone it is the level of the game.
TEST(Found_AnotherDayWithoutWhoHasLeft) {
    for (const bool quits : {false, true})
        for (const bool somebody_stays : {false, true}) {
            Hunt p(3, 598);
            p.lookout = true;
            p.has(1, kCanned) = 1;
            p.into_a_level(somebody_stays ? 3 : 2);
            p[1].stopped = true;
            p.leave(1);
            p.run(2);
            p.on_to(1);
            p.to_the_results(to_level(2));
            if (quits) {
                p.host().game.quit_from_scoreboard();
                p.run(10);
                p.restart(0);
                p.run(0.5);
                p.host().game.continue_game();
            } else {
                p.host().game.press(Game::Button::Continue);
            }
            REQUIRE_MSG(p.until(90, [&] { return p.host().game.level == LevelState::Playing && p.host().game.in_control() && (!somebody_stays || p.together(2)); }), "%s", p.describe().c_str());
            CHECK_EQ(p.host().game.run->info.stage.stage, 2);
            CHECK_EQ(p.host().game.made_for, somebody_stays ? 2 : 1);
            p.check_cell(kCanned, false, testing::format("quits %d, somebody stays %d", quits, somebody_stays).c_str());
        }
}

/// The host is without "run", so nobody has written down with whom the level was made. Somebody is freed in it, and then it is described anew: "scene" goes off
/// and on, or she opens her game in it only now. It is still the level that it was.
TEST(Found_WithoutRunTheLevelSaysItItself) {
    for (const bool opens_later : {false, true}) {
        Hunt p(2, 599, 1);
        p.host().game.stock_levels = true;
        if (opens_later) {
            p.set_out();
            p.in_the_level();
        } else {
            p.into_a_level();
        }
        p.host().game.open_the_cell(kMerchant);
        p.run(1);
        if (opens_later) {
            p.open_session();
            p.join(1);
        } else {
            p.switch_off(0);
            p.run(1);
            p.switch_on(0);
        }
        p.run(20);
        CHECK_MSG(p[1].left_because.empty(), "he has left: '%s'", p[1].left_because.empty() ? "" : p[1].left_because[0].c_str());
        REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.all_ready(); }), "%s", p.describe().c_str());
        p.check_cell(kMerchant, true, opens_later ? "opened later" : "off and on");
        p.run(0.5);
        for (int i = 0; i < 2; i++) p.check_found(kMerchant, i, "without run");
    }
}

/// He plays alone in an open game and frees somebody, closes his game and opens it again in that level: whoever comes builds what stands there, and has him.
TEST(Found_OpenedAgainInTheLevel) {
    Hunt p(2, 602, 1);
    p.open_session();
    p.set_out();
    p.in_the_level();
    p.host().game.open_the_cell(kMerchant);
    p.run(1);
    p.leave(0);
    p.run(1);
    p.open_session();
    p.run(1);
    p.join(1);
    REQUIRE_MSG(p.until(60, [&] { return p.together(1) && p.all_ready(); }), "%s", p.describe().c_str());
    p.run(1);
    p.check_cell(kMerchant, true, "opened again");
    p.check_found(kMerchant, 1, "opened again");
}
