// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/FacilityLootTableDef.hpp"
#include "gen/Footlong.Content.System/ExternalReference_1.hpp"
#include "gen/Footlong/Cell.hpp"
#include "gen/Footlong/Facility.hpp"
#include "gen/Footlong/FacilityLevel.hpp"
#include "gen/Footlong/GeneratedLevel.hpp"
#include "gen/Footlong/Grid.hpp"
#include "gen/Footlong/GridLevelGenerator.hpp"
#include "gen/Footlong/GridValue.hpp"
#include "gen/Footlong/HallwayTileset.hpp"
#include "gen/Footlong/LevelLayout.hpp"
#include "gen/Footlong/LevelLayoutCreatorHabs.hpp"
#include "gen/Footlong/LevelLayoutCreatorLinear2Layer.hpp"
#include "gen/Footlong/LevelLayoutCreatorLoop.hpp"
#include "gen/Footlong/LevelLayoutCreatorSimpleBranch.hpp"
#include "gen/Footlong/LevelLayoutCreatorStilts.hpp"
#include "gen/Footlong/LevelLayoutModifierTrappedNPC.hpp"
#include "gen/Footlong/LevelLayoutUtils.hpp"
#include "gen/Footlong/LevelLayoutUtils_GenericLootSpawner.hpp"
#include "gen/Footlong/LevelLayout_Layer.hpp"
#include "gen/Footlong/LootBudget.hpp"
#include "gen/Footlong/LootPoint.hpp"
#include "gen/Footlong/LootPointType.hpp"
#include "gen/Footlong/RoomInstance.hpp"
#include "gen/Footlong/RoomPlan.hpp"
#include "gen/Footlong/RoomPool.hpp"
#include "gen/Footlong/RoomProfile.hpp"
#include "gen/Footlong/TippyTerminal.hpp"
#include "gen/UnityEngine.CoreModule/Vector2Int.hpp"
#include "il2/il2.hpp"

#include "game/run/glue/larger.hpp"

#include <algorithm>
#include <string>
#include <utility>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/enemies/enemies.hpp"
#include "game/run/size.hpp"
#include "game/scene/glue/stage.hpp"
#include "mod/module.hpp"

namespace coop::run::glue {

using il2::Flow;
using il2::Hook;
using scene::glue::Stage;
using scene::glue::stage;
using ::game::LevelLayout;

namespace {

// ---- rooms and halls

/// Another value for as long as this lives. The settings of a level are those of the game's file, and live as long as the game.
template <class T>
class Lent {
public:
    Lent(T& at, T now) : at_(at), old_(std::exchange(at, now)) {}
    ~Lent() {
        if (!COOP_MUT("what_is_lent_stays")) at_ = old_;
    }
    Lent(const Lent&) = delete;
    Lent& operator=(const Lent&) = delete;

private:
    T& at_;
    const T old_;
};

/// The same for a list: a longer one in its place. The one of the level is never written into.
template <class T>
class LentList {
public:
    explicit LentList(il2::Ref<il2::Array<T>>& at) : at_(at), old_(at.get()) {}
    ~LentList() {
        if (at_.get() != old_.get() && !COOP_MUT("what_is_lent_stays")) at_ = old_.get();
    }
    LentList(const LentList&) = delete;
    LentList& operator=(const LentList&) = delete;

