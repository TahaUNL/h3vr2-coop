#include "gen/Footlong.Content.Definitions/AudioProfileObject.hpp"
#include "gen/Footlong.Content.Definitions/AudioProfileObject_ImpactEvent.hpp"
#include "gen/Footlong.Content.Definitions/AudioStrength.hpp"
#include "gen/Footlong.Content.System/ExternalReference_1.hpp"
#include "gen/Footlong/ObjectImpacts.hpp"
#include "gen/Footlong/Round.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Mesh.hpp"
#include "gen/UnityEngine.CoreModule/MeshFilter.hpp"
#include "gen/UnityEngine.CoreModule/MeshRenderer.hpp"
#include "gen/UnityEngine.CoreModule/ShadowCastingMode.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Physics.hpp"
#include "gen/UnityEngine.PhysicsModule/QueryTriggerInteraction.hpp"
#include "gen/UnityEngine.PhysicsModule/RaycastHit.hpp"
#include "il2/il2.hpp"

#include "game/ghost/glue/flying.hpp"

#include <algorithm>
#include <utility>

#include "base/log.hpp"
#include "game/content/loader.hpp"
#include "game/ghost/glue/model.hpp"
#include "game/local_player.hpp"

namespace coop::ghost::glue {

namespace {
namespace g = ::game;

constexpr size_t kMost = 64;          // three friends who fire at once have fifty of them in the air
constexpr double kLives = 20;         // seconds, as in the game (Round.Update)
constexpr float kGravity = 5;         // the game's
constexpr float kHalfCase = 0.005f;   // metres
constexpr float kDeepest = 6;
constexpr int kGround = 1 << 0 | 1 << 3;  // floors are on layer 3, some tables and slabs on layer 0

/// Between -1 and 1, another one for every case.
float chance(u32 number, u32 which) { return float(i32((number * 2654435761u) ^ (which * 0x9E3779B9u * (number | 1))) % 1000) / 1000.0f; }
}  // namespace

void FlyingCases::throw_out(content::Index round, const Pose& from, Vec3 velocity, double now) {
    PrefabRef prefab = content::prefabs().get(round);
    const Template* t = prefab.ready() ? prefab.describe() : nullptr;
    const Model* model = content::loader().model(t);
    if (!model || !finite(from) || !finite(velocity)) return;
    if (flying_.size() >= kMost) {
        // The oldest of those that lie there and have been heard. One in the air would be gone before anybody has heard it.
        const auto lies = std::find_if(flying_.begin(), flying_.end(), [](const Case& old) { return old.lies && old.bang == 0; });
        const auto gone = lies != flying_.end() ? lies : flying_.begin();
        il2::destroy(gone->object);
        flying_.erase(gone);
    }

    Case c;
    g::GameObject* object = g::GameObject::New("coop case");
    c.object = object;
    c.transform = object->get_transform();
    c.prefab = std::move(prefab);
    bool first = true;
    for (int part : model->look_of_round(true)) {
        const Source& source = model->source(part);
        g::GameObject* piece = first ? object : g::GameObject::New("coop case");
        if (!first) il2::fast::set_parent(piece->get_transform(), c.transform, false);
        first = false;
        il2::add_component<g::MeshFilter>(piece)->set_sharedMesh(source.mesh);
        auto* renderer = il2::add_component<g::MeshRenderer>(piece);
        renderer->set_sharedMaterial(source.renderer->get_sharedMaterial());
        renderer->set_shadowCastingMode(g::ShadowCastingMode::Off);
    }
    count_++;
    c.pose = from;
    c.velocity = velocity * (1 + 0.15f * chance(count_, 1)) + Vec3{chance(count_, 2), chance(count_, 3), chance(count_, 4)} * 0.3f;
    c.spin = Vec3{chance(count_, 5), chance(count_, 6), chance(count_, 7)} * 25;
    g::RaycastHit hit{};
    using Cast = g::Physics::M::Raycast_Vector3_Vector3_RaycastHit_ref_Single_Int32_QueryTriggerInteraction;
    const bool ground = il2::direct<Cast>(from.p, Vec3{0, -1, 0}, hit, kDeepest, kGround, g::QueryTriggerInteraction::Ignore);
    c.floor = from.p.y - (ground ? hit.m_Distance - kHalfCase : kDeepest);
    if (ground) c.ground = hit.get_collider();
    c.until = now + kLives;
    il2::fast::set_pose(c.transform, from);
    flying_.push_back(std::move(c));
}

/// What Throwable.PlayImpactSound does for the case of my own gun when it meets the ground.
void FlyingCases::clink(const Case& c) {
    g::GameObject* prefab = content::loader().prefab(c.prefab.ticket());
    auto* round = prefab ? il2::get_component<g::Round>(prefab) : nullptr;
    g::AudioProfileObject* profile = nullptr;
    if (!round || !round->_audioFired().TryGetAsset(profile) || !il2::alive(profile)) return;
    auto* events = profile->_impactEvents().get();
    g::AudioProfileObject_ImpactEvent* impact = events && events->size() > 0 ? (*events)[0] : nullptr;
    const local::Player& me = local::player();
    if (!impact || !me.there || distance(me.eyes.p, c.pose.p) > impact->_maxDistance()) return;
    const float speed = c.bang, least = impact->_minVelocity(), hard = (least + impact->_maxVelocity()) * impact->_strongIntensity();
    if (speed < least) return;
    const bool strong = speed >= hard;
    const float most = impact->_maxDistance();  // the game takes this distance for a speed here
    const float loud = strong ? 0.5f + (most > hard ? 0.5f * clamp01((speed - hard) / (most - hard)) : 0) : 0.5f * clamp01((speed - least) / (hard - least));
    g::ObjectImpacts::QueueObjectImpactSound(impact, loud, strong ? g::AudioStrength::Hard : g::AudioStrength::Light, {c.pose.p.x, c.floor, c.pose.p.z}, nullptr, c.ground.live());
}

void FlyingCases::frame(double now, float dt) {
    // One in a frame: the game takes one sound for each pair of bodies in a frame, and ours have none.
    if (const auto down = std::find_if(flying_.begin(), flying_.end(), [](const Case& c) { return c.bang > 0; }); down != flying_.end()) {
        try {
            clink(*down);
        } catch (const std::exception& e) {
            if (count_silent_++ == 0) COOP_WARN("ghost: a case falls without a sound: %s", e.what());
        }
        down->bang = 0;
    }
    for (Case& c : flying_) {
        if (c.lies || now > c.until || !c.transform.live()) continue;
        c.velocity.y -= kGravity * dt;
        c.pose.p += c.velocity * dt;
        const float turn = length(c.spin) * dt;
        if (turn > 0) c.pose.q = normalized(axis_angle(normalized(c.spin), turn) * c.pose.q);
        if (c.pose.p.y < c.floor) {
            c.pose.p.y = c.floor;
            if (!std::exchange(c.heard, true) && c.ground.live()) c.bang = length(c.velocity);
            // One or two small jumps, then it lies on its side.
            c.velocity = {c.velocity.x * 0.4f, -0.35f * c.velocity.y, c.velocity.z * 0.4f};
            c.spin *= 0.5f;
            if (c.velocity.y < 0.25f) {
                c.lies = true;
                const Vec3 along = c.pose.q * Vec3{0, 0, 1};
                c.pose.q = yaw_towards({along.x, 0, along.z + 1e-4f});
            }
        }
        il2::fast::set_pose(c.transform, c.pose);
    }
    std::erase_if(flying_, [&](Case& c) {
        if (now <= c.until && c.transform.live()) return false;
        il2::destroy(c.object);
        return true;
    });
}

void FlyingCases::clear() {
    for (Case& c : flying_) il2::destroy(c.object);
    flying_.clear();
}

}  // namespace coop::ghost::glue
