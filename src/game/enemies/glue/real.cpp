// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.System/ExternalReference_1.hpp"
#include "gen/Footlong/AIManager_Team.hpp"
#include "gen/Footlong/CompoundRigidbody.hpp"
#include "gen/Footlong/DamageCalculator_SosigDamage.hpp"
#include "gen/Footlong/Door.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/Interactable_InteractEvent.hpp"
#include "gen/Footlong/NPCIdentity.hpp"
#include "gen/Footlong/NaniteCube.hpp"
#include "gen/Footlong/PulseMine.hpp"
#include "gen/Footlong/PulseMine_PulseMineState.hpp"
#include "gen/Footlong/SimpleFlyingRobit.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBehavior.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigBody_EBodyState.hpp"
#include "gen/Footlong/SosigBody_StatusSymbol.hpp"
#include "gen/Footlong/SosigBrain.hpp"
#include "gen/Footlong/SosigHands.hpp"
#include "gen/Footlong/SosigHands_Hand.hpp"
#include "gen/Footlong/SosigHoldable.hpp"
#include "gen/Footlong/SosigLink.hpp"
#include "gen/Footlong/SosigNPCSpawner.hpp"
#include "gen/Footlong/SosigNaniteGrowths.hpp"
#include "gen/Footlong/SosigProfile.hpp"
#include "gen/Footlong/SosigWearable.hpp"
#include "gen/Footlong/Throwable.hpp"
#include "gen/Footlong/VirtualJoint.hpp"
#include "gen/Footlong/VirtualRigidbody.hpp"
#include "gen/Footlong/Weenie.hpp"
#include "gen/Footlong/WeenieModuleBuffing.hpp"
#include "gen/Footlong/WeenieModuleSec.hpp"
#include "gen/Footlong/WeenieModuleSec_DoorBeam.hpp"
#include "gen/FootlongAI/AISensor.hpp"
#include "gen/FootlongAI/AISystem.hpp"
#include "gen/Unity.Entities/ComponentType.hpp"
#include "gen/Unity.Entities/EntityManager.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Time.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Joint.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"

#include "game/enemies/glue/real.hpp"

#include <algorithm>

#include "base/mutation.hpp"
#include "game/content.hpp"
#include "game/enemies/enemies.hpp"
#include "game/enemies/glue/ai_world.hpp"
#include "game/enemies/glue/common.hpp"
#include "game/enemies/glue/listeners.hpp"
#include "game/enemies/glue/own_people.hpp"
#include "game/puppet/puppet.hpp"
#include "game/world/world.hpp"

