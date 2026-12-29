// The plan of the level that stands here, and the game's own book of what its player has explored of it (Facility.Exploration).
#pragma once

#include <vector>

#include "game/map/explored.hpp"
#include "il2/runtime.hpp"

namespace game {
struct Facility;
struct Facility_Exploration;
}  // namespace game

namespace coop::map::glue {

struct Plan {
    u32 number = 0;  // out of the rooms and halls: the same on all machines that have built the same level
    int places = 0;  // the rooms in the order of the game, behind them the squares of the halls: storey by storey, x outside, y inside
};

class Book final : public LevelPort {
public:
    /// Of the scene with this number. Null: no level stands there, it is not finished, or it has more places than there is room for. Read once.
    const Plan* plan(u32 visit);
    /// The scene goes.
    void forget();
    /// The game has just been kept from opening the place where my player is. It asks again until it may.
    void kept_shut() { kept_shut_ = true; }

    bool has_record() override;
    bool moved() override;
    void read(Bits& out) override;
    void open(const Bits& these) override;

private:
    struct Square {
        u8 storey;
        i16 x, y;  // in the data of the grid
        friend bool operator==(const Square&, const Square&) = default;
    };
    struct Cell {
        i32 x, y, z;
        friend bool operator==(const Cell&, const Cell&) = default;
    };

    /// Null: my player is not out yet, or no level stands.
    ::game::Facility_Exploration* record();
    void look();

    u32 visit_ = 0;
    bool looked_ = false;
    il2::Handle<::game::Facility> facility_;
    Plan plan_;
    int rooms_ = 0;
    std::vector<Square> squares_;

    bool asked_ = false;  // moved(), in this scene
    Cell where_{};
    bool kept_shut_ = false;
};

}  // namespace coop::map::glue
