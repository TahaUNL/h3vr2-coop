#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.Definitions/ItemDefProperty.hpp"
#include "gen/Footlong.Content.Definitions/ItemSosigWearableDef.hpp"
#include "gen/Footlong.Content.Definitions/ItemWearableDef.hpp"
#include "gen/Footlong/GrabPoint.hpp"
#include "gen/Footlong/InstanceRandomSeed.hpp"
#include "gen/Footlong/PlayerWearableOccludable.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigDamageRenderer.hpp"
#include "gen/Footlong/SosigSkinner.hpp"
#include "gen/Footlong/SosigWearable.hpp"
#include "gen/Footlong/SosigWearableDamageTransfer.hpp"
#include "gen/Footlong/SosigWearable_HardAttach.hpp"
#include "gen/Footlong/SurfaceMaterial.hpp"
#include "gen/Footlong/Volume.hpp"
#include "gen/UnityEngine.CoreModule/Behaviour.hpp"
#include "gen/UnityEngine.CoreModule/Bounds.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Mesh.hpp"
#include "gen/UnityEngine.CoreModule/MeshFilter.hpp"
#include "gen/UnityEngine.CoreModule/Renderer.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"

#include "game/puppet/glue/common.hpp"

#include "game/puppet/glue/clothes.hpp"

#include <algorithm>
#include <utility>

#include "base/mutation.hpp"
#include "game/puppet/glue/passive.hpp"
#include "game/puppet/wardrobe.hpp"

