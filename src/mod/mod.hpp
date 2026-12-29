// The mod as a whole, without anything of the game in it: the start, the order of a frame, the end
// (docs/MOD.md, 1 and 2). The game's side (start_android.cpp) calls it at the right moments and answers its
// questions; a test does the same, so all of this runs on the PC.
#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "base/mutation.hpp"
#include "game/run/run.hpp"
#include "mod/app.hpp"
#include "mod/gauge.hpp"
#include "mod/journal.hpp"
#include "mod/log_file.hpp"
#include "mod/missing.hpp"
#include "mod/modules.hpp"
#include "mod/notes.hpp"
#include "mod/recent.hpp"
#include "mod/reunion.hpp"
#include "mod/rest.hpp"
#include "mod/scene_watch.hpp"
#include "mod/score_book.hpp"
#include "mod/score_gate.hpp"
#include "mod/session_control.hpp"
#include "mod/work_queue.hpp"

namespace coop::mod {

/// What works with a session that is on: the replicator and what connects it with the session.
class Game : public SessionUser {
public:
    virtual rep::Replicator& registry() = 0;
};

/// What the mod cannot know by itself.
struct Outside {
    std::function<std::unique_ptr<net::DatagramSocket>(u16 port)> open_socket;
    std::function<std::vector<net::LocalNetwork>()> networks;
    /// The rules live as long as the game.
    std::function<std::unique_ptr<Game>(net::Session&, rep::Listener&, std::span<const rep::KindRules>)> make_game;
    void (*log)(log::Level, const char*) = nullptr;                     // besides the file
    LogFile::Limits log_file;                                           // how large that becomes

    std::function<u64()> player;                                        // see SceneWatch::look; may be missing
    std::function<std::vector<std::string>()> hooks_of_the_awake;       // for the log; may be missing

    // From the features, asked in the guard of the one that is named; may be missing.
    std::function<u64()> content;                                       // content: number of the table of all item definitions
    std::function<const char*()> why_not;                               // scene; null: a game can begin
    std::function<bool()> black;                                        // scene: nobody sees anything
    std::function<std::string_view()> doing;                            // scene: what this machine does or waits for
    std::function<bool(net::PeerId)> watching;                          // scene: he is out until the next level
    std::function<bool()> own_run;                                      // scene: joining somebody would end a run of the player's own
    std::function<bool()> in_a_machine;                                 // scene: a tube or a grinder has him
    std::function<bool()> plays_the_noted_run;                          // scene: by himself; what becomes of it is his alone
    std::function<std::vector<u8>()> about;                             // scene: what a host has to know about my player: net::Identity::about
    std::function<bool()> in_the_start_screen;                          // scene
    std::function<void(bool)> own_body;                                 // bodies: does the player see his own body?
    std::function<void(const run::Rules&)> own_rules;                   // scene: what he has chosen for the games that he hosts
    std::function<run::Rules()> rules;                                  // of no feature: what counts in the game that runs
    std::function<int()> profile;                                       // of no feature: which of the game's profiles is played; -1: none yet
    // For the line about the headset, which the log has only when it is the long one (log=debug); each may be missing.
    Headset headset;
    std::function<const char*()> place;                                 // scene: where he is, in a word. Null: nowhere
    std::function<int()> enemies;                                       // of no feature: whom his own game has here. Below 0: nobody knows, or they are none
    std::function<std::string(Bytes world)> set_out;                    // scene: my player goes on with the run of a note from here; a sentence when he cannot

