// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/IStorage_ObjectStorage.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/Player_InherentPockets.hpp"
#include "gen/Footlong/Player_WearableSlots.hpp"
#include "gen/Footlong/Pocket.hpp"
#include "gen/Footlong/Storable.hpp"
#include "gen/Footlong/VirtualRigidbody.hpp"
#include "gen/Footlong/WearableSlot.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/fast.hpp"
#include "il2/il2.hpp"

#include "game/items/glue/seen.hpp"

#include <algorithm>
#include <utility>

#include "base/mutation.hpp"
#include "game/bodies/bodies.hpp"
#include "game/ghost/ghost.hpp"
#include "game/items/glue/grips.hpp"
#include "game/items/glue/holding.hpp"
#include "game/items/glue/module.hpp"
#include "game/items/glue/pictures.hpp"
#include "game/items/glue/sizes.hpp"
#include "game/local_player.hpp"
#include "mod/module.hpp"

namespace coop::items {

namespace g = ::game;
namespace app = mod::app;

namespace {

constexpr float kPatience = 1;      // seconds: something whose size nobody knows by then hangs where the game has it
constexpr size_t kMost = 12;        // of one gun; more of them do not make it any thicker
constexpr float kSame = 0.002f;     // metres: that much is no other place for something that is being moved to his clothes
constexpr float kSameTurn = 0.004f;  // half radians

bool same_place(const Pose& a, const Pose& b) {
    const Quat d{a.q.x - b.q.x, a.q.y - b.q.y, a.q.z - b.q.z, a.q.w - b.q.w};
    return distance_sq(a.p, b.p) < kSame * kSame && dot(d, d) < kSameTurn * kSameTurn;
}

g::GameObject* object_of(g::Transform* t) { return il2::direct<g::Component::M::get_gameObject>(t); }

}  // namespace

void OnMe::each(const See& f) {
    if (!local::rig()) return;
    // While nobody looked he can have changed what is in there, a magazine out of a gun that hangs on him.
    if (const u64 now = app::frame().number; std::exchange(last_, now) + 1 != now && !COOP_MUT("holsters_are_remembered")) clear();
    guard(errors_, "show what my hands hold", [&] { hands(f); });
    guard(errors_, "show the holsters of my belt", [&] { worn(worn_[0], local::kBelt, f); });
    guard(errors_, "show the holsters of my vest", [&] { worn(worn_[1], local::kChest, f); });
    guard(errors_, "show the holster on my back", [&] { back(f); });
}

void OnMe::clear() {
    for (Worn& w : worn_) w = {};
    back_ = {};
}

// ---- in his hands

void OnMe::objects_of(Thing thing) {
    tops_.clear();
    if (!assemble(things_, thing, assembly_)) return;
    for (const Body* item : assembly_.items) {
        if (g::Transform* t = item->transform.live()) tops_.push_back(t);
        if (g::VirtualRigidbody* barrel = item->barrel.live(); barrel && !COOP_MUT("open_barrels_are_not_seen")) tops_.push_back(barrel->get_transform());
    }
}

void OnMe::hands(const See& f) {
    for (Hand h : {kLeft, kRight}) {
        held_.clear();
        holding_.held(h, held_);
        for (Thing thing : held_) {
            objects_of(thing);
            for (g::Transform* t : tops_) f({object_of(t), il2::fast::pose(t), 1, true, u32(il2::fast::child_count(t))});
        }
    }
}

// ---- in his pockets

bool OnMe::find(int slot, Slot& out) {
    Pose there;
    if (!bodies::reflected(app::self(), bodies::kSlots + slot, there) || !bodies::reflected(app::self(), bodies::kTorso, out.link)) return false;
    out.slot = slot;
    out.moves = there * inverse(local::slot_pose(slot));
    return finite(out.moves) && finite(out.link);
}

void OnMe::worn(Worn& w, int slot, const See& f) {
    g::Player_WearableSlots* all = local::rig()->wearableSlots();
    g::WearableSlot* one = !all ? nullptr : slot == local::kBelt ? all->belt().get() : all->chest().get();
    g::GameObject* copy = il2::alive(one) ? one->wearingPrefabInst().get() : nullptr;
    if (!il2::alive(copy)) {
        if (w.copy.get()) w = {};
        return;
    }
    if (copy != w.copy.get()) {
        w = {};
        w.copy = copy;
        for (Circle& c : circles_of(copy)) w.pockets.emplace_back().circle = std::move(c);
    }
    Slot on_him;
    if (w.pockets.empty() || !find(slot, on_him)) return;
    for (Pocket& p : w.pockets) {
        g::Pocket* shows = p.circle.pocket.live();
        if (!shows) continue;
        g::GameObject* shape = p.circle.shape.live();
        // The game has painted it already.
        show(p, on_him, shows->virtualPocket() ? shows->virtualPocketSource().get() : shows, shows, shape ? on_him.moves * il2::fast::pose(shape->get_transform()) : Pose{}, nullptr, f);
    }
}

void OnMe::back(const See& f) {
    g::Player_InherentPockets* pockets = local::rig()->pockets();
    g::Pocket* sling = pockets ? pockets->rifleSling().get() : nullptr;
    Slot on_him;
    if (!il2::alive(sling) || !find(local::kShoulder, on_him)) return;
    if (!back_.circle.shape.live())
        if (const Circle* c = circle_of_the_back()) back_.circle = {c->shape.get(), c->pocket.get(), c->at, c->scale, c->size};
    g::Material* its = nullptr;
    if (back_.circle.shape.live() && !COOP_MUT("the_back_is_always_plain")) switch (paint(sling->m_spawnLocked() && g::Pocket::SpawnLockAllowed(), il2::alive(sling->m_harnessed().get()))) {
        case Paint::Plain: break;
        case Paint::Copies: its = back_.circle.pocket->spawnLockedPocketMat(); break;
        case Paint::Locked: its = back_.circle.pocket->magnetPocketMat(); break;
    }
    show(back_, on_him, sling, sling, on_him.moves * local::slot_pose(local::kShoulder) * back_.circle.at, its, f);
}

/// What is in a pocket now, and how large it is.
void OnMe::take_in(Pocket& p, g::Storable* stored) {
    const int pieces = stored && !COOP_MUT("stacks_are_remembered") ? il2::fast::child_count(stored->get_transform()) : 0;
    if (stored != p.stored.get() || pieces != p.pieces) {
        p.stored = stored;
        p.pieces = pieces;
        p.objects.clear();
        p.parts.clear();
        p.measured = false;
        p.waited = 0;
        p.known = false;
    }
    if (!stored) p.measured = true;
    if (p.measured) return;
    p.waited += app::frame().dt;
    p.parts.clear();
    p.known = false;
    group_.clear();
    const Thing thing = things_.of(stored);
    if (thing) things_.group(thing, group_);
    const Pose root = il2::fast::pose(stored->get_transform());
    if (p.objects.empty()) {
        objects_of(thing);
        for (g::Transform* t : tops_) p.objects.push_back({object_of(t), relative(root, il2::fast::pose(t))});
    }
    p.measured = !group_.empty();
    for (const Body* item : group_) {
        if (p.parts.size() == kMost) break;
        const Size* size = size_of(item->def);
        p.measured &= size != nullptr;
        p.parts.push_back({size, relative(root, il2::fast::pose(item->transform.get())), 1});
    }
    // What the pocket holds first is what the game has given its place.
    std::stable_partition(p.parts.begin(), p.parts.end(), [](const Hung& h) { return h.measures && length(h.at.p) < 1e-3f; });
    p.measured |= p.waited > kPatience;
}

/// `shape`: where its circle would be if nothing were moved to his clothes.
void OnMe::show(Pocket& p, const Slot& on_him, g::Pocket* real, g::Pocket* shows, const Pose& shape, g::Material* paint, const See& f) {
    g::Storable* stored = il2::alive(real) ? real->m_storage().storable.get() : nullptr;
    take_in(p, il2::alive(stored) && !left_behind(stored) ? stored : nullptr);
    if (!p.measured) return;
    stored = p.stored.live();

    Pose at = shape;
    float scale = 1;
    if (stored) {
        Pose world;
        if (!seen_in_pocket(shows, stored, world, scale)) world = local::slot_pose(on_him.slot);
        at = on_him.moves * world;
    }
    const Pose on_the_link = relative(on_him.link, at);
    if (!p.known || scale != p.scale || !same_place(on_the_link, p.at)) {
        hung_.clear();
        for (const Hung& part : p.parts) hung_.push_back({part.measures, on_the_link * Pose{part.at.p * scale, part.at.q}, scale});
        if (COOP_MUT("my_image_wears_them_as_i_do")) p.moved = {};
        else if (stored) p.moved = to_his_clothes(hung_, on_him.slot);
        else p.moved = p.circle.shape.live() ? to_his_clothes(p.circle.size, on_the_link, on_him.slot) : Vec3{};
        p.at = on_the_link;
        p.scale = scale;
        p.known = true;
    }
    const Pose there{at.p + on_him.link.q * p.moved, at.q};
    for (const Object& one : p.objects)
        if (g::GameObject* object = one.object.live()) f({object, there * Pose{one.beside.p * scale, one.beside.q}, scale, false});
    // That of the back is loaded when it is first needed, and is in its place then at once.
    g::GameObject* circle = p.circle.shape.live();
    if (!circle || COOP_MUT("no_circles_in_the_mirror")) return;
    p.glide.step(app::frame().dt, p.moved, false);
    f({circle, {shape.p + on_him.link.q * p.glide.moved(), shape.q}, 1, true, 0, paint});
}

// ---- all of it

void ItemsModule::each_seen_on(rep::PeerId who, const std::function<void(const Seen&)>& f) {
    if (who == app::self()) return on_me.each(f);
    core.each_shown_on(who, [&](Picture* picture, Thing thing, bool hangs) {
        if (ghost::Ghost* ghost = picture ? static_cast<GamePicture*>(picture)->ghost() : nullptr) {
            // Its parts are made when they are first to be seen.
            if (g::Transform* t = ghost->transform()) f({object_of(t), ghost->pose(), 1, !hangs, u32(il2::fast::child_count(t))});
        } else if (const Body* body = port.things.find(thing)) {
            f({body->object.get(), il2::fast::pose(body->transform.get()), 1, !hangs});
        }
    });
    each_circle_on(who, f);
}

}  // namespace coop::items
