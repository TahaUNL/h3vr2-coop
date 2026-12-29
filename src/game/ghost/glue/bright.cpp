#include "gen/Footlong/BackpackWorldLockedDisplay.hpp"
#include "gen/Footlong/Bag.hpp"
#include "gen/Footlong/BoxGridRenderer.hpp"
#include "gen/Footlong/GridStorage.hpp"
#include "gen/Footlong/HoverReaction.hpp"
#include "gen/Footlong/SerializableObjectRoot.hpp"
#include "gen/Footlong/SerializableObjectRoot_ObjectEntry.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/LightProbeUsage.hpp"
#include "gen/UnityEngine.CoreModule/Material.hpp"
#include "gen/UnityEngine.CoreModule/Mesh.hpp"
#include "gen/UnityEngine.CoreModule/MeshFilter.hpp"
#include "gen/UnityEngine.CoreModule/MeshRenderer.hpp"
#include "gen/UnityEngine.CoreModule/ReflectionProbeUsage.hpp"
#include "gen/UnityEngine.CoreModule/ShadowCastingMode.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.CoreModule/Vector2Int.hpp"
#include "gen/UnityEngine.CoreModule/Vector3Int.hpp"
#include "il2/il2.hpp"

#include "game/ghost/glue/bright.hpp"

#include <algorithm>

#include "base/log.hpp"

namespace coop::ghost::glue {

namespace {

namespace g = ::game;
using il2::alive;

constexpr il2::SearchFlags kAll = il2::kChildren | il2::kInactiveToo;

template <class T>
il2::Array<T>* array_of(const std::vector<T>& list) {
    auto* array = il2::new_array<T>(int(list.size()));
    std::copy(list.begin(), list.end(), array->data());
    return array;
}
template <class T>
std::vector<T> list_of(il2::Array<T>* array) {
    return array ? std::vector<T>(array->data(), array->data() + array->size()) : std::vector<T>{};
}

/// Reads the prefab of one bag.
class Reader {
public:
    Reader(g::GameObject* prefab, Bright& out) : root_(prefab->get_transform()), out_(out) {}

    void read(g::Bag* bag) {
        g::GameObject* open = bag->openObject();
        out_.at = placed(open->get_transform());
        for (g::HoverReaction* c : *all<g::HoverReaction>()) hidden_.emplace_back(transform(c->highlightObject()));
        for (g::BackpackWorldLockedDisplay* c : *all<g::BackpackWorldLockedDisplay>()) signs_.emplace_back(transform(c->_rootObject()));
        pockets();
        for (g::BoxGridRenderer* c : *all<g::BoxGridRenderer>()) {
            g::Transform* t = c->get_transform();
            if (!t->IsChildOf(open->get_transform()) || below(t, hidden_)) continue;
            Bright::Drawn drawn = frame(c, placed(t));
            if (drawn.pattern < 0) continue;
            drawn.sign = below(t, signs_);
            fit(c, drawn.frame);
            out_.frames.push_back(std::move(drawn));
        }
        for (g::MeshRenderer* r : *all<g::MeshRenderer>()) {
            auto* filter = below(r->get_transform(), signs_) ? il2::get_component<g::MeshFilter>(r) : nullptr;
            g::Mesh* mesh = filter ? filter->get_sharedMesh() : nullptr;
            if (alive(mesh) && alive(r->get_sharedMaterial())) out_.signs.push_back({mesh, placed(r->get_transform()), paint(r->get_sharedMaterial(), r->get_gameObject())});
        }
        out_.open = open;
    }

private:
    template <class T>
    il2::Array<T*>* all() const {
        return il2::get_components<T>(root_, kAll);
    }
    static g::Transform* transform(g::GameObject* object) { return alive(object) ? object->get_transform() : nullptr; }
    static bool below(g::Transform* t, const std::vector<il2::Handle<g::Transform>>& any) {
        return std::any_of(any.begin(), any.end(), [&](const auto& one) { return one.get() && t->IsChildOf(one); });
    }
    Placed placed(g::Transform* t) const {
        if (!alive(t) || t == root_) return {};
        return coop::ghost::below(placed(il2::fast::parent(t)), il2::fast::local_pose(t), il2::fast::local_scale(t), true);
    }