namespace coop::enemies::glue {

// ---- enemies

namespace {

/// How far and how wide he sees the game writes there again and again, by what he is doing (SosigBrain.VisionSensorUpdater). The rest it
/// leaves as it is. When he has gone his eyes still exist for some frames, but without a sensor, and whoever asks for that one or writes it gets
/// into memory that is nobody's. False: there is none.
template <class F>
bool change_eyes(::game::Entity eyes, F&& change) {
    if (is_null(eyes) || !::game::AISystem::Instance().get()) return false;
    if (!::game::AISystem::get_EM().HasComponent(eyes, ::game::ComponentType::ReadWrite(il2::type_object<::game::AISensor>()))) return false;
    auto sensor = ::game::AISystem::get_EM().GetComponentData<::game::AISensor>(eyes);
    change(sensor);
    ::game::AISystem::get_EM().SetComponentData<::game::AISensor>(eyes, sensor);
    return true;
}
Fall fall_of(const ::game::AISensor& s) { return {s.Transition, s.TransitionSlope, s.MinFalloff}; }
void set_fall(::game::AISensor& s, const Fall& to) { s.Transition = to.from, s.TransitionSlope = to.over, s.MinFalloff = to.least; }

}  // namespace

Real::Real(::game::Sosig* sosig, i32 seed) : seed_(seed), sosig_(sosig), body_(sosig->body()), clothes_() {
    const auto* links = body_->links().get();
    for (int i = 0; i < puppet::kLinks && links && i < int(links->size()); i++) {
        ::game::SosigLink* link = (*links)[i];
        if (!il2::alive(link)) continue;
        links_[size_t(i)].link = link;
        links_[size_t(i)].transform = link->get_transform();
    }
    if (auto* wearing = body_->wearing().get())
        for (::game::SosigWearable* w : *wearing) clothes_.emplace_back(w);
    if (auto* growths = il2::get_component<::game::SosigNaniteGrowths>(body_.get()); growths && growths->points())
        for (::game::Transform* point : *growths->points())
            growths_.emplace_back(il2::alive(point) ? il2::get_component_in_children<::game::NaniteCube>(point, true) : nullptr);
    if (il2::alive(sosig->identity().get())) {
        // By the name of the place where he stands, because the others have no other body to compare with. One whose place has another one already is known by his own.
        ::game::SosigNPCSpawner* place = OwnPeople::place_of(sosig);
        seed_ = place ? OwnPeople::seed_of(place) : seed_of_person(il2::to_utf8(sosig->identity()->RefId()._refId));
        comes_back_ = !place || place->respawnOnDeath();
        return;  // he looks for nobody
    }
    try_to("eyes", [&] {
        ::game::SosigBrain* brain = sosig->brain();
        const ::game::Entity eyes = il2::alive(brain) ? brain->VisionSensor_backing() : ::game::Entity{};
        if (change_eyes(eyes, [&](::game::AISensor& s) { set_fall(s, without_a_hole(his_own_ = fall_of(s))); })) eyes_ = eyes;
    });
}
Real::~Real() {
    if (!COOP_MUT("he_keeps_the_eyes")) try_to("eyes", [&] { change_eyes(eyes_, [&](::game::AISensor& s) { set_fall(s, his_own_); }); });
}

::game::Sosig* Real::sosig() const { return sosig_.live(); }

::game::SosigLink* Real::link(int i) const {
    ::game::SosigLink* l = i >= 0 && i < puppet::kLinks ? links_[size_t(i)].link.live() : nullptr;
    return l && !l->IsExploded_backing() ? l : nullptr;
}

bool Real::exists() { return sosig_.live() && body_.live(); }

Real::Who Real::who() {
    if (!il2::alive(sosig_->profile().get())) return Who::Nobody;
    return il2::alive(sosig_->identity().get()) ? Who::Person : Who::Enemy;
}

EnemyInfo Real::info() {
    EnemyInfo info;
    info.profile = il2::to_utf8(sosig_->profile()->RefId()._refId);
    info.seed = seed_;
    for (const auto& w : clothes_) {
        const bool here = w.live() != nullptr;
        info.clothes.push_back(here ? content::index_of(il2::to_utf8(w->itemDef()._refId)) : content::kNone);
    }
    return info;
}

void Real::read(Reading& r) {
    ::game::SosigBody* body = body_;
    r.team = u8(sosig_->team());
    for (size_t i = 0; i < clothes_.size() && i < size_t(kMostClothes); i++)
        if (::game::SosigWearable* w = clothes_[i].live(); w && w->WornBy_backing() == body) r.worn |= 1u << i;
    for (size_t i = 0; i < growths_.size() && i < size_t(kMostGrowths); i++)
        if (::game::NaniteCube* g = growths_[i].live(); g && !g->isShattered()) r.growths |= u64(1) << i;

    using State = ::game::SosigBody_EBodyState;
    const State state = body->BodyState_backing();
    r.body = state == State::Dead ? Body::Dead : state == State::Ballistic ? Body::KnockedDown : Body::InControl;
    r.dazed = body->headTraumaAmount() > body->concussionThreshold();
    if (by_a_guest_) by_a_guest_ = (state != State::InControl || body->isRecoveringFromBallisticState()) && !in_the_hosts_hand();
    r.ground = sosig_->inGrinder();
    for (int i = 0; i < puppet::kLinks; i++) {
        ::game::SosigLink* l = links_[size_t(i)].link.live();
        if (!l || l->IsExploded_backing()) r.burst |= u8(1u << i);
        else if (l->IsJointSevered_backing()) r.cut |= u8(1u << i);
    }
    r.bleeding = body->bleedRate();

    // SosigBody.StatusSymbolRenderer.Update
    if (state == State::Dead) r.mood = Mood::None;
    else if (runs(body->_stunned())) r.mood = Mood::Unconscious;
    else if (body->headTraumaAmount() > body->concussionThreshold() || state != State::InControl || body->isRecoveringFromBallisticState()) r.mood = Mood::Concussed;
    else if (::game::SosigBrain* brain = sosig_->brain(); il2::alive(brain) && il2::alive(brain->CurrentBehavior_backing().get()))
        r.mood = Mood(std::clamp(i32(brain->CurrentBehavior_backing()->GetStatusSymbol()), 0, i32(Mood::Fleeing)));
}

void Real::pose(puppet::Links& links) {
    for (int i = 0; i < puppet::kLinks; i++)
        if (::game::Transform* t = links_[size_t(i)].transform.live(); t && link(i)) links[size_t(i)] = il2::fast::pose(t);
}

::game::SosigHands_Hand* Real::hand(int which) {
    ::game::SosigHands* hands = sosig_->hands();
    if (!il2::alive(hands)) return nullptr;
    return which == 0 ? hands->leftHand().get() : hands->rightHand().get();
}

::game::GameObject* Real::held(int which) {
    ::game::SosigHands_Hand* h = hand(which);
    ::game::SosigHoldable* what = h ? h->Holding_backing().get() : nullptr;
    if (!il2::alive(what)) what = nullptr;
    Held& known = held_[size_t(which)];
    if (known.what.get() != what) {
        known.before = std::move(known.object);
        known.what = what;
        known.object = what ? what->get_gameObject() : nullptr;
    }
    return known.object.live();
}

void Real::drop(int which, Thing item) {
    if (!exists() || !item || held(which) != item) return;
    if (::game::SosigHands_Hand* h = hand(which)) h->Drop();
}

/// Bags and pockets show nothing of what is in them, on no outfit of the game: so it is only what he holds.
void Real::belongings(std::vector<Belonging>& out) {
    for (int hand = 0; hand < 2; hand++)
        if (::game::GameObject* o = held(hand)) out.push_back({o, hand});
}

Thing Real::piece(int i) {
    ::game::SosigWearable* w = i >= 0 && i < int(clothes_.size()) ? clothes_[size_t(i)].live() : nullptr;
    return w ? w->get_gameObject() : nullptr;
}

/// SosigWearable.GrabbedWhileWorn without the hand of the local player.
Thing Real::take_off(int i, rep::PeerId) {
    ::game::SosigWearable* w = i >= 0 && i < int(clothes_.size()) ? clothes_[size_t(i)].live() : nullptr;
    ::game::SosigBody* body = body_.live();
    if (!w || !body || w->WornBy_backing() != body) return nullptr;
    if (!comes_off(w)) return nullptr;
    body->RemoveWearable(w);
    return w->WornBy_backing() == body ? nullptr : w->get_gameObject();
}

bool Real::hand_over(Thing item, rep::PeerId who) {
    ::game::Sosig* sosig = sosig_.live();
    if (!sosig || !item) return false;
    for (int which = 0; which < 2; which++) {
        if (held(which) != item) continue;
        // What SosigBrain.PlayerGrabbedHeld tells him: somebody has touched him, and it was this one.
        if (::game::SosigBrain* brain = sosig->brain(); il2::alive(brain)) {
            ::game::DamageCalculator_SosigDamage touch{};
            touch.summary.source.entity = ai_entity(who);
            brain->TookDamage(touch);
        }
        drop(which, item);
        return held(which) != item;
    }
    return false;
}

void Real::break_growth(int point) {
    ::game::NaniteCube* g = point >= 0 && point < int(growths_.size()) ? growths_[size_t(point)].live() : nullptr;
    if (g && !g->isShattered()) g->Shatter();
}

// ---- his body in the hand of a guest

/// What a hand has hold of when it closes around a link. A vest or a helmet makes one body of itself and the link, and then it is that.
struct Grasp {
    ::game::Interactable* handle = nullptr;
    ::game::Throwable* thrown = nullptr;
    ::game::Rigidbody* body = nullptr;
    bool group = false;

