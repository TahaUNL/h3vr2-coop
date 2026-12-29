// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/Door.hpp"
#include "gen/Footlong/HoverVFXController.hpp"
#include "gen/Footlong/PulseMine.hpp"
#include "gen/Footlong/PulseMine_PulseMineState.hpp"
#include "gen/Footlong/SimpleFlyingRobit.hpp"
#include "gen/Footlong/SimpleObjectImpactController.hpp"
#include "gen/Footlong.Content.Definitions/VisualEffectDef.hpp"
#include "gen/Footlong/Weenie.hpp"
#include "gen/Footlong/WeenieModule.hpp"
#include "gen/Footlong/WeenieModuleBuffing.hpp"
#include "gen/Footlong/WeenieModuleSec.hpp"
#include "gen/Footlong/WeenieModuleSec_DoorBeam.hpp"
#include "gen/Footlong/Weenie_PrefabAtPoint.hpp"
#include "gen/FMODUnity/EventReference.hpp"
#include "gen/UnityEngine.AIModule/NavMeshAgent.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/LineRenderer.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.ParticleSystemModule/ParticleSystem.hpp"
#include "gen/UnityEngine.ParticleSystemModule/ParticleSystemStopBehavior.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "gen/UnityEngine.PhysicsModule/RigidbodyInterpolation.hpp"

#include "game/enemies/glue/shown_drone.hpp"

#include <utility>

#include "base/mutation.hpp"
#include "game/enemies/glue/common.hpp"
#include "game/enemies/glue/real.hpp"
#include "game/items/items.hpp"
#include "game/world/world.hpp"

