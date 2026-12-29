// One to four machines, each with a made-up game and the core, over the replication layer and a bad network.
#pragma once

#include <array>
#include <cstdio>
#include <memory>

#include "base/log.hpp"
#include "made_up_game.hpp"
#include "rep/memory_link.hpp"

namespace made_up {

/// The log of the machines, with the time and the machine; shown when a test asks for it (--log 1) or fails.
struct Story {
    static inline std::vector<std::string> lines;
    static inline double now = 0;
    static inline int machine = -1;

    static void listen() {
        lines.clear();
        log::set_sink([](log::Level, const char* text) { note(text); });
    }
    static void note(const std::string& text) {
        std::string line = testing::format("%9.2f  %d  %s", now, machine, text.c_str());
        for (size_t at; (at = line.find("extref://footlong.base/")) != std::string::npos;) line.erase(at, 23);
        if (testing::option("log")) std::printf("%s\n", line.c_str());
        lines.push_back(std::move(line));
    }
    /// The end of it, for a test that has failed.
    static void tell(size_t count = 100) {
        for (size_t i = lines.size() > count ? lines.size() - count : 0; i < lines.size(); i++) std::printf("    %s\n", lines[i].c_str());
    }
};

/// Called before (true) and after every update of a core (allocation_tests.cpp).
inline void (*g_core_runs)(bool) = nullptr;

inline constexpr rep::KindRules kKinds[] = {
    run::kRunRules,
    {.kind = coop::game::kPlayer, .name = "player", .anyone_creates = true, .when_owner_leaves = rep::KindRules::Orphan::Despawn},
};

struct Machine final : rep::Listener {
    Machine(int number, u64 seed) : number(number), game(number, seed), core(game) { game.core = &core; }

    int number;
    Game game;
    scene::Core core;
    std::unique_ptr<rep::MemoryLink> link;
    std::unique_ptr<rep::Replicator> registry;
    double clock = 0;  // this machine's clock shows so much more than the net's
    bool asleep = false;  // the headset is off: nothing runs
    bool off = false;     // the feature "scene" is switched off: the game does what it always does
    bool over = false;
    int worlds = 0;        // heard in this session
    int sessions = 0;
    int session = 0;       // the one it is in: how many the host had begun when it came
    double dark_for = 0, longest_dark = 0;  // seconds that it was running
    double leaves_in = 0;                   // seconds from the wish to leave until the session is over here
    double leaves_at = -1;
    std::vector<std::string> left_because;  // of its own accord, in words
    bool stopped = false;                   // nobody fetches him before the next start: he has left by himself
    double fetched_in = -1;                 // seconds; the host goes on with his run
    std::string status;                     // the last one
    std::set<u64> was_there_at;             // runs that began while it was in the session
    std::set<u32> heard_of;                 // runs in which it was, by run::Been::Run::number

    void world_opened() override {
        worlds++;
        if (!off) core.world_opened();
        if (const auto info = scene::decode_world(registry->world_description()); info && info->reason == scene::Reason::RunStart && worlds > 1)
            was_there_at.insert(info->run->id);
        if (const auto info = scene::decode_world(registry->world_description()); info && info->run && info->run->campaign_run) heard_of.insert(info->freed.items[0].run);
    }
    void event(rep::Entity*, rep::EventKind kind, Bytes bytes, rep::PeerId from, double) override {
        if (!off) core.event(kind, bytes, from);
    }
    void ended() override { over = true; }

    bool in_session() const { return registry != nullptr; }
    bool in_world() const { return registry && registry->phase(registry->self()) == rep::PeerPhase::InWorld; }
};

/// The registries are connected in memory. With real sessions: real_party.hpp.
class Party {
public:
    virtual ~Party() = default;
    /// What the mod does with a guest who has a note (mod/reunion.hpp), in short: five seconds after the host goes on with that run he is on his way.
    bool lookout = false;

