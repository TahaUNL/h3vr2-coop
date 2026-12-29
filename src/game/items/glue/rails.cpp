// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/DOTween/DOTween.hpp"
#include "gen/Footlong/Attachment.hpp"
#include "gen/Footlong/AttachmentMount.hpp"
#include "gen/Footlong/Attachment_MountedState.layout.hpp"
#include "gen/Footlong/Bag.hpp"
#include "gen/Footlong/CHIP.hpp"
#include "gen/Footlong/CompoundRigidbody.hpp"
#include "gen/Footlong/DetachablePlug.hpp"
#include "gen/Footlong/DoNotAutoStore.hpp"
#include "gen/Footlong/FirearmBase.hpp"
#include "gen/Footlong/GridStorage.hpp"
#include "gen/Footlong/GridStorage_GridStored.hpp"
#include "gen/Footlong/IStorage.hpp"
#include "gen/Footlong/IStorage_ObjectStorage.hpp"
#include "gen/Footlong/InteractionHand.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/Magazine.hpp"
#include "gen/Footlong/MagazineWell.hpp"
#include "gen/Footlong/MeleeBlade.hpp"
#include "gen/Footlong/MeleeBlade_Cut.hpp"
#include "gen/Footlong/MultiGrabInstance.hpp"
#include "gen/Footlong/Pocket.hpp"
#include "gen/Footlong/QDMuzzleInteraction.hpp"
#include "gen/Footlong/QDMuzzleInteraction_ThreadedComponent.hpp"
#include "gen/Footlong/SecurityNode.hpp"
#include "gen/Footlong/MeleeWeapon.hpp"
#include "gen/Footlong/Stickable.hpp"
#include "gen/Footlong/Storable.hpp"
#include "gen/Footlong/StripperClip.hpp"
#include "gen/Footlong/StripperClipSocket.hpp"
#include "gen/Footlong/Throwable.hpp"
#include "gen/Footlong/VirtualJoint.hpp"
#include "gen/Footlong/VirtualRigidbody.hpp"
#include "gen/UnityEngine.CoreModule/Bounds.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Renderer.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/BoxCollider.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/CollisionDetectionMode.hpp"
#include "gen/UnityEngine.PhysicsModule/Physics.hpp"
#include "gen/UnityEngine.PhysicsModule/QueryTriggerInteraction.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "gen/UnityEngine.PhysicsModule/RigidbodyInterpolation.hpp"
#include "il2/fast.hpp"
#include "il2/il2.hpp"

#include "game/items/glue/rails.hpp"

#include <algorithm>
#include <deque>
#include <utility>

#include "base/log.hpp"
#include "game/applying.hpp"
#include "game/items/glue/anatomy.hpp"
#include "game/items/glue/cuts.hpp"
#include "game/items/glue/grips.hpp"
#include "game/puppet/puppet.hpp"
#include "il2/guard.hpp"
#include "mod/module.hpp"

namespace coop::items {

namespace g = ::game;

namespace {

constexpr float kElsewhere = 0.01f;   // metres: what the game itself has fixed somewhere is not there any more
constexpr float kThrown = 1;          // m/s: faster than this it is on its way, and can hurt somebody
constexpr float kLeftBehind = 0.002f, kFarBehind = 1;  // metres, of the root of a rack of plates; the second while it is carried
constexpr int kBagInBag = 8;
constexpr int kSwept = 8;  // per frame
constexpr int kBuried = 2;         // shapes per frame, or as many more …
constexpr int kBuriedWithin = 72;  // … that nothing waits for longer than about so many frames
constexpr u64 kStarts = 2;         // frames that the game needs with a thing before it knows all about it

bool active(g::Transform* top) { return il2::fast::active_in_hierarchy(top->get_gameObject()); }
/// As the game decides it for a group.
bool any_still(g::CompoundRigidbody* compound) {
    for (g::VirtualRigidbody* child : *compound->childBodies())
        if (il2::alive(child) && child->_isKinematic() && il2::fast::active_self(child->get_gameObject())) return true;
    return false;
}
void switch_to(g::Transform* top, bool on) {
    g::GameObject* object = top->get_gameObject();
    if (il2::fast::active_self(object) != on) il2::fast::set_active(object, on);
}

}  // namespace

struct Rails::Impl {
    /// What the mod has done to an item and has to give back.
    struct Track {
        bool held_still = false;      // its body belongs to the mod
        bool was_kinematic = false;   // for the game's scripts: a chip in its socket is
        bool was_fixed = false;       // only for the engine: a fuse in its box, a dart in a wall, an open bag
        bool barrel_was = false;
        float friction = 0;           // of the joint of its open barrel
        g::RigidbodyInterpolation smoothing = g::RigidbodyInterpolation::Interpolate;
        const void* compound = nullptr;  // which the game had put it in, and its body, for comparing only: the game makes …
        const void* body = nullptr;      // … another one when it joins things, and sometimes only in the frame after that
        std::vector<il2::Handle<g::Rigidbody>> others;  // bodies that go with it: an open barrel
        bool hidden = false;
        std::vector<il2::Handle<g::Renderer>> renderers;
        std::vector<il2::Handle<g::Collider>> colliders;
        std::vector<il2::Handle<g::Collider>> soft;  // solid ones that are triggers as long as it is inside of a body
        std::vector<il2::Handle<g::Interactable>> shut;  // switched off, so no hand finds them
        std::vector<il2::Handle<g::Collider>> off;       // switched off, because a bag is in somebody's hand
        /// Awake in the physics although it is somebody else's. The first of its group has what is borrowed of the body.
        bool led = false;
        std::vector<il2::Handle<g::Renderer>> dark;      // it is not seen meanwhile
        il2::Handle<g::Throwable> in_a_hand;             // somebody pulls at it
        float weighs = 0;                                // what it weighs in a hand otherwise
        bool changed() const { return hidden || led || !soft.empty() || !shut.empty() || !off.empty(); }
    };

    Things& things;
    Arm arm;
    Anatomies anatomies;
    std::unordered_map<Thing, Track> tracks;
    std::vector<Thing> doomed;                       // to be destroyed, but not all that it is joined to
    /// Of what has never stood in the scene the game does not know what it weighs in a hand and that one can strike with it: it finds that out in its first
    /// frame (Throwable.Start). These stand there for that, without a shape and unseen, and are parked again.
    struct Starting {
        Thing thing;
        u64 since;
    };
    std::vector<Starting> starting;
    /// An object that is gone for everybody and only still has to disappear.
    struct Grave {
        il2::Handle<g::GameObject> top;
        std::vector<il2::Handle<g::Collider>> shapes;
    };
    std::deque<Grave> graves;
    int shapes_left = 0;
    u64 frame = 0;
    int buried = 0;  // shapes, in this frame
    std::vector<il2::Handle<g::GameObject>> stacks;  // of rounds, that nobody holds: the game never leaves one lying about
    std::vector<il2::Handle<g::DoNotAutoStore>> old_markers;  // that could not go at once
    std::vector<Thing> guests;
    u32 repaired = 0, taken_apart = 0;
    std::vector<Thing> turn;
    Assembly asked;            // for asleep() and move(), which are called all the time
    std::vector<Pose> beside;  // for move()
    std::vector<Body*> together;  // for stuck_in()
    il2::Handle<il2::Array<g::Collider*>> pictures;  // for in_a_player()
    Feature feature{"items"};  // for attempt()