    // The leaderboards ask the game itself and no feature, for a feature can be switched off. In the guard of "scores"; may be missing.
    std::function<void(Feature& scores, ScoreGate&)> install_gate;
    struct Place {
        bool results = false;  // the scoreboard after a level
        bool board = false;    // there is a leaderboard for what is done there
    };
    std::function<Place()> next_scene;                                  // the one that is being loaded; none: the same once more
    struct Day {
        bool settled = false;  // there is nothing more to find out in this scene
        i32 day = 0;           // of the daily run whose level is played here; 0: none. Not settled yet: a tube still has him
        bool of_another = false;  // somebody else has begun this run, and he has come along
        bool passes = false;   // he is only taken along to its results, and has not had it
    };
    std::function<Day()> day_played;
};

struct Folders {
    std::string mod;     // coop.cfg, coop-logs, coop-saves
    std::string inside;  // of the app itself: the journal, the number of this headset. A cable, a file manager or a missing permission cannot take it away
    std::string saves;   // of the game. Only read
};

/// Other ones for every change of the code.
struct Versions {
    std::string build;  // of the mod's library
    std::string game;   // of the game's library
};

class Mod final : private SessionPort, private ReunionPort, private Missing::Port {
public:
    explicit Mod(Outside outside);
    ~Mod();
    Mod(const Mod&) = delete;
    Mod& operator=(const Mod&) = delete;

    // ---- the start, in this order
    /// Settings, log, and what the journal knows about the last run. False: the mod itself has crashed the
    /// game; it does nothing this time.
    bool begin(const Folders& folders, const Versions& versions);
    /// What people call the version of the game: "20261115D". As soon as the game can be asked.
    void set_game_version(const std::string& text);
    /// Its number, as everybody hears it from the others.
    u32 game_build() const;
    /// Now the features are added to modules(), in their fixed order; "network", which is the session, is
    /// there already. Then:
    void install();

    // ---- a frame. Each may be missing: then the other one does its work too
    void frame_start();   // before the game's scripts
    void physics_step();  // before each step
    void frame_end();     // after the game's scripts, before anything is drawn
    /// Some scene was unloaded, in the middle of a frame. If it was the one with the player the features hear of
    /// it before anything of the next one begins to live.
    void scene_unloaded();

    /// The program is about to end. Comes on another thread; needs nothing of the game.
    void goodbye();

    Modules& modules() { return modules_; }
    /// Null before begin(), and when the mod has given up.
    SessionControl* session() { return control_.get(); }
    /// The player wants a feature back.
    bool switch_on(std::string_view feature);
    /// How the others see my player.
    const std::string& my_name() const { return name_; }
    /// Of the Chinese signs in it, as the settings say it.
    letters::Shapes my_shapes() const { return shapes_; }
    /// He has chosen that name himself; if not it is "Player" and a number.
    bool has_a_name() const;
    /// `name`: a clean one, made out of the one that he has with the keys of the panel, so what is said about the Chinese signs in that one holds for those that are left of it. Everybody in a
    /// running game hears of it. False: the settings cannot be written, and it counts until the game ends.
    bool rename(const std::string& name);
    /// In whose games he has been, the last one first.
    std::vector<RecentHost> recent_hosts() const;
    /// Why nobody can host or join at this moment, as a sentence; empty: it is possible.
    std::string why_no_game();
    /// What this machine does or waits for, as a line; empty: nothing special.
    std::string doing();
    bool watching(net::PeerId);
    /// He is in the middle of a run of his own, which ends when he joins somebody.
    bool in_own_run();
    std::vector<net::LocalNetwork> networks() override;
    /// Of a game that is hosted here, from the settings.
    u16 port() override;

