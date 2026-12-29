// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/FirearmBase.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/LocalPoint.hpp"
#include "gen/Footlong/MeleeWeapon.hpp"
#include "gen/Footlong/Storable.hpp"
#include "gen/UnityEngine.CoreModule/Bounds.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Mesh.hpp"
#include "gen/UnityEngine.CoreModule/MeshFilter.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/fast.hpp"
#include "il2/il2.hpp"

#include "game/items/glue/sizes.hpp"

#include <algorithm>
#include <unordered_map>

namespace coop::items {

namespace g = ::game;

namespace {

constexpr float kSmall = 0.06f;  // half of it

bool drawn(g::Transform* t, g::Transform* root) {
    for (; t && t != root; t = il2::fast::parent(t))
        if (!il2::fast::active_self(t->get_gameObject())) return false;
    return true;
}

Size read(g::GameObject* prefab) {
    Size size;
    g::Transform* root = prefab->get_transform();
    const Pose origin = il2::fast::pose(root);
    Vec3 low{1e9f, 1e9f, 1e9f}, high = -low;
    for (g::MeshFilter* f : *il2::get_components<g::MeshFilter>(prefab, il2::kChildren | il2::kInactiveToo)) {
        g::Mesh* mesh = f->get_sharedMesh();
        g::Transform* t = f->get_transform();
        if (!il2::alive(mesh) || !drawn(t, root)) continue;
        const g::Bounds b = mesh->get_bounds();
        const Pose at = relative(origin, il2::fast::pose(t));
        const Vec3 scaled = il2::fast::lossy_scale(t);
        for (int corner = 0; corner < 8; corner++) {
            const Vec3 e{corner & 1 ? b.m_Extents.x : -b.m_Extents.x, corner & 2 ? b.m_Extents.y : -b.m_Extents.y, corner & 4 ? b.m_Extents.z : -b.m_Extents.z};
            const Vec3 p = at.point(scale(b.m_Center + e, scaled));
            low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
            high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
        }
    }
    if (low.x <= high.x && finite(low) && finite(high)) size.middle = (low + high) * 0.5f, size.half = (high - low) * 0.5f;
    else size.half = {kSmall, kSmall, kSmall};
    if (auto* thing = il2::get_component_in_children<g::Interactable>(prefab, true)) size.both_hands = thing->twoHandGrabAllowed();
    if (auto* stored = il2::get_component<g::Storable>(prefab))
        if (g::LocalPoint* point = stored->PocketOrigin(); point && finite(point->localPosition())) size.hook = point->localPosition();
    // One can strike with nearly everything, but the game says so of most things only when they stand there: what is meant to strike, and a gun, for that has a butt.
    if (il2::get_component_in_children<g::FirearmBase>(prefab, true)) size.strikes = Port::Strikes::Gun;
    else if (il2::get_component_in_children<g::MeleeWeapon>(prefab, true)) size.strikes = Port::Strikes::Blade;
    return size;
}

struct Entry {
    Size size;
    bool known = false;
    content::Prefab prefab;  // until it is
};

}  // namespace

namespace {
std::unordered_map<content::Index, Entry>& known_sizes() {
    static std::unordered_map<content::Index, Entry> all;
    return all;
}
}  // namespace

void forget_unread_sizes() {
    std::erase_if(known_sizes(), [](const auto& one) { return !one.second.known; });
}

const Size* size_of(content::Index item) {
    std::unordered_map<content::Index, Entry>& all = known_sizes();
    if (item == content::kNone) return nullptr;
    const auto [it, first] = all.try_emplace(item);
    Entry& e = it->second;
    if (first) e.prefab = content::Prefab(item);
    if (!e.known) {
        if (e.prefab.failed()) e.size.half = {kSmall, kSmall, kSmall};
        else if (e.prefab.ready()) e.size = read(e.prefab.get());
        else return nullptr;
        e.known = true;
        e.prefab = {};
    }
    return &e.size;
}

}  // namespace coop::items
