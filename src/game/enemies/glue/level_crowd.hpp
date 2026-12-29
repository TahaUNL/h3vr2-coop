// Everybody whom a level has from its beginning, on the host: counted as soon as the level is finished, and in one that was made for more
// than one player filled up while it is still dark (more.hpp). Nobody is let in before that is done, and nobody appears afterwards.
#pragma once

#include "il2/il2.hpp"

#include <vector>

#include "game/enemies/enemies.hpp"
#include "game/enemies/glue/host_game.hpp"
#include "game/enemies/more.hpp"
#include "il2/guard.hpp"

namespace game {
struct LevelLayout;
struct LevelLayoutUtils_EnemyEncounterGroup;
struct LevelLayoutUtils_HallEnemies;
struct LevelLayoutUtils_PatrolHall;
struct LevelLayout_Layer;
struct SosigBehaviorPatrol;
struct Vector2Int;
}  // namespace game

namespace coop::enemies::glue {

class LevelCrowd {
public:
    LevelCrowd(Feature& singles, GameHost& game) : singles_(singles), game_(game) {}

    // ---- from hooks: the game sends its own patrols into a hall
    /// Its seed for them, or another one in a level for more than one player.
    i32 luck_of_next_hall(i32 seed) { return notes() ? more_.luck_of_next_hall(seed) : seed; }
    void hall(const ::game::LevelLayoutUtils_PatrolHall&, ::game::LevelLayout*, const ::game::LevelLayoutUtils_HallEnemies&);

    /// Once per frame, on the host.
    void update();
    /// The level that stands is complete.
    bool ready() const;
    const Crowd& crowd() const { return crowd_; }
    Census census();

    /// The scene goes, or the session ends: who has not been added by now is not added any more.
    void forget();

private:
    struct Hall {
        il2::Handle<::game::LevelLayout_Layer> storey;
        il2::Handle<il2::List<::game::Vector2Int>> path;
        il2::Handle<::game::LevelLayout> layout;
        il2::Handle<::game::LevelLayoutUtils_EnemyEncounterGroup> group;
        il2::Handle<::game::SosigBehaviorPatrol> behavior;
    };

    bool notes();
    void patrol(const Hall&, i32 seed);

    Feature& singles_;
    GameHost& game_;
    More more_;
    std::vector<Hall> halls_;
    std::vector<Thing> things_;
    Crowd crowd_;
    u32 visit_ = 0;         // the scene that all of this is about
    bool began_ = false;    // the game's own have been counted
    bool complete_ = false;
};

}  // namespace coop::enemies::glue
