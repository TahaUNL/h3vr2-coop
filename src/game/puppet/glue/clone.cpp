#include "gen/Footlong.Content.Definitions/ScannableDef.hpp"
#include "gen/Footlong.Content.System/ExternalReference_1.hpp"
#include "gen/Footlong.Content.System/InternalReference_1.hpp"
#include "gen/Footlong/AIManager.hpp"
#include "gen/Footlong/Audio.hpp"
#include "gen/Footlong/GrabPoint.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/InteractionHand.hpp"
#include "gen/Footlong/MeleeBlade.hpp"
#include "gen/Footlong/MeleeBlade_Cut.hpp"
#include "gen/Footlong/PROccludable.hpp"
#include "gen/Footlong/Scannable.hpp"
#include "gen/Footlong/SimpleBlobShadow.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigBody_EBodyState.hpp"
#include "gen/Footlong/SosigDamageRenderer.hpp"
#include "gen/Footlong/SosigLink.hpp"
#include "gen/Footlong/SosigLinkStatsProfile.hpp"
#include "gen/Footlong/SosigLink_CutState.hpp"
#include "gen/Footlong/SosigNaniteGrowths.hpp"
#include "gen/Footlong/SosigProfile.hpp"
#include "gen/Footlong/SosigSkeleton.hpp"
#include "gen/Footlong/SosigSkinner.hpp"
#include "gen/Footlong/SosigStatsProfile.hpp"
#include "gen/Footlong/SosigVFX.hpp"
#include "gen/Footlong/SosigWearable.hpp"
#include "gen/Footlong/Sosig_SoundState.hpp"
#include "gen/Footlong/SoundParams.hpp"
#include "gen/Footlong/Throwable.hpp"
#include "gen/Footlong/VirtualJoint.hpp"
#include "gen/Footlong/VirtualRigidbody.hpp"
#include "gen/UnityEngine.CoreModule/Behaviour.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Random.hpp"
#include "gen/UnityEngine.CoreModule/Renderer.hpp"
#include "gen/UnityEngine.CoreModule/Time.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.ParticleSystemModule/ParticleSystem.hpp"
#include "gen/UnityEngine.PhysicsModule/CapsuleCollider.hpp"
#include "gen/UnityEngine.PhysicsModule/ConfigurableJoint.hpp"
#include "gen/UnityEngine.PhysicsModule/JointDrive.hpp"
#include "gen/UnityEngine.PhysicsModule/Physics.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "gen/UnityEngine.PhysicsModule/RigidbodyInterpolation.hpp"

#include "game/puppet/glue/common.hpp"

#include "game/puppet/glue/clone.hpp"

#include <algorithm>
#include <limits>
#include <map>
#include <string>
#include <utility>

#include "base/mutation.hpp"
#include "game/content.hpp"
#include "game/content/loading.hpp"
#include "game/puppet/glue/limp.hpp"
#include "game/puppet/glue/passive.hpp"
#include "game/sound/sound.hpp"

