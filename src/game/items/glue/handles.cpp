// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/GrabPoint.hpp"
#include "gen/Footlong/InteractionHand.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/Volume.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/BoxCollider.hpp"
#include "gen/UnityEngine.PhysicsModule/CapsuleCollider.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "il2/fast.hpp"
#include "il2/il2.hpp"

#include "game/items/glue/handles.hpp"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "game/items/glue/grips.hpp"
#include "game/items/items.hpp"
#include "il2/guard.hpp"

namespace coop::items {

namespace g = ::game;

namespace {

constexpr int kLayer = 7;              // InteractionTrigger: touches nothing, and hands look for it
constexpr float kSmallest = 0.06f;     // metres: a round has to be found too
constexpr float kLargest = 1.5f;
constexpr Vec3 kUnknown{0.12f, 0.12f, 0.12f};
constexpr float kNear = 0.6f;  // metres: a hand that is further away than this from the middle of a thing does not look for it

std::vector<const Grip*>& grips() {
    static std::vector<const Grip*> all;
    return all;
}

/// For guards; it is never switched off.
Feature& feature() {
    static Feature one = [] {
        Feature f{"items"};
        f.trip_seconds = 0;
        return f;
    }();
    return one;
}

/// The point of a thing from which the game shall measure to a hand: on its longest side, not nearer to the ends than it is wide. From the middle
/// alone nobody could grip a rifle by its barrel while something small is about, and with half its length taken off, as it is done for a bag,
/// a rifle in front of somebody's chest would get every hand that reaches for a magazine on it.
Vec3 along(const Size& s, Vec3 hand) {
    const Vec3 h = s.half, off = hand - s.middle;
    const auto on = [](float half, float a, float b, float x) { return clamp(x, -std::max(half - std::max(a, b), 0.0f), std::max(half - std::max(a, b), 0.0f)); };
    if (h.x >= h.y && h.x >= h.z) return s.middle + Vec3{on(h.x, h.y, h.z, off.x), 0, 0};
    if (h.y >= h.z) return s.middle + Vec3{0, on(h.y, h.x, h.z, off.y), 0};
    return s.middle + Vec3{0, 0, on(h.z, h.x, h.y, off.z)};
}

}  // namespace

Grip::Grip(content::Index item, g::Transform* on) : item_(item), alone_(!on) {
    g::GameObject* object = g::GameObject::New("coop handle");
    object_ = object;
    // Asleep until it is complete: an Interactable that wakes up without its list throws.
    il2::fast::set_active(object, false);
    object->set_layer(kLayer);
    transform_ = object->get_transform();
    if (on) il2::fast::set_parent(transform_, on, false);
    body_ = il2::add_component<g::Rigidbody>(object);
    il2::fast::set_kinematic(body_, true);
    body_->set_useGravity(false);
    box_ = il2::add_component<g::BoxCollider>(object);
    // The game's own beam for distant things goes through it to what lies behind.
    box_->set_isTrigger(!COOP_MUT("handles_stand_in_the_way"));
    box_->set_size(kUnknown);
    grip_ = il2::add_component<g::Interactable>(object);
    if (!grip_->grabPoints()) grip_->grabPoints() = il2::List<g::GrabPoint*>::New();
    if (!grip_->holdingHands()) grip_->holdingHands() = il2::List<g::InteractionHand*>::New();
    grip_->twoHandGrabAllowed() = false;
    size_up();
    il2::fast::set_active(object, true);
    grips().push_back(this);
}

Grip::~Grip() {
    std::erase(grips(), this);
    if (!object_.live()) return;
    // Nothing that the game throws may leave a destructor.
    guard(feature(), "open the hand on a handle", [&] { let_go(); });
    guard(feature(), "take a handle away", [&] {
        il2::fast::set_active(object_, false);
        il2::destroy(object_.get());
    });
}

void Grip::size_up() {
    if (size_ || COOP_MUT("all_handles_are_small")) return;
    size_ = own_ ? &*own_ : size_of(item_);
    if (!size_) return;
    fit();
    // Nearness counts from a point to the hand, against the grab points of what lies around; place() moves it. One that hangs on something is
    // not placed, and is near everywhere in its box.
    measure_from(size_->middle);
    grip_->grabRadius() = alone_ && !COOP_MUT("rifles_take_every_hand") ? 0 : clamp(std::max({size_->half.x, size_->half.y, size_->half.z}), kSmallest / 2, kLargest / 2);
    // Else the second hand takes it out of the first one, which is empty then when the thing comes.
    grip_->twoHandGrabAllowed() = alone_ && size_->both_hands && !COOP_MUT("handles_are_for_one_hand");
}

void Grip::size_like(Vec3 box) {
    if (own_ || !object_.live() || COOP_MUT("long_boxes_have_short_handles")) return;
    own_.emplace().half = box * 0.5f;
    size_ = nullptr;
    size_up();
}

/// Where a hand finds it: around the thing, and around the pocket that is seen.
void Grip::fit(const Circles* circles) {
    const auto within = [](float half) { return clamp(half, kSmallest / 2, kLargest / 2); };
    const Vec3 half{within(size_->half.x), within(size_->half.y), within(size_->half.z)};
    Vec3 low = size_->middle - half, high = size_->middle + half;
    if (circles && around_) {
        Vec3 a = low, b = high;
        circles->box(*pocket_, hook(), a, b);
        low = {std::min(low.x, a.x), std::min(low.y, a.y), std::min(low.z, a.z)}, high = {std::max(high.x, b.x), std::max(high.y, b.y), std::max(high.z, b.z)};
    }
    box_->set_center((low + high) * 0.5f);
    box_->set_size(high - low);
}

void Grip::measure_from(Vec3 point) {
    if (distance(point, felt_) < 1e-3f) return;
    felt_ = point;
    body_->set_centerOfMass(point);
}

void Grip::place(const Pose& at) {
    if (!object_.live() || !finite(at)) return;
    size_up();
    il2::fast::set_pose(transform_, at);
    // The hand looks for the body, and the engine tells it only with the next step.
    il2::fast::set_position(body_, at.p);
    il2::fast::set_rotation(body_, at.q);
    if (!size_) return;
    if (pocket_ && pocket_->at != local::kShoulder) return measure_from(size_->hook * pocket_->scale);
    const local::Player& me = local::player();
    const Vec3 middle = at.point(size_->middle);
    const Vec3 hand = me.hand[distance_sq(me.hand[local::kLeft].palm, middle) < distance_sq(me.hand[local::kRight].palm, middle) ? local::kLeft : local::kRight].palm;
    if (me.there && distance(hand, middle) < kNear + length(size_->half)) measure_from(along(*size_, inverse(at).point(hand)));
}

void Grip::hangs(const Place* pocket, Vec3 moved) {
    if (!object_.live()) return;
    size_up();
    if (!size_ || (!pocket && !pocket_)) return;
    // Its box is made anew when it is somewhere else.
    if (around_ && !(pocket && pocket->same_as(*pocket_))) around_ = 0, fit();
    if (pocket) pocket_ = *pocket;
    else pocket_.reset();
    moved_ = moved;
}

/// An empty hand of my player is there, as Pocket.Update asks. Interactable.hoverCount does not say it: a hand that closes around something is
/// taken off that count twice.
bool Grip::hovered() const {
    if (COOP_MUT("hovering_hands_are_counted")) return grip_->hoverCount() > 0;
    for (local::Hand h : {local::kLeft, local::kRight})
        if (g::InteractionHand* hand = local::hand(h); hand && is(hand->HoveringInteractable_backing().get())) return true;
    return false;
}

void Grip::fill(Circles& circles) const {
    if (pocket_ && object_.live()) circles.full(*pocket_, hook(), moved_, hovered());
}

void Grip::reach_around(const Circles& circles) {
    if (!object_.live()) return;
    const u32 now = pocket_ ? circles.around(*pocket_, hook()) : 0;
    if (std::exchange(around_, now) != now) fit(&circles);
}

void Grip::forget() {
    object_.reset();
    pocket_.reset();
}

bool Grip::is(const g::Interactable* held) const { return held && held == grip_.get(); }

std::optional<local::Hand> Grip::held_by() const {
    if (!object_.live()) return std::nullopt;
    for (local::Hand h : {local::kLeft, local::kRight})
        if (is(in(local::hand(h)))) return h;
    return std::nullopt;
}

void Grip::let_go() {
    for (local::Hand h : {local::kLeft, local::kRight})
        if (object_.live() && is(in(local::hand(h)))) open(local::hand(h));
}

void Grip::grip_at(g::GameObject* piece) {
    if (!grip_.live() || !il2::alive(piece) || COOP_MUT("handles_count_from_their_middle")) return;
    for (g::GrabPoint* point : *il2::get_components<g::GrabPoint>(piece, il2::kChildren | il2::kInactiveToo)) {
        // Some count only near them, in a room of their own. Where that is missing the game would throw in every frame with a hand near it.
        if (!il2::alive(point->grabVolume().get())) point->useGrabVolume() = false;
        point->set_enabled(true);
        if (point->parentInteractables()) point->parentInteractables()->Add(grip_);
        grip_->grabPoints()->Add(point);
    }
}

void Grip::be_like_the_real_one(bool on) {
    if (!object_.live() || like_it_ == on || COOP_MUT("weapons_are_found_from_afar")) return;
    if (!on) {
        if (held_by()) return;  // by one of its points
        for (const auto& one : copied_) il2::destroy(one.live());
        copied_.clear();
        grip_->grabPoints()->Clear();
        box_->set_enabled(true);
        real_.reset();
        like_it_ = false;
        return;
    }
    if (!real_) real_.emplace(item_);
    if (!real_->ready()) return;
    like_it_ = true;
    g::Transform* root = real_->get()->get_transform();
    const auto stand_like = [&](g::GameObject* copy, g::Transform* original) {
        copied_.emplace_back(copy);
        il2::fast::set_local_pose(copy->get_transform(), relative(il2::fast::pose(root), il2::fast::pose(original)));
        il2::fast::set_local_scale(copy->get_transform(), il2::fast::lossy_scale(original));
    };
    for (g::GrabPoint* point : *il2::get_components<g::GrabPoint>(real_->get(), il2::kChildren | il2::kInactiveToo)) {
        if (!point->get_enabled()) continue;
        g::GameObject* copy = il2::instantiate(point->get_gameObject(), transform_.get());
        stand_like(copy, point->get_transform());
        auto* one = il2::get_component<g::GrabPoint>(copy);
        // These two still speak of the prefab.
        one->parentInteractables() = il2::List<g::Interactable*>::New();
        one->useGrabVolume() = false;
    }
    grip_at(object_);
    // All weapons are made of boxes and capsules. What is not, the cells of ammunition, keeps the box around all of it.
    if (COOP_MUT("weapons_are_a_box")) return;
    for (g::Collider* part : *il2::get_components<g::Collider>(real_->get(), il2::kChildren | il2::kInactiveToo)) {
        auto* box = il2::try_cast<g::BoxCollider>(part);
        auto* capsule = box ? nullptr : il2::try_cast<g::CapsuleCollider>(part);
        if ((!box && !capsule) || part->get_isTrigger() || !part->get_enabled()) continue;
        g::GameObject* copy = g::GameObject::New("coop handle shape");
        copy->set_layer(kLayer);
        il2::fast::set_parent(copy->get_transform(), transform_, false);
        stand_like(copy, part->get_transform());
        if (box) {
            auto* shape = il2::add_component<g::BoxCollider>(copy);
            shape->set_isTrigger(true);
            shape->set_center(box->get_center());
            shape->set_size(box->get_size());
        } else {
            auto* shape = il2::add_component<g::CapsuleCollider>(copy);
            shape->set_isTrigger(true);
            shape->set_center(capsule->get_center());
            shape->set_radius(capsule->get_radius());
            shape->set_height(capsule->get_height());
            shape->set_direction(capsule->get_direction());
        }
        box_->set_enabled(false);
    }
}

bool Grip::is_one(const g::Interactable* held) {
    return !COOP_MUT("handles_of_others_count") && std::any_of(grips().begin(), grips().end(), [&](const Grip* one) { return one->is(held); });
}

// ---- for the other features

struct Handle::Body {
    Body(content::Index item, g::Transform* on) : grip(item, on) {}
    Grip grip;
};

Handle::Handle() = default;
Handle::Handle(content::Index item, g::Transform* on) {
    if (il2::alive(on)) body_ = std::make_unique<Body>(item, on);
}
Handle::~Handle() = default;
Handle::Handle(Handle&&) noexcept = default;
Handle& Handle::operator=(Handle&&) noexcept = default;

std::optional<Hand> Handle::held_by() const { return body_ ? body_->grip.held_by() : std::nullopt; }
void Handle::open_hand() {
    if (body_) body_->grip.let_go();
}
void Handle::grip_at(g::GameObject* piece) {
    if (body_) body_->grip.grip_at(piece);
}

}  // namespace coop::items
