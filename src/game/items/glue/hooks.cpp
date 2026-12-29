// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/Currencies.layout.hpp"
#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong/Attachment.hpp"
#include "gen/Footlong/AttachmentMount.hpp"
#include "gen/Footlong/Attachment_HoveringMount.hpp"
#include "gen/Footlong/Attachment_MountedState.hpp"
#include "gen/Footlong/AutoFire.hpp"
#include "gen/Footlong/AutoStoreLooseItems.hpp"
#include "gen/Footlong/Barrel.hpp"
#include "gen/Footlong/BoltAction_BoltActionBreech.hpp"
#include "gen/Footlong/Chamber.hpp"
#include "gen/Footlong/CompoundBodyUtility.hpp"
#include "gen/Footlong/CompoundRigidbody.hpp"
#include "gen/Footlong/CyclicBolt_Breech.hpp"
#include "gen/Footlong/DoNotAutoStore.hpp"
#include "gen/Footlong/FirearmBase.hpp"
#include "gen/Footlong/GridStorage.hpp"
#include "gen/Footlong/HandCollider.hpp"
#include "gen/Footlong/InVentO.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/InteractionHand.hpp"
#include "gen/Footlong/InventoryManager.hpp"
#include "gen/Footlong/ItemConfigSpawner.hpp"
#include "gen/Footlong/Items.hpp"
#include "gen/Footlong/Magazine.hpp"
#include "gen/Footlong/MagazineWell.hpp"
#include "gen/Footlong/MenuLinkedObjectController.hpp"
#include "gen/Footlong/ObjectSerialization_RestoreScene_d7.hpp"
#include "gen/Footlong/Port_SynthCoil.hpp"
#include "gen/Footlong/PracticalShootingChallenge.hpp"
#include "gen/Footlong/RelayBox_PopulateRelaysIE_d12.hpp"
#include "gen/Footlong/RevolverSpeedloader.hpp"
#include "gen/Footlong/RevolverSpeedloaderSocket.hpp"
#include "gen/Footlong/RevolverSpeedloader_RoundSlot.hpp"
#include "gen/Footlong/RewardPopup.hpp"
#include "gen/Footlong/Round.hpp"
#include "gen/Footlong/RoundLoadTrigger.hpp"
#include "gen/Footlong/SerializableObjectRoot.hpp"
#include "gen/Footlong/SimpleGun.hpp"
#include "gen/Footlong/SimpleItemSpawner.hpp"
#include "gen/Footlong/SosigNPCConversation_GiveItemNode.hpp"
#include "gen/Footlong/SosigNPCConversation_GiveItemNode_c_DisplayClass5_0.layout.hpp"
#include "gen/Footlong/SpawnedItem.hpp"
#include "gen/Footlong/Storable.hpp"
#include "gen/Footlong/StoreBox.hpp"
#include "gen/Footlong/StripperClip.hpp"
#include "gen/Footlong/StripperClipSocket.hpp"
#include "gen/Footlong/TeleportHomeIfLeaveVolume.hpp"
#include "gen/Footlong/Throwable.hpp"
#include "gen/Footlong/VirtualRigidbody.hpp"
#include "gen/Footlong/WristMenuScenePage.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Collision.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "il2/il2.hpp"

#include "game/items/glue/hooks.hpp"

#include <algorithm>

#include "base/hash.hpp"
#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/applying.hpp"
#include "game/items/glue/cuts.hpp"
#include "game/items/items.hpp"
#include "game/local_player.hpp"
#include "game/scene/scene.hpp"
#include "mod/module.hpp"

