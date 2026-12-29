// The host goes from level to level and stands at the results for a long while; guests come out of levels of their own, are cut off, come back, leave, and die
// wherever they are. Nobody lies there for ever, and nobody for more than ten seconds where he only waits for the host.
#include <algorithm>
#include <map>
#include <string>

#include "party.hpp"
#include "real_party.hpp"

using namespace made_up;
using run::Phase;
using run::Respawns;
using Step = scene::Journey::Step;

namespace {

struct Seen {
    int waiting = 0, before_a_world = 0;  // deaths
    double longest = 0;                   // while he waits
};

void play(Party& p, int seed, bool real, Seen& seen) {
    net::Random dice(u64(seed) * 9176 + 5);
    p.frame = 1.0 / 60;
    std::string story;
    const auto note = [&](const std::string& w) { story += testing::format(" %.2f:", p.net.now) + w; };
    for (int i = 1; i < p.size(); i++) p.set_line(i, dice.between(0.001, 0.15), dice.between(0, 0.05), dice.chance(0.5) ? 0.05 : 0);
    p.host().game.rules.respawns = Respawns(dice.below(3));
    p.open_session();
    p.run(1);
    std::map<int, double> dead, waits, came;
    std::map<int, u32> visit;
    double next = p.net.now + 1;
    int stage = 0;
    for (const double end = p.net.now + 420; p.net.now < end && !testing::failures();) {
        Machine& h = p.host();
        Game& g = h.game;
        const auto often = [&](double per_second) { return dice.chance(per_second * p.frame); };
        if (!g.loading() && p.net.now >= next) {
            if (!h.in_session() && g.in_control() && g.kind() == Kind::Hub) {
                p.open_session(), next = p.net.now + 2;
            } else if (g.kind() == Kind::Hub && g.in_control()) {
                g.start_run(new_run(p.random, true)), stage = 0, note("start"), next = p.net.now + dice.between(10, 40);
            } else if (g.kind() == Kind::Facility && g.in_control() && h.core.run_view().phase == Phase::Playing) {
                for (int i = 0; i < p.size(); i++)
                    if (p[i].in_world() && p[i].game.in_control() && p[i].game.kind() == Kind::Facility && p.together(i)) p[i].game.walk_to_exit();
                g.pull_exit(stage < 4 ? run::Exit{.to_hub = false, .stage = {0, ++stage}} : run::Exit{.to_hub = true});
                note("exit"), next = p.net.now + 45;
            } else if (g.kind() == Kind::Scoreboard && dice.chance(0.02)) {
                g.press(g.read_result() && g.read_result()->lost ? Game::Button::ExitToHub : Game::Button::Continue), note("next"), next = p.net.now + dice.between(8, 45);
            }
        }
        if (g.kind() == Kind::Scoreboard && next > p.net.now + 60) next = p.net.now + dice.between(1, 60);
        if (g.in_control() && g.kind() == Kind::Facility && often(0.01)) g.die(), note("die0");
        if (often(0.01)) g.rules.respawns = Respawns(dice.below(3));
        for (int i = 1; i < p.size(); i++) {
            Machine& m = p[i];
            Game& his = m.game;
            const std::string who = std::to_string(i);
            const bool before = m.in_session() && m.registry->world() == 0, wait = m.in_session() && m.core.step() == Step::Wait;
            if (his.kind() == Kind::Facility && his.in_control() && often(wait ? 0.25 : before ? 1.5 : came.count(i) && p.net.now - came[i] < 2 ? 0.8 : 0.03)) {
                his.die(), note("die" + who);
                seen.waiting += wait, seen.before_a_world += before;
            }
            if (m.in_session()) {
                if (often(0.01)) p.leave(i), note("leave" + who);
                else if (often(real ? 0.004 : 0.012)) p.lose(i, dice.between(0, 2), true), note("lose" + who);
            } else if (his.kind() == Kind::Hub && his.in_control() && often(0.3)) {
                his.start_run(new_run(p.random, true)), note("own" + who);
            } else if (his.kind() == Kind::Scoreboard && !his.loading() && often(0.5)) {
                his.press(Game::Button::ExitToHub);
            } else if (his.kind() == Kind::Start && his.in_control() && often(0.5)) {
                his.continue_game();
            } else if (h.in_session() && !his.loading() && (his.in_control() || his.dead || his.coming_back) && his.kind() != Kind::Scoreboard && his.kind() != Kind::Start &&
                       often(his.kind() == Kind::Facility ? 0.12 : 0.05) && (his.coming_back || !scene::why_no_session(his.kind(), his.loading(), true))) {
                his.coming_back = false;
                p.join(i), came[i] = p.net.now, note("join" + who);
            }
        }
        p.step(p.frame);
        for (int i = 0; i < p.size(); i++) {
            Machine& m = p[i];
            if (!m.game.dead || visit[i] != m.game.visit) dead[i] = waits[i] = 0;
            visit[i] = m.game.visit;
            if (!m.game.dead) continue;
            const run::Death d = m.core.death();
            // Whoever is out watches the others, or waits until his machine has the host again.
            const bool watches = d.out && (m.game.coming_back || (m.in_session() && (m.registry->silent(rep::kHost) || ((i == 0 || p.together(i)) && p.host().game.kind() == Kind::Facility))));
            const bool wait = i && m.in_session() && m.core.step() == Step::Wait && m.game.kind() == Kind::Facility;
            dead[i] = watches ? 0 : dead[i] + p.frame;
            waits[i] = wait ? waits[i] + p.frame : 0;
            seen.longest = std::max(seen.longest, waits[i]);
            CHECK_MSG(dead[i] < 48 && waits[i] < 10.2, "seed %d at %.1f: %d lies there for %.1f s, %.1f of them while he waits, death %d, step %s, back in %.1f%s\n%s", seed, p.net.now, i, dead[i], waits[i], d.number, scene::name(m.core.step()),
                      d.back_in, p.describe().c_str(), story.c_str());
        }
    }
    for (auto& m : p.all) CHECK_MSG(m->game.mistakes.empty(), "seed %d: %s;%s", seed, m->game.mistakes.front().c_str(), story.c_str());
}

template <class P>
void many(int count, u64 seed_of_all, bool real) {
    Seen seen;
    for (int seed = 1; seed <= count && !testing::failures(); seed++) {
        P p(2 + seed % 3, seed_of_all + u64(seed));
        play(p, seed, real, seen);
    }
    std::printf("    %d deaths while somebody waited, %d before he had heard of a world; the longest wait %.1f s\n", seen.waiting, seen.before_a_world, seen.longest);
    CHECK(seen.waiting > count && seen.before_a_world > count / 4);
}

}  // namespace

TEST(Waits_NobodyLiesThereForLong) { many<Party>(60, 91000, false); }
TEST(Waits_NobodyLiesThereForLongWithSessions) { many<RealParty>(60, 95000, true); }