    explicit Party(int machines, u64 seed) : net(seed), random(seed ^ 0x5eed) {
        for (int i = 0; i < 8; i++) Game::people[size_t(i)] = i;
        Story::listen();
        net.now = 1000;
        for (int i = 0; i < machines; i++) {
            all.push_back(std::make_unique<Machine>(i, seed * 16 + u64(i)));
            all.back()->clock = 100.0 * i;
            // The pictures of a player come a moment later than the word of what he does.
            all.back()->game.sees_tube_over = [this](rep::PeerId peer) -> std::optional<Pose> {
                const Game& his = (*this)[peer].game;
                if (!his.in_tube() || his.real - his.tubes.back().at < kPicturesLate) return std::nullopt;
                return his.tubes.back().exit;
            };
            all.back()->game.shows_friend = [this, one = all.back().get()](rep::PeerId peer) -> std::optional<scene::Port::Friend> {
                Machine& me = *one;
                if (!me.in_world() || me.registry->phase(peer) == rep::PeerPhase::Absent || peer == me.registry->self() || int(peer) >= size()) return std::nullopt;
                const Life life = me.game.life_of(peer);
                if (life == Life::None) return std::nullopt;
                const Vec3 feet = (*this)[peer].game.stands_at.value_or(Vec3{});
                return scene::Port::Friend{.peer = peer, .lives = life == Life::Alive, .silent = me.registry->silent(peer), .can_be_joined = life == Life::Alive, .feet = feet, .eyes = feet + Vec3{0, 1.6f, 0}, .yaw = 0};
            };
        }
        run(1.5);  // everybody is in his own hub
    }

    rep::MemoryNet net;
    net::Random random;
    std::vector<std::unique_ptr<Machine>> all;
    double frame = 1.0 / 60;
    std::function<void()> each_frame;
    static constexpr double kPicturesLate = 0.08, kDoorsLate = 0.1;

    Machine& operator[](int i) { return *all[size_t(i)]; }
    Machine& host() { return *all[0]; }
    int size() const { return int(all.size()); }

    virtual void open_session() { start(host(), net.host(), true); }
    virtual void join(int i) { start((*this)[i], net.join(rep::PeerId(i)), false); }
    /// Somebody else than the first one, when that one has gone. Nobody joins him.
    void open_session_of(int i) { start((*this)[i], net.host(), true); }
    void open_with_everybody() {
        open_session();
        for (int i = 1; i < size(); i++) join(i);
    }

    // ---- what happens to the connection of a client
    virtual void set_line(int i, double latency, double jitter, double loss) {
        net.way[i].latency = latency;
        net.way[i].jitter = jitter;
        net.way[i].loss = loss;
    }
    virtual void outage(int i, double seconds) {
        net.outage(rep::PeerId(i), seconds);
        out_until_[size_t(i)] = std::max(out_until_[size_t(i)], net.now + seconds);
    }
    /// It is gone. `again`: the mod tries to get back in.
    virtual void lose(int i, double host_hears_it_after, bool again) {
        (*this)[i].game.coming_back = again;
        net.lose(rep::PeerId(i), host_hears_it_after);
    }
    /// He does not want to get back in any more.
    virtual void give_up(int i) { (*this)[i].game.coming_back = false; }
    /// The headset is off: nothing runs there.
    virtual void put_to_sleep(int i, double seconds) {
        (*this)[i].asleep = true;
        for (int k = 1; k < size(); k++)
            if ((i == 0 || k == i) && (*this)[k].in_session()) outage(k, seconds);
    }

    /// The feature is switched off, by the player or after errors. What the mod does then is in glue/module.cpp and
    /// Stage::let_go(): the core begins anew when it is switched on again, in the middle of a session.
    void switch_off(int i) {
        Machine& m = (*this)[i];
        m.off = m.game.nobody_to_ask = true;
        m.core.let_go();
        m.core.session_ended();
        const scene::Stood stood = m.core.stood();
        std::destroy_at(&m.core);
        std::construct_at(&m.core, m.game, stood);
    }
    void switch_on(int i) {
        Machine& m = (*this)[i];
        m.off = m.game.nobody_to_ask = false;
        if (!m.in_session()) return;
        m.core.session_started(i == 0, *m.registry);
        if (m.registry->world()) m.core.world_opened();
    }

