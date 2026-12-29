// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/Bag.hpp"
#include "gen/Footlong/HandCollider.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/InteractionHand.hpp"
#include "gen/Footlong/MeleeWeapon.hpp"
#include "gen/Footlong/SosigHands.hpp"
#include "gen/Footlong/SosigHands_Hand.hpp"
#include "gen/Footlong/SosigHoldable.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigLink.hpp"
#include "gen/Footlong/SosigWearable.hpp"
#include "gen/Footlong/Throwable.hpp"
#include "gen/Footlong/VirtualRigidbody.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Pose.layout.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Physics.hpp"
#include "gen/UnityEngine.PhysicsModule/QueryTriggerInteraction.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "il2/fast.hpp"
#include "il2/il2.hpp"

#include "game/led/glue/host.hpp"

#include <algorithm>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/applying.hpp"
#include "game/bodies/bodies.hpp"
#include "game/enemies/enemies.hpp"
#include "game/local_player.hpp"
#include "game/schema.hpp"
#include "mod/module.hpp"
#include "rep/replicator.hpp"

namespace coop::led::glue {

namespace g = ::game;
namespace app = mod::app;

namespace {

constexpr float kWatched = 4;       // metres from the eyes of a guest: who is nearer is remembered for a second
constexpr float kAhead = 0.3f;      // seconds: and so much further along the way of what he throws
constexpr float kGoesOn = 0.3f;     // m/s
constexpr float kNoThrow = 3;       // m/s: what is slower than this he has only let go of
constexpr float kStrays = 0.1f;     // metres

/// The enemy whose link, clothes or weapon this is. What he wears can be the body for the physics, and the link hangs below it.
rep::EntityId whose(g::Rigidbody* body) {
    if (!il2::alive(body)) return rep::kNoEntity;
    g::SosigBody* he = nullptr;
    if (auto* link = il2::get_component_in_children<g::SosigLink>(body, true)) {
        he = link->body();
    } else if (COOP_MUT("a_helmet_is_not_him")) {
        return rep::kNoEntity;
    } else if (auto* worn = il2::get_component_in_children<g::SosigWearable>(body, true); worn && il2::alive(worn->WornBy_backing().get())) {
        he = worn->WornBy_backing();
    } else if (auto* held = il2::get_component_in_children<g::SosigHoldable>(body, false); held && held->heldBy() && il2::alive(held->heldBy()->hands().get())) {
        g::Sosig* holder = held->heldBy()->hands()->sosig();
        he = il2::alive(holder) ? holder->body().get() : nullptr;
    }
    g::Sosig* sosig = il2::alive(he) ? he->sosig().get() : nullptr;
    const rep::EntityId id = il2::alive(sosig) ? enemies::entity_of(sosig->get_gameObject()) : rep::kNoEntity;
    return id != rep::kNoEntity && enemies::sosig_of(id) == sosig ? id : rep::kNoEntity;  // else a picture, or somebody whom only this machine has
}

/// She looks into it, or has just shut it.
bool is_open_bag(g::Transform* top) {
    auto* bag = il2::get_component<g::Bag>(top);
    return bag && bag->_open();
}

/// The enemy in whom its blade is here.
rep::EntityId sticks_in(rep::EntityId thing, int* link = nullptr, rep::EntityId* blade = nullptr) {
    const rep::EntityId who = items::stuck_in(thing, link, blade);
    return who != rep::kNoEntity && enemies::sosig_of(who) ? who : rep::kNoEntity;
}

g::Pose raw(const Pose& p) { return {p.p, p.q}; }

/// He holds it through a wall or a door, for nothing hinders a real hand. In his game it has stayed before that, and there it is shown.
bool wall_between(const std::vector<Box>& boxes, const Pose& shown, const Pose& wanted) {
    constexpr i32 kWalls = 1 << 3;  // Environment: walls, floors and doors, and no thing and nobody
    return std::ranges::any_of(boxes, [&](const Box& b) {
        const Vec3 h = b.half;
        const Vec3 end = h.x >= h.y && h.x >= h.z ? Vec3{h.x, 0, 0} : h.y >= h.z ? Vec3{0, h.y, 0} : Vec3{0, 0, h.z};
        return std::ranges::any_of(std::array{end, Vec3{}, -end}, [&](Vec3 at) { return g::Physics::Linecast(shown.point(b.at.point(at)), wanted.point(b.at.point(at)), kWalls, g::QueryTriggerInteraction::Ignore); });
    });
}

const g::Rigidbody* body_of(const Host::One& one) { return one.held.body.get(); }
const g::Rigidbody* body_of(const Fists::One& one) { return one.palm.body.get(); }

}  // namespace

// ---- what is known

Host::One* Host::find(rep::EntityId id) {
    const auto it = std::ranges::find_if(all_, [&](const auto& one) { return one->id == id; });
    return it == all_.end() ? nullptr : it->get();
}

Host::One& Host::known(rep::EntityId id, rep::PeerId who) {
    if (One* one = find(id)) return *one;
    all_.push_back(std::make_unique<One>());
    all_.back()->id = id, all_.back()->who = who;
    all_.back()->lead.stood_still(stood_);
    return *all_.back();
}

void Host::streamed(const rep::Entity& e, double now) {
    Wish w;
    const double said = e.stream_time(game::item_stream::kWish);
    if (e.owner == app::self() || !read(e.stream(game::item_stream::kWish), said, w)) return;
    One& one = known(e.id, e.owner);
    if (one.who != e.owner) one.who = e.owner, one.lead.changes_hands(now);
    one.lead.hears(said, w, now);
}

void Host::owner_changed(const rep::Entity& e, rep::PeerId left, double now) {
    One* one = find(e.id);
    if (!one) return;
    one->out_of = rep::kNoPeer;
    if (left != rep::kNoPeer && one->lead.leads() && !COOP_MUT("what_a_leaver_has_thrown_is_hers")) one->out_of = left, one->arm = one->lead.powers();
    if (one->who == e.owner) return;
    one->who = e.owner;
    one->lead.changes_hands(now);
    one->flies = false;
}

void Host::ended(rep::EntityId id) {
    if (One* one = find(id)) hangs(*one, rep::kNoEntity, 0);
    std::erase_if(all_, [&](const auto& one) { return one->id == id; });
}

void Host::forget() {
    apart_.keep({});
    all_.clear();
    fists.forget();
    enemies_.clear();
    weapons_.clear();
    leading_ = let_go_ = 0;
    stood_ = 0;
}

// ---- once per frame

void Host::begin(One& one, double now) {
    one.lead.begins(now);
    one.flies = false;
    one.turns.reset();
    // What sticks in somebody stays where it is, whoever pulls at it, and also while nobody does. Everything else begins where his hand has it.
    const rep::EntityId in = sticks_in(one.id);
    one.placed = in != rep::kNoEntity;
    if (one.placed && !COOP_MUT("it_falls_out_before_he_pulls")) one.lead.is_in(in, now);
    one.held = {};
    COOP_DEBUG("blows: %u is led by %d", one.id, one.who);
}

void Host::end(One& one, double now) {
    hangs(one, rep::kNoEntity, 0);
    one.lead.ends(now);
    COOP_DEBUG("blows: %u is not led any more", one.id);
}

/// What the items lead without having been asked for it, and what they do not lead any more, because it is the host's own now or is gone.
void Host::look_who_is_led(double now) {
    // The host has it from now on, because it sticks in one of her enemies (items: keep_in_him). What he has told of it until now is still about what has been led.
    for (const auto& one : all_)
        if (const rep::Entity* e = one->lead.leads() && one->who != app::self() ? app::registry().find(one->id) : nullptr; e && e->owner == app::self() && !COOP_MUT("what_leaves_his_hand_is_hers"))
            one->out_of = one->who, one->arm = one->lead.powers();
    seen_.clear();
    items::each_led([&](const items::Led& it) {
        seen_.push_back(it.item);
        One& one = known(it.item, it.owner);
        if (!one.lead.leads()) begin(one, now);
    });
    for (const auto& one : all_)
        if (one->lead.leads() && std::ranges::find(seen_, one->id) == seen_.end()) end(*one, now);
}

/// The host's headset was off, or her game has hung. The guest has gone on, and nothing of that has happened here: what his strokes have done meanwhile only his pictures know, and where his hand
/// is now the copy has not gone. It begins there anew, as after a silence of his, and does not fly through whoever is in between. He is played back a third of a second behind what he says then:
/// until that is over nothing is led.
void Host::has_stood_still(double now) {
    stood_ = app::registry().host_time();
    for (const auto& one : all_) {
        one->lead.stood_still(stood_);
        if (!one->lead.leads()) continue;
        items::lead_no_more(one->id, one->lead.in() != rep::kNoEntity);
        end(*one, now);
    }
    fists.stood_still(stood_, now);
}

void Host::update(double now) {
    if (now - now_ > Lead::kSilent && !COOP_MUT("her_absence_is_one_long_step")) has_stood_still(now);
    now_ = now;
    weapons_.clear();
    if (all_.empty() && COOP_MUT("nobody_looks_who_is_led")) return;
    look_who_is_led(now);
    rep::Replicator& registry = app::registry();
    leading_ = let_go_ = 0;
    for (const auto& kept : all_) {
        One& one = *kept;
        if (one.out_of != rep::kNoPeer && !still_thrown(one)) {
            COOP_DEBUG("blows: %u is thrown no more, and what it does is not the deed of %d any more; %.2f m/s", one.id, one.out_of, double(one.held.there() ? length(one.held.moves().velocity) : -1));
            one.out_of = rep::kNoPeer;
        }
        let_go_ += one.out_of != rep::kNoPeer;
        one.lead.frame(registry.playback(one.who), now);
        const Wish* wish = one.lead.wish();
        const bool beside = wish && !wish->in && one.lead.in() == rep::kNoEntity && beside_one_he_does_not_see(one.who, wish->place.p, one.held.reach);
        if (wish && !beside && !one.lead.leads() && items::lead(one.id, wish->in)) begin(one, now);
        if (!one.lead.leads()) continue;
        const rep::EntityId in = one.lead.in();
        // He has drawn it out of him while nothing of it came here: her headset was off, or it became his only when he had gone away with it. Then nobody will ever pull at it.
        const bool drawn = in != rep::kNoEntity && !one.lead.wish() && one.lead.quiet(now) > Lead::kSilent && items::said_in(one.id) == rep::kNoEntity && !COOP_MUT("it_hangs_there_for_ever");
        if (one.lead.over() || (!one.lead.wish() && in == rep::kNoEntity) || drawn || beside) {
            // Nobody pulls at it any more. While it sticks in somebody and he has only fallen silent it hangs there.
            items::lead_no_more(one.id, in != rep::kNoEntity);
            end(one, now);
            continue;
        }
        leading_++;
        if (one.hangs_in != rep::kNoEntity && sticks_in(one.id) == rep::kNoEntity) hangs(one, rep::kNoEntity, 0);
        items::show_led(one.id, one.lead.seen(now) || COOP_MUT("one_never_sees_the_copy"));
        if (!one.lead.is_out(now)) continue;
        COOP_DEBUG("blows: %u is in nobody here", one.id);
        registry.send_event(one.id, game::kCutOver, {}, rep::Audience::owner(), rep::Delivery::Ordered);
    }
    std::erase_if(all_, [&](const auto& one) { return one->out_of == rep::kNoPeer && one->lead.forgotten(now); });
    fists.update(now);
    if (leading_ > 0) hosts_ = my_powers();
    nobody_bumps_into_it();
    look_for_enemies();
}

void Host::nobody_bumps_into_it() {
    sides_.clear();
    if (leading_ + fists.leading() > 0) {
        for (const auto& one : all_)
            if (one->lead.leads())
                if (const items::Moving m = items::moving(one->id)) sides_.push_back({m.top, one->who, true});
        for (const auto& one : fists.all())
            if (one->lead.leads() && one->palm.there()) sides_.push_back({one->palm.top, one->who, true});
        for (const local::Hand h : {local::kLeft, local::kRight}) {
            if (const items::Moving m = items::moving(items::in_hand(h).item)) sides_.push_back({m.top, app::self(), false, is_open_bag(m.top)});
            g::InteractionHand* hand = local::hand(h);
            g::HandCollider* palm = il2::alive(hand) ? hand->collider().get() : nullptr;
            if (g::Rigidbody* own = il2::alive(palm) ? palm->rigidbody().get() : nullptr; il2::alive(own)) sides_.push_back({own->get_transform(), app::self(), false});
        }
    }
    apart_.keep(sides_);
}

void Host::late() {
    for (const auto& one : all_)
        if (one->lead.leads()) leaps(*one);
    shown_ = app::registry().host_time();
}

/// Those who can be struck by a guest. Nobody else is remembered.
void Host::look_for_enemies() {
    for (const auto& e : enemies_) e->wanted = false;
    flies_.clear();
    // Whoever is struck by what he throws has to be known from before it is there, for he has seen him where he was then.
    if (!bodies::others().empty() && !COOP_MUT("nobody_looks_where_he_throws")) items::each_quick([&](Vec3 at, Vec3 velocity) { flies_.push_back({at, kWatched + length(velocity) * kAhead}); });
    if (!bodies::others().empty())
        app::registry().each(game::kEnemy, [&](rep::Entity& e) {
            Pose at;
            if (!app::pose_of(e.id, puppet::kTorso, at)) return;
            const bool close = std::ranges::any_of(bodies::others(), [&](const bodies::RemotePlayer& he) { return distance(he.eyes.p, at.p) < kWatched; }) ||
                               std::ranges::any_of(all_, [&](const auto& one) { return one->lead.wish() && distance(one->lead.wish()->place.p, at.p) < kWatched; }) ||
                               std::ranges::any_of(fists.all(), [&](const auto& one) { return one->lead.wish() && distance(one->lead.wish()->place.p, at.p) < kWatched; }) ||
                               std::ranges::any_of(flies_, [&](const auto& it) { return distance(it.first, at.p) < it.second; });
            if (!close) return;
            const auto it = std::ranges::find_if(enemies_, [&](const auto& other) { return other->id == e.id; });
            Enemy& he = it != enemies_.end() ? **it : *enemies_.emplace_back(std::make_unique<Enemy>(e.id));
            he.wanted = true;
        });
    std::erase_if(enemies_, [](const auto& e) { return !e->wanted; });
}

// ---- one step of the physics

void Host::step(double now) {
    now_ = now;
    if (enemies_.empty() && leading_ + fists.leading() == 0) return;
    for (const auto& e : enemies_)
        if (!e->step(shown_)) e->wanted = false;
    std::erase_if(enemies_, [](const auto& e) { return !e->wanted; });
    if (leading_ + fists.leading() == 0) return;
    const float dt = il2::fast::fixed_delta_time();
    for (const auto& one : all_)
        if (one->lead.leads() && one->held.look(one->id)) pull(*one, dt);
    for (const auto& one : fists.all())
        if (one->lead.leads() && one->palm.there()) pull(*one, dt);
}

void Host::hangs(One& one, rep::EntityId in, int link) {
    if (one.hangs_in != rep::kNoEntity && (one.hangs_in != in || one.hangs_at != link)) enemies::hangs_on_a_hand(one.hangs_in, one.hangs_at, false, false);
    one.hangs_in = in, one.hangs_at = link;
    if (in != rep::kNoEntity) enemies::hangs_on_a_hand(in, link, true, one.lead.powers().meat > 0);
}

/// His hand has opened: it flies as it has flown away from him.
void Host::set_free(One& one, const Wish& w, const Pose& at) {
    items::pulled(one.id, false);
    hangs(one, rep::kNoEntity, 0);
    one.flies = true;
    g::Rigidbody* body = one.held.body;
    if (one.lead.in() != rep::kNoEntity) {
        // It stays in him, and the game holds it there. If it was still going in when his hand opened it goes on.
        if (length(w.velocity) > kGoesOn && !COOP_MUT("it_stops_where_he_lets_go")) il2::fast::set_velocity(body, w.velocity), il2::fast::set_angular_velocity(body, w.spin);
        one.held.throwable->IsBeingThrown_backing() = true;
        return;
    }
    g::Transform* top = one.held.top;
    const Pose there = at * relative(one.held.pose(), il2::fast::pose(top));
    const Vec3 before = il2::fast::position(top);
    // As long as it has met nobody it begins where his hand has opened. The hand goes quickest then, and what has followed it since a moment ago is far behind.
    if (!one.placed || (!one.lead.seen(now_) && !COOP_MUT("it_flies_from_where_it_was"))) {
        il2::fast::set_pose(top, there), il2::fast::set_position(body, there.p), il2::fast::set_rotation(body, there.q);
        one.placed = true;
    }
    il2::fast::set_velocity(body, w.velocity), il2::fast::set_angular_velocity(body, w.spin);
    one.held.throwable->IsBeingThrown_backing() = true;
    COOP_DEBUG("blows: %u flies with %.1f m/s and %.0f rad/s, %.2f m from where it was", one.id, double(length(w.velocity)), double(length(w.spin)), double(distance(there.p, before)));
}

/// He has turned by stick, or has been put somewhere else. The game moves what he holds in the same moment, between two steps, and with it whatever hangs on it: him in whom it sticks.
void Host::leaps(One& one) {
    const Wish* w = one.lead.wish();
    const auto leap = w ? one.lead.law.leap(*w) : std::nullopt;
    if (!leap || !w->held || !one.placed || !one.held.look(one.id)) return;
    COOP_DEBUG("blows: %u goes %.2f m at once with him who holds it, and is in %u", one.id, double(distance(leap->from.p, leap->to.p)), one.lead.in());
    g::Throwable* t = one.held.throwable;
    t->OnHoldingCharacterInstantMove(raw(leap->from), raw(leap->to));
    const Pose way = leap->to * inverse(leap->from);
    if (angle_between(way.q, {}) > 0.1f * kDegToRad && !COOP_MUT("he_turns_once")) one.turns = way;
}

/// Who turns is turned once more by the game when the next step begins, with all that hangs on what he holds: it takes the turn for one of his legs, too
/// (Throwable.OnHoldingCharacterMove). The bodies go there and the objects do not, so the blade no longer finds him in whom it is, and is torn out.
void Host::turns_again(One& one) {
    if (!one.turns) return;
    const Pose way = *std::exchange(one.turns, std::nullopt);
    if (!one.lead.leads() || !one.held.there()) return;
    const auto once_more = [&](g::Rigidbody* body) {
        if (!il2::alive(body) || il2::fast::kinematic(body)) return;
        const Pose goes = way * Pose{body->get_position(), body->get_rotation()};
        body->MovePosition(goes.p), body->MoveRotation(goes.q);
    };
    once_more(one.held.body);
    g::Interactable* handle = one.held.throwable->get_interactable();
    g::VirtualRigidbody* own = il2::alive(handle) ? handle->get_virtualRigidbody() : nullptr;
    if (!il2::alive(own) || !own->jointedBodies()) return;
    for (g::VirtualRigidbody* other : *own->jointedBodies()) {
        g::Interactable* part = il2::alive(other) ? other->get_interactable() : nullptr;
        if (il2::alive(other) && !(il2::alive(part) && part->get_IsBeingHeld())) once_more(other->get_Rigidbody());  // else my player has him by the arm
    }
}

std::span<const Near> Host::those_near(Vec3 at, float reach, rep::EntityId in, Lead& lead) {
    near_.clear();
    for (const auto& e : enemies_) {
        float gap = 1e9f;
        const Stand& s = e->record().newest();
        for (size_t i = 0; i < size_t(kLinks); i++)
            if (!s.gone[i]) gap = std::min(gap, distance(s.links[i].p, at) - reach);
        if (gap > kNear && e->id != in) continue;
        near_.push_back({e->id, &e->record(), e->moves(), lead.touched(e->id), e->id == in});
    }
    const auto how_near = [&](const Near& n) { return n.in ? -1.0f : distance(n.record->newest().links[size_t(puppet::kTorso)].p, at); };
    std::ranges::sort(near_, {}, how_near);
    return near_;
}

/// His bare hand goes where it is wanted, or where he is by now whom it is to strike.
void Host::pull(Fists::One& one, float dt) {
    const Wish* w = one.lead.wish();
    if (!w) return;
    // A turn by stick, or a teleport: his hand goes with him at once and strikes nobody on the way.
    if (one.lead.law.leap(*w)) one.placed = false;
    fists.goes(one, one.lead.law.step(*w, one.palm.boxes, those_near(w->place.p, one.palm.reach, rep::kNoEntity, one.lead), dt), dt);
}

/// As the hand of the host's own player pulls at what it holds, only that this hand is somewhere else, and has seen him a moment ago.
void Host::pull(One& one, float dt) {
    turns_again(one);
    int link = 0;
    rep::EntityId blade = one.id;
    const rep::EntityId in = sticks_in(one.id, &link, &blade);
    if (in != one.lead.in()) COOP_DEBUG("blows: %u is in %u at %.3f, link %d", one.id, in, now_, link);
    one.lead.is_in(in, now_);
    const Wish* w = one.lead.wish();
    if (!w) {
        items::pulled(one.id, false);
        return hangs(one, rep::kNoEntity, 0);
    }
    const Pose goal = one.lead.law.step(*w, one.held.boxes, those_near(w->place.p, one.held.reach, in, one.lead), dt);
    if (!w->held) {
        // The game gives whatever leaves a hand the speed that the hand wanted for it, and with him that can have come to nothing: his other hand, a wall or somebody was in the way of what he has
        // only let go of. Here nothing is, and it would fly up and away. Then it goes on from where he has it, as fast as it is there.
        const bool strays = one.flies && !w->in && in == rep::kNoEntity && length(w->velocity) < kNoThrow && distance(one.held.pose().p, goal.p) > kStrays && !COOP_MUT("it_flies_where_it_likes");
        if (strays) one.placed = false;
        if (!one.flies || strays) set_free(one, *w, goal);
        return;
    }
    one.flies = false;

    g::Rigidbody* body = one.held.body;
    g::Transform* top = one.held.top;
    g::Throwable* t = one.held.throwable;
    Pose is = il2::fast::pose(top);
    const Pose item = one.held.pose(), beside = relative(item, is), wanted = goal * beside;
    items::pulled(one.id, true, weight_by(one.lead.powers()) / weight_by(hosts_));
    // For the game only he hangs on a hand who is joined to the very thing that is in it: who sticks on the bayonet of a rifle weighs what he weighs (Throwable.HasHeldJoint).
    // And he does so until the frame is over in which it has come out of him: only then the joint is gone.
    if (in != rep::kNoEntity || COOP_MUT("he_is_heavy_as_soon_as_it_is_out")) hangs(one, blade == one.id || COOP_MUT("he_hangs_on_a_bayonet_as_on_a_knife") ? in : rep::kNoEntity, link);
    const Vec3 grip = relative(is, item).point(w->centre);
    if (!COOP_MUT("it_is_held_by_its_middle")) body->set_centerOfMass(grip);
    body->WakeUp();
    if (!one.placed) {
        if (!wall_between(one.held.boxes, item, goal) || COOP_MUT("he_strikes_through_the_wall")) il2::fast::set_pose(top, wanted), il2::fast::set_position(body, wanted.p), il2::fast::set_rotation(body, wanted.q), is = wanted;
        il2::fast::set_velocity(body, {}), il2::fast::set_angular_velocity(body, {});
        one.placed = true;
    }
    const Moves moves = led::pull(is, one.held.moves(), wanted, hold_of(t), dt, w->loose ? Vec3{} : grip);
    il2::fast::set_velocity(body, moves.velocity);
    il2::fast::set_angular_velocity(body, moves.spin);
}

// ---- from the hooks

/// As long as the game takes it for thrown it counts as his who has thrown it, for whoever plays alone: until it lies still, or somebody grips it.
bool Host::still_thrown(One& one) {
    if (!one.held.look(one.id) || !one.held.throwable->IsBeingThrown_backing()) return false;
    g::Interactable* whole = one.held.throwable->get_interactable();
    return !il2::alive(whole) || !whole->get_IsBeingHeld();
}

Host::Striker Host::striker(g::MeleeWeapon* weapon) {
    One* one = leading_ + let_go_ > 0 ? one_of(weapon) : nullptr;
    if (!one) return {};
    if (one->lead.leads() && one->who != app::self()) return {one->who, one->lead.powers(), true};
    return one->out_of != rep::kNoPeer && still_thrown(*one) ? Striker{one->out_of, one->arm, false} : Striker{};
}

Host::One* Host::led_by(g::MeleeWeapon* weapon) {
    One* one = leading_ > 0 ? one_of(weapon) : nullptr;
    return one && one->lead.leads() ? one : nullptr;
}

Host::One* Host::one_of(g::MeleeWeapon* weapon) {
    if (!weapon) return nullptr;
    const auto known = std::ranges::find(weapons_, static_cast<const void*>(weapon), &std::pair<const void*, rep::EntityId>::first);
    rep::EntityId id = rep::kNoEntity;
    if (known != weapons_.end()) id = known->second;
    else weapons_.emplace_back(weapon, id = items::whole_of(items::entity_of(weapon)));
    return id != rep::kNoEntity ? find(id) : nullptr;
}

void Host::touches(One& one, g::Rigidbody* body) { one.lead.touches(whose(body), now_); }

bool Host::is_led(const g::Rigidbody* body) const {
    if (!body || !anything_here()) return false;
    const auto by_this = [&](const auto& one) { return one->lead.leads() && body_of(*one) == body; };
    return std::ranges::any_of(fists.all(), by_this) || std::ranges::any_of(all_, by_this);
}

bool Host::may_strike(One& one, g::Collider* touched) {
    const rep::EntityId he = il2::alive(touched) ? whose(touched->get_attachedRigidbody()) : rep::kNoEntity;
    return he != rep::kNoEntity && !one.lead.passes(he, now_);
}

Stroke Host::stroke(rep::EntityId thing, rep::EntityId enemy, rep::PeerId from, double said, double waited) {
    One* one = find(items::whole_of(thing));
    return counted(one && one->who == from ? one->lead.stroke(enemy, said, waited, now_) : Stroke::Counts, std::to_string(thing), enemy, from, waited);
}

Stroke Host::stroke(items::Hand hand, rep::EntityId enemy, rep::PeerId from, double said, double waited) {
    Fists::One* one = fists.find(from, hand);
    return counted(one ? one->lead.stroke(enemy, said, waited, now_) : Stroke::Counts, hand == items::kLeft ? "a left hand" : "a right hand", enemy, from, waited);
}

Stroke Host::counted(Stroke counts, const std::string& what, rep::EntityId enemy, rep::PeerId from, double waited) {
    if (counts == Stroke::Later) return counts;
    counts == Stroke::Counts ? told_++ : done_++;
    COOP_DEBUG("blows: %s has struck %u for %d, %s, %.0f ms after he said so", what.c_str(), enemy, from, counts == Stroke::Counts ? "and that counts" : "and the host's game has seen to it", waited * 1000);
    return counts;
}

bool Host::touches(Fists::One& one, g::Rigidbody* body) {
    const rep::EntityId he = whose(body);
    one.lead.touches(he, now_);
    return he != rep::kNoEntity && !one.lead.passes(he, now_);
}

void Host::numbers(std::string& line) const { line += "led " + std::to_string(leading_) + ", bare hands " + std::to_string(fists.leading()) + ", strokes seen to here " + std::to_string(done_) + ", taken from him " + std::to_string(told_) + ", enemies remembered " + std::to_string(enemies_.size()); }

void Host::give_back(double now) {
    for (const auto& one : all_) {
        if (!one->lead.leads()) continue;
        items::lead_no_more(one->id);
        end(*one, now);
    }
    forget();
}

}  // namespace coop::led::glue
