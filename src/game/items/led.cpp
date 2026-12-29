// What a guest has, and what stands here for it is a body of the host's physics all the same: his hand pulls at it over the wire, and the game finds by
// itself what that does to an enemy (docs/COMBAT.md, 14). Who pulls, and where to, is not asked here (game/led); here is which object it is, what is seen of it, and what
// becomes of it when it changes hands. What sticks in an enemy is never put on rails on the machine that moves him: a joint has to be between two bodies.
#include <algorithm>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/applying.hpp"
#include "game/items/core.hpp"
#include "game/schema.hpp"

namespace coop::items {

namespace {
constexpr rep::FieldId kCutField = game::item_state::kCut;
}  // namespace

Thing Core::thing_of(const Real& real, EntityId id) {
    for (const Real::Member& m : real.members)
        if (m.item == id) return m.thing;
    return 0;
}

/// Of which kind this is: another one than the one with which a gun was built makes no other weapon of it. A magazine, a round, a sight; not a bayonet.
bool Core::is_loose(const Item& m) {
    const Port::Strikes how = port_.strikes(m.info.def);
    return (how == Port::Strikes::No || how == Port::Strikes::Unknown) && !COOP_MUT("a_new_magazine_is_a_new_gun");
}

/// An object that is made of the same things as the group is now, whatever has happened to it since it was made: rounds that are gone, a light that is on. Unless it is to be
/// `whole`, the gun itself and what one strikes with is enough: he takes the next magazine in every fight, and then there is no time to build a gun.
Core::Real* Core::copy_of(Item& l, bool whole) {
    for (Real* r : {l.real, l.shown_by}) {
        if (!r || r->broken || !thing_of(*r, l.id)) continue;
        bool good = true;
        each_member(l, [&](Item& m) { good &= thing_of(*r, m.id) != 0 || (!whole && is_loose(m)); });
        for (const Real::Member& m : r->members) {
            const Item* item = m.item == Content::kUnknown ? nullptr : find(m.item);
            if (m.item == Content::kUnknown || (item && &leader(*item) == &l)) continue;
            good &= !whole && item && is_loose(*item);
        }
        if (good) return r;
    }
    return nullptr;
}

Core::Real* Core::led(const Item& l) {
    for (Real* r : {l.real, l.shown_by})
        if (r && r->led && (!r->of || &leader(*r->of) == &l)) return r;  // else it has been taken off that
    return nullptr;
}

/// From now on this is what stands here for it, although it is not exactly what its owner has written down.
void Core::stands_for(Item& l, Real& real) {
    if (l.real == &real) return;
    if (l.real) l.real->of = nullptr, untidy_ = true;
    if (real.of && real.of != &l) real.of->real = nullptr;
    real.of = &l;
    l.real = &real;
}

Thing Core::lead(EntityId id, bool in) {
    Item* l = find(id);
    if (!l || l->up || !in_world() || !stands_ || self_ != rep::kHost || owned(*l) || !l->placed || is_used_up(*l) || nowhere_here(*l)) return 0;
    // Whoever has a bag open in his hand looks into it, and strikes nobody with it: it goes with his hand, for all to see and to reach into.
    if (stands_open(*l) && !COOP_MUT("open_bags_are_led")) return 0;
    Real* real = copy_of(*l);
    const Thing t = real ? thing_of(*real, id) : 0;
    if (!t || gone_already(t)) return 0;
    if (real->led) return t;
    if (!port_.can_strike(t)) return 0;
    game::Applying applying;
    stands_for(*l, *real);
    wake_up(*real, t, l->shown);
    if (in && l->stuck && port_.moved_here(l->stuck.body) && !COOP_MUT("he_is_stabbed_once_more")) stick_in(*l, t);
    look_again(*l);
    return t;
}

void Core::wake_up(Real& real, Thing by, const Pose& at) {
    hold(real, false, false);  // of a bag that he has just shut
    if (!real.active) port_.move(by, at);
    if (real.inside) port_.in_a_body(by, real.inside = false);
    // The pictures of its parts have come one after the other, and what had one was taken out of the object, with its shape. All of it strikes.
    if (!COOP_MUT("half_a_gun_is_led"))
        for (Real::Member& m : real.members)
            if (std::exchange(m.hidden, false) && m.thing) port_.hide(m.thing, false);
    port_.lead(by);
    real.active = real.led = true;
    real.itself = real.pulled = false;
    // What a guest does to a player his own machine decides, and his picture must not be pushed by it.
    if (!COOP_MUT("a_led_knife_meets_players"))
        for (const Real::Member& m : real.members)
            if (Known* k = known(m.thing)) let_pass(*k, Known::Meets::Lies);
    refresh(real);
}

void Core::lead_no_more(EntityId id, bool drawn) {
    Item* l = find(id);
    Real* real = l ? led(*l) : nullptr;
    if (!real) return;
    game::Applying applying;
    if (drawn)
        if (const Thing t = thing_of(*real, id)) port_.draw_out(t);
    back_on_rails(*real);
    look_again(*l);
}

void Core::back_on_rails(Real& real) {
    shut_real(real, false);
    for (Real::Member& m : real.members)
        if (std::exchange(m.gone, false)) m.hidden = true;
        else if (std::exchange(m.hidden, false) && m.thing) port_.unseen(m.thing, false);
    real.led = real.itself = real.pulled = false;
    for (const Real::Member& m : real.members)
        if (m.thing) port_.put_on_rails(m.thing);
    real.displaced = true;
    real.active = true;
    refresh(real);
    move_real(real);
}

void Core::show_led(EntityId id, bool on) {
    Item* l = find(id);
    Real* real = l ? led(*l) : nullptr;
    if (!real || real->itself == on) return;
    real->itself = on;
    look_again(*l);
}

void Core::pulled(EntityId id, bool on) {
    Item* l = find(id);
    Real* real = l ? led(*l) : nullptr;
    if (!real || real->pulled == on) return;
    real->pulled = on;
    if (!on) look_again(*l);
}

/// It sticks in an enemy of this machine and is in nobody's hand: then it is this machine's, or two would have a word in it. What stands here for it goes on as it is, with the
/// joint that it has in him; if there is none, because there was no copy when he was stabbed, it gets one in take_over(). True: it is mine now.
bool Core::keep_in_him(Item& l) {
    if (self_ != rep::kHost || l.place.kind != Place::Kind::Free || !l.real || COOP_MUT("the_cut_ends_with_the_owner")) return false;
    // In the hub it has come out of somebody's stash, and goes back into it: there he keeps it, and what stands here for it is led as long as it is in him.
    if (somebodys_own(l) && !COOP_MUT("a_merchant_keeps_the_knife")) return false;
    const Thing t = thing_of(*l.real, l.id);
    Port::Cut cut;
    const bool in_him = l.real->led ? t && port_.stuck_in(t, cut) && port_.moved_here(cut.body) : l.stuck && port_.moved_here(l.stuck.body);
    if (!in_him) return false;
    // He has said that his hand is open, and here it is still driving the blade in: that comes to its end first, and it leaves the hand as fast as it does with him.
    if (l.real->pulled && !COOP_MUT("it_is_torn_out_of_his_hand")) return false;
    if (!stands_as_said(l) || !can_take(l, Why::UseUp)) {
        l.next_look = std::min(l.next_look, std::max(now_, l.claim_again));
        return false;
    }
    COOP_DEBUG("items: %u sticks in %u and belongs to whom he belongs to", l.id, l.real->led ? cut.body : l.stuck.body);
    secure(t);
    l.busy_until = now_;  // it is there for everybody
    return owned(l);
}

/// There is a new object for it, because its owner has written it down once more, and the old one sticks in somebody: the new one takes its place there.
void Core::exchange(Item& l, Real& old) {
    Real& now = *l.real;
    const Thing from = thing_of(old, l.id), to = thing_of(now, l.id);
    if (from && to) {
        wake_up(now, to, port_.pose(from));
        port_.hand_over(from, to);
    }
    each_member(l, [&](Item& m) {
        if (m.shown_by == &old) show_real(m, now);
    });
    back_on_rails(old);
    untidy_ = true;
}

/// A guest can strike an enemy with what he has, and then it has to stand here already. Nobody needs it yet, so it comes last, and to build a gun takes long
/// enough to be felt: that waits for a moment in which my player sees nothing.
void Core::want_ahead(Item& l) {
    if (self_ != rep::kHost || l.job || l.identity == 0 || now_ < l.next_build || fits(l) || copy_of(l, black_) || COOP_MUT("the_copy_is_missing_and_nothing_counts")) return;
    if (he_has_brought(l)) return;
    const Port::Strikes how = port_.strikes(l.info.def);
    if (how == Port::Strikes::No || how == Port::Strikes::Unknown || (how == Port::Strikes::Gun && !black_)) return;
    l.job = ++last_job_;
    jobs_.push_back({l.job, l.id, l.identity, now_, -1, 0, how});
}

// ---- what he brings along

/// The world ends, and all of this ends with it.
void Core::note_what_they_bring() {
    nobody_brings_anything();
    if (self_ != rep::kHost || COOP_MUT("nobody_knows_what_he_brings")) return;
    for (const auto& item : items_) {
        Item& l = *item;
        const bool on_him = l.place.kind == Place::Kind::Slot || (l.place.kind == Place::Kind::Hand && l.place.hands != 0);
        if (l.up || owned(l) || !on_him || l.identity == 0) continue;
        const Port::Strikes how = port_.strikes(l.info.def);
        if (how == Port::Strikes::No || how == Port::Strikes::Unknown) continue;
        Content content;
        const BuildOrder order = order_for(l, content);
        if (order.plain || content.payload.empty()) continue;
        Brought b{l.entity->owner, l.info.def, l.identity, order.leads, {}, {content.payload.begin(), content.payload.end()}, 0, 0, nullptr};
        for (EntityId id : content.members) {
            const Item* m = find(id);
            b.defs.push_back(m ? m->info.def : u16(0xFFFF));
        }
        brought_.push_back(std::move(b));
    }
}

/// One piece of work. False: there is nothing to do in this frame any more.
bool Core::make_what_they_bring() {
    if (!black_) return false;
    for (Brought& b : brought_) {
        if (b.real || b.last == frame_) continue;
        b.last = frame_;
        if (!b.job) b.job = ++last_job_;
        BuildOrder order;
        order.def = b.def, order.payload = b.payload, order.leads = b.leads;
        std::vector<Thing> things;
        const Progress progress = port_.build(b.job, order, things);
        if (progress == Progress::Working) return true;
        take_births();
        if (progress == Progress::Failed || things.size() != b.defs.size()) {
            for (Thing t : things) remove_thing(t);
            std::erase_if(brought_, [&](const Brought& one) { return &one == &b; });
            return true;
        }
        reals_.push_back(std::make_unique<Real>());
        b.real = reals_.back().get();
        b.real->waits = true;
        for (size_t i = 0; i < things.size(); i++) {
            b.real->members.push_back({things[i], Content::kUnknown, false, false});
            Known* k = known(things[i]);
            if (!k) k = &learn(things[i], b.defs[i], Origin::Play, 0);
            k->real = b.real;
            k->put_there = now_;
        }
        b.real->mark = port_.mark(things.front());
        port_.can_strike(things.front());
        return true;
    }
    return false;
}

/// He is here with it, and it stands here already.
bool Core::he_has_brought(Item& l) {
    if (brought_.empty()) return false;
    Content content;
    order_for(l, content);
    std::vector<u16> defs;
    for (EntityId id : content.members) {
        const Item* m = find(id);
        defs.push_back(m ? m->info.def : u16(0xFFFF));
    }
    const auto b = std::ranges::find_if(brought_, [&](const Brought& one) { return one.real && one.who == l.entity->owner && one.def == l.info.def && one.defs == defs && whole(*one.real); });
    if (b == brought_.end()) return false;
    Real& real = *b->real;
    for (size_t i = 0; i < defs.size(); i++) real.members[i].item = content.members[i];
    // To the last bit: then it is what he lays down, too. Else he has fired since, or a part of it sits otherwise, and it is good enough to strike with.
    real.identity = b->identity == l.identity && std::ranges::equal(b->payload, content.payload) ? l.identity : 0;
    real.waits = false;
    brought_.erase(b);
    stands_for(l, real);
    look_again(l);
    return true;
}

/// Who has not come until now does not come any more, or the world ends once more.
void Core::nobody_brings_anything() {
    for (Brought& b : brought_) {
        if (b.job && !b.real) port_.cancel_build(b.job);
        if (b.real) b.real->waits = false, untidy_ = true;
    }
    brought_.clear();
}

/// What he has in his hand or his holster can be another one by now: he has fired. It strikes as it did.
bool Core::strikes_still(Item& l) {
    if (self_ != rep::kHost || !l.real || l.up || (l.place.kind != Place::Kind::Hand && l.place.kind != Place::Kind::Slot)) return false;
    if (l.real->led) return true;
    const Port::Strikes how = port_.strikes(l.info.def);
    return how != Port::Strikes::No && copy_of(l) == l.real;
}

// ---- in whom it sticks

void Core::read_cut(Item& item) {
    const Bytes bytes = last_word_ ? item.entity->told_state(kCutField) : item.entity->state(kCutField);
    if (!read(bytes, item.stuck)) troubles_.malformed++;
}

/// Mine, on a network tick.
void Core::tell_cut(Item& l, const Port::Cut& cut) {
    Stuck now;
    const Known* in = cut.in && !COOP_MUT("a_blade_is_in_bodies_only") ? known(cut.in) : nullptr;
    const EntityId whom = in && in->item ? in->item->id : cut.body;
    if (const Known* k = known(cut.with); whom != rep::kNoEntity && k && k->item) now = {whom, cut.link, k->item->id, cut.blade, cut.slash};
    if (now == l.stuck || open(l)) return;
    args_bytes_.clear();
    write(args_bytes_, now);
    if (registry_->set_state(l.id, kCutField, args_bytes_)) l.stuck = now;
}

/// This object of it is awake since a moment ago. In the game of whoever has it, or had it, a blade is in somebody, and here it is only beside or inside of him.
void Core::stick_in(Item& l, Thing thing) {
    Port::Cut cut;
    if (!l.stuck || (port_.stuck_in(thing, cut) && cut.body != rep::kNoEntity) || cut.in) return;
    // Two things of two owners are never joined.
    const Item* in = find(l.stuck.body);
    if (in && !in->live) return;
    // Nor what is in a bag or a holster by now, and nobody could be told that yet: it would hang on something that is far away when it comes out.
    const auto put_away = [&](Thing t) { const Spot::In where = port_.where(t).in; return (where == Spot::In::Private || where == Spot::In::Slot) && !COOP_MUT("what_is_put_away_is_joined"); };
    if (put_away(thing) || (in && put_away(in->live))) return;
    const Item* with = find(l.stuck.with);
    const Thing blade = !with ? 0 : with->live ? with->live : l.real ? thing_of(*l.real, with->id) : 0;
    if (!blade) return;
    if (!port_.adopt(thing, {in ? rep::kNoEntity : l.stuck.body, l.stuck.link, blade, l.stuck.blade, l.stuck.slash, in ? in->live : 0})) COOP_DEBUG("items: %u is in nobody any more here", l.id);
}

/// Mine since this moment: its blade is in what it was in, and the blade of another one of mine, that has come first, is in this.
void Core::stick_in_each_other(Item& l) {
    stick_in(l, l.live);
    if (COOP_MUT("who_comes_first_waits_for_nobody")) return;
    for (const auto& item : items_)
        if (item->stuck && item->live && !item->up)
            if (const Item* in = find(item->stuck.body); in && &leader(*in) == &l) stick_in(*item, item->live);
}

/// In the hub a bag is somebody's with all that is in it, out of his stash. It goes with a hand that takes hold of it, and not with a knife that sticks in it.
bool Core::stays_his(const Item& l) {
    return (l.live ? port_.is_bag(l.live) : l.real && l.real->bag) && somebodys_own(l) && !COOP_MUT("the_bag_goes_with_the_knife");
}

std::vector<Core::Item*> Core::on_the_blade_of(const Item& l) {
    std::vector<Item*> out;
    if (COOP_MUT("he_gives_the_knife_alone")) return out;
    const auto add = [&](Item* other) {
        if (!other) return;
        Item& o = leader(*other);
        if (&o != &l && owned(o) && o.live && o.place.kind == Place::Kind::Free && !o.place.tied && !stays_his(o) && std::ranges::find(out, &o) == out.end()) out.push_back(&o);
    };
    if (l.stuck) add(find(l.stuck.body));
    for (const auto& item : items_)
        if (item->stuck && !item->up)
            if (const Item* in = find(item->stuck.body); in && &leader(*in) == &l) add(item.get());
    return out;
}

/// A knife with a piece of meat on it: for the game two things that are joined. A joint is between two bodies of one machine, so who takes the one takes the other with it.
void Core::with_what_is_on_the_blade(std::vector<Item*>& leaders) {
    if (COOP_MUT("the_meat_falls_off_the_knife")) return;
    const auto add = [&](Item* other, const Item& of) {
        if (!other) return;
        Item& o = leader(*other);
        if (std::ranges::find(leaders, &o) != leaders.end() || o.entity->owner != of.entity->owner || stays_his(o)) return;
        if ((!can_take(o, Why::Touch) || !stands_as_said(o)) && !COOP_MUT("he_is_undressed_with_the_knife")) return;
        leaders.push_back(&o);
    };
    for (size_t i = 0; i < leaders.size(); i++) {
        const Item& l = *leaders[i];
        if (l.stuck) add(find(l.stuck.body), l);
        for (const auto& item : items_)
            if (item->stuck && !item->up)
                if (const Item* in = find(item->stuck.body); in && &leader(*in) == &l) add(item.get(), l);
    }
    std::ranges::stable_partition(leaders, [](const Item* l) { return !l->stuck; });
}

}  // namespace coop::items
