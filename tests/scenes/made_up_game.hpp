// A made-up game with scenes, levels, tubes, grinders and one player, for the core of scenes and runs. It does what
// maps 01, 09 and 11 say about the real one: transitions that take time and drop a second call, a generator that asks
// for save flags, a player whose things travel in a static, a scoreboard that cannot live without results. Whatever
// would throw, hang or lose something in the real game is written down as a mistake.
#pragma once

#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "base/hash.hpp"
#include "base/log.hpp"
#include "game/panel/text.hpp"
#include "game/panel/toasts.hpp"
#include "game/panel/view_model.hpp"
#include "game/scene/core.hpp"
#include "game/schema.hpp"
#include "net/random.hpp"
#include "testing.hpp"

namespace made_up {

using namespace coop;
using scene::Keep;
using scene::Kind;
using scene::LevelState;
using scene::Life;

inline const std::string kHub{scene::kHubRef}, kFacility{scene::kFacilityRef}, kScoreboard{scene::kScoreboardRef}, kStart{scene::kStartRef};
inline const std::string kHangar = "extref://footlong.base/SceneDef_Sandbox_Hangar", kDuney = "extref://footlong.base/Scene/Sandbox_Duney",
                         kRange = "extref://footlong.base/SceneDef_ChallengesRange";
/// Those of run::kPeople, by the flags in the save.
inline const std::string kCanned{run::kPeople[0].flag}, kMerchant{run::kPeople[1].flag}, kPocket{run::kPeople[2].flag}, kFashion{run::kPeople[3].flag}, kHoarding{run::kPeople[4].flag};

/// Who can be locked up in a level, by the save flag that says so: 1. Most levels have their own. With the chance 1, where the game has one in ten or in a hundred.
inline std::vector<std::string> merchants_of(const std::string& level) {
    switch (level.empty() ? 0 : level.back()) {
        case '1': return {kMerchant};
        case '2': return {kFashion, kPocket};
        case '3': return {kCanned};
        case '5': return {kHoarding};
        default: return {};
    }
}

/// Seconds that things take on this machine.
struct Pace {
    double load = 1.5, load_spread = 1;
    double build = 4, build_spread = 2;
    double loot = 0.3;     // after the generator, until everything lies there and has its key
    double take_in = 0.2;  // host: then every thing gets its entity, a few in each frame
    double settle = 0.05;  // in the world, until the things of the level look as the host says
};

/// What the game keeps with a level: what has been sent off by tube, and the score.
struct Earned final : scene::Earnings {
    std::set<int> loot;
    int points = 0;
    run::Bill bill;  // what the score has to pay for, as it was asked last
    int waits_as = 0;  // Game::Waiting::number
    /// … and what is taken from it. The game takes its own price for the death that ends a run when nobody has counted it.
    int price(bool lost) const { return lost && bill.deaths == 0 ? 1 : bill.price(); }
};

struct Results {
    bool lost = false;
    run::Exit exit;
    std::shared_ptr<Earned> earned;  // of the level: what arrives while the results are loading is in it too
    float time = 0;                  // seconds
    bool alarm = false;              // one has rung in it
    bool died = false;      // … in this level
    bool taken = false;     // the scoreboard has given it out
    bool together = false;  // the mod has ended the level, because the host has
};

struct RunObject {
    scene::RunInfo info;
    std::map<std::pair<int, int>, Results> results;
};

/// Tells apart every run that anybody starts.
inline u64 next_run_id() {
    static u64 last = 0;
    return mix64(++last);
}

inline scene::RunInfo new_run(net::Random& random, bool campaign, bool paid = true) {
    scene::RunInfo r;
    r.id = next_run_id();
    r.campaign_run = campaign;
    r.seed = r.wanted_seed = int(random.next() & 0x7fffffff);
    r.mode = campaign ? "extref://footlong.base/FacilityGameMode/FGM_Campaign" : "extref://footlong.base/FacilityGameMode/FGM_FreePlay";
    r.loadout = r.wanted_loadout = campaign && paid ? "loadout-paid" : "loadout-free";
    if (campaign) {
        r.campaign = "extref://footlong.base/FCampaign_Main";
        scene::BiomeInfo bunker{.biome = "extref://footlong.base/FBiome_Bunker"};
        for (int i = 0; i < 6; i++) bunker.levels.push_back({"extref://footlong.base/FLevel_" + std::to_string(i + 1), int(random.next() & 0x7fffffff), false});
        r.biomes.push_back(std::move(bunker));
    } else {
        r.single = {"extref://footlong.base/FLevel_1", r.seed, false};
        r.wanted_level = r.single.level;
        r.vendo_at_start = true;
    }
    return r;
}

/// The run of this day, as the page of the daily run makes it: free play whose level and seed come from the makers' server.
inline scene::RunInfo new_daily(net::Random& random, i32 day) {
    scene::RunInfo r = new_run(random, false);
    r.mode = "extref://footlong.base/FacilityGameMode/FGM_Daily";
    r.loadout.clear();
    r.wanted_loadout.clear();
    r.vendo_at_start = false;
    r.day = day;
    return r;
}
inline bool is_daily(const scene::RunInfo& info) { return info.mode.ends_with("FGM_Daily"); }

class Game final : public scene::Port {
public:
    Game(int number, u64 seed) : number_(number), random_(seed) {
        for (const auto& [flag, name] : run::kPeople) {
            const std::string who(flag);
            flags[who] = who == kCanned ? random_.below(3) : 1 + random_.below(2);  // of the merchants everybody has heard
        }
        start_scene(kHub);
    }

    /// The headset is off, and later the game is started again: what stands in the files of this machine is all that there is. `core`: the new one.
    /// The roles in an evening change: who is behind which number. (Names and headsets belong to people, numbers to places in a session.)
    static inline std::array<int, 8> people = {0, 1, 2, 3, 4, 5, 6, 7};
    static rep::PeerId place_of_person(int person) { return rep::PeerId(std::find(people.begin(), people.end(), person) - people.begin()); }
    void sits_at(int number) {
        number_ = number;
        // What a host carries about nobody has looked at: from now on it is his where he may bring it, and lent everywhere else.
        for (const int thing : carried) things_are_his() ? void(belongings.insert(thing)) : void(belongings.erase(thing));
        belongings.insert(hub_things.begin(), hub_things.end());
        if (saved_things) belongings.insert(saved_things->begin(), saved_things->end());
        stands_at.reset();  // by now he has gone somewhere
    }
    void restart(scene::Core& fresh) {
        // What he was given in the first level of this run goes with everything else that he has on him there. (Unless the level has not begun yet, or it stands in his
        // save of the hub already, because he was just being taken home.)
        if (kind() == Kind::Facility && run && !loading_)
            for (const int thing : carried)
                if (const auto it = sets_from.find(thing); it != sets_from.end() && it->second == scene::run_key(run->info) && !hub_things.count(thing)) sets_taken.erase(it->second);
        // The hub writes down what he has on him whenever the game goes to the background.
        std::set<int> waits = kind() == Kind::Hub && !loading_ ? carried : hub_things;
        if (loading_ && load_.saved && load_.to == kHub && !between) waits = hub_things;
        core = &fresh;
        registry = nullptr;
        coming_back = loading_ = losing_ = back_ = false;
        left_because.clear();
        run.reset();
        between.reset();
        sent_off.clear();
        scored = points;
        died_for = paid_for;
        died_ = false;
        given_up = {};
        given_up_for = 0;
        waiting.clear();
        gives_up_ = false;
        wants_session = false;
        joined_run = plays_run = 0;
        hub_things = std::move(waits);
        if (saved) own_runs.insert(saved->info.id = next_run_id());  // another object
        scene.clear();
        start_scene(kStart);
    }

