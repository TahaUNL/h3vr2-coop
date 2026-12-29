// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/FacilityFlagDef.hpp"
#include "gen/Footlong.Content.System/ExternalReference_1.hpp"
#include "gen/Footlong.Damage/DamageSummary.hpp"
#include "gen/Footlong/Facility.hpp"
#include "gen/Footlong/FacilityGameMode.hpp"
#include "gen/Footlong/FacilityLevelExit.hpp"
#include "gen/Footlong/FacilityLevelExit_Destination.hpp"
#include "gen/Footlong/FacilityPanel.hpp"
#include "gen/Footlong/FacilityRun.hpp"
#include "gen/Footlong/FacilityRun_Config.hpp"
#include "gen/Footlong/FacilityRun_Level.hpp"
#include "gen/Footlong/FacilityScore.hpp"
#include "gen/Footlong/FacilityScoreDisplay.hpp"
#include "gen/Footlong/FacilityScoreTracker.hpp"
#include "gen/Footlong/FacilityScoreboard.hpp"
#include "gen/Footlong/FacilitySpawnRoom_StartingEquipment.hpp"
#include "gen/Footlong/FlagManager.hpp"
#include "gen/Footlong/GridLevelGenerator.hpp"
#include "gen/Footlong/LaserGridRandomizer.hpp"
#include "gen/Footlong/LootPoint.hpp"
#include "gen/Footlong/RandomPlacement.hpp"
#include "gen/Footlong/SosigGrinder.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/fast.hpp"
#include "il2/il2.hpp"

#include "game/run/glue/hooks.hpp"

#include <cmath>
#include <string>

#include "game/run/glue/daily.hpp"
#include "game/run/glue/larger.hpp"
#include "game/scene/glue/stage.hpp"
#include "mod/module.hpp"
#include "mod/session.hpp"

