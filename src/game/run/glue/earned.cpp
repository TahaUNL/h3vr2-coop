// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.System/ExternalReference.hpp"
#include "gen/Footlong.Content.System/ExternalReference_1.hpp"
#include "gen/Footlong/CompoundObjectState.hpp"
#include "gen/Footlong/ExperienceManager.hpp"
#include "gen/Footlong/Facility.hpp"
#include "gen/Footlong/FacilityGameMode.hpp"
#include "gen/Footlong/FacilityLevel.hpp"
#include "gen/Footlong/FacilityRun.hpp"
#include "gen/Footlong/FacilityRun_Config.hpp"
#include "gen/Footlong/FacilityRun_Level.hpp"
#include "gen/Footlong/FacilityRun_Level_Results.hpp"
#include "gen/Footlong/FacilityRun_Level_Results_End.hpp"
#include "gen/Footlong/FacilityScore.hpp"
#include "gen/Footlong/FacilityScoreDef.hpp"
#include "gen/Footlong/FacilityScoreTracker.hpp"
#include "gen/Footlong/InventoryManager.hpp"
#include "il2/il2.hpp"

#include "game/run/glue/earned.hpp"

#include <limits>
#include <utility>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/run/daily.hpp"
#include "game/run/glue/daily.hpp"
#include "game/scene/glue/watch.hpp"

namespace coop::run::glue {

using ::game::ExternalReference;
using ::game::Facility;
using ::game::FacilityScore;
using scene::LevelState;
using scene::glue::facility;
using scene::glue::Watch;

namespace {

/// Null: there is no level, or it has only just begun: the game makes the score in the first moment of the scene.
::game::FacilityScoreTracker* tracker() {
    Facility* level = facility();
    ::game::FacilityScoreTracker* t = level ? level->scoreTracker().get() : nullptr;
    return il2::alive(t) && t->Score_backing() ? t : nullptr;
}

/// What the game reads of a reference is the name.
template <class T>
::game::ExternalReference_1<T*> as(const ExternalReference& ref) {
    return {ref._refId, nullptr, ref._moduleName, ref._objectPath};
}

::game::InventoryManager* stash() {
    ::game::InventoryManager* s = ::game::InventoryManager::_instance();
    return il2::alive(s) ? s : nullptr;
}

}  // namespace

std::shared_ptr<Earned> earned_here(::game::FacilityRun_Level* level) {
    ::game::FacilityScoreTracker* t = tracker();
    ::game::FacilityRun* run = Facility::Run_backing();
    ::game::FacilityRun_Level* any = level ? level : run && run->config() ? run->GetCurrentLevel() : nullptr;
    ::game::FacilityGameMode* mode = any ? run->config()->GetMode() : nullptr;
    if (t == nullptr || !il2::alive(mode)) return nullptr;
    auto all = std::make_shared<Earned>();
    all->loot = facility()->extractedLoot().get();
    all->keeps_loot = mode->keepExtractedLoot();
    all->experience = mode->earnXP() ? mode->xpMultiplier() : 0;
    // The experience of a day comes once, and it comes with the results.
    all->only_for_results = day_of(mode) != kNoDay && !COOP_MUT("a_day_pays_at_home");
    all->level = level;
    all->ended = Watch::level() == LevelState::Finished;
    // The game's own way to close a score, so that it can be added up when the level is gone. (It counts on in the level as before.)
    if (all->ended) all->score = t->Score_backing().get();
    else all->score = t->FinalizeScore(as<::game::FacilityLevel>(any->level()), as<::game::FacilityGameMode>(run->config()->mode()), false);
    return all;
}

bool give_back(Earned& earned) {
    ::game::FacilityScoreTracker* t = tracker();
    if (t == nullptr || !earned.score) return false;
    if (earned.loot) facility()->extractedLoot() = earned.loot.get();
    FacilityScore *now = t->Score_backing(), *then = earned.score;
    if (now == then) return true;  // he has not come away
    now->kills() = then->kills();
    now->killPoints() = then->killPoints();
    now->civilianKills() = then->civilianKills();
    now->lootValue() = then->lootValue();
    now->lootCount() = then->lootCount();
    now->damageDealt() = then->damageDealt();
    now->damageTaken() = then->damageTaken();
    now->healAmount() = then->healAmount();
    now->timeTaken() = then->timeTaken();
    // (One can have rung while he was away, and he has heard of it already.)
    now->securityAlert() = then->securityAlert() || (now->securityAlert() && !COOP_MUT("his_old_score_forgets_the_alarm"));
    return true;
}

bool can_be_paid() { return stash() != nullptr && il2::alive(::game::ExperienceManager::_instance().get()); }

bool loot_into_his_stash(Earned& earned) {
    const auto loot = std::exchange(earned.loot, {});
    const int things = loot ? loot->size() : 0;
    if (!earned.keeps_loot || things == 0) return false;
    stash()->DumpInInventory(loot.get());
    stash()->Save();
    COOP_INFO("run: %d things that he had sent off are in his stash", things);
    return true;
}

void experience_for(Earned& earned) {
    if (earned.only_for_results) return;
    const auto score = std::exchange(earned.score, {});
    if (!score || earned.experience <= 0) return;
    if (!earned.ended && !COOP_MUT("the_end_counts_without_an_end")) {
        score->securityAlert() = true;
        score->timeTaken() = std::numeric_limits<float>::max();
        // Who comes in the middle finds open what the others have seen, and could have this anew each time that he leaves.
        score->fullyExplored() = false;
    }
    ::game::FacilityScoreDef* def = score->get_ScoreDefAsset();
    if (!il2::alive(def)) return;
    const i32 points = score->GetTotalScore();
    const i32 experience = i32(def->XPMultiplier() * float(points) * earned.experience);
    COOP_INFO("run: %d points of a level that has not ended for him: %d experience", points, experience);
    if (experience > 0) ::game::ExperienceManager::AwardExperience(experience);
    // The board of the run and its history add up the levels that have results, and so these points are among them when he is back in it.
    const auto level = std::exchange(earned.level, {});
    if (!level || level->results() || COOP_MUT("the_board_does_not_know_it")) return;
    auto* results = ::game::FacilityRun_Level_Results::New();
    results->endType() = ::game::FacilityRun_Level_Results_End::Extracted;
    results->score() = score.get();
    level->results() = results;
}

void set_time(float seconds) {
    if (::game::FacilityScoreTracker* t = tracker()) t->Score_backing()->timeTaken() = seconds;
}

void set_alarm() {
    if (::game::FacilityScoreTracker* t = tracker()) t->Score_backing()->securityAlert() = true;
}

}  // namespace coop::run::glue
