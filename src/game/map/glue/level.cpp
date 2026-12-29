// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/Cell.hpp"
#include "gen/Footlong/Facility.hpp"
#include "gen/Footlong/Facility_Exploration.hpp"
#include "gen/Footlong/GeneratedLevel.hpp"
#include "gen/Footlong/Grid.hpp"
#include "gen/Footlong/GridLevelGenerator.hpp"
#include "gen/Footlong/GridLevelGenerator_Status.hpp"
#include "gen/Footlong/GridValue.hpp"
#include "gen/Footlong/LevelLayout.hpp"
#include "gen/Footlong/LevelLayout_Layer.hpp"
#include "gen/Footlong/RoomPlan.hpp"
#include "gen/Footlong/Singleton_1.hpp"
#include "il2/il2.hpp"

#include "game/map/glue/level.hpp"

#include <limits>
#include <utility>

#include "base/hash.hpp"
#include "base/log.hpp"
#include "game/applying.hpp"

namespace coop::map::glue {

namespace g = ::game;

namespace {

constexpr i32 kNowhere = std::numeric_limits<i32>::min();  // what the game itself writes when it has looked at no place yet

u64 two(i32 a, i32 b) { return u64(u32(a)) << 32 | u32(b); }

}  // namespace

const Plan* Book::plan(u32 visit) {
    if (visit != visit_) {
        forget();
        visit_ = visit;
    }
    if (!looked_) look();
    return plan_.places ? &plan_ : nullptr;
}

void Book::forget() {
    looked_ = asked_ = kept_shut_ = false;
    facility_.reset();
    plan_ = {};
    rooms_ = 0;
    squares_.clear();
}

/// Only the generator writes to a plan, so it stays as it is once that is done.
void Book::look() {
    g::Facility* facility = g::Singleton_1<g::Facility*>::_instance();  // its own property would remember for good that there is none
    if (!il2::alive(facility)) return;
    g::GridLevelGenerator* generator = facility->levelGen();
    if (!il2::alive(generator) || generator->status_backing() != g::GridLevelGenerator_Status::Done) return;
    g::GeneratedLevel* level = generator->level();
    g::LevelLayout* layout = level ? level->layout().get() : nullptr;
    if (!layout || !layout->rooms() || !layout->layers()) return;
    looked_ = true;

    Digest digest;
    const int rooms = int(layout->rooms()->size());
    digest.add(u64(rooms));
    for (g::RoomPlan* room : *layout->rooms()) digest.add(two(room->position().m_X, room->position().m_Y)).add(u64(u32(room->verticalPosition())));
    int storey = 0;
    for (g::LevelLayout_Layer* layer : *layout->layers()) {
        g::Grid<g::Cell>* grid = layer->grid();
        auto& cells = *grid->data();
        digest.add(u64(u32(layer->verticalPosition())))
            .add(two(grid->offset_backing().m_X, grid->offset_backing().m_Y))
            .add(two(cells.size(0), cells.size(1)));
        for (int x = 0; x < int(cells.size(0)); x++)
            for (int y = 0; y < int(cells.size(1)); y++) {
                if (cells.at(x, y).value != g::GridValue::Hallway) continue;
                squares_.push_back({u8(storey), i16(x), i16(y)});
                digest.add(two(x, y));
            }
        storey++;
    }
    const int places = rooms + int(squares_.size());
    if (places > Bits::kMost) {
        COOP_WARN("map: this level has %d rooms and squares of halls, more than there is room for: everybody has only his own", places);
        squares_.clear();
        return;
    }
    facility_ = facility;
    rooms_ = rooms;
    plan_ = {u32(digest.value() ^ digest.value() >> 32), places};
    COOP_DEBUG("map: plan %08x, %d rooms and %d squares of halls", plan_.number, rooms_, int(squares_.size()));
}

g::Facility_Exploration* Book::record() {
    g::Facility* facility = facility_.live();
    return facility ? facility->exploration_backing().get() : nullptr;
}

bool Book::has_record() { return record() != nullptr; }

bool Book::moved() {
    g::Vector3Int& cell = facility_->oldPlayerCell();
    if (std::exchange(kept_shut_, false)) {
        // So the place where he is when he may again is opened, also when it is this one.
        cell.m_X = cell.m_Y = cell.m_Z = kNowhere;
    }
    const Cell now{cell.m_X, cell.m_Y, cell.m_Z};
    if (std::exchange(asked_, true) && now == where_) return false;
    where_ = now;
    return true;
}

void Book::read(Bits& out) {
    g::Facility_Exploration* book = record();
    out = {};
    auto& rooms = *book->rooms();
    for (int i = 0; i < rooms_; i++)
        if (rooms[i]) out.add(i);
    auto& storeys = *book->hallwayLayers();
    int i = rooms_;
    for (const Square& s : squares_) {
        if (storeys[s.storey]->data()->at(s.x, s.y)) out.add(i);
        i++;
    }
}

/// As the game's own ExploreAll does it: the places, then the sum once, for it goes through the whole level every time. That one tells nobody.
void Book::open(const Bits& these) {
    g::Facility_Exploration* book = record();
    const game::Applying applying;
    auto& rooms = *book->rooms();
    for (int i = 0; i < rooms_; i++)
        if (these.has(i)) rooms[i] = true;
    auto& storeys = *book->hallwayLayers();
    int i = rooms_;
    for (const Square& s : squares_)
        if (these.has(i++)) storeys[s.storey]->data()->at(s.x, s.y) = true;
    book->UpdateExplorationProgress();
    if (auto* told = facility_->onExplore().get()) told->Invoke();
}

}  // namespace coop::map::glue
