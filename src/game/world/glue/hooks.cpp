#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.Definitions/ItemLootContainerDef.hpp"
#include "gen/Footlong.Content.Definitions/ScannableDef.hpp"
#include "gen/Footlong.Content.System/ExternalReference.hpp"
#include "gen/Footlong.Content.System/ExternalReference_1.hpp"
#include "gen/Footlong/ATM.hpp"
#include "gen/Footlong/ChipR.hpp"
#include "gen/Footlong/DetachablePlugSocket.hpp"
#include "gen/Footlong/DoorControlButton.hpp"
#include "gen/Footlong/EventTracker_EventType.hpp"
#include "gen/Footlong/Facility.hpp"
#include "gen/Footlong/GeneratedLevel.hpp"
#include "gen/Footlong/GridLevelGenerator.hpp"
#include "gen/Footlong/ILoadable.hpp"
#include "gen/Footlong/InVentO.hpp"
#include "gen/Footlong/ItemDestroyerGate.hpp"
#include "gen/Footlong/ItemSpawner.hpp"
#include "gen/Footlong/ItemSpawnerFillableInfo.hpp"
#include "gen/Footlong/LaserEmitterRandomLinear.hpp"
#include "gen/Footlong/LaserGrid.hpp"
#include "gen/Footlong/LaserGrid_Type.hpp"
#include "gen/Footlong/LootPoint.hpp"
#include "gen/Footlong/MultiGrabInstance.hpp"
#include "gen/Footlong/PhysicsButton.hpp"
#include "gen/Footlong/PhysicsButton_Axis.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/PROccludable.hpp"
#include "gen/Footlong/RecyclR.hpp"
#include "gen/Footlong/RoomInstance.hpp"
#include "gen/Footlong/ScanManager.hpp"
#include "gen/Footlong/ScanManager_ScanSaveData.hpp"
#include "gen/Footlong/SecCard.hpp"
#include "gen/Footlong/SecCardSlot.hpp"
#include "gen/Footlong/SecuritySoundSensor.hpp"
#include "gen/Footlong/SecuritySystem.hpp"
#include "gen/Footlong/StoreCheckOut.hpp"
#include "gen/Footlong/Throwable.hpp"
#include "gen/Footlong/TippyTerminal.hpp"
#include "gen/Footlong/TippyTerminal_DetectedLoadable.hpp"
#include "gen/Footlong/UploadPanel.hpp"
#include "gen/Footlong/VendOS.hpp"
#include "gen/Footlong/Vendo.hpp"
#include "gen/Footlong/VendoObjectSensor.hpp"
#include "gen/Footlong/VirtualRigidbody.hpp"
#include "gen/UnityEngine.CoreModule/Bounds.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Time.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Collision.hpp"
#include "gen/UnityEngine.PhysicsModule/Physics.hpp"
#include "gen/UnityEngine.PhysicsModule/QueryTriggerInteraction.hpp"
#include "gen/UnityEngine.PhysicsModule/RaycastHit.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"

#include "game/world/glue/hooks.hpp"

#include <cmath>
#include <optional>

#include "base/hash.hpp"
#include "game/applying.hpp"
#include "game/bodies/bodies.hpp"
#include "game/content.hpp"
#include "game/enemies/enemies.hpp"
#include "game/items/items.hpp"
#include "game/local_player.hpp"
#include "game/scene/scene.hpp"
#include "game/sound/sound.hpp"
#include "game/world/beams.hpp"
#include "mod/module.hpp"

