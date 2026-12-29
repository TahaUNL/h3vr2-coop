// What glows in and at an open bag (frames.hpp): how the prefab describes it, and the objects that show it on a ghost.
#pragma once

#include <vector>

#include "game/ghost/frames.hpp"
#include "il2/runtime.hpp"

namespace game {
struct GameObject;
struct Material;
struct Mesh;
struct MeshFilter;
struct Renderer;
struct Transform;
}  // namespace game

namespace coop::ghost::glue {

/// Read once per prefab. Empty when it is no bag.
struct Bright {
    struct Paint {
        il2::Handle<::game::Material> material;
        int layer = 0;
    };
    struct Drawn {
        Frame frame;
        int pattern = 0, paint = 0;
        bool sign = false;  // only while the bag hangs in the air
    };
    /// The lock that says that it hangs in the air.
    struct Sign {
        il2::Handle<::game::Mesh> mesh;
        Placed at;
        int paint = 0;
    };

    static Bright read(::game::GameObject* prefab);

    std::vector<Sheet> patterns;
    std::vector<Paint> paints;
    std::vector<Drawn> frames;
    std::vector<Sign> signs;
    std::vector<Grid> pockets;
    Drawn around;                               // what is drawn around something in a pocket
    il2::Handle<::game::GameObject> open;       // is there while the bag is open, and has everything else below it
    Placed at;                                  // of that one
};

/// Of one ghost. Everything is made when the bag is seen open for the first time.
class Glow {
public:
    Glow() = default;
    Glow(const Glow&) = delete;
    Glow& operator=(const Glow&) = delete;
    ~Glow();

    /// `ghost`: its own object. The other one must outlive this.
    void begin(const Bright& bright, ::game::Transform* ghost) { bright_ = &bright, ghost_ = ghost, pose_ = bright.at.pose; }

    /// Whether the open bag is drawn, and where: relative to the ghost, in full size.
    void show(bool);
    bool shown() const { return shown_; }
    void put(const Pose&, Vec3 scale);
    /// What lies in its pockets, and whether it hangs in the air.
    void tell(std::vector<Lies> lies, bool hangs);
    void hold_back(bool);
    int drawn() const;

private:
    struct Part {
        il2::Handle<::game::GameObject> object;
        il2::Handle<::game::MeshFilter> filter;
        il2::Handle<::game::Renderer> renderer;
        il2::Handle<::game::Mesh> mesh;  // of its own
        bool made = false, on = false;
    };
    void make();
    Part make_part(const Bright::Paint&);
    void switch_part(Part&, bool on);
    void place();

    const Bright* bright_ = nullptr;
    il2::Handle<::game::Transform> ghost_;
    il2::Handle<::game::GameObject> object_;
    std::vector<Part> sheets_, signs_;  // by paint; by sign
    std::vector<Lies> lies_;
    Pose pose_;
    Vec3 scale_{1, 1, 1};
    bool hangs_ = false, shown_ = false, old_ = true, held_back_ = false;
};

}  // namespace coop::ghost::glue
