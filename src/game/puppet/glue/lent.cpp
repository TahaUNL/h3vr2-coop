#include "gen/Footlong/GrabPoint.hpp"
#include "gen/Footlong/IPlayingSound.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/InteractionHand.hpp"
#include "gen/Footlong/Audio.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigBody_EBodyState.hpp"
#include "gen/Footlong/SosigBrain.hpp"
#include "gen/Footlong/SosigDamageRenderer.hpp"
#include "gen/Footlong/SosigHands.hpp"
#include "gen/Footlong/SosigLink.hpp"
#include "gen/Footlong/SosigLink_CutState.hpp"
#include "gen/Footlong/SosigLocomotor.hpp"
#include "gen/Footlong/SosigWearable.hpp"
#include "gen/Footlong/SosigWearable_HardAttach.hpp"
#include "gen/Footlong/SosigWearable_HardAttach_Link.hpp"
#include "gen/Footlong/Sosig_SoundState.hpp"
#include "gen/Footlong/Throwable.hpp"
#include "gen/Footlong/VirtualJoint.hpp"
#include "gen/Footlong/VirtualRigidbody.hpp"
#include "gen/UnityEngine.AIModule/NavMesh.hpp"
#include "gen/UnityEngine.AIModule/NavMeshAgent.hpp"
#include "gen/UnityEngine.AIModule/NavMeshHit.hpp"
#include "gen/UnityEngine.CoreModule/Behaviour.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Time.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.ParticleSystemModule/ParticleSystem.hpp"
#include "gen/UnityEngine.PhysicsModule/CapsuleCollider.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "gen/UnityEngine.PhysicsModule/RigidbodyInterpolation.hpp"

#include "game/puppet/glue/common.hpp"

#include "game/puppet/glue/lent.hpp"

#include <algorithm>
#include <limits>
#include <vector>

#include "base/mutation.hpp"
#include "game/puppet/bleeding.hpp"
#include "game/sound/sound.hpp"

