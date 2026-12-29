// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/CommonStatusEffects.hpp"
#include "gen/Footlong/CarryWeightsSO_WeightClass.layout.hpp"
#include "gen/Footlong/HandCollider.hpp"
#include "gen/Footlong/Input.hpp"
#include "gen/Footlong/Input_XRKeyCode.hpp"
#include "gen/Footlong/IStatusEffectCollection.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigBody_EBodyState.hpp"
#include "gen/Footlong/SosigLink.hpp"
#include "gen/Footlong/StatusEffect.hpp"
#include "gen/Footlong/StatusEffectCollection.hpp"
#include "gen/Footlong/Throwable.hpp"
#include "gen/UnityEngine.CoreModule/Bounds.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Mesh.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/BoxCollider.hpp"
#include "gen/UnityEngine.PhysicsModule/CapsuleCollider.hpp"
#include "gen/UnityEngine.PhysicsModule/MeshCollider.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "gen/UnityEngine.PhysicsModule/SphereCollider.hpp"
#include "il2/fast.hpp"
#include "il2/il2.hpp"

#include "game/led/glue/things.hpp"

#include <algorithm>
#include <cmath>

#include "base/mutation.hpp"
#include "game/enemies/enemies.hpp"
#include "game/local_player.hpp"
#include "game/stores/stores.hpp"

