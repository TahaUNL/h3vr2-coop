// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/AddThreatComp.hpp"
#include "gen/Footlong/ArmedComp.hpp"
#include "gen/Footlong/ArmedComp_FirearmAim.hpp"
#include "gen/Footlong/CombatTargetableComp.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/FootlongAI/AIBuild.hpp"
#include "gen/FootlongAI/AIEntity.hpp"
#include "gen/FootlongAI/AIShape.hpp"
#include "gen/FootlongAI/AISystem.hpp"
#include "gen/FootlongAI/AIVisual.hpp"
#include "gen/Unity.Entities/Entity.hpp"
#include "gen/Unity.Entities/EntityManager.hpp"
#include "gen/Unity.Entities/TimeData.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"

#include "game/enemies/glue/ai_world.hpp"

#include <algorithm>
#include <limits>

#include "base/mutation.hpp"
#include "game/enemies/glue/common.hpp"

namespace coop::enemies::glue {

namespace {

constexpr float kSeenFromEverywhere = std::numeric_limits<float>::infinity();
/// How long an entity stays in the world after its end. A sosig that was hit flees from who has hit it for ten seconds and
/// reads that one's place without asking whether he still exists (SosigBehaviorFlee.Tick).
constexpr double kStaysReadable = 60;

class Body final : public AiBody {
public:
    explicit Body(const Pose& at) {
        ::game::GameObject* head = ::game::GameObject::New("coop: head of a player");
        head_ = head->get_transform();
        il2::fast::set_pose(head_, at);
    }
    ~Body() override {
        try_to("the head of a player", [&] {
            if (!is_null(entity_)) retire();
            if (::game::Transform* t = head_.live()) il2::destroy(t->get_gameObject());
        });
    }

    ::game::Transform* head() const { return head_.live(); }
    ::game::Entity entity() const { return entity_; }
    void set_entity(::game::Entity e) { entity_ = e; }

    void move(const Pose& at, bool told) override {
        ::game::Transform* t = head_.live();
        if (!t || is_null(entity_)) return;
        il2::fast::set_pose(t, COOP_MUT("head_too_low") ? Pose{at.p - Vec3{0, 1, 0}, at.q} : at);
        if (::game::AISystem* system = told ? ::game::AISystem::Instance().get() : nullptr) system->UpdateTransform(entity_, t);
    }

    void set_visible(bool on) override {
        if (!there()) return;
        ::game::AIBuild{entity_, ::game::AISystem::get_EM()}.SetMaxRange(on && !COOP_MUT("guests_are_never_seen") ? kSeenFromEverywhere : 0);
    }

    void set_neutral(bool on) override {
        if (!there() || !head_.live() || COOP_MUT("dead_guests_are_targets")) return;
        ::game::AISystem::get_EM().SetComponentData<::game::CombatTargetableComp>(entity_, ::game::CombatTargetableComp::New(head_.live(), on));
    }

    void arm(const Armed& with) override {
        if (!there() || COOP_MUT("guests_are_unarmed")) return;
        const auto aim = [](const Armed::Aim& a) { return ::game::ArmedComp_FirearmAim{a.there, a.from, a.direction}; };
        ::game::ArmedComp comp{};
        comp.armedMelee = with.melee;
        comp.armedFirearm = with.firearm;
        comp.firearmAimA = aim(with.aim[0]);
        comp.firearmAimB = aim(with.aim[1]);
        ::game::AISystem::get_EM().SetComponentData<::game::ArmedComp>(entity_, comp);
    }

    void retire() override {
        ::game::AISystem* system = ::game::AISystem::Instance();
        const ::game::Entity gone = std::exchange(entity_, {});
        if (!system || is_null(gone) || !::game::AISystem::get_EM().Exists(gone)) return;
        const double now = system->get_Time().ElapsedTime;
        ::game::AISystem::get_EM().SetComponentData<::game::AIEntity>(gone, {0, now + kStaysReadable});
        if (!COOP_MUT("who_has_left_is_there")) system->MarkDestroy(gone);
    }

private:
    bool there() const { return ::game::AISystem::Instance().get() != nullptr && !is_null(entity_); }

    il2::Handle<::game::Transform> head_;
    ::game::Entity entity_{};
};

/// The steps of Player.Start, without its writer: we move the entity ourselves.
std::unique_ptr<AiBody> build(const Pose& at, bool perceived) {
    ::game::AISystem* system = ::game::AISystem::Instance();
    ::game::Player* me = standing<::game::Player>();
    if (!system || !me) return nullptr;
    auto body = std::make_unique<Body>(at);
    ::game::AIBuild made = system->Spawn();
    body->set_entity(made.Entity);  // from here on it is cleaned up whatever happens
    if (perceived) {
        made = made.WithShape(::game::AIShape::Sphere(me->_aiHeadShapeRadius()));
        made = made.WithTeam(0);
        made = made.WithVisual(::game::AIVisual{me->_aiVisual().Visibility});
        made = made.WithComponent<::game::ArmedComp>(::game::ArmedComp{});
    }
    made = made.WithComponent<::game::CombatTargetableComp>(::game::CombatTargetableComp::New(body->head()));
    if (perceived) made = made.WithComponent<::game::AddThreatComp>(::game::AddThreatComp{me->_aiThreatBias()});
    body->move(at, true);
    body->set_visible(false);
    return body;
}

}  // namespace

std::unique_ptr<AiBody> GameAiWorld::make(rep::PeerId, const Pose& eyes) {
    auto body = build(eyes, true);
    if (body) others_.push_back(entity_of(body.get()));
    return body;
}

bool GameAiWorld::is_somebody_elses(::game::Entity e) const {
    return !is_null(e) && std::ranges::any_of(others_, [e](::game::Entity one) { return same(one, e); });
}

std::unique_ptr<AiBody> GameAiWorld::make_aim_point(const Pose& at) { return build(at, false); }

void GameAiWorld::set_own_neutral(bool on) {
    ::game::Player* me = standing<::game::Player>();
    const ::game::Entity mine = own_entity();
    if (!me || !::game::AISystem::Instance().get() || is_null(mine) || !il2::alive(me->_transHead().get())) return;
    ::game::AISystem::get_EM().SetComponentData<::game::CombatTargetableComp>(mine, ::game::CombatTargetableComp::New(me->_transHead(), on));
}

::game::Entity entity_of(const AiBody* body) { return body ? static_cast<const Body*>(body)->entity() : ::game::Entity{}; }

::game::Entity own_entity() {
    ::game::Player* me = standing<::game::Player>();
    return me ? me->AIEntity_backing() : ::game::Entity{};
}

}  // namespace coop::enemies::glue