    void add(const T& one, int times = 1) {
        for (; times > 0; times--) {
            il2::Array<T>* now = at_;
            auto* longer = il2::new_array<T>(now->size() + 1);
            for (int i = 0; i < now->size(); i++) (*longer)[i] = (*now)[i];
            (*longer)[now->size()] = one;
            at_ = longer;
        }
    }

private:
    il2::Ref<il2::Array<T>>& at_;
    il2::Handle<il2::Array<T>> old_;
};

using Pool = ::game::ExternalReference_1<::game::RoomPool*>;

/// Of the kinds of rooms that this level has already. Null: it has none of these.
const Pool* pool(const ::game::LevelLayoutCreatorSimpleBranch* level, std::string_view name) {
    auto* branches = const_cast<::game::LevelLayoutCreatorSimpleBranch*>(level);
    for (il2::Array<Pool>* list : {branches->branchRoomPoolsRight().get(), branches->branchRoomPoolsLeft().get()})
        for (const Pool& one : *list)
            if (one._refId && il2::to_utf8(one._refId).ends_with(name)) return &one;
    return nullptr;
}

/// Runs the plan of a creator with other numbers. `lend(creator, more, plan)` changes them for as long as plan() takes. No step of a plan
/// waits for a frame, and nothing else reads these numbers: what comes back is finished.
template <class Creator, class F>
void grow(Feature& feature, int stage_of_it, F lend) {
    using Plan = Hook<typename Creator::M::CreateLevelLayout>;
    Plan::before(feature, [stage_of_it, lend](Creator* creator, ::game::LevelProfile*& profile, i32& seed, bool& steps, ::game::IProgress<float>*& progress,
                                              Flow<::game::Awaitable_1<LevelLayout*>*>& flow) {
        Stage* s = stage();
        if (s == nullptr) return;
        s->report.plan_grows();
        const Rooms more = more_rooms(stage_of_it, s->core.level_is_for());
        if (more == Rooms{}) return;
        lend(creator, more, [&] { flow.skip(Plan::original(creator, profile, seed, steps, progress)); });
    });
}

void install_plans(Feature& feature) {
    // The one question for every level, also for those that do not grow.
    Hook<::game::GridLevelGenerator::M::Generate>::before(feature, [](::game::GridLevelGenerator*, ::game::FacilityLevel*&) {
        if (Stage* s = stage()) s->core.generator_asks();
    });

    grow<::game::LevelLayoutCreatorSimpleBranch>(feature, 0, [](auto* c, const Rooms& more, auto plan) {
        const Lent supply(c->supplyRoomCount(), c->supplyRoomCount() + more.supply), store(c->vendoRoomCount(), c->vendoRoomCount() + more.store);
        const Pool *checkpoint = pool(c, "Sec Checkpoint"), *fight = pool(c, "Sosig");
        LentList left(c->branchRoomPoolsLeft());
        if (checkpoint) left.add(*checkpoint, more.left.checkpoints);
        if (fight) left.add(*fight, more.left.fights);
        plan();
    });
    grow<::game::LevelLayoutCreatorLoop>(feature, 1, [](auto* c, const Rooms& more, auto plan) {
        const Lent supply(c->supplyRoomCount(), c->supplyRoomCount() + more.supply), store(c->vendoRoomCount(), c->vendoRoomCount() + more.store);
        const Lent ring(c->loopRoomCount(), std::max(c->loopRoomCount(), std::min(c->loopRoomCount() + more.ring, kLongestRing)));
        plan();
    });
    grow<::game::LevelLayoutCreatorLinear2Layer>(feature, 2, [](auto* c, const Rooms& more, auto plan) {
        const Lent supply(c->supplyRoomCount(), c->supplyRoomCount() + more.supply), store(c->vendoRoomCount(), c->vendoRoomCount() + more.store);
        const Lent warehouses(c->linearRoomCount(), c->linearRoomCount() + more.warehouses);
        // The game counts this list and never reads what stands in it: the first stairs are at the first warehouse, and so on. With more of
        // them than warehouses the level never gets ready.
        LentList stairs(c->connectionLocations());
        const int there = c->connectionLocations()->size();
        stairs.add(there, std::min(more.stairs, c->linearRoomCount() - there));
        plan();
    });
    grow<::game::LevelLayoutCreatorHabs>(feature, 3, [](auto* c, const Rooms& more, auto plan) {
        const Lent supply(c->supplyRoomCount(), c->supplyRoomCount() + more.supply);
        const Lent first(c->startBranchCount(), c->startBranchCount() + more.first_quarters), last(c->endRoomCount(), c->endRoomCount() + more.last_quarters);
        plan();
    });
    grow<::game::LevelLayoutCreatorStilts>(feature, 4, [](auto* c, const Rooms& more, auto plan) {
        const Lent supply(c->supplyRoomCount(), c->supplyRoomCount() + more.supply);
        const Lent checkpoint(c->startIntermediateRoomChance(), more.first_checkpoint ? 1.0f : c->startIntermediateRoomChance());
        const Lent beside(c->intermediateSupplyRoomChance(), more.checkpoint_supply ? 1.0f : c->intermediateSupplyRoomChance());
        plan();
    });
}

// ---- the merchant who finds no place

/// For somebody who is locked up the game looks for a place around the level and digs a hall from there to the nearest one. When rooms close
/// that one in there is no way, and it goes on looking, a thousand times and further out each time, in the end over all that has become part
/// of the level by then: more than twenty minutes on a headset in which nothing moves. Whoever finds a place has it after 43 diggings in vain
/// at most (1.2 million levels, by the rules of the game played outside of it).
constexpr int kMostInVain = 100;

/// So often has it dug in vain for the one whom it is placing now. -1: nobody is placed.
int g_in_vain = -1;

void install_merchants(Feature& feature) {
    using Merchant = ::game::LevelLayoutModifierTrappedNPC;
    using Utils = ::game::LevelLayoutUtils::M;
    using Place = Hook<Merchant::M::InjectRoom>;
    Place::before(feature, [](Merchant* merchant, ::game::RoomProfile*& room, ::game::HallwayTileset*& halls, LevelLayout*& layout, i32& seed, Flow<::game::RoomPlan*>& flow) {
        if (mod::app::role() == mod::app::Role::None || COOP_MUT("looks_for_a_place_for_ever")) return;
        const Lent placing(g_in_vain, 0);
        flow.skip(Place::original(merchant, room, halls, layout, seed));
        if (g_in_vain >= kMostInVain) COOP_WARN("run: no way leads to the halls of this level: no merchant is locked up in it");
    });
    using Dig = Hook<Utils::CreateHallway_Grid_Cell_Vector2Int_Vector2Int_HallwayTileset_Boolean_IPathfindCost_Single>;
    Dig::after(feature, [](::game::Grid<::game::Cell>*&, ::game::Vector2Int&, ::game::Vector2Int&, ::game::HallwayTileset*&, bool&, ::game::LevelLayoutUtils_IPathfindCost*&, float&, bool& dug, bool) {
        if (!dug && g_in_vain >= 0) g_in_vain++;
    });
    // From then on every place is taken. So it gives up by itself, with its own answer for that: there is no merchant.
    Hook<Utils::DoesRoomPlanOverlap>::before(feature, [](::game::RoomPlan*&, i32&, LevelLayout*&, ::game::RoomProfile_Entrance*&, bool&, Flow<bool>& flow) {
        if (g_in_vain >= kMostInVain) flow.skip(true);
    });
}

// ---- what there is to find

void install_loot(Feature& feature) {
    using Spawner = ::game::LevelLayoutUtils_GenericLootSpawner;
    Hook<Spawner::M::Spawn>::before(feature, [](Spawner*, ::game::GeneratedLevel*& level, ::game::FacilityLootTableDef*&, ::game::LootBudget*& purse, i32&) {
        Stage* s = stage();
        if (s == nullptr || purse == nullptr || mod::app::role() == mod::app::Role::None) return;
        if (s->core.blocks_spawns()) {
            // What there is comes from the host. Every try would fail here, and each takes a frame; with an empty purse there are none.
            if (!COOP_MUT("guests_try_in_vain")) purse->RemainingBudget() = 0;
            return;
        }
        // The purse and the rooms are of this level and go with it. The vending machines have their goods by now, as on all machines.
        const Loot more = s->report.grows() ? more_loot(s->core.level_is_for()) : Loot{};
        int places = 0, things = 0;
        for (::game::RoomPlan* room : *level->layout()->rooms()) {
            if (room == nullptr || !il2::alive(room->instance().get())) continue;
            for (::game::LootPoint* place : *il2::get_components<::game::LootPoint>(room->instance().get(), il2::kChildren)) {
                if (place->Type() != ::game::LootPointType::Loot) continue;
                if (more.places > 1 && place->maximumSpawnedItems() > 0) place->maximumSpawnedItems() *= more.places;  // 0: as many as fit
                places++;
                things += place->maximumSpawnedItems();
            }
        }
        if (more.money > 1) purse->RemainingBudget() *= more.money;
        s->report.loot(purse->RemainingBudget(), places, things);
    });

    // On every machine alike: how much a terminal can hold is not told to anybody.
    using Terminal = ::game::TippyTerminal;
    Hook<Terminal::M::Awake>::after(feature, [](Terminal* terminal, bool ran) {
        Stage* s = stage();
        if (!ran || s == nullptr || mod::app::role() == mod::app::Role::None || scene::glue::Watch::level() != scene::LevelState::Building) return;
        const int times = more_loot(s->core.level_is_for()).terminals;
        if (times == 1) return;
        terminal->_metalCapacity() *= times;
        terminal->metalRemaining() *= times;
    });
}

}  // namespace

void install_larger_levels(Feature& feature) {
    install_plans(feature);
    install_merchants(feature);
    install_loot(feature);
}

// ---- the line in the log

namespace {

int cells_of_halls(LevelLayout* layout) {
    int halls = 0;
    il2::Array<::game::LevelLayout_Layer*>* storeys = layout ? layout->layers().get() : nullptr;
    for (int i = 0; storeys && i < storeys->size(); i++) {
        auto& cells = *(*storeys)[i]->grid()->data();
        for (int x = 0; x < cells.size(0); x++)
            for (int y = 0; y < cells.size(1); y++) halls += cells.at(x, y).value == ::game::GridValue::Hallway;
    }
    return halls;
}

}  // namespace

void Report::new_scene(double now) {
    const double saw = sees_;
    *this = Report();
    begins_ = now;
    sees_ = saw;
}

void Report::update(const scene::Core& core, bool built, bool host, double now) {
    const scene::Seen& seen = core.seen();
    const bool level = seen.level != scene::LevelState::None;
    const bool sees = !seen.loading && !seen.grinding && !seen.in_tube && !core.dark() && (!level || seen.level == scene::LevelState::Playing);
    if (level && built && built_after_ < 0) built_after_ = now - begins_;
    if (sees && level && built && !std::exchange(told_, true) && host) {
        ::game::Facility* f = scene::glue::facility();
        ::game::GridLevelGenerator* generator = f ? f->levelGen().get() : nullptr;
        ::game::GeneratedLevel* made = il2::alive(generator) ? generator->level().get() : nullptr;
        LevelLayout* layout = made ? made->layout().get() : nullptr;
        const enemies::Crowd who = enemies::crowd();
        COOP_INFO("run: stage %d for %d, seed %d: %d rooms, %d cells of halls; %d fighters, %d civilians and %d drones by itself, %d and %d drones added; %d of money for %d places with room for %d; "
                  "built in %.1f s, %.1f s in the dark",
                  stage_of(core.run_view().level), core.level_is_for(), il2::alive(generator) ? generator->seed() : 0, layout ? layout->rooms()->size() : 0, cells_of_halls(layout), who.fighters, who.civilians, who.drones,
                  who.added_fighters, who.added_drones, money_, places_, things_, built_after_, now - sees_);
    }
    if (sees) sees_ = now;
}

}  // namespace coop::run::glue