    // What he chooses in the options is kept in the settings. False: they cannot be written, and it counts until the game ends.
    bool own_body() const;
    bool show_own_body(bool on);
    /// The host's word in his game, else what my player has chosen for his own.
    run::Rules rules();
    bool set_friendly_fire(bool on);
    bool set_respawns(run::Respawns respawns);
    /// Does the mod do anything while he plays alone? Off counts at once, but where he has been with others, or has had his
    /// game open, from the next scene on. Where the mod does not fit the game there is nothing to choose.
    bool alone() const { return !off_alone_ && !rest_.asleep(); }
    bool set_alone(bool on);
    /// It can work in this version of the game. If not it sleeps whenever he is alone, and nobody can host or join.
    bool fits() const { return !no_gate_ && !other_game_; }
    bool asleep() const { return rest_.asleep(); }
    /// Its lines are in a file, and nobody has asked for all of them elsewhere (docs/MOD.md, 7).
    bool has_its_own_log() const { return log_file_.works() && !to_all_; }
    /// Is he told before he goes in when a score will not count?
    bool score_note() const;
    bool set_score_note(bool on);
    /// The panel hides every address: others can see what he sees.
    bool streamer() const;
    bool set_streamer(bool on);
    const Rest& rest() const { return rest_; }
    const ScoreBook& book() const { return book_; }
    const ScoreGate& gate() const { return gate_; }
    // What he says at a door: see Rest.
    void at_a_door() { rest_.at_a_door(); }
    void without_it() { rest_.without_it(); }
    void goes_in() { rest_.goes_in(); }
    /// What he does here would still go to a leaderboard. Of a daily run only once.
    bool attempt_counts() const { return rest_.attempt() && !(day_.day != 0 && (book_.day_used(day_.day) || (book_.has_sent(day_.day) && !COOP_MUT("a_sent_score_can_be_spoilt")))); }

    // ---- a run that goes on another day
    /// See session.hpp.
    void note(Note run);
    const Note* noted();
    void forget(u64 run);
    /// The game has deleted this profile, and with it everything that was his in it. Whether the mod sleeps or not.
    void forget_profile(int profile);
    const std::vector<u8>* kept() const { return notes_.kept(profile()); }
    void keep(std::vector<u8> bytes) { notes_.keep(profile(), std::move(bytes), frame_.black); }
    void copy_the_saves();
    void settle_saves() { settle_saves_ = true; }
    /// Of a guest: how he gets back into it.
    Reunion& reunion() { return reunion_; }
    /// My player goes on with the noted run from where he stands, without its host. A sentence when he cannot.
    std::string go_on();
    /// From the panel, every frame. Without it nothing is waited for.
    void sees(bool message_waits, bool panel_open) { reunion_.sees(message_waits, panel_open); }

private:
    class Turn;
    class Network;

    void look_at_scene(bool may_begin);
    void look_at_rest();
    void look_at_the_day();
    void scene_over(bool in_time);
    /// `between`: the old scene is gone, and the next one is not there yet.
    Rest::Now now_for_rest(bool between = false);
    void obey(Rest::Does does);
    void wake_up();
    void tell_who_passed();
    void tell_who_is_awake();
    void tell_own_body();
    void tell_rules();
    void say_numbers(double now);
    void tell_numbers(double now);
    void look_at_the_log();
    void tell_of_the_log();
    std::vector<log::Found> names_in(std::string_view text, log::By by) const;
    bool gauges() const { return gauges_ && in_play_ && !modules_.asleep(); }
    void ask_the_headset(double now);
    void tell_of_the_headset();
    void tell_what_is_off();
    void recover();
    void trip(Feature& feature);

    // SessionPort
    std::unique_ptr<net::DatagramSocket> open_socket(u16 port) override;
    net::Identity identity() override;
    std::vector<u8> about() override;
    std::string why_not() override;
    void before_first_game() override;
    void asked_for(const net::Endpoint& host) override;
    void played_with(const net::Endpoint& host, const letters::Name& name) override;
    std::unique_ptr<SessionUser> game_started(net::Session& session, app::Role role) override;
    void game_ended() override;
    bool ready_to_leave() override;
    void tell(const std::string& text) override;
    void over(const Ending& ending) override { reunion_.over(ending, std::exchange(his_game_, false)); }
    void renamed(const std::string& before, const letters::Name& now) override;

    // ReunionPort
    const Note* run_to_come_back_to() override;
    void forget_that_run() override;
    bool is_free() override;
    net::SearchConfig search_config() override;
    std::unique_ptr<net::DatagramSocket> open_search_socket() override { return open_socket(0); }
    bool come_along(const net::Endpoint& host, u64 run) override { return control_->come_along(host, run); }