    /// The app is closed in this moment, wherever he is, and started again: the start screen stands. What the others hear of it is that he is lost.
    void restart(int i) {
        Machine& m = (*this)[i];
        cut_off(i);
        m.asleep = m.off = m.over = m.stopped = false;
        m.game.nobody_to_ask = false;
        m.fetched_in = -1;
        std::destroy_at(&m.core);
        std::construct_at(&m.core, m.game);
        m.game.restart(m.core);
    }

    /// Nobody is in a session: number `i` hosts from now on, and who has hosted until now has his number.
    virtual void change_roles(int i) {
        std::swap(all[0], all[size_t(i)]);
        std::swap(Game::people[0], Game::people[size_t(i)]);
        for (const int k : {0, i}) all[size_t(k)]->number = k, all[size_t(k)]->game.sits_at(k);
        std::swap(asks_at_[0], asks_at_[size_t(i)]);
        std::swap(out_until_[0], out_until_[size_t(i)]);
        std::swap(last_said_[0], last_said_[size_t(i)]);
        std::swap(dark_visit_[0], dark_visit_[size_t(i)]);
        for (auto& m : all) m->game.heard_about = {};
    }
    /// The session ends for one machine, for whatever reason. The host ends it for all.
    virtual void leave(int i) {
        if (i == 0) {
            for (int k = 1; k < size(); k++)
                if ((*this)[k].in_session()) net.lose(rep::PeerId(k));
            finish(host());
        } else if ((*this)[i].in_session()) {
            net.lose(rep::PeerId(i));
            finish((*this)[i]);
        }
    }

    void step(double seconds) {
        net.now += seconds;
        time_goes_on();
        words_arrive();
        for (auto& m : all) {
            if (m->asleep) continue;
            Story::now = net.now;
            Story::machine = m->number;
            const double now = net.now + m->clock;
            m->game.friends = with_him(*m);
            receive(*m, now);
            m->game.differs = built_another_level(*m);
            if (g_core_runs) g_core_runs(true);
            if (!m->off) m->core.update(now);
            if (g_core_runs) g_core_runs(false);
            m->game.tick(seconds);
            if (!m->game.left_because.empty()) wants_to_leave(*m);
            if (std::exchange(m->game.wants_session, false)) open_the_session_of(*m);
            if (lookout) look_out(*m, seconds);
            say_about(*m);
            m->game.write_player();
            flush(*m, now);
            watch_dark(*m, seconds);
            read_status(*m);
        }
        open_the_same_doors();
        if (each_frame) each_frame();
    }
    void run(double seconds) {
        for (const double end = net.now + seconds; net.now < end;) step(frame);
    }
    /// Until `f` is true, at most so long. False: it never was.
    template <class F>
    bool until(double seconds, F&& f) {
        for (const double end = net.now + seconds; net.now < end; step(frame))
            if (f()) return true;
        return f();
    }

    // ---- questions

