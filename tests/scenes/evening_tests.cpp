// Whole evenings by chance: the host goes from scene to scene, plays runs, dies and leaves levels, the others die,
// leave, come back, lose their network, take their headsets off and press everything they must not. After every wild
// time comes a quiet one, and then everybody has to be where the host is, or to know why not.
#include <numeric>

#include "real_party.hpp"

using namespace made_up;
using Step = scene::Journey::Step;

namespace {

struct Wild {
    bool bad_network = true;
    bool sleeping = true;
    bool stuck_generators = true;
    bool own_reloads = true;
    bool quitters = true;       // to the main menu, and hosts who close and open again
    bool other_versions = true;  // a client whose game lacks something
    bool other_days = true;      // the game of somebody is closed or crashes, and is started again
    bool real_sessions = false;
    bool roles = false;          // after each round somebody else hosts, and who has hosted joins him
};

class Evening {
public:
    Evening(u64 seed, Wild wild) : seed(seed), wild(wild), dice(seed * 77 + 1), party(make_party(seed, wild)), p(*party) {
        p.frame = 1.0 / 30;
        for (int i = 0; i < p.size(); i++) {
            Game& g = p[i].game;
            g.pace.load = dice.between(0.3, 3);
            g.pace.load_spread = dice.chance(0.2) ? 30 : dice.between(0, 4);
            g.pace.build = dice.between(1, 6);
            g.pace.build_spread = dice.between(0, 8);
            g.pace.take_in = dice.between(0, 2);
            g.cash = dice.below(4) * 100;
            p[i].leaves_in = dice.chance(0.5) ? dice.between(0, 2) : 0;
            if (i == 0) continue;
            const double latency = dice.between(0.001, 0.12), jitter = dice.between(0, 0.05);
            p.set_line(i, latency, jitter, wild.bad_network ? dice.between(0, 0.1) : 0);
        }
        const float free_sides = 1.7f * float(dice.below(4)) + 0.1f;
        p.host().game.room = [free_sides](const Pose& exit) { return std::fabs(exit.p.x) < free_sides; };
        if (wild.other_versions && dice.chance(0.2)) p[1].game.lacks = dice.chance(0.5) ? kDuney : "extref://footlong.base/FLevel_2";
        p.each_frame = [this] { watch(); };
        p.lookout = wild.other_days;
        for (int i = 0; i < p.size(); i++) p[i].game.gives_sets = wild.other_days, p[i].game.takes_sets = false;
        net::Random doors(seed * 131 + 7);
        deeds = net::Random(seed * 151 + 3);
        for (int i = 0; i < p.size(); i++) {
            p[i].game.shares_doors = doors.chance(0.6);
            saves[size_t(i)] = p[i].game.flags;
        }
    }

    void play() {
        p.open_session();
        for (int round = 0; round < 3 && !testing::failures(); round++) {
            for (const double end = p.net.now + dice.between(20, 150); p.net.now < end;) {
                act(p.frame);
                p.step(p.frame);
            }
            calm();
            if (wild.roles && round < 2 && !testing::failures()) change_roles();
        }
        if (testing::failures()) {
            Story::tell();
            CHECK_MSG(false, "seed %llu, %d machines", static_cast<unsigned long long>(seed), p.size());
        }
    }

    const u64 seed;
    const Wild wild;
    net::Random dice, deeds{0};
    const std::unique_ptr<Party> party;
    Party& p;
    int next_thing = 1;
    int tube_uses = 0, tube_clashes = 0;
    int together = 0;  // frames in which somebody was in a level with the host
    int restarts = 0, closed_at_the_results = 0, went_on = 0, goes_on = 0;
    int found = 0, cells = 0;  // times that somebody was found for a player whose own door had not opened; levels in which one was wanted by a guest only
    int over = 0;              // runs that are over, and host and guest both know whom they have freed
    int changed = 0, not_changed = 0;  // roles
    int homes = 0;             // things that somebody has sent off and that are in his stash

private:
    void change_roles() {
        const int next = 1 + dice.below(p.size() - 1);
        if (p.host().in_session()) p.leave(0);
        const auto alone = [&] {
            for (int i = 0; i < p.size(); i++)
                if (p[i].in_session() || p[i].game.coming_back || p[i].asleep || p[i].game.loading() || !p[i].game.in_control() || p[i].core.going_home()) return false;
            return true;
        };
        // Whoever has hosted plays on alone for a while; the others are at home.
        for (const double end = p.net.now + 60; p.net.now < end && !alone(); p.step(p.frame)) {
            for (int i = 0; i < p.size(); i++) p.give_up(i);
            Game& g = p.host().game;
            if (g.kind() == Kind::Scoreboard && !g.loading() && dice.chance(0.02)) g.press(Game::Button::Continue);
            if (g.dead && g.kind() == Kind::Facility) continue;
        }
        if (!alone()) return void(not_changed++);
        p.change_roles(next);
        changed++;
        for (auto& m : p.all) m->stopped = dice.chance(0.5) && m->stopped;
        const size_t a = 0, b = size_t(next);
        std::swap(awake_at[a], awake_at[b]);
        std::swap(tubes_seen[a], tubes_seen[b]);
        std::swap(saves[a], saves[b]);
        std::swap(seen_visit[a], seen_visit[b]);
        std::swap(frames_here[a], frames_here[b]);
        std::swap(saved_run[a], saved_run[b]);
        std::swap(played_with_him[a], played_with_him[b]);
        std::swap(session_of[a], session_of[b]);
        Machine& h = p.host();
        ended_levels = h.game.ended_levels;
        lost_runs = h.game.lost_runs;
        counting_since = -1;
        down_for = 0;
        up_last.clear();
        visit = h.game.visit;
        told_in = 0;
        made_for.clear(), made_with.clear();
        if (h.game.kind() == Kind::Facility) {
            const auto at = std::pair(h.game.run->info.id, h.game.run->info.stage.stage);
            made_for[at] = h.game.made_for, made_with[at] = h.game.told;
        }
        noted_for = h.game.note_ ? h.game.note_->players : 0;
        // His own common run he has given up ("Forget it"): else his game opens a session for it when he goes on, and two of them host.
        if (auto& note = p[next].game.note_; note && note->hosted) note.reset();
        for (auto& m : p.all) {
            // What was asked of him in his old role is over.
            m->left_because.clear();
            m->was_there_at.clear();
            m->game.entries.clear(), m->game.losses.clear();
            m->game.other_level = m->game.never_builds = m->game.never_ready = false;
            m->game.lacks.clear();
        }
        p.run(dice.between(0, 3));
    }
    static std::unique_ptr<Party> make_party(u64 seed, const Wild& wild) {
        const int machines = 2 + int(seed % 3);
        if (wild.real_sessions) return std::make_unique<RealParty>(machines, seed);
        return std::make_unique<Party>(machines, seed);
    }
    bool sometimes(double per_second, double dt) { return dice.chance(per_second * dt); }

