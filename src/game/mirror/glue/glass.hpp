// The twins in the scene: plain objects with the meshes and materials of what they are the reflection of, below one that stands at the glass and
// turns everything round. The engine sees an odd number of negative scales and turns the faces round by itself.
#pragma once

#include <vector>

#include "game/mirror/twins.hpp"
#include "il2/guard.hpp"
#include "il2/runtime.hpp"

namespace game {
struct GameObject;
struct Material;
struct Mesh;
struct MeshFilter;
struct MeshRenderer;
struct Renderer;
struct Transform;
}  // namespace game

namespace coop::mirror {

inline u64 key_of(const ::game::GameObject* object) { return u64(reinterpret_cast<uintptr_t>(object)); }

class Glass final : public Scene {
public:
    /// `errors`: of single pictures. One that cannot be made is no reason to leave out the rest.
    explicit Glass(Feature& errors) : errors_(errors) {}

    /// Before anything else in a frame. False: the scene has taken along what was there, and no thing is open any more.
    bool stand(const Pose& glass);
    /// The scene ends, or this feature: nothing of it stays.
    void clear();
    /// All of this thing is painted with that and not as the real one is. Null: it is not.
    void paint(int thing, ::game::Material*);

    int open(u64 key) override;
    void close(int thing) override;
    bool alive(int thing) override;
    Pose pose(int thing) override;
    bool search(int thing, std::vector<Found>& out) override;
    void read(int thing, int part, Look& out) override;
    void place(int thing, const Pose& in_the_glass, float scale) override;
    void show(int thing, bool on) override;
    bool make(int thing, int part) override;
    void dress(int thing, int part) override;
    void put(int thing, int part, const Pose& beside, Vec3 scale) override;
    void show(int thing, int part, bool on) override;

private:
    struct Part {
        il2::Handle<::game::Renderer> renderer;
        il2::Handle<::game::GameObject> object;
        il2::Handle<::game::Transform> transform;
        bool skin = false;  // and has its mesh itself
        il2::Handle<::game::MeshFilter> filter;
        // its twin
        il2::Handle<::game::GameObject> twin;
        il2::Handle<::game::Transform> twin_transform;
        il2::Handle<::game::MeshFilter> twin_filter;
        il2::Handle<::game::MeshRenderer> twin_renderer;
    };
    struct Thing {
        bool used = false, shut = false;  // its object is switched off, now …
        bool searched_shut = false;       // … and when it was looked through
        bool broken = false;              // that has failed: nothing of it is seen
        il2::Handle<::game::GameObject> object;
        il2::Handle<::game::Transform> transform;
        il2::Handle<::game::GameObject> twins;  // above them
        il2::Handle<::game::Transform> twins_transform;
        float scale = 1;
        il2::Handle<::game::Material> paint;
        std::vector<const void*> all;  // every renderer that there was when it was looked through, only to be compared
        std::vector<Part> parts;
    };

    Part& part(int thing, int part) { return things_[size_t(thing)].parts[size_t(part)]; }
    bool look_through(Thing&, std::vector<Found>& out);
    static ::game::Mesh* mesh_of(const Part&);
    bool is_open(const Thing&, const Part&) const;
    void leave_out(const Thing&);
    bool left_out(::game::GameObject*) const;

    Feature& errors_;
    Pose at_;
    il2::Handle<::game::GameObject> root_;
    il2::Handle<::game::Transform> root_transform_;
    std::vector<Thing> things_;
    std::vector<const void*> rounds_;  // objects of rounds deep in a magazine: nobody sees them
    std::vector<const void*> hidden_;  // objects below which the game draws nothing of what is stored
};

}  // namespace coop::mirror
