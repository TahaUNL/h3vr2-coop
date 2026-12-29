#include "gen/Footlong.Content.Definitions/FlagtachmentFlag.hpp"
#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.Definitions/ReflexSightReticle.hpp"
#include "gen/Footlong.Content.System/ExternalReference_1.hpp"
#include "gen/Footlong.Content.System/InternalReference_1.hpp"
#include "gen/Footlong/ReflexSight.hpp"
#include "gen/Footlong/ReflexSight_IntensitySetting.hpp"
#include "gen/Unity.TextMeshPro/TMP_Text.hpp"
#include "gen/UnityEngine.CoreModule/Bounds.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/LightProbeUsage.hpp"
#include "gen/UnityEngine.CoreModule/LineRenderer.hpp"
#include "gen/UnityEngine.CoreModule/Material.hpp"
#include "gen/UnityEngine.CoreModule/Mesh.hpp"
#include "gen/UnityEngine.CoreModule/MeshFilter.hpp"
#include "gen/UnityEngine.CoreModule/MeshRenderer.hpp"
#include "gen/UnityEngine.CoreModule/ReflectionProbeUsage.hpp"
#include "gen/UnityEngine.CoreModule/ShadowCastingMode.hpp"
#include "gen/UnityEngine.CoreModule/SkinnedMeshRenderer.hpp"
#include "gen/UnityEngine.CoreModule/Texture2D.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.ParticleSystemModule/ParticleSystem.hpp"
#include "gen/UnityEngine.ParticleSystemModule/ParticleSystemRenderer.hpp"
#include "gen/UnityEngine.PhysicsModule/Physics.hpp"
#include "gen/UnityEngine.PhysicsModule/QueryTriggerInteraction.hpp"
#include "gen/UnityEngine.PhysicsModule/RaycastHit.hpp"
#include "il2/il2.hpp"

#include "game/ghost/glue/canvas.hpp"

#include <algorithm>
#include <cmath>

#include "base/log.hpp"
#include "game/content/loader.hpp"

