// The feature "scene" as the mod sees it, and what the other features ask about scenes.
// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/Audio.hpp"
#include "gen/Footlong/Pause.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/SosigExtruder.hpp"
#include "gen/Footlong/SosigGrinder.hpp"
#include "gen/Footlong/TimeManager.hpp"
#include "gen/Footlong/ViewFade.hpp"
#include "gen/Footlong/WorkOrderManager.hpp"
#include "gen/Footlong/WorkOrderManager_WorkOrderSaveData.hpp"
#include "il2/il2.hpp"

#include "game/scene/scene.hpp"

#include <cstdio>
#include <utility>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/bodies/bodies.hpp"
#include "game/scene/glue/hooks.hpp"
#include "game/scene/glue/stage.hpp"
#include "game/schema.hpp"
#include "mod/module.hpp"

namespace coop::scene {

namespace app = mod::app;
using glue::Stage;
using glue::Watch;

namespace {

class SceneModule final : public mod::Module {
public:
    SceneModule() : Module("scene", {}, {game::kExitAsk, game::kSlowAsk}), s_(glue::make_stage(feature)) {}

    // ---- life
    void install() override { glue::install_hooks(feature); }
    void session_started() override { s_.core.session_started(app::is_host(), app::registry()); }
    void session_ended() override {
        s_.core.session_ended();
        s_.machines.alone();
        keep_time();
    }
    void world_opened() override { s_.core.world_opened(); }
    void scene_ready() override {
        s_.look();
        visit_ = s_.watch.scene().visit;
    }
    void scene_leaving() override {
        if (s_.watch.stands()) {
            // It is not the scene that goes but this feature. Or the next scene has begun, and a hook was there before us.
            if (s_.watch.scene().visit == visit_) s_.let_go();
            return;
        }
        s_.machines.new_scene();
        s_.level.new_scene();
        s_.body.new_scene();
        s_.death_screen.new_scene();
    }

    // ---- asleep
    bool can_rest(bool between) override {
        // The run that the game has is still the host's. It goes as soon as he is in his own hub, and until then nobody may save it.
        if (!s_.core.saves_run() && !COOP_MUT("the_hosts_run_stays")) return false;
        if ((s_.core.sets_out() || s_.core.owes_him()) && !COOP_MUT("falls_asleep_on_the_way")) return false;
        if (between) return true;
        const Seen now = s_.port.look();
        return !loading() && !in_a_machine() && !now.loading && !now.dead && !now.resetting && !now.grinding && !s_.body.taken() && !s_.core.dark() && !s_.core.going_home();
    }
    bool rest() override {
        s_.begin_anew();  // or an answer would come from a look that is long over
        s_.level.look_again();
        return s_.machines.give_models_back();
    }

    void event(rep::Entity*, rep::EventKind kind, Bytes bytes, rep::PeerId from, double) override { s_.core.event(kind, bytes, from); }

    // ---- frame
    void update(const mod::Frame& frame) override {
        const bool session = app::role() != app::Role::None;
        s_.look();
        s_.machines.frame(frame.now, session);
        if (s_.watch.built(frame.now, frame.number) && s_.level.look_around() && !COOP_MUT("whom_he_freed_asleep_stays_locked_up"))
            for (const std::string& flag : s_.level.freed()) s_.core.is_free(flag);  // before the mod was awake
        after_the_tube(session);

        s_.core.update(frame.now);
        be_a_ghost();

        keep_time();
        take_care(session);
        s_.death_screen.show(s_.core.death(), s_.core.watched(), frame.now);
        s_.exit_call.update(s_.core.run_view(), s_.core.seen().gate_ahead);
        s_.machines.keep_tubes(s_.core.places());
        show_the_others(session);
        // A line in the log is not worth anything of the above.
        guard(feature, "a line about the level", [&] { s_.report.update(s_.core, s_.watch.built(frame.now, frame.number), app::is_host(), frame.now); });
    }