    /// In free play it is often that of a day: which one goes by the makers' server, and each asks it for himself.
    scene::RunInfo some_run(bool campaign, bool paid = true) {
        const scene::RunInfo run = new_run(dice, campaign, paid);
        return !campaign && run.seed % 2 ? new_daily(dice, 4740 + run.seed % 5) : run;
    }
    run::Exit some_exit(const scene::RunInfo& info) {
        const int next = info.stage.stage + 1 + dice.below(2);
        if (!info.campaign_run || next > 5 || dice.chance(0.2)) return {.to_hub = true};
        return {.to_hub = false, .stage = {0, next}};
    }
    const std::string& some_place() {
        static const std::string places[] = {kHub, kHangar, kDuney, kRange};
        return places[dice.below(4)];
    }

    void act(double dt) {
        for (int i = 0; i < p.size(); i++) {
            Machine& m = p[i];
            Story::machine = i;
            if (!m.asleep) {
                live(m, dt);
                if (i == 0)
                    lead(m, dt);
                else if (m.in_session())
                    misbehave(m, dt);
                else
                    play_alone(m, dt);
            }
            trouble(m, dt);
        }
    }

    /// What every player does.
    void live(Machine& m, double dt) {
        Game& g = m.game;
        if (!g.in_control() || g.kind() == Kind::Scoreboard || g.kind() == Kind::Start) return;
        if (sometimes(0.1, dt)) g.pick_up(next_thing++);
        if (sometimes(0.5, dt)) g.something_new();
        if (sometimes(0.02, dt)) g.crush_capsule(float(dice.between(0.2, 0.6)), float(dice.between(2, 15)));
        const bool with_others = m.number != 0 || p.size() > 1;
        if (sometimes(g.kind() == Kind::Facility ? 0.05 : 0.01, dt) && with_others) g.die();
        if (g.kind() != Kind::Facility || !g.run) return;
        if (deeds.chance(0.1 * dt)) g.scores(1 + deeds.below(50));
        if (sometimes(0.02, dt)) g.free_the_merchants();
        if (sometimes(0.1, dt)) g.take_the_set();
        if (sometimes(0.1, dt)) g.at_the_exit ? void(g.at_the_exit = false) : g.walk_to_exit();
        if (sometimes(0.1, dt) && !g.carried.empty()) g.put_into_tube(*g.carried.begin());
        if (sometimes(0.05, dt)) g.pull_tube_lever();
        if (g.at_the_exit && m.in_session() && sometimes(0.2, dt)) g.pull_exit(some_exit(g.run->info));
    }

    void lead(Machine& m, double dt) {
        Game& g = m.game;
        if (sometimes(0.02, dt)) g.settings = {dice.below(3), dice.below(3), dice.below(3)};
        if (sometimes(0.02, dt)) g.rules.friendly_fire = !g.rules.friendly_fire;
        if (sometimes(0.02, dt)) g.rules.respawns = run::Respawns(dice.below(3));
        if (!m.in_session() && sometimes(0.2, dt) && g.in_control() && !scene::why_no_session(g.kind(), g.loading(), true)) return p.open_session();
        if (wild.quitters && m.in_session() && sometimes(0.002, dt)) return p.leave(0);
        if (sometimes(0.01, dt)) g.tube_busy_until = g.real + dice.between(0.5, 4);
        if (g.kind() == Kind::Start) return g.in_control() ? g.continue_game() : void();
        if (g.kind() == Kind::Scoreboard && !g.loading()) {
            if (wild.quitters && sometimes(0.01, dt)) return g.quit_from_scoreboard();
            if (sometimes(0.4, dt)) g.press(g.run->results.begin()->second.lost && dice.chance(0.5) ? Game::Button::Restart : Game::Button::Continue);
            return;
        }
        if (!g.in_control()) return;
        if (g.kind() == Kind::Facility) {
            if (sometimes(0.01, dt)) g.press_menu(kHub);
            return;
        }
        if (g.note_ && g.note_->hosted && sometimes(g.kind() == Kind::Hub ? 0.2 : 0.1, dt)) return go_on(m);
        if (g.kind() == Kind::Hub && sometimes(0.2, dt)) return g.start_run(some_run(dice.chance(0.7), dice.chance(0.7)));
        if (wild.quitters && g.kind() == Kind::Hub && sometimes(0.002, dt)) return g.press_menu(kStart);
        if (sometimes(0.06, dt)) return g.pull_lever(some_place(), dice.chance(0.5) ? Keep::Player : Keep::Nothing);
        if (sometimes(0.03, dt)) return g.press_menu(some_place());
        if (wild.own_reloads && sometimes(0.01, dt)) g.raw_reload();
    }