    explicit Impl(Things& t, Arm a) : things(t), arm(std::move(a)) { feature.trip_seconds = 0; }

    /// One of several things to do. When the game fails in it the others are done all the same.
    template <class F>
    bool attempt(const char* what, F&& f) {
        if (COOP_MUT("one_failure_ends_all")) return f(), true;
        return guard(feature, what, std::forward<F>(f));
    }

    static void harden(Track& k) {
        for (const auto& shape : std::exchange(k.soft, {}))
            if (shape.live()) shape->set_isTrigger(false);
    }
    static void put_down(Track& k) {
        for (const auto& shape : std::exchange(k.off, {}))
            if (shape.live()) shape->set_enabled(true);
    }
    static void open(Track& k) {
        for (const auto& one : std::exchange(k.shut, {}))
            if (one.live()) one->set_enabled(true);
    }

    // ---- led

    /// A hand that is none of the game pulls at it, or does not any more. The game then gives it the weight that it has in a hand (Throwable.OnFixedUpdate), by what it has
    /// noted here, three times that with Muscle Meat; and it asks that of the host's player only, so `times` says what is to be different.
    void in_a_hand(Track& k, g::Throwable* whole, bool is, float times) {
        g::Throwable* was = k.in_a_hand.live();
        if (was && (!is || was != whole)) {
            was->_selfOrJointedHeld() = {};
            was->cachedMassWhenHeld() = k.weighs;
            if (g::Rigidbody* body = was->get_Rigidbody(); il2::alive(body)) body->set_useGravity(was->defaultUseGravity());
            // It hung on the grip.
            g::Interactable* handle = was->get_interactable();
            g::VirtualRigidbody* own = il2::alive(handle) ? handle->get_virtualRigidbody() : nullptr;
            if (g::CompoundRigidbody* compound = il2::alive(handle) ? handle->compound().get() : nullptr; il2::alive(compound)) compound->ResetCenterOfMass();
            else if (il2::alive(own)) own->ResetCenterOfMass(true);
        }
        if (!is || !il2::alive(whole)) return k.in_a_hand.reset();
        if (was != whole) k.in_a_hand = whole, k.weighs = whole->cachedMassWhenHeld();
        whole->_selfOrJointedHeld() = il2::Nullable<bool>{true};
        whole->cachedMassWhenHeld() = times == 1 ? k.weighs : (k.weighs > 0 ? k.weighs : 1) * times;
        if (g::Rigidbody* body = whole->get_Rigidbody(); il2::alive(body)) body->set_useGravity(false);
    }
    static void light(Track& k) {
        for (const auto& r : std::exchange(k.dark, {}))
            if (r.live()) r->set_enabled(true);
    }
    /// It is led no more. True: it was.
    bool give_up_leading(const Assembly& a) {
        bool was = false;
        for (const Body* item : a.items)
            if (Track* k = track(item->number); k && std::exchange(k->led, false)) {
                was = true;
                in_a_hand(*k, nullptr, false, 1);
                light(*k);
            }
        return was;
    }

    // ---- its first frame

    void starts(Thing thing) {
        Assembly a;
        if (!assemble(things, thing, a) || active(Assembly::top(a.pieces[0]))) return;
        for (const Body* item : a.items) shapes(item->number, *item, true);
        hold_still(a);
        show_all(a);
        if (!assemble(things, thing, a)) return;
        hold_still(a);
        starting.push_back({thing, mod::app::frame().number});
    }
    /// Somebody needs it now, or it has had its frame.
    void has_started(const Assembly& a) {
        if (starting.empty()) return;
        if (std::erase_if(starting, [&](const Starting& s) { return std::ranges::any_of(a.items, [&](const Body* item) { return item->number == s.thing; }); }) == 0) return;
        for (const Body* item : a.items)
            if (Track* k = track(item->number); k && !k->hidden) shapes(item->number, *item, false);
    }
    void end_starting() {
        const u64 now = mod::app::frame().number;
        for (const Starting& s : std::vector(starting)) {
            if (now - s.since < kStarts) continue;
            Assembly a;
            if (!assemble(things, s.thing, a)) {
                std::erase_if(starting, [&](const Starting& other) { return other.thing == s.thing; });
                continue;
            }
            has_started(a);
            for (const Assembly::Piece& p : a.pieces) switch_to(Assembly::top(p), false);
        }
    }
    void shapes(Thing thing, const Body& item, bool away) {
        Track& k = tracks[thing];
        if (away) {
            const auto all = il2::kChildren | il2::kInactiveToo;
            for (g::Renderer* r : *il2::get_components<g::Renderer>(item.object, all))
                if (r->get_enabled()) k.renderers.emplace_back(r), r->set_enabled(false);
            for (g::Collider* c : *il2::get_components<g::Collider>(item.object, all))
                if (c->get_enabled()) k.colliders.emplace_back(c), c->set_enabled(false);
            return;
        }
        for (const auto& r : std::exchange(k.renderers, {}))
            if (r.live()) r->set_enabled(true);
        for (const auto& c : std::exchange(k.colliders, {}))
            if (c.live()) c->set_enabled(true);
    }

    Track* track(Thing t) {
        const auto it = tracks.find(t);
        return it == tracks.end() ? nullptr : &it->second;
    }

    // ---- guests: what my player has put into something that stands on rails, his magazine in a friend's gun. Until it is
    // decided whose the gun is they are as he has them, and free again when they come off it.

    void look_for_guests(const Assembly& a, Thing host) {
        guests.clear();
        const Track* k = track(host);
        if (!k || !k->held_still || !active(Assembly::top(a.pieces[0])) || COOP_MUT("rails_take_my_things_too")) return;
        for (const Body* item : a.items)
            if (const Track* own = track(item->number); !own || !own->held_still) guests.push_back(item->number);
    }
    bool guest(Thing thing) const { return std::find(guests.begin(), guests.end(), thing) != guests.end(); }

    // ---- markers. The game puts every loose thing into my player's stash when he leaves the hub, unless it has one of
    // these. Ours are switched off: they count all the same, and nothing takes them away at a grab before it is certain
    // whose the thing is. It also tells them from those of the game.

    static bool ours(g::DoNotAutoStore* marker) { return il2::alive(marker) && !marker->get_enabled(); }
    void mark(g::GameObject* object) {
        if (auto* there = il2::get_component<g::DoNotAutoStore>(object)) {
            std::erase_if(old_markers, [&](const auto& one) { return one.get() == there; });
            return;
        }
        if (!COOP_MUT("rails_do_not_mark")) il2::add_component<g::DoNotAutoStore>(object)->set_enabled(false);
    }
    void unmark(g::GameObject* object) {
        auto* marker = il2::get_component<g::DoNotAutoStore>(object);
        if (!ours(marker) || COOP_MUT("marks_stay")) return;
        il2::destroy_now(marker);
        // The engine refuses while it tells somebody that two things have touched.
        if (il2::alive(marker)) old_markers.emplace_back(marker);
    }

    // ---- bodies

    /// The game itself holds it where it is, and goes on when the mod lets go.
    bool fixed_by_the_game(const Assembly& a) {
        for (const Assembly::Piece& p : a.pieces)
            if (g::Rigidbody* body = Assembly::body(p, anatomies); body && !il2::fast::kinematic(body)) return false;  // no longer
        for (const Body* item : a.items) {
            const Anatomy& inside = anatomies.of(*item);
            if (COOP_MUT("fuses_fall_out")) return false;
            if (const Track* k = track(item->number); k && k->was_fixed) return true;
            if (inside.stickable.live() && inside.stickable->isStuck()) return true;
            if (inside.bag.live() && inside.bag->_worldLocked()) return true;
        }
        return false;
    }