namespace coop::items {

namespace g = ::game;
namespace app = mod::app;
using il2::Flow;
using il2::Hook;
using il2::Order;

namespace {

constexpr float kPush = 0.3f;         // m/s; less than that is a touch
constexpr float kPressed = 0.02f;     // m; so far behind the controller is a hand that something holds up
constexpr int kPressedFor = 3;        // frames
constexpr float kSlipped = 0.06f;     // m; from there on it touches something else
constexpr float kStillThere = 0.04f;  // m; a round that waits is where it touched the magazine
constexpr double kWaits = 1;          // seconds, longer than any answer takes
constexpr double kFalls = 0.3;        // seconds; after that a sight is too far from its rail

/// The mod itself, or nobody else is there.
bool nobody_asks() { return app::role() == app::Role::None || game::Applying::active(); }

Vec3 seen_from(g::Component* where, g::Component* what) {
    return relative(il2::fast::pose(where->get_transform()), il2::fast::pose(what->get_transform())).p;
}

Vec3 place_of(g::HandCollider* palm) { return il2::fast::position(palm->rigidbody()->get_transform()); }

/// The place of something in the scene file, the same on every machine. The names there are numbered.
u64 name_of_place(g::Transform* at, bool& of_a_quest) {
    Digest place;
    std::string below;
    for (g::Transform* t = at; t; t = il2::fast::parent(t)) {
        const std::string name = il2::name_of(t);
        of_a_quest |= name == "Logic" && below == "Quests";
        place.add(hash64({reinterpret_cast<const u8*>(name.data()), name.size()}));
        below = name;
    }
    return place.value() | 1;
}

/// What the dispensers that fill themselves up have put out. In the hub it has the marker of a thing of a quest, and is for everybody all the
/// same (ranges says so when it sees one come).
std::vector<const g::GameObject*> out_of_dispensers() {
    std::vector<const g::GameObject*> all;
    for (g::SimpleItemSpawner* one : *il2::find_objects<g::SimpleItemSpawner>(true))
        if (one->respawn() && one->spawnedItems() && !COOP_MUT("dispensers_give_to_him"))
            for (g::GameObject* thing : *one->spawnedItems()) all.push_back(thing);
    return all;
}

/// A store sells it, and nobody has paid for it. A box with ammunition is of the same kind, and nobody sells it. The game asks only where one stores by hand whether such a box may be stored.
bool for_sale(const il2::Object* thing) {
    auto* box = il2::alive(static_cast<const g::UnityObject*>(thing)) ? il2::get_component<g::StoreBox>(thing) : nullptr;
    return box && box->purchasable() && !box->purchased() && !COOP_MUT("goods_go_into_the_stash");
}

}  // namespace

void Hooks::install() {
    // Without this one there are no items at all.
    install_births();
    part("hook what things come out of", [&] { install_sources(); });
    part("hook what joins two things", [&] { install_joins(); });
    part("hook touches", [&] { install_touches(); });
    part("hook what the hub collects", [&] {
        Hook<g::AutoStoreLooseItems::M::SerializeLooseItems>::before(feature_, [this](g::AutoStoreLooseItems*) { before_the_hub_collects(); });
    });
    part("hook the clear buttons and the rest", [&] { install_the_rest(); });
    part("hook cuts", [&] { hook_cuts(feature_); });
}

void Hooks::frame(double now) {
    made_as_.clear();
    out_of_.clear();
    if (now >= look_at_sleepers_) {
        look_at_sleepers_ = now + 1;
        std::erase_if(sleepers_, [&](const Sleeper& s) {
            g::GameObject* object = s.object.live();
            if (!object) return true;
            if (!il2::fast::active_in_hierarchy(object) || COOP_MUT("nobody_wakes_up")) return false;
            guard(port_.singles, "note a thing that has been switched on", [&] { port_.things.note(object, s.origin, s.key); });
            return true;
        });
    }
    if (app::role() == app::Role::None) return;
    push_on();
    ask_for_what_is_near();
    load_again(now);
    attach_again(now);
}

void Hooks::forget() {
    waiting_.clear();
    falling_.clear();
    for (InHand& hand : hands_) hand = {};
    for (Leans& one : leans_) one = {};
}

void Hooks::leave_scene() {
    forget();
    if (!COOP_MUT("sleepers_keep_the_scene")) sleepers_.clear();
}

// ---- where things come from

/// Everything that M makes is of this origin, if `when`, and else of the scene.
template <class M, class F>
void Hooks::makes(Origin origin, F&& when) {
    Hook<M>::before(feature_, [this, origin, when](auto&...) { made_as_.push_back(when() ? origin : Origin::World); }, Order::First);
    Hook<M>::after(feature_, [this](auto&...) {
        if (!made_as_.empty()) made_as_.pop_back();
    }, Order::Last);
}

/// Everything that M makes comes out of the thing that this is a part of.
template <class M, class F>
void Hooks::comes_out_of(F&& part) {
    Hook<M>::before(feature_, [this, part](auto*& self, auto&...) { out_of_.push_back(COOP_MUT("nobody_knows_where_from") ? nullptr : part(self)); }, Order::First);
    Hook<M>::after(feature_, [this](auto&...) {
        if (!out_of_.empty()) out_of_.pop_back();
    }, Order::Last);
}

void Hooks::install_births() {
    Hook<g::Items::M::SetupSpawnedItem>::after(feature_, [this](g::GameObject* object, g::ObjectHandle<g::GameObject*>*, g::ItemDef* definition) {
        guard(port_.singles, "look at the name of a new thing", [&] { Things::name_after(object, definition); });
        if (port_.things.building) port_.things.made.push_back(object);
        else born(object);
    });
    const auto always = [] { return true; };
    part("hook the picture of a reward", [&] {
        makes<g::RewardPopup::M::Show>(COOP_MUT("pictures_are_things") ? Origin::Play : Origin::Nothing, always);
        // Rewards that go straight into the stash are made, written down and destroyed.
        makes<g::InventoryManager::M::DumpInInventory_List_LootItem>(Origin::Nothing, always);
    });
    part("hook gifts of people", [&] { makes<g::SosigNPCConversation_GiveItemNode::M::Evaluate_g_CreateItem_5_0>(Origin::OnShow, always); });
    // Every machine puts them out, and rolls dice of its own for it. In the hub each player has his own relays: they belong to a
    // quest.
    part("hook what a room puts out", [&] {
        const auto in_the_hub = [] { return scene::current().kind == scene::Kind::Hub || COOP_MUT("relays_are_always_his_own"); };
        makes<g::ItemConfigSpawner::M::Spawn_void>(COOP_MUT("rooms_give_to_him") ? Origin::Play : Origin::World, always);
        makes<g::RelayBox_PopulateRelaysIE_d12::M::MoveNext>(Origin::OnShow, in_the_hub);
        makes<g::Port_SynthCoil::M::Start>(COOP_MUT("coils_are_each_players_own") ? Origin::OnShow : Origin::World, always);
    });
}

void Hooks::born(g::GameObject* object) {
    const Origin origin = made_as_.empty() ? MadeBy::current() : made_as_.back();
    if (origin == Origin::Nothing || !il2::alive(object) || !il2::get_component<g::SerializableObjectRoot>(object)) return;
    port_.things.note(object, origin, 0, out_of_.empty() ? 0 : port_.things.of(out_of_.back())).early = !GamePort::scene_is_finished();
}

void Hooks::look_around() {
    sleepers_.clear();
    Things& things = port_.things;
    auto* items = g::Items::_instance().get();
    if (il2::alive(items) && items->_spawnedObjects()) {
        const std::vector<const g::GameObject*> dispensed = out_of_dispensers();
        const auto of_a_dispenser = [&](const g::GameObject* object) { return std::find(dispensed.begin(), dispensed.end(), object) != dispensed.end(); };
        // The host's is for everybody, and one of a guest's is one too many: but not one that he has in his hand or has put away.
        const auto is_for_all = [&](Thing thing) { return !app::is_client() || !(core_.carried_by_me(thing) || port_.where(thing).in != Spot::In::Open) || COOP_MUT("his_horseshoe_goes_out_of_his_hand"); };
        auto& all = *items->_spawnedObjects();
        for (int i = 0; i < int(all.size()); i++) {
            g::GameObject* object = all[i].Instance_backing.get();
            if (!il2::alive(object)) continue;
            if (const Thing known = things.of(object)) {
                // It has come out while ranges was off, which says of it that it is no quest's. If that is on again by now it has looked for such ones already, and without this feature found none.
                Body* body = things.find(known);
                if (!body || body->settled || body->birth.origin == Origin::World || !of_a_dispenser(object) || COOP_MUT("dispensers_are_looked_at_once")) continue;
                guard(port_.singles, "look at what a dispenser has put out", [&] {
                    if (is_for_all(known)) things.comes_from(*body, Origin::World);
                });
                continue;
            }
            if (!il2::get_component<g::SerializableObjectRoot>(object)) continue;
            guard(port_.singles, "look at the name of a thing", [&] { Things::name_after(object, all[i].ItemDef_backing); });
            // Nobody has seen where it came from. Some say it themselves. Of the rest what lies in a level of the host counts as made by the
            // level; anywhere else my player can have made it.
            guard(port_.singles, "note a thing that is there", [&] {
                bool of_a_quest = false;
                name_of_place(object->get_transform(), of_a_quest);
                Body& body = things.note(object, of_a_quest && !COOP_MUT("quests_are_shared") ? Origin::OnShow : Origin::Play);
                body.early = scene::blocks_spawns() && !COOP_MUT("missed_things_are_his");
                if (of_a_dispenser(object) && is_for_all(body.number)) things.comes_from(body, Origin::World);
            });
        }
    }
    // Nowhere else lies anything from the start.
    const bool range = scene::current().kind == scene::Kind::Range && !COOP_MUT("ranges_look_after_themselves");
    if (scene::current().kind != scene::Kind::Hub && !range) return;
    int placed = 0;
    for (g::SerializableObjectRoot* root : *il2::find_objects<g::SerializableObjectRoot>(true)) {
        g::GameObject* object = root->get_gameObject();
        // The hub warms up with a gun and a grenade that go off by themselves. Combat knows them by their having no entity.
        if (things.of(object) || (il2::get_component<g::AutoFire>(object) && !COOP_MUT("warming_up_counts"))) continue;
        // What a course has of its own is put up and taken away by ranges, and what sleeps here belongs to a lesson.
        if (range && !COOP_MUT("courses_are_items") && (!il2::fast::active_in_hierarchy(object) || il2::get_component_in_parent<g::PracticalShootingChallenge>(object, true))) continue;
        guard(port_.singles, "note a thing of the scene", [&] {
            bool of_a_quest = false;
            const u64 place = name_of_place(object->get_transform(), of_a_quest);
            const Origin origin = of_a_quest && !COOP_MUT("quests_are_shared") ? Origin::OnShow : Origin::World;
            const u64 key = of_a_quest ? 0 : place;
            if (il2::fast::active_in_hierarchy(object)) things.note(object, origin, key);
            else sleepers_.push_back({object, origin, key});
            placed++;
        });
    }
    COOP_INFO("items: %d things lie in this scene from the start, %d of them are switched off", placed, int(sleepers_.size()));
}

/// Not the round that a button flicks out of a magazine: UpdateButtonRemove runs for every magazine in every frame. The core
/// then takes what has changed in the same frame for its source.
void Hooks::install_sources() {
    comes_out_of<g::Chamber::M::Eject>([](g::Chamber* c) { return c->transform().get(); });
    comes_out_of<g::CyclicBolt_Breech::M::EjectRound>([](g::CyclicBolt_Breech* b) { return b->breechTransform().get(); });
    comes_out_of<g::BoltAction_BoltActionBreech::M::EjectRound>([](g::BoltAction_BoltActionBreech* b) { return b->breechTransform().get(); });
    comes_out_of<g::Magazine::M::ExtractRoundPhysically>([](g::Magazine* m) { return m; });
    comes_out_of<g::RevolverSpeedloader::M::GrabRound>([](g::RevolverSpeedloader* l) { return l; });
    comes_out_of<g::RevolverSpeedloader_RoundSlot::M::DropRound>([](g::RevolverSpeedloader_RoundSlot* s) { return s->_speedloader().get(); });
    comes_out_of<g::StripperClip::M::DropRound>([](g::StripperClip* c) { return c; });
    comes_out_of<g::StripperClip::M::OnRoundRemoveGrab>([](g::StripperClip* c) { return c; });
    comes_out_of<g::StoreBox::M::Open>([](g::StoreBox* b) { return b; });
}

// ---- two things become one. That cannot be undone, or not without a trace: both have to be surely my player's

/// Else it asks for them, if he has a hand in it: one of them is his. Two things of others are for their machines.
bool Hooks::both_mine(g::GameObject* a, g::GameObject* b) {
    if (COOP_MUT("joins_ask_nobody")) return true;
    if (!mine(a) && !mine(b)) return false;
    const bool first = secure(a), second = secure(b);  // both are asked for at once
    if (!first || !second) refused_++;
    return first && second;
}

void Hooks::install_joins() {
    Hook<g::RoundLoadTrigger::M::TryLoad>::before(feature_, [this](g::RoundLoadTrigger* into, g::Round* round, Flow<bool>& flow) {
        if (nobody_asks() || !il2::alive(round) || both_mine(into->get_gameObject(), round->get_gameObject())) return;
        flow.skip(false);
        for (Waiting& w : waiting_)
            if (w.into.get() == into && w.round.get() == round) return;
        if (mine(round->get_gameObject()) || mine(into->get_gameObject())) waiting_.push_back({into, round, seen_from(into, round), app::frame().now + kWaits});
    });
    // The well tries again in every frame while the magazine is there.
    Hook<g::MagazineWell::M::TryInsertMagazine>::before(feature_, [this](g::MagazineWell* well, g::Magazine* magazine, float, bool, Flow<bool>& flow) {
        if (nobody_asks() || !il2::alive(magazine) || il2::alive(well->_currentMagazine().get())) return;
        if (!both_mine(well->get_gameObject(), magazine->get_gameObject()) && !COOP_MUT("magazines_ask_nobody")) flow.skip(false);
    });
    Hook<g::StripperClipSocket::M::TryInsertClip>::before(feature_, [this](g::StripperClipSocket* socket, g::StripperClip* clip, float, Flow<bool>& flow) {
        if (nobody_asks() || !il2::alive(clip) || il2::alive(socket->_insertedClip().get())) return;
        if (!both_mine(socket->get_gameObject(), clip->get_gameObject()) && !COOP_MUT("clips_ask_nobody")) flow.skip(false);
    });
    // So does the socket of a revolver. Once the loader is in it, its rounds go over into the cylinder one after the other.
    Hook<g::RevolverSpeedloaderSocket::M::SetInserted>::before(feature_, [this](g::RevolverSpeedloaderSocket* socket, g::RevolverSpeedloader* loader, Flow<void>& flow) {
        if (nobody_asks() || !il2::alive(loader)) return;
        if (!both_mine(socket->get_gameObject(), loader->get_gameObject()) && !COOP_MUT("loaders_ask_nobody")) flow.skip();
    });
    // This is asked once, when he lets go: ask_for_what_is_near() is there before.
    Hook<g::Attachment::M::TryAttach>::before(feature_, [this](g::Attachment* sight, g::AttachmentMount* mount, Flow<bool>& flow) {
        if (nobody_asks() || !il2::alive(mount) || both_mine(sight->get_gameObject(), mount->get_gameObject())) return;
        flow.skip(false);
        if (mine(sight->get_gameObject()) && !COOP_MUT("sights_fall")) falling_.push_back({sight, mount, app::frame().now + kFalls});
    });
}

/// A sight in my player's hand hovers over a rail, and he may let go in any frame.
void Hooks::ask_for_what_is_near() {
    if (COOP_MUT("sights_ask_too_late")) return;
    for (int h = 0; h < 2; h++) {
        InHand& hand = hands_[h];
        g::InteractionHand* real = local::hand(Hand(h));
        g::Interactable* holds = real ? real->HoldingInteractable_backing().get() : nullptr;
        if (!il2::alive(holds)) {
            if (hand.holds) hand = {};
            continue;
        }
        g::CompoundRigidbody* compound = holds->compound();
        const int parts = il2::alive(compound) && compound->childBodies() ? int(compound->childBodies()->size()) : 0;
        if (hand.holds.get() != holds || hand.parts != parts) {
            hand = {holds, parts, {}};
            const il2::Object* top = holds;
            for (g::Attachment* sight : *il2::get_components<g::Attachment>(top, il2::kChildren | il2::kInactiveToo)) hand.sights.emplace_back(sight);
        }
        for (const auto& kept : hand.sights) {
            g::Attachment* sight = kept.live();
            if (!sight || il2::alive(sight->_mountState().Mount.get())) continue;
            const g::Attachment_HoveringMount& over = sight->_hovering();
            if (over.CanFit && over.NearLerp > 0 && il2::alive(over.Mount.get())) both_mine(sight->get_gameObject(), over.Mount->get_gameObject());
        }
    }
}

/// OnTriggerEnter comes once. What it has been refused then is done as soon as it may be, if he still holds the round there.
void Hooks::load_again(double now) {
    for (size_t i = 0; i < waiting_.size();) {
        Waiting& w = waiting_[i];
        g::RoundLoadTrigger* into = w.into.live();
        g::Round* round = w.round.live();
        const bool there = into && round && now < w.until && distance(seen_from(into, round), w.at) < kStillThere && !COOP_MUT("a_no_is_final");
        if (there && !both_mine(into->get_gameObject(), round->get_gameObject())) {
            i++;
            continue;
        }
        const Waiting done = std::move(w);
        waiting_.erase(waiting_.begin() + std::ptrdiff_t(i));
        if (there && guard(port_.singles, "load a round that has waited", [&] { into->TryLoad(round); })) later_++;
    }
}

/// A sight is attached when he lets go of it, or never. If the answer comes a moment after that it goes on all the same,
/// unless he has taken it again.
void Hooks::attach_again(double now) {
    for (size_t i = 0; i < falling_.size();) {
        Falling& f = falling_[i];
        g::Attachment* sight = f.sight.live();
        g::AttachmentMount* mount = f.mount.live();
        const bool falls = sight && mount && now < f.until && !il2::alive(sight->_mountState().Mount.get()) && !carried_by_me(sight->get_gameObject());
        if (falls && !both_mine(sight->get_gameObject(), mount->get_gameObject())) {
            i++;
            continue;
        }
        const Falling done = std::move(f);
        falling_.erase(falling_.begin() + std::ptrdiff_t(i));
        if (falls && guard(port_.singles, "attach a sight that has waited", [&] { sight->TryAttach(mount); })) later_++;
    }
}

// ---- touches

/// `by`: null: my player's hand. What stands here for others on rails is kinematic, and gives way to nobody.
void Hooks::install_touches() {
    Hook<g::HandCollider::M::OnCollisionEnter>::before(feature_, [this](g::HandCollider* palm, g::Collision*& c) {
        if (nobody_asks()) return;
        // Neither of them: the hand of a guest, led here (game/led).
        for (const Hand h : {kLeft, kRight})
            if (g::InteractionHand* hand = local::hand(h); hand && hand->collider().get() == palm) touched(c, h);
    });
    // Both of the two are told. This is the one that is moved by the game.
    Hook<g::Throwable::M::OnCollisionEnter>::before(feature_, [this](g::Throwable* by, g::Collision*& c) {
        if (nobody_asks()) return;
        const Thing thing = port_.things.of(by);
        if (thing && port_.things.find(thing) && (core_.mine(thing) || COOP_MUT("friends_throw_for_me"))) touched(c, -1);
    });
}

/// My player's hand or something of his hits this. If it stands on rails it moves on this machine from now on.
void Hooks::touched(g::Collision* c, int hand) {
    g::Rigidbody* other = c ? c->get_rigidbody() : nullptr;
    if (!il2::alive(other) || !il2::fast::kinematic(other)) return;
    const Thing thing = port_.things.of(other);
    if (!thing || !port_.things.find(thing) || core_.mine(thing)) return;
    if (length(c->get_relativeVelocity()) < kPush && !COOP_MUT("every_touch_is_a_push")) {
        if (hand >= 0) leans_[hand] = {thing, place_of(local::hand(Hand(hand))->collider()), 0};
        return;
    }
    if (!COOP_MUT("nothing_gives_way") && core_.wake(thing)) pushed_++;
}

/// He pushes on with a hand that lies there already. A hand that only rests against something takes nothing.
void Hooks::push_on() {
    for (int h = 0; h < 2; h++) {
        Leans& one = leans_[h];
        if (!one.thing) continue;
        g::InteractionHand* hand = local::hand(Hand(h));
        g::HandCollider* palm = hand ? hand->collider().get() : nullptr;
        const bool still = il2::alive(palm) && port_.things.find(one.thing) && !core_.mine(one.thing) && palm->isTouchingAnything().get_Value() &&
                           distance(place_of(palm), one.at) < kSlipped && !COOP_MUT("gentle_touches_are_forgotten");
        if (!still) {
            one = {};
            continue;
        }
        const bool behind = distance(place_of(palm), palm->get_globalTargetPosition()) > kPressed;
        one.behind = behind || COOP_MUT("resting_is_pushing") ? one.behind + 1 : 0;
        if (one.behind >= kPressedFor && core_.wake(one.thing)) pushed_++;
    }
}

// ---- what the hub collects

/// My player leaves the hub, or takes off his headset: whatever lies about there goes into his stash, but for what has a
/// marker (rails.cpp). A thing of somebody else without one would be there twice from now on, one of his own with one would
/// be lost. Neither should be; nobody could see it, so it is counted here, and put right.
void Hooks::before_the_hub_collects() {
    if (app::role() == app::Role::None) return;
    int own = 0, others = 0;
    std::vector<Thing> kept_back, let_go;
    port_.things.each([&](Body& b) {
        g::CompoundRigidbody* compound = b.body ? b.body->parent_backing().get() : nullptr;
        bool counts = false, marked = false, unmarked = false;
        // The game looks at each of the two, and takes the whole group when one has no marker.
        for (g::Storable* one : {b.storable.get(), il2::alive(compound) ? compound->storable_backing().get() : nullptr}) {
            if (!il2::alive(one) || !il2::fast::active_in_hierarchy(one->get_gameObject())) continue;
            const auto* marker = il2::get_component<g::DoNotAutoStore>(one);
            counts = true;
            if (!marker) unmarked = true;
            else marked |= !const_cast<g::DoNotAutoStore*>(marker)->get_enabled();  // one of the game's own is switched on
        }
        if (!counts) return;
        const bool mine = core_.mine(b.number);
        (mine ? own : others)++;
        if (mine && marked) kept_back.push_back(b.number);
        if (!mine && unmarked) let_go.push_back(b.number);
    });
    COOP_INFO("items: the hub collects what lies about: %d things are my player's, %d of them were marked; %d are not, %d of them were not marked", own, int(kept_back.size()), others, int(let_go.size()));
    if ((kept_back.empty() && let_go.empty()) || COOP_MUT("lost_markers_stay_lost")) return;
    const game::Applying applying;
    for (Thing t : kept_back) port_.make_live(t, {});
    for (Thing t : let_go) port_.put_on_rails(t);
    for (const auto* list : {&kept_back, &let_go})
        for (Thing t : *list)
            if (const Body* b = port_.things.find(t)) COOP_WARN("items: %s would have been %s", std::string(content::ref_id(b->def)).c_str(), list == &let_go ? "in two places" : "lost");
}

// ---- the rest

void Hooks::install_the_rest() {
    // A gun of somebody else can have its trigger pulled by its own scripts. Combat looks at the same calls and does not
    // count what is skipped here.
    Hook<g::FirearmBase::M::Fire>::before(feature_, [](g::FirearmBase* gun, g::Chamber*, g::Barrel*, Flow<void>& flow) {
        if (!mine(gun) && !COOP_MUT("friends_guns_go_off")) flow.skip();
    });
    Hook<g::SimpleGun::M::Fire>::before(feature_, [](g::SimpleGun* gun, Flow<void>& flow) {
        if (!mine(gun)) flow.skip();
    });

    // What others hold is switched off here and looks as if nobody had it. The game forgets its own player's shoulder too.
    Hook<g::CompoundBodyUtility::M::IsPlayerWearingOrHoldingObject>::before(feature_, [this](g::GameObject* object, Flow<bool>& flow) {
        if (app::role() == app::Role::None) return;
        const Thing thing = port_.things.of(object);
        if ((thing || !COOP_MUT("guests_clear_what_is_no_item")) && core_.spared(thing) && !COOP_MUT("held_things_are_cleared")) flow.skip(true);
    });
    const auto button = [this](Clear what) {
        return [this, what](g::WristMenuScenePage*, Flow<void>& flow) {
            if (app::role() == app::Role::None || COOP_MUT("everybody_clears_for_himself")) return;
            core_.clear(what);
            flow.skip();
        };
    };
    Hook<g::WristMenuScenePage::M::Btn_Sandbox_ClearEmptyMags>::before(feature_, button(Clear::EmptyMagazines));
    Hook<g::WristMenuScenePage::M::Btn_Sandbox_ClearAllMags>::before(feature_, button(Clear::AllMagazines));
    Hook<g::WristMenuScenePage::M::Btn_Sandbox_ClearWeapons>::before(feature_, button(Clear::Weapons));
    Hook<g::WristMenuScenePage::M::Btn_Sandbox_ClearEverything>::before(feature_, button(Clear::Everything));

    // A saved scene: with its first step the game destroys what lies there loose, and puts out the new things a frame later. For that it waits then; of another scene it does neither.
    using Restore = g::ObjectSerialization_RestoreScene_d7;
    Hook<Restore::M::MoveNext>::after(feature_, [this](Restore* step) {
        if (app::role() == app::Role::Host && step->_1_state == 0 && !COOP_MUT("saved_scenes_add_up")) core_.cleared();
    });

    // What he points at with the page for it open in his wrist menu he is about to change: a reticle, a colour, the zero. That is for whom
    // it belongs to.
    Hook<g::MenuLinkedObjectController::M::LinkObject>::after(feature_, [](g::MenuLinkedObjectController* menu, g::SerializableObjectRoot* thing) {
        if (nobody_asks() || !il2::alive(thing) || menu->_linkedObject().get() != thing || COOP_MUT("the_menu_does_not_ask")) return;
        if (!mine(thing)) wake(thing->get_gameObject());
    });

    // My player's stash stands open, and something of a friend flies into it. (Pits ask combat.)
    Hook<g::InVentO::M::ThrowTriggerEnter>::before(feature_, [](g::InVentO*, g::Collider* what, Flow<void>& flow) {
        if (il2::alive(what) && ((!mine(what) && !COOP_MUT("friends_things_are_stashed")) || (app::role() != app::Role::None && for_sale(what->get_attachedRigidbody())))) flow.skip();
    });
    Hook<g::GridStorage::M::DumpStore>::before(feature_, [](g::GridStorage*, g::Storable* what, bool, i32, i32, Flow<bool>& flow) {
        if (app::role() != app::Role::None && for_sale(what)) flow.skip(false);
    });

    // A box that has left its store unpaid flies home, out of the hand that has it: on the machine that it belongs to. Everybody else has the same script on what stands there for it.
    Hook<g::TeleportHomeIfLeaveVolume::M::TeleportHome>::before(feature_, [this](g::TeleportHomeIfLeaveVolume* way, Flow<void>& flow) {
        if (app::role() == app::Role::None) return;
        if (!mine(way) && !COOP_MUT("it_flies_home_everywhere")) return flow.skip();
        if (const Thing thing = port_.things.of(way); thing && port_.things.find(thing)) port_.holding.has_jumped(thing);
    });
}

void Hooks::numbers(std::string& line) const {
    line += ", joined later " + std::to_string(later_) + " (asked " + std::to_string(refused_) + " times), pushed " + std::to_string(pushed_);
}

}  // namespace coop::items