    void pockets() {
        auto* written = il2::get_component<g::SerializableObjectRoot>(root_);
        storages_ = all<g::GridStorage>();
        for (g::GridStorage* c : *storages_) {
            Grid grid;
            if (written && written->Components())
                for (g::SerializableObjectRoot_ObjectEntry* e : *written->Components())
                    if (e && e->Target().get() == static_cast<g::Component*>(c)) grid.name = il2::to_utf8(e->Id());
            grid.at = placed(c->get_transform());
            grid.across = c->gridSize().m_X;
            grid.up = c->gridSize().m_Y;
            grid.cell = c->cellSize();
            grid.gap = c->cellMargin();
            out_.pockets.push_back(std::move(grid));
            g::GameObject* box = c->storedBoxPrefab();
            auto* like = alive(box) && out_.around.pattern < 0 ? il2::get_component<g::BoxGridRenderer>(box) : nullptr;
            if (like) out_.around = frame(like, {});
        }
    }

    Bright::Drawn frame(g::BoxGridRenderer* c, const Placed& at) {
        Bright::Drawn drawn;
        drawn.pattern = pattern(c->sourceMesh());
        if (drawn.pattern < 0 || !alive(c->material().get())) return {.pattern = -1};
        drawn.paint = paint(c->material(), c->get_gameObject());
        Frame& f = drawn.frame;
        f.at = at;
        f.across = std::max(1, c->m_grid().m_X);
        f.up = std::max(1, c->m_grid().m_Y);
        f.box = c->m_boxSize();
        f.middle = c->m_boxCenter();
        f.gap = c->m_gridSpacing();
        f.edge = c->m_edgeSize();
        f.turn = c->m_uv1Rotation();
        f.gleam = c->m_uv1Scale();
        return drawn;
    }

    /// The pocket that it belongs to tells it how large it is: GridStorage.SyncGrid.
    void fit(g::BoxGridRenderer* c, Frame& f) const {
        for (int i = 0; i < storages_->size(); i++) {
            g::GridStorage* s = (*storages_)[i];
            const Grid& grid = out_.pockets[size_t(i)];
            const auto whole = [&](float margin) { return Vec3{float(grid.across) * grid.cell + 2 * margin, float(grid.up) * grid.cell + 2 * margin, 0}; };
            if (c == s->gridMesh().get()) f.pocket = i, f.across = grid.across, f.up = grid.up, f.box = {grid.cell, grid.cell, 0}, f.gap = grid.gap;
            else if (c == s->gridOutlineMesh().get()) f.box = whole(s->gridOutlineMargin());
            else if (c == s->gridShadowMesh().get()) f.box = whole(s->gridShadowMargin());
        }
    }

    int pattern(g::Mesh* mesh) {
        if (!alive(mesh)) return -1;
        for (size_t i = 0; i < meshes_.size(); i++)
            if (meshes_[i].get() == mesh) return int(i);
        meshes_.emplace_back(mesh);
        out_.patterns.push_back({list_of(mesh->get_vertices()), list_of(mesh->get_normals()), list_of(mesh->get_uv()), {}, list_of(mesh->get_triangles())});
        return int(meshes_.size() - 1);
    }
    int paint(g::Material* material, g::GameObject* object) {
        const int layer = object->get_layer();
        for (size_t i = 0; i < out_.paints.size(); i++)
            if (out_.paints[i].material.get() == material && out_.paints[i].layer == layer) return int(i);
        out_.paints.push_back({material, layer});
        return int(out_.paints.size() - 1);
    }