    bool together(int i) {
        Machine& m = (*this)[i];
        return m.in_world() && m.core.step() == scene::Journey::Step::There && m.game.scene == host().game.scene && !m.game.loading() &&
               (m.game.kind() != Kind::Facility || m.game.layout == host().game.layout);
    }
    bool all_together() {
        if (!host().in_world() || host().core.step() != scene::Journey::Step::There) return false;
        for (int i = 1; i < size(); i++)
            if ((*this)[i].in_session() && !together(i)) return false;
        return true;
    }
    /// Everybody stands in the scene and can do something.
    bool all_ready() {
        if (!all_together()) return false;
        for (auto& m : all)
            if (m->in_session() && !m->game.in_control()) return false;
        return true;
    }
    /// Who stands in whom; "": nobody. (Whoever hears of his place only when he can see already stays where he has come out.)
    std::string inside_each_other() {
        std::string text;
        const auto counts = [](Machine& m) { return m.in_world() && m.game.stands_at && m.game.kind() != Kind::Scoreboard && (m.number == 0 || m.game.knew_his_place); };
        for (auto& a : all)
            for (auto& b : all)
                if (a->number < b->number && counts(*a) && counts(*b) && a->registry->world() == b->registry->world() && distance(*a->game.stands_at, *b->game.stands_at) < 0.6f)
                    text += testing::format(" %d and %d in %s", a->number, b->number, a->game.scene.c_str());
        return text;
    }
    void check_no_mistakes() {
        for (auto& m : all)
            for (const std::string& what : m->game.mistakes) CHECK_MSG(false, "%s", what.c_str());
    }
    std::string describe() {
        std::string text;
        for (auto& m : all) {
            text += testing::format("\n    %d: %s%s step %s, scene %s visit %u level %d%s%s%s%s%s phase %d life %d", m->number, m->in_session() ? "in session" : "alone",
                                    m->asleep ? " asleep" : "", scene::name(m->core.step()), m->game.scene.substr(m->game.scene.rfind('/') + 1).c_str(), m->game.visit,
                                    int(m->game.level), m->game.loading() ? " loading" : "", m->game.dead ? " dead" : "", m->game.grinding() ? " grinding" : "",
                                    m->game.in_tube() ? " tube" : "", m->core.dark() ? " dark" : "", m->registry ? int(m->registry->phase(m->registry->self())) : -1, int(m->game.life));
        }
        return text;
    }

protected:
    /// Nobody says goodbye.
    virtual void cut_off(int i) { leave(i); }
    virtual void open_the_session_of(Machine& m) {
        if (!m.in_session()) m.number == 0 ? open_session() : open_session_of(m.number);
    }
    void look_out(Machine& m, double seconds) {
        const mod::Note* n = m.game.noted();
        const bool may = n && !n->hosted && !m.stopped && !m.in_session() && !m.game.coming_back && !m.core.in_own_run() && host().in_session() &&
                         host().game.plays_run == n->run && !host().asleep && !scene::why_no_session(m.game.kind(), m.game.loading(), true);
        if (!may) return void(m.fetched_in = -1);
        m.fetched_in = m.fetched_in < 0 ? 5 : m.fetched_in - seconds;
        if (m.fetched_in > 0) return;
        m.fetched_in = -1;
        m.game.joined_run = n->run;
        join(m.number);
    }
    void has_left(Machine& m) {
        m.game.joined_run = 0;
        m.game.plays_run = 0;
    }
    virtual void time_goes_on() {}
    virtual void receive(Machine& m, double now) {
        if (m.registry) m.registry->receive(now);
        if (m.over) finish(m);
    }
    virtual void flush(Machine& m, double now) {
        if (m.registry) m.registry->flush(now);
    }
    /// What a guest says about himself (mod/session_control.cpp): with his knock, and then once a second when it has changed.
    virtual void say_about(Machine& m) {
        if (m.number == 0 || !m.in_session() || m.off || net.now < asks_at_[size_t(m.number)]) return;
        asks_at_[size_t(m.number)] = net.now + 1;
        std::vector<u8> now = m.core.about();
        std::vector<u8>& last = last_said_[size_t(m.number)];
        if (now.empty() || now == last) return;
        const double latency = net.way[m.number].latency + net.way[m.number].jitter;
        words_.push_back({m.number, m.sessions, std::max(net.now, out_until_[size_t(m.number)]) + latency, now});
        last = std::move(now);
    }
    /// Later than the features write into the registry.
    virtual void words_arrive() {
        std::erase_if(words_, [&](const Word& w) {
            Machine& m = (*this)[w.from];
            if (!m.in_session() || m.sessions != w.session) return true;  // lost with the connection
            if (w.at > net.now) return false;
            host().game.heard_about[size_t(w.from)] = w.said;
            return true;
        });
    }
    virtual void wants_to_leave(Machine& m) {
        if (!m.in_session()) return;
        if (m.leaves_at < 0) {
            m.leaves_at = net.now + m.leaves_in;
            m.left_because.push_back(m.game.left_because);
            m.stopped |= m.number != 0 && m.game.left_how == mod::session::Leave::Own;
        }
        if (net.now >= m.leaves_at) leave(m.number);
    }

private:
    /// The common doors of a level (the feature "world"): of a cell that is open for somebody the door opens for everybody who has the feature and is there.
    void open_the_same_doors() {
        const auto here = [](Machine& m) { return m.game.shares_doors && !m.asleep && m.in_world() && m.game.level == LevelState::Playing && !m.game.loading() && m.core.step() == scene::Journey::Step::There; };
        for (auto& a : all)
            for (auto& b : all) {
                if (a == b || !here(*a) || !here(*b) || a->registry->world() != b->registry->world() || a->session != b->session || a->registry->silent(rep::kHost) || b->registry->silent(rep::kHost)) continue;
                for (const auto& [who, at] : a->game.freed)
                    if (a->game.real - at > kDoorsLate) b->game.open_the_cell(who);
            }
    }
    /// The feature "world" compares what the generators have made.
    bool built_another_level(Machine& m) {
        const auto built = [](Machine& x) { return x.in_world() && x.game.kind() == Kind::Facility && x.game.level != LevelState::Building; };
        return m.number != 0 && m.session == host().sessions && built(m) && built(host()) && m.registry->world() == host().registry->world() && m.game.layout != host().game.layout;
    }
    static std::set<std::string> with_him(Machine& m) {
        std::set<std::string> names;
        for (rep::PeerId id = 0; m.registry && id < rep::kMaxPeers; id++)
            if (id != m.registry->self() && m.registry->phase(id) != rep::PeerPhase::Absent) names.insert("Player " + std::to_string(Game::people[id]));
        return names;
    }
    void finish(Machine& m) {
        if (!m.registry) return;
        m.over = false;
        m.core.session_ended();
        m.game.registry = nullptr;
        m.registry.reset();
        m.link.reset();
        has_left(m);
        m.game.left_because.clear();
        m.leaves_at = -1;
    }
    void start(Machine& m, std::unique_ptr<rep::MemoryLink> link, bool as_host) {
        finish(m);
        m.game.left_because.clear();  // of an attempt to get back in, which he has given up
        m.link = std::move(link);
        m.link->clock_offset = m.clock;
        m.registry = rep::Replicator::create(*m.link, m, kKinds);
        m.registry->receive(net.now + m.clock);
        m.worlds = 0;
        m.sessions++;
        m.session = host().sessions;
        m.game.registry = m.registry.get();
        m.game.session_of = as_host ? m.number : 0;
        if (!as_host) host().game.heard_about[size_t(m.number)] = last_said_[size_t(m.number)] = m.core.about();
        m.core.session_started(as_host, *m.registry);
    }

    /// He reads it in the panel, where there are two lines for it.
    void read_status(Machine& m) {
        if (m.status == m.core.status()) return;
        m.status = m.core.status();
        if (panel::wrap(m.status, panel::kRoom, panel::kSmallFont, 2).ends_with("…")) m.game.mistakes.push_back("cut in the panel: " + m.status);
    }
    /// Darkness without a load must end.
    void watch_dark(Machine& m, double seconds) {
        const bool dark = (m.core.dark() || m.game.sunk()) && !m.game.loading();
        const bool same = m.game.visit == std::exchange(dark_visit_[size_t(m.number)], m.game.visit);
        m.dark_for = dark && same ? m.dark_for + seconds : 0;
        m.longest_dark = std::max(m.longest_dark, m.dark_for);
    }
    std::array<u32, 8> dark_visit_{};

    struct Word {
        int from, session;
        double at;
        std::vector<u8> said;
    };
    std::vector<Word> words_;
    std::array<double, 8> asks_at_{}, out_until_{};
    std::array<std::vector<u8>, 8> last_said_;
};

}  // namespace made_up