namespace coop::puppet::glue {

namespace {

constexpr il2::SearchFlags kAll = il2::kChildren | il2::kInactiveToo;

/// The scripts without which a piece is no piece: what puts it on, draws it, stops a bullet and says what it is made of.
bool belongs(const il2::Object* script) {
    return il2::is<::game::SosigWearable>(script) || il2::is<::game::SosigSkinner>(script) ||
           il2::is<::game::SosigWearableDamageTransfer>(script) || il2::is<::game::SurfaceMaterial>(script) ||
           il2::is<::game::InstanceRandomSeed>(script);
}

/// On an enemy also the places where the game lets a hand grip it, with the room around each in which it counts: something can be taken
/// off him.
bool belongs_on_an_enemy(const il2::Object* script) {
    return belongs(script) || il2::is<::game::GrabPoint>(script) || il2::is<::game::Volume>(script);
}

/// In which slot of a player something is worn; -1: in none.
int slot_of(u16 item) {
    ::game::ItemDef* definition = content::item(item);
    ::game::ItemDefProperty* found = nullptr;
    if (!il2::alive(definition) || !definition->TryGetProperty(il2::type_object<::game::ItemWearableDef>(), found)) return -1;
    return int(il2::cast<::game::ItemWearableDef>(found)->slot_());
}

/// My eyes are in the head of my own body. Its skin is not drawn from inside, clothes are, from both sides.
bool stands_around_my_eyes(::game::GameObject* piece) {
    constexpr float kCollar = 0.06f;  // above the neck: far below the eyes, and out of sight until I look straight down
    for (::game::SosigSkinner* s : *il2::get_components<::game::SosigSkinner>(piece, kAll)) {
        auto* filter = il2::get_component<::game::MeshFilter>(s);
        ::game::Mesh* cloth = filter ? filter->get_sharedMesh() : nullptr;
        if (!il2::alive(cloth)) continue;
        const ::game::Bounds size = cloth->get_bounds();  // of the figure as it stands
        if (size.m_Center.y + size.m_Extents.y > kNeck + kCollar) return true;
    }
    return false;
}

}  // namespace

void Clothes::want(std::span<const u16> items) {
    std::vector<u16> worn;
    for (const Piece& p : pieces_) worn.push_back(p.item);
    const std::vector<int> from = match_clothes(worn, items);
    std::vector<Piece> next(items.size());
    for (size_t i = 0; i < items.size(); i++) {
        if (from[i] >= 0) next[i] = std::exchange(pieces_[size_t(from[i])], Piece{});
        next[i].item = items[i];
    }
    for (Piece& p : pieces_)
        if (p.object || p.ghost) old_.push_back(std::move(p));
    pieces_ = std::move(next);
    changed_ = true;
}

bool Clothes::step() {
    if (!old_.empty()) {
        Piece p = std::move(old_.back());
        old_.pop_back();
        take_off(p);
        return false;
    }
    for (Piece& p : pieces_) {
        if (p.settled) continue;
        // One bad hat is no reason to have no body.
        Fit fit = Fit::Never;
        guard(g_clothes, "a piece of clothing", [&] { fit = put_on(p); });
        if (fit == Fit::Never) {
            COOP_WARN("puppet: %s cannot be worn", std::string(content::ref_id(p.item)).c_str());
            if (::game::GameObject* half = p.object.live()) il2::fast::set_active(half, false), il2::destroy(half);
            p.object.reset();
            p.worn.reset();
            p.ghost.reset();
        }
        p.settled = fit != Fit::Waits;
        if (fit == Fit::On && !enemys()) p.slot = slot_of(p.item);
        return false;
    }
    if (std::exchange(changed_, false)) guard(g_clothes, "what clothes cover", [&] { cover(); });
    if (std::exchange(settings_, false))
        if (::game::SosigDamageRenderer* paint = body_.paint()) guard(g_effects, "wounds on clothes", [&] { paint->UpdateSettings(); });
    return true;
}

Clothes::Fit Clothes::put_on(Piece& p) {
    if (p.item == content::kNone) return Fit::On;
    if (p.ghost) return hang_ghost(p);
    if (!std::exchange(p.asked, true)) p.prefab = content::Prefab(p.item, enemys() ? content::Role::Main : content::Role::SosigWorn);
    if (p.prefab.ready()) return wear(p, p.prefab.get());
    if (!p.prefab.failed()) return Fit::Waits;
    if (enemys()) return Fit::Never;
    // What a player wears has no form for a sosig when it is hard.
    p.ghost = std::make_unique<ghost::StaticGhost>(p.item);
    return hang_ghost(p);
}

Clothes::Fit Clothes::wear(Piece& p, ::game::GameObject* prefab) {
    ::game::SosigBody* body = body_.body();
    if (!body) return Fit::Never;
    ::game::GameObject* piece = sleeping_copy(prefab, "coop clothes");
    p.object = il2::Handle<::game::GameObject>(piece);
    // The game's own figure of a player listens to the slots of my player for this. Here his own clothes decide.
    if (!enemys())
        for (::game::PlayerWearableOccludable* o : *il2::get_components<::game::PlayerWearableOccludable>(piece, kAll))
            if (::game::Renderer* part = o->renderer(); il2::alive(part)) p.covered.push_back({il2::Handle<::game::GameObject>(part->get_gameObject()), int(o->occludingSlot())});
    if (!COOP_MUT("clothes_with_a_body")) strip(piece, enemys() ? belongs_on_an_enemy : belongs);
    // Asleep like all of a picture, until somebody gives them a handle.
    for (::game::GrabPoint* point : *il2::get_components<::game::GrabPoint>(piece, kAll)) point->set_enabled(false);
    auto* wearable = il2::get_component<::game::SosigWearable>(piece);
    if (!wearable) return Fit::Never;
    if (body_.spec().own && stands_around_my_eyes(piece) && !COOP_MUT("a_hood_over_my_eyes")) return Fit::Never;
    p.worn = il2::Handle<::game::SosigWearable>(wearable);
    // Awake finds its definition; the skinners have to be on before they are given a body, or they listen to it twice.
    wake(piece->get_transform(), body->get_transform());
    body_.add(piece);
    if ((!enemys() && !COOP_MUT("rigs_are_refused")) || !wearable->Def_backing()) {
        // On a player everything has a slot of its own, and most of his pieces no sosig ever wears. That two of them are in the same
        // place is no reason to refuse one: only sosigs ask for that.
        wearable->StartWearing(body);
    } else if (body->CanWear(wearable)) {
        body->WearWearable(wearable);
    } else {
        return Fit::Never;  // there is something else in its place
    }
    settings_ = true;
    for (::game::SosigSkinner* s : *il2::get_components<::game::SosigSkinner>(piece, kAll)) s->set_enabled(body_.shown());
    if (auto* rigid = wearable->hardAttaches().get())
        for (::game::SosigWearable_HardAttach* h : *rigid)
            if (h && il2::alive(h->attachObject().get())) set_layer(h->attachObject(), body_.layer());
    set_layer(piece, body_.layer());
    return Fit::On;
}

Clothes::Fit Clothes::hang_ghost(Piece& p) {
    if (p.ghost->failed()) return Fit::Never;
    if (!p.ghost->ready()) return Fit::Waits;
    std::array<::game::Transform*, kLinks> links{};
    for (int i = 0; i < kLinks; i++) links[size_t(i)] = body_.has_burst(i) || (body_.spec().own && i == kHead) ? nullptr : body_.transform(i);
    if (!p.ghost->attach(links, body_.layer())) return Fit::Waits;
    p.ghost->show(body_.shown());
    return Fit::On;
}

void Clothes::take_off(Piece& p) {
    p.ghost.reset();
    ::game::GameObject* piece = p.object.live();
    if (!piece) return;
    // Its hard parts hang on links: the game brings them back to it.
    if (::game::SosigBody* body = body_.body(); body && p.worn.live()) {
        if (enemys() && p.worn->Def_backing()) body->RemoveWearable(p.worn);
        else p.worn->StopWearing();
    }
    il2::fast::set_active(piece, false);
    il2::destroy(piece);
    body_.refresh();
}

/// The object, not its renderer: that one is switched with the whole body.
void Clothes::cover() {
    if (COOP_MUT("shirts_over_rigs")) return;
    for (const Piece& p : pieces_)
        for (const Covered& c : p.covered)
            if (::game::GameObject* part = c.part.live())
                il2::fast::set_active(part, std::none_of(pieces_.begin(), pieces_.end(), [&](const Piece& other) { return &other != &p && other.slot == c.by_slot; }));
}

::game::GameObject* Clothes::object(size_t index) const {
    return index < pieces_.size() && pieces_[index].settled ? pieces_[index].object.live() : nullptr;
}

void Clothes::show(bool on) {
    for (const Piece& p : pieces_)
        if (p.ghost && p.settled) p.ghost->show(on);
}

}  // namespace coop::puppet::glue