namespace coop::puppet::glue {

namespace {

constexpr il2::SearchFlags kAll = il2::kChildren | il2::kInactiveToo;
/// A profile of the game without clothes, weapons and behaviour, with the usual body.
constexpr const char* kPlayer = "extref://footlong.base/Blank Sosig Profile";
constexpr int kLayerOfMyEyes = 10;  // scopes do not draw it
constexpr float kDeadLimit = 60;    // degrees, SosigBody.JointLooseLimit

::game::GameObject* splash(::game::GameObject* prefab, Vec3 at, Quat turned) {
    return il2::alive(prefab) ? ::game::UnityObject::Instantiate(prefab, at, turned) : nullptr;
}

/// Some profiles have a prefab for themselves. It is kept for good, as the game does it: with the last user its bundle
/// goes, and the next one who looks like this would have to wait for it again.
content::Loading& prefab_of(::game::SosigProfile* profile) {
    static auto& all = *new std::map<std::string, content::Loading>;
    ::game::InternalReference* where = profile->customPrefab();
    const auto [prefab, fresh] = all.try_emplace(il2::to_utf8(where->_assetGuid()));
    if (fresh || prefab->second.state() == content::Loading::State::Failed) prefab->second = content::Loading(where);
    return prefab->second;
}

template <class T, class Id>
T* asset(const Id& reference) {
    return content::asset<T>(il2::to_utf8(reference._refId));
}

}  // namespace

// ---- building

bool Clone::step() {
    switch (next_) {
        case Step::Copy:
            if (!copy()) return false;
            break;
        case Step::Quiet: quiet(); break;
        case Step::Wake: wake_up(); break;
        case Step::Furnish: furnish(); break;
        case Step::Effects: effects(); break;
        case Step::Done: return true;
    }
    next_ = Step(u8(next_) + 1);
    return next_ == Step::Done;
}

bool Clone::copy() {
    auto* manager = standing<::game::AIManager>();
    if (!manager) il2::fail("there can be no figures in this scene");
    auto* profile = content::asset<::game::SosigProfile>(spec_.profile.empty() ? kPlayer : spec_.profile);
    if (!il2::alive(profile)) il2::fail("the game does not know the profile %s", spec_.profile.empty() ? kPlayer : spec_.profile.c_str());
    profile_ = il2::Handle<::game::SosigProfile>(profile);
    ::game::GameObject* prefab = manager->sosigPrefab();
    if (profile->useCustomPrefab() && profile->customPrefab()) {
        content::Loading& own = prefab_of(profile);
        if (own.step() != content::Loading::State::Ready) {
            if (own.busy()) return false;
            il2::fail("the prefab of %s cannot be loaded", il2::name_of(profile).c_str());
        }
        prefab = il2::cast<::game::GameObject>(own.get());
    }
    root_ = il2::Handle<::game::GameObject>(sleeping_copy(prefab, "coop figure"));
    root_transform_ = il2::Handle<::game::Transform>(root_->get_transform());
    return true;
}

void Clone::quiet() {
    ::game::GameObject* root = root_.live();
    if (!root) il2::fail("the figure has been destroyed while it was built");
    for (::game::Behaviour* b : *il2::get_components<::game::Behaviour>(root, kAll)) b->set_enabled(false);
    for (::game::VirtualRigidbody* v : *il2::get_components<::game::VirtualRigidbody>(root, kAll)) v->_isKinematic() = true;
    for (::game::Rigidbody* b : *il2::get_components<::game::Rigidbody>(root, kAll)) {
        b->set_isKinematic(true);
        b->set_useGravity(false);
    }
    // Round shadow: its script starts with none, and in the game the sosig's body tells it in every frame that there is one.
    // The script puts the disc on the floor and switches it on. In a picture it never runs, and the disc would hang in the air.
    if (auto* shadow = il2::get_component_in_children<::game::SimpleBlobShadow>(root, true); shadow && !COOP_MUT("discs_in_the_air")) {
        shadow->EnableShadow_backing() = true;
        if (::game::Renderer* r = shadow->shadow(); il2::alive(r)) r->set_enabled(false);
    }
    add(root);
    set_layer(root, layer());

    auto* sosig = il2::get_component<::game::Sosig>(root);
    ::game::SosigBody* body = sosig ? sosig->body().get() : nullptr;
    if (!body || !body->links() || body->links()->size() != kLinks) il2::fail("this is no sosig: %s", il2::name_of(root).c_str());
    sosig_ = il2::Handle<::game::Sosig>(sosig);
    body_ = il2::Handle<::game::SosigBody>(body);
    paint_ = il2::Handle<::game::SosigDamageRenderer>(body->damageRenderer().get());
    // Sosig.OnDestroy reads it.
    sosig->profile() = profile_.get();
    // If a guard ever fails, there is still nothing that can run out or break.
    body->hasMustard() = false;
    for (int i = 0; i < kLinks; i++) {
        ::game::SosigLink* link = (*body->links())[i];
        if (!il2::alive(link) || link->linkIndex() != i) il2::fail("the links of this sosig are in no order");
        link->startIntegrity() = link->Integrity() = std::numeric_limits<float>::infinity();
        part_[size_t(i)] = {il2::Handle<::game::SosigLink>(link), il2::Handle<::game::Transform>(link->get_transform()),
                            il2::Handle<::game::GameObject>(link->get_gameObject()),
                            il2::Handle<::game::Rigidbody>(il2::get_component<::game::Rigidbody>(link))};
        if (auto* handle = link->get_Interactable()) handle->grabAllowed() = false;
    }
}

void Clone::wake_up() {
    if (!root_.live()) il2::fail("the figure has been destroyed while it was built");
    wake(root_transform_, nullptr);
    // The bodies got back their smoothing in Awake: a link would trail behind its place.
    for (::game::Rigidbody* b : *il2::get_components<::game::Rigidbody>(root_, kAll)) {
        b->set_isKinematic(true);
        b->set_useGravity(false);
        if (!COOP_MUT("links_trail_behind")) b->set_interpolation(::game::RigidbodyInterpolation::None);
    }
    // As in SosigBody.Setup. The root moves by itself from now on, and is no parent of anything that the physics moves.
    for (const Part& p : part_) il2::fast::set_parent(p.transform, nullptr, true);
}

void Clone::furnish() {
    ::game::Sosig* sosig = sosig_.live();
    ::game::SosigBody* body = body_.live();
    ::game::SosigProfile* profile = profile_.live();
    if (!sosig || !body || !profile) il2::fail("the figure has been destroyed while it was built");
    auto* stats = asset<::game::SosigStatsProfile>(profile->stats());
    auto* links = asset<::game::SosigLinkStatsProfile>(profile->linkStats());
    auto* effects = asset<::game::SosigVFX>(profile->vfx());
    // Without them every hit throws in the game's code, and with the empty ones of get_Default() no blade cuts.
    if (!il2::alive(stats) || !il2::alive(links)) il2::fail("the profile %s has no stats", il2::name_of(profile).c_str());
    sosig->stats() = stats;
    sosig->linkStats() = links;
    if (il2::alive(effects)) {
        effects->BeginLoadingAllPrefabs();  // given back by SosigBody.Cleanup
        body->_vfx() = effects;
    }
    if (::game::SosigDamageRenderer* paint = paint_.live()) paint->enableBlood() = stats->_hasMustard();
    if (::game::SosigNaniteGrowths* growths = this->growths(); growths && stats->_naniteGrowthAmount() > 0)
        growths->growthAmount() = stats->_naniteGrowthAmount();
    if (auto* scan = il2::get_component<::game::Scannable>(root_)) {
        sosig->scannable() = scan;
        scan->scannableDef() = profile->scannable();
    }
    if (picture()) return;
    // What SosigLink.Start does: the material of the body, for bullets and blades.
    for (const Part& p : part_) p.link->UpdateLinkMaterial();
}

void Clone::effects() {
    ::game::SosigDamageRenderer* paint = paint_.live();
    if (paint) guard(g_effects, "wounds of a figure", [&] { paint->UpdateSettings(); });
    if ((picture() && !spec_.own) || !body_.live()) return;
    guard(g_effects, "blood of a figure", [&] {
        body_->UpdateSettings();
        // For who wants to see no gore it is confetti, and that begins by itself. In the game the living body stops it at once.
        ::game::ParticleSystem* effect = body_->bleedFX();
        if (!il2::alive(effect)) return;
        if (!COOP_MUT("confetti_for_everybody")) effect->Stop();
        if (spec_.own) set_layer(effect->get_gameObject(), layer());
    });
}

void let_go_of_blades(::game::SosigLink* link) {
    auto* cuts = link->cutStates().get();
    if (!cuts || COOP_MUT("blades_stay_in_who_goes")) return;
    for (const auto [cut, state] : *cuts) {
        if (auto* struck = cut->cuttables().get())
            for (auto& one : *struck) one = nullptr;  // whoever is not in here is not told
        if (::game::MeleeBlade* blade = cut->blade(); il2::alive(blade)) blade->EndCut(cut);
    }
}

/// A pack of his is a body of its own, and what is in it knows no link.
void let_go_of_blades(::game::SosigWearable* worn) {
    auto* pack = il2::get_component<::game::VirtualRigidbody>(worn);
    if (!pack || !pack->jointedBodies() || COOP_MUT("blades_stay_in_who_goes")) return;
    std::vector<::game::MeleeBlade*> blades;
    for (::game::VirtualRigidbody* other : *pack->jointedBodies())
        if (il2::alive(other))
            for (::game::MeleeBlade* one : *il2::get_components<::game::MeleeBlade>(other, il2::kChildren)) blades.push_back(one);
    for (::game::MeleeBlade* blade : blades)
        for (i32 i = blade->cutting() ? blade->cutting()->size() : 0; i > 0 && i <= blade->cutting()->size(); i--)
            if (::game::MeleeBlade_Cut* cut = (*blade->cutting())[i - 1]; cut->cuttingBody().get() == pack) blade->EndCut(cut);
}

void Clone::remove() noexcept {
    try_to("take the blades out of a figure", [&] {
        for (const Part& p : part_)
            if (::game::SosigLink* link = p.link.live()) let_go_of_blades(link);
    });
    try_to("remove a figure", [&] {
        // Out of the way at once: Destroy waits for the end of the frame.
        for (const Part& p : part_)
            if (::game::GameObject* o = p.object.live()) il2::fast::set_active(o, false), il2::destroy(o);
        if (::game::GameObject* o = root_.live()) il2::fast::set_active(o, false), il2::destroy(o);
    });
    // They are dead at the end of the frame, and nobody shall use them until then.
    root_.reset();
    root_transform_.reset();
    sosig_.reset();
    body_.reset();
    paint_.reset();
    part_ = {};
}

bool Clone::gone() const {
    if (next_ == Step::Copy) return false;
    if (!root_.live()) return true;
    if (next_ <= Step::Quiet) return false;
    for (const Part& p : part_)
        if (!p.object.live()) return true;
    return false;
}

// ---- what is seen of it and what can touch it

int Clone::layer() const {
    if (spec_.own) return kLayerOfMyEyes;
    return spec_.role == Role::Player ? kLayerOfPlayers : 0;
}

void Clone::add(::game::GameObject* object) {
    for (::game::Renderer* r : *il2::get_components<::game::Renderer>(object, kAll)) {
        if (!r->get_enabled()) continue;
        r->set_enabled(shown_);
        drawn_.emplace_back(r);
    }
    for (::game::Collider* c : *il2::get_components<::game::Collider>(object, kAll)) {
        if (!c->get_enabled() || c->get_isTrigger()) continue;
        c->set_enabled(shown_ && !picture());
        solid_.emplace_back(c);
        if (fallen_) pass_players(c);
    }
    for (::game::SosigSkinner* k : *il2::get_components<::game::SosigSkinner>(object, kAll)) skins_.emplace_back(k);
}

void Clone::refresh() {
    std::erase_if(drawn_, [](const auto& r) { return !r.live(); });
    std::erase_if(solid_, [](const auto& c) { return !c.live(); });
    std::erase_if(skins_, [](const auto& k) { return !k.live(); });
}

/// Whoever walks over a corpse would push it before him with his picture.
void Clone::pass_players(::game::Collider* c) {
    if (!COOP_MUT("corpses_are_pushed_about")) guard(g_limp, "a corpse", [&] { let_players_pass(c, Passes::Limp, true); });
}

void Clone::touchable(bool on) {
    for (const auto& c : solid_)
        if (c.live()) c->set_enabled((on || COOP_MUT("hidden_but_there")) && lets_touch_ && !picture());
}

void Clone::let_touch(bool on) {
    if (std::exchange(lets_touch_, on) != on) touchable(shown_);
}

void Clone::show(bool on) {
    if (on == shown_ || !built() || gone()) return;
    shown_ = on;
    for (const auto& r : drawn_)
        if (r.live()) r->set_enabled(on);
    touchable(on);
    for (const auto& k : skins_)
        if (k.live()) k->set_enabled(on);
    if (picture()) return;
    if (auto* shadow = il2::get_component_in_children<::game::SimpleBlobShadow>(root_, true)) {
        shadow->set_enabled(on);
        if (::game::Renderer* r = shadow->shadow(); !on && il2::alive(r)) r->set_enabled(false);
    }
    // Behind a wall it is not drawn, like every sosig.
    if (auto* rooms = il2::get_component<::game::PROccludable>(root_)) {
        rooms->set_enabled(on);
        if (!on) rooms->RestoreRendererStates();
    }
    if (::game::Scannable* scan = sosig_.live() ? sosig_->scannable().get() : nullptr; il2::alive(scan))
        scan->set_enabled(on && spec_.role == Role::Enemy && state_ != State::Dead);
}

void Clone::set_state(State state) {
    ::game::SosigBody* body = body_.live();
    if (!body || state == state_) return;
    state_ = state;
    // The field, not SetBodyState: that one goes for joints which SosigLink.Start has not seen.
    body->BodyState_backing() = state == State::Dead ? ::game::SosigBody_EBodyState::Dead
                                : state == State::Down ? ::game::SosigBody_EBodyState::Ballistic
                                                       : ::game::SosigBody_EBodyState::InControl;
    if (auto* shadow = il2::get_component_in_children<::game::SimpleBlobShadow>(root_, true)) shadow->EnableShadow_backing() = state == State::InControl;
    if (::game::Scannable* scan = sosig_.live() ? sosig_->scannable().get() : nullptr; il2::alive(scan) && state == State::Dead) scan->set_enabled(false);
}

// ---- pose

void Clone::place(const Links& links, bool late) {
    if (fallen_ || !built() || gone()) return;
    for (const Pose& p : links)
        if (!finite(p)) return;
    const Links before = moved_.to(links, il2::fast::realtime());

    il2::fast::set_pose(root_transform_, {links[kLowerLegs].p, Quat{}});
    for (size_t i = 0; i < kLinks; i++) {
        Part& part = part_[i];
        if (part.burst) continue;
        // A blade in it is joined to it. If the link were simply somewhere else, the blade would stay behind: this one has
        // to travel, and arrives with the physics step of this frame.
        if (part.link->cutStates()->size() > 0 && !COOP_MUT("blades_stay_behind")) {
            il2::fast::move_to(part.body, links[i]);
            part.behind = distance(il2::fast::position(part.transform), before[i].p) < 0.3f ? 0 : u8(std::min(part.behind + 1, 255));
            if (part.behind == 24) COOP_WARN("puppet: link %zu is not taken along while a blade is in it", i);
        } else {
            il2::fast::set_pose(part.transform, links[i]);
        }
    }
    if (!late || !shown_) return;
    // The game computes the bones once per frame.
    ::game::SosigSkeleton* bones = body_->skeleton();
    if (!il2::alive(bones)) return;
    bones->frameMatricesFrame() = -1;
    for (const auto& k : skins_)
        if (k.live()) k->ApplySkinning();
}

Links Clone::links() const {
    Links now = moved_.links();
    for (size_t i = 0; i < kLinks; i++)
        if (::game::Transform* t = part_[i].transform.live()) now[i] = il2::fast::pose(t);
    return now;
}

void Clone::tick() {
    if (!fallen_ || gone()) return;
    // The picture is computed from here, and the rooms are asked where this is.
    for (const int i : {kTorso, kUpperLegs, kHead, kLowerLegs}) {
        if (part_[size_t(i)].burst) continue;
        il2::fast::set_position(root_transform_, il2::fast::position(part_[size_t(i)].transform));
        break;
    }
    const Links now = links();
    for (int i = 1; i < kLinks && !torn_; i++) {
        const float gap = holds(i) ? distance(lower_joint(now[size_t(i)]), upper_joint(now[size_t(i - 1)])) : 0;
        if (gap < 0.3f) continue;
        torn_ = true;
        COOP_WARN("puppet: a fallen body is torn: link %d is %.1f m away from the one below it", i, double(gap));
    }
}

void Clone::fall(const Motions& motions, const Joints& open) {
    if (fallen_ || !built() || gone()) return;
    fallen_ = true;
    const bool nobody_could_touch_it = picture();
    spec_.role = Role::Corpse;
    spec_.entity = rep::kNoEntity;
    spec_.own = false;
    set_layer(root_, layer());
    for (const Part& p : part_) set_layer(p.object, layer());
    set_state(State::Dead);
    // The joints look at where the physics has the links, not at where they are drawn.
    ::game::Physics::SyncTransforms();
    for (int i = 1; i < kLinks; i++)
        if (holds(i)) loosen_joint(i, open[size_t(i - 1)]);
    for (size_t i = 0; i < kLinks; i++) {
        if (part_[i].burst) continue;
        ::game::SosigLink* link = part_[i].link;
        link->virtualRigidbody()->set_IsKinematic(false);
        ::game::Rigidbody* body = part_[i].body;
        // The setter above does nothing when its own flag says so already.
        il2::fast::set_kinematic(body, false);
        body->set_useGravity(true);
        body->set_interpolation(::game::RigidbodyInterpolation::Interpolate);
        il2::fast::set_velocity(body, finite(motions[i].velocity) ? motions[i].velocity : Vec3{});
        il2::fast::set_angular_velocity(body, finite(motions[i].spin) ? motions[i].spin : Vec3{});
        body->WakeUp();
        // It can be carried.
        if (auto* thrown = il2::get_component<::game::Throwable>(link)) thrown->set_enabled(true);
    }
    for (const auto& c : solid_)
        if (c.live()) pass_players(c);
    let_hands_grip(true);
    if (nobody_could_touch_it) {
        for (const Part& p : part_) p.link->UpdateLinkMaterial();
        effects();
    }
    touchable(shown_);
}

// ---- hands

void Clone::let_hands_grip(bool on) {
    for (const Part& p : part_) {
        ::game::SosigLink* link = p.link.live();
        ::game::Interactable* handle = link && !p.burst ? link->get_Interactable() : nullptr;
        if (!handle) continue;
        handle->grabAllowed() = on;
        handle->set_enabled(on);
        // Only his own. A pack hangs below him too, and can be taken off one who stands.
        if (!handle->grabPoints()) continue;
        for (::game::GrabPoint* g : *handle->grabPoints())
            if (il2::alive(g)) g->set_enabled(on);
    }
}

/// InteractionHand.TargetItemPosition answers with where the link belongs as it is turned now: taken apart, what does not depend on that.
int Clone::link_in_hand(::game::InteractionHand* hand, Hold& how) {
    ::game::Interactable* held = il2::alive(hand) ? hand->HoldingInteractable_backing().get() : nullptr;
    if (!il2::alive(held)) return -1;
    for (int i = 0; i < kLinks; i++) {
        ::game::SosigLink* link = part_[size_t(i)].link.live();
        if (!link || part_[size_t(i)].burst || link->get_Interactable() != held) continue;
        // Throwable.HoldingPhysicsStart has switched its smoothing on, and it would trail behind its place.
        if (!fallen_) part_[size_t(i)].body->set_interpolation(::game::RigidbodyInterpolation::None);
        const Pose there = il2::fast::pose(part_[size_t(i)].transform);
        ::game::GrabPoint* point = hand->grabInfo().grabPoint;
        how.at = {};
        if (il2::alive(point)) how.at = inverse(there).point(hand->InteractableGrabPosition(held, point)) * std::clamp(hand->grabInfo().easeIn, 0.0f, 1.0f);
        how.hand = hand->TargetItemPosition(true) + there.q * how.at;
        how.turn = hand->TargetItemRotation(true);
        return finite(how.hand) && finite(how.at) && finite(how.turn) && length(how.at) < 1 ? i : -1;
    }
    return -1;
}

// ---- joints

bool Clone::holds(int i) const { return !part_[size_t(i)].cut && !part_[size_t(i)].burst && !part_[size_t(i - 1)].burst; }

void Clone::loosen_joint(int i, float open) {
    ::game::SosigLink* link = part_[size_t(i)].link;
    ::game::VirtualJoint* joint = link->joint();
    auto* real = il2::alive(joint) ? il2::try_cast<::game::ConfigurableJoint>(joint->Joint_backing()) : nullptr;
    if (!il2::alive(real)) return;
    // A body that was posed is twisted, and this joint is stiff against that: it would snap. Joined anew, it is at rest
    // as it is now.
    ::game::Rigidbody* below = part_[size_t(i - 1)].body;
    real->set_connectedBody(nullptr);
    real->set_connectedBody(below);
    // The prefab says where the end of this link belongs on the one below it.
    if (open != 0 && !COOP_MUT("the_dead_are_all_alike")) real->set_connectedAnchor({0, kHalfLink + open, 0});
    // SosigBody.LoosenJoints; its second half needs what SosigLink.Start has remembered.
    link->SetJointLimit(kDeadLimit);
    ::game::JointDrive drive = real->get_slerpDrive();
    if (!COOP_MUT("the_dead_are_stiff")) drive.set_positionSpring(0);
    drive.set_positionDamper(0);
    real->set_slerpDrive(drive);
}

void Clone::open_joint(int i) {
    ::game::SosigLink* link = part_[size_t(i)].link.live();
    ::game::VirtualJoint* joint = link ? link->joint().get() : nullptr;
    // Switching the VirtualJoint off would do nothing: it was never on.
    if (il2::alive(joint) && il2::alive(joint->Joint_backing().get())) il2::destroy_now(joint->Joint_backing().get());
}

void Clone::meshes() {
    if (il2::Action<>* changed = body_->OnLinkConnectionsChanged()) changed->Invoke();
}

void Clone::burst(int i, float force, bool silent) {
    if (!built() || gone() || i < 0 || i >= kLinks || part_[size_t(i)].burst) return;
    Part& part = part_[size_t(i)];
    const Pose at = il2::fast::pose(part.transform);
    if (fallen_) guard(g_effects, "the body jerks", [&] {
        const Allowed ours;
        body_->PainShudder(::game::Random::Range(0.5f, 1.0f), il2::Nullable<i32>(i));
    });
    part.burst = true;
    if (i > 0) part.cut = true;
    // As SosigBody.ExplodeLink and SosigLink.Explode, without the death of the body and what the enemies feel about it.
    if (i > 0) open_joint(i);
    if (i + 1 < kLinks) {
        if (!COOP_MUT("it_hangs_on_nothing")) open_joint(i + 1);
        part_[size_t(i + 1)].link->IsJointBroken_backing() = true;
    }
    part.link->IsExploded_backing() = true;
    if (i > 0) part.link->IsJointSevered_backing() = true;
    il2::fast::set_active(part.object, false);
    meshes();
    if (silent || !shown_) return;
    if (i > 0) splash_joint(i, lower_joint(at));
    splash_link(i, force);
}

void Clone::cut(int i, bool silent) {
    if (!built() || gone() || i <= 0 || i >= kLinks || part_[size_t(i)].cut) return;
    Part& part = part_[size_t(i)];
    part.cut = true;
    open_joint(i);
    part.link->IsJointSevered_backing() = true;
    meshes();
    if (fallen_ && !part.burst) part.body->WakeUp();
    if (silent || !shown_) return;
    splash_joint(i, lower_joint(il2::fast::pose(part.transform)));
    guard(g_effects, "sound of a cut", [&] {
        const sound::Quiet everybody_has_it;
        auto* audio = standing<::game::Audio>();
        const float now = ::game::Time::get_timeSinceLevelLoad();
        float& last = sosig_->soundState().lastSeverSoundTime;
        if (!audio || now <= last + 1) return;
        last = now;
        audio->PlaySound(body_->severSound(), part.transform.get());
    });
}

void Clone::splash_joint(int i, const Vec3& at) {
    guard(g_effects, "splash of a joint", [&] {
        ::game::SosigVFX* effects = body_->get_VFX();
        if (il2::alive(effects)) splash(effects->get_Sever(), at, il2::fast::rotation(part_[size_t(i)].transform));
    });
}

void Clone::splash_link(int i, float force) {
    guard(g_effects, "splash of a link", [&] {
        const Pose at = il2::fast::pose(part_[size_t(i)].transform);
        ::game::SosigVFX* effects = body_->get_VFX();
        if (il2::alive(effects)) splash(effects->get_Gib(), at.p, at.q);

        const sound::Quiet everybody_has_it;
        auto* audio = standing<::game::Audio>();
        const float now = ::game::Time::get_timeSinceLevelLoad();
        float& last = sosig_->soundState().lastExplodeSoundTime;
        if (!audio || now <= last + 0.5f) return;
        last = now;
        auto* how = ::game::SoundParams::New();
        how->Transform() = part_[size_t(i)].transform.get();
        auto* more = il2::new_array<il2::ValueTuple<il2::String*, float>>(1);
        (*more)[0] = {il2::new_string("Intensity"), clamp01(force)};
        how->ExtraParameters() = more;
        audio->PlaySound(body_->explodeSound(), how);
    });
}

// ---- objects

::game::GameObject* Clone::root() const { return root_.live(); }
::game::SosigBody* Clone::body() const { return body_.live(); }
::game::SosigDamageRenderer* Clone::paint() const { return paint_.live(); }
::game::SosigLink* Clone::link(int i) const { return part_[size_t(i)].link.live(); }
::game::Transform* Clone::transform(int i) const { return part_[size_t(i)].transform.live(); }

::game::SosigNaniteGrowths* Clone::growths() const {
    return root_.live() ? il2::get_component<::game::SosigNaniteGrowths>(root_) : nullptr;
}

}  // namespace coop::puppet::glue
