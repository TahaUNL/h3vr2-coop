// Which scene stands here, and how far a level is.
#pragma once

#include "game/scene/port.hpp"
#include "game/scene/scene.hpp"
#include "il2/runtime.hpp"

namespace game {
struct Facility;
struct LootPoint;
struct Player;
struct SceneDef;
}  // namespace game

namespace coop::scene::glue {

/// The rig in the scene that stands. Null: between two scenes.
::game::Player* rig();
/// The one of a level. Null: this scene is none.
::game::Facility* facility();

class Watch {
public:
    /// Also from hooks: the scripts of a new scene begin before the next frame of the mod. True: another scene stands
    /// here than at the last call.
    bool look();
    /// See scene::built(). Looks once per frame, whoever asks. `number`: of the frame.
    bool built(double now, u64 number);

    const Scene& scene() const { return scene_; }
    /// The scene of the last look() still stands.
    bool stands() const;
    /// FLSceneManager has begun a transition.
    static bool loading();
    static LevelState level();
    /// Changes as long as the generator gets on.
    static u64 progress();

private:
    bool finished(double now, u64 number);
    bool loot_is_out(double now);

    Scene scene_;
    il2::Handle<::game::Player> player_;  // keeps the address from being used again
    il2::Handle<::game::SceneDef> def_;
    u64 looked_ = 0, since_ = 0;  // numbers of frames: the last look, and since when the scene stands or its level is done
    bool built_ = false;
    il2::Handle<il2::Array<::game::LootPoint*>> loot_points_;
    int missing_ = -1;
    double missing_since_ = 0;
};

}  // namespace coop::scene::glue
