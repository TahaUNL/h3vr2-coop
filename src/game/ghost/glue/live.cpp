#include "gen/Footlong.Content.Definitions/FlagtachmentFlag.hpp"
#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.System/ExternalReference.hpp"
#include "gen/Footlong/Barrel.hpp"
#include "gen/Footlong/BoltAction.hpp"
#include "gen/Footlong/BoltActionFirearm.hpp"
#include "gen/Footlong/BoltAction_BoltActionBreech.hpp"
#include "gen/Footlong/Chamber.hpp"
#include "gen/Footlong/CyclicBolt.hpp"
#include "gen/Footlong/CyclicBoltCollection.hpp"
#include "gen/Footlong/CyclicBolt_Breech.hpp"
#include "gen/Footlong/CyclicBolt_BreechCollection.hpp"
#include "gen/Footlong/FirearmBase.hpp"
#include "gen/Footlong/Flagtachment.hpp"
#include "gen/Footlong/InvulnerabilityToggle.hpp"
#include "gen/Footlong/LaserAttachment.hpp"
#include "gen/Footlong/Magazine.hpp"
#include "gen/Footlong/MagazineCarrierLifter.hpp"
#include "gen/Footlong/MagazineCarrierLifter_RoundCarrier.hpp"
#include "gen/Footlong/MagazineWell.hpp"
#include "gen/Footlong/Magazine_MagazinePoseSet.hpp"
#include "gen/Footlong/ReflexSight.hpp"
#include "gen/Footlong/Revolver.hpp"
#include "gen/Footlong/RevolverSpeedloader.hpp"
#include "gen/Footlong/RevolverSpeedloader_RoundSlot.hpp"
#include "gen/Footlong/Revolver_RevolverCylinder.hpp"
#include "gen/Footlong/RoundData.hpp"
#include "gen/Footlong/RoundDisplay.hpp"
#include "gen/Footlong/RoundHolder.hpp"
#include "gen/Footlong/RoundInsertAnimator.hpp"
#include "gen/Footlong/SelfLoadingFirearm.hpp"
#include "gen/Footlong/SerializableObjectRoot.hpp"
#include "gen/Footlong/StoreBox.hpp"
#include "gen/Footlong/StoreBox_BoxShape.hpp"
#include "gen/Footlong/StripperClip.hpp"
#include "gen/Footlong/TechGrenade.hpp"
#include "gen/Unity.TextMeshPro/TMP_Text.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Material.hpp"
#include "gen/UnityEngine.CoreModule/Mesh.hpp"
#include "gen/UnityEngine.CoreModule/MeshFilter.hpp"
#include "gen/UnityEngine.CoreModule/MeshRenderer.hpp"
#include "gen/UnityEngine.CoreModule/Pose.hpp"
#include "gen/UnityEngine.CoreModule/Shader.hpp"
#include "gen/UnityEngine.CoreModule/SkinnedMeshRenderer.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/il2.hpp"

#include "game/ghost/glue/live.hpp"

#include <algorithm>

#include "game/content.hpp"
#include "game/ghost/glue/tree.hpp"

