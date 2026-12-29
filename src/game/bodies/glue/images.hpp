// The mirror in the hub, and the figures of my own player that the game draws itself: in this mirror, and on the page of
// the wrist menu that shows what he wears.
#pragma once

#include <array>
#include <memory>
#include <vector>

#include "game/bodies/port.hpp"
#include "il2/runtime.hpp"

namespace game {
struct PlayerMirror;
struct PlayerMirrorBody;
struct Transform;
}  // namespace game

namespace coop::bodies::glue {

class Images {
public:
    /// Null: there is none in this scene.
    const Mirror* mirror();
    /// The body that the game's figure of my player is the reflection of. False: there is none, or it is not seen.
    bool reflected(int link, Pose& out);
    /// After the game's scripts. It takes the wrists before my hands are drawn in a frame: they would be behind what they hold.
    void follow(const local::Player&);
    /// The figures. The scene is searched once for each rig, which comes with the scene: empty while there is none.
    std::span<Likeness* const> of_me();
    void scene_leaving() { *this = {}; }

private:
    bool looked_for_mirror_ = false;
    il2::Handle<::game::PlayerMirror> object_;
    Mirror mirror_;  // it stands still
    std::array<il2::Handle<::game::Transform>, puppet::kLinks> bones_;  // of the figure behind the glass
    u32 rig_ = 0;    // whose figures these are
    std::vector<std::unique_ptr<Likeness>> mine_;
    std::vector<Likeness*> listed_;
};

}  // namespace coop::bodies::glue
