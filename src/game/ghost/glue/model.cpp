#include "gen/Footlong/AttachmentAttachPointObjectToggle.hpp"
#include "gen/Footlong/AttachmentAttachPointObjectToggle_ObjectData.hpp"
#include "gen/Footlong/AttachmentAttachPointObjectToggle_ObjectData_ObjectState.hpp"
#include "gen/Footlong/AttachmentMountBasedMesh.hpp"
#include "gen/Footlong/AttachmentMountBasedMesh_RendererDataSet.hpp"
#include "gen/Footlong/AttachmentMountBasedMesh_RendererDataSet_MountMeshMaterialSet.hpp"
#include "gen/Footlong/AttachmentMountedMeshSwap.hpp"
#include "gen/Footlong/BackpackWorldLockedDisplay.hpp"
#include "gen/Footlong/Barrel.hpp"
#include "gen/Footlong/BoltAction.hpp"
#include "gen/Footlong/BoltActionFirearm.hpp"
#include "gen/Footlong/BoltAction_BoltActionBreech.hpp"
#include "gen/Footlong/BreachLoadingFirearm.hpp"
#include "gen/Footlong/BreakActionHingePhysical.hpp"
#include "gen/Footlong/CyclicBolt.hpp"
#include "gen/Footlong/CyclicBoltCollection.hpp"
#include "gen/Footlong/CyclicBolt_Breech.hpp"
#include "gen/Footlong/CyclicBolt_BreechCollection.hpp"
#include "gen/Footlong/CyclicBolt_Breech_EjectorType.hpp"
#include "gen/Footlong/DerringerLinearBarrel.hpp"
#include "gen/Footlong/FirearmBase.hpp"
#include "gen/Footlong/Flagtachment.hpp"
#include "gen/Footlong/GoopJiggle.hpp"
#include "gen/Footlong/HandGrenade.hpp"
#include "gen/Footlong/HandGrenade_Pin.hpp"
#include "gen/Footlong/HandGrenade_ThreadedCap.hpp"
#include "gen/Footlong/HideInProxyRenderer.hpp"
#include "gen/Footlong/HoverReaction.hpp"
#include "gen/Footlong/InstanceRandomSeed.hpp"
#include "gen/Footlong/InvulnerabilityToggle.hpp"
#include "gen/Footlong/LaserAttachment.hpp"
#include "gen/Footlong/Magazine.hpp"
#include "gen/Footlong/MagazineCarrierLifter.hpp"
#include "gen/Footlong/MenuToggleableVisuals.hpp"
#include "gen/Footlong/MenuToggleableVisuals_ToggleableObject.hpp"
#include "gen/Footlong/MenuToggleableVisuals_ToggleableObject_State.hpp"
#include "gen/Footlong/MuzzleDevice.hpp"
#include "gen/Footlong/ReflexSight.hpp"
#include "gen/Footlong/Revolver.hpp"
#include "gen/Footlong/RevolverSpeedloader.hpp"
#include "gen/Footlong/Revolver_RevolverCylinder.hpp"
#include "gen/Footlong/Round.hpp"
#include "gen/Footlong/Round_VisualState.hpp"
#include "gen/Footlong/Scope.hpp"
#include "gen/Footlong/SelfLoadingFirearm.hpp"
#include "gen/Footlong/SimpleGun.hpp"
#include "gen/Footlong/SosigGun.hpp"
#include "gen/Footlong/SosigWearable.hpp"
#include "gen/Footlong/SosigWearable_HardAttach.hpp"
#include "gen/Footlong/StoreBox.hpp"
#include "gen/Footlong/StoreBox_BoxShape.hpp"
#include "gen/Footlong/StripperClip.hpp"
#include "gen/Footlong/TechGrenade.hpp"
#include "gen/Footlong/VirtualRigidbody.hpp"
#include "gen/Footlong/WiggleJoint.hpp"
#include "gen/Unity.TextMeshPro/TMP_Text.hpp"
#include "gen/UnityEngine.CoreModule/Bounds.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/LineRenderer.hpp"
#include "gen/UnityEngine.CoreModule/Material.hpp"
#include "gen/UnityEngine.CoreModule/Mesh.hpp"
#include "gen/UnityEngine.CoreModule/MeshFilter.hpp"
#include "gen/UnityEngine.CoreModule/MeshRenderer.hpp"
#include "gen/UnityEngine.CoreModule/SkinnedMeshRenderer.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.ParticleSystemModule/ParticleSystemRenderer.hpp"
#include "gen/UnityEngine.UIModule/Canvas.hpp"
#include "il2/il2.hpp"