namespace coop::run::glue {

using il2::Flow;
using il2::Hook;
using scene::LevelState;
using scene::glue::Stage;
using scene::glue::stage;
using scene::glue::Watch;
using ::game::FacilityScore;

namespace {

void install_panel(Feature& feature) {
    // Before the panel takes the money and makes a run.
    Hook<::game::FacilityPanel::M::GoToFacility_Config_FacilityGameMode>::before(
        feature, [](::game::FacilityPanel*, ::game::FacilityRun_Config*&, ::game::FacilityGameMode*& mode, Flow<void>& flow) {
            if (stage() && !stage()->core.on_panel(day_of(mode))) flow.skip();
        });
    using Board = ::game::FacilityScoreboard;
    const auto button = [](bool quits) {
        return [quits](Board*, Flow<void>& flow) {
            if (stage() && !stage()->core.on_scoreboard_button(quits)) flow.skip();
        };
    };
    Hook<Board::M::ButtonContinue>::before(feature, button(false));
    Hook<Board::M::ButtonExitToHub>::before(feature, button(false));
    Hook<Board::M::ButtonRestartRun>::before(feature, button(false));
    Hook<Board::M::ButtonQuitToMenu>::before(feature, button(true));
}

void install_ends(Feature& feature) {
    // All levers of all exits come here.
    Hook<::game::SosigGrinder::M::GrindPlayer>::before(feature, [](::game::SosigGrinder* grinder, Flow<void>& flow) {
        Stage* s = stage();
        if (s == nullptr || scene::glue::facility() == nullptr) return;
        const auto exit = Level::exit_of(grinder);
        if (exit && !s->core.on_exit_lever(*exit)) flow.skip();
    });
    // The net behind it, when a grinder has had him all the same.
    Hook<::game::FacilityLevelExit::M::PlayerEntered>::before(feature, [](::game::FacilityLevelExit* exit, Flow<void>& flow) {
        Stage* s = stage();
        if (s == nullptr) return;
        Exit to{.to_hub = exit->destination() == ::game::FacilityLevelExit_Destination::Hub};
        if (!to.to_hub) {
            ::game::FacilityRun_Level* level = exit->otherLevel();
            if (level == nullptr) return;  // the game only complains
            to.stage = {level->pointer().biome, level->pointer().stage};
        }
        if (!s->core.on_exit_entered(to)) flow.skip();
    });
    Hook<::game::Facility::M::PlayerDied>::before(feature, [](::game::Facility*, ::game::DamageSummary& by, Flow<void>& flow) {
        Stage* s = stage();
        if (s == nullptr || s->core.on_player_died()) return;
        s->level.died(by);
        flow.skip();
    });
}

/// In a level that is generated right now.
bool generating() { return Watch::level() == LevelState::Building; }

void install_generation(Feature& feature) {
    // Whether somebody is locked up in the level is in everybody's save. What the host has said for all counts, on his own machine too. And whatever a
    // generator has been told is noted: a session can begin later in this level, also when "scene" is off right now.
    Hook<::game::FlagManager::M::GetFlagValue>::after(feature, [](::game::FacilityFlagDef*& flag, i32& value) {
        Stage* s = scene::glue::any_stage();
        if (s == nullptr || !generating() || !il2::alive(flag)) return;
        const std::string name = il2::to_utf8(flag->RefId()._refId);
        s->look();
        if (stage())
            if (const auto told = s->core.flag(name)) value = *told;
        s->level.flag_was_asked(name, value);
    });
    // They draw their type before the generator has given them their seed, so every machine would get another one.
    using Lasers = ::game::LaserGridRandomizer;
    Hook<Lasers::M::Start>::before(feature, [](Lasers* lasers, Flow<void>& flow) {
        Stage* s = stage();
        if (s == nullptr || mod::app::role() == mod::app::Role::None || lasers->random() || !generating()) return;
        s->level.lasers_wait(lasers);
        flow.skip();
    });
    Hook<Lasers::M::SetSeed>::after(feature, [](Lasers* lasers, i32&) {
        if (Stage* s = stage(); s && s->level.lasers_waited(lasers)) Hook<Lasers::M::Start>::original(lasers);
    });
    // The growths on an infected turret find their places when it wakes up. It leaves its room then, and what is in the room gets the
    // seed of the level only later: every machine would have them somewhere else. The same without others, because somebody can come.
    Hook<::game::RandomPlacement::M::Place>::before(feature, [](::game::RandomPlacement* growths) {
        if (Stage* s = scene::glue::any_stage(); s && !growths->random() && generating()) s->level.give_seed(growths);
    });
    // The loot of a guest's level is the host's. "No" and never "yes": the generator gives up after ten times.
    using Point = ::game::LootPoint;
    Hook<Point::M::TryAddLootItem>::before(feature, [](Point*, ::game::LootItem*&, Flow<bool>& flow) {
        if (stage() && stage()->core.blocks_spawns()) flow.skip(false);
    });
    Hook<Point::M::TryAddLootContainer>::before(feature, [](Point*, ::game::ItemLootContainerDef*&, il2::Ref<Point>& made, Flow<bool>& flow) {
        if (stage() == nullptr || !stage()->core.blocks_spawns()) return;
        made = nullptr;
        flow.skip(false);
    });
}

void install_score(Feature& feature) {
    Hook<::game::FacilityScoreTracker::M::FinalizeScore>::after(
        feature, [](::game::FacilityScoreTracker*, ::game::ExternalReference_1<::game::FacilityLevel*>&, ::game::ExternalReference_1<::game::FacilityGameMode*>&, bool&, FacilityScore*& score) {
            if (Stage* s = stage()) s->score.finished(score, s->core.bill());
        });
    Hook<FacilityScore::M::GetTotalScore>::after(feature, [](FacilityScore* score, i32& total) {
        if (Stage* s = stage()) s->score.correct(score, total);
    });
    Hook<::game::FacilityScoreDisplay::M::Display>::after(feature, [](::game::FacilityScoreDisplay* display, FacilityScore*& score, ::game::FacilityGameMode*&) {
        if (Stage* s = stage()) s->score.write(display, score);
    });
}

void install_saves(Feature& feature) {
    Hook<::game::Facility::M::SaveInProgressRun>::before(feature, [](Flow<void>& flow) {
        if (stage() && !stage()->core.saves_run()) flow.skip();
    });
    Hook<::game::Facility::M::SaveInProgressRun>::after(feature, [](bool ran) {
        if (stage() && ran) stage()->core.run_was_saved();
    });
    // The game goes on with a saved run and takes it out of the save at once. Before that is written.
    Hook<::game::Facility::M::ClearInProgressRun>::before(feature, [](Flow<void>&) {
        if (stage() && stage()->core.takes_out_a_common_run()) mod::session::copy_saves();
    });
    // Whoever comes back into the first level of a campaign has what everybody is given there, and nothing is delivered, as in every other level.
    Hook<::game::Facility::M::GetStartingEquipment>::before(feature, [](::game::FacilityRun*&, i32&, Flow<::game::FacilitySpawnRoom_StartingEquipment*>& flow) {
        if (stage() && !stage()->core.gets_the_set()) flow.skip(nullptr);
    });
}

}  // namespace

void install_hooks(Feature& feature) {
    install_panel(feature);
    install_ends(feature);
    install_generation(feature);
    install_larger_levels(feature);
    install_score(feature);
    install_saves(feature);
    install_daily(feature);
}

}  // namespace coop::run::glue