    /// And also in a hand. A dart and a bag the game gives free as soon as somebody has them. A fuse it leaves in its box until the hand that
    /// pulls at it is far enough away, and takes the power off in that moment (SecurityNode.GrabbingFuseCoroutine); one that comes along at
    /// once never gets that far from the hand.
    bool fixed_in_the_hand(const Assembly& a) {
        for (const Body* item : a.items)
            if (auto* box = il2::get_component_in_parent<g::SecurityNode>(item->object.get(), true); box && box->localPowered() && !COOP_MUT("fuses_come_along")) return true;
        return false;
    }

    void remember(const Assembly& a) {
        for (const Assembly::Piece& p : a.pieces) {
            g::Rigidbody* body = Assembly::body(p, anatomies);
            // One that comes from the scribe has never been in the game yet: nothing in there holds it.
            const bool still = body && il2::fast::kinematic(body), fresh = !active(Assembly::top(p)) && !COOP_MUT("built_things_hang_in_the_air");
            bool first = false, by_script = p.compound && p.compound->isKinematic();
            for (Body* item : a.items) {
                const bool here = p.compound ? item->body && item->body->parent_backing() == p.compound : p.single ? item->body == p.single : item == p.plain;
                if (!here || guest(item->number)) continue;
                Track& k = tracks[item->number];
                if (k.held_still) {
                    // The game has let go of it since.
                    if (!still) k.was_fixed = false;
                    continue;
                }
                first = true;
                k.held_still = true;
                k.was_kinematic = !fresh && item->body && item->body->_isKinematic();
                by_script |= k.was_kinematic;
                k.was_fixed = !fresh && still && !by_script;
                if (item->barrel.live()) k.barrel_was = !fresh && item->barrel->_isKinematic();
                if (g::VirtualJoint* joint = anatomies.of(*item).joint.live()) k.friction = joint->staticFriction();
                if (p.plain && body) k.smoothing = body->get_interpolation();
            }
            if (first && still && !by_script) COOP_DEBUG("items: the game holds %s where it is", il2::name_of(Assembly::top(p)).c_str());
        }
    }

    /// A chip can have gone into its socket or out of it since: that is as much as what is remembered, and the rails would not see it. The game switches off with it what brings it home.
    static bool held_by_script(const Body& item, const Track& k) {
        if (!il2::get_component<g::CHIP>(item.object.get()) || COOP_MUT("chips_come_loose")) return k.was_kinematic;
        g::Storable* storable = item.storable.live();
        const bool plugged = storable && !storable->inStorage() && !storable->get_enabled();
        return plugged || (k.was_kinematic && COOP_MUT("chips_hang_in_the_air"));
    }

    /// On rails a blade would nail the one to the spot in whom it is stuck. What becomes of an enemy is decided where he lives, and there it is in him still: so of him it takes leave
    /// without a word. A friend it leaves with a wound: nobody else could say so. Drawn: it is really pulled out, and that costs him what it costs. Quiet: it goes on in him on
    /// another machine, whoever he is.
    enum class Leaves : u8 { AsItIs, Drawn, Quiet };
    void end_cuts(const Assembly& a, Leaves how = Leaves::AsItIs) {
        for (const Body* item : a.items)
            for (const auto& blade : anatomies.of(*item).blades) {
                auto* cuts = blade.live() ? blade->cutting().get() : nullptr;
                for (int n = cuts ? int(cuts->size()) : 0; n > 0 && n <= int(cuts->size()); n--)
                    attempt("pull a blade out of somebody", [&] {
                        g::MeleeBlade_Cut* cut = (*cuts)[n - 1];
                        if (how == Leaves::Quiet || (how == Leaves::AsItIs && in_an_enemy(cut) && !COOP_MUT("who_loses_the_knife_heals_him"))) end_quietly(blade, cut);
                        else blade->EndCut(cut);
                    });
            }
    }

    /// The game's scripts have it again as they had it. False: the mod has never held it still.
    bool loosen_parts(const Assembly& a) {
        bool held_still = !active(Assembly::top(a.pieces[0]));
        if (held_still) remember(a);
        for (const Body* item : a.items) {
            const Track* k = track(item->number);
            if (!k || !k->held_still) continue;
            held_still = true;
            if (item->body) item->body->_isKinematic() = held_by_script(*item, *k);
            if (g::VirtualRigidbody* barrel = item->barrel.live()) barrel->_isKinematic() = k->barrel_was;
            if (g::VirtualJoint* joint = anatomies.of(*item).joint.live(); joint && !COOP_MUT("barrels_stay_loose")) joint->staticFriction() = k->friction;
        }
        // One that the mod has no number for hangs on it all the same, and would keep the whole group in the air.
        for (g::VirtualRigidbody* part : a.parts)
            if (held_still && !things.with_body(part)) part->_isKinematic() = false;
        return held_still;
    }
    /// And so has the engine.
    void loosen_body(const Assembly::Piece& p, g::Rigidbody* body, bool stays) {
        const Pose at = il2::fast::pose(body->get_transform());
        const bool still = p.compound ? any_still(p.compound) : p.single && p.single->_isKinematic();
        if (p.compound) attempt("free a group", [&] { p.compound->UpdateCompoundProperties(); });
        il2::fast::set_kinematic(body, still || stays);
        const Track* k = p.plain ? track(p.plain->number) : nullptr;
        body->set_interpolation(k ? k->smoothing : g::RigidbodyInterpolation::Interpolate);
        il2::fast::set_position(body, at.p);
        il2::fast::set_rotation(body, at.q);
    }

    /// From now on nothing but the mod moves it, also when the game puts it together anew.
    void hold_still(const Assembly& a) {
        remember(a);
        for (g::VirtualRigidbody* part : a.parts)
            if (!guest(things.with_body(part))) part->_isKinematic() = true;
        for (const Assembly::Piece& p : a.pieces) {
            g::Rigidbody* body = Assembly::body(p, anatomies);
            if (!body) continue;  // never switched on; the game makes it as the flag says
            if (!il2::fast::kinematic(body)) {
                // The engine complains about anything finer on a body that it does not move.
                body->set_collisionDetectionMode(g::CollisionDetectionMode::Discrete);
                if (p.compound) attempt("hold a group still", [&] { p.compound->UpdateCompoundProperties(); });
                if (!il2::fast::kinematic(body)) il2::fast::set_kinematic(body, true);
            }
            // Else what is drawn follows the body, and that is behind by a step.
            if (!COOP_MUT("rails_keep_smoothing")) body->set_interpolation(g::RigidbodyInterpolation::None);
            if (g::Throwable* t = Assembly::throwable(p, anatomies)) t->IsBeingThrown_backing() = false;
        }
        for (const Body* item : a.items) {
            if (guest(item->number)) continue;
            // It pushes the barrel in every step, and the engine writes a line about each push of a body that stands still.
            if (g::VirtualJoint* joint = anatomies.of(*item).joint.live(); joint && !COOP_MUT("joints_go_on_pushing")) joint->staticFriction() = 0;
            Track& k = tracks[item->number];
            k.compound = item->body ? static_cast<const void*>(item->body->parent_backing().get()) : nullptr;
            k.body = item->body ? body_of(item->body) : nullptr;
            k.others.clear();
            if (a.pieces.size() < 2) continue;
            for (const Assembly::Piece& p : a.pieces)
                if (g::Rigidbody* body = Assembly::body(p, anatomies)) k.others.emplace_back(body);
        }
    }

