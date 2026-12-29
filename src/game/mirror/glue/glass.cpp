// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/HideInProxyRenderer.hpp"
#include "gen/Footlong/Magazine.hpp"
#include "gen/Footlong/RoundDisplay.hpp"
#include "gen/UnityEngine.CoreModule/Bounds.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/LightProbeUsage.hpp"
#include "gen/UnityEngine.CoreModule/Material.hpp"
#include "gen/UnityEngine.CoreModule/Mesh.hpp"
#include "gen/UnityEngine.CoreModule/MeshFilter.hpp"
#include "gen/UnityEngine.CoreModule/MeshRenderer.hpp"
#include "gen/UnityEngine.CoreModule/ReflectionProbeUsage.hpp"
#include "gen/UnityEngine.CoreModule/ShadowCastingMode.hpp"
#include "gen/UnityEngine.CoreModule/SkinnedMeshRenderer.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/fast.hpp"
#include "il2/il2.hpp"

#include "game/mirror/glue/glass.hpp"

#include <algorithm>

#include "base/mutation.hpp"

namespace coop::mirror {

namespace g = ::game;
using il2::direct;

namespace {

constexpr il2::SearchFlags kAll = il2::kChildren | il2::kInactiveToo;
constexpr int kTransparent = 2600;  // render queue from which the game itself takes a material for glass
constexpr int kSolid = 2500;        // up to this one the engine draws what is solid, and after that everything else, from the back to the front
constexpr int kOpenEnd = 3;         // rounds that look out of a magazine

u64 number(const il2::UnityBase* asset) { return asset ? u64(reinterpret_cast<uintptr_t>(il2::native(asset))) : 0; }
bool contains(const std::vector<const void*>& list, const void* one) { return std::find(list.begin(), list.end(), one) != list.end(); }

/// The engine destroys it at the end of the frame, and until then it would be seen.
void take_away(g::GameObject* object) {
    if (!il2::alive(object)) return;
    if (!COOP_MUT("twins_are_seen_once_more")) il2::fast::set_active(object, false);
    il2::destroy(object);
}

/// What a new renderer does not have by itself. Nothing in the mirror has a shadow.
void take_settings(g::Renderer* to, g::Renderer* from) {
    to->set_shadowCastingMode(g::ShadowCastingMode::Off);
    if (!from->get_receiveShadows()) to->set_receiveShadows(false);
    if (const auto usage = from->get_lightProbeUsage(); usage != g::LightProbeUsage::BlendProbes) to->set_lightProbeUsage(usage);
    if (const auto usage = from->get_reflectionProbeUsage(); usage != g::ReflectionProbeUsage::BlendProbes) to->set_reflectionProbeUsage(usage);
}

}  // namespace

// ---- all of it

bool Glass::stand(const Pose& glass) {
    const bool stood = root_.live() || things_.empty();
    if (!root_.live()) {
        things_.clear();
        g::GameObject* root = g::GameObject::New("coop mirror");
        root_ = root;
        root_transform_ = root->get_transform();
        il2::fast::set_local_scale(root_transform_, {1, 1, COOP_MUT("the_mirror_only_copies") ? 1.0f : -1.0f});
        at_ = {};
    }
    if (at_ == glass) return stood;
    il2::fast::set_pose(root_transform_, glass);
    at_ = glass;
    return stood;
}

void Glass::clear() {
    take_away(root_.get());
    root_.reset();
    root_transform_.reset();
    things_.clear();
}

// ---- things

int Glass::open(u64 key) {
    auto* object = reinterpret_cast<g::GameObject*>(uintptr_t(key));
    Thing t;
    t.used = true;
    t.object = object;
    t.transform = object->get_transform();
    g::GameObject* twins = g::GameObject::New("coop twins");
    il2::fast::set_active(twins, false);
    t.twins = twins;
    t.twins_transform = twins->get_transform();
    il2::fast::set_parent(t.twins_transform, root_transform_, false);
    const auto free = std::find_if(things_.begin(), things_.end(), [](const Thing& one) { return !one.used; });
    const int number = int(free - things_.begin());
    if (free == things_.end()) things_.push_back(std::move(t));
    else *free = std::move(t);
    return number;
}

void Glass::close(int thing) {
    Thing& t = things_[size_t(thing)];
    take_away(t.twins.get());
    t = {};
}

void Glass::paint(int thing, g::Material* with) {
    if (thing >= 0 && things_[size_t(thing)].paint.get() != with) things_[size_t(thing)].paint = with;
}

bool Glass::alive(int thing) {
    const Thing& t = things_[size_t(thing)];
    return t.object.live() && t.twins.live();
}

Pose Glass::pose(int thing) {
    Thing& t = things_[size_t(thing)];
    t.shut = !il2::fast::active_in_hierarchy(t.object);
    return il2::fast::pose(t.transform);
}

void Glass::place(int thing, const Pose& in_the_glass, float scale) {
    Thing& t = things_[size_t(thing)];
    il2::fast::set_local_pose(t.twins_transform, in_the_glass);
    if (scale == t.scale) return;
    il2::fast::set_local_scale(t.twins_transform, {scale, scale, scale});
    t.scale = scale;
}

void Glass::show(int thing, bool on) { il2::fast::set_active(things_[size_t(thing)].twins, on); }

// ---- what is drawn of one

/// Null: it has none now, or is gone.
g::Mesh* Glass::mesh_of(const Part& p) {
    g::Mesh* mesh = nullptr;
    if (p.skin) {
        if (g::Renderer* r = p.renderer.live()) mesh = direct<g::SkinnedMeshRenderer::M::get_sharedMesh>(reinterpret_cast<g::SkinnedMeshRenderer*>(r));
    } else if (g::MeshFilter* filter = p.filter.live()) {
        mesh = direct<g::MeshFilter::M::get_sharedMesh>(filter);
    }
    return il2::alive(mesh) ? mesh : nullptr;
}

/// Everything between it and the object of the thing is switched on. That object itself may be off, and then the game is not to be asked.
bool Glass::is_open(const Thing& t, const Part& p) const {
    if (!t.shut) return il2::fast::active_in_hierarchy(p.object);
    for (g::Transform* one = p.transform; one && one != t.transform.get(); one = il2::fast::parent(one))
        if (!il2::fast::active_self(one->get_gameObject())) return false;
    return true;
}

void Glass::leave_out(const Thing& t) {
    rounds_.clear();
    hidden_.clear();
    for (g::Magazine* m : *il2::get_components<g::Magazine>(t.object, kAll)) {
        auto* displays = m->roundDisplays().get();
        if (!displays || displays->size() <= kOpenEnd || COOP_MUT("every_round_is_seen")) continue;
        bool window = false;
        for (g::MeshRenderer* r : *il2::get_components<g::MeshRenderer>(m, kAll)) {
            g::Material* paint = r->get_sharedMaterial();
            window |= il2::alive(paint) && paint->get_renderQueue() >= kTransparent;
        }
        for (int i = kOpenEnd; i < displays->size(); i++) {
            g::RoundDisplay* one = (*displays)[i];
            if (!one || !one->gameObjects() || (window && i % 2 == 0)) continue;
            for (g::GameObject* o : *one->gameObjects()) rounds_.push_back(o);
        }
    }
    if (t.searched_shut && !COOP_MUT("screens_are_seen_in_holsters"))
        for (g::HideInProxyRenderer* c : *il2::get_components<g::HideInProxyRenderer>(t.object, kAll)) hidden_.push_back(c->get_transform());
}

bool Glass::left_out(g::GameObject* object) const {
    if (contains(rounds_, object)) return true;
    if (hidden_.empty()) return false;
    for (g::Transform* one = object->get_transform(); one; one = il2::fast::parent(one))
        if (contains(hidden_, one)) return true;
    return false;
}

bool Glass::search(int thing, std::vector<Found>& out) {
    Thing& t = things_[size_t(thing)];
    if (t.broken) return false;
    bool changed = false;
    if (guard(errors_, "look through a thing before the mirror", [&] { changed = look_through(t, out); })) return changed;
    // Half of its parts would have numbers that mean something else.
    t.broken = true;
    t.parts.clear();
    out.clear();
    for (int i = il2::fast::child_count(t.twins_transform); i-- > 0;) take_away(il2::fast::child(t.twins_transform, i)->get_gameObject());
    return true;
}

bool Glass::look_through(Thing& t, std::vector<Found>& out) {
    auto* all = il2::get_components<g::Renderer>(t.object, kAll);
    const bool shut = !il2::fast::active_in_hierarchy(t.object);
    bool same = size_t(all->size()) == t.all.size() && !t.all.empty() && shut == t.searched_shut;
    for (int i = 0; same && i < all->size(); i++) same = (*all)[i].get() == t.all[size_t(i)];
    if (same) return false;
    t.all.clear();
    for (g::Renderer* r : *all) t.all.push_back(r);
    t.searched_shut = shut;

    leave_out(t);
    std::vector<Part> before = std::move(t.parts);
    t.parts.clear();
    for (int number = 0; number < all->size(); number++) {
        g::Renderer* r = (*all)[number];
        // No lines, no lights, no particles.
        const bool skin = il2::is<g::SkinnedMeshRenderer>(r);
        if (!skin && !il2::is<g::MeshRenderer>(r)) continue;
        g::GameObject* object = r->get_gameObject();
        if (left_out(object)) continue;
        Found f;
        for (size_t i = 0; i < before.size() && f.was < 0; i++)
            if (before[i].renderer.get() == r) f.was = int(i);
        Part p;
        if (f.was >= 0) {
            p = std::move(before[size_t(f.was)]);
            before[size_t(f.was)] = {};
        } else {
            p.renderer = r;
            p.object = object;
            p.transform = object->get_transform();
            p.skin = skin;
            if (!skin) p.filter = il2::get_component<g::MeshFilter>(object);
            if (!skin && !p.filter) {
                // A text gets its mesh when it is first switched on. Until then it is looked for again every time.
                if (!COOP_MUT("texts_come_too_late")) t.all[size_t(number)] = nullptr;
                continue;
            }
        }
        if (g::Mesh* mesh = mesh_of(p)) {
            const g::Bounds b = mesh->get_bounds();
            f.middle = b.m_Center;
            f.radius = length(b.m_Extents);
        }
        t.parts.push_back(std::move(p));
        out.push_back(f);
    }
    for (Part& p : before) take_away(p.twin.get());
    return true;
}

void Glass::read(int thing, int part_, Look& out) {
    const Thing& t = things_[size_t(thing)];
    const Part& p = t.parts[size_t(part_)];
    out.drawn = false;
    g::Renderer* r = p.renderer.live();
    // Not whether the game holds it back (forceRenderingOff): that is about the room that it stands in.
    if (!r || !direct<g::Renderer::M::get_enabled>(r) || !is_open(t, p)) return;
    g::Mesh* mesh = mesh_of(p);
    if (!mesh) return;
    out.mesh = number(mesh);
    out.paint = number(t.paint.get() ? t.paint.get() : direct<g::Renderer::M::GetSharedMaterial>(r));
    out.at = il2::fast::pose(p.transform);
    out.scale = il2::fast::lossy_scale(p.transform);
    out.drawn = true;
}

// ---- twins

bool Glass::make(int thing, int which) {
    return guard(errors_, "a picture in the mirror", [&] {
        Part& p = part(thing, which);
        g::GameObject* object = g::GameObject::New("coop twin");
        p.twin = object;
        p.twin_transform = object->get_transform();
        il2::fast::set_parent(p.twin_transform, things_[size_t(thing)].twins_transform, false);
        p.twin_filter = il2::add_component<g::MeshFilter>(object);
        g::MeshRenderer* r = il2::add_component<g::MeshRenderer>(object);
        p.twin_renderer = r;
        direct<g::Renderer::M::set_enabled>(r, false);
        take_settings(r, p.renderer);
    });
}

void Glass::dress(int thing, int which) {
    Part& p = part(thing, which);
    g::Renderer* r = p.renderer.live();
    if (!r || !p.twin.live()) return;
    guard(errors_, "paint a picture in the mirror", [&] {
        p.twin_filter->set_sharedMesh(mesh_of(p));
        auto* materials = r->get_sharedMaterials();
        if (g::Material* instead = things_[size_t(thing)].paint.live()) materials = il2::new_array<g::Material*>(1), (*materials)[0] = instead;
        p.twin_renderer->set_sharedMaterials(materials);
        // The pane is black for whoever comes from afar, and clears when he is near. Its queue is 2990 and that of the circles 3000: they would be
        // drawn after it and shine out of the dark. Among what is not solid this number comes before the queue.
        bool solid = true;
        for (g::Material* m : *materials) solid &= !il2::alive(m) || m->get_renderQueue() <= kSolid;
        p.twin_renderer->set_sortingOrder(solid || COOP_MUT("circles_shine_through_the_dark_pane") ? 0 : -1);
    });
}

void Glass::put(int thing, int which, const Pose& beside, Vec3 scale) {
    Part& p = part(thing, which);
    if (!p.twin.live()) return;
    il2::fast::set_local_pose(p.twin_transform, beside);
    il2::fast::set_local_scale(p.twin_transform, scale);
}

void Glass::show(int thing, int which, bool on) {
    if (g::MeshRenderer* r = part(thing, which).twin_renderer.live()) direct<g::Renderer::M::set_enabled>(r, on);
}

}  // namespace coop::mirror
