// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/AphysicalButton.hpp"
#include "gen/Footlong/DoorSlidingPhysical.hpp"
#include "gen/Footlong/DoorSlidingPhysical_Panel.hpp"
#include "gen/Footlong/Facility.hpp"
#include "gen/Footlong/Facility_Exploration.hpp"
#include "gen/Footlong/GrabPoint.hpp"
#include "gen/Footlong/InteractionHand.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/KinematicCharacterMotor.hpp"
#include "gen/Footlong/Laser.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/PlayerHitbox.hpp"
#include "gen/Footlong/SosigNPCConversationRuntime.hpp"
#include "gen/Footlong/VolumetricUI.hpp"
#include "gen/Footlong/WristMenuManager.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.CoreModule/Vector3Int.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "gen/UnityEngine.UI/EventSystem.hpp"
#include "gen/UnityEngine.UI/PointerEventData.hpp"
#include "gen/UnityEngine.UI/RaycastResult.hpp"
#include "il2/il2.hpp"

#include "game/scene/glue/ghost.hpp"

#include <algorithm>
#include <limits>
#include <utility>

#include "base/mutation.hpp"
#include "game/scene/glue/watch.hpp"

namespace coop::scene::glue {

namespace fast = il2::fast;
using il2::Flow;
using il2::Hook;
using ::game::Player;

namespace {

constexpr float kFarBelow = 500;  // metres. The game puts his boxes right again in the next frame in which nobody stops it

template <class Self>
void nothing(Self*, Flow<void>& flow) {
    flow.skip();
}

/// Every menu of the game hangs on his rig, but for the wrist menu when he has pinned it: then it stands in the scene by itself.
struct OwnMenus {
    ::game::Transform *rig = nullptr, *pinned = nullptr;
    OwnMenus() {
        Player* p = glue::rig();
        if (p == nullptr) return;
        rig = p->get_transform()->get_root();
        auto* menu = il2::get_component_in_children<::game::WristMenuManager>(p, true);
        ::game::GameObject* open = menu ? menu->wristMenuOpen().get() : nullptr;
        if (il2::alive(open)) pinned = open->get_transform()->get_root();
    }
    bool has(::game::GameObject* thing) const {
        if (!il2::alive(thing)) return false;
        ::game::Transform* top = thing->get_transform()->get_root();
        return top == rig || (pinned && top == pinned);
    }
};

}  // namespace

void Ghost::install(Feature& feature) {
    const auto ghosts = [&](il2::HookSwitch s) { of_ghosts_.push_back(s); };
    // The boxes by which lasers, bullets and blasts find him.
    ghosts(Hook<Player::M::Update_Hitboxes>::after(feature, [](Player* p, bool) {
        if (COOP_MUT("a_ghost_is_found")) return;
        for (::game::PlayerHitbox* box : {p->_hitboxTorso().get(), p->_hitboxHead().get(), p->_hitboxHandLeft().get(), p->_hitboxHandRight().get()}) {
            if (!il2::alive(box)) continue;
            ::game::Transform* at = box->get_transform();
            fast::set_position(at, fast::position(at) - Vec3{0, kFarBelow, 0});
        }
    }));
    ghosts(Hook<::game::Laser::M::PlayerTeleported>::before(feature, [](::game::Laser*, Vec3&, Vec3&, Flow<void>& flow) {
        if (!COOP_MUT("a_watcher_trips_lasers")) flow.skip();
    }));
    // What his hands reach for. (Who grips something: InteractionHand.doNotGrab, in every frame.)
    ghosts(Hook<::game::InteractionHand::M::UpdateHovering>::before(feature, [](::game::InteractionHand* hand, Flow<void>& flow) {
        hand->HoveringInteractable_backing() = nullptr;
        hand->HoveringGrabPoint_backing() = nullptr;
        flow.skip();
    }));
    ghosts(Hook<::game::VolumetricUI::M::Update>::before(feature, nothing<::game::VolumetricUI>));        // the kit page of the wrist menu gives him things
    ghosts(Hook<::game::AphysicalButton::M::Update>::before(feature, nothing<::game::AphysicalButton>));  // presses itself when a finger is near
    ghosts(Hook<::game::SosigNPCConversationRuntime::M::StartInteracting>::before(feature, nothing<::game::SosigNPCConversationRuntime>));
    // Every screen is asked here. Only his own menus answer.
    ghosts(Hook<::game::EventSystem::M::RaycastAll>::after(
        feature,
        [](::game::EventSystem*, ::game::PointerEventData*&, il2::List<::game::RaycastResult>*& found, bool) {
            if (found != nullptr && found->size() > 0) keep_own_menus(*found);
        },
        il2::Order::First));
    // Rooms open on the map for whoever has gone there himself. (game/map asks the same here, and can be switched off.)
    ghosts(Hook<::game::Facility_Exploration::M::ExploreCell>::before(feature, [this](::game::Facility_Exploration*, ::game::Vector3Int&, bool& is_new, Flow<void>& flow) {
        if (COOP_MUT("a_ghost_explores")) return;
        kept_shut_ = true;
        is_new = false;
        flow.skip();
    }));
    // In a pit. When he dies the switch is still off, so everybody hears that.
    ghosts(Hook<Player::M::PlayDieSFX>::before(feature, [](Player*, Flow<void>& flow) {
        if (!COOP_MUT("cries_in_the_pit")) flow.skip();
    }));

    // What stops his feet. A door closes by itself, and whoever stood in it would hold it open for all.
    of_watchers_.push_back(Hook<::game::KinematicCharacterMotor::M::CheckIfColliderValidForCollisions>::before(
        feature, [this](::game::KinematicCharacterMotor*, ::game::Collider*& met, Flow<bool>& flow) {
            if (goes_through(met)) flow.skip(false);
        }));
    for (auto* list : {&of_ghosts_, &of_watchers_})
        for (il2::HookSwitch& s : *list) s.set_on(false);
}

void Ghost::keep_own_menus(il2::List<::game::RaycastResult>& found) {
    if (COOP_MUT("a_watcher_presses_screens")) return;
    const OwnMenus own;
    for (i32 i = i32(found.size()); i-- > 0;)
        if (COOP_MUT("a_watcher_has_no_menu") || !own.has(found[size_t(i)].m_GameObject.get())) found.RemoveAt(i);
}

void Ghost::update(bool ghost, bool watcher) {
    if (watcher && !watcher_) find_leaves();
    if (!ghost && ghost_ && COOP_MUT("boxes_stay_below")) return;
    if (ghost != ghost_)
        for (il2::HookSwitch& s : of_ghosts_) s.set_on(ghost);
    if (watcher != watcher_)
        for (il2::HookSwitch& s : of_watchers_) s.set_on(watcher);
    ghost_ = ghost;
    watcher_ = watcher;
    if (ghost_ || !std::exchange(kept_shut_, false) || COOP_MUT("his_room_stays_shut")) return;
    // The game asks about a place once, when he comes to it. He may be on his feet in this very one now.
    if (::game::Facility* level = facility()) {
        ::game::Vector3Int& last = level->oldPlayerCell();
        last.m_X = last.m_Y = last.m_Z = std::numeric_limits<i32>::min();
    }
}

/// Nearly every door of the game has two leaves with bodies of their own. The game holds them still whenever the door does not move, so nothing but who they are
/// tells them from a wall. The gate before the way home and the last door of the last level have none: they stop him.
void Ghost::find_leaves() {
    leaves_.clear(), kept_.clear();
    for (::game::DoorSlidingPhysical* door : *il2::find_objects<::game::DoorSlidingPhysical>(true)) {
        if (!il2::alive(door) || !door->panels()) continue;
        for (::game::DoorSlidingPhysical_Panel* panel : *door->panels()) {
            ::game::Rigidbody* leaf = panel ? panel->rigidbody().get() : nullptr;
            if (!il2::alive(leaf)) continue;
            kept_.emplace_back(leaf);
            leaves_.push_back(leaf);
        }
    }
    std::sort(leaves_.begin(), leaves_.end());
}

bool Ghost::goes_through(::game::Collider* met) const {
    ::game::Rigidbody* body = il2::alive(met) ? met->get_attachedRigidbody() : nullptr;
    if (!il2::alive(body)) return false;
    if (std::binary_search(leaves_.begin(), leaves_.end(), static_cast<const void*>(body))) return !COOP_MUT("a_closed_door_is_a_wall");
    return !fast::kinematic(body);  // chairs, lids, whatever lies there
}

}  // namespace coop::scene::glue
