// The transforms of the game for the core, which knows them by number.
#pragma once

#include <vector>

#include "game/ghost/template.hpp"
#include "il2/runtime.hpp"

namespace game {
struct Component;
struct GameObject;
struct Transform;
}  // namespace game

namespace coop::ghost::glue {

inline Handle number(const ::game::Transform* t) { return reinterpret_cast<Handle>(t); }
/// 0 for null and for what is destroyed.
Handle number(::game::GameObject* object);
Handle number(::game::Component* component);

/// Works on prefabs too: they have parents, names and switches like everything else, only no place in the world.
class GameTree final : public Tree {
public:
    /// Keeps the transforms of this object and of everything below it, so that a number stays that of the same one.
    explicit GameTree(::game::GameObject* root) { also(root); }
    void also(::game::GameObject* root);
    void also(::game::Transform* root);

    Handle parent(Handle) override;
    int children(Handle) override;
    Handle child(Handle, int index) override;
    std::string name(Handle) override;
    void read(Handle, Pose& local, Vec3& scale, bool& active) override;

    static ::game::Transform* transform(Handle h) { return reinterpret_cast<::game::Transform*>(h); }

private:
    std::vector<il2::Handle<il2::Object>> kept_;
};

}  // namespace coop::ghost::glue