    void look_after_the_run(double now);
    void see_whether_it_is_over();
    std::string set_out();
    bool with_the_noted_host();
    int profile() const { return outside_.profile ? outside_.profile() : -1; }
    void put_saves_on_the_disk();

    // Missing::Port
    Lacks mine() override;
    bool off_after_a_crash(const std::string& feature) override;
    rep::PeerId self() override;
    rep::PeerPhase phase(rep::PeerId) override;
    letters::Name name(rep::PeerId) override;
    void send(rep::PeerId to, Bytes) override;
    void tell(const Sentence&) override;

    Outside outside_;
    Folders folders_;
    Feature core_ = always_awake("mod");
    int recoveries_ = 0;
    LogFile log_file_;
    LogFilter log_filter_;
    Journal journal_;
    WorkQueue& queue_;
    Modules modules_;
    Network* network_ = nullptr;
    Missing missing_{*this};
    SceneWatch scene_;
    std::vector<rep::KindRules> rules_;
    std::unique_ptr<SessionControl> control_;
    Notes notes_;
    Reunion reunion_{*this};
    bool his_game_ = false;      // the last one was a game of the host of the noted run
    u64 seen_run_ = 0;           // the last one that this process has played or heard of
    bool cut_off_told_ = false;
    bool sets_out_ = false;      // he has pressed "Go on" while the mod was asleep
    u64 slept_in_ = 0;           // the noted run, when he plays it alone and the mod has fallen asleep in it
    bool saves_copied_ = false, settle_saves_ = false;

    // Asleep while he plays alone, and what may go to a leaderboard.
    Rest rest_;
    ScoreBook book_;
    ScoreGate gate_{rest_, book_};
    Feature scores_ = always_awake("scores", -1);  // never switched off: what cannot be judged is not sent
    bool no_gate_ = false;    // it cannot be put in
    bool other_game_ = false; // another version of it than the one that the mod is made for
    bool off_alone_ = false;  // as in the settings
    bool told_awake_ = false;
    bool listens_ = false;    // awake only because a run that he has hosted can go on from the start screen
    Outside::Day day_;        // of the level that stands
    bool day_again_ = false;  // … and it brings him no experience, because he had had it before

    std::string name_;
    std::vector<std::string> names_before_;  // that he has had since the start: an exception can still have one of them in it
    letters::Shapes shapes_ = letters::Shapes::Unsaid;
    std::string game_version_;
    u64 install_ = 0;

    Frame frame_;
    bool in_frame_ = false;
    bool in_play_ = false;  // there was a scene with a player
    double next_numbers_ = 0, last_numbers_ = 0;
    size_t numbers_of_ = 0;      // players
    double numbers_every_ = 0;   // seconds; the short log has them seldom
    bool brief_ = true;          // the log is the short one
    bool to_all_ = false;        // coop.cfg wants every line in Android's log as well
    bool disk_refuses_ = false;  // the log file, as it was said last
    double logged_for_ = 0;      // seconds that the lines since the last numbers have cost whoever has said them
    bool gauges_ = false;        // the log is the long one, and asking the headset has never crashed this build
    Feature gauged_{"headset"};  // of its own: what goes wrong there is nobody else's, and it sleeps with the others
    Gauge gauge_{std::move(outside_.headset)};
    struct Company {
        app::Role role = app::Role::None;
        size_t players = 0;
        bool waits = false;  // a guest whose host is silent or lost: what is the host's stands still, and he is not alone
        bool operator==(const Company&) const = default;
    } company_;                  // with whom he plays while gauge_ counts
    rep::Stats registry_before_;  // when the last numbers were written
    double game_since_ = 0;
    bool gets_back_in_ = false;  // the last game was lost, and this machine tries to get back into it
    bool proven_ = false;

    /// A frame and the end take turns: they come on different threads.
    enum : int { kFree, kFrame, kGone };
    std::atomic<int> turn_ = kFree;
    std::atomic<double> gone_at_ = 0;
};

}  // namespace coop::mod