    // ---- set by the test
    scene::Core* core = nullptr;
    rep::Replicator* registry = nullptr;  // while there is a session
    Pace pace;
    bool never_builds = false;
    bool drops_next = false;            // the next transition is dropped without a word
    std::string lacks;                  // a reference id that this version of the game does not have
    std::string lacks_as;               // … and its name, if that is another one
    std::function<bool(const Pose&)> room = [](const Pose&) { return true; };
    double tube_busy_until = 0;  // an enemy comes out of the scene's own tube
    int reset_takes = 3;         // frames
    bool other_level = false;    // what the generator makes here is not what the host's makes
    bool differs = false;        // … and that has come out by itself (Party)
    bool never_ready = false;    // the other features do not get done with the scene
    bool stock_levels = false;   // the feature "run" is switched off: its generator asks nobody for how many a level is
    bool nobody_to_ask = false;  // the feature "scene" is
    bool coming_back = false;
    bool no_network = false;  // and his system says so
    bool hides_tube = false;  // it has none, or the mod does not find it
    bool deaf = false;        // nobody is revived
    std::string terminal;     // he stands on a grinder of the scene that leads there
    std::function<std::optional<Pose>(rep::PeerId)> sees_tube_over;  // another player, as he is seen here
    run::Difficulty settings;
    run::Rules rules;                  // that he has chosen for the games that he hosts
    std::map<std::string, int> flags;  // of the own save: 0 never met, 1 locked up in his level, 2 free
    bool shares_doors = false;         // the feature "world" works: a door that opens for somebody opens here too (Party::open_the_same_doors)
    std::set<int> near_him;            // he stands by these of run::kPeople
    std::function<Bytes(rep::PeerId)> hears_about = [this](rep::PeerId p) { return Bytes(heard_about[p]); };
    std::array<std::vector<u8>, size_t(rep::kMaxPeers)> heard_about;  // host: what each guest has said about himself last
    std::vector<u8> open_here;  // what the feature "map" says is open for all in the level that stands
    std::function<u64(rep::PeerId)> knows_headset = [](rep::PeerId p) { return u64(100 + people[p]); };  // host: by its number for good
    int cash = 1000;
    bool gives_sets = false;    // in the first level of a run: a thing that nobody has had before
    bool takes_sets = true;     // … at once. Else it lies in the start room until take_the_set()
    int session_of = 0;         // the machine that hosts the session in which he is
    i32 day_here = -1;          // DailyRunExtension.CurrentDailyRunDayIndex: the list at the results, and the mod's book of the days, go by it
    bool shows_nothing = false;  // no message comes up in front of him
    std::set<i32> days_had;      // the mod's book: he was let out into the level of this day, and not alone and without the mod
    std::set<i32> days_sent;     // … or his score of it has gone out
    std::set<i32> days_begun;    // … or he has begun a run of it himself, and was let out into it
    std::set<i32> days_ended;    // … or no further run of it brings him experience: its results have given it, or the server says that he has had his run

    // ---- what is
    std::string scene;
    u32 visit = 0;
    double real = 0, played = 0;  // seconds: of the clock on the wall, and of the game
    LevelState level = LevelState::None;
    u64 layout = 0;                   // what the generator has made
    int made_for = 1;                 // … for so many players
    std::map<std::string, int> told;  // of the merchants of this level, when the generator has asked
    std::map<std::string, double> freed;  // of those who were locked up in it, and when
    std::optional<RunObject> run;
    std::set<int> carried;                 // by the living player of this scene
    std::optional<std::set<int>> between;  // PlayerStateBetweenScenes
    std::set<int> hub_things;              // PlayerHubState
    std::set<int> belongings;              // things of the hub and of runs that let him bring them; the others are lent
    std::set<int> stash;
    std::set<int> sent_off;                // since this start of the game
    int xp = 0;
    int points = 0;                        // that have come to be experience
    int scored = 0;                        // … and all that he has ever made
    int died_for = 0;                      // what his deaths in levels cost, in the pieces of run::price_of, all together
    int paid_for = 0;                      // … and what of it was taken from points that have become his
    int given_up_for = 0;                  // the price of the deaths that went with `given_up`
    Earned given_up;                       // in a level of his own run, which he has left before its end, or on the way to the main menu: as alone
    /// The points that he had in a daily run when he came home out of it before its end. Nothing is given for them there; when he is back in that level they are in it again.
    struct Waiting {
        int number, points, price;
    };
    std::vector<Waiting> waiting;
    int times_waiting = 0;
    bool dead = false;
    bool custom_death = false;
    bool at_the_exit = false;
    Life life = Life::None;
    int deaths_told = 0;
    // of this level
    std::set<int> container;           // in the loot tube at the exit
    std::shared_ptr<Earned> earned;    // what counts. Null: the level has not come to that yet
    float time = 0;                    // that it is played
    bool alarm = false;                // one has rung in it, as this game knows it
    double container_leaves_at = -1;   // 0.. : on its way
    bool container_gone = false;       // there is only one
    bool passed_gate = false;          // the one before the exit to the hub
    std::set<int> gate_took;           // of all levels
    std::optional<Pose> return_point;  // own one, instead of the tube
    std::optional<Vec3> stands_at;     // since he has come out of a tube: nobody walks here
    bool knew_his_place = false;       // … when he came out

    // ---- what has happened
    std::vector<std::string> mistakes;
    std::vector<std::string> said, titles;
    std::vector<std::string> read_of_respawns;  // the word of each sentence about them
    std::string told_of_respawns;               // the last sentence
    std::string left_because;  // leave_session() was called
    std::set<std::string> stays_to_be_read;  // the reasons that were none of his doing
    std::vector<u64> paid;     // run ids
    mod::session::Leave left_how = mod::session::Leave::Own;
    std::optional<mod::Note> note_;  // in the file of the mod
    std::vector<u8> runs_kept;       // … too
    bool wants_session = false;      // open_session() was called
    u64 plays_run = 0, joined_run = 0;
    int settled = 0, copies = 0, sets = 0;
    std::optional<int> set_lies_there;
    std::map<int, u64> sets_from;    // run_key() of the run in which he was given this thing
    std::set<u64> sets_taken;        // the runs of which he has it
    std::set<std::string> friends;   // who is in the session with him: for the note
    struct TubeUse {
        u32 visit;
        Pose exit;
        bool own;
        double at;
        bool first;  // on this visit
    };
    std::vector<TubeUse> tubes;
    struct Loss {
        std::set<int> things;
        std::string to;
        bool allowed;  // the run was lost, or the game has asked him before, or the host for all
    };
    std::vector<Loss> losses;
    std::set<std::pair<u64, int>> played_levels, results_seen;  // run and stage
    struct Entry {
        u64 run;
        int stage;
        int cash;
        bool costs;
    };
    std::vector<Entry> entries;  // into levels
    int lost_runs = 0, ended_levels = 0;
    std::vector<i32> marked;  // the makers' server has heard that he has had his run of this day
    std::vector<u64> without_experience;  // each time that he was let out into a daily run which brings him none
    std::vector<u64> experience_from;     // each time that the results of a daily run have given it to him
    struct Reading {
        double up, done = -1;  // when it came up before his eyes, and when he had had the time for it
        std::string where;
    };
    std::vector<Reading> read_that_it_costs, read_that_it_brings_nothing, read_that_it_is_lost;
    run::Ended knew_at_the_end;  // what he had heard of it when his results of a level were reckoned
    u64 saved_run = 0;               // the last one
    std::optional<RunObject> saved;  // the game goes on with it when he comes back from the main menu
    std::optional<std::set<int>> saved_things;
    std::set<u64> own_runs;  // that he has begun himself
    int hands_opened = 0, cards_left = 0, laid_down = 0, looks = 0;
    // of who watches
    double haunted_at = -1, carried_until = -1;
    u32 put_down_in = 0;  // the visit
    struct Carry {
        double at;
        Vec3 from, to;
    };
    std::vector<Carry> carries;
    bool in_the_air = false, by_stick = false, menu_is_open = false, presses_next = false;
    std::function<std::optional<Friend>(rep::PeerId)> shows_friend;  // another player, as he is seen here
    std::function<bool(Vec3, Vec3)> in_sight = [](Vec3, Vec3) { return true; };
    std::function<std::optional<Pose>(Vec3, Vec3)> finds_place = [](Vec3 feet, Vec3) { return Pose{feet + Vec3{1.5f, 0, 0}, {}}; };
    int dropped = 0, slow_downs = 0, scenes_seen = 0, revivals = 0;
    int times_spawned = 0;  // into the level of this visit
    double spawned_at = 0;
    std::map<std::string, int> counted;  // events about one's own save
    int asked_too_early = 0;             // for somebody's flag, between two scenes
    struct Freeing {
        u32 run;  // run::Been::Run::number. 0: the mod has slept
        int who;
    };
    std::vector<Freeing> freeings;  // on this machine, whoever has opened the door
    std::map<std::string, int> stores;  // of the hub that was loaded last: what the save said when they asked, which is only then

