// How much more a level has for two, three and four players than for one: rooms and halls, loot, enemies, the ones who come when
// an alarm rings. All these numbers stand here and nowhere else. They are a matter of taste: who finds a stage too full or too empty
// after an evening moves one of them. What must hold whatever they say (lists, pools, limits) is in tests/scenes/size_tests.cpp.
// What is done with them: docs/SCENES.md, 3, and docs/ENEMIES.md, 2.
//
// Stages count from 0: Upper Reach, Offices, Warehouses, Habs, Stilts, Bridge. Every row has three columns: 2, 3 and 4 players.
#pragma once

#include <algorithm>
#include <array>
#include <string_view>

#include "base/types.hpp"

namespace coop::run {

inline constexpr int kMostPlayers = 4;
inline constexpr int kStages = 6;
inline constexpr int kGrowing = 5;  // the bridge is the same for everybody

/// For 2, 3 and 4 players.
template <class T>
using ForPlayers = std::array<T, kMostPlayers - 1>;

// ---- rooms and halls. Added to what the level has for one, so that levels of free play with the same plan grow like those of the campaign

/// Rooms one behind the other: first the checkpoints, then the fights, so that something lies behind a checkpoint.
struct Row {
    int checkpoints = 0, fights = 0;
    friend bool operator==(const Row&, const Row&) = default;
};

struct Rooms {
    int supply = 0, store = 0;                  // small ones beside the halls: loot and no enemies

    Row left;                                   // stage 0: at the end of the way that does not lead to the exit
    int ring = 0;                               // stage 1: rooms in the ring, each with a side room of its own
    int warehouses = 0;                         // stage 2: in a row, each with a pit below
    int stairs = 0;                             //          between the storeys: never more than there are warehouses
    int first_quarters = 0, last_quarters = 0;  // stage 3: dead ends at the first stairs; before the exit
    bool first_checkpoint = false;              // stage 4: before the stilts
    bool checkpoint_supply = false;             //          a supply room beside every checkpoint, else beside three of four

