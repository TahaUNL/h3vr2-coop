// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/FMODUnity/EventReference.hpp"
#include "gen/Footlong.Content.System/InternalReference.hpp"
#include "gen/Footlong/Audio.hpp"
#include "gen/Footlong/FacilitySpawnRoom.hpp"
#include "gen/Footlong/IPlayingSound.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/Scannable.hpp"
#include "gen/Footlong/SosigExtruder.hpp"
#include "gen/Footlong/SosigExtruder_PlayerExtrudeState.hpp"
#include "gen/Footlong/SosigExtruder_SosigExtrudeState.hpp"
#include "gen/Footlong/SosigExtruder_SosigOrder.hpp"
#include "gen/Footlong/SosigGrinder.hpp"
#include "gen/Footlong/SosigGrinder_PlayerGrindState.hpp"
#include "gen/Footlong/SosigGrinder_SosigGrindState.hpp"
#include "gen/Footlong/SoundParams.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.ParticleSystemModule/ParticleSystem.hpp"
#include "gen/UnityEngine.ParticleSystemModule/ParticleSystemStopBehavior.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/mscorlib/Queue_1.hpp"
#include "il2/il2.hpp"

#include "game/scene/glue/machines.hpp"

#include <algorithm>
#include <cmath>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/content.hpp"
#include "game/scene/glue/watch.hpp"
#include "game/scene/shows.hpp"
#include "game/sound/sound.hpp"