    // ---- actions of the player and of the game itself

    bool in_control() const {
        return !loading_ && !in_tube_ && !grinding_ && !dead && !resetting_ && !sunk_ && !core->dark() && (level == LevelState::None || level == LevelState::Playing);
    }
    /// Everybody who is locked up here. The level that stands stays as it was built.
    void free_the_merchants() {
        for (const auto& [who, value] : told)
            if (value == 1) open_the_cell(who);
    }
    /// TrappedNPC.SetFree, whatever has brought it about.
    void open_the_cell(const std::string& who) {
        if (told[who] != 1) return mistake("nobody is locked up there");
        if (freed.count(who)) return;
        if (!nobody_to_ask) core->is_free(who);
        freed[who] = real;
        freeings.push_back({nobody_to_ask ? 0 : core->freed().run, run::person_of(who)});
        is_found(who);
    }
    /// Before the exit to the hub, in all levels but the third and the last.
    bool has_gate() const { return kind() == Kind::Facility && run && run->info.campaign_run && run->info.stage.stage != 2 && run->info.stage.stage < 5; }
    bool loading() const { return loading_; }
    bool grinding() const { return grinding_; }
    bool in_tube() const { return in_tube_; }
    bool sunk() const { return sunk_; }

    /// The game's own call of FLSceneManager.SceneTransitionAsync, whoever it comes from. `asked`: he has said that he does
    /// not mind to lose what he carries.
    bool transition(const std::string& to, Keep keep, bool health, bool asked = false) {
        if (!core->on_travel(to, keep, health)) return false;
        if (loading_) {
            dropped++;
            return false;
        }
        if (drops_next) {
            drops_next = false;
            dropped++;
            return false;
        }
        if (level == LevelState::Building && !never_builds) mistake("a transition in the middle of the generation");
        loading_ = true;
        taken_there_ = core->calling();
        gives_up_ = kind() == Kind::Facility && level != LevelState::Finished && (to == kStart || own_level_);
        const double seconds = pace.load + pace.load_spread * random_.unit();
        const scene::WorldInfo* world = core->destination();
        load_ = {to, keep, health, real + seconds, real + seconds * 0.9, false, losing_ || asked || (taken_there_ && world && world->broken_off()), !world || world->things, things_are_his()};
        return true;
    }
    /// A lever that leads somewhere, with the grinder of the terminal.
    void pull_lever(const std::string& to, Keep keep, bool starts_run = false) {
        if (!core->on_terminal()) return;
        grind_with([this, to, keep, starts_run] {
            if (starts_run) begin_run(*wanted_run_);
            transition(to, keep, true);
        });
    }
    /// One that the mod has not noticed.
    void grind_past_the_mod(const std::string& to) {
        grind_with([this, to] { transition(to, Keep::Nothing, false); });
    }
    void start_run(const scene::RunInfo& info) {
        wanted_run_ = info;
        if (is_daily(info) && kind() == Kind::Hub) day_here = info.day;  // the page writes it down as soon as he pulls, whether he may or not
        if (!core->on_panel(is_daily(info) ? info.day : run::kNoDay)) return;
        pull_lever(kFacility, info.campaign_run ? Keep::Player : Keep::Nothing, true);
    }
    void pull_exit(const run::Exit& exit) {
        if (!core->on_exit_lever(exit)) return;
        grind_with([this, exit] {
            if (core->on_exit_entered(exit)) stock_end(false, exit);
        });
    }
    void press_menu(const std::string& to) { transition(to, Keep::Nothing, false, true); }
    /// In the main menu, where there is no session: into the hub, or on with the run that he has saved.
    void continue_game() {
        run = std::exchange(saved, std::nullopt);
        if (!run) return void(transition(kHub, Keep::Nothing, false));
        copies += core->takes_out_a_common_run();
        between = std::exchange(saved_things, std::nullopt);
        transition(kFacility, Keep::Last, true);
    }
    enum class Button { Continue, ExitToHub, Restart };
    void press(Button button) {
        if (!core->on_scoreboard_button(false) || loading_) return;
        const Results& r = run->results.at(on_the_board_);
        if (button == Button::Restart) {
            if (is_daily(run->info)) return;  // it has no such button
            scene::RunInfo again = run->info;
            again.id = next_run_id();
            again.stage = {};
            for (auto& biome : again.biomes)
                for (auto& l : biome.levels) l.seed = int(random_.next() & 0x7fffffff), l.played = false;
            again.single.played = false;
            begin_run(again);
            between.reset();
            transition(kFacility, Keep::Nothing, false);
        } else if (button == Button::ExitToHub || r.lost) {
            transition(kHub, Keep::Last, true);
        } else if (r.exit.to_hub) {
            transition(kHub, run->info.campaign_run ? Keep::Last : Keep::Nothing, false);
        } else {
            run->info.stage = r.exit.stage;
            transition(kFacility, Keep::Last, true);
        }
    }
    void die() {
        if (dead || loading_ || in_tube_ || grinding_) return;
        dead = died_ = true;
        faded_at_ = played + 0.75;
        faded_ = false;
    }
    /// He strikes somebody down.
    void scores(int more) {
        if (level != LevelState::Playing) return;
        earned->points += more;
        scored += more;
    }
    void crush_capsule(float speed, float duration) {
        if (core->on_slow_motion(speed, duration, 0.25f, 0.25f)) add_slow(speed, duration, 0);
    }
    /// An alarm orders an enemy out of the scene's own tube: it comes when nobody is in there, and that takes two seconds.
    void order_an_enemy() { enemies_ordered_++; }
    bool enemy_in_tube() const { return real < tube_busy_until || played < enemy_until_; }
    int enemies_ordered() const { return enemies_ordered_; }
    /// Into the loot tube of the level.
    void put_into_tube(int thing) {
        if (level == LevelState::Playing && !container_gone && container_leaves_at < 0 && carried.erase(thing)) container.insert(thing);
    }
    void pull_tube_lever() {
        if (container_leaves_at < 0 && !container.empty()) container_leaves_at = played + 3;
    }
    /// To the hub it goes through the gate, which takes what he has on him.
    void walk_to_exit(bool to_hub = false) {
        if (to_hub && has_gate() && !passed_gate) take_everything();
        at_the_exit = true;
    }
    void quit_from_scoreboard() {
        if (!core->on_scoreboard_button(true) || loading_) return;
        const Results& r = run->results.at(on_the_board_);
        if (run->info.campaign_run && !r.lost && !r.exit.to_hub) {
            run->info.stage = r.exit.stage;
            if (core->saves_run()) {
                saved_run = run->info.id;
                saved = run;
                saved_things = std::exchange(between, std::nullopt);
                if (!stock_levels && !nobody_to_ask) core->run_was_saved();
            }
        }
        transition(kStart, Keep::Nothing, false, own_runs.count(run->info.id) > 0);  // whoever is alone gets what the game does
    }
    void pick_up(int thing) {
        carried.insert(thing);
        if (things_are_his()) belongings.insert(thing);
        something_new();
    }
    void take_the_set() {
        if (!set_lies_there || !in_control()) return;
        sets_taken.insert(sets_from.at(*set_lies_there));
        pick_up(*std::exchange(set_lies_there, std::nullopt));
    }
    /// A case that is ejected, what falls out of a crate, the gun of an enemy: for one frame it has no entity.
    void something_new() { newborn_ = true; }
    void start_scene_for_test(const std::string& ref) { start_scene(ref); }
    /// The headset does what the game does by itself when somebody dies in the hub: no funnel.
    void raw_reload() {
        loading_ = false;
        start_scene(scene);
    }