    /// The others press what only the host may.
    void misbehave(Machine& m, double dt) {
        Game& g = m.game;
        if (sometimes(0.01, dt)) g.tube_busy_until = g.real + dice.between(0.5, 4);
        if (g.kind() == Kind::Scoreboard && !g.loading() && sometimes(0.2, dt)) return g.press(Game::Button::Continue);
        if (wild.quitters && g.kind() == Kind::Scoreboard && !g.loading() && sometimes(0.02, dt)) return g.quit_from_scoreboard();
        if (wild.quitters && g.kind() == Kind::Hub && g.in_control() && sometimes(0.005, dt)) return g.press_menu(kStart);
        if (!g.in_control() || !sometimes(0.05, dt)) return;
        switch (dice.below(3)) {
            case 0: return g.pull_lever(some_place(), Keep::Player);
            case 1: return g.press_menu(some_place());
            default: return g.start_run(some_run(dice.chance(0.5)));
        }
    }

    /// Somebody who is not with the host has a run of his own, and joins out of the middle of it.
    void play_alone(Machine& m, double dt) {
        Game& g = m.game;
        if (g.loading() || !g.in_control()) return;
        g.drops_next = g.never_builds = false;  // what fails for somebody alone is not our business
        if (g.kind() == Kind::Scoreboard) {
            if (wild.quitters && sometimes(0.05, dt)) return g.quit_from_scoreboard();
            if (sometimes(0.2, dt)) g.press(dice.chance(0.3) ? Game::Button::Restart : Game::Button::Continue);
            return;
        }
        if (g.kind() == Kind::Hub && g.note_ && !g.note_->hosted && sometimes(0.02, dt)) return go_on(m);  // (nobody opens a second game)
        if (g.kind() == Kind::Hub && sometimes(0.1, dt)) return g.start_run(some_run(dice.chance(0.7)));
        if (g.kind() != Kind::Facility) return;
        if (g.at_the_exit && sometimes(0.2, dt)) return g.pull_exit(some_exit(g.run->info));
        if (sometimes(0.01, dt)) g.press_menu(kHub);
    }

    /// From the panel, with the run that he has a note about.
    void go_on(Machine& m) {
        const std::vector<u8> noted = m.game.note_->world;
        if (!m.core.set_out(noted).empty()) return;
        m.stopped = true;
        went_on++;
    }

    /// Whatever has happened: at the results a guest has everything that he carries in his own save, and in no level is anything of that left there.
    void close_the_app(Machine& m) {
        Game& g = m.game;
        const bool at_the_results = m.number != 0 && g.kind() == Kind::Scoreboard && !g.loading() && g.between && !m.core.saves_run() && frames_here[size_t(m.number)] > 0;
        if (at_the_results && g.things_are_his()) {
            CHECK_MSG(g.hub_things == *g.between, "machine %d is closed at the results, and %d of its %d things wait for it", m.number, int(g.hub_things.size()), int(g.between->size()));
            closed_at_the_results++;
        }
        const std::set<int> safe = at_the_results && g.things_are_his() ? *g.between : std::set<int>{};
        p.restart(m.number);
        CHECK(std::includes(g.hub_things.begin(), g.hub_things.end(), safe.begin(), safe.end()));
        m.was_there_at.clear();  // nobody knows any more that he was there when a run began: he comes later, and pays nothing
        restarts++;
    }

    void trouble(Machine& m, double dt) {
        if (m.asleep) return;
        if (wild.other_days && sometimes(m.game.kind() == Kind::Scoreboard ? 0.02 : 0.002, dt)) return close_the_app(m);
        // With real sessions also for longer than the others wait.
        if (wild.sleeping && sometimes(0.006, dt)) return sleep(m, dice.between(1, wild.real_sessions ? 80 : 50));
        if (m.number == 0) return;
        if (!m.in_session()) {
            if (m.game.kind() == Kind::Start) return m.game.in_control() && sometimes(0.5, dt) ? m.game.continue_game() : void();
            // Who comes back by himself does it wherever he is; everybody else from a panel.
            const bool may = m.game.coming_back || (m.game.in_control() && !scene::why_no_session(m.game.kind(), m.game.loading(), true));
            if (m.game.coming_back && sometimes(0.03, dt)) p.give_up(m.number);
            if (p.host().in_session() && may && sometimes(0.2, dt)) {
                m.game.never_builds = wild.stuck_generators && dice.chance(0.1);
                m.game.never_ready = wild.stuck_generators && dice.chance(0.05);
                m.game.other_level = wild.other_versions && dice.chance(0.1);
                m.game.coming_back = false;
                m.game.joined_run = 0;  // by hand
                p.join(m.number);
            }
            return;
        }
        if (sometimes(0.006, dt)) return p.leave(m.number);
        if (sometimes(wild.real_sessions ? 0.003 : 0.006, dt)) return p.lose(m.number, dice.between(0, 2), dice.chance(0.5));
        if (wild.bad_network && sometimes(0.02, dt)) p.outage(m.number, dice.between(0.5, 8));
        if (sometimes(0.01, dt)) m.game.drops_next = true;
    }

