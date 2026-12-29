// What dying costs. The game's score knows one death, the one that ends a run, and takes its price for it. Here everybody dies more than once in a level,
// and death number n costs n times that (run/deaths.hpp). What they have cost is written on the results.
#pragma once

#include <vector>

#include "base/types.hpp"
#include "game/run/deaths.hpp"
#include "il2/runtime.hpp"

namespace game {
struct FacilityScore;
struct FacilityScoreDisplay;
}  // namespace game

namespace coop::run::glue {

class Score {
public:
    /// FacilityScoreTracker.FinalizeScore: the level is over, or my player is taken out of it, and these deaths are what the score has to pay for. They are
    /// kept with it, because the total is asked for again later: for the experience, the list of the campaign, the history of the run.
    void finished(::game::FacilityScore* score, const Bill& bill);
    void forget(::game::FacilityScore* score);

    /// FacilityScore.GetTotalScore has said this. FacilityRun.GetTotalScore asks it for every level, also for a single one.
    void correct(::game::FacilityScore* score, i32& total) const;
    /// FacilityScoreDisplay.Display has written its lines.
    void write(::game::FacilityScoreDisplay* display, ::game::FacilityScore* score) const;

private:
    Bill bill(::game::FacilityScore* score) const;
    /// So many times the price of a death that the game has not taken itself. Below 0: it has taken one that was paid for before.
    int more(::game::FacilityScore* score) const;
    static i32 price(::game::FacilityScore* score);

    static constexpr size_t kMost = 32;
    struct Level {
        il2::Handle<::game::FacilityScore> score;
        Bill bill;
    };
    std::vector<Level> levels_;
};

}  // namespace coop::run::glue
