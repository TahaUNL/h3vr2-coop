// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/SceneDef.hpp"
#include "gen/Footlong.Content.System/ExternalReference.hpp"
#include "gen/Footlong/DailyRun_DailyRunExtension.hpp"
#include "gen/Footlong/Facility.hpp"
#include "gen/Footlong/FacilityBiome.hpp"
#include "gen/Footlong/FacilityCampaign.hpp"
#include "gen/Footlong/FacilityGameMode.hpp"
#include "gen/Footlong/FacilityLevel.hpp"
#include "gen/Footlong/FacilityLoadout.hpp"
#include "gen/Footlong/FacilityRun.hpp"
#include "gen/Footlong/FacilityRun_Biome.hpp"
#include "gen/Footlong/FacilityRun_Config.hpp"
#include "gen/Footlong/FacilityRun_Level.hpp"
#include "gen/Footlong/FacilityRun_Level_Results.hpp"
#include "gen/Footlong/FacilityRun_Level_Results_End.hpp"
#include "gen/Footlong/FacilityRun_StagePointer.hpp"
#include "gen/Footlong/FacilityScore.hpp"
#include "il2/il2.hpp"

#include "game/run/glue/run_object.hpp"

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/content.hpp"
#include "game/ghost/ref_table.hpp"
#include "game/run/glue/daily.hpp"
#include "net/random.hpp"