    void numbers(std::string& line) override {
        const Seen& seen = s_.core.seen();
        char text[200];
        std::snprintf(text, sizeof text, "%s visit %u, step %s, world %u, level %d, phase %d, tubes %zu, deaths %d%s%s", std::string(seen.scene.substr(seen.scene.rfind('/') + 1)).c_str(), seen.visit,
                      name(s_.core.step()), unsigned(s_.core.world_here()), int(seen.level), int(s_.core.run_view().phase), s_.core.places().count, s_.core.deaths(), s_.core.dark() ? ", dark" : "",
                      s_.machines.ready() ? "" : ", without machines");
        line = text;
    }

private:
    /// The game writes the exit of a tube down as the way back, with a direction that means nothing.
    void after_the_tube(bool session) {
        const bool in = s_.machines.in_tube();
        if (in && session) s_.body.fetch_hands();
        if (std::exchange(in_tube_, in) && !in && session)
            if (const auto way = s_.machines.way_out()) s_.body.straighten_way_back(*way);
    }

    /// Whoever is dead is not there for the game, and does nothing: from the frame after his death until he is on his feet.
    void be_a_ghost() {
        const run::Death death = s_.core.death();
        const bool ghost = death.dead && !death.stock && !s_.core.seen().loading && glue::rig() != nullptr;
        s_.ghost.update(ghost, ghost && s_.core.haunts());
        if (!ghost) return;
        if (!COOP_MUT("a_watcher_is_cleaned_by_the_gate")) s_.level.gates_wait();
        if (!s_.body.holds() || COOP_MUT("a_dead_hand_holds_on")) return;
        s_.body.open_hands();
        s_.core.look_for_cards();
    }

    // As it is now: the core may have begun it in this frame, after its look.
    /// A tube or a grinder has him, and takes care of his eyes.
    bool a_machine_has_him() const {
        if (COOP_MUT("judges_by_the_last_look")) return s_.core.seen().in_tube || s_.core.seen().grinding;
        return s_.machines.in_tube() || s_.machines.grinding() || s_.body.fading(app::frame().now);
    }
    /// The game puts him on his feet somewhere, for some frames. What he sees of it is up to us.
    bool resetting() const { return COOP_MUT("judges_by_the_last_look") ? s_.core.seen().resetting : glue::rig()->IsResetting_backing(); }

    /// Whatever has taken sight and movement from him: somebody gives them back.
    void take_care(bool session) {
        const Seen& seen = s_.core.seen();
        if (!glue::rig() || a_machine_has_him()) return void(lost_since_ = -1);
        if (s_.core.dark() && !(resetting() && COOP_MUT("sees_where_he_is_put"))) {
            lost_since_ = -1;
            return s_.body.hold();
        }
        if (resetting()) return void(lost_since_ = -1);
        if (seen.dead) {
            if (s_.core.death().dead && !s_.core.death().stock && !seen.loading && !s_.core.haunts()) s_.body.lie();
            return;
        }
        if (!s_.body.taken() || seen.loading || !(session || s_.core.going_home())) return;
        // A grinder has had him, and he is still there: under the floor. His tube comes, or nobody has thought of it.
        s_.body.hold();
        if (s_.core.arriving()) return void(lost_since_ = -1);
        if (lost_since_ < 0) lost_since_ = app::frame().now;
        if (app::frame().now - lost_since_ < 3) return;
        COOP_WARN("scene: a grinder has had my player for nothing");
        s_.body.revive();
        lost_since_ = -1;
    }

    /// The pause menu stops the world for a player alone, and only then. It can be open when that changes.
    void keep_time() {
        const bool stops = s_.core.stops_time();
        auto* time = ::game::TimeManager::_instance().get();
        auto* audio = ::game::Audio::_instance().get();
        if (!stops && ::game::TimeManager::Paused()) {
            ::game::TimeManager::Paused() = false;
            if (il2::alive(audio)) audio->ResumeAllSounds();
        } else if (stops && !stopped_ && ::game::Pause::_pauseCount() > 0) {
            if (il2::alive(time)) time->Pause();
            if (il2::alive(audio)) audio->PauseAllSounds();
        }
        stopped_ = stops;
    }

    void show_the_others(bool session) {
        for (rep::PeerId peer = 0; session && peer < rep::kMaxPeers; peer++) {
            const bodies::RemotePlayer* other = bodies::other(peer);
            if (other == nullptr) s_.machines.hide(peer);
            else s_.machines.show(peer, s_.core.show_of(peer), {other->feet, axis_angle({0, 1, 0}, other->yaw)});
        }
    }

