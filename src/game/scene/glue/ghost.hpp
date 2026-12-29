// A dead player is not there: nothing of the game finds him, and he sets nothing off. Whoever is out until the next level walks about like that and
// watches; so it holds from the first death on, and not only for the rare one after which he watches (docs/SCENES.md, 4).
//
// All of it are hooks behind switches in one list. While everybody lives none of them runs, and one line brings all of it back.
#pragma once

#include <vector>

#include "il2/hook.hpp"
#include "il2/runtime.hpp"

namespace game {
struct Collider;
struct RaycastResult;
struct Rigidbody;
}  // namespace game

namespace coop::scene::glue {

class Ghost {
public:
    void install(Feature&);
    /// Once per frame, before the game's scripts. `watcher`: he walks about.
    void update(bool ghost, bool watcher);
    bool on() const { return ghost_; }
    void new_scene() { leaves_.clear(), kept_.clear(), kept_shut_ = false; }

    /// Of what a ray of his has met: only what belongs to his own menus.
    static void keep_own_menus(il2::List<::game::RaycastResult>&);
    /// It does not stop his feet.
    bool goes_through(::game::Collider*) const;

private:
    void find_leaves();

    std::vector<il2::HookSwitch> of_ghosts_, of_watchers_;
    bool ghost_ = false, watcher_ = false;
    bool kept_shut_ = false;  // the game has asked to open a room for him
    std::vector<const void*> leaves_;                     // of the doors of this scene, by their bodies, sorted
    std::vector<il2::Handle<::game::Rigidbody>> kept_;  // so that none of these is somebody else some day
};

}  // namespace coop::scene::glue