namespace coop::led::glue {

namespace g = ::game;

namespace {

/// In its own space, not scaled yet.
bool shape_of(g::Collider* c, Vec3& middle, Vec3& half) {
    if (auto* box = il2::try_cast<g::BoxCollider>(c)) {
        middle = box->get_center(), half = box->get_size() * 0.5f;
    } else if (auto* capsule = il2::try_cast<g::CapsuleCollider>(c)) {
        const float r = capsule->get_radius(), h = std::max(capsule->get_height() * 0.5f, r);
        const int along = capsule->get_direction();
        middle = capsule->get_center(), half = {along == 0 ? h : r, along == 1 ? h : r, along == 2 ? h : r};
    } else if (auto* ball = il2::try_cast<g::SphereCollider>(c)) {
        const float r = ball->get_radius();
        middle = ball->get_center(), half = {r, r, r};
    } else if (auto* mesh = il2::try_cast<g::MeshCollider>(c)) {
        g::Mesh* of = mesh->get_sharedMesh();
        if (!il2::alive(of)) return false;
        const g::Bounds b = of->get_bounds();
        middle = b.m_Center, half = b.m_Extents;
    } else {
        return false;
    }
    return finite(middle) && finite(half);
}

/// One more solid part of what stands `here`, in its space.
void add_shape(g::Collider* c, const Pose& here, std::vector<Box>& boxes, float& reach) {
    Vec3 middle, half;
    if (!shape_of(c, middle, half)) return;
    g::Transform* t = c->get_transform();
    const Vec3 scaled = il2::fast::lossy_scale(t);
    const Pose at = il2::fast::pose(t);
    const Box box{relative(here, {at.point(scale(middle, scaled)), at.q}), {std::fabs(half.x * scaled.x), std::fabs(half.y * scaled.y), std::fabs(half.z * scaled.z)}};
    reach = std::max(reach, length(box.at.p) + length(box.half));
    boxes.push_back(box);
}

}  // namespace

bool Palm::there() const { return hand.live() && body.live() && top.live(); }
bool Held::there() const { return throwable.live() && body.live() && top.live() && item.live(); }

bool Palm::look(g::HandCollider* palm) {
    if (il2::alive(palm) && hand.get() == palm && there() && !boxes.empty()) return true;
    hand = il2::alive(palm) ? palm : nullptr;
    body = hand.live() ? palm->rigidbody().get() : nullptr;
    top = hand.live() ? palm->get_transform() : nullptr;
    boxes.clear(), reach = 0;
    if (!there()) return false;
    // The finger is solid only while it points at something.
    add_shape(palm->palmCol(), il2::fast::pose(top.get()), boxes, reach);
    return true;
}

bool Held::look(rep::EntityId id) {
    const items::Moving m = items::moving(id);
    if (!m) return throwable.reset(), body.reset(), top.reset(), item.reset(), false;
    if (body.get() == m.body && item.get() == m.item && !boxes.empty()) return true;
    throwable = m.throwable, body = m.body, top = m.top, item = m.item;
    boxes.clear(), reach = 0;
    const Pose here = il2::fast::pose(m.item);
    for (g::Collider* c : *il2::get_components<g::Collider>(m.top, il2::kChildren))
        if (!c->get_isTrigger()) add_shape(c, here, boxes, reach);
    return true;
}

Pose Held::pose() const { return il2::fast::pose(item.get()); }
Moves Held::moves() const { return {il2::fast::velocity(body.get()), il2::fast::angular_velocity(body.get())}; }

bool is_closed(g::HandCollider* palm) {
    g::Input* buttons = g::Singleton_1<g::Input*>::_instance();
    return il2::alive(buttons) && buttons->GetButton(g::Input_XRKeyCode::Grip, palm->hand());
}

Hold hold_of(g::Throwable* t) {
    Hold hold;
    hold.responsiveness = t->responsiveness();
    if (t->clampHoldingForces()) hold.force = std::min(hold.force, t->maxHoldingForce()), hold.torque = std::min(hold.torque, t->maxHoldingTorque());
    return hold;
}

namespace {
constexpr float kBeside = 1;  // metres from the middle of his body, beyond the length of what strikes
}  // namespace

bool beside_his_own(Vec3 at, float reach) { return enemies::mine_alone_near(at, reach + kBeside) && !COOP_MUT("he_strikes_through_his_own"); }
bool beside_one_he_does_not_see(rep::PeerId guest, Vec3 at, float reach) { return stores::unknown_merchant_near(guest, at, reach + kBeside) && !COOP_MUT("he_strikes_whom_he_does_not_see"); }

Powers my_powers() {
    Powers p;
    g::Player* me = local::rig();
    if (!il2::alive(me)) return p;
    p.weight = me->_currentWeightClass().MeleeDamageScale;
    if (auto* effects = reinterpret_cast<g::IStatusEffectCollection*>(me->_statusEffectCollection().get())) {
        g::StatusEffect* strong = nullptr;
        if (effects->TryGetStatusEffect(g::CommonStatusEffects::get_MuscleMeat(), strong) && strong) p.meat = strong->Magnitude_backing();
    }
    return p;
}

// ---- enemies

bool Enemy::look() {
    g::Sosig* he = enemies::sosig_of(id);
    if (!il2::alive(he) || !il2::alive(he->body().get()) || !he->body()->links()) return false;
    if (sosig_.get() == he) return true;
    sosig_ = he, root_ = he->get_transform();
    const auto& links = *he->body()->links();
    for (int i = 0; i < kLinks; i++) {
        g::SosigLink* l = i < int(links.size()) ? links[i] : nullptr;
        links_[size_t(i)] = il2::alive(l) ? l : nullptr;
        at_[size_t(i)] = il2::alive(l) ? l->get_transform() : nullptr;
    }
    record_.clear();
    return true;
}

bool Enemy::step(double shown) {
    if (!look() || !root_.live()) return false;
    Stand now;
    now.time = shown;
    now.legs = il2::fast::position(root_.get());
    now.limp = sosig_->body()->BodyState_backing() != g::SosigBody_EBodyState::InControl;
    for (size_t i = 0; i < size_t(kLinks); i++) {
        g::SosigLink* l = links_[i].live();
        now.gone[i] = !l || !at_[i].live() || l->IsExploded_backing();
        moves_[i] = {};
        if (now.gone[i]) continue;
        now.links[i] = il2::fast::pose(at_[i].get());
        if (g::Rigidbody* body = l->get_rigidbody(); il2::alive(body)) moves_[i] = {body->GetPointVelocity(now.links[i].p), il2::fast::angular_velocity(body)};
    }
    record_.add(now);
    return true;
}

}  // namespace coop::led::glue
