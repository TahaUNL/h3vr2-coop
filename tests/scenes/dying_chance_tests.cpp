// By chance: two to four players die, leave, are lost, sleep, come back and go on through some levels, and the host changes his mind about the respawns. In every
// frame: nobody loses the run and nobody is woken while somebody is up; who is out is so for himself and for the host; nobody lies there for longer than his death
// takes; and the number of his deaths is right, at the end of a level too, when the score asks for it.
#include <algorithm>
#include <map>
#include <memory>

#include "party.hpp"
#include "real_party.hpp"
#include "game/run/deaths.hpp"

using namespace made_up;
using run::Phase;
using run::Respawns;

namespace {

run::Exit to_level(int stage) { return {.to_hub = false, .stage = {0, stage}}; }

/// With real sessions the numbers are given in the order in which they come.
rep::PeerId peer_of(Party& p, int i) { return i > 0 && p[i].in_session() ? p[i].registry->self() : rep::PeerId(i); }

/// He is in the same level as the host, and each knows of the other.
bool connected(Party& p, int i) {
    if (!p.together(i)) return false;
    return i == 0 || (p.host().registry->phase(peer_of(p, i)) == rep::PeerPhase::InWorld && p[i].registry->world() == p.host().registry->world());
}

int ends_seen = 0;

struct Truth {
    u64 run = 0;
    u32 host_visit = 0;
    std::map<int, int> deaths;
};

void play(Party& p, u64 seed, bool real, int& losts, int& reliefs, int& outs, int& levels) {
    p.host().game.rules.respawns = Respawns(p.random.below(3));
    p.open_with_everybody();
    REQUIRE_MSG(p.until(30, [&] { return p.all_ready(); }), "seed %d in the hub:%s", int(seed), p.describe().c_str());
    p.host().game.start_run(new_run(p.random, true));
    p.run(2);
    REQUIRE_MSG(p.until(90, [&] { return p.host().game.kind() == Kind::Facility && p.all_ready(); }), "seed %d in the level:%s", int(seed), p.describe().c_str());
    Truth truth;
    std::map<int, double> away, asleep, off, stuck, wrong, counts;
    int stage = 0;
    bool host_was_playing = true;
    const auto new_level = [&] {
        const u32 v = p.host().game.visit;
        if (truth.host_visit == v) return;
        truth = {.run = p.host().game.run ? p.host().game.run->info.id : 0, .host_visit = v, .deaths = {}};
    };
    std::vector<bool> up(size_t(p.size()));
    std::string history;
    std::map<int, bool> ended, clean;
    u32 level_of_end = 0;
    for (int step = 0; step < 60; step++) {
        new_level();
        const int who = p.random.below(p.size());
        Machine& m = p[who];
        const int what = p.random.below(16);
        const auto note = [&](const char* w) { history += testing::format(" %.1f:%s%d", p.net.now, w, who); };
        if (what < 6 && m.in_world() && m.game.in_control() && !m.off && !m.asleep && m.game.kind() == Kind::Facility && p.host().game.kind() == Kind::Facility && connected(p, who) && !p.host().off) {
            m.game.die();
            truth.deaths[who]++;
            note("die");
        } else if (what < 8 && who > 0 && m.in_session()) {
            const bool leaves = p.random.chance(0.5);
            leaves ? p.leave(who) : p.lose(who, 3, true);
            away[who] = p.net.now + 2 + p.random.below(20);
            note(leaves ? "leave" : "lose");
        } else if (what == 8 && who > 0 && m.in_session() && !m.asleep) {
            const double nap = 3 + p.random.below(40);
            p.put_to_sleep(who, nap);
            asleep[who] = p.net.now + nap;
            note("nap");
        } else if (what == 9 && !real && m.in_world() && !m.off && !m.asleep && !m.game.dead && !m.game.loading() && m.game.level == LevelState::Playing && !m.game.in_tube() && !m.game.grinding()) {
            p.switch_off(who);
            off[who] = p.net.now + 0.5 + p.random.below(5);
            note("off");
        } else if (what == 10 && who > 0 && !real) {
            p.restart(who);
            m.game.continue_game();
            away[who] = p.net.now + 6;
            note("restart");
        } else if (what == 11) {
            p.host().game.rules.respawns = Respawns(p.random.below(3));
            note("rule");
        } else if (what == 12 && p.host().game.kind() == Kind::Facility && p.host().core.run_view().phase == Phase::Playing && stage < 4) {
            for (int i = 0; i < p.size(); i++)
                if (p[i].in_world() && p[i].game.in_control()) p[i].game.walk_to_exit();
            p.run(0.3);
            for (int i = 0; i < p.size(); i++)
                if (p[i].in_world() && p[i].game.in_control() && !p[i].asleep && !p[i].off) {
                    p[i].game.pull_exit(to_level(stage + 1));
                    break;
                }
            note("exit");
        }
        const double until = p.net.now + 0.2 + p.random.unit() * 14;
        while (p.net.now < until) {
            for (int i = 0; i < p.size(); i++) up[size_t(i)] = connected(p, i) && p[i].game.in_control() && !p[i].asleep && !p[i].off && p[i].game.kind() == Kind::Facility && !(i > 0 && p.host().registry->silent(peer_of(p, i)));
            const int lost_before = p.host().game.lost_runs;
            std::vector<size_t> said;
            for (int i = 0; i < p.size(); i++) said.push_back(p[i].game.said.size());
            p.step(p.frame);
            for (auto& [i, at] : asleep)
                if (p[i].asleep && p.net.now >= at) p[i].asleep = false;
            for (auto& [i, at] : off)
                if (at > 0 && p.net.now >= at) {
                    if (p[i].off) p.switch_on(i);
                    at = 0;
                }
            for (auto& [i, at] : away)
                if (!p[i].in_session() && p.net.now >= at && !p[i].game.loading() && p[i].game.kind() != Kind::Scoreboard && p[i].game.kind() != Kind::Start && (p[i].game.dead || p[i].game.in_control()) && p.host().in_session()) p.join(i);
            // Lost, although somebody was on his feet?
            if (p.host().game.lost_runs > lost_before) {
                losts++;
                for (int i = 0; i < p.size(); i++)
                    if (up[size_t(i)] && p[i].game.in_control()) CHECK_MSG(false, "seed %d at %.1f: lost although %d is on his feet;%s%s", int(seed), p.net.now, i, history.c_str(), p.describe().c_str());
            }
            for (int i = 0; i < p.size(); i++)
                for (size_t k = said[size_t(i)]; k < p[i].game.said.size(); k++)
                    if (p[i].game.said[k] == "The last living player is gone. You are up again.") {
                        reliefs++;
                        if (asleep.count(i) && p.net.now < asleep[i] + 10) continue;  // he has slept, and hears of it later
                        for (int j = 0; j < p.size(); j++)
                            if (j != i && up[size_t(j)] && p[j].game.in_control() && p[j].in_world() && !p[j].core.death().dead) CHECK_MSG(false, "seed %d at %.1f: relief of %d although %d is on his feet;%s", int(seed), p.net.now, i, j, history.c_str());
                    }
            // What the score asks for when the level is over for him.
            for (int i = 0; i < p.size(); i++) {
                Machine& x = p[i];
                const bool ends = x.game.kind() == Kind::Facility && x.game.level == LevelState::Finished && !x.off && !x.asleep;
                if (ends && !ended[i] && truth.host_visit == level_of_end && x.in_session() && clean[i]) {
                    ends_seen++;
                    CHECK_MSG(x.core.deaths() == truth.deaths[i], "seed %d at %.1f: at the end of the level %d has died %d times, and the score hears %d;%s", int(seed), p.net.now, i, truth.deaths[i], x.core.deaths(), history.c_str());
                }
                ended[i] = ends;
                clean[i] = connected(p, i);
            }
            level_of_end = truth.host_visit;
            const bool playing = p.host().in_session() && p.host().game.kind() == Kind::Facility && !p.host().game.loading() && p.host().core.run_view().phase == Phase::Playing && !p.host().off;
            for (int i = 0; i < p.size(); i++) {
                Machine& x = p[i];
                outs += x.core.death().out;
                const bool here = playing && connected(p, i) && !x.asleep && !x.off && x.game.kind() == Kind::Facility && x.game.level == LevelState::Playing && !(i > 0 && p.host().registry->silent(peer_of(p, i))) && !(i > 0 && x.registry->silent(rep::kHost));
                // Nobody lies there or stands in the dark for longer than his death takes.
                const run::Death d = x.core.death();
                const bool waits = here && !d.out && (x.game.dead || x.core.dark());
                stuck[i] = waits ? stuck[i] + p.frame : 0;
                CHECK_MSG(stuck[i] < 45, "seed %d at %.1f: %d neither lives nor is out;%s%s", int(seed), p.net.now, i, history.c_str(), p.describe().c_str());
                if (stuck[i] >= 45) return;
                // He is out by his own account and by the host's, or by neither.
                const bool other = here && i > 0 && !(away.count(i) && p.net.now < away[i] + 5) && d.out != p.host().core.watching(peer_of(p, i));
                wrong[i] = other ? wrong[i] + p.frame : 0;
                CHECK_MSG(wrong[i] < 2, "seed %d at %.1f: %d says out %d, the host %d; he has %d of rule %d, the host %d of rule %d, spared %d, life there %d;%s%s", int(seed), p.net.now, i, int(d.out), int(!d.out), d.number, int(x.core.rules().respawns_here), p.host().game.deaths_of(peer_of(p, i)), int(p.host().core.rules().respawns_here), -1, int(p.host().game.life_of(peer_of(p, i))), history.c_str(), p.describe().c_str());
                if (wrong[i] >= 2) return;
                // The number is the one of his deaths.
                const bool miscounted = here && truth.host_visit == p.host().game.visit && x.game.in_control() && x.core.deaths() != truth.deaths[i];
                counts[i] = miscounted ? counts[i] + p.frame : 0;
                CHECK_MSG(counts[i] < 2, "seed %d at %.1f: %d has died %d times, and %d are counted;%s", int(seed), p.net.now, i, truth.deaths[i], x.core.deaths(), history.c_str());
                if (counts[i] >= 2) return;
            }
            if (p.host().game.kind() == Kind::Scoreboard && !p.host().game.loading() && host_was_playing) {
                host_was_playing = false;
                const auto result = p.host().game.read_result();
                if (result && result->lost) {
                    return;
                }
                p.run(1);
                levels++;
                stage++;
                p.host().game.press(Game::Button::Continue);
                history += testing::format(" | %.1f:next", p.net.now);
                REQUIRE_MSG(p.until(60, [&] { return p.host().game.kind() == Kind::Facility && p.host().game.level == LevelState::Playing; }), "seed %d: %s%s", int(seed), history.c_str(), p.describe().c_str());
                host_was_playing = true;
                new_level();
            }
        }
    }
    for (auto& m : p.all)
        for (const std::string& w : m->game.mistakes) {
            if (history.find(":off") != std::string::npos && w.find("he sees that he is put on his feet") != std::string::npos) continue;
            CHECK_MSG(false, "seed %d: %s;%s", int(seed), w.c_str(), history.c_str());
            break;
        }
}

}  // namespace