namespace coop::world::glue {

namespace g = ::game;
namespace app = mod::app;
using coop::game::Applying;
using il2::Flow;
using il2::Hook;

namespace {

bool with_others() { return app::role() != app::Role::None; }

/// Another machine decides about this: a thing on rails, the picture of an enemy, the body of another player. What comes
/// of it is done there. Asked for everything that touches something, and only while the mod is not doing it itself.
bool of_somebody_else(g::Collider* c) {
    if (!with_others() || Applying::active() || !il2::alive(c)) return false;
    if (!items::mine(c)) return true;
    mod::Identity who;
    return app::identify(c, who) && who.entity && !who.mine;
}

constexpr int kAskAgain = 12;  // frames
constexpr float kLed = 0.5f;    // seconds that a sliding beam does not turn round by chance after we have said where it belongs

/// Would this sound sensor call for such a noise? It asks the same in its OnThink.
bool calls_for(g::SecuritySoundSensor* ear, Vec3 where, float volume) {
    if (volume <= ear->volumeThreshold()) return false;
    auto* facility = standing<g::Facility>();
    g::GridLevelGenerator* generator = facility ? facility->levelGen().get() : nullptr;
    if (!ear->onlyInSameRoom() || !il2::alive(ear->myRoom().get()) || !il2::alive(generator) || !generator->level().get()) return true;
    g::RoomInstance* room = nullptr;
    return generator->level()->TryGetRoom(where, room) && room == ear->myRoom().get();
}

/// A row of beams that slide along a wall. The game draws where they start and when they turn round.
void lead(g::LaserEmitterRandomLinear* row, double host_time) {
    il2::Array<float>*places = row->laserPositions(), *turns = row->changeDirectionTimes();
    il2::Array<bool>* forward = row->laserDirections();
    if (!places || !turns || !forward) return;
    const Vec3 at = il2::fast::position(row->get_transform());
    Digest name;
    for (const float v : {at.x, at.y, at.z}) name.add(u64(std::lround(v * 100)));
    const float speed = row->moveSpeed(), way = speed * il2::fast::delta_time(), now = il2::direct<g::Time::M::get_timeSinceLevelLoad>();
    for (int i = 0; i < places->size(); i++) {
        // One that has not moved yet begins where it belongs. The others go there from where they are seen.
        const float to = beam_at(name.value(), i, speed, host_time), next = (*turns)[i] > 0 ? slide((*places)[i], to, way) : to;
        (*forward)[i] = next >= (*places)[i];
        (*places)[i] = next - ((*forward)[i] ? way : -way);  // this step the game does itself
        // As soon as nobody leads it any more this is over, and the game draws again.
        (*turns)[i] = now + kLed;
    }
}

/// The magazine, clip or gun that this line of the window "Fill" is about. Null: it is gone.
g::GameObject* thing_of(g::ItemSpawnerFillableInfo* line) {
    g::ILoadable* takes_rounds = line->Loadable();
    return il2::alive(takes_rounds) ? takes_rounds->get_GameObject() : nullptr;
}

/// For what my player has pressed and what is done only when the answer of somebody else has come. That comes out of the work of the
/// items, inside of which nothing counts for anybody here, and nobody hears it.
Applying::Credit of_my_player() { return COOP_MUT("late_answers_count_for_nobody") ? Applying::Credit::Nobody : Applying::Credit::LocalPlayer; }

}  // namespace

void Hooks::install() {
    // One after the other: what this game does not have must not keep the rest away.
    install_alarm();
    install_gate();
    install_slots();
    install_buttons();
    install_machines();
    install_vending();
    install_shutters();
}

void Hooks::forget() {
    recycling_.forget();
    run(parts_.shutters, "give the shutters of the stash back", [&] { shutters_.give_back(); });
    held_down_.clear();
}

void Hooks::held_back(const char* what) {
    double& last = told_.try_emplace(what, -100).first->second;
    if (now_ - last < 5) return;
    last = now_;
    COOP_INFO("world: %s belongs to another player, nothing happens here", what);
}

// ---- alarm

void Hooks::install_alarm() {
    run(parts_.alarm, "hook SecuritySystem.Alert", [&] {
        // All who start an alarm end up here, and nobody waits for a result.
        Hook<g::SecuritySystem::M::Alert>::before(parts_.alarm.feature, [this](g::SecuritySystem*, il2::Nullable<Vec3>& at, Flow<void>& flow) {
            if (!core_.may_start_alarm(bool(at), at.value_or({})) && !COOP_MUT("guests_start_alarms")) flow.skip();
        });
    });
    run(parts_.alarm, "hook SecuritySoundSensor.TriggerAlert", [&] {
        // The enemies here hear the shots of a friend, and so do the sensors. The same one hears them on his machine and asks for him:
        // whichever listened first, it would be his alarm or the host's.
        Hook<g::SecuritySoundSensor::M::TriggerAlert>::before(parts_.alarm.feature, [](g::SecuritySoundSensor* ear, Flow<void>& flow) {
            if (!app::is_host() || COOP_MUT("sensors_blame_the_host")) return;
            if (enemies::noise_by([&](Vec3 where, float volume) { return calls_for(ear, where, volume); }) != rep::kNoPeer) flow.skip();
        });
    });
    run(parts_.alarm, "hook LaserGrid.Detect", [&] {
        // A weapon that a friend has thrown through a beam sets it off on every machine that sees it fly, and the alarm
        // would be the deed of each of them. Beams of the other kinds look for players and for what is held.
        Hook<g::LaserGrid::M::Detect>::before(parts_.alarm.feature, [this](g::LaserGrid* grid, g::RaycastHit& hit, Flow<void>& flow) {
            if (!with_others()) return;
            // Who has died in one lies there. The box by which the game finds him stands over him until he is up again.
            if (g::Player* me = local::rig(); me && me->_isDead() && !COOP_MUT("the_dead_trip_alarms"))
                if (g::Collider* met = hit.get_collider(); il2::alive(met) && il2::get_component_in_parent<g::Player>(met, true) == me) return flow.skip();
            if (grid->type() != g::LaserGrid_Type::HeavyWeaponAlarm) return;
            g::Rigidbody* body = hit.get_rigidbody();
            if (!il2::alive(body) || items::mine(body)) return;
            held_back("what is in a beam");
            flow.skip();
        });
    });
    run(parts_.beams, "hook LaserEmitterRandomLinear.OnUpdate", [&] {
        Hook<g::LaserEmitterRandomLinear::M::OnUpdate>::before(parts_.beams.feature, [](g::LaserEmitterRandomLinear* row) {
            if (with_others() && !COOP_MUT("beams_go_their_own_way")) lead(row, app::registry().host_time());
        });
    });
}

// ---- the gate in front of the exits

void Hooks::install_gate() {
    run(parts_.gate, "hook ItemDestroyerGate.OpenFrontDoor", [&] {
        // Called by the button through a UnityEvent. It has made its click already.
        Hook<g::ItemDestroyerGate::M::OpenFrontDoor>::before(parts_.gate.feature, [this](g::ItemDestroyerGate* gate, Flow<void>& flow) {
            if (with_others() && !core_.may_open_airlock(gates_.number_of(gate)) && !COOP_MUT("the_gate_opens_for_all")) flow.skip();
        });
    });
    run(parts_.gate, "hook ItemDestroyerGate.Update", [&] {
        Hook<g::ItemDestroyerGate::M::Update>::before(parts_.gate.feature, [this](g::ItemDestroyerGate* gate, Flow<void>& flow) {
            if (!gates_.may_update(gate)) flow.skip();
        });
    });
}

// ---- slots and sockets. A thing of a friend that lies or flies here would go in on every machine. The socket for chips
// needs nothing: it takes only what one of my own hands holds.

void Hooks::install_slots() {
    Feature& feature = parts_.machines.feature;
    run(parts_.machines, "hook SecCardSlot.OnTriggerEnter", [&] {
        Hook<g::SecCardSlot::M::OnTriggerEnter>::before(feature, [this](g::SecCardSlot*, g::Collider*& other, Flow<void>& flow) {
            if (!of_somebody_else(other) || COOP_MUT("friends_cards_open")) return;
            held_back("what touches a card slot");
            flow.skip();
        });
    });
    run(parts_.machines, "hook SecCardSlot.AcceptCard", [&] {
        Hook<g::SecCardSlot::M::AcceptCard>::after(feature, [](g::SecCardSlot* slot) {
            // The game hides a card that it has taken, for ever. To the others it would still be there.
            if (!with_others() || Applying::active()) return;
            g::SecCard* card = slot->cardOriginal();
            if (il2::alive(card) && !COOP_MUT("used_cards_stay")) il2::destroy(card->get_gameObject());
        });
    });
    run(parts_.machines, "hook DetachablePlugSocket.OnTriggerEnter", [&] {
        Hook<g::DetachablePlugSocket::M::OnTriggerEnter>::before(feature, [this](g::DetachablePlugSocket*, g::Collider*& other, Flow<void>& flow) {
            if (!of_somebody_else(other)) return;
            held_back("what touches a socket");
            flow.skip();
        });
    });
    run(parts_.machines, "hook DetachablePlugSocket.OnTriggerExit", [&] {
        // Also when it only changes its owner: its body is held or let go then, and the engine says that it has left and come
        // back. Whoever really pulls it out tells that himself.
        Hook<g::DetachablePlugSocket::M::OnTriggerExit>::before(feature, [](g::DetachablePlugSocket*, g::Collider*& other, Flow<void>& flow) {
            if (of_somebody_else(other) && !COOP_MUT("a_grip_pulls_the_plug")) flow.skip();
        });
    });
}

void Hooks::take_away_what_is_used_up() {
    if (COOP_MUT("used_cards_come_back")) return;
    run(parts_.machines, "take away the cards that slots have taken", [&] {
        for (g::SecCardSlot* slot : *il2::find_objects<g::SecCardSlot>(true))
            if (g::SecCard* card = slot->accepted() ? slot->cardOriginal().get() : nullptr; il2::alive(card)) il2::destroy(card->get_gameObject());
    });
}

// ---- buttons

void Hooks::install_buttons() {
    Feature& feature = parts_.machines.feature;
    run(parts_.machines, "hook DoorControlButton.OnCollisionEnter", [&] {
        Hook<g::DoorControlButton::M::OnCollisionEnter>::before(feature, [this](g::DoorControlButton*, g::Collision*& touch, Flow<void>& flow) {
            if (!with_others() || !touch || !of_somebody_else(touch->get_collider())) return;
            held_back("what touches the button of a door");
            flow.skip();
        });
    });
    run(parts_.machines, "hook PhysicsButton.OnUpdate", [&] {
        // It looks only at how far its body was pushed, by whatever. While its original does not run it stays as it is.
        Hook<g::PhysicsButton::M::OnUpdate>::before(feature, [this](g::PhysicsButton* button, Flow<void>& flow) {
            if (with_others() && !may_be_pressed(button)) flow.skip();
        });
    });
}

/// Runs for every button in every frame.
bool Hooks::may_be_pressed(g::PhysicsButton* b) {
    g::Transform* cap = b->button();
    if (b->pressed() || !il2::alive(cap)) return true;
    const Vec3 at = il2::fast::local_position(cap);
    const int axis = int(b->axis());
    const float along = axis % 3 == 0 ? at.x : axis % 3 == 1 ? at.y : at.z;
    if ((axis < 3 ? along : -along) >= b->pushThreshold()) {
        if (!held_down_.empty()) held_down_.erase(b);
        return true;
    }
    // It is down far enough. Out of sight the game switches it off, and then physics cannot say who it is. (`culled`
    // tells nothing about that: it is never taken back.)
    if (g::GameObject* object = cap->get_gameObject(); !object->get_activeSelf() && !COOP_MUT("nobody_looks_for_hidden_buttons")) {
        g::PROccludable* sight = b->occludable();
        if (il2::alive(sight) && sight->get_SuperOccluded()) return true;
        object->SetActive(true);
        return false;
    }
    const int frame = il2::fast::frame_count();
    if (const auto it = held_down_.find(b); it != held_down_.end() && frame < it->second) return false;
    auto* shape = il2::get_component_in_children<g::Collider>(cap, true);
    if (!shape) return true;
    const g::Bounds box = shape->get_bounds();
    g::Transform* housing = b->get_transform();
    std::vector<Whose> touching;
    for (g::Collider* c : *g::Physics::OverlapBox(box.m_Center, box.m_Extents + Vec3{0.01f, 0.01f, 0.01f}, Quat{}, -1, g::QueryTriggerInteraction::Ignore)) {
        g::Rigidbody* body = c->get_attachedRigidbody();
        const bool loose = il2::alive(body);
        // The housing touches it all the time. It has bodies of its own, above and below the button.
        if (loose && !COOP_MUT("housings_press_buttons") && (body->get_transform()->IsChildOf(housing) || housing->IsChildOf(body->get_transform()))) continue;
        const bool others = of_somebody_else(c);
        if (!loose && !others) continue;  // the wall
        touching.push_back(others ? Whose::Others : Whose::Mine);
    }
    if (may_press(touching)) {
        held_down_.erase(b);
        return true;
    }
    held_back("what lies on a button");
    held_down_[b] = frame + kAskAgain;
    return false;
}

// ---- the machines of each player

void Hooks::install_machines() {
    Feature& feature = parts_.machines.feature;
    run(parts_.machines, "hook LootPoint.TryAddLootContainer", [&] {
        // False, never true: the game goes on until ten attempts have failed.
        Hook<g::LootPoint::M::TryAddLootContainer>::before(feature, [](g::LootPoint*, g::ItemLootContainerDef*&, il2::Ref<g::LootPoint>& made, Flow<bool>& flow) {
            if (!scene::blocks_spawns() || COOP_MUT("guests_plan_crates")) return;
            made = nullptr;
            flow.skip(false);
        });
    });
    run(parts_.machines, "hook ATM.TriggerStay", [&] {
        // It pays in the first thing of a stack, and destroys it.
        Hook<g::ATM::M::TriggerStay>::before(feature, [](g::ATM*, g::Collider*& other, Flow<void>& flow) {
            if (!with_others() || !il2::alive(other)) return;
            g::Rigidbody* body = other->get_attachedRigidbody();
            if (!il2::alive(body)) return;
            g::GameObject* coin = body->get_gameObject();
            if (auto* stack = il2::get_component<g::MultiGrabInstance>(body); stack && stack->children() && stack->children()->size() > 0) coin = (*stack->children())[0]->get_gameObject();
            // Somebody else's: he is paid on his machine. Mine: only when nobody can get it any more. This comes again.
            if (!COOP_MUT("friends_money_is_paid_in") && (!items::mine(coin) || !items::secure(coin))) flow.skip();
        });
    });
    run(parts_.machines, "hook InVentO.ThrowTriggerEnter", [&] {
        Hook<g::InVentO::M::ThrowTriggerEnter>::before(feature, [](g::InVentO*, g::Collider*& other, Flow<void>& flow) {
            if (of_somebody_else(other)) flow.skip();
        });
    });
    run(parts_.machines, "hook StoreCheckOut.OnTriggerEnter", [&] {
        Hook<g::StoreCheckOut::M::OnTriggerEnter>::before(feature, [](g::StoreCheckOut*, g::Collider*& other, Flow<void>& flow) {
            if (of_somebody_else(other)) flow.skip();
        });
    });
    run(parts_.machines, "hook TippyTerminal.UpdateLoadable", [&] {
        // The terminal looks only while my player stands within two metres, and what it has chosen can be destroyed when he comes back: what a friend has
        // filled on is a new object here. The game asks first whether that one is switched on, breaks off there in every frame, and never chooses anew. Also
        // when nobody else is there any more. With nothing chosen it finds what lies there now by itself, in this frame.
        Hook<g::TippyTerminal::M::UpdateLoadable>::before(feature, [](g::TippyTerminal* terminal, Flow<void>&) {
            if (COOP_MUT("the_terminal_keeps_what_is_gone")) return;
            if (auto* bodies = terminal->bodiesInSensor().get(); bodies && !COOP_MUT("the_bay_keeps_what_is_gone"))
                for (int i = bodies->size(); i-- > 0;)
                    if (!il2::alive((*bodies)[i].get())) bodies->RemoveAt(i);
            g::TippyTerminal_DetectedLoadable* chosen = terminal->selectedLoadable();
            // Of a gun that stays the part alone can go.
            if (chosen && (!il2::alive(chosen->gameObject().get()) || (!il2::alive(chosen->Loadable().get()) && !COOP_MUT("the_terminal_keeps_a_part_that_is_gone")))) terminal->selectedLoadable() = nullptr;
        });
    });
    run(parts_.machines, "hook TippyTerminal.LoadRoundInSelectedLoadable", [&] {
        // The terminal fills whatever lies in its bay. This is asked for every round, for as long as the lever is down.
        Hook<g::TippyTerminal::M::LoadRoundInSelectedLoadable>::before(feature, [](g::TippyTerminal* terminal, Flow<void>& flow) {
            g::TippyTerminal_DetectedLoadable* in_the_bay = terminal->selectedLoadable();
            if (!with_others() || !in_the_bay || !il2::alive(in_the_bay->gameObject().get())) return;
            if (!items::secure(in_the_bay->gameObject()) && !COOP_MUT("friends_magazines_are_filled")) flow.skip();
        });
    });
    run(parts_.machines, "hook ItemSpawnerFillableInfo.DoLoad", [&] {
        // "Fill" is pressed once, so the press has to outlast the time in which the thing becomes mine.
        using Fill = Hook<g::ItemSpawnerFillableInfo::M::DoLoad>;
        Fill::before(feature, [this](g::ItemSpawnerFillableInfo* line, Flow<void>& flow) {
            g::GameObject* thing = with_others() ? thing_of(line) : nullptr;
            // This has to be asked first: in the hub it notes who has lent it.
            if (!thing || items::secure(thing) || COOP_MUT("fill_does_not_ask")) return;
            flow.skip();
            struct Pressed {
                il2::Handle<g::ItemSpawnerFillableInfo> line;
                il2::Handle<g::GameObject> thing;
            };
            const auto pressed = std::make_shared<Pressed>(Pressed{line, thing});
            items::take_first({&thing, 1}, [this, pressed](bool ours) {
                glue::run(parts_.machines, "fill", [&] {
                    const Applying he_has_pressed(of_my_player());
                    g::ItemSpawnerFillableInfo* line = pressed->line.live();
                    if (ours && line && thing_of(line) == pressed->thing.live() && !COOP_MUT("presses_are_lost")) Fill::original(line);
                });
            });
        });
    });
    run(parts_.machines, "hook RecyclR.DoRecycle", [&] {
        Hook<g::RecyclR::M::DoRecycle>::before(feature, [this](g::RecyclR* machine, Flow<void>& flow) {
            if (with_others() && !COOP_MUT("the_recycler_does_not_ask") && !recycling_.pressed(machine, now_)) flow.skip();
        });
    });
    run(parts_.machines, "hook ScanManager.Scanned", [&] {
        Hook<g::ScanManager::M::Scanned>::after(feature, [this](g::ScanManager*, g::ScannableDef*& what) {
            if (with_others() && !Applying::active() && il2::alive(what) && !COOP_MUT("nobody_tells_what_was_scanned")) core_.scanned(il2::to_utf8(what->RefId()._refId));
        });
    });
}

// ---- the vending machines: core `vending`, `uploads`

void Hooks::install_vending() {
    Feature& feature = parts_.vending.feature;
    run(parts_.vending, "hook Vendo.UpdateShelfAndChute", [&] {
        Hook<g::Vendo::M::UpdateShelfAndChute>::before(feature, [this](g::Vendo* machine, Flow<void>& flow) {
            Vending::Doors where;
            const int number = with_others() ? vending_.number_of(machine) : -1;
            if (number < 0 || !core_.vending_doors(number, where)) return;
            if (vending_.turns(number, where.lid, where.tray)) say_why(number, where);
            // Every machine hears its own.
            std::optional<sound::Quiet> quiet;
            if (!COOP_MUT("trays_are_told")) quiet.emplace();
            VendingMachines::move(machine, where.lid, where.tray);
            vending_.let_fall(number);
            flow.skip();
        });
    });
    run(parts_.vending, "hook ItemSpawner.SpawnItem", [&] {
        Hook<g::ItemSpawner::M::SpawnItem>::before(feature, [this](g::ItemSpawner* shop, g::ItemDef*&, il2::Action<g::GameObject*>*&) {
            if (with_others() && !COOP_MUT("the_tray_does_not_wait")) core_.bought(vending_.number_of(shop));
        });
    });
    run(parts_.vending, "hook ItemSpawner.PlaySpawnSound", [&] {
        // Also what comes out of the vault.
        Hook<g::ItemSpawner::M::PlaySpawnSound>::before(feature, [this](g::ItemSpawner* shop) {
            if (with_others() && !COOP_MUT("the_tray_does_not_wait")) core_.came(vending_.number_of(shop));
        });
    });
    run(parts_.uploads, "hook UploadPanel.StartUpload", [&] {
        Hook<g::UploadPanel::M::StartUpload>::after(parts_.uploads.feature, [this](g::UploadPanel*, g::ChipR*& page, il2::HashSet<g::ItemDef*>*&) {
            if (!with_others() || (Applying::active() && !COOP_MUT("the_show_counts_as_a_press")) || !il2::alive(page)) return;
            std::vector<u16> on_chips, new_for_me;
            VendingMachines::items_of(page, on_chips, new_for_me);
            core_.uploaded(on_chips, new_for_me);
        });
    });
}

void Hooks::install_shutters() {
    run(parts_.shutters, "hook InVentO.Update", [&] {
        Hook<g::InVentO::M::Update>::after(parts_.shutters.feature, [this](g::InVentO* stash) { shutters_.look(stash); });
    });
}

/// They move for all by what each has said. Where somebody sees them move and another one does not, this says whose word was missing.
void Hooks::say_why(int number, const Vending::Doors& where) {
    std::string line = core_.why_there(number);
    const auto stands = [&](const std::string& who, Vec3 eyes) {
        Vec3 at;
        char text[80];
        if (!vending_.seen_from(number, eyes, at)) return;
        std::snprintf(text, sizeof text, "; %s %.1f m before it, %.1f beside, %.1f up", who.c_str(), double(at.z), double(at.x), double(at.y));
        line += text;
    };
    stands("I", local::player().eyes.p);
    app::registry().each(coop::game::kPlayer, [&](rep::Entity& e) {
        const std::string who = "player " + std::to_string(int(e.owner)) + (app::registry().silent(e.owner) ? " (silent)" : "");
        if (Pose head; e.owner != app::registry().self() && app::pose_of(e.id, bodies::kHead, head)) stands(who, head.p);
    });
    // By its place: that is the same on every machine, and its number is not.
    const Vec3 it = core_.props().thing(number).at;
    COOP_INFO("world: vending machine at %.1f %.1f %.1f, lid %s, tray %s: %s", double(it.x), double(it.y), double(it.z), where.lid ? "open" : "shut", where.tray ? "out" : "in", line.c_str());
}

void Hooks::scanned(std::string_view ref_id) {
    run(parts_.machines, "scanned by another player", [&] {
        auto* what = content::asset<g::ScannableDef>(ref_id);
        auto* scans = standing<g::ScanManager>();
        g::ScanManager_ScanSaveData* known = scans && what ? scans->get_SaveData() : nullptr;
        if (!known || !known->ScannedScannables_backing()) return;  // no profile
        // What my player has scanned before does not count again: the game itself would not scan it a second time.
        if (known->ScannedScannables_backing()->Contains(what->RefId())) return;
        const Applying for_me(Applying::Credit::LocalPlayer);
        scans->Scanned(what);
        auto* tracker = standing<g::EventTracker>();
        if (!tracker) return;
        g::ExternalReference_1<g::ScannableDef*> name;
        name._refId = what->RefId()._refId;
        name._cachedAsset = what;
        name._moduleName = what->RefId()._moduleName;
        name._objectPath = what->RefId()._objectPath;
        auto* data = il2::new_array<il2::Object*>(1);
        (*data)[0] = il2::box(name);
        tracker->Track(g::EventTracker_EventType::Scan, nullptr, data);
    });
}

// ---- recycler

bool Recycling::pressed(g::RecyclR* machine, double now) {
    if (inside_ || recycler_.busy()) return false;
    machine_ = machine;
    inside_ = true;
    at_once_ = false;
    recycler_.pressed(now);
    inside_ = false;
    return at_once_;
}

void Recycling::forget() {
    recycler_.forget();
    machine_.reset();
    things_.clear();
}

/// What lies in the chute now. secure() asks for what is not ours, and says no until nobody can get it any more.
void Recycling::foreign(std::vector<Recycler::Item>& out) {
    things_.clear();
    glue::run(parts_.machines, "what lies in the recycler", [&] {
        if (!il2::alive(machine_.get())) return;
        // The game would stop at what has just vanished: what comes before it would be gone too, and nothing paid.
        VendingMachines::forget_what_is_gone(machine_->VendOS_backing()->_vendo()->_recycleChuteSensor());
        for (g::VirtualRigidbody* body : *machine_->_bodiesToDestroy()) {
            if (!il2::alive(body)) continue;
            g::GameObject* thing = body->get_gameObject();
            if (items::secure(thing)) continue;
            out.push_back(things_.size());
            things_.emplace_back(thing);
        }
    });
}

void Recycling::claim(const std::vector<Recycler::Item>& items, u32 ticket) {
    std::vector<g::GameObject*> wanted;
    for (const Recycler::Item i : items) wanted.push_back(things_[size_t(i)].get());
    items::take_first(wanted, [this, ticket, alive = std::weak_ptr<bool>(alive_)](bool ours) {
        if (!alive.expired()) recycler_.answered(ticket, ours);
    });
}

void Recycling::run() {
    if (inside_) {
        at_once_ = true;  // the game is about to do it: we are in its call
        return;
    }
    glue::run(parts_.machines, "recycle", [&] {
        const Applying he_has_pressed(of_my_player());
        if (il2::alive(machine_.get())) Hook<g::RecyclR::M::DoRecycle>::original(machine_.get());
    });
}

}  // namespace coop::world::glue
