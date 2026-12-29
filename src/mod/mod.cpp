#include "mod/mod.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <ctime>
#include <thread>
#include <utility>

#include "base/hash.hpp"
#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/schema.hpp"
#include "mod/clock.hpp"
#include "mod/files.hpp"
#include "mod/save_copy.hpp"
#include "mod/settings.hpp"
#include "mod/version.hpp"
#include "net/names.hpp"
#include "net/random.hpp"

namespace coop::mod {

namespace {

constexpr double kLongestFrame = 0.1;          // for whoever moves things by dt
constexpr double kWork = 0.002, kWorkBlack = 0.012;
constexpr double kNumbersEvery = 10, kNumbersSeldom = 60;
constexpr double kProvenAfter = 60;            // seconds of a game
constexpr int kMostRecoveries = 5;
constexpr double kStillHere = 2;               // seconds after the goodbye: the program has gone on after all
/// What the game writes for a player when a level is over, below the folder of his profile.
constexpr const char* kSavesOfALevel[] = {"PlayerHubState", "Inventory", "Experience", "FacilityRunInProgress"};
constexpr double kHeadsetOff = 5;              // seconds without a frame: nobody has it on

Mod* g_mod = nullptr;

/// The number by which a host recognises this headset. It must not be in the folder of the mod: people hand
/// that on, and of two guests with the same number only one can be in a game.
std::string own_file(const Folders& folders) { return COOP_MUT("number_is_handed_on") ? folders.mod + "/coop.cfg" : folders.inside + "/coop-install.cfg"; }
Settings own_number(const Folders& folders) {
    Settings file;
    file.load(own_file(folders));
    return file;
}

/// The one from the settings; empty: there is none.
std::string chosen_name() {
    const std::string name = settings().text(key::kName);
    return COOP_MUT("my_name_as_it_stands_there") ? name : net::clean_name(name, "");
}

/// For the games that he hosts.
run::Rules chosen_rules() {
    const run::Respawns respawns = run::respawns_from(settings().word(key::kRespawns));
    return {.friendly_fire = settings().flag(key::kFriendlyFire, true), .respawns = respawns, .respawns_here = respawns};
}

/// A number out of the version text of the game ("20261115D"), for people.
u32 build_number(const std::string& version) {
    u64 number = 0;
    for (const char c : version)
        if (c >= '0' && c <= '9' && number < 400'000'000) number = number * 10 + u64(c - '0');
    return u32(number);
}

/// Is what stands there somebody's name, and not a piece of another word? Of a text of others a short one counts only between quotes, and one that is a class of the game
/// ("Footlong.Player.TakeDamage") not at all: every line of such a stack would say something else.
bool is_a_name(std::string_view text, size_t at, size_t size, log::By by) {
    const auto capital = [](char c) { return c >= 'A' && c <= 'Z'; };
    const auto of_a_word = [&](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || capital(c); };
    const auto sign = [&](size_t i) { return i < text.size() ? text[i] : ' '; };  // (at - 1 of 0 as well)
    const size_t end = at + size;
    if ((of_a_word(sign(at - 1)) && of_a_word(text[at])) || (of_a_word(sign(end)) && of_a_word(text[end - 1]))) return false;
    if (by == log::By::Us) return true;
    constexpr size_t kLikeAnyWord = 2;  // bytes
    const bool quoted = (sign(at - 1) == '\'' || sign(at - 1) == '"') && sign(end) == sign(at - 1);
    if (size <= kLikeAnyWord && !(quoted && size > 1)) return false;
    const auto joins = [](char c) { return c == '.' || c == '+'; };
    const bool is_class = capital(text[at]) && ((joins(sign(at - 1)) && of_a_word(sign(at - 2))) || (joins(sign(end)) && (capital(sign(end + 1)) || sign(end + 1) == '<')));
    return !is_class || COOP_MUT("classes_are_people");
}

}  // namespace

u64 compat(u64 content) { return Digest().add(game::kSchema).add(kWire).add(content).value(); }

/// Lets a frame run only while the end has not come.
class Mod::Turn {
public:
    explicit Turn(Mod& mod) : mod_(mod) {
        int is = kFree;
        mine_ = mod_.turn_.compare_exchange_strong(is, kFrame);
        if (mine_ || is != kGone || seconds() - mod_.gone_at_ < kStillHere) return;
        // The app was only put aside, and here it is again.
        mine_ = mod_.turn_.compare_exchange_strong(is, kFrame);
        if (!mine_) return;
        mod_.journal_.goes_on();
        COOP_INFO("the game goes on");
    }
    ~Turn() {
        if (mine_) mod_.turn_ = kFree;
    }
    explicit operator bool() const { return mine_; }

private:
    Mod& mod_;
    bool mine_;
};

/// The session as a feature: so it has a guard, a line in the options and a place in the journal like every
/// other one. An error in it ends the game that runs, and nothing else.
class Mod::Network final : public Module {
public:
    explicit Network(Missing& missing) : Module("network", {}, {game::kMissing}), missing_(missing) { feature = always_awake("network"); }  // he hosts and joins as always
    void session_started() override { missing_.game_begins(app::frame().now); }
    void session_ended() override { missing_.game_ends(); }
    void world_opened() override { missing_.world_opens(); }
    void peer_left(rep::PeerId peer) override { missing_.gone(peer); }
    void update(const Frame& frame) override { missing_.update(frame.now); }
    void event(rep::Entity*, rep::EventKind, Bytes bytes, rep::PeerId from, double) override { missing_.heard(from, bytes, app::frame().now); }

private:
    Missing& missing_;
};

Mod::Mod(Outside outside) : outside_(std::move(outside)), queue_(work_queue()), modules_(queue_) {
    g_mod = this;
    g_app = {&modules_, {}, nullptr};
    g_app.attempt = [] { return g_mod && g_mod->attempt_counts(); };
    g_app.day_used = [](i32 day) { return g_mod == nullptr || g_mod->book_.day_used(day); };
    g_app.use_day = [](i32 day) {
        if (g_mod) g_mod->book_.use_day(day);
    };
    g_app.end_day = [](i32 day) {
        if (g_mod) g_mod->book_.end_day(day);
    };
    g_app.day_counts = [](i32 day) { return g_mod && g_mod->book_.readable() && g_mod->book_.untouched(day); };
    g_app.had_day = [](i32 day) { return g_mod && !g_mod->book_.pays(day, true); };
    g_app.day_again = [] { return g_mod && g_mod->day_again_; };
}

Mod::~Mod() {
    control_.reset();
    queue_.end(work::Lives::Game);
    g_app = {};
    g_guard_callbacks = {};
    log::set_sink(outside_.log);
    log::set_names(nullptr);
    log_file_.close();
    g_mod = nullptr;
}

// ---- the start

bool Mod::begin(const Folders& folders, const Versions& versions) {
    folders_ = folders;
    settings().load(folders.mod + "/coop.cfg");
    const std::vector<std::string> log = settings().list(key::kLog);
    const auto wants = [&](const char* word) { return std::find(log.begin(), log.end(), word) != log.end(); };
    const bool debug = wants("debug") || wants("verbose");
    to_all_ = wants("logcat");
    brief_ = !debug;
    numbers_every_ = debug ? kNumbersEvery : kNumbersSeldom;
    log_filter_.set_most(debug ? 200 : 20);
    gauges_ = debug || COOP_MUT("the_short_log_asks_too");
    const bool has_file = log_file_.open(folders.mod + "/coop-logs", outside_.log_file);
    log::set_min_level(debug ? log::Level::Debug : log::Level::Info);
    log::set_sink([](log::Level level, const char* line) {
        if (g_mod == nullptr) return;
        const double begin = seconds();
        if (g_mod->log_filter_.pass(line)) {
            if (g_mod->outside_.log) g_mod->outside_.log(level, line);
            g_mod->log_file_.write(level, line);
        }
        g_mod->logged_for_ += seconds() - begin;
    });
    log::set_names([](std::string_view text, log::By by) { return g_mod ? g_mod->names_in(text, by) : std::vector<log::Found>(); });
    COOP_INFO("co-op mod %s (%s), game build %s", kVersion, versions.build.c_str(), versions.game.c_str());
    COOP_INFO("settings: %s", settings().describe().c_str());
    if (!has_file) COOP_WARN("no log file: %s cannot be written", folders.mod.c_str());

    Digest both;
    for (const std::string* part : {&versions.build, &versions.game}) both.add(Bytes{reinterpret_cast<const u8*>(part->data()), part->size()});
    if (!journal_.open(folders.inside + "/coop-journal.bin", both.value()))
        COOP_WARN("no journal: a crash of this run will not be known to the next one");
    if (journal_.last_crash()) {
        COOP_WARN("the last run has crashed: %s", journal_.last_crash()->text().c_str());
        for (const std::string& place : journal_.last_crash()->stack) COOP_WARN("  %s", place.c_str());
    } else if (!journal_.last_at_work().empty()) {
        COOP_WARN("the last run ended while \"%s\" was at work", journal_.last_at_work().c_str());
    }
    if (const Journal::Verdict verdict = journal_.verdict(core_.name); verdict == Journal::Verdict::OffOnce || verdict == Journal::Verdict::Off) {
        COOP_WARN("the mod itself has crashed the game: it does nothing this time");
        return false;
    }
    journal_.runs(core_.name);
    modules_.note_work_in(journal_.at_work());
    journal_.watch([] {
        if (g_mod) g_mod->log_file_.flush_in_a_crash();
    });

    g_guard_callbacks.error = [](Feature& feature, const char*, const char* text) { COOP_ERROR("%s: %s", feature.name, text); };
    g_guard_callbacks.tripped = [](Feature& feature) {
        if (g_mod) g_mod->trip(feature);
    };
    g_app.toast = [](const char*, const char*) {};  // until the panel takes it over: the log has it

    install_ = own_number(folders_).hex(key::kInstall);
    if (install_ == 0) install_ = net::random_seed() | 1;
    name_ = chosen_name();
    shapes_ = letters::shapes_from(settings().word(key::kNameShapes));
    if (shapes_ == letters::Shapes::Unsaid && !settings().text(key::kNameShapes).empty()) COOP_WARN("coop.cfg: name_shapes has none of the words that it can have, and counts as not said");
    if (name_.empty()) name_ = "Player " + std::to_string(1 + install_ % 99);
    book_.open(own_file(folders_));
    off_alone_ = !settings().flag(key::kAlone, true);

    control_ = std::make_unique<SessionControl>(static_cast<SessionPort&>(*this));
    if (const auto last = net::parse_endpoint(settings().text(key::kLastHost))) control_->set_last_host(*last);
    notes_.load(folders_.inside + "/coop-runs.bin");
    network_ = &modules_.add<Network>(missing_);
    return true;
}

void Mod::set_game_version(const std::string& text) {
    game_version_ = text;
    other_game_ = text != kGameVersion && text != kNoVersion && !COOP_MUT("any_version_of_the_game_will_do");
    COOP_INFO("version of the game: %s", text.c_str());
    if (other_game_) COOP_WARN("the mod is made for version %s of the game: it sleeps while he is alone, and there is no game with others", kGameVersion);
}

void Mod::install() {
    // Before all features, and of none of them: nothing that happens to one takes it away.
    if (outside_.install_gate && !COOP_MUT("the_gate_is_not_put_in"))
        no_gate_ = !guard(scores_, "gate", [&] { outside_.install_gate(scores_, gate_); }) && !COOP_MUT("a_missing_gate_is_open");
    guard(core_, "install", [&] {
        const std::vector<std::string> left_off = settings().list(key::kOff);
        // (Without what he has written there: that can be anything.)
        for (size_t i = 0; i < left_off.size(); i++)
            if (!modules_.switch_off(left_off[i], Off::Setting)) COOP_WARN("coop.cfg: there is no feature with the name that stands in \"off\" as number %zu", i + 1);
        for (size_t i = 0; i < modules_.count(); i++) {
            const Modules::State state = modules_.state(i);
            if (state.off != Off::No) continue;
            const Journal::Verdict verdict = journal_.verdict(state.name);
            if (verdict == Journal::Verdict::Run || verdict == Journal::Verdict::GoesOn) modules_.set_number(i, journal_.runs(state.name));
            else modules_.switch_off(state.name, verdict == Journal::Verdict::Off ? Off::CrashedAgain : Off::Crashed);
            if (verdict != Journal::Verdict::GoesOn) continue;
            modules_.note_crash(i);
            COOP_WARN("%s has crashed the game after a time in which all was well, and stays on. If it does so again soon it is switched off", state.name);
        }
        // Without a feature an evening is spoilt, and so it gets another chance. Without this line nobody misses anything.
        if (gauges_ && journal_.has_crashed(gauged_.name) && !COOP_MUT("the_headset_is_asked_after_a_crash")) {
            gauges_ = false;
            COOP_WARN("headset: the game has crashed while it was asked how busy it is, and this version of the mod does not ask it again");
        }
        if (gauges_) journal_.runs(gauged_.name);
        modules_.install();
        std::string off;
        for (size_t i = 0; i < modules_.count(); i++)
            if (const Modules::State state = modules_.state(i); state.off != Off::No) off += std::string(off.empty() ? "" : ", ") + state.name + " (" + reason(state.off) + ")";
        COOP_INFO("%zu features%s%s", modules_.count(), off.empty() ? "" : ", off: ", off.c_str());
        rules_ = modules_.rules();
        tell_own_body();
        tell_rules();
        // The hooks are in, also when he plays alone without the mod: two hundred of them in the frame in which he opens his
        // game would be a jerk.
        obey(rest_.begins(now_for_rest()));
    });
}

bool Mod::switch_on(std::string_view feature) {
    if (!modules_.switch_on(feature)) return false;
    const size_t index = modules_.index_of(feature);
    modules_.set_number(index, journal_.forgive(modules_.state(index).name));
    COOP_INFO("%s: switched on again", modules_.state(index).name);
    tell_own_body();
    tell_rules();
    return true;
}

// ---- a frame

void Mod::look_at_scene(bool may_begin) {
    if (!outside_.player) return;
    const u64 player = outside_.player();
    for (auto change = scene_.look(player, may_begin); change != SceneWatch::Change::None; change = scene_.look(player, may_begin)) {
        if (change == SceneWatch::Change::Ready && !std::exchange(in_play_, true)) tell_what_is_off();
        if (change == SceneWatch::Change::Ready) {
            modules_.scene_ready();
            if (!COOP_MUT("a_new_scene_goes_on")) gauge_.begin();
            see_whether_it_is_over();
        } else {
            modules_.scene_leaving();
            scene_over(player == 0);
        }
    }
}

// ---- asleep

Rest::Now Mod::now_for_rest(bool between) {
    Rest::Now now;
    now.off = off_alone_ || !fits();
    const app::Role role = modules_.role();
    const bool on_the_way_back = control_ && control_->state() == session::State::Reconnecting && !COOP_MUT("reconnecting_is_alone");
    now.session = role != app::Role::None || on_the_way_back;
    now.lost = on_the_way_back && !COOP_MUT("the_lost_host_is_here");
    now.others = role == app::Role::Client || (on_the_way_back && !now.lost) || (now.session && control_ && control_->players().size() > 1);
    // Only a mod that is awake hears in the start screen that its player goes on with a run that he has hosted, and opens it; and nobody else gets from
    // the panel into the level of such a run.
    now.noted = sets_out_;
    // (Between two scenes the game still calls it the start screen when that one has just gone, and what comes behind it has to begin asleep.)
    if (!now.noted && (!between || COOP_MUT("the_start_screen_lasts")) && fits() && notes_.hosted() && outside_.in_the_start_screen && !COOP_MUT("a_noted_run_is_slept_through")) modules_.ask("scene", "start screen", [&] { now.noted = outside_.in_the_start_screen(); });
    return now;
}

void Mod::look_at_rest() {
    Rest::Now now = now_for_rest();
    // Without "scene" nobody can say how he stands there: then only between two scenes.
    const bool asks = rest_.wants_to(now) && (modules_.works("scene") || modules_.index_of("scene") == modules_.count());
    now.can_rest = asks && modules_.can_rest(false);
    obey(rest_.look(now));
    // It listens there, and that is all: he has switched it off, and is not with anybody yet.
    const bool listens = now.noted && now.off && !now.session && !sets_out_ && !COOP_MUT("a_body_in_the_start_screen");
    if (std::exchange(listens_, listens) != listens) tell_own_body();
    look_at_the_day();
}

void Mod::scene_over(bool in_time) {
    Outside::Place place;
    if (outside_.next_scene) guard(scores_, "next scene", [&] { place = outside_.next_scene(); });
    // Its results give him the experience, and that is once a day: he can have gone there alone while the connection was gone, and be taken back into the same level. (Whoever
    // was never let out has not had it, whatever they give him.) What he does alone and without the mod is between him and the makers' server.
    if (place.results && day_.day != 0 && !day_again_ && !rest_.clean() && book_.has_day(day_.day) && !COOP_MUT("the_same_run_pays_twice")) book_.end_day(day_.day);
    obey(rest_.scene_over(now_for_rest(true), {place.results, place.board, modules_.can_rest(true), in_time}));
    tell_who_passed();
    if (!place.results) day_ = {}, day_again_ = false;
}

/// The day of a level is used up as soon as he stands in it and it does not count, however it ends. Once its score has gone out nothing
/// that he does can change that.
void Mod::look_at_the_day() {
    if (!day_.settled && outside_.day_played)
        guard(scores_, "day", [&] {
            const bool known = day_.day != 0;
            day_ = outside_.day_played();
            if (day_.day == 0) return;
            // This does not wait for his tube: one that never lets go of him is passed when the level ends, and the results come all the same.
            if (!known && (day_.settled || !COOP_MUT("the_tube_has_the_answer"))) {
                day_again_ = !book_.pays(day_.day, day_.of_another) && !COOP_MUT("a_second_run_pays_like_the_first");
                if (day_again_) COOP_INFO("scores: he has had his run of day %d before: this one brings no experience", day_.day);
            }
            if (day_.settled && !day_.passes && !day_.of_another) book_.begins_day(day_.day);
        });
    if (day_.day != 0 && day_.settled && !day_.passes && !rest_.clean() && (!book_.has_sent(day_.day) || COOP_MUT("a_sent_day_is_used_up"))) book_.use_day(day_.day);
}

void Mod::obey(Rest::Does does) {
    if (does == Rest::Does::Wake) wake_up();
    if (does != Rest::Does::Sleep) return;
    slept_in_ = 0;
    if (const Note* n = noted(); n && outside_.plays_the_noted_run) modules_.ask("scene", "the noted run", [&] { slept_in_ = outside_.plays_the_noted_run() ? n->run : 0; });
    modules_.sleep();
    COOP_INFO("asleep: he plays alone, without the mod");
}

/// Once, as soon as the frames come: by then everybody has his hooks. Whoever adds one to these changes the game of those who do
/// not want the mod.
void Mod::tell_who_is_awake() {
    if (!modules_.asleep() || std::exchange(told_awake_, true)) return;
    std::string awake;
    for (const char* name : names_of_the_awake()) awake += (awake.empty() ? "" : ", ") + std::string(name);
    COOP_INFO("asleep: awake are %s", awake.c_str());
    if (outside_.hooks_of_the_awake && log::wanted(log::Level::Debug))
        for (const std::string& hook : outside_.hooks_of_the_awake()) COOP_DEBUG("asleep: awake is the hook %s", hook.c_str());
}

void Mod::wake_up() {
    tell_who_passed();
    modules_.wake();
    tell_own_body();
    tell_rules();
    COOP_INFO("awake");
}

/// Nobody can: a line in the log means that the bolt does not hold.
void Mod::tell_who_passed() {
    if (g_bolt.shut && g_bolt.passed > 0) COOP_ERROR("asleep, and yet %llu calls of features that should sleep", static_cast<unsigned long long>(std::exchange(g_bolt.passed, 0)));
}

bool Mod::set_alone(bool on) {
    if (!fits() && !COOP_MUT("a_switch_without_effect")) return true;
    if (on && !COOP_MUT("without_it_against_his_will")) rest_.with_it();
    if (on != off_alone_) return true;
    off_alone_ = !on;
    return settings().set_flag(key::kAlone, on);
}

bool Mod::score_note() const { return settings().flag(key::kScoreNote, true); }
bool Mod::set_score_note(bool on) { return settings().set_flag(key::kScoreNote, on); }
bool Mod::streamer() const { return settings().flag(key::kStreamer, false); }
bool Mod::set_streamer(bool on) { return settings().set_flag(key::kStreamer, on); }

/// In the first scene of this run.
void Mod::tell_what_is_off() {
    if (!fits()) app::toast("Co-op", why_no_game().c_str());
    std::vector<std::string> crashed;
    for (size_t i = 0; i < modules_.count(); i++)
        if (const char* name = modules_.state(i).name; off_after_a_crash(name)) crashed.push_back(name);
    missing_.first_scene(std::move(crashed), frame_.now);
}

void Mod::scene_unloaded() {
    const Turn turn(*this);
    if (turn && control_) guard(core_, "scene unloaded", [&] { look_at_scene(false); });
}

void Mod::frame_start() {
    if (in_frame_) frame_end();  // the end of the last one has never come
    const Turn turn(*this);
    if (!turn || !control_) return;
    in_frame_ = true;
    const double now = seconds();
    guard(core_, "frame", [&] {
        if (in_play_ && now - frame_.now >= kHeadsetOff) missing_.stood_still(frame_.now, now);
        const double took = frame_.number == 0 ? 0 : now - frame_.now;
        frame_.dt = float(std::clamp(took, 0.0, kLongestFrame));
        frame_.now = now;
        frame_.number++;
        const bool was_black = std::exchange(frame_.black, false);
        if (outside_.black) modules_.ask("scene", "black", [&] { frame_.black = outside_.black(); });
        if (gauges()) gauge_.frame(took, (was_black && !COOP_MUT("the_end_of_a_load_is_seen")) || frame_.black);
        g_app.frame = frame_;
        if (journal_.alive()) COOP_ERROR("something has crashed, and the game went on");
        tell_who_is_awake();
        modules_.look_after(frame_);
        look_at_scene(true);
        if (in_play_) look_at_rest();
        if (in_play_) journal_.played(frame_.dt);
    });
    if (!core_.on()) return recover();
    if (!in_play_) return;  // the game has not come to its first scene yet
    // Apart, so that an error in one does not take the others with it.
    modules_.run(*network_, "receive", [&] { control_->receive(now); });
    modules_.run(*network_, "a run that goes on", [&] { look_after_the_run(now); });
    if (!network_->feature.on()) guard(core_, "giving up", [&] { control_->abandon(); });
    if (gets_back_in_ && control_->state() != session::State::Reconnecting && !COOP_MUT("given_up_is_no_end")) {  // the last game is over for good
        gets_back_in_ = false;
        journal_.begins_anew();
    }
    guard(core_, "features", [&] { modules_.update(frame_); });
    guard(core_, "work", [&] { queue_.run(frame_.black ? kWorkBlack : kWork); });
    if (!core_.on()) recover();
}

void Mod::physics_step() {
    const Turn turn(*this);
    if (!turn || !in_frame_ || !in_play_) return;
    guard(core_, "scene", [&] { look_at_scene(false); });  // a load can have ended since the frame began
    guard(core_, "physics step", [&] { modules_.fixed(frame_); });
}

void Mod::frame_end() {
    if (!in_frame_ && !COOP_MUT("half_a_frame_is_none")) frame_start();  // its beginning has never come
    const Turn turn(*this);
    if (!turn || !in_frame_) return;
    in_frame_ = false;
    if (in_play_ && control_) {
        guard(core_, "scene", [&] { look_at_scene(false); });
        guard(core_, "features", [&] { modules_.late(frame_); });
        modules_.run(*network_, "flush", [&] { control_->flush(seconds()); });
        guard(core_, "files", [&] { put_saves_on_the_disk(); });
    }
    guard(core_, "log", [&] { say_numbers(frame_.now); });
    if (!core_.on()) recover();
}

/// The registry since the last line. `seconds`: how long that was.
std::string registry_line(const rep::Replicator& registry, const rep::Stats& before, double seconds) {
    const rep::Stats s = registry.stats();
    const auto rate = [&](u64 now, u64 then) { return double(now - then) / 1e3 / seconds; };
    char text[300];
    std::snprintf(text, sizeof text,
                  "registry: %zu entities, %zu requests wait, %.1f operations/s, %llu refused, %llu RESYNCS, %.1f values/s, kB/s ordered %.1f loose %.1f "
                  "frames %.1f, frames lost %llu of %llu",
                  s.entities, s.requests_waiting, double(s.operations - before.operations) / seconds, static_cast<unsigned long long>(s.refused - before.refused),
                  static_cast<unsigned long long>(s.resyncs), double(s.values - before.values) / seconds, rate(s.ordered_bytes, before.ordered_bytes),
                  rate(s.loose_bytes, before.loose_bytes), rate(s.frame_bytes, before.frame_bytes),
                  static_cast<unsigned long long>(s.frames_lost - before.frames_lost), static_cast<unsigned long long>(s.frames - before.frames));
    std::string line = text;
    for (rep::PeerId p = 0; p < rep::kMaxPeers; p++) {
        if (p == registry.self() || registry.phase(p) != rep::PeerPhase::InWorld) continue;
        const double shown = registry.playback(p).time;
        if (shown <= 0) continue;
        std::snprintf(text, sizeof text, ", player %u is shown %.0f ms late", unsigned(p), (registry.host_time() - shown) * 1e3);
        line += text;
    }
    return line;
}

void Mod::ask_the_headset(double now) {
    Company company{.role = modules_.role()};
    if (company.role != app::Role::None) company.players = control_->players().size();
    company.waits = (control_->waits_for_host() || control_->state() == session::State::Reconnecting) && !COOP_MUT("who_waits_is_alone");
    if (const Company before = std::exchange(company_, company); before != company && !COOP_MUT("a_friend_changes_nothing")) {
        gauge_.begin();
        if ((before.role == app::Role::None) != (company.role == app::Role::None)) last_numbers_ = now, next_numbers_ = now + numbers_every_;  // the others count from here too
    }
    if (frame_.black || !gauge_.due(now)) return;
    guard(gauged_, "ask", [&] {
        if (const char* silent = gauge_.ask(now)) COOP_INFO("headset: %s", silent);
    });
}

void Mod::tell_of_the_headset() {
    const std::string busy = gauge_.line();
    if (busy.empty()) return;
    std::string where;
    if (outside_.place)
        modules_.ask("scene", "place", [&] {
            if (const char* place = outside_.place()) where = std::string(place) + ", ";
        });
    if (company_.waits) where += "waits for the host";
    else if (company_.role == app::Role::None) where += "alone";
    else where += std::string(company_.role == app::Role::Host ? "host" : "guest") + ", players " + std::to_string(company_.players);
    if (company_.role == app::Role::None) {
        // With others the line of the enemies says it.
        guard(gauged_, "enemies", [&] {
            if (const int n = outside_.enemies ? outside_.enemies() : -1; n >= 0) where += ", enemies " + std::to_string(n);
        });
    }
    COOP_INFO("headset: %s; %s", where.c_str(), busy.c_str());
}

void Mod::say_numbers(double now) {
    if (std::string note = log_filter_.left_out(); !note.empty()) log_file_.write(log::Level::Info, note);
    log_file_.tick();
    look_at_the_log();
    const bool together = modules_.role() != app::Role::None;
    if (!together) registry_before_ = {};
    if (gauges()) ask_the_headset(now);
    else if (!together) {
        last_numbers_ = now, next_numbers_ = now + numbers_every_;
        numbers_of_ = 0;
        return;
    }
    // A game can be over within a minute: what the way to somebody is like is said soon after he has come.
    const size_t players = control_ ? control_->players().size() : 0;
    if (players > numbers_of_ && !COOP_MUT("the_first_numbers_come_late")) next_numbers_ = std::min(next_numbers_, now + kNumbersEvery);
    numbers_of_ = players;
    if (together && !proven_ && now - game_since_ >= kProvenAfter) {
        proven_ = true;
        journal_.proven();
    }
    if (now < next_numbers_) return;
    if (gauges()) tell_of_the_headset();
    tell_numbers(now);
}

/// Of the time since the last ones; also when a game is over, for what was in its last minute.
void Mod::tell_numbers(double now) {
    const double since = std::max(now - last_numbers_, 0.001);
    last_numbers_ = now, next_numbers_ = now + numbers_every_;
    if (modules_.role() != app::Role::None)
        for (const std::string& line : control_ ? control_->numbers() : std::vector<std::string>()) COOP_INFO("%s", line.c_str());
    if (const rep::Replicator* registry = modules_.registry()) {
        COOP_INFO("%s", registry_line(*registry, registry_before_, since).c_str());
        registry_before_ = registry->stats();
    }
    for (const std::string& line : modules_.numbers(brief_)) COOP_INFO("%s", line.c_str());
    if (queue_.waiting() > 0) COOP_INFO("work: %zu jobs wait", queue_.waiting());
    tell_of_the_log();
}

/// What it costs, for whoever reads it: the line itself is counted the next time.
void Mod::tell_of_the_log() {
    if (!log_file_.is_open()) return;
    const LogFile::Numbers n = log_file_.numbers();
    COOP_INFO("log: %llu lines, %.1f kB, %.2f ms for them on the game's thread; %d times to the disk, %d refused, %.1f ms at most; %llu lines dropped", static_cast<unsigned long long>(n.lines),
              double(n.bytes) / 1e3, std::exchange(logged_for_, 0.0) * 1e3, n.writes, n.refused, n.slowest * 1e3, static_cast<unsigned long long>(n.dropped));
}

/// Who looks for the file finds in Android's log why it ends, and there is everything until the disk takes it again.
void Mod::look_at_the_log() {
    const bool refuses = log_file_.is_open() && !log_file_.works();
    if (std::exchange(disk_refuses_, refuses) == refuses || COOP_MUT("nobody_says_that_the_file_ends")) return;
    if (refuses) COOP_WARN("log: the disk takes nothing. Until it does again every line stands in Android's log");
    else COOP_WARN("log: the disk takes the log again");
}

/// In a sentence that he reads, and in what an exception of the game says: "player 1" for whoever is here, "a player" for everybody else. What somebody is called
/// can be any word, so only whole ones count.
std::vector<log::Found> Mod::names_in(std::string_view text, log::By by) const {
    if (COOP_MUT("names_stand_in_the_log")) return {};
    struct One {
        std::string name, instead;
    };
    std::vector<One> all;
    const auto add = [&](const std::string& name, std::string instead) {
        // The game has a name as it is drawn: from right to left the letters of Hebrew stand the other way round.
        if (by == log::By::Others)
            if (std::string seen = letters::as_seen(name); seen != name) all.push_back({std::move(seen), instead});
        all.push_back({name, std::move(instead)});
    };
    const std::span<const net::Peer> here = control_ ? control_->players() : std::span<const net::Peer>();
    for (const net::Peer& p : here) add(p.name, "player " + std::to_string(p.id));
    add(name_, "my player");
    for (const std::string& name : names_before_) add(name, "my player");
    constexpr std::string_view kCut = "…";
    for (const std::string& name : letters::lately()) {
        // One that was too long for the sentence ends with this.
        const std::string_view whole = name.ends_with(kCut) ? std::string_view(name).substr(0, name.size() - kCut.size()) : std::string_view();
        const auto he = std::find_if(here.begin(), here.end(), [&](const net::Peer& p) { return p.name == name || (!whole.empty() && p.name.starts_with(whole)); });
        add(name, he == here.end() ? "a player" : "player " + std::to_string(he->id));
    }
    std::erase_if(all, [](const One& one) { return one.name.empty(); });
    std::stable_sort(all.begin(), all.end(), [](const One& a, const One& b) { return a.name.size() > b.name.size(); });

    std::array<bool, 256> begins{};
    for (const One& one : all) begins[u8(one.name[0])] = true;
    std::vector<log::Found> found;
    for (size_t at = 0; at < text.size(); at++)
        for (const One& one : begins[u8(text[at])] ? std::span<const One>(all) : std::span<const One>())
            if (text.substr(at).starts_with(one.name) && is_a_name(text, at, one.name.size(), by)) {
                found.push_back({at, one.name.size(), one.instead});
                break;
            }
    return found;
}

/// What is left of the mod itself has failed again and again. It goes on for a few times, then everything
/// is given back and stays off.
void Mod::recover() {
    core_.set_on(true);
    if (++recoveries_ < kMostRecoveries || COOP_MUT("never_gives_up")) return;
    COOP_ERROR("the mod fails again and again: it stays off until the next start");
    guard(core_, "giving up", [&] {
        if (control_) control_->abandon();
        for (size_t i = 0; i < modules_.count(); i++)
            if (modules_.state(i).off == Off::No) modules_.switch_off(modules_.state(i).name, Off::Errors);
        modules_.look_after();
    });
    core_.set_on(false);
    control_.reset();
}

void Mod::trip(Feature& feature) {
    COOP_ERROR("%s is switched off: too many errors", feature.name);
    if (&feature == &core_) return;
    // Some features are made of parts with a guard each and the same name. The rest goes on then, and the options show nothing.
    const size_t i = modules_.index_of(feature.name);
    const bool whole = i < modules_.count() && (&modules_.feature(i) == &feature || COOP_MUT("a_part_is_the_whole"));
    const char* part = i < modules_.count() && !whole ? "Part of " : "";
    app::toast("Co-op", (part + std::string(feature.name) + " is switched off after errors." + (whole ? " More in the options." : "")).c_str());
}

// ---- the end

void Mod::goodbye() {
    gone_at_ = seconds();  // before anybody can see that it is over
    int is = kFree;
    for (int i = 0; i < 200 && !turn_.compare_exchange_strong(is, kGone); i++) {  // a frame is still running
        is = kFree;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (turn_ == kGone) {  // else that frame hangs, and the journal shall say so
        journal_.closed();
        // Of the features nobody is asked here: they would ask the game, and this is not its thread.
        for (const std::string& line : control_ && !COOP_MUT("the_last_minute_is_not_told") ? control_->numbers() : std::vector<std::string>()) COOP_INFO("%s", line.c_str());
        for (int i = 0; i < 4 && control_; i++) {  // a datagram can be lost
            if (!COOP_MUT("leaves_without_a_word")) control_->say_goodbye();
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }
    }
    log_file_.flush();
}

// ---- what the session needs

std::unique_ptr<net::DatagramSocket> Mod::open_socket(u16 port) { return outside_.open_socket(port); }
std::vector<net::LocalNetwork> Mod::networks() { return outside_.networks(); }

u32 Mod::game_build() const { return build_number(game_version_); }

net::Identity Mod::identity() {
    net::Identity me;
    me.name = name_;
    me.shapes = shapes_;
    me.version = kVersion;
    me.game_build = game_build();
    if (outside_.content) modules_.ask("content", "table", [&] { me.content_hash = outside_.content(); });
    me.compat = compat(me.content_hash);
    me.install_id = install_;
    me.about = about();
    return me;
}

std::vector<u8> Mod::about() {
    std::vector<u8> said;
    if (outside_.about) modules_.ask("scene", "about", [&] { said = outside_.about(); });
    return said;
}

u16 Mod::port() { return u16(settings().number(key::kPort, net::kDefaultPort, 1024, 65535)); }

std::string Mod::why_not() { return why_no_game(); }

std::string Mod::why_no_game() {
    if (other_game_) return std::string("This mod is for version ") + kGameVersion + " of the game. You have " + game_version_ + ".";
    // Nobody could keep a score back that was made with others.
    if (no_gate_) return "There can be no game: the mod does not fit this version of H3VR2.";
    if (!network_->feature.on()) return "The network of the mod is switched off. More in the options.";
    if (outside_.content) {
        u64 table = 0;
        if (!modules_.ask("content", "table", [&] { table = outside_.content(); })) return "Without \"content\" there can be no game. More in the options.";
        if (table == 0) return "The game is still loading.";
    }
    std::string why;
    if (outside_.why_not) {
        const auto ask = [&] {
            if (const char* reason = outside_.why_not()) why = reason;
        };
        // Without it nobody would follow anybody.
        if (!modules_.ask("scene", "why not", ask)) return "Without \"scene\" there can be no game. More in the options.";
    }
    return why;
}

std::string Mod::doing() {
    std::string line;
    if (outside_.doing) modules_.ask("scene", "doing", [&] { line = outside_.doing(); });
    return line;
}

bool Mod::watching(net::PeerId player) {
    bool watches = false;
    if (outside_.watching) modules_.ask("scene", "who watches", [&] { watches = outside_.watching(player); });
    return watches;
}

bool Mod::in_own_run() {
    bool own = false;
    if (outside_.own_run) modules_.ask("scene", "own run", [&] { own = outside_.own_run(); });
    return own;
}

bool Mod::has_a_name() const { return !chosen_name().empty(); }

bool Mod::rename(const std::string& name) {
    // It is read out of the settings without what cannot be seen, and not at any length. Saved as he has found it, it stays there as he has written it, and so does what is said about it.
    settings().read_again();
    const bool untouched = name == chosen_name() && !COOP_MUT("saved_as_it_is_shown");
    if (!untouched && !COOP_MUT("the_new_name_has_the_shapes_of_the_old_one")) shapes_ = COOP_MUT("one_letter_more_is_another_name") ? letters::Shapes::Unsaid : letters::still_said(name, shapes_);
    // Both together, and as the page has shown them: what the file says by now can belong to a name that somebody has written there since the start.
    const bool kept = untouched ? settings().set(key::kName, settings().text(key::kName)) : settings().set({{key::kName, name}, {key::kNameShapes, letters::word_for(shapes_)}});
    if (name != name_ && !COOP_MUT("his_old_name_is_forgotten")) names_before_.push_back(name_);
    name_ = name;
    COOP_INFO("my player has another name%s", kept ? "" : ", but the settings cannot be written");
    if (control_) control_->rename({name_, shapes_});
    return kept;
}

bool Mod::own_body() const { return settings().flag(key::kOwnBody, true); }

bool Mod::show_own_body(bool on) {
    const bool kept = settings().set_flag(key::kOwnBody, on);
    tell_own_body();
    return kept;
}

void Mod::tell_own_body() {
    if (outside_.own_body) modules_.ask("bodies", "own body", [&] { outside_.own_body(own_body() && !listens_); });
}

run::Rules Mod::rules() {
    const app::Role role = modules_.role();
    const run::Rules there = role != app::Role::None && outside_.rules ? outside_.rules() : chosen_rules();
    if (role == app::Role::Client) return there;
    run::Rules mine = chosen_rules();
    if (role == app::Role::Host) mine.respawns_here = there.respawns_here;
    return mine;
}

bool Mod::set_friendly_fire(bool on) {
    const bool kept = settings().set_flag(key::kFriendlyFire, on);
    tell_rules();
    return kept;
}

bool Mod::set_respawns(run::Respawns respawns) {
    const bool kept = settings().set(key::kRespawns, run::word_for(respawns));
    tell_rules();
    return kept;
}

void Mod::tell_rules() {
    if (outside_.own_rules) modules_.ask("scene", "rules", [&] { outside_.own_rules(chosen_rules()); });
}

void Mod::before_first_game() {
    if (Settings own = own_number(folders_); own.hex(key::kInstall) != install_) {
        char text[20];
        std::snprintf(text, sizeof text, "%016llx", static_cast<unsigned long long>(install_));
        if (!own.set(key::kInstall, text)) COOP_WARN("the number of this headset cannot be kept: after the next start no host recognises it");
    }
    copy_the_saves();
}

void Mod::copy_the_saves() {
    if (std::exchange(saves_copied_, true) && !COOP_MUT("copies_for_every_game")) return;
    const double begin = seconds();
    const SaveCopy copy = copy_saves(folders_.saves, folders_.mod + "/coop-saves");
    constexpr const char* results[] = {"copied", "the last copy is still right", "there are none", "NOT copied"};
    COOP_INFO("saves: %s%s%s (%d files, %zu bytes, %.0f ms)", results[int(copy.result)], copy.note.empty() ? "" : ": ", copy.note.c_str(), copy.files, copy.bytes,
              (seconds() - begin) * 1e3);
}

// ---- a run that goes on another day

/// Whoever was in it before stays in it, behind those who are here now.
void Mod::note(Note n) {
    seen_run_ = n.run;
    const int mine = profile();
    if (mine < 0 || mine >= kProfiles) return COOP_WARN("notes: nobody knows which profile is played");
    n.profile = u8(mine);
    n.when = i64(std::time(nullptr));
    n.names.clear();
    n.about.clear();
    n.shapes.clear();
    n.addresses.clear();
    if (control_)
        for (const net::Peer& p : control_->players())
            if (!p.local && (n.hosted || p.id == net::kHostPeer)) n.names.push_back(p.name), n.about.emplace_back(p.about.begin(), p.about.end()), n.shapes.push_back(p.shapes);
    if (!n.hosted && control_) n.addresses = control_->host_places();
    const Note* const old = notes_.of(mine);
    if (old && old->run == n.run && old->hosted == n.hosted) {
        for (size_t i = 0; i < old->names.size(); i++)
            if (!n.is_with(old->names[i]) && (n.hosted || n.names.empty())) n.names.push_back(old->names[i]), n.about.push_back(old->about[i]), n.shapes.push_back(old->called(i).shapes);
        for (const net::Endpoint& e : old->addresses)
            if (std::find(n.addresses.begin(), n.addresses.end(), e) == n.addresses.end()) n.addresses.push_back(e);
    }
    COOP_INFO("notes: a run for %d, stage %d/%d, %s%s", int(n.players), n.biome, n.stage, n.hosted ? "hosted here" : "hosted by a friend", frame_.black ? "" : ", not settled yet");
    notes_.put(std::move(n), frame_.black);
}

const Note* Mod::noted() { return notes_.of(profile()); }

void Mod::forget(u64 run) {
    const Note* n = noted();
    if (!n || n->run != run || COOP_MUT("the_run_is_never_forgotten")) return;
    COOP_INFO("notes: that run is over");
    notes_.forget(n->profile, frame_.black);
}

void Mod::forget_profile(int profile) { notes_.forget_profile(profile, true); }

void Mod::renamed(const std::string& before, const letters::Name& now) {
    const Note* n = noted();
    if (!n || n->run != seen_run_ || !n->is_with(before)) return;
    Note fresh = *n;
    fresh.shapes.resize(fresh.names.size());
    for (size_t i = 0; i < fresh.names.size(); i++)
        if (fresh.names[i] == before) fresh.names[i] = now.text, fresh.shapes[i] = now.shapes;
    notes_.put(std::move(fresh), frame_.black);
}

/// The host of the game that runs is the one with whom the noted run was played.
bool Mod::with_the_noted_host() {
    const Note* n = noted();
    if (!n || n->hosted || !control_) return false;
    const std::vector<net::Endpoint> here = control_->host_places();
    return std::any_of(here.begin(), here.end(), [&](const net::Endpoint& e) { return std::find(n->addresses.begin(), n->addresses.end(), e) != n->addresses.end(); });
}

const Note* Mod::run_to_come_back_to() {
    const Note* n = noted();
    return n && !n->hosted ? n : nullptr;
}

void Mod::forget_that_run() {
    if (const Note* n = run_to_come_back_to()) forget(n->run);
}

/// Nor does anybody take him out of an attempt that counts for a leaderboard; or out of the grinder that takes him to one, or to a run of his own: he has
/// gone through that door, and what he was told there holds.
bool Mod::is_free() {
    if (!why_no_game().empty() || (attempt_counts() && !COOP_MUT("fetched_out_of_an_attempt")) || (in_own_run() && !COOP_MUT("fetched_out_of_his_own_run_by_the_note"))) return false;
    bool on_his_way = false;
    if (outside_.in_a_machine && !COOP_MUT("fetched_out_of_the_grinder")) modules_.ask("scene", "in a machine", [&] { on_his_way = outside_.in_a_machine(); });
    return !on_his_way;
}

net::SearchConfig Mod::search_config() {
    net::SearchConfig c;
    c.compat = identity().compat;
    if (const u16 own = port(); own != net::kDefaultPort) c.ports.push_back(own);
    c.networks = networks();
    return c;
}

void Mod::look_after_the_run(double now) {
    const session::State state = control_->state();
    const bool idle = state == session::State::Idle || state == session::State::Searching;
    reunion_.update(now, idle);
    if (sets_out_ && !modules_.asleep()) {
        sets_out_ = false;
        if (const std::string why = set_out(); !why.empty()) tell(why);
    }
    // His own run has ended in the middle: the game has nothing of it any more, and would have gone on with one that it had saved.
    const Note* n = noted();
    if (!n || !n->hosted || n->run == seen_run_ || cut_off_told_ || !(idle || state == session::State::Hosting) || n->world.empty() || !is_free()) return;
    cut_off_told_ = true;
    tell("Your run" + (n->names.empty() ? std::string() : " with " + net::short_name(n->called(0))) + " was cut off. The co-op panel goes on with it.");
}

std::string Mod::go_on() {
    const Note* n = noted();
    if (!n) return "That run is over.";
    if (n->world.empty() || !outside_.set_out) return "This version of the mod cannot go on with that run.";
    std::string why = why_no_game();
    if (why.empty() && in_own_run()) why = "You are in the middle of a run of your own.";
    if (!why.empty()) return why;
    if (!modules_.asleep() || COOP_MUT("goes_on_asleep")) return set_out();
    sets_out_ = true;  // it is awake in the next frame
    return {};
}

std::string Mod::set_out() {
    const Note* n = noted();
    if (!n) return "That run is over.";
    std::string why;
    const bool his = n->hosted;
    const std::vector<u8> world = n->world;
    if (!modules_.ask("scene", "go on", [&] { why = outside_.set_out(world); })) return "Without \"scene\" there can be no game. More in the options.";
    if (why.empty() && !his) reunion_.stop();  // it is his own now
    return why;
}

/// Somebody plays a noted run alone: a guest who has gone on with it by himself, or its host when the others have left. When it is saved, or over, "scene" strikes the note, and nobody goes
/// on with it any more or is taken along. Where the mod has slept nobody does, so it goes as soon as he has come out of that run.
void Mod::see_whether_it_is_over() {
    if (slept_in_ == 0 || in_own_run()) return;
    const u64 run = std::exchange(slept_in_, 0);
    if (!COOP_MUT("asleep_it_is_never_over")) forget(run);
}

/// The game leaves it to the system when a file reaches the disk. After a level that is too late: he may take the headset off and let the battery run out.
void Mod::put_saves_on_the_disk() {
    if (frame_.black) notes_.settle();
    if (!std::exchange(settle_saves_, false)) return;
    const int mine = profile();
    if (mine < 0) return;
    const double begin = seconds();
    int there = 0;
    for (const char* name : kSavesOfALevel) there += files::settle(folders_.saves + "/Profile" + std::to_string(mine) + "/footlong.base/" + name + ".json.gz");
    COOP_INFO("saves: %d files are on the disk (%.0f ms)", there, (seconds() - begin) * 1e3);
}

// ---- hosts

void Mod::asked_for(const net::Endpoint& host) {
    COOP_INFO("session: asking a host %s", way_to(host, networks()));
    settings().set(key::kLastHost, net::typed_text(host));
}

void Mod::played_with(const net::Endpoint& host, const letters::Name& name) {
    const std::string before = settings().text(key::kRecent);
    std::vector<RecentHost> hosts = read_recent(before);
    remember(hosts, {host, name.text, name.shapes});
    const std::string now = write_recent(hosts);
    if (now != before) settings().set(key::kRecent, now);  // not a file for every game with the same friend
}

std::vector<RecentHost> Mod::recent_hosts() const {
    std::vector<RecentHost> hosts = read_recent(settings().text(key::kRecent));
    if (!hosts.empty()) return hosts;
    // He has played before this list was kept.
    const auto last = net::parse_endpoint(settings().text(key::kLastHost));
    if (last && net::is_single_machine(*last) && !COOP_MUT("nobody_from_before_the_list")) hosts.push_back({*last});
    return hosts;
}

std::unique_ptr<SessionUser> Mod::game_started(net::Session& session, app::Role role) {
    std::unique_ptr<Game> game = outside_.make_game(session, modules_, rules_);
    if (!game) return nullptr;
    COOP_INFO("role: %s, player %u", role == app::Role::Host ? "host" : "guest", unsigned(session.local_id()));
    rest_.session_begins();
    slept_in_ = 0;  // others can be in it again
    if (modules_.asleep()) wake_up();
    game_since_ = seconds();
    proven_ = false;
    if (!std::exchange(gets_back_in_, false) || COOP_MUT("a_gap_is_a_beginning")) journal_.begins_anew();
    modules_.session_started(role, game->registry());
    return game;
}

void Mod::game_ended() {
    his_game_ = with_the_noted_host();  // now it can still be asked
    if (!COOP_MUT("the_last_minute_is_not_told")) guard(core_, "log", [&] { tell_numbers(seconds()); });
    modules_.session_ended();
    gets_back_in_ = session::state() == session::State::Reconnecting;
    if (!gets_back_in_) journal_.begins_anew();
}
bool Mod::ready_to_leave() { return modules_.ready_to_leave(); }
void Mod::tell(const std::string& text) { app::toast("Co-op", text.c_str()); }

// ---- what is not shared

Lacks Mod::mine() {
    Lacks lacks;
    for (size_t i = 0; i < modules_.count(); i++) {
        const Modules::State state = modules_.state(i);
        if (state.off == Off::No) continue;
        lacks.off |= missed_by_others(state.name);
        if (!state.can_return) lacks.for_good |= missed_by_others(state.name);
    }
    return lacks;
}

bool Mod::off_after_a_crash(const std::string& feature) {
    const size_t i = modules_.index_of(feature);
    return i < modules_.count() && (modules_.state(i).off == Off::Crashed || modules_.state(i).off == Off::CrashedAgain);
}

rep::PeerId Mod::self() { return app::self(); }
rep::PeerPhase Mod::phase(rep::PeerId peer) { return modules_.registry() ? modules_.registry()->phase(peer) : rep::PeerPhase::Absent; }

letters::Name Mod::name(rep::PeerId peer) {
    const net::Peer* player = session::player(peer);
    return player ? player->called() : letters::Name{"somebody"};
}

void Mod::send(rep::PeerId to, Bytes bytes) { app::registry().send_event(rep::kNoEntity, game::kMissing, bytes, rep::Audience::one(to), rep::Delivery::Ordered); }
void Mod::tell(const Sentence& s) { app::toast(s.title.c_str(), s.text.c_str()); }

// ---- session.hpp

namespace session {

namespace {
SessionControl* control() { return g_mod ? g_mod->session() : nullptr; }
}  // namespace

State state() { return control() ? control()->state() : State::Idle; }
void host() {
    if (control()) control()->host();
}
void join(const std::string& address) {
    if (control()) control()->join(address);
}
void leave(const std::string& why) { leave_like(Leave::Own, why); }
void leave_like(Leave how, const std::string& why) {
    if (control()) control()->leave(why, how);
}
void stop_waiting() {
    if (control()) control()->stop_waiting();
}
void kick(net::PeerId player) {
    if (control()) control()->kick(player);
}
void search(bool on) {
    if (control()) control()->search(on);
}
std::span<const net::Peer> players() { return control() ? control()->players() : std::span<const net::Peer>(); }
const net::Peer* player(net::PeerId id) {
    for (const net::Peer& p : players())
        if (p.id == id) return &p;
    return nullptr;
}
u64 lasting_id(net::PeerId player) { return control() ? control()->lasting_id(player) : 0; }
void note(Note run) {
    if (g_mod) g_mod->note(std::move(run));
}
const Note* noted() { return g_mod ? g_mod->noted() : nullptr; }
void forget(u64 run) {
    if (g_mod) g_mod->forget(run);
}
const std::vector<u8>* kept() { return g_mod ? g_mod->kept() : nullptr; }
void keep(std::vector<u8> bytes) {
    if (g_mod) g_mod->keep(std::move(bytes));
}
void plays(u64 run) {
    if (control()) control()->plays(run);
}
u64 joined_for() { return control() ? control()->joined_for() : 0; }
void copy_saves() {
    if (g_mod) g_mod->copy_the_saves();
}
void settle_saves() {
    if (g_mod) g_mod->settle_saves();
}
bool offline() { return control() && control()->offline(); }
void announce_silence(double for_seconds) {
    if (control()) control()->announce_silence(for_seconds);
}

}  // namespace session
}  // namespace coop::mod
