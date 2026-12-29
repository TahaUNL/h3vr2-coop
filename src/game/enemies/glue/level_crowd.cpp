// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/AIManager_Team.hpp"
#include "gen/Footlong/Facility.hpp"
#include "gen/Footlong/GridLevelGenerator.hpp"
#include "gen/Footlong/LevelLayout.hpp"
#include "gen/Footlong/LevelLayoutUtils.hpp"
#include "gen/Footlong/LevelLayoutUtils_EnemyEncounterGroup.hpp"
#include "gen/Footlong/LevelLayoutUtils_HallEnemies.hpp"
#include "gen/Footlong/LevelLayoutUtils_PatrolHall.hpp"
#include "gen/Footlong/LevelLayout_Layer.hpp"
#include "gen/Footlong/NPCIdentity.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBehaviorPatrol.hpp"
#include "gen/Footlong/SosigProfile.hpp"
#include "gen/Footlong/Weenie.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Vector2Int.hpp"

#include "game/enemies/glue/level_crowd.hpp"

#include <utility>

#include "game/enemies/glue/common.hpp"
#include "game/enemies/glue/real.hpp"
#include "game/run/run.hpp"
#include "game/run/size.hpp"
#include "game/scene/scene.hpp"

namespace coop::enemies::glue {

// ---- while the level is made

/// True: what the game does now is to be remembered.
bool LevelCrowd::notes() {
    if (const u32 visit = scene::current().visit; visit != visit_) {
        forget();
        visit_ = visit;
    }
    return !complete_ && run::level_is_for() > 1;
}

void LevelCrowd::hall(const ::game::LevelLayoutUtils_PatrolHall& hall, ::game::LevelLayout* layout, const ::game::LevelLayoutUtils_HallEnemies& enemies) {
    if (!notes()) return;
    halls_.push_back({hall.layer.get(), hall.path.get(), layout, enemies.enemies.get(), enemies.customPatrolBehavior.get()});
    more_.hall();
}

void LevelCrowd::forget() {
    more_ = {};
    halls_.clear();
    crowd_ = {};
    began_ = complete_ = false;
    visit_ = 0;
}

// ---- when it is finished

Census LevelCrowd::census() {
    Census all;
    things_.clear();
    game_.list_enemies(things_);
    for (Thing t : things_) {
        auto* sosig = as<::game::Sosig>(t);
        ::game::SosigProfile* profile = sosig->profile();
        // One to talk to; a dummy; somebody who lies there from the beginning.
        if (il2::alive(sosig->identity().get()) || !il2::alive(profile) || !profile->aiEntity() || sosig->get_Dead()) continue;
        if (profile->isCivilian()) all.civilians++;
        else if (sosig->team() != ::game::AIManager_Team::Friendly) all.fighters++;
    }
    things_.clear();
    game_.list_drones(things_);
    for (Thing t : things_)
        if (auto* drone = il2::get_component<::game::Weenie>(as<::game::GameObject>(t)); drone && !drone->_isDestroyed()) all.drones++;
    return all;
}

bool LevelCrowd::ready() const {
    const scene::Scene& here = scene::current();
    return here.kind != scene::Kind::Facility || (complete_ && visit_ == here.visit);
}

void LevelCrowd::update() {
    const scene::Scene& here = scene::current();
    if (here.kind != scene::Kind::Facility || !scene::built()) return;
    const bool adds = notes();
    if (complete_) return;

    ::game::Facility* facility = standing<::game::Facility>();
    ::game::GridLevelGenerator* generator = facility ? facility->levelGen().get() : nullptr;
    const More::Level level{run::stage_of(run::current().level), run::level_is_for(), il2::alive(generator) ? generator->seed() : 0};
    // He is in the game's list in the frame after he was made, so everybody of the last patrol is counted.
    const Census now = census();
    if (!std::exchange(began_, true)) crowd_ = {now.fighters, now.civilians, now.drones, 0, 0};
    crowd_.added_fighters = now.fighters - crowd_.fighters;
    crowd_.added_drones = now.drones - crowd_.drones;
    const auto one = adds ? more_.next(level, now) : std::nullopt;
    if (!one) {
        complete_ = true;
        more_ = {};
        halls_.clear();
        return;
    }
    guard(singles_, "more enemies", [&] { patrol(halls_.at(size_t(one->hall)), one->seed); });
}

void LevelCrowd::patrol(const Hall& hall, i32 seed) {
    il2::Hook<::game::LevelLayoutUtils::M::SpawnHallPatrol>::original({hall.storey.get(), hall.path.get()}, hall.layout, {hall.group.get(), 0, 1, 1, hall.behavior.get()}, seed);
}

}  // namespace coop::enemies::glue