namespace coop::run::glue {

using ::game::ExternalReference;
using ::game::Facility;
using ::game::FacilityRun;
using ::game::FacilityRun_Biome;
using ::game::FacilityRun_Config;
using ::game::FacilityRun_Level;
using scene::BiomeInfo;
using scene::LevelInfo;
using scene::RunInfo;

namespace {

/// The name is all that counts of a reference: the game finds the thing itself when it needs it, and compares names.
std::string name_of(const ExternalReference& ref) { return il2::to_utf8(ref._refId); }
void refer(ExternalReference& ref, const std::string& name) { ref._refId = name.empty() ? nullptr : il2::new_string(name); }

LevelInfo read_level(FacilityRun_Level* level) {
    if (level == nullptr) return {};
    return {name_of(level->level()), level->seed(), level->played()};
}

FacilityRun_Level* make_level(const LevelInfo& info, Stage at) {
    if (info.level.empty()) return nullptr;
    FacilityRun_Level* level = FacilityRun_Level::New();
    refer(level->level(), info.level);
    level->seed() = info.seed;
    level->played() = info.played;
    level->pointer() = {at.biome, at.stage};
    return level;
}

/// Null: this run does not have it.
FacilityRun_Level* level_at(FacilityRun* run, Stage at) {
    if (run == nullptr || !run->config()) return nullptr;
    if (!run->config()->isCampaignRun()) return at == Stage{} ? run->singleLevel().get() : nullptr;
    auto* biomes = run->bakedCampaign().get();
    if (biomes == nullptr || at.biome < 0 || at.biome >= int(biomes->size()) || (*biomes)[size_t(at.biome)] == nullptr) return nullptr;
    auto* levels = (*biomes)[size_t(at.biome)]->levels().get();
    return levels && at.stage >= 0 && at.stage < int(levels->size()) ? (*levels)[size_t(at.stage)] : nullptr;
}

::game::FacilityGameMode* mode_of(const RunInfo& info) { return content::asset<::game::FacilityGameMode>(info.mode); }

/// One that the host has out of a pack which this game does not have. The run is the same without it.
bool only_the_hosts(const std::string& loadout) { return !loadout.empty() && !content::of_the_game(loadout) && content::asset<::game::FacilityLoadout>(loadout) == nullptr && !COOP_MUT("no_run_without_his_loadout"); }

/// The loadout that comes out of my player's tube: the host's, or instead of such a one what the game draws for this mode by itself.
std::string loadout_here(const RunInfo& info) {
    if (!only_the_hosts(info.loadout)) return info.loadout;
    ::game::FacilityGameMode* mode = mode_of(info);
    auto* all = mode ? mode->GetLoadouts() : nullptr;
    if (!all || all->size() == 0) return {};
    const auto drawn = mode->GetRandomLoadout(info.seed);
    const std::string mine = il2::to_utf8(drawn._refId);
    COOP_INFO("run: this game does not have %s, and my player gets %s", info.loadout.c_str(), mine.c_str());
    return mine;
}

}  // namespace

u64 RunObject::id() {
    FacilityRun* run = Facility::Run_backing();
    if (run != known_.get()) {
        known_ = run;
        id_ = run ? net::random_seed() | 1 : 0;
    }
    return id_;
}

std::optional<RunInfo> RunObject::read() {
    FacilityRun* run = Facility::Run_backing();
    FacilityRun_Config* config = run ? run->config().get() : nullptr;
    if (config == nullptr) return std::nullopt;
    RunInfo info;
    info.id = id();
    info.mode = name_of(config->mode());
    info.campaign_run = config->isCampaignRun();
    info.campaign = name_of(config->campaign());
    info.wanted_level = name_of(config->singleLevel());
    info.wanted_loadout = name_of(config->loadout());
    info.vendo_at_start = config->vendoAtStart();
    info.vendo_is_sandbox = config->vendoIsSandbox();
    info.spawn_locking = config->allowSpawnLocking();
    info.wanted_seed = config->seed();
    info.seed = run->seed();
    info.loadout = name_of(run->loadout());
    info.stage = {run->currentStage().biome, run->currentStage().stage};
    info.single = read_level(run->singleLevel());
    if (auto* biomes = run->bakedCampaign().get())
        for (FacilityRun_Biome* biome : *biomes) {
            BiomeInfo& to = info.biomes.emplace_back();
            if (biome == nullptr) continue;
            to.biome = name_of(biome->biome());
            if (auto* levels = biome->levels().get())
                for (FacilityRun_Level* level : *levels) to.levels.push_back(read_level(level));
        }
    info.day = day_of(config->GetMode());
    return info;
}

std::optional<scene::LevelResult> RunObject::result() {
    FacilityRun* run = Facility::Run_backing();
    FacilityRun_Level* level = run && run->config() ? run->GetCurrentLevel() : nullptr;
    ::game::FacilityRun_Level_Results* results = level ? level->results().get() : nullptr;
    if (results == nullptr) return std::nullopt;
    scene::LevelResult result;
    result.lost = results->endType() == ::game::FacilityRun_Level_Results_End::Died;
    result.exit = {results->returningToHub() || result.lost, {results->nextStage().biome, results->nextStage().stage}};
    if (results->score()) result.time = results->score()->timeTaken(), result.alarm = results->score()->securityAlert();
    return result;
}

FacilityRun_Level* RunObject::level(const LevelId& which) { return which.run != 0 && which.run == id() ? level_at(Facility::Run_backing(), which.stage) : nullptr; }

void RunObject::build(const RunInfo& info) {
    FacilityRun_Config* config = FacilityRun_Config::New();
    refer(config->mode(), info.mode);
    config->isCampaignRun() = info.campaign_run;
    refer(config->campaign(), info.campaign);
    refer(config->singleLevel(), info.wanted_level);
    refer(config->loadout(), info.wanted_loadout);
    config->vendoAtStart() = info.vendo_at_start;
    config->vendoIsSandbox() = info.vendo_is_sandbox;
    config->allowSpawnLocking() = info.spawn_locking;
    config->seed() = info.wanted_seed;
    // Only the constructor of a run asks for these, when he begins it anew on the scoreboard: what was drawn then is drawn again.
    config->randomizeSeed() = info.seed != info.wanted_seed && !COOP_MUT("the_same_run_for_ever");
    config->randomizeSingleLevel() = !info.campaign_run && info.wanted_level.empty();
    config->randomizeLoadout() = info.wanted_loadout.empty() && !info.loadout.empty();

    FacilityRun* run = FacilityRun::New();
    run->config() = config;
    run->seed() = info.seed;
    refer(run->loadout(), loadout_here(info));
    run->currentStage() = {info.stage.biome, info.stage.stage};
    if (info.campaign_run) {
        auto* biomes = il2::new_array<FacilityRun_Biome*>(info.biomes.size());
        run->bakedCampaign() = biomes;
        for (size_t b = 0; b < info.biomes.size(); b++) {
            const BiomeInfo& from = info.biomes[b];
            FacilityRun_Biome* biome = FacilityRun_Biome::New();
            (*biomes)[b] = biome;
            refer(biome->biome(), from.biome);
            auto* levels = il2::new_array<FacilityRun_Level*>(from.levels.size());
            biome->levels() = levels;
            for (size_t s = 0; s < from.levels.size(); s++) {
                const Stage at{i32(b), i32(s)};
                (*levels)[s] = make_level(from.levels[s], at);
                // (The one that comes is played anew.)
                FacilityRun_Level* before = built_id_ == info.id && at != info.stage && !COOP_MUT("comes_back_with_an_empty_board") ? level_at(built_.get(), at) : nullptr;
                if (before && (*levels)[s]) (*levels)[s]->results() = before->results().get();
            }
        }
    } else {
        run->singleLevel() = make_level(info.single, {});
    }
    if (info.day != RunInfo::kNoDay && !COOP_MUT("the_list_of_another_day")) ::game::DailyRun_DailyRunExtension::CurrentDailyRunDayIndex() = info.day;
    Facility::Run_backing() = run;
    known_ = run;
    built_ = run;
    id_ = built_id_ = info.id;
}

void RunObject::set_stage(Stage stage) {
    if (FacilityRun* run = Facility::Run_backing()) run->currentStage() = {stage.biome, stage.stage};
}

void RunObject::clear() { Facility::Run_backing() = nullptr; }

std::string RunObject::missing(const scene::WorldInfo& info) {
    if (content::asset<::game::SceneDef>(info.scene) == nullptr) return info.scene;
    if (!info.run) return {};
    const RunInfo& run = *info.run;
    if (mode_of(run) == nullptr) return run.mode;
    if (!run.loadout.empty() && !only_the_hosts(run.loadout) && content::asset<::game::FacilityLoadout>(run.loadout) == nullptr) return run.loadout;
    if (!run.campaign_run) return content::asset<::game::FacilityLevel>(run.single.level) ? std::string() : run.single.level;
    if (content::asset<::game::FacilityCampaign>(run.campaign) == nullptr) return run.campaign;
    for (const BiomeInfo& biome : run.biomes) {
        if (content::asset<::game::FacilityBiome>(biome.biome) == nullptr) return biome.biome;
        for (const LevelInfo& level : biome.levels)
            if (content::asset<::game::FacilityLevel>(level.level) == nullptr) return level.level.empty() ? "a level" : level.level;
    }
    return {};
}

bool RunObject::lets_bring_things(const RunInfo& info) {
    ::game::FacilityGameMode* mode = mode_of(info);
    return mode && mode->canBringEquipment();
}

bool RunObject::lets_bring_things_now() {
    FacilityRun* run = Facility::Run_backing();
    ::game::FacilityGameMode* mode = run && run->config() ? run->config()->GetMode() : nullptr;
    return il2::alive(mode) && mode->canBringEquipment();
}

bool RunObject::can_be_saved(const RunInfo& info) {
    ::game::FacilityGameMode* mode = mode_of(info);
    return mode && mode->canSaveAndQuit();
}

std::string RunObject::place_of(const RunInfo& info) {
    const LevelInfo* at = info.level();
    auto* level = at ? content::asset<::game::FacilityLevel>(at->level) : nullptr;
    return level && level->displayName() ? il2::to_utf8(level->displayName()) : std::string();
}

i32 RunObject::loadout_price(const RunInfo& info) {
    ::game::FacilityGameMode* mode = mode_of(info);
    auto* loadout = content::asset<::game::FacilityLoadout>(info.loadout);
    return mode && mode->payForLoadouts() && loadout && loadout->paid() ? loadout->cost() : 0;
}

}  // namespace coop::run::glue
