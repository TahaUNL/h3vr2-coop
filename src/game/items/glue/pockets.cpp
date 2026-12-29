// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/Player_WearableSlots.hpp"
#include "gen/Footlong/Pocket.hpp"
#include "gen/Footlong/WearableSlot.hpp"
#include "gen/UnityEngine.CoreModule/Bounds.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Material.hpp"
#include "gen/UnityEngine.CoreModule/Mesh.hpp"
#include "gen/UnityEngine.CoreModule/MeshFilter.hpp"
#include "gen/UnityEngine.CoreModule/Renderer.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "il2/fast.hpp"
#include "il2/il2.hpp"

#include "game/items/glue/pockets.hpp"

#include <algorithm>
#include <utility>

#include "base/mutation.hpp"
#include "game/bodies/bodies.hpp"
#include "game/items/items.hpp"
#include "game/local_player.hpp"
#include "il2/guard.hpp"

namespace coop::items {

namespace g = ::game;

namespace {

constexpr u8 kSlots[] = {local::kBelt, local::kChest, local::kShoulder};
constexpr int kMadeInAFrame = 2;    // somebody comes in with a full belt and a full vest
constexpr float kBesideIt = 0.15f;  // metres. One thing hangs in the middle of its pocket, the first of a handful up to 9 cm beside it
// The belt that lends its holster to the back, and the name of that pocket.
constexpr std::string_view kLender = "extref://footlong.base/Item/Belt_Tac_Rookie", kLent = "R0";

Circles* g_circles = nullptr;

/// For guards. It is never switched off: a pocket that cannot be drawn must not take the things along.
Feature& feature() {
    static Feature one = [] {
        Feature f{"items"};
        f.trip_seconds = 0;
        return f;
    }();
    return one;
}

/// So much higher the game puts what somebody wears who plays sitting, out of his lap (WearableSlot.UpdateWearTransform).
float lifted_for_who_sits(u8 slot) {
    if (slot == local::kShoulder || COOP_MUT("nobody_sits")) return 0;
    g::Player* rig = local::rig();
    g::Player_WearableSlots* all = rig ? rig->wearableSlots().get() : nullptr;
    g::WearableSlot* one = !all ? nullptr : slot == local::kBelt ? all->belt().get() : all->chest().get();
    return il2::alive(one) ? one->seatedModeHeightOffset() : 0;
}

Circle circle_of(g::Pocket* pocket, const Pose& origin) {
    Circle c;
    c.pocket = pocket;
    g::Renderer* drawn = pocket->pocketRenderer();
    if (!il2::alive(drawn)) return c;
    g::Transform* t = drawn->get_transform();
    const Pose stands = il2::fast::pose(t);
    c.shape = drawn->get_gameObject();
    c.at = relative(origin, stands);
    c.scale = il2::fast::lossy_scale(t);
    c.size.hook = relative(stands, il2::fast::pose(pocket->get_transform())).p;
    auto* filter = il2::get_component<g::MeshFilter>(drawn);
    if (g::Mesh* mesh = filter ? filter->get_sharedMesh() : nullptr; il2::alive(mesh)) {
        const g::Bounds b = mesh->get_bounds();
        c.size.middle = scale(b.m_Center, c.scale), c.size.half = scale(b.m_Extents, c.scale);
    }
    return c;
}

Circle again(const Circle& c) { return {c.shape.get(), c.pocket.get(), c.at, c.scale, c.size}; }

g::Material* material(const Circle& c, Paint paint) {
    switch (paint) {
        case Paint::Copies: return c.pocket->spawnLockedPocketMat();
        case Paint::Locked: return c.pocket->magnetPocketMat();
        case Paint::Plain: break;
    }
    return il2::get_component<g::Renderer>(c.shape.get())->get_sharedMaterial();
}

}  // namespace

std::vector<Circle> circles_of(g::GameObject* worn) {
    std::vector<Circle> all;
    const Pose origin = il2::fast::pose(worn->get_transform());
    for (g::Pocket* pocket : *il2::get_components<g::Pocket>(worn, il2::kChildren | il2::kInactiveToo)) all.push_back(circle_of(pocket, origin));
    return all;
}

namespace {
struct Back {
    content::Prefab lender;
    bool asked = false, looked = false;
    Circle circle;
};
Back& the_back() {
    static Back& back = *new Back;  // a few kilobytes, so it stays between two sessions
    return back;
}
}  // namespace

void give_the_lender_back() { the_back() = {}; }

const Circle* circle_of_the_back() {
    Back& back = the_back();
    if (const content::Index belt = back.asked ? content::kNone : content::index_of(kLender); belt != content::kNone) back.lender = content::Prefab(belt, content::Role::Worn), back.asked = true;
    if (!back.looked && back.lender.ready()) {
        back.looked = true;
        for (Circle& c : circles_of(back.lender.get()))
            if (c.shape.get() && il2::to_utf8(c.pocket->tag()) == kLent) c.at.p = {}, back.circle = std::move(c);
    }
    return back.circle.shape.live() ? &back.circle : nullptr;
}

void each_circle_on(PeerId who, const std::function<void(const Seen&)>& f) {
    if (g_circles) g_circles->each(who, f);
}

// ---- all of them

Circles::Circles() { g_circles = this; }
Circles::~Circles() {
    clear();
    g_circles = nullptr;
}

int Circles::piece_of(u8 slot) {
    for (int i = 0; i < kPieces; i++)
        if (kSlots[i] == slot) return i;
    return -1;
}

Circles::One* Circles::find(PeerId who, u8 at, u8 pocket) {
    const int piece = piece_of(at);
    if (piece < 0 || who >= friends_.size()) return nullptr;
    std::vector<One>& all = friends_[who].pieces[size_t(piece)].pockets;
    if (COOP_MUT("every_pocket_is_the_first")) pocket = 0;
    return pocket < all.size() ? &all[pocket] : nullptr;
}

/// Null too while he changes his clothes: what he wears is told apart from what is in it.
const Circles::One* Circles::holds(const Place& p, Vec3 hook) const {
    const One* o = const_cast<Circles*>(this)->find(p.who, p.at, p.pocket);
    if (!o) return nullptr;
    const float lift = friends_[p.who].pieces[size_t(piece_of(p.at))].lift;
    return distance(o->model.at.point(o->model.size.hook) + Vec3{0, lift, 0}, hook) < kBesideIt ? o : nullptr;
}

void Circles::full(const Place& p, Vec3 hook, Vec3 moved, bool near) {
    One* o = const_cast<One*>(holds(p, hook));
    if (!o) return;
    // For a moment two can be told to be in one pocket: one has not gone yet when the next one comes.
    o->near = near || (o->told == frame_ && o->near);
    if (std::exchange(o->told, frame_) == frame_) return;
    o->moved = moved;
    o->copies = p.copies;
    o->holds_locked = p.locked();
}

void Circles::lock(PeerId who, u8 at, u8 pocket) {
    if (One* o = find(who, at, pocket)) o->locked = frame_;
}

u32 Circles::around(const Place& p, Vec3 hook) const {
    const One* o = holds(p, hook);
    return o ? o->number : 0;
}

void Circles::box(const Place& p, Vec3 hook, Vec3& low, Vec3& high) const {
    const One* o = holds(p, hook);
    if (!o) return;
    const float lift = friends_[p.who].pieces[size_t(piece_of(p.at))].lift;
    const Pose beside = relative(p.pose, {o->model.at.p + Vec3{0, lift, 0}, o->model.at.q});
    const Vec3 middle = o->model.size.middle, half = o->model.size.half;
    low = {1e9f, 1e9f, 1e9f}, high = -low;
    for (int i = 0; i < 8; i++) {
        const Vec3 c = beside.point(middle + Vec3{i & 1 ? half.x : -half.x, i & 2 ? half.y : -half.y, i & 4 ? half.z : -half.z});
        low = {std::min(low.x, c.x), std::min(low.y, c.y), std::min(low.z, c.z)};
        high = {std::max(high.x, c.x), std::max(high.y, c.y), std::max(high.z, c.z)};
    }
}

void Circles::each(PeerId who, const std::function<void(const Seen&)>& f) const {
    if (who >= friends_.size() || !friends_[who].seen) return;
    for (const Piece& piece : friends_[who].pieces)
        for (const One& o : piece.pockets)
            if (g::GameObject* shown = o.object.live()) f({shown, il2::fast::pose(o.stands.get()), 1});
}

int Circles::count() const {
    int n = 0;
    for (const Friend& f : friends_)
        for (const Piece& piece : f.pieces)
            for (const One& o : piece.pockets) n += f.seen && o.object.get();
    return n;
}

// ---- in every frame

void Circles::show(float dt) {
    int left = kMadeInAFrame;
    for (size_t who = 0; who < friends_.size(); who++) {
        Friend& f = friends_[who];
        if (!f.there && !bodies::other(PeerId(who))) continue;
        if (f.pause > 0) {
            f.pause -= dt;
            continue;
        }
        if (guard(feature(), "show the pockets of a friend", [&] { show(f, PeerId(who), dt, left); })) continue;
        guard(feature(), "take the pockets of a friend away", [&] { take_away(f); });
        f.pause = float(1 << std::min(f.troubles++, 6));
    }
    frame_++;
}

void Circles::show(Friend& f, PeerId who, float dt, int& left) {
    const bodies::RemotePlayer* he = COOP_MUT("pockets_of_friends_are_not_seen") ? nullptr : bodies::other(who);
    if (!he) {
        if (f.there) take_away(f);
        return;
    }
    if (f.root.get() && !f.root.live()) take_away(f);  // the scene can end without a word
    f.there = true;
    for (int i = 0; i < kPieces; i++)
        if (kSlots[i] != local::kShoulder) wear(f.pieces[size_t(i)], bodies::worn(who, kSlots[i]));

    Pose link;
    const bool seen = he->shown && !he->comes && (!he->silent || COOP_MUT("who_is_away_shows_his_pockets")) && bodies::part_pose(who, bodies::kTorso, link);
    if (!seen) {
        f.back = false;
        if (std::exchange(f.seen, false)) il2::fast::set_active(f.root, false);
        return;
    }
    // The handles of what he has come one frame after him, and only they know where the circles of full pockets hang.
    if (!std::exchange(f.back, true) && !COOP_MUT("circles_come_before_their_things")) return;
    if (!f.root.get()) {
        f.root = g::GameObject::New("coop circles");
        f.stands = f.root->get_transform();
    }
    il2::fast::set_pose(f.stands, link);
    if (!std::exchange(f.seen, true)) {
        il2::fast::set_active(f.root, true);
        for (Piece& piece : f.pieces)
            for (One& o : piece.pockets) o.glide = {};
    }
    for (int i = 0; i < kPieces; i++) {
        Piece& piece = f.pieces[size_t(i)];
        Pose slot;
        if (!piece.looked && left > 0 && bodies::part_pose(who, bodies::kSlots + kSlots[i], slot) && look(piece, kSlots[i], relative(link, slot))) left = 0;
        if (const float lift = he->sits ? lifted_for_who_sits(kSlots[i]) : 0; lift != piece.lift) piece.lift = lift, settle(piece, kSlots[i]);
        for (One& o : piece.pockets) {
            if (!o.object.get()) {
                if (left <= 0 || !o.model.shape.live() || (o.told != frame_ && COOP_MUT("empty_pockets_are_not_seen"))) continue;
                make(o, f.stands);
                if (!COOP_MUT("all_circles_at_once")) left--;
            }
            draw(piece, o, dt);
        }
    }
}

void Circles::wear(Piece& piece, content::Index item) {
    if (item == piece.item) return;
    for (One& o : piece.pockets)
        if (g::GameObject* object = o.object.live(); object && !COOP_MUT("old_pockets_stay")) il2::destroy(object);
    piece = {};
    piece.item = item;
    if (item != content::kNone) piece.prefab = content::Prefab(item, content::Role::Worn);
}

bool Circles::look(Piece& piece, u8 slot, const Pose& slot_on_him) {
    std::vector<Circle> all;
    if (slot == local::kShoulder) {
        const Circle* back = COOP_MUT("the_back_has_no_circle") ? nullptr : circle_of_the_back();
        if (!back) return false;
        all.push_back(again(*back));
    } else {
        if (!piece.prefab.ready()) return false;
        all = circles_of(piece.prefab.get());
    }
    piece.looked = true;
    piece.pockets.resize(all.size());
    for (size_t i = 0; i < all.size(); i++) {
        One& o = piece.pockets[i];
        o.at = slot_on_him * all[i].at;
        o.model = std::move(all[i]);
    }
    settle(piece, slot);
    return true;
}

/// Where the empty ones hang: moved to his clothes like what hangs in the others, by their own size.
void Circles::settle(Piece& piece, u8 slot) {
    for (One& o : piece.pockets) o.empty = COOP_MUT("empty_pockets_hang_where_the_game_has_them") ? Vec3{} : to_his_clothes(o.model.size, {o.at.p + Vec3{0, piece.lift, 0}, o.at.q}, slot);
}

void Circles::make(One& o, g::Transform* on) {
    o.object = il2::instantiate(o.model.shape.get(), on);
    o.stands = o.object->get_transform();
    o.number = ++made_;
    o.paint = Paint::Plain;
    o.glide = {};
    il2::fast::set_local_rotation(o.stands, o.at.q);
    // The game's hand looks at sixteen shapes at most. The box of the handle is made as large as this one instead.
    for (g::Collider* c : *il2::get_components<g::Collider>(o.object, il2::kChildren | il2::kInactiveToo))
        if (!COOP_MUT("pockets_count_twice")) c->set_enabled(false);
}

void Circles::draw(Piece& piece, One& o, float dt) {
    const bool full = o.told == frame_;
    if (o.glide.step(dt, Vec3{0, piece.lift, 0} + (full ? o.moved : o.empty), full && o.near && !COOP_MUT("pockets_of_friends_do_not_answer"))) {
        il2::fast::set_local_position(o.stands, o.at.p + o.glide.moved());
        il2::fast::set_local_scale(o.stands, o.model.scale * o.glide.size());
    }
    const Paint now = paint(full && o.copies, (full && o.holds_locked) || o.locked == frame_);
    if (now == o.paint) return;
    o.paint = now;
    if (g::Material* m = material(o.model, now); il2::alive(m)) il2::get_component<g::Renderer>(o.object.get())->set_sharedMaterial(m);
}

// ---- their end

void Circles::take_away(Friend& f) {
    g::GameObject* root = f.root.live();
    const int troubles = f.troubles;
    f = {};
    f.troubles = troubles;
    if (root) il2::destroy(root);
}

void Circles::clear() {
    for (Friend& f : friends_)
        if (f.there) guard(feature(), "take the pockets of a friend away", [&] { take_away(f); });
}

void Circles::forget() {
    for (Friend& f : friends_) f = {};
}

}  // namespace coop::items