    /// One frame of the game, after the mod has had its turn.
    void tick(double seconds) {
        newborn_ = false;
        real += seconds;
        const double dt = seconds * speed();
        played += dt;
        std::erase_if(slow_, [&](const Slow& s) { return real >= s.start + s.duration; });
        if (resetting_ > 0 && --resetting_ == 1) {
            dead = sunk_ = false;
            if (return_point) stands_at = return_point->p;
        }
        if (in_tube_ || loading_ || grinding_) back_ = false;  // or he goes away with the others at once
        if (back_ && !core->dark()) mistake("he sees that he is put on his feet");
        if (container_leaves_at >= 0 && played >= container_leaves_at) {
            earned->loot.insert(container.begin(), container.end());
            sent_off.insert(container.begin(), container.end());
            container.clear();
            container_leaves_at = -1;
            container_gone = true;
        }
        if (grinding_ && played >= grind_until_) {
            grinding_ = false;
            sunk_ = true;
            if (auto then = std::exchange(after_grinder_, nullptr)) then();
        }
        if (in_tube_ && played >= tube_until_) in_tube_ = false;
        if (enemies_ordered_ > 0 && !enemy_in_tube() && !(in_tube_ && !tubes.back().own) && !core->tube_is_promised()) {
            enemies_ordered_--;
            enemy_until_ = played + 2;
        }
        if (!faded_ && played >= faded_at_) {  // whatever has happened to him since
            faded_ = true;
            if (!loading_) death_handling();
        }
        look_at_the_day();
        if (loading_) {
            if (!load_.saved && real >= load_.save_at) leave_scene();
            if (real >= load_.done_at) {
                loading_ = false;
                start_scene(load_.to);
            }
            return;
        }
        if (kind() == Kind::Facility && !earned) earned = std::make_shared<Earned>();
        if (dead && core->death().dead && std::exchange(died_, false)) died_for += core->death().number, died_here_ += core->death().number;
        if (earned) earned->bill = core->bill();
        own_level_ |= core->saves_run();
        if (level == LevelState::Building) build(dt);
        if (level == LevelState::Playing) time += float(dt);
        if (level != LevelState::Built) return;
        if (std::exchange(spawning_, false)) {
            level = LevelState::Playing;
            played_levels.insert({run->info.id, run->info.stage.stage});
        } else if (!core->holds_spawn())
            spawn_into_level();
    }

    float speed() const {
        float lowest = 1;
        for (const Slow& s : slow_)
            if (real >= s.start) lowest = std::min(lowest, s.speed);
        return lowest;
    }
    /// The player sees nothing.
    bool dark() const { return loading_ || in_tube_ || sunk_ || dead || core->dark(); }

    /// The bodies feature, as far as this one needs it: an entity per player with his life.
    void write_player() {
        if (!registry || registry->phase(registry->self()) != rep::PeerPhase::InWorld || !registry->in_world()) return;
        const u8 value[] = {u8(life), u8(deaths_told)}, place[] = {u8(at_the_exit)};
        const rep::FieldValue state[] = {{coop::game::player_state::kLife, value}, {coop::game::player_state::kPowers, place}};
        const rep::Entity* mine = player_entity(registry->self());
        if (!mine)
            registry->spawn(coop::game::kPlayer, {}, state);
        else if (mine->state(coop::game::player_state::kLife)[0] != value[0] || mine->state(coop::game::player_state::kLife)[1] != value[1] || mine->state(coop::game::player_state::kPowers)[0] != place[0])
            registry->set_state(mine->id, state);
    }

    // ---- scene::Port: those who can be locked up in a level

    /// The old scene is gone, and the next has not begun.
    bool between_scenes() const { return loading_ && load_.saved; }
    std::optional<run::Values> own_people() override {
        if (between_scenes()) return std::nullopt;
        run::Values all{};
        for (size_t i = 0; i < all.size(); i++) all[i] = u8(flags[std::string(run::kPeople[i].flag)]);
        return all;
    }
    Found found(int who) override {
        if (between_scenes()) return asked_too_early++, Found::NotNow;
        const std::string flag(run::kPeople[size_t(who)].flag);
        if (flags[flag] >= 2) return Found::HadHim;
        is_found(flag);
        return Found::New;
    }
    bool stands_by(int who) override { return near_him.count(who) > 0; }
    Bytes told_by(rep::PeerId peer) override { return hears_about(peer); }
    const std::vector<u8>* kept() override { return &runs_kept; }
    void keep(std::vector<u8> runs) override { runs_kept = std::move(runs); }

    // ---- scene::Port: a run that goes on another day

    bool can_be_saved(const scene::RunInfo& info) override { return info.campaign_run; }
    std::string place_of(const scene::RunInfo& info) override { return info.level() ? info.level()->level.substr(info.level()->level.rfind('/') + 1) : ""; }
    bool keep_in_the_hub() override {
        if (kind() == Kind::Hub || kind() == Kind::Start) mistake("something else than the hub writes its save there");
        std::set<int> has;
        if (between) has = *between;
        else if (kind() == Kind::Facility && level != LevelState::Building && level != LevelState::Built && !dead) has = carried;
        else return false;
        for (const int thing : has)
            if (!belongings.count(thing)) mistake(testing::format("thing %d is lent, and stands in his save", thing));
        if (!hub_things.empty() && hub_things != has) mistake("what waits for him in the hub is written over");
        hub_things = has;
        return true;
    }
    void take_out_of_the_hub() override { hub_things.clear(); }
    void settle_saves() override { settled++; }
    void open_session() override { wants_session = true; }
    const mod::Note* noted() override { return note_ ? &*note_ : nullptr; }
    /// As the mod does it.
    void note(mod::Note n) override {
        n.names.clear();
        n.about.clear();
        n.shapes.clear();
        const auto add = [&](const std::string& name, std::string about, letters::Shapes shapes = letters::Shapes::Unsaid) { n.names.push_back(name), n.about.push_back(std::move(about)), n.shapes.push_back(shapes); };
        if (n.hosted) {
            for (const std::string& name : friends) {
                const Bytes word = hears_about(place_of_person(name.back() - '0'));
                add(name, {word.begin(), word.end()});
            }
        } else if (registry && registry->self() != rep::kHost) {
            add("Player " + std::to_string(people[size_t(session_of)]), {});
            n.addresses = {{u32(people[size_t(session_of)] + 1), 1}};
        }
        if (note_ && note_->run == n.run && note_->hosted == n.hosted) {
            for (size_t i = 0; i < note_->names.size(); i++)
                if (std::find(n.names.begin(), n.names.end(), note_->names[i]) == n.names.end() && (n.hosted || n.names.empty())) add(note_->names[i], note_->about[i], note_->called(i).shapes);
            if (n.addresses.empty()) n.addresses = note_->addresses;
        }
        note_ = std::move(n);
    }
    void forget_run(u64 key) override {
        if (note_ && note_->run == key) note_.reset();
    }
    void plays(u64 key) override { plays_run = key; }
    u64 joined_for() override { return joined_run; }