namespace coop::ghost::glue {

namespace {

namespace g = ::game;
using il2::alive;
using il2::direct;

constexpr int kLaserLayers = 1 << 0 | 1 << 3;      // as LaserAttachment
constexpr float kCastsShadow = 0.025f;             // metres: a smaller one has no shadow of its own worth drawing
constexpr float kGoes = 0.0010f, kComes = 0.0014f;  // radius by distance: about two pixels
constexpr double kBlinkingTime = 4;                // of TechGrenade

void set_enabled(g::Renderer* r, bool on) { direct<g::Renderer::M::set_enabled>(r, on); }
void hold_back(g::Renderer* r, bool on) { direct<g::Renderer::M::set_forceRenderingOff>(r, on); }

/// Settings of a renderer that a new one does not have by itself.
void take_settings(g::Renderer* to, g::Renderer* from, bool shadow) {
    const auto casts = shadow ? from->get_shadowCastingMode() : g::ShadowCastingMode::Off;
    if (casts != g::ShadowCastingMode::On) to->set_shadowCastingMode(casts);
    if (!from->get_receiveShadows()) to->set_receiveShadows(false);
    if (const auto usage = from->get_lightProbeUsage(); usage != g::LightProbeUsage::BlendProbes) to->set_lightProbeUsage(usage);
    if (const auto usage = from->get_reflectionProbeUsage(); usage != g::ReflectionProbeUsage::BlendProbes) to->set_reflectionProbeUsage(usage);
}

}  // namespace

SceneCanvas::~SceneCanvas() {
    if (!il2::ready()) return;
    try {
        il2::destroy(object_);
        for (const OwnMaterial& m : own_) il2::destroy(m.material);
    } catch (const std::exception& e) {
        COOP_WARN("ghost: could not be taken away: %s", e.what());
    }
}

void SceneCanvas::begin(const Model& model, const Template& t) {
    g::GameObject* object = g::GameObject::New("coop ghost");
    il2::fast::set_active(object, false);
    object_ = object;
    root_ = object->get_transform();
    parts_.resize(t.parts.size());
    for (size_t i = 0; i < parts_.size(); i++) parts_[i].pose = t.parts[i].rest, parts_[i].scale = t.parts[i].rest_scale;
    model_ = &model;
    template_ = &t;
    if (model.open_part() >= 0) glow_.begin(model.bright(), root_);
}

// ---- parts

SceneCanvas::PartObject* SceneCanvas::object_of(int part) {
    PartObject& o = parts_[size_t(part)];
    return o.object.live() ? &o : nullptr;
}

/// A copy of one object of the prefab, without what hangs on it. Nothing in it has woken up yet.
g::GameObject* SceneCanvas::copy(const Source& source) {
    g::GameObject* object = il2::instantiate(source.object.get(), root_.get(), false);
    g::Transform* t = object->get_transform();
    for (int n = il2::fast::child_count(t); n-- > 0;) il2::destroy_now(il2::fast::child(t, n)->get_gameObject());
    for (g::Component* c : *il2::get_components<g::Component>(object)) {
        if (il2::is<g::Transform>(c) || il2::is<g::Renderer>(c) || il2::is<g::MeshFilter>(c) || il2::is<g::TMP_Text>(c) || il2::is<g::ParticleSystem>(c)) continue;
        const std::string what = il2::class_name(c);
        il2::destroy_now(object);
        il2::fail("there is a %s on it", what.c_str());
    }
    return object;
}

void SceneCanvas::make(int part) {
    if (!root_.live()) return;
    const Part& p = template_->parts[size_t(part)];
    const Source& source = model_->source(part);
    if (!source.renderer) return;
    PartObject& o = parts_[size_t(part)];
    g::GameObject* object = source.copied ? copy(source) : g::GameObject::New("coop part");
    g::Transform* t = object->get_transform();
    o.copied = source.copied;
    o.radius = source.radius;
    if (source.copied) {
        il2::fast::set_active(object, false);
        o.renderer = il2::get_component<g::Renderer>(object);
        set_enabled(o.renderer, true);
    } else {
        il2::fast::set_parent(t, root_, false);
        g::Renderer* r = nullptr;
        if (p.kind == PartKind::Skinned) {
            // Without bones the mesh hangs on the object itself, and only its shape changes.
            auto* skinned = il2::add_component<g::SkinnedMeshRenderer>(object);
            skinned->set_sharedMesh(source.mesh);
            skinned->set_localBounds(source.renderer->get_localBounds());
            r = skinned;
        } else {
            auto* filter = il2::add_component<g::MeshFilter>(object);
            filter->set_sharedMesh(source.mesh);
            r = il2::add_component<g::MeshRenderer>(object);
            o.filter = filter;
        }
        set_enabled(r, false);
        il2::Array<g::Material*>* materials = source.renderer->get_sharedMaterials();
        if (source.own != Own::No && source.own != Own::Chance && materials->size() > 0 && alive((*materials)[0].get())) (*materials)[0] = own_material(source.own, (*materials)[0]);
        r->set_sharedMaterials(materials);
        take_settings(r, source.renderer, source.radius > kCastsShadow);
        o.renderer = r;
    }
    if (behind_) hold_back(o.renderer, true);
    il2::fast::set_local_pose(t, p.rest);
    il2::fast::set_local_scale(t, p.rest_scale);
    o.pose = p.rest;
    o.scale = p.rest_scale;
    o.transform = t;
    o.object = object;
}

void SceneCanvas::switch_part(PartObject& o) {
    const bool on = o.wanted && o.near;
    if (on == o.on) return;
    o.on = on;
    if (o.copied) il2::fast::set_active(o.object, on);
    else set_enabled(o.renderer, on);
    if (&o - parts_.data() == model_->open_part()) glow_.show(on);
}

void SceneCanvas::show_part(int part, bool on) {
    PartObject* o = object_of(part);
    if (!o) return;
    o->wanted = on;
    switch_part(*o);
}

void SceneCanvas::put_part(int part, const Pose& pose, Vec3 scale) {
    PartObject& o = parts_[size_t(part)];
    const bool sized = !(scale == o.scale);
    o.pose = pose;
    o.scale = scale;
    if (!o.object.live()) return;  // a muzzle: others ask where it is
    il2::fast::set_local_pose(o.transform, pose);
    if (part == model_->open_part()) glow_.put(pose, scale);
    if (!sized) return;
    il2::fast::set_local_scale(o.transform, scale);
    // As StoreBox.UpdatePullTag does it.
    if (scale.y > 0 && model_->source(part).own == Own::Strip) each_own(Own::Strip, [&](g::Material* m) { m->SetVector("_BaseMap_ST", {scale.x / scale.y, 1, 0, 0}); });
}

void SceneCanvas::set_mesh(int part, u16 candidate) {
    PartObject* o = object_of(part);
    g::Mesh* mesh = model_->mesh(candidate);
    if (!o || !alive(mesh)) return;
    if (o->filter) o->filter->set_sharedMesh(mesh);
    else if (auto* skinned = il2::try_cast<g::SkinnedMeshRenderer>(o->renderer.get())) skinned->set_sharedMesh(mesh);
}

void SceneCanvas::set_material(int part, u16 candidate) {
    PartObject* o = object_of(part);
    g::Material* material = model_->material(candidate);
    if (!o || !alive(material)) return;
    const int at = model_->source(part).material_index;
    if (at == 0) {
        o->renderer->set_sharedMaterial(material);
        return;
    }
    il2::Array<g::Material*>* materials = o->renderer->get_sharedMaterials();
    if (at >= materials->size()) return;
    (*materials)[at] = material;
    o->renderer->set_sharedMaterials(materials);
}

void SceneCanvas::set_blend(int part, float weight) {
    PartObject* o = object_of(part);
    if (auto* skinned = o ? il2::try_cast<g::SkinnedMeshRenderer>(o->renderer.get()) : nullptr) direct<g::SkinnedMeshRenderer::M::SetBlendShapeWeight>(skinned, 0, weight);
}

void SceneCanvas::set_text(int part, const std::string& text) {
    PartObject* o = object_of(part);
    if (auto* label = o ? il2::get_component<g::TMP_Text>(o->object.get()) : nullptr) label->set_text(text);
}

// ---- rounds

void SceneCanvas::make_round(int spot, const Template& round, bool fired) {
    const Model* model = loader_.model(&round);
    if (!model || !root_.live()) return;
    if (rounds_.size() <= size_t(spot)) rounds_.resize(size_t(spot) + 1);
    RoundObject& o = rounds_[size_t(spot)];
    if (!o.object.live()) {
        o = {};
        g::GameObject* object = g::GameObject::New("coop round");
        il2::fast::set_active(object, false);
        o.transform = object->get_transform();
        il2::fast::set_parent(o.transform, root_, false);
        o.object = object;
    }
    int used = 0;
    for (int part : model->look_of_round(fired)) {
        const Source& source = model->source(part);
        g::Material* material = source.renderer->get_sharedMaterial();
        if (o.pieces.size() == size_t(used)) {
            // One mesh per object, as everywhere: the others hang on the first.
            g::GameObject* object = used == 0 ? o.object.get() : g::GameObject::New("coop round");
            if (used > 0) il2::fast::set_parent(object->get_transform(), o.transform, false);
            RoundObject::Piece piece;
            piece.filter = il2::add_component<g::MeshFilter>(object);
            g::Renderer* r = il2::add_component<g::MeshRenderer>(object);
            take_settings(r, source.renderer, false);
            if (behind_) hold_back(r, true);
            piece.renderer = r;
            o.pieces.push_back(std::move(piece));
        }
        RoundObject::Piece& piece = o.pieces[size_t(used++)];
        piece.filter->set_sharedMesh(source.mesh);
        piece.renderer->set_sharedMaterial(material);
        if (used > o.used) set_enabled(piece.renderer, true);
    }
    for (int i = used; i < o.used; i++) set_enabled(o.pieces[size_t(i)].renderer, false);
    o.used = used;
}

void SceneCanvas::show_round(int spot, bool on) {
    if (size_t(spot) >= rounds_.size() || !rounds_[size_t(spot)].object.live()) return;
    RoundObject& o = rounds_[size_t(spot)];
    if (o.on != on) il2::fast::set_active(o.object, on);
    o.on = on;
}

void SceneCanvas::put_round(int spot, const Pose& pose) {
    if (size_t(spot) < rounds_.size() && rounds_[size_t(spot)].object.live()) il2::fast::set_local_pose(rounds_[size_t(spot)].transform, pose);
}

// ---- materials of its own

g::Material* SceneCanvas::own_material(Own kind, g::Material* source) {
    for (const OwnMaterial& m : own_)
        if (m.kind == kind && m.source == source) return m.material;
    g::Material* material = g::Material::New(source);
    own_.push_back({kind, source, material});
    if (kind == Own::Scope) material->DisableKeyword("_ENABLED");  // only for him who looks through
    if (kind == Own::Reflex) {
        auto* sight = il2::get_component_in_children<g::ReflexSight>(model_->prefab(), true);
        if (sight && sight->_holographic()) material->EnableKeyword("HOLOGRAPHIC");
        else material->DisableKeyword("HOLOGRAPHIC");
        material->SetTexture("_MainTex", g::Texture2D::get_blackTexture());  // until its reticle is here
    }
    return material;
}

template <class F>
void SceneCanvas::each_own(Own kind, F&& f) {
    for (const OwnMaterial& m : own_)
        if (g::Material* material = m.material.live(); material && m.kind == kind) f(material);
}

/// Puts the picture where it belongs when it has arrived.
void SceneCanvas::print(Print& p) {
    if (p.done || p.picture.busy()) return;
    p.done = true;
    if (g::Texture* texture = p.picture.texture()) each_own(p.kind, [&](g::Material* m) { m->SetTexture(p.property, texture); });
}

void SceneCanvas::set_sight(const Sight& s) {
    auto* sight = il2::get_component_in_children<g::ReflexSight>(model_->prefab(), true);
    if (!sight) return;
    auto* colors = sight->_reticleColors().get();
    auto* strengths = sight->_reticleIntensities().get();
    auto* reticles = sight->_reticles().get();
    g::ReflexSightReticle* reticle = nullptr;
    if (reticles && s.reticle < reticles->size() && !(*reticles)[s.reticle].TryGetAsset(reticle)) reticle = nullptr;
    each_own(Own::Reflex, [&](g::Material* m) {
        if (colors && s.color < colors->size()) m->SetColor("_ReticleColor", (*colors)[s.color]);
        if (strengths && s.intensity < strengths->size()) m->SetFloat("_ReticleIntensity", (*strengths)[s.intensity].Intensity);
        m->SetVector("_ReticlePosSize", s.place);
        m->SetVector("_SDFData", s.edge);
        if (alive(reticle) && reticle->_isSDF()) m->EnableKeyword("USE_SDF");
        else m->DisableKeyword("USE_SDF");
    });
    if (alive(reticle)) print_ = {small_assets().get(reticle->_reticleTexture().get()), "_MainTex", Own::Reflex, false};
    print(print_);
}

void SceneCanvas::set_flag(const std::string& ref_id) {
    auto* flag = content::asset<g::FlagtachmentFlag>(ref_id);
    if (!flag) return;
    print_ = {small_assets().get(flag->_texture().get()), "_BaseMap", Own::Flag, false};
    print(print_);
}

void SceneCanvas::set_decal(const Decal& decal) {
    g::ItemDef* item = content::item(decal.contents);
    if (!item) return;
    each_own(Own::Decal, [&](g::Material* m) { m->SetVector("_DecalMap_ST", decal.place); });
    print_ = {small_assets().get(item->_icon().get()), "_DecalMap", Own::Decal, false};
    print(print_);
}

// ---- lights

/// Whoever puts one into his pocket has stopped it (TechGrenade.OnDisable).
void SceneCanvas::set_activated(bool on) {
    blinks_ = on;
    blink_until_ = 0;
    if (g::ParticleSystem* light = blink_.live()) return il2::fast::set_active(light->get_gameObject(), on);
    for (size_t i = 0; on && i < parts_.size() && root_.live(); i++) {
        if (template_->parts[i].kind != PartKind::Particles) continue;
        g::GameObject* object = copy(model_->source(int(i)));
        il2::fast::set_local_pose(object->get_transform(), template_->parts[i].rest);
        il2::fast::set_active(object, true);
        blink_ = il2::get_component<g::ParticleSystem>(object);
        return;
    }
}

void SceneCanvas::frame(double now) {
    print(print_);
    if (!blinks_) return;
    if (blink_until_ == 0) blink_until_ = now + kBlinkingTime, next_blink_ = now + 0.4;
    if (now < next_blink_) return;
    if (g::ParticleSystem* light = blink_.live()) light->Play();
    next_blink_ += blink_until_ - now > 1 ? 0.4 : 0.2;
    blinks_ = now < blink_until_ && blink_.live() != nullptr;
}

void SceneCanvas::set_beam(const Beam* beam) {
    const Laser& laser = template_->laser;
    PartObject* line = laser.line >= 0 ? object_of(laser.line) : nullptr;
    PartObject* dot = laser.dot >= 0 ? object_of(laser.dot) : nullptr;
    const auto turn = [&](PartObject* o, bool on) {
        if (o) o->wanted = on, switch_part(*o);
    };
    if (beam && line) {
        if (auto* renderer = il2::try_cast<g::LineRenderer>(line->renderer.get())) {
            direct<g::LineRenderer::M::SetPosition>(renderer, 1, Vec3{0, 0, beam->length / std::max(scale_, 0.01f)});
            direct<g::LineRenderer::M::set_endWidth>(renderer, beam->end_width);
        }
    }
    if (beam && beam->hits && dot) {
        il2::fast::set_position(dot->transform, beam->dot);
        const float size = beam->dot_size / std::max(scale_, 0.01f);
        il2::fast::set_local_scale(dot->transform, {size, size, size});
    }
    turn(line, beam != nullptr);
    turn(dot, beam && beam->hits);
}

float SceneCanvas::reach(const Pose& from, float range) {
    g::RaycastHit hit{};
    using Cast = g::Physics::M::Raycast_Vector3_Vector3_RaycastHit_ref_Single_Int32_QueryTriggerInteraction;
    const bool hits = direct<Cast>(from.p, from.q * Vec3{0, 0, 1}, hit, range, kLaserLayers, g::QueryTriggerInteraction::Ignore);
    return hits ? hit.m_Distance : -1;
}

// ---- all of it

void SceneCanvas::show(bool on) {
    if (object_.live()) il2::fast::set_active(object_, on);
    shown_ = on;
}

void SceneCanvas::place(const Pose& world, float scale) {
    pose_ = world;
    if (!root_.live()) return;
    il2::fast::set_pose(root_, world);
    if (scale != scale_) il2::fast::set_local_scale(root_, {scale, scale, scale});
    scale_ = scale;
}

void SceneCanvas::look_from(Vec3 eyes) {
    if (!shown_ || !root_.live()) return;
    const float away = distance(eyes, pose_.p);
    for (size_t i = 0; i < parts_.size(); i++) {
        PartObject& o = parts_[i];
        if (!o.object || o.radius <= 0) continue;
        const PartKind kind = template_->parts[i].kind;
        if (kind == PartKind::Line || kind == PartKind::Dot) continue;
        const float size = o.radius * scale_ * std::max({std::fabs(o.scale.x), std::fabs(o.scale.y), std::fabs(o.scale.z)});
        const bool near = size > away * (o.near ? kGoes : kComes);
        if (near == o.near) continue;
        o.near = near;
        if (o.object.live()) switch_part(o);
    }
}

void SceneCanvas::behind_walls(bool behind) {
    if (behind == behind_ || !root_.live()) return;
    behind_ = behind;
    for (const PartObject& o : parts_)
        if (g::Renderer* r = o.renderer.live()) hold_back(r, behind);
    for (const RoundObject& round : rounds_)
        for (const RoundObject::Piece& piece : round.pieces)
            if (g::Renderer* r = piece.renderer.live()) hold_back(r, behind);
    glow_.hold_back(behind);
}

int SceneCanvas::drawn() const {
    if (behind_) return 0;
    int n = 0;
    for (const PartObject& o : parts_) n += o.on;
    for (const RoundObject& r : rounds_) n += r.on ? r.used : 0;
    return n + glow_.drawn();
}

}  // namespace coop::ghost::glue