    friend bool operator==(const Rooms&, const Rooms&) = default;
};

/// The way to the exit hardly grows. What grows are side ways, round ways and dead ends, so that it pays to split up, and nobody who is
/// alone has further to go. About half as many rooms again for three players, not three times as many: two who split walk the same halls.
/// Four get the rooms of three, with more in them: one step further a level has up to 34,000 objects, where the largest of the game itself
/// has 24,000, and nobody knows whether the headset carries that.
inline constexpr ForPlayers<Rooms> kMoreRooms[kGrowing] = {
    // 0: behind the supply room of the left way, so that all is as it was near the start. There are three fight rooms in the game.
    {{{.supply = 1, .left = {.fights = 1}},
      {.supply = 1, .store = 1, .left = {.checkpoints = 1, .fights = 1}},
      {.supply = 1, .store = 1, .left = {.checkpoints = 1, .fights = 1}}}},
    // 1: a longer ring is a round way. From seven rooms on (three are there) the picture stands still for seconds while it is drawn.
    {{{.supply = 1, .ring = 1},
      {.supply = 2, .store = 1, .ring = 2},
      {.supply = 2, .store = 1, .ring = 2}}},
    // 2: second stairs make a round way, and the way to the exit shorter. There are three pits in the game.
    {{{.supply = 1, .stairs = 1},
      {.supply = 2, .warehouses = 1, .stairs = 1},
      {.supply = 2, .warehouses = 1, .stairs = 1}}},
    // 3: grows least: it has the most enemies and is the heaviest to draw. There are four quarters in the game, and all of them are there
    // already, so each of these is a second one of its kind.
    {{{.supply = 1, .first_quarters = 1},
      {.supply = 2, .first_quarters = 1, .last_quarters = 1},
      {.supply = 2, .first_quarters = 1, .last_quarters = 1}}},
    // 4: the hall of stilts cannot grow, and a second one would be the same again and 400 metres more. So what is before and beside it.
    {{{.supply = 1, .first_checkpoint = true},
      {.supply = 2, .first_checkpoint = true, .checkpoint_supply = true},
      {.supply = 2, .first_checkpoint = true, .checkpoint_supply = true}}},
};
/// A ring is not made longer than this, whatever level it is.
inline constexpr int kLongestRing = 6;

// ---- loot: times this

struct Loot {
    int money = 1;      // of the whole level, to be shared out among its rooms
    int places = 1;     // things that one place may hold
    int terminals = 1;  // metal in an ammunition terminal: all players make their rounds out of the same
};
/// Money alone does next to nothing, because most places hold one thing. With the rooms on top each of two or three finds about what he finds
/// alone, and each of four, in the rooms of three, some three quarters of it.
inline constexpr ForPlayers<Loot> kMoreLoot = {
    {{.money = 2, .places = 2, .terminals = 2}, {.money = 3, .places = 3, .terminals = 3}, {.money = 4, .places = 3, .terminals = 4}}};

// ---- enemies

/// So many fight in a level in all, without civilians and drones. The level brings them itself, and more of them when it is larger; only
/// who is missing then is added. It grows less than the number of players: one shot calls the whole level, and who has fired it can be alone.
inline constexpr ForPlayers<int> kFighters[kGrowing] = {
    {7, 9, 11},    // for one: 5
    {24, 28, 32},  // 19
    {27, 31, 35},  // 21
    {38, 42, 46},  // 33, and all of them run at the player
    {21, 25, 28},  // 16
};
/// Not the same number every time: so much of it more or less, by the seed of the level.
inline constexpr float kFightersSpread = 0.15f;
/// Added are patrols alone, one in every hall and then a second one in every hall: whoever is alone meets one after the other. A second
/// group in a room would be there all at once.
inline constexpr int kPatrolsOnTop = 2;
/// Nobody is added when so many live there, civilians too. With so many drones it goes on until a patrol brings another one. (What the
/// game itself sends is not cut.)
inline constexpr ForPlayers<int> kMostAlive = {48, 52, 56};
inline constexpr int kMostDrones = 24;
/// The lower halls of stage 3 may have eight patrols each in the game. With more halls that would be a flood.
inline constexpr int kFloodedStage = 3, kPatrolsInAHall = 4;

/// So many come out of the tubes when an alarm rings, for the players who are there at that moment: they all go to one place, and somebody
/// may be alone there. One comes out of each tube, and stage 3 has three.
inline constexpr ForPlayers<int> kResponders[kStages] = {
    {2, 3, 3},  // for one: 2
    {2, 2, 3},  // 1
    {3, 3, 4},  // 2
    {3, 3, 3},  // 3
    {3, 4, 4},  // 3
    {1, 1, 1},  // 1
};
/// So many living ones the game, the network and the headset have been tried with. The wave of an alarm is not enlarged beyond that.
inline constexpr int kMostLiving = 64;

// ---- reading it

/// For a number of players that comes from anywhere.
constexpr bool grows_for(int players) { return players >= 2; }
template <class T>
constexpr const T& of(const ForPlayers<T>& row, int players) {
    return row[size_t(std::clamp(players, 2, kMostPlayers) - 2)];
}

constexpr Rooms more_rooms(int stage, int players) { return grows_for(players) && stage >= 0 && stage < kGrowing ? of(kMoreRooms[stage], players) : Rooms{}; }
constexpr Loot more_loot(int players) { return grows_for(players) ? of(kMoreLoot, players) : Loot{}; }
/// 0: as many as there are.
constexpr int fighters(int stage, int players) { return grows_for(players) && stage >= 0 && stage < kGrowing ? of(kFighters[stage], players) : 0; }
/// `stock`: what the game would send; never fewer. `living`: before they come.
constexpr int responders(int stage, int players, int stock, int living) {
    if (!grows_for(players) || stage < 0 || stage >= kStages) return stock;
    return std::max(stock, std::min(of(kResponders[stage], players), kMostLiving - living));
}

/// Of a level of the campaign, by its reference id. -1: it is none of them.
constexpr int stage_of(std::string_view level) {
    constexpr std::string_view kNames[kStages] = {"FLevel_Bunker1_UpperReach", "FLevel_Bunker2_Offices", "FLevel_Bunker3_Warehouses", "FLevel_Bunker4_Habs", "FLevel_Bunker5_Stilts", "FLevel_Bunker6_Bridge"};
    level.remove_prefix(level.rfind('/') + 1);  // from 0 when there is none
    for (int i = 0; i < kStages; i++)
        if (level == kNames[i]) return i;
    return -1;
}

}  // namespace coop::run