    // ---- scene::Port

    scene::Seen look() override {
        scene::Seen s;
        s.scene = scene;
        s.visit = visit;
        s.loading = loading_;
        s.level = level;
        s.progress = progress_;
        s.built = !never_ready && real >= scene_at_ + 0.05 && (level == LevelState::None ? kind() != Kind::Facility : level != LevelState::Building && real >= built_at_ + pace.loot);
        s.built = s.built && announced();
        if (!registry || registry->phase(registry->self()) != rep::PeerPhase::InWorld) in_world_at_ = real;
        s.settled = real >= in_world_at_ + pace.settle;
        s.other_level = (other_level || differs) && s.settled && kind() == Kind::Facility;
        s.settled &= !s.other_level;
        s.dead = dead;
        s.resetting = resetting_ > 0;
        s.loot_tube = container_leaves_at >= 0 ? scene::LootTube::Leaving : container.empty() ? scene::LootTube::None : scene::LootTube::Loaded;
        s.gate_ahead = has_gate() && !passed_gate;
        s.grinding = grinding_;
        s.in_tube = in_tube_;
        s.speed = speed();
        return s;
    }
    bool travel(std::string_view to, Keep keep, bool health) override { return transition(std::string(to), keep, health); }
    void grind() override {
        if (dead) mistake("a grinder for a dead player");
        if (loading_ || grinding_) mistake("a second show");
        if (kind() == Kind::Scoreboard) mistake("a grinder on the scoreboard");
        if (terminal.empty()) return grind_with(nullptr);
        grind_with([this, to = std::exchange(terminal, {})] { transition(to, Keep::Nothing, false); });
    }
    void enter_tube(const run::Place* place) override {
        if (loading_) return mistake("a tube while loading");
        if (dead || resetting_) mistake("a dead player in a tube");
        if (level == LevelState::Building || level == LevelState::Built) mistake("a tube in a level that he is not in");
        tube(place);
    }
    bool tube_busy() override { return enemy_in_tube(); }
    void put_down(const Pose& feet) override {
        if (in_tube_ || loading_ || resetting_) mistake("he is put somewhere out of a machine");
        if (played - tube_until_ > 0.2 && !core->dark()) mistake("he sees that he is put somewhere else");
        put_down_in = visit;
        stands_at = feet.p;
    }
    void set_return_point(const Pose& feet) override {
        if (in_tube_) mistake("a return point that the tube will write over");
        return_point = feet;
    }
    std::optional<Pose> own_tube() override {
        if (hides_tube || kind() == Kind::Scoreboard || kind() == Kind::Start || kind() == Kind::None) return std::nullopt;
        return Pose{{0, 2.5f, 0}, {}};
    }
    bool room_for_tube(const Pose& exit, const Pose&) override { return room(exit); }
    std::optional<Vec3> room_to_stand(Vec3 near_here, const Pose&) override { return near_here; }
    bool things_are_his() override {
        return kind() == Kind::Hub || ((kind() == Kind::Facility || kind() == Kind::Scoreboard) && run && lets_bring_things(run->info));
    }
    bool lets_bring_things(const scene::RunInfo& info) override { return info.campaign_run; }

    std::optional<scene::RunInfo> read_run() override {
        if (!run) return std::nullopt;
        scene::RunInfo info = run->info;
        info.players = 1;  // the game's own run knows nothing of others
        info.day = is_daily(info) ? day_here : scene::RunInfo::kNoDay;
        const std::vector<std::string> merchants = info.level() ? merchants_of(info.level()->level) : std::vector<std::string>();
        if (!merchants.empty()) info.flags.clear();  // a level with a real name, in the lab, brings its own
        // Whoever stands in a cell here was locked up when it was built. (Without him nobody can say more than the save.)
        for (const std::string& who : merchants) info.flags.push_back({who, noted_.count(who) ? noted_[who] : told.count(who) && told[who] == 1 && level != LevelState::Building ? 1 : flags[who]});
        return info;
    }
    u64 run_id() override { return run ? run->info.id : 0; }
    std::optional<scene::LevelResult> read_result() override {
        if (!run) return std::nullopt;
        const auto r = run->results.find(place());
        if (r == run->results.end()) return std::nullopt;
        return scene::LevelResult{r->second.lost, r->second.exit, r->second.time, r->second.alarm};
    }
    std::vector<u8> explored() override { return open_here; }
    std::string missing(const scene::WorldInfo& info) override {
        if (lacks.empty()) return {};
        if (info.scene == lacks) return lacks_as.empty() ? lacks : lacks_as;
        if (info.run && info.run->level() && info.run->level()->level == lacks) return lacks;
        return {};
    }
    void build_run(const scene::RunInfo& info) override {
        // (One that he has gone on with by himself is given up for the host's.)
        if (run && run->info.id == info.id && !core->saves_run()) mistake("the run was made again, its results are gone");
        run = RunObject{info, {}};
        if (info.day != scene::RunInfo::kNoDay) day_here = info.day;
    }
    void set_stage(run::Stage stage) override {
        if (!run) return mistake("a stage without a run");
        run->info.stage = stage;
    }
    void clear_run() override {
        if (kind() == Kind::Facility || kind() == Kind::Scoreboard) mistake("the run was taken away from a scene that reads it");
        run.reset();
    }
    bool set_untouched() override { return set_lies_there.has_value(); }
    void send_off_loot() override {
        if (container.empty()) mistake("an empty container was sent off");
        pull_tube_lever();
    }
    void pass_gate() override {
        if (passed_gate) mistake("twice through the gate");
        take_everything();
    }
    std::shared_ptr<scene::Earnings> earnings(const run::LevelId&) override {
        if (kind() != Kind::Facility) mistake("nobody can earn anything here");
        if (earned) earned->bill = core->bill(), earned->only_for_results = is_daily(run->info);
        return earned;
    }
    bool give_back(scene::Earnings& what) override {
        if (kind() != Kind::Facility) mistake("a level goes on where none is");
        if (!earned) return false;
        *earned = static_cast<Earned&>(what);
        const int number = std::exchange(earned->waits_as, 0);
        std::erase_if(waiting, [&](const Waiting& one) { return one.number == number; });
        return true;
    }
    Paid pay_out(scene::Earnings& what) override {
        if (between_scenes()) return Paid::NotNow;
        auto& all = static_cast<Earned&>(what);
        const auto loot = std::exchange(all.loot, {});
        if (all.only_for_results) {
            waiting.push_back({all.waits_as = ++times_waiting, all.points, all.price(false)});
        } else {
            points += all.points;
            paid_for += all.price(false);
        }
        return into_the_stash(loot) ? Paid::Loot : Paid::Points;
    }
    void set_time(float seconds) override {
        if (level != LevelState::Playing && level != LevelState::Finished) mistake("the time of a level that is not played");
        time = seconds;
    }
    void set_alarm() override {
        if (level != LevelState::Playing && level != LevelState::Finished) mistake("the alarm of a level that is not played");
        alarm = true;
    }
    void finish_level(const run::Exit& exit) override {
        if (dead) mistake("the level was finished with a dead player");
        if (!container.empty()) mistake("the level was finished with something in the loot tube");
        // Who came when it was over already may keep his things.
        if (exit.to_hub && has_gate() && !passed_gate && real - spawned_at > 8) mistake("past the gate");
        stock_end(false, exit);
    }
    void lose_level() override { stock_end(true, {}); }
    bool levels_grow() const override { return !stock_levels; }
    i32 loadout_price(const scene::RunInfo& info) override { return info.loadout == "loadout-paid" ? 100 : 0; }
    i32 money() override { return cash; }
    void pay(i32 amount) override {
        cash -= amount;
        paid.push_back(run ? run->info.id : 0);
    }
    void revive() override {
        if (loading_) mistake("revived while loading");
        if (in_tube_ || grinding_) mistake("revived out of a machine");
        revivals++;
        if (resetting_ == 0 && !deaf) resetting_ = reset_takes;
        back_ = dead && !deaf;
    }
    void drop_everything() override { hands_opened++; }
    void lay_down(int deaths) override {
        if (dead || in_tube_ || loading_ || resetting_) mistake("laid down out of something");
        if (level != LevelState::Playing) mistake("laid down in a level that is not played");
        const bool came_out = std::any_of(tubes.begin(), tubes.end(), [&](const TubeUse& u) { return u.visit == visit; });
        if (!came_out && (put_down_in != visit || !return_point)) mistake("laid down where nobody can stand");
        dead = true;
        laid_down++;
        life = Life::Dead;
        deaths_told = deaths;
        hands_opened++;
    }
    void leave_cards() override { cards_left++; }

