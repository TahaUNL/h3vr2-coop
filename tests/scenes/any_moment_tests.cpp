// A run that goes on another day (another_day_tests.cpp), with the moment of what happens moved step by step over all that is under way there: whoever
// ends his game, saves and starts again when, the run goes on with everybody, for so many, and each has exactly what was his.
#include <algorithm>

#include "real_party.hpp"

using namespace made_up;

namespace {

#if defined(_DEBUG)
constexpr int kStep = 9;  // every moment takes as long as twenty there
#else
constexpr int kStep = 1;
#endif

run::Exit to_level(int stage) { return {.to_hub = false, .stage = {0, stage}}; }
u64 key_of(Machine& m) { return scene::run_key(m.game.run->info); }
/// Without what everybody is given in the first level.
std::set<int> own(const std::set<int>& things) { return {things.begin(), things.lower_bound(100'000)}; }

/// In memory, or with real sessions.
struct Evening {
    const std::unique_ptr<Party> party;
    Party& p;

    Evening(int machines, u64 seed, bool real) : party(real ? std::make_unique<RealParty>(machines, seed) : std::make_unique<Party>(machines, seed)), p(*party) {
        p.lookout = true;
        for (auto& m : p.all) m->game.gives_sets = true;
        p.each_frame = [this] {
            for (auto& m : p.all) judge(*m);
        };
        p.open_with_everybody();
        p.run(1);
        REQUIRE_MSG(p.until(40, [&] { return std::all_of(p.all.begin(), p.all.end(), [](const auto& m) { return m->in_session(); }) && p.all_ready(); }), "in the hub:%s", p.describe().c_str());
        p.host().game.start_run(new_run(p.random, true));
        p.run(2);
        in_the_level();
        for (int i = 0; i < p.size(); i++) p[i].game.pick_up(10 + i);
    }
    static void judge(const Machine& m) {
        const Game& g = m.game;
        const auto both = [](const std::set<int>& a, const std::set<int>& b) { return std::any_of(a.begin(), a.end(), [&](int thing) { return b.count(thing) > 0; }); };
        if (g.saved_things && (both(*g.saved_things, g.hub_things) || both(*g.saved_things, g.carried))) CHECK_MSG(false, "machine %d has a thing in the saved run and somewhere else", m.number);
        if (g.level == LevelState::Playing && !g.loading() && both(g.carried, g.hub_things)) CHECK_MSG(false, "machine %d has a thing on him and in his hub", m.number);
    }
    void in_the_level() {
        REQUIRE_MSG(p.until(120, [&] { return p.host().game.level == LevelState::Playing && p.host().game.in_control() && p.all_ready(); }), "in the level:%s", p.describe().c_str());
    }
    void to_the_results(int next) {
        for (auto& m : p.all)
            if (m->in_session() && m->game.level == LevelState::Playing) m->game.walk_to_exit();
        p.run(0.5);
        p.host().game.pull_exit(to_level(next));
        REQUIRE_MSG(p.until(40, [&] { return p.host().game.kind() == Kind::Scoreboard && !p.host().game.loading() && p.all_together(); }), "at the results:%s", p.describe().c_str());
        p.run(0.2);
    }
    void next_level() {
        p.host().game.press(Game::Button::Continue);
        p.run(2);
        in_the_level();
    }
    void all_are_in_it(const char* when, int moment) {
        REQUIRE_MSG(p.until(200, [&] {
            for (int i = 1; i < p.size(); i++)
                if (!p.together(i)) return false;
            return p.all_ready() && p.host().game.kind() == Kind::Facility;
        }), "%s, moment %d:%s", when, moment, p.describe().c_str());
    }
};

}  // namespace

/// The guest's game ends at any moment of the two seconds around the host's press on one of the two buttons, and he starts it again at once.
TEST(AnyMoment_AroundTheHostsPress) {
    for (int k = 0; k < 160 && !testing::failures(); k += kStep) {
        Evening e(2, 40'000 + u64(k), k % 2 == 1);
        Party& p = e.p;
        const u64 key = key_of(p.host());
        e.to_the_results(1);
        const bool saves = k % 5 != 4;
        const double after = -0.3 + 0.05 * (k % 40);
        const auto press = [&] { saves ? p.host().game.quit_from_scoreboard() : p.host().game.press(Game::Button::Continue); };
        if (after < 0) p.restart(1), p.run(-after), press();
        else press(), p.run(after), p.restart(1);
        // On his way into the next level, or in it, he has it on him, and it is lost with his game, as alone.
        const std::set<int> his = p[1].game.hub_things.empty() ? std::set<int>{} : std::set<int>{11};
        CHECK_MSG(!saves || !his.empty(), "%d", k);
        p.run(0.2);
        p[1].game.continue_game();
        p.run(5);
        if (saves) {
            p.restart(0);
            p.run(0.3);
            p.host().game.continue_game();
        }
        e.all_are_in_it("around the press", k);
        CHECK_MSG(key_of(p.host()) == key && own(p.host().game.carried) == std::set<int>{10} && own(p[1].game.carried) == his, "moment %d: the host has %d things, the guest %d", k,
                  int(p.host().game.carried.size()), int(p[1].game.carried.size()));
        CHECK_MSG(!saves || p.host().game.made_for == 2, "moment %d: for %d", k, p.host().game.made_for);
        p.check_no_mistakes();
    }
}

/// Saved and gone on with for some days, with the games of the others closed on some of them and open all night on others, and everybody there in any order.
TEST(AnyMoment_ForDays) {
    for (int seed = 0; seed < 60 && !testing::failures(); seed += kStep) {
        Evening e(3, 50'000 + u64(seed), seed % 3 == 0);
        Party& p = e.p;
        net::Random dice(u64(seed) + 7);
        const u64 key = key_of(p.host());
        for (int day = 1; day < 5 && !testing::failures(); day++) {
            e.to_the_results(day);
            for (int i = 1; i < 3; i++)
                if (dice.chance(0.3)) p.restart(i);
            p.run(dice.between(0, 1));
            p.host().game.quit_from_scoreboard();
            p.run(dice.between(0.1, 8));
            p.restart(0);
            for (int i = 1; i < 3; i++)
                if (dice.chance(0.4)) p.restart(i);
            p.run(0.3);
            for (int i = 0; i < 3; i++) {
                Game& g = p[(i + seed) % 3].game;
                if (g.kind() == Kind::Start && !g.loading()) g.continue_game();
                p.run(dice.between(0.05, 7));
            }
            e.all_are_in_it("another day", seed * 10 + day);
            CHECK_MSG(p.host().game.run->info.stage.stage == day && key_of(p.host()) == key && p.host().game.made_for == 3, "seed %d, day %d: level %d for %d", seed, day,
                      p.host().game.run->info.stage.stage, p.host().game.made_for);
            for (int i = 0; i < 3; i++) CHECK_MSG(own(p[i].game.carried) == std::set<int>{10 + i}, "seed %d, day %d: machine %d has %d things", seed, day, i, int(p[i].game.carried.size()));
            CHECK_MSG(p[1].game.paid.size() == 1 && p[2].game.paid.size() == 1, "seed %d, day %d: somebody has paid again", seed, day);
            p.check_no_mistakes();
        }
    }
}

/// The host's game crashes at the results, while the next level loads, or in it, and he goes on from the panel after any time up to six minutes: the others are still waiting
/// for him, are on their way home, or are at home.
TEST(AnyMoment_AfterTheHostsCrash) {
    int from_home = 0, by_themselves = 0;
    for (int k = 0; k < 120 && !testing::failures(); k += kStep) {
        Evening e(3, 60'000 + u64(k), true);
        Party& p = e.p;
        const u64 key = key_of(p.host());
        e.to_the_results(1);
        enum Where { AtTheResults, OnTheWay, InTheLevel, AtItsResults };
        const Where where = Where(k % 4);
        if (where == OnTheWay) p.host().game.press(Game::Button::Continue), p.run(0.2 + 0.1 * (k % 60));
        if (where >= InTheLevel) e.next_level();
        if (where == AtItsResults) e.to_the_results(2);
        std::set<int> had[3];
        for (int i = 1; i < 3; i++) had[i] = p[i].game.between ? *p[i].game.between : p[i].game.carried;
        p.restart(0);
        p.run(0.4);
        p.host().game.continue_game();
        REQUIRE(p.until(20, [&] { return p.host().game.scene == kHub && p.host().game.in_control(); }));
        p.run(double((k * 37) % 370));
        (p[1].game.coming_back || p[1].in_session() ? by_themselves : from_home)++;
        CHECK_EQ(p.host().core.set_out(p.host().game.note_->world), std::string());
        e.all_are_in_it("after the crash", k);
        CHECK_MSG(key_of(p.host()) == key && p.host().game.run->info.stage.stage == (where == AtItsResults ? 2 : 1) && p.host().game.made_for == 3, "%d: level %d for %d", k,
                  p.host().game.run->info.stage.stage, p.host().game.made_for);
        for (int i = 1; i < 3; i++) CHECK_MSG(p[i].game.carried == had[i] && p[i].game.hub_things.empty(), "%d: machine %d had %d things and has %d", k, i, int(had[i].size()), int(p[i].game.carried.size()));
        p.check_no_mistakes();
    }
    CHECK_MSG(testing::failures() || (from_home > 0 && by_themselves > 0), "%d from home, %d by themselves", from_home, by_themselves);
}