    void sleep(Machine& m, double seconds) {
        p.put_to_sleep(m.number, seconds);
        awake_at[size_t(m.number)] = p.net.now + seconds;
    }

    void watch() {
        for (int i = 0; i < p.size(); i++)
            if (p[i].asleep && p.net.now >= awake_at[size_t(i)]) p[i].asleep = false;
        for (int i = 0; i < p.size(); i++) {
            Machine& m = p[i];
            frames_here[size_t(i)] = std::exchange(seen_visit[size_t(i)], m.game.visit) == m.game.visit ? frames_here[size_t(i)] + 1 : 0;  // the first is the game's alone
            if (m.core.in_own_run()) m.game.own_runs.insert(m.game.run->info.id);
            // The run that he has played in this session: when it is over he knows it.
            if (!m.in_session() || m.sessions != session_of[size_t(i)]) played_with_him[size_t(i)] = 0;
            session_of[size_t(i)] = m.sessions;
            if (m.in_world() && m.game.kind() == Kind::Facility && m.game.run && m.game.run->info.campaign_run && !m.core.saves_run()) played_with_him[size_t(i)] = scene::run_key(m.game.run->info);
            if (m.number != 0 && m.in_session()) CHECK_MSG(m.game.saved_run == saved_run[size_t(i)] || m.game.own_runs.count(m.game.saved_run), "machine %d has saved a run while it was a guest", i);
            saved_run[size_t(i)] = m.game.saved_run;
        }
        judge();
        watch_tubes();
        watch_exits();
        watch_sizes();
        watch_people();
    }

    /// Nobody comes out of a tube while somebody else is in it. What one does within the time that the news need to
    /// travel cannot be helped; that must stay rare.
    void watch_tubes() {
        for (int i = 0; i < p.size(); i++) {
            Machine& m = p[i];
            const auto& tubes = m.game.tubes;
            if (tubes.size() == tubes_seen[size_t(i)] || !m.in_world()) {
                tubes_seen[size_t(i)] = tubes.size();
                continue;
            }
            tubes_seen[size_t(i)] = tubes.size();
            tube_uses++;
            for (int k = 0; k < p.size(); k++) {
                Machine& other = p[k];
                if (k == i || !other.in_world() || other.registry->world() != m.registry->world() || !other.game.in_tube()) continue;
                if (distance(other.game.tubes.back().exit.p, tubes.back().exit.p) >= 1) continue;
                tube_clashes++;
                if (testing::option("clashes"))
                    std::printf("seed %llu at %.2f: %d (first %d, own %d) meets %d (first %d, own %d) who began %.2f s ago in %s, dark %.2f\n",
                                static_cast<unsigned long long>(seed), p.net.now, i, tubes.back().first, tubes.back().own, k, other.game.tubes.back().first,
                                other.game.tubes.back().own, m.game.real - other.game.tubes.back().at, m.game.scene.c_str(), m.longest_dark);
            }
        }
    }

    /// A level ends when everybody who plays it is at the exit, or half a minute after the first of those who were
    /// there without a break has pulled a lever; and everybody gets the same exit.
    void watch_exits() {
        Machine& h = p.host();
        if (!h.in_session()) ended_levels = h.game.ended_levels;
        if (h.asleep || !h.in_session() || testing::failures()) return;
        const run::Countdown& c = h.core.run_view().countdown;
        if (c.running) {
            if (counting_since < 0) counting_since = p.net.now;
            CHECK_MSG(c.left <= 30.1, "%.1f seconds are left", c.left);
            exit = c.exit;
            CHECK(c.who < rep::kMaxPeers && h.registry->phase(c.who) != rep::PeerPhase::Absent);
        }
        if (h.game.ended_levels != ended_levels) {
            ended_levels = h.game.ended_levels;
            const run::Exit used = h.game.run->results.at({h.game.run->info.stage.biome, h.game.run->info.stage.stage}).exit;
            // (Who is alone by then can pull another lever while the grinder of this one comes: the game's own end.)
            if (counting_since >= 0 && !h.core.stops_time()) CHECK(used == exit);
        }
        if (!c.running && h.core.run_view().phase != run::Phase::Over) counting_since = -1;
    }

    /// All that decides who is locked up in a level: what the host's save says, and what his guests have said.
    struct Knows {
        std::map<std::string, int> own;
        std::vector<run::About> others;
    };
    Knows knows(Machine& h, bool with_the_note) {
        Knows k{h.game.flags, {}};
        std::set<std::string> here;
        for (rep::PeerId id = 1; id < rep::kMaxPeers; id++)
            if (h.registry->phase(id) != rep::PeerPhase::Absent) k.others.push_back(run::decode_about(h.game.hears_about(id))), here.insert("Player " + std::to_string(Game::people[id]));
        // Of those who are still to come as many as were in the last level.
        if (const auto& n = h.game.note_; n && with_the_note)
            for (size_t i = 0; i < n->names.size() && i + 1 < n->players; i++)
                if (!here.count(n->names[i])) k.others.push_back(run::decode_about({reinterpret_cast<const u8*>(n->about[i].data()), n->about[i].size()}));
        return k;
    }
    /// The rule: he is there as long as one of them lacks him, and one of them knows of him.
    static int answer(const Knows& k, const std::string& who) {
        const int hosts = k.own.at(who), number = run::person_of(who);
        bool wanted = hosts < 2, known = hosts > 0;
        for (const run::About& a : k.others) {
            if (!a.said) continue;
            wanted |= a.values[size_t(number)] < 2;
            known |= a.values[size_t(number)] > 0;
        }
        return wanted && known ? 1 : hosts;
    }