    static g::Rigidbody* body_of(g::VirtualRigidbody* own) {
        g::CompoundRigidbody* compound = own->parent_backing();
        g::Rigidbody* body = il2::alive(compound) ? compound->_rigidbody().get() : own->localRigidbody().get();
        return il2::alive(body) ? body : nullptr;
    }

    /// It leaves whoever has it: a hand, the holster that would pull it back, the body that a blade is stuck in.
    void let_go_of(const Assembly& a) {
        attempt("take a thing out of the hands", [&] { out_of_hands(a, things); });
        attempt("untie a thing from its holster", [&] { untie(a); });
        end_cuts(a);
    }

    /// The gun first: the joint of an open barrel is made when the barrel wakes up, for the places where both are then.
    static void show_all(const Assembly& a) {
        std::vector<il2::Handle<g::Transform>> tops;
        for (const Assembly::Piece& p : a.pieces) tops.emplace_back(Assembly::top(p));
        const auto wakes_first = [&](const Assembly::Piece& p) {
            for (const Body* item : a.items)
                if (p.compound ? item->body && item->body->parent_backing() == p.compound : p.single ? item->body == p.single : true) return true;
            return false;
        };
        for (bool items : {true, false})
            for (size_t i = 0; i < tops.size(); i++)
                if (wakes_first(a.pieces[i]) == items && il2::alive(tops[i].get())) switch_to(tops[i], true);
    }

    // ---- poses

    Pose pose(const Body& item) {
        const Anatomy& inside = anatomies.of(item);
        g::Transform* stand = inside.stand.live();
        g::Transform* root = item.transform;
        if (!stand || COOP_MUT("racks_stay_behind")) return il2::fast::pose(root);
        // A rack of plates is carried by its foot, and the root of the item stays behind. It is brought back under its
        // parts when it stands: to move them all while they swing would shake them.
        const Pose at = il2::fast::pose(stand) * inverse(inside.stood), was = il2::fast::pose(root);
        const float off = distance(at.p, was.p);
        if (off < kLeftBehind && angle_between(at.q, was.q) < 0.01f) return at;
        auto* grip = il2::get_component<g::Interactable>(stand);
        if (off < kFarBehind && grip && grip->get_IsBeingHeld()) return at;
        std::vector<std::pair<il2::Handle<g::Transform>, Pose>> parts;
        for (int i = 0; i < il2::fast::child_count(root); i++) {
            g::Transform* part = il2::fast::child(root, i);
            parts.emplace_back(part, il2::fast::pose(part));
        }
        il2::fast::set_pose(root, at);
        for (const auto& [part, there] : parts) il2::fast::set_pose(part, there);
        return at;
    }

    // ---- the end

    /// Everything that is in its pockets and grids: the game would leave it lying in the scene, switched off, for ever.
    void destroy_stored(const Body& item, int depth) {
        if (COOP_MUT("what_is_in_a_bag_stays")) return;
        const Anatomy& inside = anatomies.of(item);
        std::vector<il2::Handle<g::GameObject>> roots;
        const auto take = [&](g::IStorage_ObjectStorage& s) {
            if (il2::alive(s.storableRoot.get())) roots.emplace_back(s.storableRoot.get());
        };
        for (const auto& pocket : inside.pockets)
            if (pocket.live() && !pocket->virtualPocket()) take(pocket->m_storage());
        for (const auto& grid : inside.grids)
            if (auto* all = grid.live() ? grid->allStored().get() : nullptr)
                for (g::GridStorage_GridStored* one : *all)
                    if (one) take(one->storage());
        for (const auto& root : roots) {
            Assembly a;
            if (depth < kBagInBag && assemble(things, item_below(root), a)) {
                for (Body* one : a.items) one->going = true;
                destroy_all(a, depth + 1);
            } else if (il2::alive(root.get())) {
                il2::destroy(root.get());
            }
        }
    }

    /// Any item of what is stored: the object above several joined ones is none itself.
    Thing item_below(g::GameObject* root) {
        if (const Thing t = things.of(root)) return t;
        if (auto* compound = il2::get_component<g::CompoundRigidbody>(root))
            for (g::VirtualRigidbody* child : *compound->childBodies())
                if (const Thing t = things.with_body(child)) return t;
        return 0;
    }

    void destroy_all(const Assembly& a, int depth = 0) {
        for (const Body* item : a.items) attempt("destroy what is in a thing", [&] { destroy_stored(*item, depth); });
        attempt("take a thing out of the hands", [&] { out_of_hands(a, things); });
        attempt("take a thing out of its pocket", [&] { out_of_storage(things, anatomies, a); });
        // They know that they go. Else the game would join what is left anew with each one that disappears.
        for (g::VirtualRigidbody* part : a.parts) part->IsBeingDestroyed_backing() = true;
        // And of a stack of rounds it would throw the last one.
        for (const Body* item : a.items)
            if (auto* one = item->body ? item->body->get_throwable() : nullptr; il2::alive(one) && !COOP_MUT("the_last_of_a_stack_is_thrown")) one->IsMultiGrabChild_backing() = false;
        std::vector<il2::Handle<g::GameObject>> tops;
        for (const Assembly::Piece& p : a.pieces) tops.emplace_back(Assembly::top(p)->get_gameObject());
        // What has just touched its socket the game draws into it for an eighth of a second, and would go on with that when it is gone.
        if (!COOP_MUT("sockets_draw_in_what_is_gone"))
            for (const auto& top : tops)
                for (g::DetachablePlug* plug : *il2::get_components<g::DetachablePlug>(top.get(), il2::kChildren | il2::kInactiveToo)) g::DOTween::Kill(plug->get_transform());
        // Nothing meets it any more, although it stands there until the end of the frame.
        for (auto it = tops.rbegin(); it != tops.rend(); ++it)
            if (il2::alive(it->get())) il2::fast::set_active(*it, false);
        // The game holds a chip in its socket and a fuse in its box: that place is wanted for the new one.
        const bool wanted = std::any_of(a.items.begin(), a.items.end(), [&](const Body* item) {
            const Track* k = track(item->number);
            return k && (held_by_script(*item, *k) || k->was_fixed);
        });
        for (const auto& top : tops) lay_down(top.get(), wanted && !COOP_MUT("sockets_wait_too"));
        for (const Body* item : a.items) {
            tracks.erase(item->number);
            if (!COOP_MUT("gone_things_are_taken_apart")) std::erase(doomed, item->number);  // it stands there until the end of the frame
        }
    }

    /// So many shapes may still go in this frame.
    int may_go() {
        if (const u64 now = mod::app::frame().number; now != frame) frame = now, buried = 0;
        return std::max(kBuried, shapes_left / kBuriedWithin) - buried;
    }

    void lay_down(g::GameObject* top, bool at_once) {
        if (!il2::alive(top)) return;
        Grave grave{il2::Handle<g::GameObject>(top), {}};
        for (g::Collider* one : *il2::get_components<g::Collider>(top, il2::kChildren | il2::kInactiveToo)) grave.shapes.emplace_back(one);
        const int shapes = int(grave.shapes.size());
        if (at_once || (graves.empty() && shapes <= may_go()) || COOP_MUT("a_gun_goes_in_one_piece")) {
            buried += shapes;
            return il2::destroy(top);
        }
        shapes_left += shapes;
        graves.push_back(std::move(grave));
    }