    g::Transform* root_;
    Bright& out_;
    std::vector<il2::Handle<g::Transform>> hidden_, signs_;
    il2::Array<g::GridStorage*>* storages_ = nullptr;
    std::vector<il2::Handle<g::Mesh>> meshes_;
};

}  // namespace

Bright Bright::read(g::GameObject* prefab) {
    Bright b;
    b.around.pattern = -1;
    auto* bag = il2::get_component<g::Bag>(prefab);
    if (bag && alive(bag->openObject().get())) Reader(prefab, b).read(bag);
    return b;
}

// ---- of one ghost

Glow::~Glow() {
    if (!il2::ready()) return;
    try {
        il2::destroy(object_);
        for (const Part& p : sheets_) il2::destroy(p.mesh);
    } catch (const std::exception& e) {
        COOP_WARN("ghost: what glows could not be taken away: %s", e.what());
    }
}

void Glow::show(bool on) {
    if (on == shown_) return;
    shown_ = on;
    if (on && old_) make();
    if (object_.live()) il2::fast::set_active(object_, on);
}

void Glow::put(const Pose& pose, Vec3 scale) {
    if (!bright_) return;
    const Vec3 whole = bright_->at.scale;
    pose_ = pose;
    scale_ = {scale.x / whole.x, scale.y / whole.y, scale.z / whole.z};
    place();
}

void Glow::place() {
    if (!object_.live()) return;
    il2::fast::set_local_pose(object_->get_transform(), pose_);
    il2::fast::set_local_scale(object_->get_transform(), scale_);
}

void Glow::tell(std::vector<Lies> lies, bool hangs) {
    if (lies == lies_ && hangs == hangs_) return;
    lies_ = std::move(lies);
    hangs_ = hangs;
    old_ = true;
    if (shown_) make();
}

Glow::Part Glow::make_part(const Bright::Paint& paint) {
    Part p;
    g::GameObject* object = g::GameObject::New("coop glow");
    object->set_layer(paint.layer);
    il2::fast::set_parent(object->get_transform(), object_->get_transform(), false);
    p.filter = il2::add_component<g::MeshFilter>(object);
    auto* r = il2::add_component<g::MeshRenderer>(object);
    r->set_sharedMaterial(paint.material);
    // As BoxGridRenderer makes them.
    r->set_lightProbeUsage(g::LightProbeUsage::Off);
    r->set_reflectionProbeUsage(g::ReflectionProbeUsage::Off);
    r->set_shadowCastingMode(g::ShadowCastingMode::Off);
    if (held_back_) il2::direct<g::Renderer::M::set_forceRenderingOff>(r, true);
    p.renderer = r;
    p.object = object;
    p.made = p.on = true;
    return p;
}

void Glow::make() {
    old_ = false;
    if (!bright_ || !ghost_.live()) return;
    const Bright& b = *bright_;
    if (!object_.live()) {
        g::GameObject* object = g::GameObject::New("coop glow");
        il2::fast::set_active(object, shown_);
        il2::fast::set_parent(object->get_transform(), ghost_, false);
        object_ = object;
        place();
    }

    std::vector<Sheet> drawn(b.paints.size());
    for (const Bright::Drawn& d : b.frames)
        if (!d.sign || hangs_) draw(drawn[size_t(d.paint)], b.patterns[size_t(d.pattern)], d.frame, b.pockets, lies_, b.at.pose);
    for (const Lies& l : lies_)
        if (const int pocket = pocket_of(l, b.pockets); pocket >= 0 && b.around.pattern >= 0)
            draw(drawn[size_t(b.around.paint)], b.patterns[size_t(b.around.pattern)], around(l, b.pockets[size_t(pocket)], b.around.frame), {}, {}, b.at.pose);

    sheets_.resize(drawn.size());
    for (size_t i = 0; i < drawn.size(); i++) {
        const Sheet& s = drawn[i];
        Part& p = sheets_[i];
        switch_part(p, !s.corners.empty());
        if (s.corners.empty()) continue;
        if (!p.made) p = make_part(b.paints[i]);
        if (!p.object.live()) continue;
        g::Mesh* mesh = p.mesh.live();
        if (mesh) mesh->Clear();
        else p.mesh = mesh = g::Mesh::New();
        mesh->SetVertices(array_of(s.corners));
        mesh->set_normals(array_of(s.normals));
        mesh->SetUVs(0, array_of(s.picture));
        mesh->SetUVs(1, array_of(s.gleam));
        mesh->SetTriangles(array_of(s.triangles), 0, true);
        p.filter->set_sharedMesh(mesh);
    }
    if (hangs_ && signs_.empty())
        for (const Bright::Sign& s : b.signs) {
            Part& p = signs_.emplace_back(make_part(b.paints[size_t(s.paint)]));
            p.filter->set_sharedMesh(s.mesh);
            const Pose at = relative(b.at.pose, s.at.pose);
            il2::fast::set_local_pose(p.object->get_transform(), at);
            il2::fast::set_local_scale(p.object->get_transform(), s.at.scale);
        }
    for (Part& p : signs_) switch_part(p, hangs_);
}

void Glow::switch_part(Part& p, bool on) {
    if (p.made && p.on != on && p.object.live()) il2::fast::set_active(p.object, on);
    p.on = on;
}

void Glow::hold_back(bool on) {
    held_back_ = on;
    for (std::vector<Part>* parts : {&sheets_, &signs_})
        for (Part& p : *parts)
            if (g::Renderer* r = p.renderer.live()) il2::direct<g::Renderer::M::set_forceRenderingOff>(r, on);
}

int Glow::drawn() const {
    if (!shown_ || held_back_) return 0;
    int n = 0;
    for (const std::vector<Part>* parts : {&sheets_, &signs_})
        for (const Part& p : *parts) n += p.made && p.on;
    return n;
}

}  // namespace coop::ghost::glue
