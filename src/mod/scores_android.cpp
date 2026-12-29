#if defined(__ANDROID__) && defined(__aarch64__)  // in the game; tests/mod/bionic.ps1 is Android on a PC

// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/SceneDef.hpp"
#include "gen/Footlong/DailyRun_DailyRunExtension.hpp"
#include "gen/Footlong/ExperienceManager.hpp"
#include "gen/Footlong/ExperienceManager_ExperienceSaveData.hpp"
#include "gen/Footlong/FLSceneManager.hpp"
#include "gen/Footlong/Facility.hpp"
#include "gen/Footlong/FacilityGameMode.hpp"
#include "gen/Footlong/FacilityRun.hpp"
#include "gen/Footlong/FacilityRun_Config.hpp"
#include "gen/Footlong/FacilityScoreboard.hpp"
#include "gen/Footlong/Facility_GameState.hpp"
#include "gen/Footlong/OnlineServices.hpp"
#include "gen/Footlong/SaveManager.hpp"
#include "il2/il2.hpp"

#include "mod/scores_android.hpp"

#include <utility>

#include "base/mutation.hpp"
#include "game/run/run.hpp"
#include "game/scene/scene.hpp"
#include "mod/mod.hpp"

namespace coop::mod {

namespace {

/// Of the run that the game has now. Null: none.
::game::FacilityGameMode* mode() {
    ::game::FacilityRun* run = ::game::Facility::Run_backing();
    ::game::FacilityGameMode* mode = run && run->config() ? run->config()->GetMode() : nullptr;
    return il2::alive(mode) ? mode : nullptr;
}
::game::FacilityGameModeExtension* extension() {
    ::game::FacilityGameMode* const now = mode();
    return now ? now->extension().get() : nullptr;
}

/// For as long as this lives this mode is one of those that give no experience. It is the game's own, for every run, and lives as long as the game.
struct WithoutExperience {
    explicit WithoutExperience(::game::FacilityGameMode* of) : mode(of), before(std::exchange(of->earnXP(), false)) {}
    ~WithoutExperience() { mode->earnXP() = before; }
    WithoutExperience(const WithoutExperience&) = delete;
    il2::Handle<::game::FacilityGameMode> mode;
    const bool before;
};

void install_gate(Feature& scores, ScoreGate& gate) {
    // All three boards that the game knows come through here.
    il2::Hook<::game::OnlineServices::M::SendDynamicLeaderboardScore>::before(scores, [&gate](il2::String*& board, i64& score, il2::Action<>*&, il2::Flow<void>& flow) {
        if (!gate.lets_out([&] { return il2::to_utf8(board); }, score, !scene::only_passes())) flow.skip();
    }, il2::Order::Last);
    il2::Hook<::game::ExperienceManager::M::AwardExperience>::before(scores, [&gate](i32&) {
        ::game::ExperienceManager* manager = ::game::ExperienceManager::_instance();
        ::game::ExperienceManager_ExperienceSaveData* save = il2::alive(manager) ? manager->get_SaveData() : nullptr;
        if (save) gate.gains(::game::SaveManager::_currentProfileIndex(), save->Experience_backing());
    });
    // This is where the experience for a level is given, and nowhere else, and where it is worked out what the results show of it. In a mode that gives none the game
    // leaves out both, with the bar for it. Everything else that the results give stays.
    using Results = il2::Hook<::game::FacilityScoreboard::M::Start>;
    Results::before(scores, [](::game::FacilityScoreboard* results, il2::Flow<void>& flow) {
        ::game::FacilityGameMode* const daily = app::day_again() ? mode() : nullptr;
        if (daily == nullptr) return;
        const WithoutExperience none(daily);
        // What it throws ends here, as it ends in the engine when the game alone throws it. Out of this callback it would have the game's function run once more, with
        // experience.
        try {
            Results::original(results);
        } catch (const il2::Error& e) {
            if (COOP_MUT("the_results_run_twice")) throw;
            COOP_ERROR("scores: the results do not come to their end: %s", e.what());
        }
        flow.skip();
    });
}

Outside::Place next_scene() {
    ::game::SceneDef* scene = ::game::FLSceneManager::_loadingScene();
    if (!il2::alive(scene)) scene = ::game::FLSceneManager::_currentScene();  // the same once more, past the game's own way
    const std::string ref = il2::alive(scene) ? il2::to_utf8(scene->RefId()._refId) : std::string();
    const scene::Kind kind = scene::kind_of(ref);
    return {kind == scene::Kind::Scoreboard, scene::has_board(ref) || (kind == scene::Kind::Facility && extension() != nullptr)};
}

/// In whatever way he has come into the level: the game writes the day of a daily run into one place.
Outside::Day day_played() {
    ::game::Facility* level = ::game::Facility::_instance();
    if (!il2::alive(level)) return {true, 0};
    if (level->State_backing() == ::game::Facility_GameState::Loading) return {};
    if (!il2::is<::game::DailyRun_DailyRunExtension>(extension())) return {true, 0};
    const bool of_another = run::level_here().run != 0 && !scene::in_own_run(), passes = scene::only_passes();  // (asleep there is nobody else)
    return {passes || !scene::in_a_machine(), ::game::DailyRun_DailyRunExtension::CurrentDailyRunDayIndex(), of_another, passes};
}

}  // namespace

void link_scores(Outside& outside) {
    outside.install_gate = install_gate;
    outside.next_scene = next_scene;
    outside.day_played = day_played;
}

}  // namespace coop::mod

#endif