    void bury() {
        for (int more = may_go(); more > 0 && !graves.empty();) {
            Grave& grave = graves.front();
            for (; more > 0 && !grave.shapes.empty(); grave.shapes.pop_back(), shapes_left--)
                if (g::Collider* one = grave.shapes.back().live()) il2::destroy(one), buried++, more--;
            if (!grave.shapes.empty()) return;
            if (g::GameObject* top = grave.top.live()) il2::destroy(top);
            graves.pop_front();
        }
    }

    /// One that goes while others that it is joined to stay.
    void end(Thing thing) {
        Assembly a;
        if (!assemble(things, thing, a)) return;
        if (a.items.size() > 1) {
            separate(thing);
            taken_apart++;
            assemble(things, thing, a);
        }
        if (all_going(a)) return destroy_all(a);
        // The game does not let go of it. Better a gun without its muzzle brake than one with a thing that does not exist.
        Body& item = *things.find_going(thing);
        attempt("destroy what is in a thing", [&] { destroy_stored(item, 0); });
        il2::destroy(item.object.get());
        tracks.erase(thing);
    }
    static bool all_going(const Assembly& a) {
        return std::all_of(a.items.begin(), a.items.end(), [](const Body* one) { return one->going; });
    }

    // ---- taking apart

    /// Undoes what joins these two, in the way in which the game has joined them: else a gun goes on feeding from a magazine
    /// that lies on the floor.
    static void part(g::VirtualRigidbody* a, g::VirtualRigidbody* b) {
        const auto unmount = [](g::VirtualRigidbody* sight, g::VirtualRigidbody* from) {
            auto* one = il2::get_component<g::Attachment>(sight);
            auto* mount = one && one->get_Attached() ? one->_mountState().Mount.get() : nullptr;
            if (!il2::alive(mount) || mount->virtualRigidbody() != from) return false;
            if (one->Detach(false)) return true;
            // Screwed on: it does not come off before it has been turned back.
            if (auto* quick = il2::get_component<g::QDMuzzleInteraction>(sight); quick && quick->threadedComponent()) {
                quick->threadedComponent()->SetTurns(0);
                one->Detach(false);
            }
            return true;
        };
        if (unmount(a, b) || unmount(b, a)) return;
        const auto unload = [](g::VirtualRigidbody* magazine, g::VirtualRigidbody* from) {
            auto* one = il2::get_component<g::Magazine>(magazine);
            g::MagazineWell* well = one ? one->currentMagazineWell().get() : nullptr;
            if (!il2::alive(well) || well->_currentMagazine() != one || !il2::alive(well->_firearm().get()) || well->_firearm()->get_virtualRigidbody() != from) return false;
            well->UnlockMagazine();
            well->_unlockedAndInLockArea() = false;  // a sound less
            well->RemoveMagazine(false, false);
            // The game does this two steps later, if the gun is still switched on then.
            well->SetCollisionBetweenSelfAndMagazine(one, true, false);
            return true;
        };
        if (unload(a, b) || unload(b, a)) return;
        const auto pull_clip = [](g::VirtualRigidbody* clip, g::VirtualRigidbody* from) {
            auto* one = il2::get_component<g::StripperClip>(clip);
            g::StripperClipSocket* socket = one ? one->InsertedSocket().get() : nullptr;
            return il2::alive(socket) && socket->get_VirtualRigidbody() == from && socket->RemoveClip();
        };
        if (pull_clip(a, b) || pull_clip(b, a)) return;
        if (auto* one = il2::get_component<g::Magazine>(a))
            if (auto* other = il2::get_component<g::Magazine>(b); other && one->CompoundUnaffix(other, true)) return;
        a->Unaffix(b, true);
    }

