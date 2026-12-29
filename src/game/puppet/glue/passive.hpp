// Copies of the game's prefabs that do nothing by themselves. A copy is made under an inactive object, where nothing of it
// runs; what must not run at all is taken out before it is let go.
#pragma once

#include "il2/runtime.hpp"

namespace game {
struct GameObject;
struct Transform;
}  // namespace game

namespace coop::puppet::glue {

/// A copy that sleeps: no Awake has run on it.
::game::GameObject* sleeping_copy(::game::GameObject* prefab, const char* name);

/// The empty object under which they sleep goes, until the next one is made.
void clear_the_bedroom();

/// Now it wakes: Awake runs on everything, also on what is switched off, and OnEnable on what is switched on.
void wake(::game::Transform* copy, ::game::Transform* parent);

/// Takes all scripts out of a sleeping copy for which `keep` is false, with its bodies, joints and triggers.
void strip(::game::GameObject* copy, bool (*keep)(const il2::Object* script));

/// For everything on and below it.
void set_layer(::game::GameObject* object, int layer);

}  // namespace coop::puppet::glue