namespace coop::ghost::glue {

namespace {

namespace g = ::game;
using il2::alive;
using il2::direct;

constexpr int kDeepest = 32;

/// The first one that belongs to this item, and not to another one that is attached to it.
template <class T>
T* own(g::GameObject* root) {
    for (T* c : *il2::get_components<T>(root, il2::kChildren | il2::kInactiveToo)) {
        auto* item = il2::get_component_in_parent<g::SerializableObjectRoot>(c, true);
        if (!item || item->get_gameObject() == root) return c;
    }
    return nullptr;
}

Shell shell_of(g::RoundData* data) {
    if (data == nullptr) return {};
    return {content::stand_in(data->def().get()), data->fired()};
}

}  // namespace

LiveObject::LiveObject(const Model& model, const Template& t, g::GameObject* root)
    : model_(model), template_(t), object_(root), root_(root->get_transform()) {
    GameTree tree(root);
    std::vector<Handle> movers = movers_of(root);
    for (Handle h : movers)
        if (h) tree.also(GameTree::transform(h));  // it can be somewhere else by now
    const std::vector<Handle> found = find_nodes(t, tree, number(root_.get()), movers);
    nodes_.resize(found.size());
    for (size_t i = 0; i < found.size(); i++) {
        NodeRef& n = nodes_[i];
        if (found[i] == 0) continue;
        n.transform = GameTree::transform(found[i]);
        n.object = n.transform->get_gameObject();
        const i16 parent = t.nodes[i].parent;
        n.above = parent == kRoot ? root_.get() : nodes_[size_t(parent)].transform.get();
    }
    for (i16 node : model.always_on())
        if (node >= 0) nodes_[size_t(node)].always_on = true;

    parts_.resize(t.parts.size());
    for (size_t i = 0; i < t.parts.size(); i++) {
        const Part& part = t.parts[i];
        if (!followed(part.kind) || part.kind == PartKind::Anchor) continue;
        g::GameObject* object = part.node == kRoot ? root : nodes_[size_t(part.node)].object.get();
        if (!alive(object)) continue;
        PartRef& p = parts_[i];
        p.renderer = il2::get_component<g::Renderer>(object);
        if (part.kind == PartKind::Mesh) p.filter = il2::get_component<g::MeshFilter>(object);
        if (part.kind == PartKind::Text) p.label = il2::get_component<g::TMP_Text>(object);
    }
    // Its own ones: what is attached to it or put into it can have a magazine too.
    for (i16 node : t.stacks) {
        g::GameObject* object = node == kRoot ? root : node >= 0 ? nodes_[size_t(node)].object.get() : nullptr;
        magazines_.emplace_back(alive(object) ? il2::get_component<g::Magazine>(object) : nullptr);
    }
    find_rounds();

    const Scripts& s = model.scripts();
    if (s.laser) laser_ = own<g::LaserAttachment>(root);
    if (s.tech) tech_ = il2::get_component<g::TechGrenade>(root);
    if (s.sight) sight_ = own<g::ReflexSight>(root);
    if (s.flag) flag_ = own<g::Flagtachment>(root);
    if (s.box) box_ = il2::get_component<g::StoreBox>(root);
    if (s.toggle) toggle_ = il2::get_component<g::InvulnerabilityToggle>(root);
}

bool LiveObject::is(const g::GameObject* root) const { return root == object_.get() && object_.live(); }

// ---- transforms

void LiveObject::node(int index, NodeNow& out) {
    const NodeRef& n = nodes_[size_t(index)];
    g::Transform* t = n.transform.live();
    out.alive = t != nullptr;
    if (!t) return;
    out.local = il2::fast::local_pose(t);
    out.scale = il2::fast::local_scale(t);
    out.active = n.always_on || il2::fast::active_self(n.object);
    out.attached = il2::fast::parent(t) == n.above;
}

Whereabouts LiveObject::whereabouts(int node) {
    g::Transform* t = node == kRoot ? root_.get() : nodes_[size_t(node)].transform.get();
    return {number(il2::fast::parent(t)), il2::fast::local_pose(t), il2::fast::pose(t)};
}

Pose LiveObject::seen_from_item(g::Transform* t) const {
    g::Transform* const around = il2::fast::parent(root_);
    Placed place{il2::fast::local_pose(t), {1, 1, 1}, true};
    g::Transform* up = il2::fast::parent(t);
    for (int depth = 0; up && depth < kDeepest; depth++, up = il2::fast::parent(up)) {
        if (up == root_.get()) return place.pose;
        if (up == around) return relative(il2::fast::local_pose(root_), place.pose);
        place = below({il2::fast::local_pose(up), il2::fast::local_scale(up), true}, place.pose, place.scale, true);
    }
    return relative(il2::fast::pose(root_), il2::fast::pose(t));
}

// ---- renderers

void LiveObject::renderer(int part, RendererNow& out) {
    PartRef& p = parts_[size_t(part)];
    g::Renderer* r = p.renderer.live();
    out.enabled = r && direct<g::Renderer::M::get_enabled>(r);
    if (!out.enabled) return;
    const Part& known = template_.parts[size_t(part)];
    if (known.kind == PartKind::Text) return;
    if (known.kind == PartKind::Skinned) {
        auto* skinned = reinterpret_cast<g::SkinnedMeshRenderer*>(r);
        out.mesh = asset(direct<g::SkinnedMeshRenderer::M::get_sharedMesh>(skinned));
        out.blend = direct<g::SkinnedMeshRenderer::M::GetBlendShapeWeight>(skinned, 0);
    } else if (g::MeshFilter* filter = p.filter.live()) {
        out.mesh = asset(direct<g::MeshFilter::M::get_sharedMesh>(filter));
    }
    if (known.own_material) return;
    if (model_.source(part).material_index != 0 && toggle_.live()) {
        // Its display is the second material, and that one cannot be read without making a list of all.
        out.material = asset(toggle_->isOn() ? toggle_->mat_on().get() : toggle_->mat_off().get());
        return;
    }
    out.material = asset(direct<g::Renderer::M::GetSharedMaterial>(r));
}

std::string_view LiveObject::text(int part) {
    PartRef& p = parts_[size_t(part)];
    g::TMP_Text* label = p.label.live();
    if (!label) return {};
    il2::String* now = label->get_text();
    if (now != p.said.get()) {
        p.said = now;
        p.text = il2::to_utf8(now);
    }
    return p.text;
}

// ---- rounds

void LiveObject::find_rounds() {
    const Scripts& s = model_.scripts();
    const auto add = [&](At at, il2::Object* holder, int index = 0) { rounds_.push_back({at, index, holder, {}, {}}); };
    if (s.firearm) {
        auto* gun = il2::get_component<g::FirearmBase>(object_);
        if (auto* revolver = il2::try_cast<g::Revolver>(gun)) {
            g::Revolver_RevolverCylinder* cylinder = revolver->cylinder();
            if (cylinder && cylinder->chambers())
                for (g::Chamber* c : *cylinder->chambers()) add(At::Chamber, c);
        } else if (gun) {
            if (auto* barrels = gun->GetBarrels())
                for (g::Barrel* b : *barrels) add(At::Chamber, b ? b->chamber().get() : nullptr);
        }
        if (auto* automatic = il2::try_cast<g::SelfLoadingFirearm>(gun); automatic && automatic->bolts()) {
            for (int b = 0; b < automatic->bolts()->get_Count(); b++) {
                g::CyclicBolt* bolt = automatic->bolts()->get_Item(b);
                if (!bolt || !bolt->breeches()) continue;
                for (int k = 0; k < bolt->breeches()->get_Count(); k++) add(At::Bolt, bolt->breeches()->get_Item(k));
            }
        } else if (auto* by_hand = il2::try_cast<g::BoltActionFirearm>(gun); by_hand && by_hand->boltAction() && by_hand->boltAction()->breeches()) {
            for (g::BoltAction_BoltActionBreech* b : *by_hand->boltAction()->breeches()) add(At::HandBolt, b);
        }
    }
    if (s.lifter)
        if (auto* lifter = own<g::MagazineCarrierLifter>(object_); lifter && lifter->roundCarriers())
            for (g::MagazineCarrierLifter_RoundCarrier* c : *lifter->roundCarriers()) add(At::Lifter, c);
    if (s.clip)
        if (auto* clip = il2::get_component<g::StripperClip>(object_))
            for (int i = 0; i < clip->_capacity(); i++) add(At::Clip, clip, i);
    if (s.loader)
        if (auto* loader = il2::get_component<g::RevolverSpeedloader>(object_); loader && loader->_roundSlots())
            for (g::RevolverSpeedloader_RoundSlot* slot : *loader->_roundSlots()) add(At::Slot, slot);
}

g::RoundDisplay* LiveObject::display_of(const RoundPlace& p) const {
    il2::Object* o = p.holder;
    if (o == nullptr) return nullptr;
    switch (p.at) {
        case At::Chamber: return reinterpret_cast<g::Chamber*>(o)->roundDisplay();
        case At::Bolt: return reinterpret_cast<g::CyclicBolt_Breech*>(o)->roundDisplay();
        case At::HandBolt: return reinterpret_cast<g::BoltAction_BoltActionBreech*>(o)->roundDisplay();
        case At::Lifter: return reinterpret_cast<g::MagazineCarrierLifter_RoundCarrier*>(o)->roundDisplay();
        case At::Slot: return reinterpret_cast<g::RevolverSpeedloader_RoundSlot*>(o)->_roundDisplay();
        case At::Clip: {
            auto* displays = reinterpret_cast<g::StripperClip*>(o)->_roundDisplays().get();
            return displays && p.index < displays->size() ? (*displays)[p.index].get() : nullptr;
        }
    }
    return nullptr;
}

g::Transform* LiveObject::transform_of(g::RoundDisplay* display) {
    auto* objects = display ? display->gameObjects().get() : nullptr;
    g::GameObject* first = objects && objects->size() > 0 ? (*objects)[0].get() : nullptr;
    return alive(first) ? first->get_transform() : nullptr;
}

void LiveObject::rounds(std::span<RoundState> out) {
    for (size_t i = 0; i < std::min(rounds_.size(), out.size()); i++) {
        RoundPlace& p = rounds_[i];
        g::RoundDisplay* display = display_of(p);
        // The game leaves the display of an empty chamber where it is, without data and switched off.
        if (display == nullptr || !display->_data()) continue;
        if (display != p.display.get() || !p.transform.live()) {
            p.display = display;
            p.transform = transform_of(display);
        }
        if (!p.transform.live()) continue;
        const Shell shell = shell_of(display->_data());
        out[i] = {shell.type, shell.fired, seen_from_item(p.transform)};
    }
}

bool LiveObject::leaves(g::CyclicBolt_Breech* breech, int& place, RoundState& round) const {
    for (size_t i = 0; i < rounds_.size(); i++) {
        if (rounds_[i].at != At::Bolt || rounds_[i].holder.get() != reinterpret_cast<il2::Object*>(breech)) continue;
        auto* inside = breech->roundHolder() ? breech->roundHolder()->_rounds().get() : nullptr;
        g::Transform* from = breech->breechTransform();
        if (!breech->controllingRound() || !inside || inside->size() == 0 || !alive(from)) return false;
        const Shell shell = shell_of((*inside)[0]);
        place = int(i);
        round = {shell.type, shell.fired, seen_from_item(from)};
        return shell.fired;
    }
    return false;
}

void LiveObject::stack(int index, StackNow& out) {
    g::Magazine* m = magazines_[size_t(index)].live();
    if (!m || !m->roundHolder() || !m->roundHolder()->_rounds()) return;
    il2::List<g::RoundData*>& rounds = *m->roundHolder()->_rounds();
    const int shown = std::min(rounds.size(), m->maxVisibleRounds());
    for (int i = 0; i < shown; i++) out.shells.push_back(shell_of(rounds[i]));
    g::MagazineWell* well = m->currentMagazineWell();
    out.enclosed = m->isInternal() || (alive(well) && well->_magazineLocked());

    // While a hand pushes a round in, the game moves the first display by itself.
    g::RoundInsertAnimator* inserting = m->insertAnimator();
    auto* displays = m->roundDisplays().get();
    if (shown == 0 || !inserting || !inserting->playing_backing() || inserting->insertT_backing() >= 1 || !displays || displays->size() == 0) return;
    g::RoundDisplay* first = (*displays)[0];
    if (!first || inserting->display().get() != first) return;
    if (g::Transform* t = transform_of(first)) {
        out.top_moves = true;
        out.top = seen_from_item(t);
    }
}

void LiveObject::seats(int stack, size_t count, std::vector<Pose>& out) {
    g::Magazine* m = magazines_[size_t(stack)].live();
    // Where they belong, not where they are: the spring moves them there, and a bolt presses them down a little.
    auto* poses = m ? m->currentPoses().roundPoses.get() : nullptr;
    for (int i = 0; poses && i < std::min(int(count), poses->size()); i++) out.push_back({(*poses)[i].position, (*poses)[i].rotation});
}

// ---- everything else

Vec4 LiveObject::Vector::read(g::Material* m) {
    if (id == 0) {
        id = g::Shader::PropertyToID(name);
        if (!m->HasProperty(id)) id = -1;
    }
    return id == -1 ? Vec4{} : direct<g::Material::M::GetVector_Int32>(m, id);
}

void LiveObject::look(LookState& out) {
    // What is stored is switched off, and the game shows only its meshes in the holster. It shines again as soon as he has drawn it.
    if (laser_.live()) out.laser = laser_->laserEnabled() && il2::fast::active_in_hierarchy(object_.live());
    if (tech_.live()) out.activated = tech_->Activated_backing();
    if (sight_.live()) {
        // Made when the sight wakes up.
        if (g::Material* lens = sight_->_internal_matInstance(); alive(lens)) {
            Sight s;
            s.reticle = u8(std::max(0, sight_->_reticleIndex()));
            s.color = u8(std::max(0, sight_->_reticleColorIndex()));
            s.intensity = u8(std::max(0, sight_->_reticleIntensityIndex()));
            s.place = reticle_place_.read(lens);
            s.edge = reticle_edge_.read(lens);
            out.sight = s;
        }
    }
    if (flag_.live()) {
        if (const int number = flag_->_textureIndex(); number != flag_number_) {
            auto* flags = g::Flagtachment::_flags().get();
            g::FlagtachmentFlag* flag = flags && number >= 0 && number < flags->size() ? (*flags)[number].get() : nullptr;
            flag_name_ = flag ? il2::to_utf8(flag->RefId()._refId) : std::string();
            flag_number_ = number;
        }
        out.flag = flag_name_;
    }
    if (box_.live()) {
        g::StoreBox_BoxShape* shape = box_->activeShape();
        g::MeshRenderer* side = shape ? shape->renderer().get() : nullptr;  // known since its picture was put on
        const Item contents = content::index_of(box_->contents().get());
        g::Material* print = alive(side) ? direct<g::Renderer::M::GetSharedMaterial>(side) : nullptr;
        if (contents != kNoItem && alive(print)) out.decal = Decal{contents, decal_place_.read(print)};
    }
}

}  // namespace coop::ghost::glue
