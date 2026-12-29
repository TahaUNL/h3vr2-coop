// Everything outside the campaign that needs a rule of its own when several players are in one scene: targets, timed
// challenges, the practical shooting range, lessons, what a sandbox puts out by itself (docs/SCENES.md, section 8).
// This is all that the other features see of it.
#pragma once

#include <memory>

namespace coop::mod {
class Module;
}

namespace coop::ranges {

/// The scene is about to go, and everything in it still stands: a lesson that runs ends now and gives the player back
/// his own way of walking, which would stay in his settings file otherwise. For the scene feature, on every machine,
/// before it lets FLSceneManager.SceneTransitionAsync begin. A second call does no harm.
void before_leaving_scene();

std::unique_ptr<mod::Module> make_module();

}  // namespace coop::ranges
