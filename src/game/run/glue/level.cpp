// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/FacilityFlagDef.hpp"
#include "gen/Footlong.Content.System/ExternalReference_1.hpp"
#include "gen/Footlong.Damage/DamageSummary.hpp"
#include "gen/Footlong/Facility.hpp"
#include "gen/Footlong/FacilityExtractRoom.hpp"
#include "gen/Footlong/FacilityLevel.hpp"
#include "gen/Footlong/FacilityLevelExit.hpp"
#include "gen/Footlong/FacilityLevelExit_Destination.hpp"
#include "gen/Footlong/FacilityRun.hpp"
#include "gen/Footlong/FacilityRun_Config.hpp"
#include "gen/Footlong/FacilityRun_Level.hpp"
#include "gen/Footlong/FacilityRun_StagePointer.hpp"
#include "gen/Footlong/FacilitySpawnRoom.hpp"
#include "gen/Footlong/FlagManager.hpp"
#include "gen/Footlong/GeneratedLevel.hpp"
#include "gen/Footlong/GridLevelGenerator.hpp"
#include "gen/Footlong/GridStorage.hpp"
#include "gen/Footlong/ItemDestroyerGate.hpp"
#include "gen/Footlong/LaserGridRandomizer.hpp"
#include "gen/Footlong/DeterministicRandom.hpp"
#include "gen/Footlong/RandomPlacement.hpp"
#include "gen/Footlong/TurretBase.hpp"
#include "gen/Footlong/LevelLayoutModifierTrappedNPC.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/PneumaticContainer.hpp"
#include "gen/Footlong/PneumaticStation.hpp"
#include "gen/Footlong/RoomInstance.hpp"
#include "gen/Footlong/SosigGrinder.hpp"
#include "gen/Footlong/TrappedNPC.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/LayerMask.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/il2.hpp"

#include "game/run/glue/level.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "base/hash.hpp"
#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/content.hpp"
#include "game/scene/glue/watch.hpp"