namespace coop::scene::glue {

namespace fast = il2::fast;
using ::game::GameObject;
using ::game::SosigExtruder;
using ::game::SosigGrinder;
using ::game::Transform;

namespace {

/// The room, and one more that has the same set in case a later game changes the first.
struct Source {
    const char *guid, *name;
};
constexpr Source kSources[] = {{"a5900d65a6c73e84c9e777c719f430a5", "Room_StorageA_Decorated2"}, {"19a1e20e324b070488a2cd3957b35453", "Room_StorageA_Decorated1"}};

constexpr float kSameTube = 0.05f;
constexpr float kBesideTube = 0.5f, kBelowTube = 3.5f;  // whoever hangs in one is in its middle, or stands on the floor 2.5 m below, give or take a step
constexpr float kFurthestTube = 8;                      // of ours from that of the scene
constexpr double kGone = 4;  // seconds after it has risen: my grinder has done what it was there for

Pose upright(const Pose& p) { return {p.p, yaw_towards(p.q * Vec3{0, 0, 1})}; }

void play(::game::EventReference& event, Vec3 at, il2::Handle<::game::IPlayingSound>* keep = nullptr) {
    ::game::Audio* audio = ::game::Audio::_instance();
    if (!il2::alive(audio) || event.get_IsNull()) return;
    ::game::IPlayingSound* sound = audio->PlaySound(event, at);
    if (keep) *keep = sound;
}

void spray(::game::ParticleSystem* particles) {
    if (il2::alive(particles)) particles->Play(true);
}

}  // namespace

// ---- where they come from

void Machines::frame(double now, bool wanted) {
    now_ = now;
    load(wanted);
    if (!mine_.stands) return;
    lift(mine_, -Show::kDepth * std::max(0.0f, float(1 - (now - mine_since_) / Show::kRise)));
    if (now - mine_since_ > kGone && !grinding()) take_away(mine_);
}

void Machines::load(bool wanted) {
    if (ready() || source_ >= int(std::size(kSources))) return;
    using State = content::Loading::State;
    if (room_.state() == State::None) {
        if (!wanted || !content::ready()) return;
        auto* what = reinterpret_cast<::game::InternalReference*>(il2::allocate(::game::InternalReference::il2_class));
        what->_assetGuid() = il2::new_string(kSources[source_].guid);
        what->_subAssetName() = il2::new_string(kSources[source_].name);
        what->_subAssetType() = il2::new_string("UnityEngine.GameObject");
        room_ = content::Loading(what);
    }
    if (room_.step(); room_.busy()) return;
    if (auto* room = il2::try_cast<GameObject>(room_.get())) {
        Transform *tube = room->get_transform()->Find("ExtruderBase"), *grinder = tube ? tube->Find("ExtruderGrinder") : nullptr;
        if (grinder && il2::get_component<SosigExtruder>(tube) && il2::get_component<SosigGrinder>(grinder)) {
            tube_model_ = tube->get_gameObject();
            grinder_model_ = grinder->get_gameObject();
            COOP_INFO("scene: tubes and grinders are there (%s)", kSources[source_].name);
            return;
        }
    }
    COOP_WARN("scene: no tube and no grinder in %s", kSources[source_].name);
    room_ = {};
    if (++source_ == int(std::size(kSources))) COOP_ERROR("scene: without tubes and grinders of our own: everybody uses the scene's, and the view goes black instead");
}

bool Machines::give_models_back() {
    if (room_.busy()) room_.step();
    if (room_.busy()) return false;
    tube_model_.reset();
    grinder_model_.reset();
    room_ = {};
    return true;
}

void Machines::new_scene() {
    bench_.reset();
    stock_.reset();
    looked_for_stock_ = false;
    used_tube_.reset();
    used_grinder_.reset();
    tubes_ = {};
    mine_ = {};
    theirs_ = {};
    for (Birth& b : births_) over(b);  // FMOD would go on with its sound in the next scene
}

void Machines::alone() {
    for (Tube& tube : tubes_)
        if (tube.machine.get() != used_tube_.get()) remove(tube);
    for (int peer = 0; peer < int(theirs_.size()); peer++) hide(peer);
}

/// It sleeps: none of its scripts has run.
GameObject* Machines::copy(GameObject* model) {
    if (!bench_.live()) {
        bench_ = GameObject::New("coop machines");
        fast::set_active(bench_, false);
    }
    GameObject* object = il2::instantiate(model, bench_->get_transform());
    // Who has scanned a tube somewhere has scanned it; one of ours is nothing new.
    for (::game::Scannable* s : *il2::get_components<::game::Scannable>(object, il2::kChildren | il2::kInactiveToo)) il2::destroy_now(s);
    return object;
}

// ---- tubes

bool Machines::ours(SosigExtruder* tube) const {
    return std::any_of(tubes_.begin(), tubes_.end(), [&](const Tube& t) { return t.machine && t.machine.get() == tube; });
}

void Machines::stock_wants(SosigExtruder* tube) {
    if (!ours(tube)) stock_ = tube;
}

/// Only when the game has put him into the scene without us: the mod was switched on later.
SosigExtruder* Machines::stock() {
    if (SosigExtruder* known = stock_.live()) return known;
    if (looked_for_stock_ || Watch::level() == LevelState::Building) return nullptr;
    looked_for_stock_ = true;
    if (facility()) {
        for (::game::FacilitySpawnRoom* room : *il2::find_objects<::game::FacilitySpawnRoom>())
            if (il2::alive(room->extruder().get())) stock_ = room->extruder().get();
        return stock_.live();
    }
    auto* all = SosigExtruder::All().get();
    ::game::Player* player = rig();
    if (all == nullptr || player == nullptr) return nullptr;
    const Vec3 here = fast::position(player->get_transform());
    float best = 1e9f;
    for (SosigExtruder* tube : *all) {
        if (!il2::alive(tube) || ours(tube)) continue;
        const float away = tube->isDefaultExtruder() ? 0 : 1 + distance(fast::position(tube->get_transform()), here);
        if (away >= best) continue;
        best = away;
        stock_ = tube;
    }
    return stock_.live();
}

SosigExtruder* Machines::find_tube(const Pose& exit) {
    for (Tube& tube : tubes_)
        if (SosigExtruder* machine = tube.machine.live(); machine && distance(tube.exit.p, exit.p) < kSameTube) return machine;
    return nullptr;
}

SosigExtruder* Machines::tube_at(const Pose& exit) {
    if (SosigExtruder* there = find_tube(exit)) return there;
    const auto free = std::find_if(tubes_.begin(), tubes_.end(), [](const Tube& t) { return !t.machine.live(); });
    if (!tube_model_.live() || free == tubes_.end()) return nullptr;
    GameObject* object = copy(tube_model_);
    Transform* root = object->get_transform();
    if (Transform* grinder = root->Find("ExtruderGrinder")) il2::destroy_now(grinder->get_gameObject());
    auto* machine = il2::get_component<SosigExtruder>(object);
    machine->isDefaultExtruder() = false;
    machine->spawnSosigOnSecurityAlert() = false;  // an alarm would let enemies out of it
    const Pose exit_in_it = relative(fast::pose(root), fast::pose(machine->extruderPosition()));
    fast::set_pose(root, upright(exit) * inverse(exit_in_it));
    object->set_name("coop tube");
    fast::set_parent(root, nullptr, true);  // it wakes up here
    free->machine = machine;
    free->exit = exit;
    return machine;
}

void Machines::remove(Tube& tube) {
    if (SosigExtruder* machine = tube.machine.live()) il2::destroy(machine->get_gameObject());
    tube = {};
}

void Machines::keep_tubes(const run::Places& places) {
    for (Tube& tube : tubes_) {
        if (!tube.machine || tube.machine.get() == used_tube_.get()) continue;
        const bool wanted = std::any_of(places.begin(), places.end(), [&](const run::Place& p) { return !p.shared && distance(p.exit.p, tube.exit.p) < kSameTube; });
        if (!wanted) remove(tube);
    }
    for (const run::Place& place : places)
        if (!place.shared && !find_tube(place.exit)) {
            tube_at(place.exit);
            return;
        }
}

void Machines::used(SosigExtruder* tube) {
    used_tube_ = tube;
    take_away(mine_);
}

bool Machines::in_tube() const {
    SosigExtruder* tube = used_tube_.live();
    return tube && tube->playerState().active;
}

std::optional<float> Machines::way_out() const {
    SosigExtruder* tube = used_tube_.live();
    if (tube == nullptr) return std::nullopt;
    const Vec3 ahead = exit_of(tube).q * Vec3{0, 0, 1};
    return std::atan2(ahead.x, ahead.z);
}

bool Machines::enemy_in_stock() {
    SosigExtruder* tube = stock();
    return tube && (tube->sosigState().active || (COOP_MUT("lets_all_enemies_go_first") && tube->sosigQueue()->_size() > 0));
}

bool Machines::keep_waiting(SosigExtruder* tube, const ::game::SosigExtruder_SosigOrder& order) {
    auto* queue = tube == stock() && !COOP_MUT("enemies_push_in") ? tube->sosigQueue().get() : nullptr;
    if (queue) queue->Enqueue(order);
    return queue != nullptr;
}

Pose Machines::exit_of(SosigExtruder* tube) { return fast::pose(tube->extruderPosition()); }

namespace {
/// Of all that work here, the one that has this point nearest below its opening.
SosigExtruder* tube_above(Vec3 at) {
    SosigExtruder* best = nullptr;
    float nearest = kBesideTube;
    if (auto* all = SosigExtruder::All().get())
        for (SosigExtruder* tube : *all) {
            if (!il2::alive(tube)) continue;
            const Vec3 to = Machines::exit_of(tube).p - at;
            const float beside = length(Vec3{to.x, 0, to.z});
            if (to.y < -kSameTube || to.y > kBelowTube || beside >= nearest) continue;
            nearest = beside;
            best = tube;
        }
    return best;
}
}  // namespace

std::optional<Pose> Machines::exit_over(Vec3 feet) {
    SosigExtruder* tube = tube_above(feet);
    return tube ? std::optional(exit_of(tube)) : std::nullopt;
}

std::optional<Pose> Machines::scenes_own_beside(Vec3 exit) const {
    std::optional<Pose> best;
    float nearest = kFurthestTube;
    if (auto* all = SosigExtruder::All().get())
        for (SosigExtruder* tube : *all) {
            if (!il2::alive(tube) || ours(tube)) continue;
            const Pose at = exit_of(tube);
            if (const float away = distance(at.p, exit); away < nearest) nearest = away, best = at;
        }
    return best;
}

// ---- grinders

bool Machines::stand(Grinder& g, const Pose& feet, float height) {
    if (!g.object.live()) {
        if (!grinder_model_.live()) return false;
        g = {};
        GameObject* object = copy(grinder_model_);
        // It comes up in the middle of things that lie around, and he goes down through it.
        for (::game::Collider* c : *il2::get_components<::game::Collider>(object, il2::kChildren | il2::kInactiveToo)) c->set_enabled(false);
        object->set_name("coop grinder");
        g.object = object;
        g.machine = il2::get_component<SosigGrinder>(object);
    }
    Transform* root = g.object->get_transform();
    fast::set_pose(root, upright(feet));
    lift(g, height);
    if (fast::parent(root)) fast::set_parent(root, nullptr, true);
    fast::set_active(g.object, true);
    g.stands = true;
    return true;
}

/// All its parts and not the whole: the game pulls my player to where the whole stands.
void Machines::lift(Grinder& g, float height) {
    const float by = height - g.height;
    if (std::fabs(by) < 1e-4f || !g.object.live()) return;
    g.height = height;
    Transform* root = g.object->get_transform();
    for (int i = fast::child_count(root); i-- > 0;) {
        Transform* part = fast::child(root, i);
        fast::set_local_position(part, fast::local_position(part) + Vec3{0, by, 0});
    }
}

void Machines::take_away(Grinder& g) {
    if (!g.stands) return;
    fall_silent(g.sound);
    g.stands = g.howls = false;
    if (GameObject* object = g.object.live()) fast::set_active(object, false);
}

SosigGrinder* Machines::grinder_for(const Pose& feet) {
    if (auto* all = SosigGrinder::All().get())
        for (SosigGrinder* g : *all) {
            if (!il2::alive(g) || g == mine_.machine.get() || g->_locked() || g->sosigState().active) continue;
            const Vec3 to = fast::position(g->get_transform()) - feet.p;
            const bool one_of_ours = std::any_of(theirs_.begin(), theirs_.end(), [&](const Grinder& t) { return t.machine.get() == g; });
            if (!one_of_ours && std::fabs(to.y) < 0.5f && length(Vec3{to.x, 0, to.z}) < g->radius()) return g;
        }
    if (!stand(mine_, feet, -Show::kDepth)) return nullptr;
    mine_since_ = now_;
    return mine_.machine.live();
}

void Machines::used(SosigGrinder* grinder) { used_grinder_ = grinder; }

bool Machines::grinding() const {
    SosigGrinder* g = used_grinder_.live();
    return g && g->playerState().active;
}

// ---- the others

void Machines::howl(Grinder& g) {
    SosigGrinder* machine = g.machine.live();
    if (machine == nullptr) return;
    machine->bladesThrottle() = 1;  // it turns them by itself, and lets them run down
    if (std::exchange(g.howls, true)) return;
    play(machine->grindSoundLoop(), fast::position(machine->get_transform()), &g.sound);
    spray(machine->playerGrindVFX());
}

void Machines::fall_silent(il2::Handle<::game::IPlayingSound>& loop) {
    if (!loop) return;
    loop->SetParameterByName("OnOff", 1);  // the end of the loop, as the game asks for it
    loop.reset();
}

void Machines::show(int peer, Show& show, const Pose& feet) {
    Grinder& g = theirs_[size_t(peer)];
    if (show.grinder()) {
        if (g.stands || stand(g, feet, show.grinder_height())) {
            lift(g, show.grinder_height());
            if (show.grinds()) howl(g);
            else fall_silent(g.sound);
        }
    } else {
        take_away(g);
    }
    Birth& birth = births_[size_t(peer)];
    const bool begins = show.take_tube();
    if (begins || !show.birth()) over(birth);
    if (!begins) return;
    // As SosigExtruder.StartExtrudingSosig does it for an enemy.
    SosigExtruder* tube = COOP_MUT("always_the_scenes_tube") ? stock() : tube_above(show.birth()->exit.p);
    if (tube == nullptr) return;
    birth.tube = tube;
    spray(tube->sosigExtrudeVFX());
    ::game::Audio* audio = ::game::Audio::_instance();
    if (!il2::alive(audio)) return;
    auto* how = ::game::SoundParams::New();
    how->WorldPos() = show.birth()->exit.p;
    how->OccludeFromPlayer() = true;
    const sound::Quiet every_machine_has_it;
    birth.sound = audio->PlaySound(tube->extrudeSoundLoop(), how);
}

void Machines::over(Birth& birth) {
    if (!birth.tube || COOP_MUT("his_tube_works_on")) return;
    SosigExtruder* tube = birth.tube.live();
    ::game::ParticleSystem* particles = tube ? tube->sosigExtrudeVFX().get() : nullptr;
    if (il2::alive(particles)) particles->Stop(true, ::game::ParticleSystemStopBehavior::StopEmitting);
    fall_silent(birth.sound);
    birth.tube.reset();
}

void Machines::hide(int peer) {
    take_away(theirs_[size_t(peer)]);
    over(births_[size_t(peer)]);
}

}  // namespace coop::scene::glue