    /// This machine has been in that run, or in one that somebody has gone on with from there by himself.
    bool was_in(const Machine& m, u32 run) const {
        for (u32 number : m.heard_of)
            for (int steps = 0; number != 0 && steps < 20; steps++) {
                if (number == run) return true;
                const auto before = came_from.find(number);
                number = before == came_from.end() ? 0 : before->second;
            }
        return false;
    }

    /// A save changes only because somebody is freed in a run in which its player has been, and never back.
    void watch_people() {
        if (testing::failures()) return;
        for (auto& m : p.all)
            if (const run::Been::Run* now = m->core.been().last(); now && !came_from.count(now->number)) {
                u32& from = came_from[now->number];
                for (const run::Been::Run& run : m->core.been().runs())
                    if (from == 0 && run.key == now->key && run.number != now->number) from = run.number;
            }
        for (int i = 0; i < p.size(); i++) {
            Machine& m = p[i];
            for (const auto& [who, value] : m.game.flags) {
                int& before = saves[size_t(i)][who];
                if (value == before) continue;
                const int number = run::person_of(who);
                bool freed = false;
                for (auto& other : p.all)
                    for (const Game::Freeing& f : other->game.freeings) freed |= f.who == number && (other->number == i || was_in(m, f.run));
                CHECK_MSG(value == 2 && before < 2 && freed, "machine %d: %s is %d in his save now, and was %d%s", i, who.c_str(), value, before, freed ? "" : ", and nobody has freed him");
                CHECK_MSG(m.game.counted[who] == 1, "machine %d: it has counted %d times", i, m.game.counted[who]);
                found += !m.game.freed.count(who);
                before = value;
            }
        }
    }

    /// A level is for as many as were there when the host set out for it, and stays that however it is loaded again; and whoever is in it with him has
    /// the very same one.
    void watch_sizes() {
        Machine& h = p.host();
        if (testing::failures()) return;
        const auto place = [](const scene::RunInfo& run) { return std::pair(run.id, run.stage.stage); };
        if (std::exchange(visit, h.game.visit) != h.game.visit && h.game.kind() == Kind::Facility) {
            made_for[place(h.game.run->info)] = h.game.made_for;
            made_with[place(h.game.run->info)] = h.game.told;
        }
        if (!h.in_session()) {
            noted_for = h.game.note_ ? h.game.note_->players : 0;
            return void(told_in = 0);
        }
        int there = 1;
        for (rep::PeerId id = 1; id < rep::kMaxPeers; id++) there += h.registry->phase(id) != rep::PeerPhase::Absent;
        if (std::exchange(told_in, h.registry->world()) != h.registry->world())
            if (const auto info = scene::decode_world(h.registry->world_description()); info && info->kind() == Kind::Facility) {
                const auto known = made_for.find(place(*info->run));
                const int told = info->run->players;
                // Somebody can have come or gone in the very frame in which he counted.
                const bool as_noted = h.core.goes_on() && told == std::max(noted_for, there);
                goes_on += h.core.goes_on();
                CHECK_MSG(known != made_for.end() ? told == known->second : told == there || told == there_before || as_noted, "a level is said to be for %d: %d are there, there were %d, and it was made for %d", told, there, there_before,
                          known != made_for.end() ? known->second : 0);
                for (const scene::FlagInfo& f : info->run->campaign_run ? info->run->flags : std::vector<scene::FlagInfo>{}) {
                    // (In the frame in which he sets out his note changes too.)
                    const Knows now = knows(h, h.core.goes_on()), &before = h.core.goes_on() ? known_with_the_note : known_before;
                    const bool right = known != made_for.end() ? f.value == made_with[place(*info->run)][f.flag] : f.value == answer(now, f.flag) || f.value == answer(before, f.flag);
                    CHECK_MSG(right, "%s: everybody is told %d; the host has %d, and it would have to be %d", f.flag.c_str(), f.value, now.own.at(f.flag), known != made_for.end() ? made_with[place(*info->run)][f.flag] : answer(now, f.flag));
                    cells += f.value == 1 && now.own.at(f.flag) == 2;
                }
            }
        there_before = there;
        known_before = knows(h, false);
        known_with_the_note = knows(h, true);
        if (h.game.note_) noted_for = h.game.note_->players;
        const auto stands_in_it = [&](Machine& m) { return !m.asleep && m.in_world() && m.core.step() == Step::There && m.game.kind() == Kind::Facility && !m.game.loading() && m.registry->world() == h.registry->world(); };
        for (int i = 1; i < p.size() && stands_in_it(h); i++) {
            Machine& m = p[i];
            // Whoever has slept can still be in a world of the last session, which had the same number.
            if (!stands_in_it(m) || m.session != h.session || m.game.other_level || h.registry->phase(m.registry->self()) != rep::PeerPhase::InWorld || h.registry->silent(m.registry->self()) || m.registry->silent(rep::kHost)) continue;
            together++;
            CHECK_MSG(m.game.layout == h.game.layout && m.game.made_for == h.game.made_for, "machine %d stands in a level for %d, and the host in one for %d", i, m.game.made_for, h.game.made_for);
            CHECK_MSG(m.core.level_is_for() == h.game.made_for && h.core.level_is_for() == h.game.made_for, "it is for %d; machine %d says for %d, the host for %d", h.game.made_for, i, m.core.level_is_for(), h.core.level_is_for());
        }
    }

