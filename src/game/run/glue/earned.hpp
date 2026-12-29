// What my player has earned in a level that has not ended for him: what he has sent off by tube, and his score. The game keeps both with the level, and they
// are gone with it. Here they come along.
#pragma once

#include <memory>

#include "game/scene/port.hpp"
#include "il2/runtime.hpp"

namespace game {
struct CompoundObjectState;
struct FacilityRun_Level;
struct FacilityScore;
}  // namespace game

namespace coop::run::glue {

struct Earned final : scene::Earnings {
    il2::Handle<il2::List<::game::CompoundObjectState*>> loot;  // the level's own list
    il2::Handle<::game::FacilityScore> score;                   // … and score: they grow as long as it stands
    bool keeps_loot = false;  // FacilityGameMode.keepExtractedLoot
    float experience = 0;     // xpMultiplier; 0: this mode brings none
    il2::Handle<::game::FacilityRun_Level> level;  // of his run, whose board gets what has brought him experience
    bool ended = false;       // the level has: its results are written down, and nobody will read them
};

/// See scene::Port::earnings(), give_back(), pay_out(), set_time() and set_alarm().
/// `level`: the one that stands, in the run that the game has. Null: that is another run by now.
std::shared_ptr<Earned> earned_here(::game::FacilityRun_Level* level);
bool give_back(Earned& earned);
bool can_be_paid();
/// True: something has come into it.
bool loot_into_his_stash(Earned& earned);
void experience_for(Earned& earned);
void set_time(float seconds);
void set_alarm();

}  // namespace coop::run::glue