namespace coop::enemies::glue {

namespace {

constexpr float kEver = 1e9f;  // its scripts do not run, so nothing counts this down

void stop(::game::ParticleSystem* effect) {
    if (il2::alive(effect)) effect->Stop(true, ::game::ParticleSystemStopBehavior::StopEmitting);
}

/// For as long as it lives, something of the game has no value.
template <class T>
class Without {
public:
    explicit Without(T& field, bool on = true) : field_(field), value_(field), on_(on) {
        if (on_) field_ = T{};
    }
    ~Without() {
        if (on_) field_ = value_;
    }
    Without(const Without&) = delete;
    Without& operator=(const Without&) = delete;

private:
    T& field_;
    T value_;
    bool on_;
};

}  // namespace

ShownDrone::ShownDrone(Feature& feature, Feature& singles, const DroneInfo& info, Torso torso, std::vector<content::Prefab>& splinters)
    : singles_(singles), info_(info), torso_(std::move(torso)), splinters_(splinters), prefab_(info.item) {
    job_ = mod::work::add(feature, "picture of a drone", 0, [this] { return build(); });
}

ShownDrone::~ShownDrone() {
    mod::work::cancel(job_);
    try_to("the picture of a drone", [&] {
        for (auto& beam : beams_) il2::destroy(beam.live());
        if (::game::Transform* goal = goal_.live()) il2::destroy(goal->get_gameObject());
        il2::destroy(root_.live());
        il2::destroy(holder_.live());
        if (destroyed_) splinters_.push_back(std::move(prefab_));
    });
}

bool ShownDrone::build() {
    if (!prefab_.ready() && !prefab_.failed()) return false;
    if (!guard(singles_, "build a drone", [&] { make(); })) broken_ = true;
    job_ = 0;
    return true;
}

void ShownDrone::make() {
    ::game::GameObject* prefab = prefab_.get();
    if (!il2::alive(prefab)) il2::fail("no prefab for a drone");
    const items::MadeBy nobody(items::Origin::Nothing);
    // Below an object that is switched off nothing of it lives until it is ready.
    ::game::GameObject* holder = ::game::GameObject::New("coop: drones to come");
    holder_ = holder;
    il2::fast::set_active(holder, false);
    ::game::GameObject* root = il2::instantiate(prefab, holder->get_transform());
    root_ = root;
    root_transform_ = root->get_transform();
    weenie_ = il2::get_component<::game::Weenie>(root);
    helper_ = il2::get_component_in_children<::game::WeenieModuleBuffing>(root, true);
    warden_ = il2::get_component_in_children<::game::WeenieModuleSec>(root, true);
    hauler_ = il2::get_component<::game::SimpleFlyingRobit>(root);
    mine_ = il2::get_component<::game::PulseMine>(root);
    body_ = body_of_drone(root);
    if (!body_.live()) il2::fail("a drone without a body");
    body_transform_ = body_->get_transform();
    root_from_body_ = relative(il2::fast::pose(body_transform_.get()), il2::fast::pose(root_transform_.get()));

    // Everything that decides, flies or makes noise. The saw stays: it finds out for itself whether it has my player.
    if (weenie_.get()) weenie_->set_enabled(false);
    if (hauler_.get()) {
        hauler_->set_enabled(false);
        if (il2::alive(hauler_->Agent().get())) hauler_->Agent()->set_enabled(false);
    }
    if (mine_.get()) mine_->set_enabled(false);
    for (::game::WeenieModule* m : *il2::get_components<::game::WeenieModule>(root, il2::kChildren | il2::kInactiveToo)) m->set_enabled(false);
    if (auto* impacts = il2::get_component<::game::SimpleObjectImpactController>(body_.get())) impacts->set_enabled(false);
    for (::game::Rigidbody* part : *il2::get_components<::game::Rigidbody>(body_.get(), il2::kChildren | il2::kInactiveToo))
        parts_.push_back(part->get_gameObject()->GetInstanceID());
    if (auto* rigid = il2::get_component<::game::Rigidbody>(body_.get())) {
        rigid->set_interpolation(::game::RigidbodyInterpolation::None);
        il2::fast::set_kinematic(rigid, true);
    }
    if (::game::Weenie* w = weenie_.get()) {
        goal_ = w->_navTargetTransform().get();
        w->_audioFlyingLoop() = {};
        // Its explosion is told by combat, like all others.
        w->_spawnOnDestroy() = il2::new_array<::game::Weenie_PrefabAtPoint>(0);
    }
    il2::fast::set_active(root, false);
    il2::fast::set_parent(root_transform_.get(), nullptr, false);
    il2::destroy(holder_.live());
    holder_.reset();
    ready_ = true;
}

bool ShownDrone::complete() {
    if (broken_) il2::fail("the picture of a drone does not work");
    if (ready_ && !root_.live()) il2::fail("the picture of a drone has been destroyed");
    return ready_;
}

void ShownDrone::show() {
    il2::fast::set_active(root_.get(), true);
    visible_ = true;
    apply(false);
}

void ShownDrone::pose(const Pose& body) { il2::fast::set_pose(root_transform_.get(), body * root_from_body_); }

void ShownDrone::look(const DroneLife& life, bool loud) {
    life_ = life;
    if (visible_) apply(loud);
}

void ShownDrone::apply(bool loud) {
    const auto is = [&](u8 bit) { return (life_.is & bit) != 0; };
    const auto effect = [](bool on, float& time, ::game::ParticleSystem* seen, auto begin) {
        if (on == (time > 0)) return;
        if (on) return begin();
        time = 0;
        stop(seen);
    };
    if (::game::Weenie* w = weenie_.live()) {
        if (is(DroneLife::kBlind)) break_eye(loud);
        if (is(DroneLife::kGrounded)) break_engine(loud);
        if (is(DroneLife::kUnstable) && loud && !COOP_MUT("drones_fall_in_silence")) w->Destabilize();  // it is heard to lose its balance
        w->_isDisrupted() = is(DroneLife::kDisrupted);  // the saw asks for these
        w->_isDestabilized() = is(DroneLife::kUnstable);
        effect(is(DroneLife::kShocked), w->_EMPedTime(), w->_EMPVFX(), [&] { w->IDamagableMachine_EMPHit(kEver); });
        effect(is(DroneLife::kChaffed), w->_chaffBlindnessTime(), w->_chaffVFX(), [&] { w->IDamagableMachine_ChaffHit(kEver); });
        if (::game::HoverVFXController* flame = w->_hoverController(); il2::alive(flame))
            flame->SetEmission(is(DroneLife::kUnstable) || is(DroneLife::kShocked) || is(DroneLife::kGrounded) ? 0.0f : 1.0f);
    } else if (::game::SimpleFlyingRobit* h = hauler_.live()) {
        effect(is(DroneLife::kShocked), h->_EMPedTimer(), h->_EMPVFX(), [&] { h->IDamagableMachine_EMPHit(kEver); });
        effect(is(DroneLife::kChaffed), h->_chaffBlindTimer(), h->_chaffVFX(), [&] { h->IDamagableMachine_ChaffHit(kEver); });
    } else if (::game::PulseMine* m = mine_.live()) {
        if (is(DroneLife::kGrounded) && m->PState() != ::game::PulseMine_PulseMineState::Dead) {
            const Without quiet(m->audOnGlitchDie(), !loud);
            m->WeakPointHit();
        }
    }
    beams();
}

void ShownDrone::break_eye(bool loud) {
    ::game::Weenie* w = weenie_.live();
    if (w->_isVisionDestroyed()) return;
    const Without quiet(w->_audioOnLostVision(), !loud);
    il2::Ref<::game::VisualEffectDef>& effect = w->_smallExplosionVFXAsset();
    ::game::VisualEffectDef* const bang = effect;
    if (!loud) effect = nullptr;
    w->DestroyVision();
    effect = bang;  // it gives the effect back when it ends
}

void ShownDrone::break_engine(bool loud) {
    ::game::Weenie* w = weenie_.live();
    if (w->_isFlightDestroyed()) return;
    const Without quiet(w->_audioOnLostFlight(), !loud);
    il2::Ref<::game::VisualEffectDef>& effect = w->_smallExplosionVFXAsset();
    ::game::VisualEffectDef* const bang = effect;
    if (!loud) effect = nullptr;
    w->DestroyFlight();
    effect = bang;
}

/// WeenieModuleBuffing.UpdateBeams without the help.
void ShownDrone::beams() {
    ::game::WeenieModuleBuffing* helper = helper_.live();
    if (!helper || !il2::alive(helper->BeamPrefab().get())) return;
    while (beams_.size() > life_.beams.size()) {
        il2::destroy(beams_.back().live());
        beams_.pop_back();
    }
    while (beams_.size() < life_.beams.size()) {
        const items::MadeBy nobody(items::Origin::Nothing);
        beams_.emplace_back(il2::instantiate(helper->BeamPrefab().get()));
    }
}

/// WeenieModuleSec draws the beams to the doors that it has locked from a list. Here the host says which these are, and nothing is
/// locked: that is the doors' own state. The word about a door can come after that about the drone.
void ShownDrone::door_beams() {
    ::game::WeenieModuleSec* warden = warden_.live();
    if (!warden || !warden->_doorBeams() || !il2::alive(warden->_doorBeamPrefab().get()) || COOP_MUT("doors_shut_by_magic")) return;
    std::vector<rep::EntityId> there;
    for (const rep::EntityId id : life_.beams)
        if (il2::try_cast<::game::Door>(world::find(id).component)) there.push_back(id);
    if (there != doors_) {
        for (const ::game::WeenieModuleSec_DoorBeam& beam : *warden->_doorBeams())
            if (il2::alive(beam.Line.get())) il2::destroy(beam.Line->get_gameObject());
        warden->_doorBeams()->Clear();
        const items::MadeBy nobody(items::Origin::Nothing);
        for (const rep::EntityId id : there) {
            ::game::GameObject* line = il2::instantiate(warden->_doorBeamPrefab().get(), warden->get_transform());
            warden->_doorBeams()->Add({il2::get_component<::game::LineRenderer>(line), il2::cast<::game::Door>(world::find(id).component)});
        }
        doors_ = std::move(there);
    }
    if (!doors_.empty()) warden->UpdateDoorBeams();
}

void ShownDrone::step() {
    if (visible_) door_beams();
    if (!visible_ || beams_.empty()) return;
    ::game::WeenieModuleBuffing* helper = helper_.live();
    if (!helper) return;
    const Vec3 from = il2::fast::position(helper->get_transform());
    for (size_t i = 0; i < beams_.size() && i < life_.beams.size(); i++) {
        ::game::GameObject* beam = beams_[i].live();
        if (!beam) continue;
        Vec3 to;
        const bool seen = torso_(life_.beams[i], to);
        il2::fast::set_active(beam, seen);
        if (!seen) continue;
        const Vec3 way = to - from;
        ::game::Transform* t = beam->get_transform();
        il2::fast::set_pose(t, {from, look_rotation(normalized(way))});
        il2::fast::set_local_scale(t, {helper->BeamThickness(), helper->BeamThickness(), length(way)});
    }
}

void ShownDrone::destruct(const Pose& where) {
    if (!root_.live()) return;
    if (!visible_) show();
    pose(where);
    destroyed_ = true;
    if (::game::Weenie* w = weenie_.live()) {
        w->Destruct();
    } else if (::game::PulseMine* m = mine_.live()) {
        // Its splinters are its own; the explosion is told by combat. The game does not ask whether there is one.
        const items::MadeBy nobody(items::Origin::Nothing);
        ::game::GameObject* nothing = ::game::GameObject::New("coop: no explosion");
        m->ExplosionPrefab() = nothing;
        m->PState() = ::game::PulseMine_PulseMineState::Exploding;
        m->Explode();
        il2::destroy(nothing);
    }
}

}  // namespace coop::enemies::glue