    /// The rule about lost runs once more, from what the host's registry says, with a second to spare.
    void judge() {
        Machine& h = p.host();
        if (!h.in_session()) lost_runs = h.game.lost_runs;
        if (h.asleep || !h.in_session() || testing::failures()) return;
        if (h.registry->world() != world) {
            world = h.registry->world();
            for (double& seconds : loading_for) seconds = 0;  // everybody is on his way again
        }
        run::Fates fates;
        h.registry->each(coop::game::kRun, [&](rep::Entity& e) { fates = run::decode_fates(e.state(coop::game::run_state::kDeaths)).value_or(run::Fates{}); });
        // Around the limits either answer is right.
        bool surely_up = false, perhaps_up = false, down = false, others = false;
        std::set<rep::PeerId> up_now, dead_now;
        for (rep::PeerId id = 0; id < rep::kMaxPeers; id++) {
            const rep::PeerPhase phase = h.registry->phase(id);
            double& loading = loading_for[id];
            loading = phase == rep::PeerPhase::Absent || phase == rep::PeerPhase::InWorld ? 0 : loading + p.frame;
            if (phase == rep::PeerPhase::Absent) continue;
            others |= id != 0;
            const run::Fate fate = fates.of(id);
            const Life life = id != 0 ? h.game.life_of(id) : h.game.dead && h.core.life() == Life::Dead ? Life::Dead : Life::Alive;  // not: about to stand up
            const bool out = fate.out(h.core.rules().respawns_here) && life != Life::Alive && life != Life::Leaving;
            // (The host dies in his level also when it is only just being opened for the others.)
            if ((phase == rep::PeerPhase::InWorld || id == rep::kHost) && life == Life::Dead) {
                perhaps_up |= fate.is_spared() || (id != 0 && h.game.deaths_of(id) == 0);
                down = true;
                dead_now.insert(id);
            } else if (out) {
                // He is on his way back into it. If he was up before he has died in the gap, and that counts like any death.
                down = true;
                dead_now.insert(id);  // he has died in a gap of the network, and says it now
            } else {
                const bool sure = phase == rep::PeerPhase::InWorld || loading < 59;
                surely_up |= sure;
                perhaps_up |= sure || loading < 61;
                if (sure) up_now.insert(id);
            }
        }
        const bool playing = h.game.level == LevelState::Playing;
        // Alone the game does it, in its own time. (Seconds in which the host is awake.)
        down_for = perhaps_up || !down || !others || !playing ? 0 : down_for + p.frame;
        CHECK_MSG(down_for < 1, "everybody is dead, and the run goes on:%s", p.describe().c_str());
        if (surely_up) up_last = up_now;
        if (down && !surely_up) was_down_at = p.net.now, died_last = std::any_of(up_last.begin(), up_last.end(), [&](rep::PeerId id) { return dead_now.count(id) > 0; });
        if (!others && h.game.dead) was_down_at = p.net.now, died_last = true;  // his game is open, and nobody is there: it ends as alone
        if (h.game.lost_runs != lost_runs) {
            lost_runs = h.game.lost_runs;
            CHECK_MSG(p.net.now - was_down_at < 0.5, "the run was lost with somebody alive:%s", p.describe().c_str());
            CHECK_MSG(died_last, "the last one who was up has only gone, and the run was lost:%s", p.describe().c_str());
        }
    }

    bool settled(Machine& m) {
        if (m.asleep || m.core.dark() || m.game.sunk() || m.game.loading() || m.game.grinding()) return false;
        // What has happened during a silence has not arrived yet. (A client knows about the others only in the world.)
        for (rep::PeerId id = 0; id < (m.number == 0 ? rep::kMaxPeers : 1) && m.in_session(); id++)
            if (m.registry->silent(id)) return false;
        if (m.number == 0 && !m.in_session()) return m.core.step() == Step::Rest && m.game.in_control();
        // Who is out until the next level has come to rest as well.
        const bool rests = m.game.kind() == Kind::Scoreboard || m.game.in_control() || (m.core.death().out && m.core.life() == Life::Dead);
        if (m.number == 0) return m.core.step() == Step::There && rests;
        if (!m.in_session()) {
            // Alone again: not in a scene of the host's run, and that run is forgotten.
            return !m.game.coming_back && m.core.step() == Step::Rest && (!m.game.run || m.core.saves_run()) && m.game.in_control();
        }
        if (m.core.step() == Step::Wait) return p.host().game.kind() == Kind::Scoreboard && !m.core.status().empty() && rests;
        return p.together(m.number) && rests;
    }

    void calm() {
        for (int i = 0; i < p.size(); i++) {
            Game& g = p[i].game;
            g.drops_next = false;
            if (g.run && g.own_runs.count(g.run->info.id)) g.never_builds = false;
            p.give_up(i);
        }
        const auto quiet = [&] {
            for (int i = 0; i < p.size(); i++)
                if (!settled(p[i])) return false;
            return true;
        };
        // It has to stay quiet: a countdown at an exit can still be running.
        double since = p.net.now;
        for (const double end = p.net.now + 400; p.net.now < end && p.net.now - since < 35; p.step(p.frame))
            if (!quiet()) since = p.net.now;
        CHECK_MSG(quiet(), "it does not come to rest:%s", p.describe().c_str());
        check_everything();
    }