    bool separate(Thing thing) {
        Body* item = things.find_going(thing);
        if (!item || !item->body) return false;
        Assembly before;
        assemble(things, thing, before);
        const bool parked = !active(Assembly::top(before.pieces[0]));
        Movable movable(anatomies);
        for (g::VirtualRigidbody* one : before.parts) movable.note(one);
        attempt("take one of a handful", [&] { out_of_handful(anatomies, *item); });
        g::VirtualRigidbody* barrel = item->barrel.live();
        for (g::VirtualRigidbody* own : {item->body.get(), barrel}) {
            if (!own || !own->affixedBodies()) continue;
            std::vector<g::VirtualRigidbody*> joined;
            for (g::VirtualRigidbody* other : *own->affixedBodies())
                if (il2::alive(other) && other != item->body && other != barrel) joined.push_back(other);
            for (g::VirtualRigidbody* other : joined) attempt("take one thing off another", [&] { part(own, other); });
        }
        if (parked)  // the game switches on what it lets go of
            for (const Body* one : before.items) {
                Assembly now;
                if (!assemble(things, one->number, now)) continue;
                for (const Assembly::Piece& p : now.pieces) switch_to(Assembly::top(p), false);
            }
        Assembly now;
        assemble(things, thing, now);
        return now.items.size() == 1;
    }
};

Rails::Rails(Things& things, Arm arm) : impl_(std::make_unique<Impl>(things, std::move(arm))) {}
Rails::~Rails() = default;
Anatomies& Rails::anatomies() { return impl_->anatomies; }
void Rails::loosen(Thing thing) {
    Body* item = impl_->things.find(thing);
    g::CompoundRigidbody* compound = item && item->body ? item->body->parent_backing().get() : nullptr;
    if (handful(compound)) impl_->stacks.emplace_back(compound->get_gameObject());
}

// ---- where it is

Pose Rails::pose(Thing thing) {
    Body* item = impl_->things.find(thing);
    return item ? impl_->pose(*item) : Pose{};
}

bool Rails::asleep(Thing thing) {
    Assembly& a = impl_->asked;
    if (!assemble(impl_->things, thing, a)) return true;
    for (const Assembly::Piece& p : a.pieces) {
        g::Rigidbody* body = Assembly::body(p, impl_->anatomies);
        if (body && !il2::fast::kinematic(body) && active(Assembly::top(p)) && !il2::direct<g::Rigidbody::M::IsSleeping>(body)) return false;
    }
    return true;
}

void Rails::move(Thing thing, const Pose& to) {
    Impl& i = *impl_;
    Assembly& a = i.asked;
    if (!finite(to) || !assemble(i.things, thing, a)) return;
    const Pose from = i.pose(*i.things.find_going(thing));
    // First all, then all: a barrel can hang below its gun.
    i.beside.clear();
    for (const Assembly::Piece& p : a.pieces) i.beside.push_back(relative(from, il2::fast::pose(Assembly::top(p))));
    for (size_t n = 0; n < (COOP_MUT("barrels_stay_behind") ? 1 : a.pieces.size()); n++) {
        g::Transform* top = Assembly::top(a.pieces[n]);
        const Pose at = to * i.beside[n];
        il2::fast::set_pose(top, at);
        // Rays and hands look for the body, and the engine tells it only with the next step.
        if (g::Rigidbody* body = Assembly::body(a.pieces[n], i.anatomies); body && active(top) && !i.anatomies.of(*a.items[0]).stand && !COOP_MUT("bodies_come_later")) {
            il2::fast::set_position(body, at.p);
            il2::fast::set_rotation(body, at.q);
        }
    }
    if (distance(from.p, to.p) < kElsewhere || COOP_MUT("fuses_stay_fixed_anywhere")) return;
    for (const Body* item : a.items)
        if (Impl::Track* k = i.track(item->number)) k->was_fixed = false;
}

// ---- how it stands

void Rails::put_on_rails(Thing thing) {
    Impl& i = *impl_;
    Assembly a;
    if (!assemble(i.things, thing, a)) return;
    i.has_started(a);
    i.give_up_leading(a);
    // It stays in a hand that has just gripped it: whether my player gets it is not decided yet.
    i.look_for_guests(a, thing);
    i.attempt("untie a thing from its holster", [&] { untie(a); });
    i.end_cuts(a);
    i.hold_still(a);
    Impl::show_all(a);
    // What has been switched on for the first time has only got its bodies now, and a gun can have become one with its barrel.
    if (!assemble(i.things, thing, a)) return;
    i.hold_still(a);
    for (const Assembly::Piece& p : a.pieces)
        if (!handful(p.compound)) i.mark(Assembly::top(p)->get_gameObject());  // else others are in there too
    for (const Body* item : a.items)
        if (!i.guest(item->number)) i.mark(item->object);
    for (g::VirtualRigidbody* part : a.parts)
        if (!i.things.with_body(part)) i.mark(part->get_gameObject());
    i.guests.clear();
    if (i.arm) i.arm(thing, false);
}

bool Rails::off_the_rails(Thing thing) {
    Impl& i = *impl_;
    Body* item = i.things.find(thing);
    const Impl::Track* k = i.track(thing);
    if (!item || !k || !k->held_still) return false;
    bool off = false;
    if (g::VirtualRigidbody* own = item->body.get()) {
        const g::Rigidbody* body = Impl::body_of(own);
        // Another one has no marker yet, and draws what is between two steps.
        const bool another = own->parent_backing().get() != k->compound || body != k->body;
        off = (another && !COOP_MUT("new_groups_are_not_noticed")) || !own->_isKinematic() || (body && !il2::fast::kinematic(const_cast<g::Rigidbody*>(body)));
    } else if (g::Rigidbody* body = i.anatomies.of(*item).plain.live()) {
        off = !il2::fast::kinematic(body);
    }
    for (const auto& body : k->others) off |= body.live() && !il2::fast::kinematic(body);
    if (off) i.repaired++;
    return off;
}

void Rails::make_live(Thing thing, Vec3 velocity) {
    Impl& i = *impl_;
    Assembly a;
    if (!assemble(i.things, thing, a)) return;
    i.has_started(a);
    // It has been awake here all the time, and goes on as it moves, with what it sticks in.
    const bool led = i.give_up_leading(a);
    // What the scribe has just built is taken over like what stands on rails; else, what the mod has never held still is as
    // the game has made it.
    if (!active(Assembly::top(a.pieces[0]))) i.remember(a);
    const bool fixed = i.fixed_by_the_game(a);
    const bool held_still = i.loosen_parts(a);
    // Of a stack that was parked each is for itself from here on.
    std::vector<Thing> all;
    for (const Body* item : a.items) all.push_back(item->number);
    // My player has put it away in the moment in which he took it: the game has switched it off, and will switch it on again.
    if (!storage_of(a) || COOP_MUT("stored_things_lie_about")) Impl::show_all(a);
    if (!assemble(i.things, thing, a)) return;
    bool held = false;
    for (Hand h : {kLeft, kRight}) held |= has(local::hand(h), a, i.things);
    const bool stays = fixed && (!held || i.fixed_in_the_hand(a) || COOP_MUT("bags_stay_in_the_air"));
    for (const Assembly::Piece& p : a.pieces) {
        g::Rigidbody* body = Assembly::body(p, i.anatomies);
        if (!body) continue;
        if (held_still) i.loosen_body(p, body, stays);
        if (led && !held)
            if (g::Throwable* t = Assembly::throwable(p, i.anatomies)) t->IsBeingThrown_backing() = true;  // as if his hand had opened just now
        if (held || led || il2::fast::kinematic(body)) continue;
        il2::fast::set_velocity(body, velocity);
        il2::fast::set_angular_velocity(body, {});
        if (length(velocity) < kThrown || COOP_MUT("nothing_is_thrown")) continue;
        // As if my player had thrown it: the game sets both back when it comes to rest.
        body->set_collisionDetectionMode(g::CollisionDetectionMode::ContinuousDynamic);
        if (g::Throwable* t = Assembly::throwable(p, i.anatomies)) t->IsBeingThrown_backing() = true;
    }
    for (const Assembly::Piece& p : a.pieces) {
        i.unmark(Assembly::top(p)->get_gameObject());
        if (handful(p.compound)) i.stacks.emplace_back(p.compound->get_gameObject());
    }
    // A barrel that was open had one of its own.
    for (g::VirtualRigidbody* part : a.parts) i.unmark(part->get_gameObject());
    for (const Body* item : a.items)
        if (std::find(all.begin(), all.end(), item->number) == all.end()) all.push_back(item->number);
    for (Thing one : all) {
        Body* item = i.things.find_going(one);
        if (item) i.unmark(item->object);
        Impl::Track* k = i.track(one);
        if (!k) continue;
        if (!COOP_MUT("rails_leave_it_soft")) Impl::harden(*k);
        if (!COOP_MUT("bags_stay_without_shapes")) Impl::put_down(*k);
        if (!COOP_MUT("out_of_reach_for_ever")) Impl::open(*k);
        if (!k->hidden || !item) i.tracks.erase(one);
        else k->held_still = k->was_fixed = k->was_kinematic = k->barrel_was = false;
    }
    if (i.arm) i.arm(thing, true);
}

/// Solid and moved by the physics as if my player had it, but it is not his: it keeps the marker, nothing on it goes off, and the core does not count it.
void Rails::lead(Thing thing) {
    Impl& i = *impl_;
    Assembly a;
    if (!assemble(i.things, thing, a)) return;
    i.has_started(a);
    i.attempt("untie a thing from its holster", [&] { untie(a); });
    const bool held_still = i.loosen_parts(a);
    Impl::show_all(a);
    if (!assemble(i.things, thing, a)) return;
    for (const Assembly::Piece& p : a.pieces) {
        g::Rigidbody* body = Assembly::body(p, i.anatomies);
        if (!body) continue;
        if (held_still) i.loosen_body(p, body, false);
        // As the game has everything that is in a hand (Throwable.StartHolding): else a quick club is behind him before it has met him.
        body->set_collisionDetectionMode(COOP_MUT("the_copy_leaps_through_him") ? g::CollisionDetectionMode::Discrete : g::CollisionDetectionMode::ContinuousDynamic);
        i.mark(Assembly::top(p)->get_gameObject());
    }
    for (const Body* item : a.items) {
        Impl::Track& k = i.tracks[item->number];
        k.held_still = k.was_fixed = k.was_kinematic = k.barrel_was = false;
        k.led = true;
        Impl::harden(k);
        i.mark(item->object);
    }
    if (i.arm) i.arm(thing, false);
}

void Rails::unseen(Thing thing, bool on) {
    Impl& i = *impl_;
    Body* item = i.things.find(thing);
    Impl::Track* k = i.track(thing);
    if (!item || !k) return;
    Impl::light(*k);
    if (!on || COOP_MUT("the_copy_is_seen_beside_the_picture")) return;
    for (g::Renderer* r : *il2::get_components<g::Renderer>(item->object, il2::kChildren | il2::kInactiveToo))
        if (r->get_enabled()) k->dark.emplace_back(r), r->set_enabled(false);
}

bool Rails::can_strike(Thing thing) {
    Impl& i = *impl_;
    Assembly a;
    if (!assemble(i.things, thing, a)) return false;
    const bool starts = std::ranges::any_of(i.starting, [&](const Impl::Starting& s) { return std::ranges::any_of(a.items, [&](const Body* item) { return item->number == s.thing; }); });
    if (starts) return false;
    if (a.items.front()->stood) return std::ranges::any_of(a.items, [](const Body* item) { return il2::get_component_in_children<g::MeleeWeapon>(item->object.get(), true) != nullptr; });
    for (Body* item : a.items) item->stood = true;
    if (active(Assembly::top(a.pieces[0]))) return false;  // with the next question
    i.starts(thing);
    return false;
}

void Rails::in_a_hand(Thing thing, bool is, float times) {
    Impl& i = *impl_;
    Assembly& a = i.asked;
    if (!assemble(i.things, thing, a)) return;
    Impl::Track* k = i.track(a.items.front()->number);
    if (k && k->led) i.in_a_hand(*k, Assembly::throwable(a.pieces[0], i.anatomies), is, times);
}

void Rails::draw_out(Thing thing) {
    Assembly a;
    if (assemble(impl_->things, thing, a)) impl_->end_cuts(a, Impl::Leaves::Drawn);
}

void Rails::leave_in_him(Thing thing) {
    Assembly a;
    if (assemble(impl_->things, thing, a)) impl_->end_cuts(a, Impl::Leaves::Quiet);
}

void Rails::take_out(Thing thing) {
    Assembly a;
    if (assemble(impl_->things, thing, a)) impl_->end_cuts(a);
}

/// What the game has joined to it, by the joint of a cut or by any other, it knows itself.
void Rails::comes_off_the_blades(Thing thing) {
    Assembly a;
    if (!assemble(impl_->things, thing, a)) return;
    std::vector<il2::Handle<g::VirtualRigidbody>> others;
    for (const Body* item : a.items)
        if (g::VirtualRigidbody* own = item->body.live(); own && own->jointedBodies())
            for (g::VirtualRigidbody* other : *own->jointedBodies())
                if (il2::alive(other)) others.emplace_back(other);
    for (const auto& other : others) {
        const Body* item = other.live() ? impl_->things.find(impl_->things.with_body(other.get())) : nullptr;
        if (!item || std::ranges::find(a.items, item->number, &Body::number) != a.items.end()) continue;
        for (const auto& blade : impl_->anatomies.of(*item).blades) {
            auto* cuts = blade.live() ? blade->cutting().get() : nullptr;
            for (int n = cuts ? cuts->size() : 0; n > 0 && n <= cuts->size(); n--) {
                g::MeleeBlade_Cut* cut = (*cuts)[n - 1];
                const g::VirtualRigidbody* in = cut->cuttingBody();
                if (std::ranges::any_of(a.items, [&](const Body* one) { return one->body.get() == in; })) impl_->attempt("pull a blade out of a thing", [&] { end_quietly(blade, cut); });
            }
        }
    }
}

bool Rails::stuck_in(Thing thing, Port::Cut& out) {
    impl_->things.group(thing, impl_->together);
    return items::stuck_in(impl_->things, impl_->anatomies, impl_->together, out);
}
bool Rails::adopt(Thing, const Port::Cut& cut) { return items::adopt(impl_->things, impl_->anatomies, cut); }
void Rails::hand_over(Thing from, Thing to) {
    std::vector<Body*> now;
    impl_->things.group(from, impl_->together);
    impl_->things.group(to, now);
    items::hand_over(impl_->anatomies, impl_->together, now);
}

Moving Rails::moving(Thing thing) {
    Assembly& a = impl_->asked;
    const Body* item = impl_->things.find(thing);
    if (!item || !assemble(impl_->things, thing, a)) return {};
    return {Assembly::throwable(a.pieces[0], impl_->anatomies), Assembly::body(a.pieces[0], impl_->anatomies), Assembly::top(a.pieces[0]), item->transform.live()};
}

void Rails::park(Thing thing) {
    Impl& i = *impl_;
    Assembly a;
    if (!assemble(i.things, thing, a)) return;
    i.has_started(a);
    i.give_up_leading(a);
    if (i.arm) i.arm(thing, false);
    i.look_for_guests(a, thing);
    for (Thing guest : std::exchange(i.guests, {})) i.separate(guest);
    // What else his hand has gathered stays in it.
    if (has(local::hand(kLeft), a, i.things) || has(local::hand(kRight), a, i.things))
        i.attempt("take one of a handful", [&] { out_of_handful(i.anatomies, *i.things.find_going(thing)); });
    if (!assemble(i.things, thing, a)) return;
    i.let_go_of(a);
    if (!assemble(i.things, thing, a)) return;
    if (active(Assembly::top(a.pieces[0])))
        for (Body* item : a.items) item->stood = true;
    i.hold_still(a);
    std::vector<il2::Handle<g::Transform>> tops;
    for (const Assembly::Piece& p : a.pieces) tops.emplace_back(Assembly::top(p));
    for (const auto& top : tops)
        if (il2::alive(top.get())) switch_to(top, false);
}

void Rails::hide(Thing thing, bool hidden) {
    Impl& i = *impl_;
    Body* item = i.things.find(thing);
    if (!item) return;
    Impl::Track& k = i.tracks[thing];
    if (hidden && !k.hidden) {
        const auto all = il2::kChildren | il2::kInactiveToo;
        for (g::Renderer* r : *il2::get_components<g::Renderer>(item->object, all))
            if (r->get_enabled()) k.renderers.emplace_back(r), r->set_enabled(false);
        for (g::Collider* c : *il2::get_components<g::Collider>(item->object, all))
            if (c->get_enabled()) k.colliders.emplace_back(c), c->set_enabled(false);
    } else if (!hidden && k.hidden) {
        for (const auto& r : k.renderers)
            if (r.live()) r->set_enabled(true);
        for (const auto& c : k.colliders)
            if (c.live()) c->set_enabled(true);
        k.renderers.clear();
        k.colliders.clear();
    }
    k.hidden = hidden;
    if (!k.held_still && !k.changed()) i.tracks.erase(thing);
}

/// Without any contacts at all no hand would find it any more: they ask the engine what is near them, and that leaves such bodies out. As
/// triggers its shapes push nobody, and whatever hits them does not take it either.
void Rails::in_a_body(Thing thing, bool inside) {
    Impl& i = *impl_;
    Assembly a;
    if (!assemble(i.things, thing, a)) return;
    for (const Body* item : a.items) {
        Impl::Track& k = i.tracks[item->number];
        Impl::harden(k);
        if (!inside) continue;
        for (g::Collider* shape : *il2::get_components<g::Collider>(item->object, il2::kChildren | il2::kInactiveToo))
            if (!shape->get_isTrigger()) k.soft.emplace_back(shape), shape->set_isTrigger(true);
    }
}

/// What a hand finds in a bag are the balls at its grips, which are triggers, and the shapes of its grids.
void Rails::open_in_a_hand(Thing bag, bool on, bool reachable) {
    Impl& i = *impl_;
    Body* item = i.things.find(bag);
    if (!item) return;
    Impl::Track& k = i.tracks[bag];
    Impl::put_down(k);
    if (on) {
        const Anatomy& inside = i.anatomies.of(*item);
        for (g::Collider* shape : *il2::get_components<g::Collider>(item->object, il2::kChildren | il2::kInactiveToo)) {
            if (!shape->get_enabled()) continue;
            const bool for_hands = shape->get_isTrigger() || std::any_of(inside.grids.begin(), inside.grids.end(), [&](const auto& grid) { return grid.live() && il2::native(grid->gridCollider().get()) == il2::native(shape); });
            if (for_hands && reachable) continue;
            k.off.emplace_back(shape);
            shape->set_enabled(false);
        }
    }
    if (!k.held_still && !k.changed()) i.tracks.erase(bag);
}

/// As the game does it with what an NPC has taken away: that is the first thing that a hand asks, near and from afar.
void Rails::out_of_reach(Thing thing, bool on) {
    Impl& i = *impl_;
    Assembly a;
    if (!assemble(i.things, thing, a)) return;
    for (const Body* item : a.items)
        if (Impl::Track* k = i.track(item->number)) Impl::open(*k);
    if (!on || COOP_MUT("hands_find_everything")) return;
    for (const Assembly::Piece& p : a.pieces) {
        auto* whole = p.compound ? p.compound->interactable_backing().get() : il2::get_component<g::Interactable>(Assembly::top(p));
        if (!il2::alive(whole) || !whole->get_enabled()) continue;
        i.tracks[a.items.front()->number].shut.emplace_back(whole);
        whole->set_enabled(false);
    }
}

bool Rails::separate(Thing thing) {
    if (!impl_->things.find(thing)) return false;
    Assembly a;
    if (assemble(impl_->things, thing, a) && a.items.size() == 1) return true;
    const bool alone = impl_->separate(thing);
    impl_->taken_apart++;
    return alone;
}

// ---- the pictures of the other players

bool Rails::in_a_player(Thing thing) {
    Impl& i = *impl_;
    if (!assemble(i.things, thing, i.asked)) return false;
    if (!i.pictures) i.pictures = il2::new_array<g::Collider*>(16);
    auto& near = *i.pictures.get();
    for (const Assembly::Piece& p : i.asked.pieces)
        for (g::Collider* shape : *il2::get_components<g::Collider>(Assembly::top(p), il2::kChildren)) {
            if (shape->get_isTrigger()) continue;
            const g::Bounds around = shape->get_bounds();
            const int n = g::Physics::OverlapBoxNonAlloc(around.m_Center, around.m_Extents, i.pictures, Quat{}, 1 << puppet::kLayerOfPlayers, g::QueryTriggerInteraction::Ignore);
            for (int k = 0; k < n; k++) {
                const Pose at = il2::fast::pose(shape->get_transform()), his = il2::fast::pose(near[k]->get_transform());
                Vec3 out;
                float deep = 0;
                if (g::Physics::ComputePenetration(shape, at.p, at.q, near[k], his.p, his.q, out, deep)) return true;
            }
        }
    return false;
}

void Rails::let_players_pass(Thing thing, bool on) {
    const Body* item = impl_->things.find(thing);
    if (!item) return;
    const auto all_of = [&](const il2::Object* part) {
        for (g::Collider* shape : *il2::get_components<g::Collider>(part, il2::kChildren | il2::kInactiveToo))
            if (!shape->get_isTrigger()) puppet::let_players_pass(shape, puppet::Passes::Lies, on);
    };
    all_of(item->object.get());
    // Open it is not below its gun.
    if (const g::VirtualRigidbody* barrel = item->barrel.live(); barrel && !COOP_MUT("he_kicks_the_barrel")) all_of(barrel);
}

// ---- the end

void Rails::destroy(Thing thing) {
    Impl& i = *impl_;
    Body* item = i.things.find(thing);
    if (!item) return;
    item->going = true;
    i.attempt("take one of a handful", [&] { out_of_handful(i.anatomies, *item); });
    Assembly a;
    assemble(i.things, thing, a);
    if (Impl::all_going(a)) i.destroy_all(a);
    else i.doomed.push_back(thing);
}

void Rails::finish() {
    Impl& i = *impl_;
    const game::Applying applying;
    while (!i.doomed.empty()) {
        const Thing thing = i.doomed.back();
        i.doomed.pop_back();
        i.attempt("take a thing out of its group for good", [&] { i.end(thing); });
    }
    for (const auto& marker : std::exchange(i.old_markers, {}))
        if (marker.live()) il2::destroy_now(marker.get());
    for (const auto& object : std::exchange(i.stacks, {}))
        i.attempt("take a stack apart", [&] {
            auto* compound = object.live() ? il2::get_component<g::CompoundRigidbody>(object.get()) : nullptr;
            // Stored, in a hand, or on rails: then it has to stay together.
            if (g::MultiGrabInstance* stack = handful(compound); stack && !COOP_MUT("stacks_lie_about") && active(object->get_transform()) && (!compound->isKinematic() || COOP_MUT("stacks_come_apart_on_rails")) && !compound->interactable_backing()->get_IsBeingHeld())
                stack->Dissolve();
        });
    if (!i.starting.empty()) i.attempt("end the first frame of a thing", [&] { i.end_starting(); });
    i.attempt("give a thing its body back", [&] { i.anatomies.revive(); });
    i.anatomies.sweep(i.things);
    if (i.turn.empty())
        for (const auto& [thing, k] : i.tracks) i.turn.push_back(thing);
    for (int n = 0; n < kSwept && !i.turn.empty(); n++) {
        if (!i.things.find_going(i.turn.back())) i.tracks.erase(i.turn.back());
        i.turn.pop_back();
    }
}

void Rails::bury(bool all) {
    Impl& i = *impl_;
    if (i.graves.empty()) return;
    if (!all || COOP_MUT("graves_stay_open")) return i.bury();
    for (const Impl::Grave& grave : i.graves)
        if (g::GameObject* top = grave.top.live()) il2::destroy(top);
    i.graves.clear();
    i.shapes_left = 0;
}

void Rails::clear() {
    Impl& i = *impl_;
    i.tracks.clear();
    i.doomed.clear();
    i.graves.clear();
    i.shapes_left = 0;
    i.stacks.clear();
    i.old_markers.clear();
    i.turn.clear();
    i.starting.clear();
    i.anatomies.clear();
}

int Rails::marked_but_live() {
    Impl& i = *impl_;
    int n = 0;
    i.things.each([&](Body& item) {
        const Impl::Track* k = i.track(item.number);
        if (k && (k->held_still || k->led)) return;
        n += Impl::ours(il2::get_component<g::DoNotAutoStore>(item.object.get()));
    });
    return n;
}

void Rails::numbers(std::string& line) const {
    if (impl_->repaired) line += ", put back on rails " + std::to_string(impl_->repaired);
    if (impl_->taken_apart) line += ", taken apart " + std::to_string(impl_->taken_apart);
    if (!impl_->graves.empty()) line += ", going " + std::to_string(impl_->graves.size());
    if (impl_->feature.errors) line += ", errors on rails " + std::to_string(impl_->feature.errors);
}

}  // namespace coop::items
