// The feature "scores" as the mod sees it. It is awake always: whoever plays alone without the mod shall read as well what is not sent, and it
// changes nothing of the game when everything counts.
#include "gen/Footlong.Content.Definitions/SceneDef.hpp"
#include "gen/Footlong/ChallengeDefinition.hpp"
#include "gen/Footlong/ChallengeSelectionPanel.hpp"
#include "gen/Footlong/DailyRun_DailyRunExtension.hpp"
#include "gen/Footlong/FacilityDailyRunStatus.hpp"
#include "gen/Footlong/FacilityDailyRunStatus_StatStatus.hpp"
#include "gen/Footlong/FacilityGameMode.hpp"
#include "gen/Footlong/FacilityPanel.hpp"
#include "gen/Footlong/FacilityPanelScreen.hpp"
#include "gen/Footlong/FacilityScoreboard.hpp"
#include "gen/Footlong/LeaderboardDisplay.hpp"
#include "gen/Footlong/SandboxPanel.hpp"
#include "gen/Footlong/SceneSettings.hpp"
#include "il2/il2.hpp"

#include "game/run/daily.hpp"
#include "game/scene/scene.hpp"
#include "game/scores/glue/game_port.hpp"
#include "game/scores/glue/words.hpp"
#include "game/scores/scores.hpp"
#include "mod/mod.hpp"

namespace coop::scores {

namespace app = mod::app;
using il2::Flow;
using il2::Hook;
using il2::Order;

namespace {

/// As the game compares them when a challenge begins.
bool is_this_scene(::game::SceneDef* scene) {
    ::game::SceneSettings* here = ::game::SceneSettings::_current();
    ::game::SceneDef* def = il2::alive(here) ? here->get_SceneDef() : nullptr;
    return il2::alive(def) && il2::alive(scene) && il2::to_utf8(def->_sceneGuid()) == il2::to_utf8(scene->_sceneGuid());
}

DayIs day_is(::game::FacilityDailyRunStatus_StatStatus status) {
    using Is = ::game::FacilityDailyRunStatus_StatStatus;
    return status == Is::PlayedFinished ? DayIs::Finished : status == Is::PlayedUnfinished ? DayIs::Unfinished : status == Is::Unplayed ? DayIs::Unplayed : DayIs::Missed;
}

class ScoresModule final : public mod::Module {
public:
    explicit ScoresModule(mod::Mod& mod)
        : Module("scores"), port_(mod, feature, [this](const panel::Command& c) { core_.press(c); }), core_({mod.rest(), mod.book(), mod.gate()}, port_), words_(core_) {
        feature = always_awake("scores");
    }

    void install() override {
        // The last to be asked: whoever has refused has said why.
        const auto door = [this](auto* terminal, auto& known, const Way& way, Flow<void>& flow) {
            if (flow.skipped()) return;
            known = terminal;
            if (!core_.at_door(way)) flow.skip();
        };
        Hook<::game::FacilityPanel::M::GoToFacility_Config_FacilityGameMode>::before(
            feature,
            [this, door](::game::FacilityPanel* panel, ::game::FacilityRun_Config*& run, ::game::FacilityGameMode*& mode, Flow<void>& flow) {
                if (!run) return;  // his page is not ready any more, and the game says so with a sound
                if (!il2::alive(mode) || !il2::is<::game::DailyRun_DailyRunExtension>(mode->extension().get()) || !il2::alive(panel->_currentScreen().get())) return;
                const i32 day = ::game::DailyRun_DailyRunExtension::CurrentDailyRunDayIndex();
                door(panel, port_.bunkers, {.door = Door::Daily, .day = day, .again = run::plays_day_again(day)}, flow);
            },
            Order::Last);
        Hook<::game::SandboxPanel::M::GoToDestination>::before(
            feature,
            [this, door](::game::SandboxPanel* panel, Flow<void>& flow) {
                ::game::SceneDef* scene = panel->_currentSceneDef();
                if (panel->_grinding() || !il2::alive(scene) || !scene::has_board(il2::to_utf8(scene->RefId()._refId))) return;
                door(panel, port_.ranges, {.door = Door::Range}, flow);
            },
            Order::Last);
        Hook<::game::ChallengeSelectionPanel::M::StartChallenge>::before(
            feature,
            [this, door](::game::ChallengeSelectionPanel* panel, Flow<void>& flow) {
                ::game::ChallengeDefinition* challenge = panel->_challenge();
                if (il2::alive(challenge)) door(panel, port_.challenges, {.door = Door::Challenge, .loads = !is_this_scene(challenge->sceneDef())}, flow);
            },
            Order::Last);
        Hook<::game::LeaderboardDisplay::M::UpdateDisplay>::after(feature, [this](::game::LeaderboardDisplay* list) { words_.list_shown(list); });
        Hook<::game::FacilityScoreboard::M::Start>::after(feature, [](::game::FacilityScoreboard* results) {
            if (app::day_again()) glue::Words::no_experience(results);
        });
        Hook<::game::FacilityDailyRunStatus::M::SetStatus>::after(
            feature, [this](::game::FacilityDailyRunStatus* page, ::game::FacilityDailyRunStatus_StatStatus& status, il2::Nullable<i32>&) { words_.day_shown(page, day_is(status)); });
    }

    void scene_leaving() override {
        core_.scene_leaving();
        port_.scene_leaving();
        words_.scene_leaving();
    }

    void update(const mod::Frame& frame) override {
        port_.walk();
        Core::Now now;
        now.sheet_stands = port_.sheet_stands();
        now.guest = app::is_client();
        now.in_a_range = now.guest && !frame.black && app::in_world() && scene::has_board(scene::current().ref);
        core_.update(now);
    }

private:
    glue::GamePort port_;
    Core core_;
    glue::Words words_;
};

}  // namespace

std::unique_ptr<mod::Module> make_module(mod::Mod& mod) { return std::make_unique<ScoresModule>(mod); }

}  // namespace coop::scores
