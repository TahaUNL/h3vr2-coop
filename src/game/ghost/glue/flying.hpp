// Spent cases on their way to the ground. They are only seen, and clink once: no body, no collider, nobody bumps into them, and
// nobody can pick them up. The game's own cases lie on the owner's machine.
#pragma once

#include <vector>

#include "game/content.hpp"
#include "game/ghost/prefab_store.hpp"
#include "il2/runtime.hpp"

namespace game {
struct Collider;
struct GameObject;
struct Transform;
}  // namespace game

namespace coop::ghost::glue {

class FlyingCases {
public:
    void throw_out(content::Index round, const Pose& from, Vec3 velocity, double now);
    void frame(double now, float dt);
    void clear();
    size_t size() const { return flying_.size(); }

private:
    struct Case {
        PrefabRef prefab;  // its mesh is that of the prefab
        il2::Handle<::game::GameObject> object;
        il2::Handle<::game::Transform> transform;
        Pose pose;
        Vec3 velocity, spin;
        float floor = 0;
        il2::Handle<::game::Collider> ground;
        double until = 0;
        bool lies = false;
        bool heard = false;  // or soon
        float bang = 0;      // m/s with which it has come down, while that is still to be heard
    };
    void clink(const Case&);

    std::vector<Case> flying_;
    u32 count_ = 0;
    int count_silent_ = 0;  // sounds that have failed
};

}  // namespace coop::ghost::glue