    void check_everything() {
        p.check_no_mistakes();
        CHECK_MSG(p.inside_each_other().empty(), "inside each other:%s", p.inside_each_other().c_str());
        const Machine& h = p.host();
        for (int i = 0; i < p.size(); i++) {
            Machine& m = p[i];
            const Game& g = m.game;
            CHECK_MSG(m.longest_dark < 100, "machine %d was in the dark for %.0f s", i, m.longest_dark);
            for (const std::string& why : m.left_because) {
                const auto says = [&](const char* text) { return why.find(text) != std::string::npos; };
                CHECK_MSG(says("begun a run of your own") || (wild.other_days && says("begun something else")) || (wild.stuck_generators && (says("could not be built") || says("made ready"))) || (wild.other_versions && says("differs from the host's")) || (wild.quitters && (says("main menu") || says("You have left the game") || says("Saved."))) || (!g.lacks.empty() && says("lacks something")),
                          "machine %d has left: %s", i, why.c_str());
                const bool his_doing = says("begun a run of your own") || says("main menu") || says("You have left the game") || says("Saved.");
                CHECK_MSG(g.stays_to_be_read.contains(why) != his_doing, "machine %d: \"%s\" stands in the panel afterwards: %d", i, why.c_str(), !his_doing);
            }
            m.left_because.clear();
            // What he has earned is with him or in the level where he stands, once, whatever has taken him out of the one where he was.
            const auto waiting = [&](int Game::Waiting::* what) {
                return std::accumulate(g.waiting.begin(), g.waiting.end(), 0, [&](int sum, const Game::Waiting& one) { return sum + one.*what; });
            };
            const int with_him = g.points + (g.earned && g.kind() == Kind::Facility ? g.earned->points : 0) + g.given_up.points + waiting(&Game::Waiting::points);
            CHECK_MSG(with_him == g.scored, "machine %d has made %d points, and %d are there", i, g.scored, with_him);
            const int paid = g.paid_for + (g.earned && g.kind() == Kind::Facility ? m.core.bill().price() : 0) + g.given_up_for + waiting(&Game::Waiting::price);
            CHECK_MSG(paid == g.died_for, "the deaths of machine %d cost %d, and %d are paid", i, g.died_for, paid);
            for (const int thing : g.sent_off) {
                const int places = int(g.stash.count(thing) + (g.kind() == Kind::Facility && g.earned ? g.earned->loot.count(thing) : 0) + g.given_up.loot.count(thing));
                CHECK_MSG(places == 1, "machine %d has sent off thing %d, and it is in %d places", i, thing, places);
                homes += int(g.stash.count(thing));
            }
            // Whom a run has freed all have who have been in it, whatever they have been doing meanwhile, and also when it is over.
            for (const run::Been::Run& run : h.core.been().runs()) {
                for (const Game::Freeing& f : g.freeings)
                    if (f.run == run.number && (i == 0 || m.in_session())) CHECK_MSG(run.freed & run::bit_of(f.who), "machine %d has freed number %d, and the host does not know it", i, f.who);
                const run::Been::Run* his = m.core.been().of(run.number);
                if (!his || !(i == 0 || m.in_world())) continue;
                CHECK_EQ(int(his->freed), int(run.freed));
                over += i > 0 && run.freed != 0 && run.number != h.core.freed().run;
                for (int who = 0; who < int(run::kPeople.size()); who++)
                    if (run.freed & run::bit_of(who)) CHECK_MSG(g.flags.at(std::string(run::kPeople[size_t(who)].flag)) == 2, "number %d was freed, and machine %d does not have him", who, i);
            }
            if (i == 0) continue;
            // The run of the host is noted as long as it goes on, and nothing else is.
            if (m.in_session() && m.in_world() && h.in_session() && m.registry->world() == h.registry->world()) {
                const auto info = scene::decode_world(h.registry->world_description());
                const bool on = info && info->run && info->run->campaign_run && !scene::ends_run(*info);
                CHECK_MSG(on ? g.note_ && g.note_->run == scene::run_key(*info->run) && !g.note_->hosted : !g.note_ || g.note_->run != played_with_him[size_t(i)], "machine %d has %s", i, g.note_ ? "a note about another run" : "no note");
                if (on) CHECK_MSG(h.game.note_ && h.game.note_->run == g.note_->run && h.game.note_->hosted && h.game.note_->stage == g.note_->stage, "the host's note is another one");
            }
            // Whoever has played a level to its end has seen its results, and they lead where the host's lead.
            if (m.in_session() && h.game.run && g.run && g.run->info.id == h.game.run->info.id)
                for (const auto& [stage, result] : h.game.run->results) {
                    const auto mine = g.run->results.find(stage);
                    if (mine != g.run->results.end() && mine->second.together) {
                        CHECK(mine->second.exit == result.exit && mine->second.lost == result.lost && mine->second.taken);
                        CHECK_MSG(mine->second.time == result.time, "machine %d reads %.2f s, and the host %.2f", i, mine->second.time, result.time);
                    }
                }
            for (const Game::Loss& loss : g.losses)
                CHECK_MSG(loss.allowed, "machine %d has lost %d things on the way to %s", i, int(loss.things.size()), loss.to.c_str());
            CHECK(!g.saved_run || g.own_runs.count(g.saved_run));  // the host's run is nobody else's
            std::set<u64> runs(g.paid.begin(), g.paid.end());
            CHECK_EQ(runs.size(), g.paid.size());  // never twice
            for (const Game::Entry& e : g.entries) {
                const bool should = e.costs && e.stage == 0 && m.was_there_at.count(e.run) && e.cash >= 100;
                CHECK_MSG(!should || runs.count(e.run), "machine %d has not paid although it has %d", i, e.cash);
            }
            if (!m.in_world()) continue;
            CHECK_EQ(m.core.difficulty() ? m.core.difficulty()->player_damage : -1, h.game.settings.player_damage);
            CHECK_EQ(m.core.difficulty() ? m.core.difficulty()->powerup_duration : -1, h.game.settings.powerup_duration);
            CHECK(m.core.rules() == h.core.rules() && m.core.rules().friendly_fire == h.game.rules.friendly_fire && m.core.rules().respawns == h.game.rules.respawns);
            CHECK_EQ(g.speed(), 1.0f);
        }
    }