namespace coop::run::glue {

using ::game::DamageSummary;
using ::game::Facility;
using ::game::FacilityRun;
using ::game::FacilityRun_Level;
using ::game::ItemDestroyerGate;
using ::game::PneumaticStation;
using ::game::RoomInstance;
using scene::LootTube;
using scene::glue::facility;
using scene::glue::rig;

namespace {
constexpr float kBeside = 4, kSameFloor = 2;  // metres from the grinder of an exit
constexpr float kSeesHim = 10;                // … from somebody who was locked up

int stored_in(::game::PneumaticContainer* container) {
    int things = 0;
    if (!container->grids()) return things;
    for (::game::GridStorage* grid : *container->grids())
        if (il2::alive(grid) && grid->allStored()) things += grid->allStored()->size();
    return things;
}

/// The one that brings him something. Null: he is given nothing in this level.
PneumaticStation* start_station() {
    ::game::FacilitySpawnRoom* room = ::game::FacilitySpawnRoom::_instance();
    PneumaticStation* station = il2::alive(room) && room->startingEquipment() ? room->pneumaticStation().get() : nullptr;
    return il2::alive(station) ? station : nullptr;
}
}  // namespace

Level::Level() = default;
Level::~Level() = default;

void Level::new_scene() {
    look_again();
    asked_.clear();
    lasers_.clear();
    seeded_ = false;
    last_death_.reset();
    brought_.reset();
}

void Level::look_again() {
    looked_ = false;
    exit_rooms_.clear();
    exits_.clear();
    locked_up_.clear();
    stations_.clear();
    gates_.clear();
}

bool Level::look_around() {
    if (looked_ || !facility()) return false;
    looked_ = true;
    for (::game::FacilityExtractRoom* room : *il2::find_objects<::game::FacilityExtractRoom>(true))
        if (auto* instance = il2::get_component_in_parent<RoomInstance>(room, true)) exit_rooms_.emplace_back(instance);
    for (::game::FacilityLevelExit* exit : *il2::find_objects<::game::FacilityLevelExit>(true)) {
        ::game::SosigGrinder* grinder = exit->grinder();
        exits_.push_back(il2::fast::position(il2::alive(grinder) ? grinder->get_transform() : exit->get_transform()));
    }
    // The one at the start of a level brings things and takes nothing.
    for (PneumaticStation* station : *il2::find_objects<PneumaticStation>(true))
        if (station->startWithContainerPresent()) stations_.emplace_back(station);
    for (ItemDestroyerGate* gate : *il2::find_objects<ItemDestroyerGate>(true)) gates_.push_back({gate, gate->get_gameObject()});
    for (::game::TrappedNPC* one : *il2::find_objects<::game::TrappedNPC>(true)) locked_up_.emplace_back(il2::to_utf8(one->flag()._refId), one);
    COOP_INFO("run: %d exits in %d rooms, %d loot stations, %d gates (%d switched on)", int(exits_.size()), int(exit_rooms_.size()), int(stations_.size()), int(gates_.size()),
              int(std::count_if(gates_.begin(), gates_.end(), [](const Gate& g) { return g.working() != nullptr; })));
    if (!seeded_) put_the_growths_right();
    if (exits_.empty() || exit_rooms_.empty()) COOP_WARN("run: this level has no room with an exit");
    if (!lasers_.empty()) COOP_WARN("run: %d laser grids never got a seed", int(lasers_.size()));
    for (const auto& lasers : std::exchange(lasers_, {}))
        if (lasers.live()) il2::Hook<::game::LaserGridRandomizer::M::Start>::original(lasers);
    return true;
}

void Level::give_seed(::game::RandomPlacement* growths) {
    ::game::Facility* f = facility();
    ::game::GridLevelGenerator* generator = f ? f->levelGen().get() : nullptr;
    if (!il2::alive(generator)) return;
    // The turret stands where it stands. What it carries goes up and down with it.
    auto* turret = il2::get_component_in_parent<::game::TurretBase>(growths, true);
    const Vec3 at = il2::fast::position(turret ? turret->get_transform() : growths->get_transform());
    Digest seed;
    seed.add(u64(generator->seed()));
    for (const float v : {at.x, at.y, at.z}) seed.add(u64(std::lround(v * 100)));
    growths->random() = ::game::DeterministicRandom::New(i32(seed.value()));
    seeded_ = true;
}

/// The mod has slept when this level was made, and nobody has given the turrets a seed: the growths go to the places where everybody else's generator has them. What my
/// player has shot off is gone. For the game that place is taken all the same, or all that come after it would stand elsewhere.
void Level::put_the_growths_right() {
    int turrets = 0;
    for (::game::RandomPlacement* growths : *il2::find_objects<::game::RandomPlacement>(true)) {
        if (!il2::get_component_in_parent<::game::TurretBase>(growths, true)) continue;  // the others have had the seed of their room
        auto* all = growths->objectsToPlace().get();
        if (!all || COOP_MUT("growths_stay_where_the_dice_fell")) continue;
        std::vector<il2::Handle<::game::GameObject>> gone;
        for (int i = 0; i < all->size(); i++)
            if (!il2::alive((*all)[i].get())) (*all)[i] = gone.emplace_back(::game::GameObject::New("shot off")).get();
        give_seed(growths);
        il2::Hook<::game::RandomPlacement::M::Place>::original(growths);
        for (const auto& one : gone) il2::destroy(one.get());
        turrets++;
    }
    if (turrets) COOP_INFO("run: what grows on %d turrets is where it is for everybody", turrets);
}

std::vector<std::string> Level::freed() const {
    std::vector<std::string> all;
    for (const auto& [flag, one] : locked_up_)
        if (one.live() && one->hasSetFree()) all.push_back(flag);
    return all;
}

bool Level::lasers_waited(::game::LaserGridRandomizer* lasers) {
    return std::erase_if(lasers_, [&](const auto& waiting) { return waiting.get() == lasers; }) > 0;
}

std::vector<scene::FlagInfo> Level::flags() const {
    std::vector<scene::FlagInfo> all;
    FacilityRun* run = Facility::Run_backing();
    FacilityRun_Level* level = run && run->config() ? run->GetCurrentLevel() : nullptr;
    auto* asset = level ? content::asset<::game::FacilityLevel>(il2::to_utf8(level->level()._refId)) : nullptr;
    if (asset == nullptr || !asset->layoutMods()) return all;
    for (::game::LevelLayoutModifier* mod : *asset->layoutMods()) {
        auto* merchant = il2::try_cast<::game::LevelLayoutModifierTrappedNPC>(mod);
        if (merchant == nullptr) continue;
        scene::FlagInfo flag{il2::to_utf8(merchant->flag()._refId), 0};
        // Without a word about it (the feature "run" is switched off) the level says it itself: he was locked up in it, whatever the save says by now.
        const bool is_there = std::any_of(locked_up_.begin(), locked_up_.end(), [&](const auto& one) { return one.first == flag.flag; }) && !COOP_MUT("nobody_looks_into_the_cells");
        if (const auto then = asked_.find(flag.flag); then != asked_.end()) flag.value = then->second;
        else flag.value = is_there ? i32(kLockedUp) : in_his_save(flag.flag).value_or(0);
        if (!flag.flag.empty()) all.push_back(std::move(flag));
    }
    return all;
}

/// Past our own hook, which answers with what a generator is to be told. And without a FlagManager the game would remember that there is none.
std::optional<i32> Level::in_his_save(std::string_view flag) {
    if (!il2::alive(::game::FlagManager::_instance().get())) return std::nullopt;
    auto* def = content::asset<::game::FacilityFlagDef>(flag);
    if (!il2::alive(def)) return std::nullopt;
    if (COOP_MUT("a_builder_tells_the_levels_values")) return ::game::FlagManager::GetFlagValue(def);
    return il2::Hook<::game::FlagManager::M::GetFlagValue>::original(def);
}

bool Level::stands_by(std::string_view flag, Vec3 head) const {
    return std::any_of(locked_up_.begin(), locked_up_.end(), [&](const auto& one) {
        ::game::TrappedNPC* him = one.first == flag ? one.second.live() : nullptr;
        return him && distance(il2::fast::position(him->get_transform()), head) < kSeesHim;
    });
}

// ---- the start room

/// The container is filled out of sight, comes, opens by itself, and he takes the things out one by one. (How many have been put in says nothing: some lie on one another there.)
void Level::look_at_the_start() {
    if (brought_) return;
    PneumaticStation* station = start_station();
    ::game::PneumaticContainer* container = station ? station->Container_backing().get() : nullptr;
    if (il2::alive(container) && (container->m_isOpen() || container->animating())) brought_ = stored_in(container);
}

bool Level::set_untouched() const {
    PneumaticStation* station = start_station();
    if (station == nullptr || !brought_) return station != nullptr;
    ::game::PneumaticContainer* container = station->Container_backing();
    if (!il2::alive(container) || station->closingAndLeaving() || station->leaving()) return false;  // he has sent the rest away
    return stored_in(container) >= *brought_ && !COOP_MUT("it_is_his_when_it_opens");
}

// ---- the way out

bool Level::at_exit(Vec3 feet) const {
    // Some levers hang at the very edge of what the level takes for the room, and who pulls one has to count.
    for (const Vec3& exit : exits_)
        if (std::fabs(feet.y - exit.y) < kSameFloor && length(Vec3{feet.x - exit.x, 0, feet.z - exit.z}) < kBeside) return true;
    if (exit_rooms_.empty()) return false;
    ::game::Facility* f = facility();
    ::game::GridLevelGenerator* generator = f ? f->levelGen().get() : nullptr;
    ::game::GeneratedLevel* level = il2::alive(generator) ? generator->level().get() : nullptr;
    if (level == nullptr) return false;
    feet.y += 0.1f;  // the floor is where one storey ends and the next begins
    RoomInstance* room = nullptr;
    if (!level->TryGetRoom(feet, room) || room == nullptr) return false;
    return std::any_of(exit_rooms_.begin(), exit_rooms_.end(), [&](const auto& r) { return r.get() == room; });
}

std::optional<Exit> Level::exit_of(::game::SosigGrinder* grinder) {
    auto* exit = facility() ? il2::get_component_in_parent<::game::FacilityLevelExit>(grinder, true) : nullptr;
    if (exit == nullptr) return std::nullopt;
    if (exit->destination() == ::game::FacilityLevelExit_Destination::Hub) return Exit{.to_hub = true};
    FacilityRun_Level* level = exit->otherLevel();
    if (level == nullptr) return Exit{.to_hub = false, .stage = {-1, -1}};  // it leads nowhere
    return Exit{.to_hub = false, .stage = {level->pointer().biome, level->pointer().stage}};
}

LootTube Level::loot_tube() const {
    bool loaded = false;
    for (const auto& handle : stations_) {
        PneumaticStation* station = handle.live();
        if (station == nullptr) continue;
        if (station->closingAndLeaving() || station->leaving()) return LootTube::Leaving;
        ::game::PneumaticContainer* container = station->Container_backing();
        if (loaded || !il2::alive(container)) continue;
        // Its lever does nothing before it has come to rest.
        loaded = stored_in(container) > 0 && station->get_AnimState() == station->anim_containerPresentIdle();
    }
    return loaded ? LootTube::Loaded : LootTube::None;
}

void Level::send_off_loot() {
    for (const auto& handle : stations_)
        if (PneumaticStation* station = handle.live(); station && il2::alive(station->Container_backing().get())) station->LeaveLeverPulled();
}

ItemDestroyerGate* Level::Gate::working() const { return gate.live() && il2::fast::active_in_hierarchy(object) ? gate.get() : nullptr; }

bool Level::has_gate() const {
    return std::any_of(gates_.begin(), gates_.end(), [](const Gate& g) { return g.working() != nullptr; });
}

void Level::gates_wait() {
    for (const Gate& one : gates_)
        if (ItemDestroyerGate* gate = one.gate.live()) gate->insideCheckCooldown().Set(0.5f);
}

void Level::pass_gate() {
    for (const Gate& one : gates_) {
        ItemDestroyerGate* gate = one.working();
        if (gate == nullptr) continue;
        // Only what he has on him: what lies in the gate is the business of those who stand there.
        const i32 mask = std::exchange(gate->destroyItemsMask().m_Mask, 0);
        struct Back {
            i32& at;
            i32 value;
            ~Back() { at = value; }
        } back{gate->destroyItemsMask().m_Mask, mask};
        gate->DestroyItems();
        return;
    }
}

// ---- the end

void Level::finish(const Exit& exit) {
    ::game::Facility* f = facility();
    if (f == nullptr) return;
    if (exit.to_hub) return f->PlayerEnteredGrinderToHub();
    FacilityRun* run = Facility::Run_backing();
    FacilityRun_Level* level = run ? run->GetLevel({exit.stage.biome, exit.stage.stage}) : nullptr;
    if (level == nullptr) il2::fail("there is no level %d/%d", exit.stage.biome, exit.stage.stage);
    f->PlayerEnteredGrinderToLevel(level);
}

void Level::lose() {
    // died() comes half a second after his death. When he is the last one the level ends before that.
    if (::game::Player* me = rig(); me && me->_isDead() && !COOP_MUT("the_last_death_is_not_known")) died(me->deathDamageSummary());
    if (::game::Facility* f = facility()) f->PlayerDied(last_death_ ? *last_death_ : DamageSummary{});
}

void Level::died(const DamageSummary& by) {
    last_death_ = std::make_unique<DamageSummary>(by);
    last_death_->collider = nullptr;  // the only thing in it that the game's collector would have to know about
}

}  // namespace coop::run::glue