namespace coop::puppet::glue {

namespace {

using State_ = ::game::SosigBody_EBodyState;

/// Which way he looks, standing upright.
Quat upright(Quat q) {
    const Vec3 ahead = q * Vec3{0, 0, 1};
    return look_rotation(normalized(Vec3{ahead.x, 0, ahead.z}, {0, 0, 1}));
}

void enable(::game::Behaviour* script, bool on) {
    if (il2::alive(script)) script->set_enabled(on);
}

}  // namespace

Lent::Lent(::game::Sosig* sosig) : sosig_(sosig), body_(sosig->body()) {
    auto* links = body_->links().get();
    if (!links || links->size() != kLinks) il2::fail("this is no sosig: %s", il2::name_of(sosig).c_str());
    for (int i = 0; i < kLinks; i++) {
        ::game::SosigLink* link = (*links)[i];
        if (!il2::alive(link)) continue;
        part_[size_t(i)] = {il2::Handle<::game::SosigLink>(link), il2::Handle<::game::Transform>(link->get_transform())};
    }
    moved_.to(this->links(), il2::fast::realtime());
}

bool Lent::alive() const { return sosig_.live() && body_.live(); }

template <class F>
void Lent::each(F&& f) const {
    for (int i = 0; i < kLinks; i++)
        if (::game::SosigLink* l = part_[size_t(i)].link.live(); l && !l->IsExploded_backing()) f(i, *l);
}

/// Not his brain: everybody is silent whose brain is known here, and he is to talk with my player.
void Lent::introduce(u32 number) const {
    if (!alive()) return;
    const auto know = [number](const void* object, int link) { g_crowd.know(object, number, link); };
    ::game::Sosig* sosig = sosig_;
    ::game::SosigBody* body = body_;
    know(body, -1);
    know(body->damageRenderer().get(), -1);
    know(sosig, -1);
    know(sosig->get_transform(), -1);
    know(sosig->hands().get(), -1);
    each([&](int i, ::game::SosigLink& link) {
        know(&link, i);
        know(part_[size_t(i)].transform.get(), i);
        know(link.collider().get(), i);
        know(link.virtualRigidbody().get(), i);
        // A head with a hat is one body, and that is an object above both.
        ::game::Rigidbody* whole = link.get_rigidbody();
        if (!il2::alive(whole)) return;
        know(whole, i);
        know(whole->get_transform(), i);
    });
}

// ---- objects

::game::SosigBody* Lent::body() const { return body_.live(); }
::game::GameObject* Lent::root() const { return sosig_.live() ? sosig_->get_gameObject() : nullptr; }
::game::SosigDamageRenderer* Lent::paint() const {
    ::game::SosigDamageRenderer* skin = body_.live() ? body_->damageRenderer().get() : nullptr;
    return il2::alive(skin) ? skin : nullptr;
}
::game::SosigLink* Lent::link(int i) const { return part_[size_t(i)].link.live(); }
::game::Transform* Lent::transform(int i) const { return part_[size_t(i)].transform.live(); }

bool Lent::has_burst(int i) const {
    const ::game::SosigLink* l = part_[size_t(i)].link.live();
    return !l || const_cast<::game::SosigLink*>(l)->IsExploded_backing();
}
bool Lent::is_cut(int i) const {
    const ::game::SosigLink* l = part_[size_t(i)].link.live();
    return !l || const_cast<::game::SosigLink*>(l)->IsJointSevered_backing();
}

Links Lent::links() const {
    Links now = moved_.links();
    for (size_t i = 0; i < kLinks; i++)
        if (::game::Transform* t = part_[i].transform.live()) now[i] = il2::fast::pose(t);
    return now;
}

Motion Lent::motion_of(int i) const {
    if (led_) return moved_.motions()[size_t(i)];
    ::game::SosigLink* l = part_[size_t(i)].link.live();
    ::game::Rigidbody* whole = l ? l->get_rigidbody() : nullptr;
    return il2::alive(whole) ? Motion{il2::fast::velocity(whole), il2::fast::angular_velocity(whole)} : Motion{};
}

// ---- who moves him

/// The flag of the game's own setter can say that already, while the body says something else (SosigBody.BodyPhysics goes past it).
void Lent::hold_still(::game::SosigLink& link) const {
    if (::game::VirtualRigidbody* v = link.virtualRigidbody(); il2::alive(v)) v->set_IsKinematic(true);
    ::game::Rigidbody* whole = link.get_rigidbody();
    if (!il2::alive(whole)) return;
    il2::fast::set_kinematic(whole, true);
    whole->set_interpolation(::game::RigidbodyInterpolation::None);
    // How far a hand may be from him the host says. On one who stands the game lets it slip off after 0.3 m, and nobody changes that as long as his body does nothing.
    ::game::Interactable* own = link.get_Interactable();
    ::game::Interactable* handle = il2::alive(own) ? own->get_Root() : nullptr;
    if (::game::Throwable* thrown = il2::alive(handle) ? handle->get_throwable() : nullptr; il2::alive(thrown) && !COOP_MUT("the_hand_slips_off_him"))
        thrown->autoDropDistance() = std::numeric_limits<float>::infinity();
}

void Lent::take_over() {
    if (led_ || !alive()) return;
    led_ = true;
    enable(sosig_->brain(), false);
    enable(body_, false);
    if (::game::SosigLocomotor* legs = sosig_->locomotor(); il2::alive(legs)) {
        enable(legs, false);
        enable(legs->nav(), false);
    }
    each([this](int, ::game::SosigLink& link) { hold_still(link); });
    moved_.forget();
    moved_.to(links(), il2::fast::realtime());
    // His body does not bleed as long as it does nothing.
    const float rate = body_->bleedRate();
    if (COOP_MUT("he_bleeds_for_ever")) return;
    body_->bleedRate() = 0;
    if (::game::IPlayingSound* sound = body_->bleedPlayingSound()) {
        sound->Stop();
        body_->bleedPlayingSound() = nullptr;
    }
    if (::game::ParticleSystem* effect = body_->bleedFX(); il2::alive(effect)) effect->Stop();
    if (rate > Bleeding::kStops && wound_.link >= 0 && !has_burst(wound_.link)) blood_.flow(body_, transform(wound_.link), wound_.at, wound_.direction, rate, true);
}

void Lent::place(const Links& links) {
    if (!led_ || !alive()) return;
    for (const Pose& p : links)
        if (!finite(p)) return;
    moved_.to(links, il2::fast::realtime());
    // Where he is for whoever asks: the rooms, his shadow, the quests that want to know how far my player is from him.
    ::game::Transform* self = sosig_->get_transform();
    const Vec3 middle = links[kTorso].p;
    if (body_->BodyState_backing() == State_::InControl) {
        const float feet = links[kLowerLegs].p.y - kLowestLink * il2::fast::lossy_scale(self).y;
        il2::fast::set_pose(self, {{middle.x, feet, middle.z}, upright(links[kTorso].q)});
    } else {
        il2::fast::set_position(self, middle);
    }
    each([&](int i, ::game::SosigLink& link) {
        ::game::Rigidbody* whole = link.get_rigidbody();
        if (!il2::alive(whole)) return;
        // With a hat the head has no body of its own, and the one above both does not stand quite where the head is.
        ::game::Transform *top = whole->get_transform(), *own = part_[size_t(i)].transform;
        const Pose to = top == own || COOP_MUT("he_hangs_beside_his_place") ? links[size_t(i)] : links[size_t(i)] * relative(il2::fast::pose(own), il2::fast::pose(top));
        // As with every picture: a blade in it is joined to it, and would stay behind.
        if (link.cutStates()->size() > 0) il2::fast::move_to(whole, to);
        else il2::fast::set_pose(top, to);
    });
}

/// He was only dazed, and has never lain there: he goes on from where he has staggered to.
void Lent::stand_up_here() {
    ::game::Transform* self = sosig_->get_transform();
    ::game::NavMeshHit floor{};
    if (::game::NavMesh::SamplePosition(il2::fast::position(self), floor, 2, -1)) il2::fast::set_position(self, floor.m_Position);
    ::game::Transform* core = transform(kTorso);
    if (core) body_->dampedCorePos() = il2::fast::position(core);
    body_->dampedCoreVel() = body_->oldDampedCoreVel() = Vec3{};
    if (body_->isRecoveringFromBallisticState()) {
        body_->isRecoveringFromBallisticState() = false;
        body_->TightenJoints();
    }
}

/// Every part of it by itself: one that fails must not leave him without the others.
void Lent::let_go() {
    if (!std::exchange(led_, false) || !alive()) return;
    const float rate = blood_.rate();
    try_to("stop the blood of somebody", [&] { blood_.stop(body_); });
    try_to("let somebody move by himself", [&] {
        each([this](int i, ::game::SosigLink& link) {
            if (::game::VirtualRigidbody* v = link.virtualRigidbody(); il2::alive(v)) v->set_IsKinematic(false);
            ::game::Rigidbody* whole = link.get_rigidbody();
            if (!il2::alive(whole)) return;
            il2::fast::set_kinematic(whole, false);
            whole->set_interpolation(::game::RigidbodyInterpolation::Interpolate);
            const Motion& m = moved_.motions()[size_t(i)];
            il2::fast::set_velocity(whole, m.velocity);
            il2::fast::set_angular_velocity(whole, m.spin);
        });
    });
    try_to("let somebody stand up", [&] {
        if (body_->BodyState_backing() == State_::InControl) stand_up_here();
        else body_->recoveringFromBallisticTick() = body_->ballisticRecoveryAttemptTick() = 0;
    });
    try_to("wake somebody", [&] {
        enable(sosig_->locomotor(), true);  // it switches the agent of the ways on when he stands
        enable(body_, true);
        enable(sosig_->brain(), true);
    });
    if (rate > Bleeding::kStops) try_to("let somebody bleed", [&] { bleed(wound_.link, wound_.at, wound_.direction, rate); });
}

// ---- what is done to him

void Lent::set_state(State now) {
    if (!alive()) return;
    if (now == State::InControl) {
        if (!led_ || (body_->BodyState_backing() == State_::InControl && !body_->isRecoveringFromBallisticState())) return;
        body_->isRecoveringFromBallisticState() = false;
        body_->SetBodyState(State_::InControl);
        body_->TightenJoints();
        return;
    }
    body_->SetBodyState(now == State::Dead ? State_::Dead : State_::Ballistic);
    // He falls by himself until it is known where the host's lies.
    if (!led_) body_->recoveringFromBallisticTick() = 1;
}

void Lent::meshes() const {
    if (il2::Action<>* changed = body_->OnLinkConnectionsChanged()) changed->Invoke();
}

void Lent::undress(::game::SosigWearable* piece) {
    if (!alive() || !il2::alive(piece)) return;
    ::game::GameObject* object = piece->get_gameObject();
    body_->RemoveWearable(piece);
    il2::fast::set_active(object, false);
    il2::destroy(object);
    // What was one body with it is a body of its own now.
    if (led_) each([this](int, ::game::SosigLink& link) { hold_still(link); });
}

void Lent::burst(int i, float force, bool silent) {
    ::game::SosigLink* link = part_[size_t(i)].link.live();
    if (!alive() || !link || link->IsExploded_backing()) return;
    // As the game does it afterwards, but nothing falls off here: what falls off the host's comes as a thing.
    std::vector<il2::Handle<::game::SosigWearable>> on_it;
    if (auto* wearing = body_->wearing().get(); wearing && !COOP_MUT("two_helmets"))
        for (::game::SosigWearable* piece : *wearing) {
            auto* rigid = il2::alive(piece) ? piece->hardAttaches().get() : nullptr;
            for (int k = 0; rigid && k < rigid->size(); k++)
                if ((*rigid)[k] && i32((*rigid)[k]->link()) == i) {
                    on_it.emplace_back(piece);
                    break;
                }
        }
    for (const auto& piece : on_it) undress(piece.live());
    if (i == wound_.link) {
        blood_.stop(body_);
        body_->bleedRate() = 0;
        wound_.link = -1;
    }
    if (silent) {
        link->IsExploded_backing() = true;
        if (::game::VirtualJoint* joint = link->joint(); il2::alive(joint)) {
            joint->set_enabled(false);
            link->IsJointSevered_backing() = true;
        }
        il2::fast::set_active(link->get_gameObject(), false);
    } else {
        const sound::Quiet everybody_has_it;
        link->Explode(clamp01(force));
    }
    if (::game::SosigLink* above = i + 1 < kLinks ? part_[size_t(i + 1)].link.live() : nullptr) above->BreakJoint();
    meshes();
}

void Lent::cut(int i, bool silent) {
    ::game::SosigLink* link = i > 0 ? part_[size_t(i)].link.live() : nullptr;
    if (!alive() || !link || link->IsJointSevered_backing()) return;
    if (silent) {
        if (::game::VirtualJoint* joint = link->joint(); il2::alive(joint)) joint->set_enabled(false);
        link->IsJointSevered_backing() = true;
    } else {
        link->SeverJoint();
    }
    meshes();
    if (silent) return;
    guard(g_effects, "sound of a cut", [&] {
        const sound::Quiet everybody_has_it;
        auto* audio = standing<::game::Audio>();
        const float now = ::game::Time::get_timeSinceLevelLoad();
        float& last = sosig_->soundState().lastSeverSoundTime;
        if (!audio || now <= last + 1) return;
        last = now;
        audio->PlaySound(body_->severSound(), transform(i));
    });
}

void Lent::bleed(int i, Vec3 at, Vec3 direction, float rate) {
    if (!alive() || i < 0 || i >= kLinks || has_burst(i) || !finite(at) || !finite(direction)) return;
    wound_ = {i, at, direction};
    ::game::Transform* t = transform(i);
    if (led_) return blood_.flow(body_, t, at, direction, rate, true);
    body_->bleedRate() = 0;  // the game adds it to what there is
    if (!(rate > Bleeding::kStops)) return;
    const Pose here = il2::fast::pose(t);
    const Allowed ours;
    body_->AddBleeding(rate, here.point(at), here.q * direction, t);
}

void Lent::flinch(float amount, int link) const {
    if (led_ || !alive() || COOP_MUT("he_bears_it_without_a_twitch")) return;
    const Allowed ours;
    body_->PainShudder(amount, il2::Nullable<i32>(link));
}

void Lent::tick(float dt) {
    if (led_ && alive()) blood_.tick(body_, dt);
}

// ---- in a hand

/// What the hand has is the whole body with all that is joined to it, and its place and turn are asked of that. The host has to know them of the link.
int Lent::link_in_hand(::game::InteractionHand* hand, Hold& how) const {
    ::game::Interactable* held = il2::alive(hand) ? hand->HoldingInteractable_backing().get() : nullptr;
    if (!il2::alive(held) || !alive()) return -1;
    int found = -1;
    each([&](int i, ::game::SosigLink& link) {
        ::game::Interactable* own = found < 0 ? link.get_Interactable() : nullptr;
        if (!il2::alive(own) || own->get_Root() != held) return;
        // Throwable.HoldingPhysicsStart has switched its smoothing on, and it would trail behind its place.
        if (::game::Rigidbody* whole = link.get_rigidbody(); led_ && il2::alive(whole)) whole->set_interpolation(::game::RigidbodyInterpolation::None);
        const Pose top = il2::fast::pose(held->get_transform()), there = il2::fast::pose(part_[size_t(i)].transform);
        ::game::GrabPoint* point = hand->grabInfo().grabPoint;
        Vec3 at;  // space of the whole
        if (il2::alive(point)) at = inverse(top).point(hand->InteractableGrabPosition(held, point)) * std::clamp(hand->grabInfo().easeIn, 0.0f, 1.0f);
        how.at = inverse(there).point(top.point(at));
        how.hand = hand->TargetItemPosition(true) + top.q * at;
        how.turn = normalized(hand->TargetItemRotation(true) * (inverse(top.q) * there.q));
        if (finite(how.hand) && finite(how.at) && finite(how.turn) && length(how.at) < 1) found = i;
    });
    return found;
}

}  // namespace coop::puppet::glue