    Stage& s_;
    u32 visit_ = 0;  // the one of the last scene_ready()
    bool in_tube_ = false, stopped_ = true;
    double lost_since_ = -1;
};

/// Asked in every frame while the panel is open.
bool introduced() {
    static il2::Handle<il2::String> last_step;
    if (!last_step) last_step = il2::new_string("extref://footlong.base/wo_007_followyournewfriend");
    ::game::WorkOrderManager* m = ::game::WorkOrderManager::_instance();
    ::game::WorkOrderManager_WorkOrderSaveData* save = il2::alive(m) ? m->SaveData().get() : nullptr;
    auto* done = save ? save->CompletedWorkOrdersRefs_backing().get() : nullptr;
    return done && done->Contains(last_step.get());
}

}  // namespace

const Scene& current() {
    static const Scene none;
    Stage* s = glue::any_stage();
    if (s == nullptr) return none;
    s->look();
    return s->watch.scene();
}

rep::WorldId world_here() { return glue::stage() ? glue::stage()->core.world_here() : rep::WorldId(0); }

bool loading() {
    if (current().kind == Kind::None || Watch::loading()) return true;
    if (current().kind == Kind::Facility) {
        const LevelState level = Watch::level();
        if (level != LevelState::Playing && level != LevelState::Finished) return true;
    }
    return glue::stage() && glue::stage()->core.arriving();
}

bool in_a_machine() {
    const auto active = [](auto* all) {
        if (all)
            for (auto&& one : *all)
                if (auto* machine = one.get(); il2::alive(machine) && machine->playerState().active) return true;
        return false;
    };
    return active(::game::SosigExtruder::All().get()) || active(::game::SosigGrinder::All().get());
}

bool black() {
    const LevelState level = Watch::level();
    if (level == LevelState::Building || level == LevelState::Built) return true;  // behind the loading screen
    const Color view = ::game::ViewFade::currentColor();
    return view.a > 0.98f && view.r + view.g + view.b < 0.05f;
}

bool built() {
    Stage* s = glue::any_stage();
    if (s == nullptr) return false;
    s->look();
    return s->watch.built(app::frame().now, app::frame().number);
}

bool ghost() { return glue::stage() && glue::stage()->ghost.on(); }
bool only_passes() { return glue::stage() && glue::stage()->core.only_passes(); }
bool blocks_spawns() { return glue::stage() && glue::stage()->core.blocks_spawns(); }
bool hides_body(rep::PeerId peer) { return glue::stage() && glue::stage()->core.hides_body(peer); }
std::optional<Birth> birth(rep::PeerId peer) { return glue::stage() ? glue::stage()->core.birth(peer) : std::nullopt; }
std::string_view status() { return glue::stage() ? glue::stage()->core.status() : std::string_view(); }

const char* no_session_now() {
    if (glue::stage() == nullptr) return "Without \"scene\" there can be no game. More in the options.";
    // A common run that goes on: its session has to be there before the level is made.
    if (glue::stage()->core.goes_on() && Watch::loading()) return nullptr;
    const Kind here = current().kind;
    // Behind the start screen nobody has a save yet that could say anything.
    const bool plays = here != Kind::None && here != Kind::Start && !loading();
    return why_no_session(here, here != Kind::Start && loading(), !plays || introduced());
}

/// Not what the core has seen last: that sleeps while the panel asks.
bool in_own_run() {
    const Kind here = current().kind;
    return glue::stage() && app::role() != app::Role::Client && (here == Kind::Facility || here == Kind::Scoreboard) && glue::stage()->core.saves_run();
}

bool plays_the_noted_run() { return glue::stage() && glue::stage()->core.plays_the_noted_run(); }

std::vector<u8> about() { return glue::stage() ? glue::stage()->core.about() : std::vector<u8>(); }

bool has_not_found(rep::PeerId guest, std::string_view flag) { return glue::stage() && app::is_host() && glue::stage()->core.has_not_found(guest, flag); }

std::string set_out(Bytes world) { return glue::stage() ? glue::stage()->core.set_out(world) : "Without \"scene\" there can be no game. More in the options."; }

std::unique_ptr<mod::Module> make_module() { return std::make_unique<SceneModule>(); }

}  // namespace coop::scene
