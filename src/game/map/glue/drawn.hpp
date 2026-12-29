// The others on the maps that my player holds. A map shows itself only in his hand, so there are two at most. Each has marks of its own: copies of the
// game's mark for himself, in paints of ours.
#pragma once

#include <array>
#include <vector>

#include "game/map/marks.hpp"
#include "il2/runtime.hpp"

namespace game {
struct FacilityMap3D;
struct GameObject;
struct Material;
struct MeshRenderer;
struct Transform;
}  // namespace game

namespace coop::map::glue {

class Maps {
public:
    /// The game has just drawn this one, and nobody has seen it yet.
    void drawn(::game::FacilityMap3D* map, const Marks& marks);
    /// Everything of ours goes.
    void clear();
    /// The scene goes with all that hangs in it. The paints belong to no scene.
    void scene_leaving() { take_away(false); }

    int maps() const { return int(maps_.size()); }
    int marks() const;

private:
    struct Figurine {
        il2::Handle<::game::GameObject> object;
        il2::Handle<::game::Transform> at;
        il2::Handle<::game::MeshRenderer> renderer;
        il2::Handle<::game::Material> paint;
        Color light;
        Figure shape;
    };
    struct Map {
        il2::Handle<::game::FacilityMap3D> it;
        float cell = 1;
        std::array<Figurine, size_t(rep::kMaxPeers)> of;
    };

    Map& find(::game::FacilityMap3D* map);
    void take_away(bool objects);

    std::vector<Map> maps_;
};

}  // namespace coop::map::glue
