// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/MeleeBlade.hpp"
#include "gen/Footlong/MeleeBlade_Cut.hpp"
#include "gen/Footlong/MeleeBlade_Cut_Type.hpp"
#include "gen/Footlong/MeleeWeapon.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigLink.hpp"
#include "gen/Footlong/SosigLink_CutState.hpp"
#include "gen/Footlong/SosigWearable.hpp"
#include "gen/Footlong.Content.Definitions/SurfaceMaterialDef.hpp"
#include "gen/Footlong/SurfaceMaterial.hpp"
#include "gen/Footlong/VirtualRigidbody.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Ray.layout.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/CapsuleCollider.hpp"
#include "gen/UnityEngine.PhysicsModule/RaycastHit.layout.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "il2/fast.hpp"
#include "il2/il2.hpp"

#include "game/items/glue/cuts.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "base/mutation.hpp"
#include "game/enemies/enemies.hpp"
#include "game/items/glue/anatomy.hpp"
#include "game/puppet/puppet.hpp"

namespace coop::items {

namespace g = ::game;
using il2::Flow;
using il2::Hook;

namespace {

constexpr float kJustIn = 0.002f;  // metres

/// While one lives the link hears that a cut begins or ends, and nothing comes of it: no sound, no blood, no damage.
struct Quiet {
    Quiet() { now = true; }
    ~Quiet() { now = false; }
    static inline bool now = false;
};

/// SosigLink.UpdateCut measures the depth like that, and what is deeper than it was costs him.
float counted(float depth) { return depth > 0 ? std::min(std::sqrt(depth * 0.5f), 0.35f) : 0; }

/// What the link remembers of it: he has bled for all of that already.
g::SosigLink_CutState as_deep_as(g::MeleeBlade_Cut* cut) {
    const float depth = cut->get_GetStabDepth(), at = cut->get_GetSlicePos();
    g::SosigLink_CutState state{};
    state.stabDepth = state.lastStabAudioPos = counted(depth);
    state.maxStabDepth = depth;
    state.slicePos = state.maxSliceLeft = state.maxSliceRight = state.lastSliceAudioPos = at;
    return state;
}

/// Of an enemy: the real one, or the picture of him. Of another player his picture; of my own there is none that a blade could be joined to.
g::SosigLink* link_of(rep::EntityId who, int link) {
    if (g::SosigLink* real = enemies::host_link(who, link)) return real;
    puppet::Puppet* picture = enemies::puppet_of(who);
    if (!picture && !COOP_MUT("a_friend_is_stabbed_once_more")) picture = puppet::Puppet::with(who);
    return picture && !picture->exploded(link) ? picture->link(link) : nullptr;
}

/// A pack of somebody is a body of its own. Whoever has the blade in that has it in him who wears it, too. Null: nobody does, or it is no pack.
g::SosigBody* wearer_of(g::VirtualRigidbody* body) {
    auto* worn = COOP_MUT("his_pack_is_nobody") ? nullptr : il2::get_component<g::SosigWearable>(body);
    g::SosigBody* he = worn ? worn->WornBy_backing().get() : nullptr;
    return il2::alive(he) && il2::alive(he->sosig().get()) ? he : nullptr;
}

/// The one whose link this is, and which one.
rep::EntityId whose(g::VirtualRigidbody* body, int& link) {
    if (const rep::EntityId enemy = enemies::entity_of(body->get_gameObject(), &link); enemy != rep::kNoEntity) return enemy;
    if (g::SosigBody* wearer = wearer_of(body)) {
        const rep::EntityId enemy = enemies::entity_of(wearer->sosig()->get_gameObject());
        // At the link that is next to it.
        const Vec3 at = il2::fast::position(body->get_transform());
        float nearest = std::numeric_limits<float>::infinity();
        for (int i = 0; enemy != rep::kNoEntity && i < puppet::kLinks; i++)
            if (g::SosigLink* one = link_of(enemy, i))
                if (const float away = distance(il2::fast::position(one->get_transform()), at); away < nearest) nearest = away, link = i;
        if (enemy != rep::kNoEntity) return enemy;
    }
    const puppet::Puppet* p = puppet::Puppet::of(body, &link);
    return p ? p->spec().entity : rep::kNoEntity;
}

/// He lives in this machine's own game alone.
bool in_somebody_of_my_own(g::VirtualRigidbody* body) {
    if (!il2::alive(body)) return false;
    auto* link = il2::get_component_in_parent<g::SosigLink>(body, true);
    if (g::SosigBody* wearer = link ? nullptr : wearer_of(body)) link = wearer->get_CoreLink();
    return enemies::only_here(link);
}

g::MeleeBlade* blade_of(Anatomies& anatomies, const Body* item, int blade) {
    if (!item) return nullptr;
    const auto& all = anatomies.of(*item).blades;
    return blade >= 0 && blade < int(all.size()) ? all[size_t(blade)].live() : nullptr;
}

/// How far its point has gone into this, along the blade; as MeleeBlade.BladeRaycast finds it.
float depth_in(g::MeleeBlade* blade, g::VirtualRigidbody* his) {
    constexpr float kFromOutside = 10;
    const Vec3 base = blade->GetBasePos(), along = normalized(blade->GetTipPos() - base);
    float out = blade->length();
    for (g::Collider* c : *il2::get_components<g::Collider>(his, il2::kChildren)) {
        g::RaycastHit hit{};
        if (!c->get_isTrigger() && c->Raycast(g::Ray{base - along * kFromOutside, along}, hit, kFromOutside + blade->length())) out = std::min(out, hit.m_Distance - kFromOutside);
    }
    return blade->length() - std::max(out, 0.0f);
}

/// `skin`, `his`: what the blade is in.
bool begin(g::MeleeBlade* blade, g::Collider* skin, g::VirtualRigidbody* his, bool slash, const g::SosigLink_CutState* state) {
    g::MeleeWeapon* weapon = il2::alive(blade) ? blade->weapon().get() : nullptr;
    g::Rigidbody* body = il2::alive(weapon) ? weapon->get_Rigidbody() : nullptr;
    auto* made_of = il2::alive(skin) ? il2::get_component<g::SurfaceMaterial>(skin) : nullptr;
    if (!il2::alive(body) || !il2::alive(his) || !made_of || !il2::alive(made_of->_defUnref().get()) || !blade->cutting()) return false;
    const int before = blade->cutting()->size();
    // For the engine a joint is in the middle of its limits where the two are when it is made, whatever its anchors are later, and it lets the blade go no further from there than it is long. The
    // game makes it where the point touches the skin. So the blade is there for that moment, and goes back to where it is; else it would be held fast when all but the point is out.
    g::Transform* top = body->get_transform();
    const Pose is = il2::fast::pose(top);
    const auto stands = [&](const Pose& at) { il2::fast::set_pose(top, at), il2::fast::set_position(body, at.p), il2::fast::set_rotation(body, at.q); };
    const float out = slash || COOP_MUT("it_sticks_by_its_point") ? 0 : std::max(depth_in(blade, his) - kJustIn, 0.0f);
    if (out > 0) stands({is.p - normalized(blade->GetTipPos() - blade->GetBasePos()) * out, is.q});
    {
        const Quiet quiet;
        blade->StartCut(skin, his, slash ? g::MeleeBlade_Cut_Type::Slash : g::MeleeBlade_Cut_Type::Stab, made_of->_defUnref(), blade->GetTipPos(), il2::fast::velocity(body));
    }
    if (out > 0) stands(is);
    if (blade->cutting()->size() == before) return false;  // it is not in him here
    g::MeleeBlade_Cut* cut = (*blade->cutting())[before];
    blade->BladeRaycast(cut, cut->intersectRayOffset(), cut->enterDepth(), cut->exits(), cut->exitDepth());
    cut->StoreStaticFrictionPose();
    cut->bodyCutPoint() = inverse(il2::fast::pose(his->get_transform())).point(cut->GetEnterPosition());
    if (auto* link = il2::get_component<g::SosigLink>(his)) link->cutStates()->set(cut, state ? *state : as_deep_as(cut));
    return true;
}
bool begin(g::MeleeBlade* blade, g::SosigLink* link, bool slash, const g::SosigLink_CutState* state) {
    return il2::alive(link) && begin(blade, link->collider(), link->virtualRigidbody(), slash, state);
}
/// Into a thing, where it is nearest to the point of the blade.
bool begin(g::MeleeBlade* blade, const Body* thing, bool slash) {
    g::VirtualRigidbody* his = thing ? thing->body.live() : nullptr;
    if (!his || !il2::alive(blade)) return false;
    const Vec3 tip = blade->GetTipPos();
    g::Collider* skin = nullptr;
    float nearest = 0;
    for (g::Collider* c : *il2::get_components<g::Collider>(his, il2::kChildren)) {
        auto* made_of = c->get_isTrigger() ? nullptr : il2::get_component<g::SurfaceMaterial>(c);
        if (!made_of || !il2::alive(made_of->_defUnref().get())) continue;
        const float away = distance(c->ClosestPoint(tip), tip);
        if (!skin || away < nearest) skin = c, nearest = away;
    }
    return begin(blade, skin, his, slash, nullptr);
}

}  // namespace

void hook_cuts(Feature& feature) {
    Hook<g::SosigLink::M::StartCut>::before(
        feature, [](g::SosigLink* link, g::MeleeBlade_Cut*& cut, Flow<void>& flow) {
            if (!Quiet::now || !cut || COOP_MUT("the_cut_is_adopted_aloud")) return;
            link->cutStates()->set(cut, {});
            flow.skip();
        },
        il2::Order::First);
    Hook<g::SosigLink::M::EndCut>::before(
        feature, [](g::SosigLink* link, g::MeleeBlade_Cut*& cut, Flow<void>& flow) {
            if (!Quiet::now || COOP_MUT("the_cut_is_adopted_aloud")) return;
            if (cut) link->cutStates()->Remove(cut);
            flow.skip();
        },
        il2::Order::First);
}

bool in_an_enemy(g::MeleeBlade_Cut* cut) {
    g::VirtualRigidbody* in = cut ? cut->cuttingBody().get() : nullptr;
    return il2::alive(in) && enemies::entity_of(in->get_gameObject()) != rep::kNoEntity;
}

void end_quietly(g::MeleeBlade* blade, g::MeleeBlade_Cut* cut) {
    const Quiet quiet;
    blade->EndCut(cut);
}

/// Somebody whom others have, too, counts before somebody of this machine's own, for the blade can have gone through the one into the other, and both count before a thing.
bool stuck_in(Things& things, Anatomies& anatomies, const std::vector<Body*>& group, Port::Cut& out) {
    out = {};
    bool found = false;
    for (const Body* item : group) {
        const auto& blades = anatomies.of(*item).blades;
        for (size_t n = 0; n < blades.size(); n++) {
            auto* cuts = blades[n].live() ? blades[n]->cutting().get() : nullptr;
            if (!cuts) continue;
            for (g::MeleeBlade_Cut* cut : *cuts) {
                g::VirtualRigidbody* in = cut ? cut->cuttingBody().get() : nullptr;
                int link = 0;
                const rep::EntityId who = il2::alive(in) ? whose(in, link) : rep::kNoEntity;
                const bool slash = cut && cut->type() == g::MeleeBlade_Cut_Type::Slash;
                if (who != rep::kNoEntity) return out = {who, u8(link), item->number, u8(n), slash}, true;
                if (found || !il2::alive(in)) continue;
                if (in_somebody_of_my_own(in) && !COOP_MUT("his_knife_hangs_in_the_hosts_air")) {
                    out = {rep::kNoEntity, 0, item->number, u8(n), slash};
                    if (COOP_MUT("his_own_one_hides_the_others")) return true;
                    found = true;
                } else if (const Thing thing = out.in ? 0 : things.with_body(in); thing && std::ranges::find(group, thing, &Body::number) == group.end()) {
                    out = {rep::kNoEntity, 0, item->number, u8(n), slash, thing};
                }
            }
        }
    }
    return found;
}

bool adopt(Things& things, Anatomies& anatomies, const Port::Cut& cut) {
    g::MeleeBlade* blade = blade_of(anatomies, things.find(cut.with), cut.blade);
    return cut.in ? begin(blade, things.find(cut.in), cut.slash) : begin(blade, link_of(cut.body, cut.link), cut.slash, nullptr);
}

void hand_over(Anatomies& anatomies, const std::vector<Body*>& from, const std::vector<Body*>& to) {
    // Of an older content there can be several of a kind: the n-th of the one is the n-th of the other.
    for (size_t i = 0; i < from.size(); i++) {
        const Body* item = i < to.size() && to[i]->def == from[i]->def ? to[i] : nullptr;
        if (!item)
            if (const auto same = std::ranges::find(to, from[i]->def, &Body::def); same != to.end()) item = *same;
        const auto& blades = anatomies.of(*from[i]).blades;
        for (size_t n = 0; n < blades.size(); n++) {
            auto* cuts = blades[n].live() ? blades[n]->cutting().get() : nullptr;
            for (int k = cuts ? cuts->size() : 0; k > 0 && k <= cuts->size(); k--) {
                g::MeleeBlade_Cut* cut = (*cuts)[k - 1];
                g::VirtualRigidbody* in = cut->cuttingBody();
                g::SosigLink* link = il2::alive(in) ? il2::get_component<g::SosigLink>(in) : nullptr;
                g::SosigLink_CutState state{};
                const bool known = link && link->cutStates()->TryGetValue(cut, state), slash = cut->type() == g::MeleeBlade_Cut_Type::Slash;
                end_quietly(blades[n], cut);
                if (known && item) begin(blade_of(anatomies, item, int(n)), link, slash, &state);
            }
        }
    }
}

}  // namespace coop::items
