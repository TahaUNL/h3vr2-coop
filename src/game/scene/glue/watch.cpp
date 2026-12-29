// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/SceneDef.hpp"
#include "gen/Footlong/FLSceneManager.hpp"
#include "gen/Footlong/Facility.hpp"
#include "gen/Footlong/Facility_GameState.hpp"
#include "gen/Footlong/GridLevelGenerator.hpp"
#include "gen/Footlong/GridLevelGenerator_Status.hpp"
#include "gen/Footlong/LootPoint.hpp"
#include "gen/Footlong/LootPoint_LayoutItem.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/il2.hpp"

#include "game/scene/glue/watch.hpp"

#include <bit>

#include "base/hash.hpp"
#include "base/log.hpp"

namespace coop::scene::glue {

using ::game::FLSceneManager;

namespace {
constexpr u64 kFrames = 4;         // until the scripts of a scene have begun
constexpr double kNoMoreLoot = 5;  // seconds without a new piece: what is missing now will not come
}  // namespace

// Not X::I(): asked too early it remembers "none" for good.
::game::Player* rig() {
    ::game::Player* p = ::game::Player::_instance();
    return il2::alive(p) ? p : nullptr;
}

::game::Facility* facility() {
    ::game::Facility* f = ::game::Facility::_instance();
    return il2::alive(f) ? f : nullptr;
}

bool Watch::look() {
    // A load past FLSceneManager is one of the same scene, and leaves its definition as it is.
    ::game::SceneDef* def = FLSceneManager::_currentScene();
    if (def != def_.get()) {
        def_ = def;
        scene_.ref = il2::alive(def) ? il2::to_utf8(def->RefId()._refId) : std::string();
        scene_.kind = kind_of(scene_.ref);
    }
    ::game::Player* now = rig();
    if (now == nullptr || now == player_.get()) return false;
    player_ = now;
    scene_.visit++;
    since_ = looked_ = 0;
    built_ = false;
    loot_points_.reset();
    missing_ = -1;
    return true;
}

bool Watch::stands() const { return il2::alive(player_.get()); }

bool Watch::loading() { return il2::alive(FLSceneManager::_loadingScene().get()); }

LevelState Watch::level() {
    ::game::Facility* f = facility();
    if (f == nullptr) return LevelState::None;
    switch (f->State_backing()) {
        case ::game::Facility_GameState::Playing: return LevelState::Playing;
        case ::game::Facility_GameState::Finished: return LevelState::Finished;
        case ::game::Facility_GameState::Loading: break;
    }
    ::game::GridLevelGenerator* g = f->levelGen();
    return il2::alive(g) && g->status_backing() == ::game::GridLevelGenerator_Status::Done ? LevelState::Built : LevelState::Building;
}

u64 Watch::progress() {
    ::game::Facility* f = facility();
    ::game::GridLevelGenerator* g = f ? f->levelGen().get() : nullptr;
    if (!il2::alive(g)) return 0;
    return Digest().add(u64(g->status_backing())).add(u64(std::bit_cast<u32>(g->Progress_backing()))).add(u64(reinterpret_cast<uintptr_t>(g->statusText_backing().get()))).value();
}

bool Watch::built(double now, u64 number) {
    if (!built_ && number != looked_) {
        built_ = finished(now, number);
        looked_ = number;
    }
    return built_;
}

bool Watch::finished(double now, u64 number) {
    if (!stands()) return false;
    const LevelState state = scene_.kind == Kind::Facility ? level() : LevelState::Built;
    if (since_ == 0 || state == LevelState::None || state == LevelState::Building) since_ = number;
    if (number < since_ + kFrames) return false;
    return scene_.kind != Kind::Facility || loot_is_out(now);
}

/// The generator only plans the loot. Each piece is loaded and put in its place in the frames after that.
bool Watch::loot_is_out(double now) {
    if (!loot_points_) loot_points_ = il2::find_objects<::game::LootPoint>(true);
    int missing = 0;
    for (::game::LootPoint* point : *loot_points_) {
        // What is in a closed container comes when it is opened.
        if (!il2::alive(point) || !point->_hasSpawnedLoot() || !point->_currentLayout()) continue;
        for (::game::LootPoint_LayoutItem* item : *point->_currentLayout())
            if (item && !il2::alive(item->Transform().get())) missing++;
    }
    if (missing != missing_) {
        missing_ = missing;
        missing_since_ = now;
    }
    if (missing > 0 && now - missing_since_ < kNoMoreLoot) return false;
    if (missing > 0) COOP_WARN("scene: %d pieces of loot have not come", missing);
    loot_points_.reset();
    return true;
}

}  // namespace coop::scene::glue