TEST(Count_ByChance) {
    int losts = 0, reliefs = 0, outs = 0, levels = 0;
    for (int seed = 1; seed <= (testing::option("seeds") ? std::atoi(testing::option("seeds")) : 40); seed++) {
        Party p(2 + seed % 3, 7000 + u64(seed));
        if (seed % 4 == 0)
            for (int i = 1; i < p.size(); i++) p.set_line(i, seed % 8 == 0 ? 0.06 : 0.25, 0.03, 0.05);
        play(p, u64(seed), false, losts, reliefs, outs, levels);
    }
    CHECK_MSG(losts > 5 && reliefs > 5 && outs > 1000 && levels > 10 && ends_seen > 5, "%d lost, %d got up, %d frames out, %d levels, %d ends of a level looked at", losts, reliefs, outs, levels, ends_seen);
}

TEST(Count_ByChanceWithSessions) {
    int losts = 0, reliefs = 0, outs = 0, levels = 0;
    for (int seed = 1; seed <= (testing::option("seeds") ? std::atoi(testing::option("seeds")) : 25); seed++) {
        RealParty p(2 + seed % 3, 8000 + u64(seed));
        for (int i = 1; i < p.size(); i++) p.set_line(i, 0.03, 0.03, seed % 3 == 0 ? 0.05 : 0.0);
        play(p, u64(seed), true, losts, reliefs, outs, levels);
    }
    CHECK_MSG(losts > 3 && reliefs > 3 && outs > 1000 && levels > 5, "%d lost, %d got up, %d frames out, %d levels", losts, reliefs, outs, levels);
}