    double awake_at[4] = {};
    size_t tubes_seen[4] = {};
    int ended_levels = 0;
    double counting_since = -1;
    run::Exit exit;
    double loading_for[4] = {};
    std::set<rep::PeerId> up_last;  // when somebody surely was
    bool died_last = false;         // … and one of them is dead now
    rep::WorldId world = 0;
    double down_for = 0, was_down_at = -1;
    int lost_runs = 0;
    std::map<std::pair<u64, int>, int> made_for;  // the host's levels, by run and stage
    std::map<std::pair<u64, int>, std::map<std::string, int>> made_with;
    Knows known_before, known_with_the_note;
    std::map<std::string, int> saves[4];  // flags, as they were in the last frame
    std::map<u32, u32> came_from;         // runs with which somebody has gone on by himself, and the run that they were until then
    u32 visit = 0;
    rep::WorldId told_in = 0;
    int there_before = 1;
    int noted_for = 0;
    u32 seen_visit[4] = {};
    int frames_here[4] = {};
    u64 saved_run[4] = {}, played_with_him[4] = {};
    int session_of[4] = {};
};

/// `rare`: in these happens what happens in one of a thousand.
void evenings(Wild wild, u64 first, std::initializer_list<u64> rare = {}) {
    const u64 count = u64(std::atoi(testing::option("seeds", "25")));
    const char* only = testing::option("seed");
    int uses = 0, clashes = 0, together = 0, restarts = 0, closed = 0, went_on = 0, goes_on = 0, found = 0, cells = 0, over = 0, homes = 0, changed = 0, not_changed = 0;
    std::vector<u64> seeds;
    if (!only) seeds = rare;
    for (u64 seed = only ? u64(std::atoll(only)) : first; seed < (only ? u64(std::atoll(only)) + 1 : first + count); seed++) seeds.push_back(seed);
    for (size_t i = 0; i < seeds.size() && !testing::failures(); i++) {
        Evening evening(seeds[i], wild);
        evening.play();
        uses += evening.tube_uses;
        clashes += evening.tube_clashes;
        together += evening.together;
        found += evening.found, cells += evening.cells, over += evening.over, homes += evening.homes;
        changed += evening.changed, not_changed += evening.not_changed;
        restarts += evening.restarts, closed += evening.closed_at_the_results, went_on += evening.went_on, goes_on += evening.goes_on;
    }
    if (wild.other_days) std::printf("    closed %d times, %d of them as a guest at the results; %d times on from the panel, %d times a session for a noted run\n", restarts, closed, went_on, goes_on);
    if (wild.roles) std::printf("    %d times somebody else has hosted, %d times it could not be\n", changed, not_changed);
    CHECK_MSG(clashes * 100 <= uses + 500, "%d of %d times somebody else was in the tube", clashes, uses);
    CHECK_MSG(together > 0 || only || testing::failures(), "nobody has been in a level with the host");
    std::printf("    %d times somebody was found through others, %d levels with somebody whom only a guest was looking for, %d runs that both remembered\n", found, cells, over);
    CHECK_MSG((found > 0 && cells > 0) || only || testing::failures(), "nobody was found through others");
    CHECK_MSG(homes > 0 || only || testing::failures(), "nobody has sent anything home");
}

}  // namespace

// The rare one: he dies in the moment in which he is alone, and the game does not get to the results of the run that he has lost.
TEST(Evening_GoodNetwork) { evenings({.bad_network = false, .sleeping = false, .stuck_generators = false, .quitters = false, .other_versions = false, .other_days = false}, 1, {4292}); }
// The rare one: he presses "Continue" at the results, and is without the session before he is in the next level.
TEST(Evening_BadNetwork) { evenings({.sleeping = false, .stuck_generators = false, .quitters = false, .other_versions = false, .other_days = false}, 10000, {11342}); }
// Saved and gone on with, closed and started again, without anything else that could be the reason. The rare ones: he is on his way into a run of his own when he comes
// into the game of somebody else; he has been at home with the starting sets of two runs before he is back in the first of them; and she begins the day while a level of his own is being built.
TEST(Evening_AnotherDay) { evenings({.bad_network = false, .sleeping = false, .stuck_generators = false, .other_versions = false}, 40000, {3446, 40254, 41711}); }
// The rare one: he gives up the common run that he has gone on with by himself for another game, and is back in it when its host goes on with it.
TEST(Evening_Everything) { evenings({}, 20000, {3861}); }
// The rare ones: he sleeps while the host ends his game and begins another one, and wakes up in the old one; the one of the good network; and he has left the starting set
// where it lay, and presses in the first moment of the results.
TEST(Evening_WithRealSessions) { evenings({.real_sessions = true}, 30000, {30309, 3116, 32393}); }
// Whoever has hosted joins somebody else later in the same evening.
TEST(Evening_TheRolesChange) { evenings({.bad_network = false, .sleeping = false, .stuck_generators = false, .other_versions = false, .roles = true}, 50000); }
TEST(Evening_TheRolesChangeAndEverything) { evenings({.roles = true}, 60000); }
TEST(Evening_TheRolesChangeWithRealSessions) { evenings({.real_sessions = true, .roles = true}, 70000); }
