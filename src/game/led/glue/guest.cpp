// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/GrabPoint.hpp"
#include "gen/Footlong/HandAnimator.hpp"
#include "gen/Footlong/HandCollider.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/InteractionHand.hpp"
#include "gen/Footlong/InteractionHand_GrabInfo.hpp"
#include "gen/Footlong/MeleeWeapon.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/Throwable.hpp"
#include "gen/Footlong/VelocityEstimator.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"
#include "il2/fast.hpp"
#include "il2/il2.hpp"

#include "game/led/glue/guest.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "base/mutation.hpp"
#include "game/bodies/bodies.hpp"
#include "game/enemies/enemies.hpp"
#include "game/local_player.hpp"
#include "game/puppet/puppet.hpp"
#include "game/schema.hpp"
#include "mod/module.hpp"
#include "rep/replicator.hpp"

namespace coop::led::glue {

namespace g = ::game;
namespace app = mod::app;

namespace {

constexpr float kLooksAt = 3;  // metres: who is further away from a thing than this and its length is not asked
constexpr float kMost = 0.97f, kQuickestTurn = 100;  // of a limit; rad/s, of all that can be held (Throwable.Start)
constexpr float kTurns = 10, kGoes = 1;  // degrees, metres between two network ticks: he has not gone there, the game has put him there

/// The game has turned the way that is left into a speed (Throwable.OnFixedUpdate); this is that way.
Pose wanted_by(const Pose& is, const Moves& m, float responsiveness, float dt) {
    if (!(responsiveness > 0)) return is;
    const float turn = length(m.spin) * dt / (responsiveness * responsiveness) * kRadToDeg;
    // Less than half a degree it turns more gently.
    const float degrees = turn >= 0.5f ? turn : std::sqrt(turn * 0.5f);
    return {is.p + m.velocity * (dt / responsiveness), turn > 1e-5f ? normalized(axis_angle(normalized(m.spin), degrees * kDegToRad) * is.q) : is.q};
}

bool alive_there(puppet::Puppet* p) { return p && p->complete() && !p->gone(); }

/// To the nearest picture of an enemy.
float gap_to_enemies(const Pose& item, std::span<const Box> boxes, float reach) {
    float best = std::numeric_limits<float>::infinity();
    app::registry().each(game::kEnemy, [&](rep::Entity& e) {
        puppet::Puppet* he = enemies::puppet_of(e.id);
        if (!alive_there(he)) return;
        Stand s;
        s.links = he->links();
        float near_ = std::numeric_limits<float>::infinity();
        for (int i = 0; i < kLinks; i++)
            if (!(s.gone[size_t(i)] = he->exploded(i))) near_ = std::min(near_, distance(s.links[size_t(i)].p, item.p));
        if (near_ > kLooksAt + reach) return;
        if (const Place place = nearest(s, item, boxes); place.link >= 0) best = std::min(best, place.gap);
    });
    return best;
}

}  // namespace

Guest::Mine* Guest::with(rep::EntityId id) {
    const auto it = std::ranges::find(mine_, id, &Mine::id);
    return it == mine_.end() ? nullptr : &*it;
}

void Guest::look_at_hands() {
    for (Mine& m : mine_) m.in_hand = false;
    for (const items::Hand h : {items::kLeft, items::kRight}) {
        const rep::EntityId id = items::in_hand(h).item;
        if (id == rep::kNoEntity) continue;
        Mine* m = with(id);
        if (!m) {
            m = &mine_.emplace_back();
            m->id = id;
        }
        m->in_hand = true;
    }
}

void Guest::steps() {
    for (Mine& m : mine_) {
        m.wanted.reset();
        if (m.weapon && m.in_hand && m.held.there()) m.before = m.held.moves();
    }
}

/// The game has a limit for how fast it changes the motion of a thing, and what is stopped by the picture of somebody, who gives way to nothing, is twisted so far there that it is reached:
/// then that motion does not say how his hand has it. It is still turned in his hand as before.
void Guest::stepped() {
    const float dt = il2::fast::fixed_delta_time();
    for (Mine& m : mine_) {
        if (!m.weapon || !m.in_hand || !m.held.there() || il2::fast::kinematic(m.held.body.get())) continue;
        g::Throwable* t = m.held.throwable;
        g::Interactable* whole = t->get_interactable();
        g::InteractionHand* first = il2::alive(whole) ? whole->get_MainHoldingHand() : nullptr;
        if (!il2::alive(first)) continue;
        Moves moves = m.held.moves();
        moves.velocity = moves.velocity - t->appliedCharacterVelocity();
        const Hold hold = hold_of(t);
        const Pose top = il2::fast::pose(m.held.top.get());
        Pose wanted = wanted_by(top, moves, hold.responsiveness, dt);
        const Vec3 way = wanted.p - top.p;
        const Quat palm = il2::fast::rotation(first->get_transform());
        if (std::exchange(m.hand, static_cast<const void*>(first)) != first) m.turned.reset();
        const float turns = length(moves.spin);
        const bool all = length(moves.spin - m.before.spin) < kMost * hold.torque * dt && turns < kMost * kQuickestTurn;
        if (all || !m.turned) m.turned = inverse(palm) * wanted.q;
        else if (!COOP_MUT("he_tells_how_it_is_twisted")) wanted.q = normalized(palm * *m.turned);
        // The grip goes into the palm, however the thing is turned now. The place that is told is where it is when it is turned as he wants it.
        m.loose = !il2::alive(first->grabInfo().grabPoint.get());
        const Vec3 grip = m.loose ? Vec3{} : m.held.body->get_centerOfMass();
        if (!COOP_MUT("he_tells_how_it_is_twisted")) wanted.p = top.point(grip) + way - wanted.q * grip;
        m.wanted = wanted * relative(top, m.held.pose());
    }
}

std::optional<Pose> Guest::wants(rep::EntityId id) const {
    const auto it = std::ranges::find(mine_, id, &Mine::id);
    return it == mine_.end() ? std::nullopt : it->wanted;
}

void Guest::leaps(g::Throwable* t, const Pose& from, const Pose& to) {
    for (Mine& m : mine_) {
        if (m.held.throwable.get() != t || !m.held.there()) continue;
        const Pose way = to * inverse(from), is = m.held.pose();
        m.teller.leapt(is, way * is, app::frame().now);
        if (m.wanted) m.wanted = way * *m.wanted;
    }
}

void Guest::opens(g::Throwable* t) {
    for (Mine& m : mine_)
        if (m.held.throwable.get() == t && m.held.there()) m.teller.opens(m.held.moves());
}

bool Guest::tell(Mine& m, double now) {
    rep::Replicator& registry = app::registry();
    const rep::Entity* e = registry.find(m.id);
    const bool his = e && e->owner == app::self();
    const auto over = [&] {
        if (!m.teller.ends() || !his) return false;
        Wish last;
        last.over = true, last.beat = !m.beat, last.saw = registry.host_time();
        bytes_.clear();
        if (write(bytes_, last, registry.host_time())) registry.set_stream(m.id, game::item_stream::kWish, bytes_, registry.host_time());
        return false;
    };
    if (!his || !m.held.look(m.id)) return over();
    if (!m.weapon) m.weapon = il2::get_component_in_children<g::MeleeWeapon>(m.held.top.get(), true) != nullptr;
    g::Throwable* t = m.held.throwable;
    const rep::EntityId in_whom = m.weapon ? items::stuck_in(m.id) : rep::kNoEntity;
    const bool in = in_whom != rep::kNoEntity && enemies::puppet_of(in_whom) != nullptr;
    const Moves moves = m.held.moves();
    // Whoever lets go of it over his holster has thrown it, for the game, and then it is switched off where his hand was: thrown for good, and as fast as the hand. It is nowhere any more.
    const bool flies = Teller::flies(t->IsBeingThrown_backing(), length(moves.velocity)) && (il2::fast::active_in_hierarchy(m.held.top->get_gameObject()) || COOP_MUT("what_he_has_put_away_flies_on"));
    if (!m.in_hand && !in && !flies) return over();
    if (!m.weapon) return true;

    const Pose is = m.held.pose();
    Teller::Now what;
    what.in = in;
    what.speed = length(moves.velocity) + length(moves.spin) * m.held.reach;
    what.gap = in ? 0 : gap_to_enemies(is, m.held.boxes, m.held.reach);
    if (!in && std::isfinite(what.gap) && beside_his_own(is.p, m.held.reach)) what.gap = std::numeric_limits<float>::infinity();
    what.powers = my_powers();
    const Teller::Says says = m.teller.tick(what, now);
    if (!says.wish) return true;

    Wish w;
    w.place = m.in_hand && m.wanted ? *m.wanted : is;
    w.saw = registry.playback(rep::kHost).time;
    w.held = m.in_hand;
    w.in = in, w.loose = m.loose;
    w.over = says.last;
    w.beat = m.beat = !m.beat;
    w.leaps = m.teller.leaps(), w.leap = says.leap, w.powers = says.powers;
    if (m.in_hand) {
        m.teller.holds();
        w.centre = relative(is, il2::fast::pose(m.held.top.get())).point(m.held.body->get_centerOfMass());
        g::Interactable* whole = t->get_interactable();
        g::InteractionHand* first = il2::alive(whole) ? whole->get_MainHoldingHand() : nullptr;
        if (g::VelocityEstimator* measured = il2::alive(first) ? first->velocityEstimator().get() : nullptr; il2::alive(measured)) w.hand = length(measured->GetVelocityEstimate());
    } else {
        const Moves goes = m.teller.goes_on(in, moves);
        w.velocity = goes.velocity, w.spin = goes.spin;
    }
    bytes_.clear();
    const double said = registry.host_time();
    if (write(bytes_, w, said)) registry.set_stream(m.id, game::item_stream::kWish, bytes_, said);
    return true;
}

/// A bare hand is told of like a thing: where its player wants it, and not where the picture of somebody has stopped it. The game lets a hand touch nothing while it holds
/// something, while its menu is open, and after it has let go of something until it is clear of that.
void Guest::tell_hand(items::Hand which, double now) {
    Bare& b = bare_[size_t(which)];
    rep::Replicator& registry = app::registry();
    const rep::EntityId me = bodies::entity_of(app::self());
    const rep::FieldId field = rep::FieldId(game::player_stream::kFist + int(which));
    const auto say = [&](Wish& w) {
        w.beat = b.beat = !b.beat;
        bytes_.clear();
        const double said = registry.host_time();
        if (write(bytes_, w, said)) registry.set_stream(me, field, bytes_, said);
    };
    g::InteractionHand* hand = local::hand(which);
    g::Player* rig = local::rig();
    bool solid = me != rep::kNoEntity && il2::alive(hand) && il2::alive(rig) && (bodies::my_life() == bodies::Life::Alive || COOP_MUT("the_dead_strike")) && b.palm.look(hand->collider().get());
    if (solid && !COOP_MUT("he_strikes_with_a_full_hand")) solid = !b.palm.hand->isHoldingObject() && !b.palm.hand->isUsingWristMenu() && !b.palm.hand->waitingForClear();
    if (!solid) {
        b.was.reset(), b.room.reset();
        if (!b.teller.ends() || me == rep::kNoEntity || COOP_MUT("nobody_hears_that_his_hand_is_gone")) return;
        Wish last;
        last.over = true, last.saw = registry.host_time();
        return say(last);
    }
    // The game takes this for its aim before each step (InteractionHand.FixedUpdate).
    g::HandCollider* palm = b.palm.hand;
    const Pose wanted = il2::fast::pose(palm->animator()->get_transform()), room = il2::fast::pose(rig->_transPlayspace().get());
    const float since = float(now - b.then);
    Teller::Now what;
    if (b.was && since > 0) {
        what.speed = distance(b.was->p, wanted.p) / since;
        const Pose way = room * inverse(*b.room), there = way * *b.was;
        if ((angle_between(way.q, {}) > kTurns * kDegToRad || distance(there.p, b.was->p) > kGoes) && !COOP_MUT("his_hand_flies_after_him")) b.teller.leapt(*b.was, there, now), what.speed = distance(there.p, wanted.p) / since;
    }
    b.was = wanted, b.room = room, b.then = now;
    what.gap = gap_to_enemies(wanted, b.palm.boxes, b.palm.reach);
    if (std::isfinite(what.gap) && beside_his_own(wanted.p, b.palm.reach)) what.gap = std::numeric_limits<float>::infinity();
    what.powers = my_powers();
    const Teller::Says says = b.teller.tick(what, now);
    if (!says.wish) return;

    Wish w;
    w.place = wanted;
    w.saw = registry.playback(rep::kHost).time;
    w.over = says.last;
    w.leaps = b.teller.leaps(), w.leap = says.leap, w.powers = says.powers;
    w.grip = is_closed(palm);
    if (!COOP_MUT("he_does_not_say_what_has_stopped_it")) w.centre = inverse(wanted).point(il2::fast::position(b.palm.top.get()));
    if (g::VelocityEstimator* measured = hand->velocityEstimator().get(); il2::alive(measured)) w.hand = length(measured->GetVelocityEstimate());
    say(w);
}

void Guest::late(double now) {
    look_at_hands();
    if (!app::registry().network_tick()) return;
    for (const items::Hand hand : {items::kLeft, items::kRight}) tell_hand(hand, now);
    std::erase_if(mine_, [&](Mine& m) { return !tell(m, now); });
}

void Guest::is_out(rep::EntityId id) {
    const rep::Entity* e = app::registry().find(id);
    if (e && e->owner == app::self() && !COOP_MUT("he_does_not_hear_that_it_is_out")) items::take_out(id);
}

int Guest::near() const {
    const auto told = [](const auto& one) { return one.teller.near(); };
    return int(std::ranges::count_if(mine_, told) + std::ranges::count_if(bare_, told));
}

}  // namespace coop::led::glue