    // ---- scene::Port: watching
    std::optional<Haunt> haunt() override {
        if (!dead || loading_ || in_tube_) mistake("somebody walks about who may not");
        haunted_at = real;
        Haunt me{.feet = stands_at.value_or(Vec3{}), .eyes = {}, .yaw = 0, .on_his_feet = !in_the_air, .teleports = by_stick, .in_menu = menu_is_open, .next = std::exchange(presses_next, false), .is_carried = real < carried_until};
        me.eyes = me.feet + Vec3{0, 1.6f, 0};
        return me;
    }
    std::optional<Friend> friend_of(rep::PeerId peer) override { return shows_friend ? shows_friend(peer) : std::nullopt; }
    bool sees(Vec3 from, Vec3 to) override {
        looks++;
        return in_sight(from, to);
    }
    std::optional<Pose> room_beside(Vec3 feet, Vec3 eyes, float) override { return finds_place(feet, eyes); }
    void carry(const Pose& feet) override {
        if (real < carried_until) mistake("carried while he is carried");
        carried_until = real + 0.2;
        carries.push_back({real, stands_at.value_or(Vec3{}), feet.p});
        stands_at = feet.p;
        in_the_air = false;
    }
    void keep_dead(bool on) override { custom_death = on; }
    void set_life(Life now, int often) override {
        deaths_told = often;
        if (now == Life::Arriving && life == Life::Alive && told_in_ == visit) mistake("the others see him before he comes out of the tube");
        life = now;
        told_in_ = visit;
    }
    run::Difficulty own_difficulty() override { return settings; }
    run::Rules own_rules() const override { return rules; }
    void slow_down(float speed, float duration, float, float, float delay) override { add_slow(speed, duration, delay); }
    Life life_of(rep::PeerId peer) override {
        const rep::Entity* e = registry ? player_entity(peer) : nullptr;
        return e ? Life(e->state(coop::game::player_state::kLife)[0]) : Life::None;
    }
    int deaths_of(rep::PeerId peer) override {
        const rep::Entity* e = registry ? player_entity(peer) : nullptr;
        return e ? e->state(coop::game::player_state::kLife)[1] : 0;
    }
    u64 lasting_id(rep::PeerId peer) override { return knows_headset(peer); }
    std::optional<Pose> tube_over(rep::PeerId peer) override { return sees_tube_over ? sees_tube_over(peer) : std::nullopt; }
    std::optional<Pose> tube_at(const Pose& exit, bool beside) override { return beside ? own_tube() : std::optional(exit); }
    bool at_exit(rep::PeerId peer) override {
        if (peer == registry->self()) return at_the_exit;
        const rep::Entity* e = player_entity(peer);
        return e && e->state(coop::game::player_state::kPowers)[0] != 0;
    }
    std::map<rep::PeerId, letters::Name> called;  // else he is "Player" and his number
    letters::Name name_of(rep::PeerId peer) override { return called.contains(peer) ? called[peer] : letters::Name{"Player " + std::to_string(people[peer])}; }
    void say(std::string_view title, std::string_view text) override {
        read(text);
        if (title.starts_with("Respawns: ")) {
            told_of_respawns = text;
            return void(read_of_respawns.emplace_back(title.substr(10)));
        }
        said.emplace_back(text);
        titles.emplace_back(title);
    }
    /// As the panel does it: it comes up when he sees, and is up again when it has gone with its scene, or when something else was to be read in between.
    bool has_read(std::string_view, std::string_view text, bool briefly) override {
        read(text);
        const bool of_a_loss = text.ends_with("What you carried is lost.");  // that keeps nobody waiting
        std::vector<Reading>& all = of_a_loss ? read_that_it_is_lost : briefly ? read_that_it_brings_nothing : read_that_it_costs;
        const bool sees = !dark() && !grinding_ && !shows_nothing;
        const double since = real - std::exchange(asked_at_, real);
        if (since > 1 || asked_for_ != text) reads_ = false;
        if (of_a_loss && (since > 1 || asked_for_ != text)) said.emplace_back(text);
        asked_for_ = text;
        // (When the session was gone in between he can have pulled a lever himself.)
        if (reads_ && since < 0.1 && (grinding_ || loading_) && !of_a_loss) mistake("somebody takes him before he has read it");
        reads_ &= sees;
        bool nothing = false;
        bool& knows = of_a_loss ? nothing : briefly ? knows_that_it_brings_nothing_ : knows_what_it_costs_;
        knows |= dead;  // he may have died over it more than once, and nobody waits for him for ever
        if (!sees) return false;
        if (!std::exchange(reads_, true)) all.push_back({.up = real, .where = scene});
        Reading& last = all.back();
        if (real - last.up < (briefly ? panel::Toasts::kUp : panel::Toasts::kRead)) return false;
        last.done = real;
        reads_ = false;
        return knows = true;
    }
    bool day_counts(i32 day) override { return !days_had.count(day) && !had_day(day); }
    bool had_day(i32 day) override { return !day_pays(day, true); }
    bool day_pays(i32 day, bool of_another) const { return !days_ended.count(day) && !(of_another && (days_begun.count(day) || days_sent.count(day))); }
    void leave_session(std::string_view why, bool his_doing, mod::session::Leave how) override {
        read(why);
        left_how = how;
        if (!his_doing) {
            stays_to_be_read.emplace(why);
            using namespace panel;
            if (wrap(why.substr(0, why.rfind(" (")), kRoom, kTitleFont, kMostTitleLines).ends_with("…")) mistake("cut in the panel: " + std::string(why));
        }
        if (!left_because.empty()) mistake("he leaves twice");
        left_because = why;
        coming_back = false;
        if (why.empty()) mistake("a refusal without a word");
    }
    bool may_come_back() const override { return coming_back; }
    bool offline() const override { return no_network; }

    Kind kind() const { return scene::kind_of(scene); }

private:
    struct Slow {
        float speed;
        double start, duration;
    };
    struct Load {
        std::string to;
        Keep keep = Keep::Nothing;
        bool health = false;
        double done_at = 0, save_at = 0;
        bool saved = false;
        bool may_lose = false;  // what is his own
        bool things = false;    // the host takes his along
        bool from_own = false;
    };

    /// What stands in brackets at the end may be cut.
    void read(std::string_view text) {
        if (panel::width(text.substr(0, text.rfind(" (")), 1) > panel::Toasts::kTextRoom) mistake("nobody can read this to its end: " + std::string(text));
    }
    void mistake(std::string what) { mistakes.push_back(testing::format("game %d at %.2f in %s: ", number_, real, scene.c_str()) + what); }
    std::pair<int, int> place() const { return {run->info.stage.biome, run->info.stage.stage}; }