    explicit Grasp(::game::SosigLink* link) {
        ::game::Interactable* own = link ? link->get_Interactable() : nullptr;
        handle = il2::alive(own) ? own->get_Root() : nullptr;
        if (!il2::alive(handle)) return;
        thrown = handle->get_throwable();
        body = handle->get_Rigidbody();
        group = handle != own;
    }
    explicit operator bool() const { return il2::alive(handle) && il2::alive(thrown) && il2::alive(body); }
};

/// Throwable.OnFixedUpdate knows no other limit where nobody has set one.
constexpr float kNoLimit = 10000;

/// SosigBody.LinkGrabbed, for a hand that is none of the game. That hears only of hands on links that wore nothing rigid when he was made
/// (SosigBody.Setup).
bool Real::gripped(int i, bool strong) {
    ::game::SosigBody* body = body_.live();
    const Grasp held(link(i));
    if (!body || !held) return false;
    held.thrown->ClearVelocityBuffer();
    if (!hears(body, link(i)->get_Interactable()->OnParentGrab())) return true;
    const bool upright = body->BodyState_backing() == ::game::SosigBody_EBodyState::InControl;
    if (strong && upright) body->GoBallistic(1);
    const float force = strong                                                 ? body->muscleMeatPlayerHoldForce()
                        : upright && !body->isRecoveringFromBallisticState() ? body->inControlPlayerHoldForce()
                                                                               : body->ballisticPlayerHoldForce();
    for (int k = 0; k < puppet::kLinks; k++)
        if (const Grasp other(link(k)); other) {
            other.thrown->clampHoldingForces() = true;
            other.thrown->maxHoldingForce() = other.thrown->maxHoldingTorque() = force;
        }
    return true;
}

/// The game notes at every part of a body whether that or a neighbour of it is held. By this it makes them light, a kilogram each, and gives
/// them their weight back afterwards.
void Real::note_held(int i, bool is, bool strong) {
    ::game::SosigLink* l = link(i);
    const Grasp held(l);
    if (!held) return;
    const bool hosts = body_->get_PlayerHasMuscleMeat();
    const float times = !is || strong == hosts ? 1 : strong ? kMuscleMeat : 1 / kMuscleMeat;
    const auto note = [&](::game::Throwable* part) {
        if (!il2::alive(part)) return;
        part->_selfOrJointedHeld() = is ? il2::Nullable<bool>{true} : il2::Nullable<bool>{};
        weigh(part, times);
    };
    note(held.thrown);
    ::game::VirtualRigidbody* own = l->virtualRigidbody();
    if (held.group || !il2::alive(own) || !own->jointedBodies()) return;
    for (::game::VirtualRigidbody* next : *own->jointedBodies())
        if (il2::alive(next)) note(il2::get_component<::game::Throwable>(next));
}

/// The same for a link that is joined to something in a hand. Its neighbours are not.
void Real::hangs_on_a_hand(int i, bool is, bool strong) {
    const Grasp held(link(i));
    if (!held) return;
    const bool hosts = body_->get_PlayerHasMuscleMeat();
    if (COOP_MUT("who_hangs_on_a_blade_is_heavy")) return;
    held.thrown->_selfOrJointedHeld() = is ? il2::Nullable<bool>{true} : il2::Nullable<bool>{};
    weigh(held.thrown, !is || strong == hosts ? 1 : strong ? kMuscleMeat : 1 / kMuscleMeat);
}

/// With Muscle Meat what one holds weighs three times as much, and strains the joints more. The game asks for that of the host's player only.
void Real::weigh(::game::Throwable* part, float times) {
    const auto known = std::ranges::find_if(weighed_, [part](const auto& one) { return one.first.live() == part; });
    if (known == weighed_.end() && times != 1) {
        const float own = part->cachedMassWhenHeld();
        weighed_.emplace_back(part, own);
        part->cachedMassWhenHeld() = (own > 0 ? own : 1) * times;
    } else if (known != weighed_.end() && times == 1) {
        part->cachedMassWhenHeld() = known->second;
        weighed_.erase(known);
    }
}

/// What Throwable.OnFixedUpdate does with a link in the hand of the host's own player: towards the place where the hand wants it, and with
/// no more force than the game gives a hand on him at this moment (SosigBody.BodyUpdate: on one who is limp there is no limit; who
/// stands by himself gives way a little).
void Real::pull(int i, const puppet::Hold& how, bool strong) {
    ::game::SosigLink* l = link(i);
    const Grasp held(l);
    const float step = ::game::Time::get_fixedDeltaTime();
    if (!held || held.body->get_isKinematic() || !(step > 0)) return;
    by_a_guest_ = true;
    note_held(i, true, strong);
    held.body->set_useGravity(false);
    held.body->set_centerOfMass(inverse(il2::fast::pose(held.thrown->get_transform())).point(il2::fast::pose(l->get_transform()).point(how.at)));
    held.body->WakeUp();
    // Whoever is held does not get up (SosigBody.AttemptToRecoverFromBallistic asks the hands of the game).
    body_->ballisticRecoveryAttemptTick() = std::max(body_->ballisticRecoveryAttemptTick(), 0.1f);

    const Pose is = il2::fast::pose(l->get_transform());
    const auto towards = [most = (held.thrown->clampHoldingForces() ? held.thrown->maxHoldingForce() : kNoLimit) * step](Vec3 now, Vec3 then) {
        const Vec3 way = then - now;
        const float far = length(way);
        return far <= most || far == 0 ? then : now + way * (most / far);
    };
    const float quick = held.thrown->responsiveness();
    const Vec3 speed = towards(il2::fast::velocity(held.body), how.way(is) * (quick / step));
    const Vec3 spin = towards(il2::fast::angular_velocity(held.body), rotation_vector(how.turn * conjugate(is.q)) * (quick * quick / step));
    il2::fast::set_velocity(held.body, speed);
    il2::fast::set_angular_velocity(held.body, spin);
    // The last eight of them, for the throw.
    auto &speeds = *held.thrown->velocityBuffer(), &spins = *held.thrown->angularVelocityBuffer();
    u32& at = held.thrown->velocityBufferPointer();
    at = (at + 1) % u32(speeds.size());
    speeds[int(at)] = speed, spins[int(at)] = spin;
}

/// Throwable.HoldingPhysicsStop. What he flies with is the highest of the last speeds that the hand has asked for, by the strength of the
/// thrower.
void Real::let_go(int i, float arm) {
    ::game::SosigLink* l = link(i);
    const Grasp held(l);
    // Still in the host's own hand: the game does it when that one opens.
    if (!held || held.handle->get_IsBeingHeld()) return;
    Vec3 speed, spin;
    held.thrown->GetPeakVelocity(speed, spin);
    held.body->set_useGravity(held.thrown->defaultUseGravity());
    note_held(i, false);
    if (held.group) held.handle->compound()->ResetCenterOfMass();
    else if (::game::VirtualRigidbody* own = l->virtualRigidbody(); il2::alive(own)) own->ResetCenterOfMass(true);
    il2::fast::set_velocity(held.body, speed * arm);
    il2::fast::set_angular_velocity(held.body, spin * std::min(arm, 1.0f));
}

bool Real::bears(const Spared& now) {
    ::game::SosigLink* l = link(now.link);
    if (!l) return false;
    Spared& all = spared_[size_t(now.link)];
    mustard_ += std::max(now.mustard, 0.0f), all.integrity += std::max(now.integrity, 0.0f), all.severed += std::max(now.severed, 0.0f);
    if (mustard_ < body_->mustard() && all.integrity < l->Integrity() && l->severedness() + all.severed < 1) return false;
    mustard_ = 0, spared_ = {};
    return true;
}

bool Real::in_the_hosts_hand() const {
    for (int i = 0; i < puppet::kLinks; i++)
        if (const Grasp held(link(i)); held && held.handle->get_IsBeingHeld()) return true;
    return false;
}

/// Upright and limp: there is room for that where he stands at other times, and nothing is known of the floor beside it.
bool Real::goes_home() {
    ::game::Sosig* he = sosig_.live();
    ::game::SosigNPCSpawner* place = he ? OwnPeople::place_of(he) : nullptr;
    ::game::Transform* there = place ? place->standPos().get() : nullptr;
    if (!il2::alive(there) || body_->BodyState_backing() == ::game::SosigBody_EBodyState::Dead) return false;
    constexpr std::array<float, puppet::kLinks> kMiddle{0.3f, 0.7f, 1.1f, 1.5f};  // SosigBody.DefaultLinkPositions
    const Pose home = il2::fast::pose(there);
    const float tall = il2::fast::lossy_scale(he->get_transform()).y;
    for (int i = 0; i < puppet::kLinks; i++) {
        ::game::SosigLink* l = link(i);
        ::game::Rigidbody* body = l ? l->get_rigidbody() : nullptr;
        if (!il2::alive(body)) continue;
        // With a hat or a pack on it the link is a part of another body.
        ::game::Transform* top = body->get_transform();
        const Pose at = Pose{home.p + Vec3{0, kMiddle[size_t(i)] * tall, 0}, home.q} * relative(il2::fast::pose(l->get_transform()), il2::fast::pose(top));
        il2::fast::set_pose(top, at), il2::fast::set_position(body, at.p), il2::fast::set_rotation(body, at.q);
        if (!il2::fast::kinematic(body)) il2::fast::set_velocity(body, {}), il2::fast::set_angular_velocity(body, {});
    }
    il2::fast::set_pose(he->get_transform(), home);
    return true;  // it stays the deed of a guest: his other links meet the bottom in the same step
}

/// The end of SosigBody.BodyPhysics, which asks for the hands of the host's own player only.
bool Real::tear(int low, int high, rep::PeerId who) {
    ::game::SosigBody* body = body_.live();
    if (!body) return false;
    for (int i = low + 1; i <= high; i++)
        if (::game::SosigLink* l = link(i); !l || l->IsJointSevered_backing()) return false;  // each hand has a piece of its own already
    for (int i = low + 1; i <= high; i++) {
        ::game::SosigLink* l = link(i);
        ::game::VirtualJoint* joint = l->joint();
        ::game::Joint* real = il2::alive(joint) ? joint->Joint_backing().get() : nullptr;
        if (!il2::alive(real) || length(real->get_currentForce()) <= body->muscleMeatRipForce()) continue;
        ::game::DamageSummary hit{};
        hit.amount = 100;
        hit.source.entity = ai_entity(who);
        hit.position = il2::fast::position(l->get_transform());
        body->SeverLink(l, hit);
        return true;
    }
    return false;
}

// ---- drones

bool kind_of_drone(::game::GameObject* root, DroneKind& kind) {
    if (il2::get_component<::game::Weenie>(root)) kind = DroneKind::Weenie;
    else if (il2::get_component<::game::SimpleFlyingRobit>(root)) kind = DroneKind::Hauler;
    else if (il2::get_component<::game::PulseMine>(root)) kind = DroneKind::Mine;
    else return false;
    return true;
}

::game::GameObject* body_of_drone(::game::GameObject* root) {
    if (!il2::alive(root)) return nullptr;
    auto* hauler = il2::get_component<::game::SimpleFlyingRobit>(root);
    if (!hauler) return root;
    return il2::alive(hauler->RB().get()) ? hauler->RB()->get_gameObject() : nullptr;
}

RealBot::RealBot(::game::GameObject* root, u16 item, DroneKind kind, const Host& host)
    : item_(item), kind_(kind), host_(host), root_(root), body_(body_of_drone(root)) {
    if (!body_.live()) il2::fail("a drone without a body");
    transform_ = body_->get_transform();
    weenie_ = il2::get_component<::game::Weenie>(root);
    helper_ = il2::get_component_in_children<::game::WeenieModuleBuffing>(root, true);
    warden_ = il2::get_component_in_children<::game::WeenieModuleSec>(root, true);
    hauler_ = il2::get_component<::game::SimpleFlyingRobit>(root);
    mine_ = il2::get_component<::game::PulseMine>(root);
}

bool RealBot::exists() { return root_.live() && body_.live(); }

void RealBot::read(DroneLife& life) {
    const auto say = [&](bool is, u8 bit) {
        if (is) life.is |= bit;
    };
    if (::game::Weenie* w = weenie_.live()) {
        say(w->_isAggro(), DroneLife::kAggressive);
        say(w->_isVisionDestroyed(), DroneLife::kBlind);
        say(w->_isFlightDestroyed(), DroneLife::kGrounded);
        say(w->_isDisrupted(), DroneLife::kDisrupted);
        say(w->_isDestabilized(), DroneLife::kUnstable);
        say(w->_EMPedTime() > 0, DroneLife::kShocked);
        say(w->_chaffBlindnessTime() > 0, DroneLife::kChaffed);
        if (::game::WeenieModuleBuffing* helper = helper_.live(); helper && helper->buffedSosigs())
            for (::game::Sosig* s : *helper->buffedSosigs())
                if (il2::alive(s) && life.beams.size() < kMostBeams)
                    if (const rep::EntityId id = host_.entity_of(s); id != rep::kNoEntity) life.beams.push_back(id);
        if (::game::WeenieModuleSec* warden = warden_.live(); warden && warden->_doorBeams())
            for (const ::game::WeenieModuleSec_DoorBeam& beam : *warden->_doorBeams())
                if (il2::alive(beam.Door.get()) && life.beams.size() < kMostBeams)
                    if (const rep::EntityId id = world::entity_for(world::key_of(beam.Door->get_gameObject())); id != rep::kNoEntity) life.beams.push_back(id);
    } else if (::game::SimpleFlyingRobit* h = hauler_.live()) {
        say(h->_EMPedTimer() > 0, DroneLife::kShocked);
        say(h->_chaffBlindTimer() > 0, DroneLife::kChaffed);
    } else if (::game::PulseMine* m = mine_.live()) {
        using State = ::game::PulseMine_PulseMineState;
        say(m->PState() == State::Aggrod || m->PState() == State::Exploding, DroneLife::kAggressive);
        say(m->PState() == State::Dead, DroneLife::kGrounded);  // its weak point was hit: it lies there and does nothing
    }
}

Pose RealBot::pose() {
    ::game::Transform* t = transform_.live();
    return t ? il2::fast::pose(t) : Pose{};
}

}  // namespace coop::enemies::glue
