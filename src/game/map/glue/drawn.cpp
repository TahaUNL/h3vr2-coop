// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/FacilityMap3D.hpp"
#include "gen/Footlong/GeneratedLevel.hpp"
#include "gen/Footlong/LevelLayout.hpp"
#include "gen/UnityEngine.CoreModule/Bounds.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Material.hpp"
#include "gen/UnityEngine.CoreModule/MeshRenderer.hpp"
#include "gen/UnityEngine.CoreModule/Shader.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/fast.hpp"
#include "il2/il2.hpp"

#include "game/map/glue/drawn.hpp"

#include "base/mutation.hpp"

namespace coop::map::glue {

namespace g = ::game;
namespace fast = il2::fast;

namespace {

i32 colour() {
    static const i32 id = g::Shader::PropertyToID("_Color");
    return id;
}

Vec4 wide(Vec3 v) { return {v.x, v.y, v.z, 0}; }

}  // namespace

void Maps::drawn(g::FacilityMap3D* map, const Marks& marks) {
    // It is drawn once while it is still being built too, before there is anything on it.
    if (!map->IsMapConstructed_backing() || map->zoom() == 0) return;
    g::MeshRenderer* mine = map->playerIcon();
    g::Transform* root = map->mapTransform();
    if (!il2::alive(mine) || !il2::alive(root)) return;
    Map& m = find(map);

    const Drawn how{.origin = fast::position(root),
                    .shifted = map->Position_backing(),
                    .zoom = map->zoom(),
                    .half = map->viewportSize() * 0.5f,
                    .fade = map->viewportEdgeFadeDistance(),
                    .cell = m.cell,
                    .size = fast::local_scale(mine->get_transform()).x};
    for (size_t peer = 0; peer < marks.size(); peer++) {
        const Mark& mark = marks[peer];
        Figurine& f = m.of[peer];
        g::MeshRenderer* renderer = f.renderer.live();
        if (!mark.there) {
            if (renderer) renderer->set_enabled(false);
            continue;
        }
        if (!renderer || COOP_MUT("paints_pile_up")) {
            f = {};
            f.object = il2::instantiate(mine->get_gameObject(), root);
            f.object->set_name("coop mark");
            f.at = f.object->get_transform();
            f.renderer = renderer = il2::get_component<g::MeshRenderer>(f.object);
            const g::Bounds box = renderer->get_localBounds();
            f.shape = {box.m_Center, box.m_Extents};
            // Never the renderer's own `material`: that would put a copy on whatever is asked, on my player's mark too. This one is cut off and fades at the
            // edge of the window like the rooms.
            g::Material* paint = COOP_MUT("my_own_mark_is_painted") ? mine->get_sharedMaterial() : g::Material::New(mine->get_sharedMaterial());
            f.paint = paint;
            f.light = {-1, -1, -1};
            paint->set_name("coop mark");
            paint->SetFloat(g::FacilityMap3D::prop_EnableBounds(), 1);
            paint->SetVector(g::FacilityMap3D::prop_BoundsExtents(), wide(how.half));
            paint->SetFloat(g::FacilityMap3D::prop_BoundsTransition(), how.fade);
            renderer->set_sharedMaterial(paint);
        }
        const Stand stand = stand_of(mark, how, f.shape);
        // In every frame, like the game with its own: what hides a thing in a hand switches off all that is drawn of it.
        renderer->set_enabled(stand.seen);
        if (!stand.seen) continue;
        fast::set_local_pose(f.at, stand.at);
        fast::set_local_scale(f.at, {stand.size, stand.size, stand.size});
        f.paint->SetVector(g::FacilityMap3D::prop_BoundsCenter(), wide(how.middle()));
        if (f.light != mark.light) f.paint->SetColor(colour(), f.light = mark.light);
    }
}

Maps::Map& Maps::find(g::FacilityMap3D* map) {
    for (Map& m : maps_)
        if (m.it.get() == map) return m;
    // Of those that are gone, with what hung in them, only our paints are left.
    std::erase_if(maps_, [](Map& m) {
        if (m.it.live()) return false;
        for (Figurine& f : m.of) il2::destroy(f.paint.get());
        return true;
    });
    Map& m = maps_.emplace_back();
    m.it = map;
    g::GeneratedLevel* level = g::FacilityMap3D::get_Level();
    m.cell = level->layout()->get_cellSize();
    return m;
}

void Maps::take_away(bool objects) {
    for (Map& m : maps_)
        for (Figurine& f : m.of) {
            if (g::GameObject* object = f.object.get(); objects && il2::alive(object)) {
                fast::set_active(object, false);  // the engine destroys it at the end of the frame
                il2::destroy(object);
            }
            il2::destroy(f.paint.get());
        }
    maps_.clear();
}

void Maps::clear() {
    if (!COOP_MUT("marks_outlive_the_session")) take_away(true);
}

int Maps::marks() const {
    int n = 0;
    for (const Map& m : maps_)
        for (const Figurine& f : m.of) n += il2::alive(f.object.get());
    return n;
}

}  // namespace coop::map::glue