    const rep::Entity* player_entity(rep::PeerId peer) {
        const rep::Entity* found = nullptr;
        registry->each(coop::game::kPlayer, [&](rep::Entity& e) {
            if (e.owner == peer) found = &e;
        });
        return found;
    }

    /// items::announced(), and only the host is asked. It begins when the scene is finished and its world is open.
    bool announced() {
        if (!registry || registry->self() != rep::kHost) {
            taken_in_ = {};
            return true;
        }
        if (std::exchange(taken_in_, {visit, registry->world()}) != std::pair(visit, registry->world())) taken_in_at_ = real + pace.take_in;
        return registry->world() != 0 && real >= taken_in_at_ && !newborn_;
    }

    void add_slow(float speed, float duration, float delay) {
        slow_downs++;
        slow_.push_back({speed, real + delay, duration});
    }

    void is_found(const std::string& who) {
        if (flags[who] >= 2) return;
        flags[who] = 2;
        counted[who]++;
    }

    /// The mod's book of the days (mod/scores_android.cpp): he has had it as soon as he stands in the level, unless he only passes. For a guest it is the only one who
    /// knows, so he has to have read it before.
    void look_at_the_day() {
        if (kind() != Kind::Facility || level != LevelState::Playing || in_tube_ || std::exchange(looked_at_day_in_, visit) == visit) return;
        if (!is_daily(run->info) || nobody_to_ask || core->only_passes()) return;
        const u64 number = core->level_here().run;  // also when the connection is gone. 0: he has begun it alone
        // (In a run that he has begun himself he can be somebody's guest by now, and wait for that one's results to be over. Nobody has taken him along into it.)
        const bool own = own_runs.count(run->info.id) > 0, guest = registry && registry->self() != rep::kHost && !own, again = !day_pays(day_here, !own);
        if (guest && day_counts(day_here) && !shows_nothing && !knows_what_it_costs_) mistake("he has had his run of today, and nobody has told him before");
        if (guest && again && !shows_nothing && !knows_that_it_brings_nothing_ && told_of_none_for_ != number) mistake("this run brings him no experience, and nobody has told him before");
        if (again) without_experience.push_back(number);
        if (again && !own) told_of_none_for_ = number;  // (of one that he has begun himself since then nobody had to tell him)
        no_experience_in_ = again ? visit : 0;
        if (!own) knows_what_it_costs_ = knows_that_it_brings_nothing_ = false;  // (what he has read about somebody else's run he still knows after one of his own)
        if (own) days_begun.insert(day_here);
        if (registry) days_had.insert(day_here);
    }

    void begin_run(const scene::RunInfo& info) {
        run = RunObject{info, {}};
        own_runs.insert(info.id);
        if (!is_daily(info)) return;
        if (std::count(marked.begin(), marked.end(), day_here)) days_ended.insert(day_here);  // (the server says so, and he can only because he is not alone)
        marked.push_back(day_here);
    }

    /// The results give him the experience of a daily run, once for a day.
    void pay_for_the_day() {
        if (!is_daily(run->info) || nobody_to_ask || no_experience_in_ == visit) return;
        if (!day_pays(day_here, !own_runs.count(run->info.id))) return;
        experience_from.push_back(core->level_here().run);
        if (days_had.count(day_here)) days_ended.insert(day_here);
    }

    void grind_with(std::function<void()> then) {
        grinding_ = true;
        grind_until_ = played + 1;
        after_grinder_ = std::move(then);
    }

    void tube(const run::Place* place) {
        if (in_tube_) mistake("two tubes at once");
        in_tube_ = true;
        sunk_ = false;
        return_point.reset();
        tube_until_ = played + 0.8;
        const bool own = place && !place->shared;
        const bool first = std::none_of(tubes.begin(), tubes.end(), [&](const TubeUse& u) { return u.visit == visit; });
        tubes.push_back({visit, own ? place->exit : Pose{{0, 2.5f, 0}, {}}, own, real, first});
        stands_at = tubes.back().exit.p - Vec3{0, 2.5f, 0};
        knew_his_place = registry && scene::find_place(core->places(), registry->self());
    }

    bool into_the_stash(const std::set<int>& things) {
        for (const int thing : things)
            if (!stash.insert(thing).second) mistake(testing::format("thing %d comes into his stash twice", thing));
        return !things.empty();
    }

    void take_everything() {
        passed_gate = true;
        gate_took.insert(carried.begin(), carried.end());
        carried.clear();
    }

    /// The game puts the player into one of its own tubes.
    void stock_tube() {
        switch (core->on_tube()) {
            case scene::Arrival::Tube::Stock: tube(nullptr); break;
            case scene::Arrival::Tube::Mine: tube(&core->tube_place()); break;
            case scene::Arrival::Tube::Wait: break;
            case scene::Arrival::Tube::None: stands_at = Vec3{}; break;  // where the rig of a level stands before anybody has been put into it
        }
    }

    void death_handling() {
        if (kind() == Kind::Facility) {
            if (core->on_player_died()) stock_end(true, {});
        } else if (!custom_death) {
            if (kind() == Kind::Sandbox)
                resetting_ = 3;
            else if (core->on_raw_load())
                raw_reload();
        }
    }

    void stock_end(bool lost, const run::Exit& exit) {
        if (level != LevelState::Playing && level != LevelState::Finished) return mistake("the end of a level that is not played");
        level = LevelState::Finished;
        (lost ? lost_runs : ended_levels)++;
        earned->bill = core->bill();
        run->results[place()] = {lost, exit, earned, time, alarm, died_here_ > 0, false, core->calling()};
        pay_for_the_day();
        knew_at_the_end = core->last_end();
        losing_ = lost;
        transition(kScoreboard, lost ? Keep::Nothing : Keep::Player, !lost);
        losing_ = false;
    }

    void build(double dt) {
        if (never_builds) return;
        build_left_ -= dt;
        progress_++;
        if (build_left_ > 0) return;
        level = LevelState::Built;
        built_at_ = real;
    }
    /// Which rooms there will be is decided at once, in the first moment of the scene. The rest takes a while.
    void plan_level() {
        const scene::LevelInfo* l = run->info.level();
        Digest plan;
        made_for = stock_levels || nobody_to_ask ? 1 : core->generator_asks();
        plan.add(hash64({reinterpret_cast<const u8*>(l->level.data()), l->level.size()})).add(u64(u32(l->seed))).add(u64(made_for));
        for (const std::string& who : run->info.campaign_run ? merchants_of(l->level) : std::vector<std::string>()) {
            told[who] = stock_levels || nobody_to_ask ? flags[who] : core->flag(who).value_or(flags[who]);
            if (!stock_levels) noted_[who] = told[who];
            plan.add(u64(told[who] == 1));
        }
        layout = plan.value();
    }

    /// The coroutine says that the level is played one frame later.
    void spawn_into_level() {
        times_spawned++;
        spawned_at = real;
        stock_tube();
        carried = between.value_or(std::set<int>{});
        between.reset();
        spawning_ = true;
        if (gives_sets && run->info.stage == run::Stage{} && lets_bring_things(run->info)) give_the_set();
    }
    void give_the_set() {
        const u64 key = scene::run_key(run->info);
        if (!core->gets_the_set()) {
            if (!sets_taken.count(key)) mistake("he has taken nothing of the set, and gets none");
            return;
        }
        if (std::any_of(carried.begin(), carried.end(), [&](int thing) { return sets_from.count(thing) && sets_from[thing] == key; })) mistake("the set comes a second time");
        static int next = 100'000;
        sets++;
        sets_from[next] = key;
        set_lies_there = next++;
        if (!takes_sets) return;
        sets_taken.insert(key);
        pick_up(*std::exchange(set_lies_there, std::nullopt));
    }

