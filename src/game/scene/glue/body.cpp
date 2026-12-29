// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/BoolTimer.hpp"
#include "gen/Footlong/FLSceneManager.hpp"
#include "gen/Footlong/HandCollider.hpp"
#include "gen/Footlong/InteractionHand.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/KinematicCharacterMotor.hpp"
#include "gen/Footlong/LocomotionController.hpp"
#include "gen/Footlong/Pause.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/Player_DeathHandling.hpp"
#include "gen/Footlong/RaycastCharacterController.hpp"
#include "gen/Footlong/ViewFade.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Pose.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "il2/il2.hpp"

#include "game/scene/glue/body.hpp"

#include <utility>

#include "base/mutation.hpp"
#include "game/items/items.hpp"
#include "game/scene/glue/watch.hpp"
#include "mod/module.hpp"

namespace coop::scene::glue {

namespace fast = il2::fast;
using ::game::FLSceneManager;
using ::game::InteractionHand;
using ::game::Pause;
using ::game::Player;
using ::game::ViewFade;

namespace {

constexpr float kBeat = 0.5f;          // seconds: what is held is held for so long, again in every frame
constexpr float kDying = 0.6f;         // until the game has had its turn after a death; it is black then
constexpr float kDarkens = 0.12f, kClears = 0.2f;  // when he is brought along; the game's own teleport takes 0.1 for each
constexpr double kPatience = 0.5;      // seconds until he moves although it does not get black
constexpr int kUnseen = 2;             // frames in the dark at the new place
constexpr float kAstray = 0.4f;        // metres between a hand and the place where it wants to be
constexpr Color kBlack{0, 0, 0, 1}, kClear{0, 0, 0, 0}, kDim{0, 0, 0, 0.6f};

std::array<InteractionHand*, 2> hands(Player* p) {
    InteractionHand *left = p->_interactionHandLeft(), *right = p->_interactionHandRight();
    return {il2::alive(left) ? left : nullptr, il2::alive(right) ? right : nullptr};
}

}  // namespace

void Body::hold() {
    Player* p = rig();
    if (p == nullptr) return;
    held_ = true;
    FLSceneManager::FreezePlayer(kBeat);
    // The scene lets him see half a second after it has begun, a tube or a reset at its end: the last one counts.
    ViewFade::FadeToColor(kBlack, 0);
    p->invincibleTimer().Set(kBeat);
    for (InteractionHand* hand : hands(p)) {
        if (hand == nullptr) continue;
        hand->doNotGrab().Set(kBeat);
        hand->doNotDrop().Set(kBeat);
    }
}

void Body::lie() {
    Player* p = rig();
    if (p == nullptr) return;
    const float now = fast::unscaled_time();
    if (!lies_) dead_since_ = now;
    lies_ = true;
    FLSceneManager::FreezePlayer(kBeat);
    for (InteractionHand* hand : hands(p))
        if (hand) hand->doNotGrab().Set(kBeat);
    be_air(p);
    if (dimmed_ || now - dead_since_ < kDying) return;
    dimmed_ = true;
    ViewFade::FadeToColor(kDim, 0.5f);
}

/// For everything that is solid he is not there: neither is his body, which an enemy or a door could push against, nor are his hands.
void Body::be_air(Player* p) {
    if (airy_.empty() && !COOP_MUT("the_dead_have_fists")) hands_touch_nothing(p);
    ::game::RaycastCharacterController* legs = p->_characterController();
    ::game::KinematicCharacterMotor* motor = il2::alive(legs) ? legs->_motor().get() : nullptr;
    if (thin_ || !il2::alive(motor)) return;
    motor->SetCapsuleCollisionsActivation(false);
    thin_ = true;
}

void Body::haunt(double now, bool sees) {
    Player* p = rig();
    if (p == nullptr) return;
    be_air(p);
    for (InteractionHand* hand : hands(p))
        if (hand) hand->doNotGrab().Set(kBeat);
    if (sees && (!haunts_ || held_)) {
        // Once, and not in every frame: it would wipe out the dark of his own teleport.
        give_back_legs(p);
        if (!carried_) ViewFade::FadeToColor(kClear, 0.25f);
        held_ = lies_ = dimmed_ = false;
    }
    haunts_ = true;
    go_on_carrying(now);
}

void Body::carry(const Pose& feet, double now) {
    carried_ = Carried{feet, now};
    if (!COOP_MUT("carried_in_the_light")) ViewFade::FadeToColor(kBlack, kDarkens);
}

void Body::go_on_carrying(double now) {
    if (!carried_) return;
    if (carried_->frames < 0) {
        // The fade begins a frame later, and the world can stand still for a moment: he moves when it is black, and not when it should be.
        const double since = now - carried_->since;
        if (since < double(kDarkens) || (ViewFade::currentColor().a < 0.99f && since < kPatience && !COOP_MUT("carried_in_the_light"))) return;
        rig()->Teleport(carried_->feet.p, carried_->feet.q * Vec3{0, 0, 1}, false);
        carried_->frames = 0;
    } else if (++carried_->frames >= kUnseen) {
        carried_.reset();
        ViewFade::FadeToColor(kClear, kClears);
    }
}

bool Body::holds() const {
    Player* p = rig();
    if (p == nullptr) return false;
    for (InteractionHand* hand : hands(p))
        if (hand && il2::alive(hand->HoldingInteractable_backing().get())) return true;
    return false;
}

/// Player.Died does more: a cry, a word to everybody who counts deaths, and the end of the run.
void Body::lay_down() {
    if (Player* p = rig()) p->_isDead() = true;
}

/// He sees his hands and moves them, as he does all the time. They are solid, and for the game each touch of them is a blow, whoever he strikes.
void Body::hands_touch_nothing(Player* p) {
    for (InteractionHand* hand : hands(p)) {
        ::game::HandCollider* solid = hand ? hand->collider().get() : nullptr;
        if (!il2::alive(solid) || !solid->colliders()) continue;
        for (::game::Collider* part : *solid->colliders()) {
            if (!il2::alive(part)) continue;
            airy_.push_back({il2::Handle<::game::Collider>(part), fast::excluded_layers(part)});
            fast::set_excluded_layers(part, ~0);
        }
    }
}

void Body::ground() {
    Player* p = rig();
    if (p == nullptr) return;
    ground_ = true;
    const auto both = hands(p);
    for (size_t i = 0; i < both.size(); i++) {
        ::game::Interactable* thing = both[i] ? both[i]->HoldingInteractable_backing().get() : nullptr;
        ghostly_[i] = il2::alive(thing) ? thing->get_Rigidbody() : nullptr;
    }
}

void Body::fade_out(double now) {
    ground_ = true;
    fade_until_ = now + 0.3;
    FLSceneManager::FreezePlayer(kBeat);
    ViewFade::FadeToColor(kBlack, 0.25f);
}

void Body::give_back_hands() {
    for (InteractionHand* hand : hands(rig())) {
        if (hand == nullptr) continue;
        hand->doNotGrab().Reset();
        hand->doNotDrop().Reset();
    }
    for (auto& body : ghostly_) {
        if (::game::Rigidbody* b = body.live()) b->set_detectCollisions(true);
        body.reset();
    }
    for (const OfHand& one : airy_)
        if (::game::Collider* part = one.part.live()) fast::set_excluded_layers(part, one.passed);
    airy_.clear();
}

void Body::give_back_legs(Player* p) {
    if (::game::RaycastCharacterController* legs = p->_characterController(); il2::alive(legs)) legs->DisableAllPhysics().Reset();
    if (::game::LocomotionController* walk = p->_locomotionController(); il2::alive(walk)) walk->disableAllMovement().Reset();
}

void Body::release_blind() {
    Player* p = rig();
    if (p && (held_ || ground_ || lies_ || haunts_)) {
        // Between two scenes, and for two seconds after, the game itself wants no pause.
        if (ground_ && !Watch::loading()) Pause::BlockPauseUnpause_backing() = false;
        give_back_hands();
        give_back_legs(p);
    }
    // Whatever else has been taken or not: with this he would fall through nothing, and nobody could touch him for the rest of the scene.
    if (p && thin_ && !COOP_MUT("capsule_stays_a_trigger"))
        if (::game::RaycastCharacterController* legs = p->_characterController(); il2::alive(legs) && il2::alive(legs->_motor().get())) legs->_motor()->SetCapsuleCollisionsActivation(true);
    held_ = ground_ = lies_ = dimmed_ = haunts_ = thin_ = false;
    carried_.reset();
    fade_until_ = 0;
}

void Body::release() {
    const bool blind = held_ || ground_ || lies_ || haunts_;
    release_blind();
    if (blind && rig()) ViewFade::FadeToColor(kClear, 0.25f);
}

void Body::revive() {
    Player* p = rig();
    if (p == nullptr || !fast::active_in_hierarchy(p->get_gameObject())) return;  // he is not in the level yet
    release_blind();
    p->ClearCurrentStatusEffects();
    // Without a fade: he sees nothing, or little. It lets him see again at its end.
    p->ResetPlayer(false, true);
}

void Body::open_hands() {
    if (rig()) give_back_hands();  // a grinder makes them keep what they hold
    if (mod::app::works("items")) return items::drop_everything();
    if (Player* p = rig())
        for (InteractionHand* hand : hands(p))
            if (hand) hand->ForceDrop();
}

/// The tube takes him from above, and then his hands can lie on top of it. The game fetches one only when it is two metres away: that would be
/// when he falls and can see already.
void Body::fetch_hands() {
    if (rig() == nullptr) return;
    for (InteractionHand* hand : hands(rig())) {
        ::game::HandCollider* solid = hand ? hand->collider().get() : nullptr;
        ::game::Rigidbody* body = il2::alive(solid) ? solid->rigidbody().get() : nullptr;
        if (!il2::alive(body)) continue;
        const Vec3 there = solid->get_globalTargetPosition();
        if (distance(fast::pose(body).p, there) > kAstray) solid->TeleportTo(there, solid->get_globalTargetRotation());
    }
}

void Body::keep_dead(bool on) {
    Player* p = rig();
    if (p == nullptr) return;
    if (on && !stock_death_) {
        stock_death_ = p->_deathHandling();
        p->_deathHandling() = ::game::Player_DeathHandling::Custom;
    } else if (!on && stock_death_) {
        p->_deathHandling() = *stock_death_;
        stock_death_.reset();
    }
}

void Body::set_way_back(const Pose& feet) {
    if (Player* p = rig()) p->SetResetPoint(feet.p, feet.q);
}

void Body::straighten_way_back(float yaw) {
    if (Player* p = rig()) p->_resetPose().rotation = axis_angle({0, 1, 0}, yaw);
}

void Body::lift_pause() {
    if (Pause::_pauseCount() <= 0) return;
    bool& block = Pause::BlockPauseUnpause_backing();
    const bool before = std::exchange(block, false);  // else the game ignores it
    Pause::ForceUnpauseGame();
    block = before;
}

}  // namespace coop::scene::glue