#include "game/ghost/glue/model.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "game/ghost/glue/tree.hpp"

namespace coop::ghost::glue {

namespace {

namespace g = ::game;

constexpr int kTransparent = 2600;     // render queue from which the game itself takes a material for glass
constexpr float kUsualBolt = 4.5f;     // metres per second, at the moment when it throws out a case

template <class T>
il2::Array<T*>* all(g::GameObject* item) {
    return il2::get_components<T>(item, il2::kChildren | il2::kInactiveToo);
}
template <class T>
T* one(g::GameObject* item) {
    return il2::get_component_in_children<T>(item, true);
}

/// Collects what the scripts can give to a renderer, each thing once, in the order in which it comes.
struct Candidates {
    std::vector<Asset>& numbers;
    std::unordered_map<Asset, il2::Handle<g::UnityObject>>& objects;
    Asset note(g::UnityObject* o) const {
        const Asset a = asset(o);
        if (a) objects.try_emplace(a, o);
        return a;
    }
    void add(g::UnityObject* o) const {
        if (const Asset a = note(o)) numbers.push_back(a);
    }
};

float radius_of(const g::Bounds& b) { return length(b.m_Extents); }

}  // namespace

Asset asset(const il2::UnityBase* object) { return object ? reinterpret_cast<Asset>(il2::native(object)) : 0; }

std::vector<Handle> movers_of(g::GameObject* item) {
    std::vector<Handle> movers;
    if (auto* gun = il2::get_component<g::BreachLoadingFirearm>(item)) {
        g::BreakActionHingePhysical* hinge = gun->breakActionHinge();
        g::DerringerLinearBarrel* sliding = gun->derringerLinearBarrel();
        movers.push_back(number(hinge ? hinge->barrelBody().get() : nullptr));
        movers.push_back(number(sliding ? sliding->barrelPhysicsBody().get() : nullptr));
    }
    if (auto* grenade = one<g::HandGrenade>(item)) {
        for (g::HandGrenade_Pin* pin : {grenade->spoonPin().get(), grenade->safetyPin().get()})
            movers.push_back(number(pin ? pin->objectPulled().get() : nullptr));
        g::HandGrenade_ThreadedCap* cap = grenade->cap();
        movers.push_back(number(cap ? cap->objectDetached().get() : nullptr));
        movers.push_back(number(grenade->ribbonPinObjectDetached().get()));
        g::Transform* spoon = grenade->spoonTransform();
        movers.push_back(il2::alive(spoon) ? number(spoon) : 0);
    }
    return movers;
}

Model::Model(g::GameObject* prefab, content::Index item, std::unique_ptr<Template>& description) : prefab_(prefab), item_(item) {
    GameTree tree(prefab);
    Findings found;
    std::unordered_map<Asset, il2::Handle<g::UnityObject>> objects;
    const Candidates meshes{found.meshes, objects}, materials{found.materials, objects};

    // ---- which scripts there are, and what they say about single renderers
    auto* gun = il2::get_component<g::FirearmBase>(prefab);
    auto* clip = il2::get_component<g::StripperClip>(prefab);
    auto* loader = il2::get_component<g::RevolverSpeedloader>(prefab);
    auto* laser = one<g::LaserAttachment>(prefab);
    auto* sight = one<g::ReflexSight>(prefab);
    auto* scope = one<g::Scope>(prefab);
    auto* flag = one<g::Flagtachment>(prefab);
    auto* box = il2::get_component<g::StoreBox>(prefab);
    auto* toggle = il2::get_component<g::InvulnerabilityToggle>(prefab);
    auto* goop = il2::get_component<g::GoopJiggle>(prefab);
    auto* magazines = all<g::Magazine>(prefab);
    auto* seeds = all<g::InstanceRandomSeed>(prefab);
    scripts_.firearm = gun != nullptr;
    scripts_.revolver = il2::is<g::Revolver>(gun);
    scripts_.lifter = one<g::MagazineCarrierLifter>(prefab) != nullptr;
    scripts_.clip = clip != nullptr;
    scripts_.loader = loader != nullptr;
    scripts_.laser = laser != nullptr;
    scripts_.sight = sight != nullptr;
    scripts_.flag = flag != nullptr;
    scripts_.box = box != nullptr;
    scripts_.tech = il2::get_component<g::TechGrenade>(prefab) != nullptr;
    scripts_.toggle = toggle != nullptr;

    const auto own = [&](g::Renderer* r) {
        if (sight && r == sight->_lensRenderer().get()) return Own::Reflex;
        if (scope && (r == scope->lensRendererOcular().get() || r == scope->lensRendererObjective().get())) return Own::Scope;
        if (flag && r == flag->_flagRenderer().get()) return Own::Flag;
        if (box && box->shapes())
            for (g::StoreBox_BoxShape* shape : *box->shapes())
                if (shape && shape->gameObject().get() == r->get_gameObject()) return Own::Decal;
        if (box && r == box->ripRenderer().get()) return Own::Strip;
        for (g::InstanceRandomSeed* seed : *seeds)
            if (r == seed->renderer().get()) return Own::Chance;
        return Own::No;
    };

    // ---- renderers
    il2::Array<g::Renderer*>* renderers = all<g::Renderer>(prefab);
    std::unordered_map<const g::GameObject*, int> number_of_object;  // the renderer on it
    for (int i = 0; i < renderers->size(); i++) {
        g::Renderer* r = (*renderers)[i];
        g::GameObject* object = r->get_gameObject();
        Source source;
        source.renderer = r;
        source.object = object;
        Findings::Renderer f;
        f.at = number(object->get_transform());
        f.enabled = r->get_enabled();
        number_of_object.emplace(object, i);

        if (il2::is<g::MeshRenderer>(r)) {
            auto* filter = il2::get_component<g::MeshFilter>(object);
            g::Mesh* mesh = filter ? filter->get_sharedMesh() : nullptr;
            if (il2::get_component<g::TMP_Text>(object)) {
                f.kind = PartKind::Text;
                source.copied = true;
                source.radius = radius_of(r->get_localBounds());
            } else if (!il2::alive(mesh)) {
                f.kind = PartKind::Never;  // something that is made while the game runs
            } else {
                f.kind = laser && r == laser->laserEnd().get() ? PartKind::Dot : PartKind::Mesh;
                source.mesh = mesh;
                source.radius = radius_of(mesh->get_bounds());
            }
        } else if (il2::is<g::SkinnedMeshRenderer>(r)) {
            auto* skinned = il2::cast<g::SkinnedMeshRenderer>(r);
            g::Mesh* mesh = skinned->get_sharedMesh();
            auto* bones = skinned->get_bones();
            // With bones it is something that jiggles for whoever is near.
            const bool stiff = il2::alive(mesh) && (bones == nullptr || bones->size() == 0) && mesh->get_blendShapeCount() > 0;
            f.kind = stiff ? PartKind::Skinned : PartKind::Never;
            if (stiff) {
                source.mesh = mesh;
                source.radius = radius_of(r->get_localBounds());
                f.blend = skinned->GetBlendShapeWeight(0);
            }
        } else if (laser && r == laser->laserLine().get()) {
            f.kind = PartKind::Line;
            source.copied = true;
            found.laser_range = laser->laserRange();
            found.laser_width = laser->laserLine()->get_startWidth();
        } else {
            f.kind = il2::is<g::ParticleSystemRenderer>(r) ? PartKind::Particles : PartKind::Never;
        }

        if (f.kind == PartKind::Mesh || f.kind == PartKind::Skinned || f.kind == PartKind::Dot) {
            source.own = own(r);
            f.own_material = source.own != Own::No;
            f.mesh = meshes.note(source.mesh.get());
            auto* its = r->get_sharedMaterials();
            if (toggle && r == toggle->renderer().get()) source.material_index = std::clamp(toggle->displayMatIndex(), 0, std::max(0, its->size() - 1));
            f.material = its->size() > 0 ? materials.note((*its)[source.material_index]) : 0;
            // A material that is not there cannot be compared: the part keeps what it has.
            if (magazines->size() > 0 && !f.own_material && f.material) {
                for (g::Material* m : *its) found.see_through |= il2::alive(m) && m->get_renderQueue() >= kTransparent;
            }
        }
        found.renderers.push_back(f);
        sources_.push_back(std::move(source));
    }

    // ---- where shots leave
    if (gun) {
        if (auto* barrels = gun->GetBarrels())
            for (g::Barrel* b : *barrels) {
                g::Transform* muzzle = b ? b->muzzle().get() : nullptr;
                found.muzzles.push_back(il2::alive(muzzle) ? number(muzzle) : 0);
            }
    } else {
        g::Transform* muzzle = nullptr;
        if (auto* device = one<g::MuzzleDevice>(prefab)) muzzle = device->muzzleTransform();
        else if (auto* enemys = il2::get_component<g::SosigGun>(prefab)) muzzle = enemys->Muzzle();
        else if (auto* toy = il2::get_component<g::SimpleGun>(prefab)) muzzle = toy->muzzle();
        if (il2::alive(muzzle)) found.muzzles.push_back(number(muzzle));
    }

    // ---- what others do not see: help for the user, screens, pockets, what the game leaves out of its own copies
    for (g::HideInProxyRenderer* c : *all<g::HideInProxyRenderer>(prefab)) found.private_below.push_back(number(c));
    for (g::Canvas* c : *all<g::Canvas>(prefab)) found.private_below.push_back(number(c));
    for (g::HoverReaction* c : *all<g::HoverReaction>(prefab)) found.private_below.push_back(number(c->highlightObject().get()));
    for (g::BackpackWorldLockedDisplay* c : *all<g::BackpackWorldLockedDisplay>(prefab)) found.private_below.push_back(number(c->_rootObject().get()));
    if (goop) found.private_below.push_back(number(goop->dynamicGO().get()));
    std::erase(found.private_below, Handle(0));

    for (g::WiggleJoint* c : *all<g::WiggleJoint>(prefab)) found.dangling_below.push_back(number(c));
    for (g::Magazine* m : *magazines) found.stacks.push_back(number(m));
    found.movers = movers_of(prefab);
    if (auto* worn = il2::get_component<g::SosigWearable>(prefab); worn && worn->hardAttaches())
        for (g::SosigWearable_HardAttach* a : *worn->hardAttaches())
            if (a && il2::alive(a->attachObject().get())) found.attaches.emplace_back(number(a->attachObject().get()), u8(a->link()));

    // ---- meshes and materials that scripts put on renderers
    for (g::AttachmentMountedMeshSwap* c : *all<g::AttachmentMountedMeshSwap>(prefab)) {
        meshes.add(c->_attachedMesh());
        materials.add(c->_attachedMaterial());
    }
    for (g::AttachmentMountBasedMesh* c : *all<g::AttachmentMountBasedMesh>(prefab)) {
        if (!c->_rendererData()) continue;
        for (g::AttachmentMountBasedMesh_RendererDataSet* set : *c->_rendererData()) {
            if (!set || !set->MeshMaterialSets()) continue;
            for (auto& s : *set->MeshMaterialSets()) meshes.add(s.Mesh), materials.add(s.Material);
        }
    }
    for (g::MenuToggleableVisuals* c : *all<g::MenuToggleableVisuals>(prefab)) {
        if (!c->_objects()) continue;
        for (g::MenuToggleableVisuals_ToggleableObject* o : *c->_objects()) {
            if (!o || !o->States()) continue;
            for (auto& s : *o->States()) meshes.add(s.Mesh), materials.add(s.Material);
        }
    }
    for (g::AttachmentAttachPointObjectToggle* c : *all<g::AttachmentAttachPointObjectToggle>(prefab)) {
        if (!c->_objects()) continue;
        for (g::AttachmentAttachPointObjectToggle_ObjectData* o : *c->_objects()) {
            if (!o || !o->_states()) continue;
            for (auto& s : *o->_states()) meshes.add(s.Mesh), materials.add(s.Material);
        }
    }
    for (g::Magazine* m : *magazines)
        if (m->followerFlipbookMeshes())
            for (g::Mesh* mesh : *m->followerFlipbookMeshes()) meshes.add(mesh);
    if (auto* grenade = one<g::HandGrenade>(prefab))
        for (g::HandGrenade_Pin* pin : {grenade->spoonPin().get(), grenade->safetyPin().get()})
            if (pin) meshes.add(pin->meshWhenPulled());
    if (toggle) materials.add(toggle->mat_on()), materials.add(toggle->mat_off());

    // ----
    description = std::make_unique<Template>(describe(tree, number(prefab->get_transform()), found));
    sources_.resize(description->parts.size());  // some renderers may be left out; muzzles have nothing to draw
    for (Asset a : description->meshes) meshes_.emplace_back(il2::try_cast<g::Mesh>(objects[a].get()));
    for (Asset a : description->materials) materials_.emplace_back(il2::try_cast<g::Material>(objects[a].get()));

    const auto parts_on = [&](g::Round_VisualState* state, std::vector<int>& out) {
        if (!state || !state->gameObjects()) return;
        for (g::GameObject* o : *state->gameObjects())
            if (const auto at = number_of_object.find(o); at != number_of_object.end() && size_t(at->second) < sources_.size() && sources_[size_t(at->second)].mesh)
                out.push_back(at->second);
    };
    if (auto* round = il2::get_component<g::Round>(prefab)) {
        parts_on(round->unfiredState(), unfired_);
        parts_on(round->firedState(), fired_);
    }

    // Which of the two halves of a blob is shown depends on how near the owner's head is.
    if (goop && il2::alive(goop->staticGO().get())) {
        const Handle still = number(goop->staticGO().get()), root = number(prefab->get_transform());
        for (size_t i = 0; i < std::min(found.renderers.size(), description->parts.size()); i++) {
            Handle at = found.renderers[i].at;
            i16 node = description->parts[i].node;
            while (node >= 0 && at != still && at != root) at = tree.parent(at), node = description->nodes[size_t(node)].parent;
            if (node < 0 || at != still) continue;
            always_on_.push_back(node);
            break;
        }
    }

    bright_ = Bright::read(prefab);
    if (const auto at = number_of_object.find(bright_.open.get()); bright_.open.get() && at != number_of_object.end() && size_t(at->second) < sources_.size()) open_part_ = at->second;

    // ---- cases, in the order of the rounds in live.cpp
    if (gun && !scripts_.revolver) {
        auto* barrels = gun->GetBarrels();
        ejections_.assign(barrels ? size_t(barrels->size()) : 0, {});
        if (auto* automatic = il2::try_cast<g::SelfLoadingFirearm>(gun); automatic && automatic->bolts()) {
            for (int b = 0; b < automatic->bolts()->get_Count(); b++) {
                g::CyclicBolt* bolt = automatic->bolts()->get_Item(b);
                if (!bolt || !bolt->breeches()) continue;
                for (int k = 0; k < bolt->breeches()->get_Count(); k++) {
                    g::CyclicBolt_Breech* breech = bolt->breeches()->get_Item(k);
                    if (!breech) ejections_.push_back({});
                    else if (breech->ejectorType() == g::CyclicBolt_Breech_EjectorType::Spring) ejections_.push_back(breech->springEjectionVector());
                    else ejections_.push_back(breech->fixedEjectionDirection() * (breech->fixedEjectionMagnitude() * kUsualBolt));
                }
            }
        } else if (auto* by_hand = il2::try_cast<g::BoltActionFirearm>(gun); by_hand && by_hand->boltAction() && by_hand->boltAction()->breeches()) {
            for (g::BoltAction_BoltActionBreech* breech : *by_hand->boltAction()->breeches()) ejections_.push_back(breech ? breech->ejectVelocityLinear() : Vec3{});
        }
    }
}

}  // namespace coop::ghost::glue