    bool keeps_state() const { return kind() != Kind::Scoreboard && kind() != Kind::Start; }

    /// What the game does at 90 % of the load, with the old scene still there.
    void leave_scene() {
        load_.saved = true;
        std::set<int> had = carried;
        if (between) had.insert(between->begin(), between->end());
        if (load_.keep == Keep::Nothing) between.reset();
        if (load_.keep == Keep::Player) {
            between.reset();
            // The player object of a level exists before anybody has been put into it. It has nothing then.
            if (keeps_state() && !dead) between = carried;
        }
        if (kind() == Kind::Hub) hub_things = between ? std::set<int>{} : carried;
        std::set<int> kept = hub_things;
        if (between) kept.insert(between->begin(), between->end());
        std::set<int> lost;
        std::set_difference(had.begin(), had.end(), kept.begin(), kept.end(), std::inserter(lost, lost.end()));
        // What is lent goes the way of the host's to the next place of that kind, and nowhere else. His own he loses only
        // with a run.
        const Kind there = scene::kind_of(load_.to);
        const bool lends = there == Kind::Sandbox || there == Kind::Range || ((there == Kind::Facility || there == Kind::Scoreboard) && run && !lets_bring_things(run->info));
        if (!load_.from_own && !(lends && load_.things)) std::erase_if(lost, [&](int thing) { return !belongings.count(thing); });
        if (!lost.empty()) losses.push_back({lost, load_.to, load_.may_lose});
        COOP_INFO("game: %s keeps %d of %d things (keep %d)", scene.c_str(), int(had.size() - lost.size()), int(had.size()), int(load_.keep));
        carried.clear();
    }

    void start_scene(const std::string& to) {
        scene = to;
        visit++;
        scenes_seen++;
        scene_at_ = built_at_ = in_world_at_ = real;
        in_the_air = by_stick = menu_is_open = presses_next = false;
        dead = custom_death = at_the_exit = grinding_ = in_tube_ = sunk_ = spawning_ = false;
        enemies_ordered_ = 0;
        enemy_until_ = 0;
        resetting_ = 0;
        faded_ = true;
        after_grinder_ = nullptr;
        level = LevelState::None;
        slow_.clear();
        carried.clear();
        told.clear();
        noted_.clear();
        freed.clear();
        near_him.clear();
        progress_ = 0;
        times_spawned = 0;
        container.clear();
        if (std::exchange(gives_up_, false) && earned) {
            given_up.loot.insert(earned->loot.begin(), earned->loot.end());
            given_up.points += earned->points;
            given_up_for += earned->bill.deaths ? earned->price(false) : died_here_;  // (nobody counts them in a level that is nobody's)
        }
        earned.reset();
        own_level_ = !std::exchange(taken_there_, false);
        time = 0;
        alarm = false;
        died_here_ = 0;
        container_leaves_at = -1;
        container_gone = passed_gate = false;
        return_point.reset();
        stands_at.reset();
        set_lies_there.reset();
        if ((kind() == Kind::Facility || kind() == Kind::Scoreboard) && run && is_daily(run->info) && day_here != run->info.day)
            mistake(testing::format("the run of day %d is taken for that of day %d", run->info.day, day_here));
        switch (kind()) {
            case Kind::None:
            case Kind::Start: break;
            case Kind::Hub: stores = flags; [[fallthrough]];
            case Kind::Sandbox:
            case Kind::Range:
                // The host goes wherever a test sends him. The others are sent by the mod.
                if (between && number_ > 0) {
                    const bool his = kind() == Kind::Hub;
                    // (A copy of what he brings along is the same things.)
                    if (his && !hub_things.empty() && hub_things != *between) mistake("what waits for him in the hub is forgotten");
                    for (const int thing : *between)
                        if (belongings.count(thing) != size_t(his)) mistake(testing::format("thing %d does not belong here", thing));
                }
                if (between) {
                    carried = *std::exchange(between, std::nullopt);
                    if (kind() == Kind::Hub) hub_things.clear();
                } else if (kind() == Kind::Hub)
                    carried = std::exchange(hub_things, {});
                if (core) stock_tube();
                break;
            case Kind::Facility: {
                if (!run || !run->info.level()) return mistake("a level without a run");
                if (number_ > 0 && lets_bring_things(run->info)) {
                    if (!hub_things.empty()) mistake("in a run without what is his own");
                    for (const int thing : between.value_or(std::set<int>{}))
                        if (!belongings.count(thing)) mistake(testing::format("thing %d does not belong into this run", thing));
                }
                level = LevelState::Building;
                build_left_ = pace.build + pace.build_spread * random_.unit();
                plan_level();
                entries.push_back({run->info.id, run->info.stage.stage, cash, run->info.loadout == "loadout-paid"});
                if (run->info.campaign_run)
                    run->info.biomes[size_t(run->info.stage.biome)].levels[size_t(run->info.stage.stage)].played = true;
                else
                    run->info.single.played = true;
                break;
            }
            case Kind::Scoreboard: {
                if (!run) return mistake("a scoreboard without a run");
                const auto r = run->results.find(place());
                if (r == run->results.end()) return mistake("a scoreboard without results");
                if (r->second.taken) return mistake("the same results twice");
                r->second.taken = true;
                on_the_board_ = place();
                results_seen.insert({run->info.id, run->info.stage.stage});
                xp++;
                points += r->second.earned->points;
                paid_for += r->second.earned->price(r->second.lost);
                if (r->second.lost && !r->second.died && r->second.earned->bill.deaths == 0) died_for++;  // a run that others have lost
                into_the_stash(r->second.earned->loot);
                break;
            }
        }
    }

    int number_;
    net::Random random_;
    bool reads_ = false, knows_what_it_costs_ = false, knows_that_it_brings_nothing_ = false;  // to come along into a daily run
    u64 told_of_none_for_ = 0;   // the last run of a day of which he has read that it brings him no experience
    u32 no_experience_in_ = 0;   // the visit: this level brings him none
    double asked_at_ = -100;
    std::string asked_for_;  // the text
    u32 looked_at_day_in_ = 0;  // the visit
    bool loading_ = false;
    Load load_;
    double scene_at_ = 0, built_at_ = 0, in_world_at_ = 0, build_left_ = 0;
    std::pair<u32, rep::WorldId> taken_in_{};  // visit and world whose things have their entities, at …
    double taken_in_at_ = 0;
    bool newborn_ = false;
    std::map<std::string, int> noted_;  // what "run" has written down of `told`
    u32 told_in_ = 0;  // the visit in which `life` was told
    u64 progress_ = 0;
    int resetting_ = 0;
    bool back_ = false;  // from the dead, and not in a tube yet
    bool losing_ = false;
    bool own_level_ = false;    // he has gone into it by himself, or its run is his own
    bool taken_there_ = false;  // the mod has begun the load
    bool gives_up_ = false;
    bool died_ = false;  // and it is not written down yet which time it is
    int died_here_ = 0;  // what his deaths in this level cost
    std::pair<int, int> on_the_board_;  // whose results are shown there: it asks that once, when it begins
    bool grinding_ = false, in_tube_ = false, sunk_ = false, faded_ = true, spawning_ = false;
    double grind_until_ = 0, tube_until_ = 0, faded_at_ = 0;
    int enemies_ordered_ = 0;
    double enemy_until_ = 0;  // in `played`
    std::function<void()> after_grinder_;
    std::optional<scene::RunInfo> wanted_run_;
    std::vector<Slow> slow_;
};

}  // namespace made_up
