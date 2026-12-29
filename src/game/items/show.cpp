// The start of a frame: the game is made to look as the registry says. An item is seen here as my own object, as a
// real one on rails or as a ghost, and never as two of these: a picture goes in the moment in which the next one is
// there, not before and not after.
#include <algorithm>
#include <cmath>
#include <utility>

#include "base/hash.hpp"
#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/applying.hpp"
#include "game/items/core.hpp"
#include "game/schema.hpp"

namespace coop::items {

namespace {

/// Stands for "made from its definition" where there is no content.
constexpr u64 kFromDefinition = 1;
constexpr float kLongestSlide = 0.5f;            // metres. What is farther away at a change of owner is there at once
constexpr float kLargestTurn = 60 * kDegToRad;
constexpr float kFastest = 40;                   // metres per second; more than that is no movement
constexpr float kQuick = 3;
constexpr int kTriesWithAll = 3, kTries = 6;     // to build something
constexpr float kOffTheShelf = 0.1f;             // metres. So far from where it was paid for a box is not where it stood any more

template <class T>
bool contains(const std::vector<T>& list, const T& value) {
    return std::find(list.begin(), list.end(), value) != list.end();
}

bool nothing(Vec3 p, Quat q) { return p == Vec3{} && q == Quat{}; }

/// For something that does not stay as it was made.
double pause_after(int breaks) { return breaks == 0 ? 0 : 0.1 * double(1 << std::min(breaks, 6)); }

}  // namespace

void Core::update(double now) {
    const float dt = float(std::clamp(now - last_update_, 0.0, 0.1));
    now_ = last_update_ = now;
    quick_.clear();
    if (!in_world() || !stands_) return;
    game::Applying applying;
    take_answers();
    look_at_the_wishes();
    look_at_the_stores();
    clear_remains(rep::kNoEntity);
    // What has changed, and everything from time to time. When something has ended meanwhile what was joined to it has to be
    // looked at as well, and others have moved up in the list. What a "clear" button destroys still stands there in the frame
    // in which it was pressed: until that is over everything is looked at, as often as something ends.
    const bool clearing = clearing_ > 0 && !COOP_MUT("cleared_things_come_back");
    for (int pass = 0; pass == 0 || (some_ended_ && (pass < 4 || clearing)); pass++) {
        some_ended_ = false;
        for (size_t i = 0; i < items_.size(); i++) {
            Item& item = *items_[i];
            if (!item.dirty && now_ < item.next_look && !(clearing && (pass == 0 || !COOP_MUT("cleared_things_are_missed")))) continue;
            item.dirty = false;
            item.next_look = now_ + tune_.look;
            if (item.up) tidy(item);
            else consider(item);
        }
    }
    look_at_the_wishes();  // another object can stand for a bag now
    if (clearing_ > 0) clearing_--;
    decide_firsts();
    if (!brought_.empty() && now_ > comes_until_) nobody_brings_anything();
    if (untidy_) sweep();
    for (const auto& item : items_) {
        if (item->up || item->still || item->live) continue;
        place(*item, dt);
        if (length_sq(item->velocity) > kQuick * kQuick) quick_.push_back({item->id, item->shown.p, item->velocity});
    }
}

/// Bodies move after update(); what hangs on them goes along in the same frame.
void Core::follow_bodies() {
    for (const auto& item : items_) {
        if (item->up) continue;
        if (!item->live && (item->place.kind == Place::Kind::Slot || item->place.at_enemy() || item->space == Motion::Space::Thing || item->space == Motion::Space::Person || led(*item))) place(*item, 0);
        if (shut(*item)) port_.lock_pocket(item->place, item->info.def, item->hung);
    }
}

void Core::hold_on_rails() {
    for (const auto& r : reals_) {
        if (!r->active || r->led || r->members.empty()) continue;
        const Thing t = r->members.front().thing;
        if (!t || !port_.off_the_rails(t) || COOP_MUT("loose_things_fall")) continue;
        port_.put_on_rails(t);
        r->displaced = true;
        move_real(*r);
    }
}

/// My player has joined something of his to it in the moment in which somebody else has got it. That one has it without this, and this stays my player's.
void Core::keep_what_is_joined(Item& l) {
    if (COOP_MUT("what_he_has_joined_to_it_is_lost")) return;
    std::vector<Item*> mine;
    each_member(l, [&](Item& m) {
        if (&m != &l && m.live && owned(m) && !open(m)) mine.push_back(&m);
    });
    for (Item* m : mine) {
        game::Applying applying;
        port_.separate(m->live);
        set_place(*m, Place::hand(self_, 0));
        if (save(*m, content_, true)) set(*m, nullptr, &content_);
        m->awake = true;
        if (Known* k = known(m->live)) k->next_look = now_;
    }
}

void Core::consider(Item& l) {
    if (l.orphan && owned(l)) {
        // He has taken it with him.
        std::vector<Item*> all;
        each_member(l, [&](Item& m) { all.push_back(&m); });
        for (Item* m : all) end(*m);
        return;
    }
    // It can have come back before I have heard that it was gone. Then my object is what I had, and not what I have got.
    bool lost = false;
    each_member(l, [&](Item& m) { lost |= std::exchange(m.lost, false) && m.live; });
    if (!owned(l)) {
        keep_what_is_joined(l);
        return present(l);
    }
    if (lost) lose(l);
    if (l.place.unpaid && !sells(l) && self_ != rep::kHost && !paid_here(l)) {
        // The store does not sell here any more, or never has. While the host is still to answer whether it is mine it only goes out of my hands.
        if (!open(l)) return give_back(l);
        if (l.live) lose(l);
        l.dirty = true;
        return;
    }
    enliven(l);
}

// ---- things of others

bool Core::fits(const Item& l) const { return l.real && l.real->identity == (l.identity ? l.identity : kFromDefinition); }

void Core::present(Item& l) {
    bool live = false;
    each_member(l, [&](Item& m) { live |= m.live != 0; });
    if (live) {
        if (COOP_MUT("loser_keeps_it")) return;
        lose(l);
    }
    if (l.real && l.real->folds && !port_.folds(l.real->members.front().thing)) {
        l.real->folds = false;
        if (l.real->identity) l.real->mark = port_.mark(l.real->members.front().thing);  // the mod has shut it
    }
    if (is_used_up(l) || !check_objects(l)) return;
    if (!l.placed) place(l, 0);
    if (l.untouched && l.placed && !std::exchange(l.stood_known, true)) l.stood = l.shown.p;
    if ((l.place.unpaid && !sells(l) && !COOP_MUT("goods_stand_in_a_shut_store")) || left_on_a_shelf_unseen(l)) return hide_goods(l);
    // Also when nothing of it is to be seen: whoever comes now would find the one of his own scene where it has stood at first.
    const bool out_of_sight = l.bodiless || l.on_its_way || l.place.kind == Place::Kind::Kept;
    if (l.info.key != 0 && !l.real && l.identity == l.info.original && !(out_of_sight && COOP_MUT("his_scene_has_one_more"))) bind(l);
    if (nowhere_here(l)) lead_no_more(l.id, true);
    if (out_of_sight) {
        each_member(l, [&](Item& m) { show_nothing(m); });
        return set_handle(l, false);
    }
    if (keep_in_him(l)) return enliven(l);

    const bool lies = l.place.kind == Place::Kind::Free;
    if (lies) straighten(l);
    const bool carried = said(l) && (l.place.kind == Place::Kind::Hand || l.place.kind == Place::Kind::Slot || l.place.at_enemy());
    // No picture has what the game shows in an open bag, so there the real one goes with his hand, wherever he is. What has changed in it comes and goes before everybody's eyes.
    const bool open = stands_open(l), as_it_is = open && l.real && l.real->bag;
    // His hand pulls at it here, and it has met somebody: then it is seen where it is, and not where the hand would have it. So is what sticks in somebody and is in no hand.
    Real* awake = led(l);
    // But whoever looks into his bag strikes nobody with it.
    if (awake && open && !COOP_MUT("open_bags_are_led")) back_on_rails(*std::exchange(awake, nullptr));
    if (awake) refresh(*awake);  // he can have taken something off it
    const bool itself = awake && l.place.kind != Place::Kind::Slot && (awake->itself || lies || l.place.hands == 0);
    bool hopeless = false;  // there will be no picture of it
    if (carried)
        each_member(l, [&](Item& m) {
            if (!m.ghost) make_ghost(m);
            if (m.ghost->failed()) hopeless = true;
            else if (as_it_is || (itself && thing_of(*awake, m.id))) return;
            else if (m.placed && m.ghost->complete()) show_ghost(m);
            else l.dirty = true;
        });
    if (carried && !hopeless && !open) want_ahead(l);
    if ((lies || hopeless || open || itself) && l.placed) {
        if (awake || fits(l) || as_it_is)
            each_member(l, [&](Item& m) {
                if (lies || as_it_is || itself || !m.ghost_shown) show_real(m, awake ? *awake : *l.real);
            });
        if (!fits(l) && l.identity != 0 && (lies || !awake)) want_real(l);
    } else if (carried && l.placed && l.real && l.real->bag && !fits(l) && l.identity != 0) {
        want_real(l);  // for the next time that he opens it
    }
    show_open(l);
    if (!l.placed) l.dirty = true;
    each_member(l, [&](Item& m) { tidy(m); });
    // A ghost has nothing that could be gripped. And if my hand is closed around the handle when its owner lets go of the thing, that has to
    // stay in it until the thing is claimed: what lies there he does not give to anybody.
    const bool gripped = l.handle && (reach_[0].item == l.id || reach_[1].item == l.id) && !COOP_MUT("it_falls_through_closed_hands"), closed = shut(l);
    // The grips of a bag that stands there are its own.
    const bool own_grips = l.shown_by && l.shown_by == l.real && l.real->in_hand && !gripped;
    set_handle(l, (!closed || COOP_MUT("locked_things_have_a_handle")) && ((carried && !l.guarded && !own_grips) || (lies && (l.ghost_shown || gripped))));
    each_member(l, [&](Item& m) {
        if (m.shown_by && m.shown_by != awake) shut_real(*m.shown_by, closed);
    });
    // While he has it in his hand the handle is what my player finds of it, and not the thing itself, that he would tear away from him. Also as long as who has it since a moment ago has not said so.
    const bool in_his_hand = l.place.kind == Place::Kind::Hand && l.place.hands != 0 && (carried || !COOP_MUT("a_led_one_is_found_on_its_way"));
    if (awake) shut_real(*awake, closed || in_his_hand);
    l.still = false;
}

/// Of a store that does not sell here. Where it is somebody's hand can be, so place() goes on following it.
void Core::hide_goods(Item& l) {
    // My hand can have closed around it in the very moment in which the store has shut.
    if (const Thing t = stand_of(l.id).thing) port_.take_away(t);
    each_member(l, [&](Item& m) { show_nothing(m); });
    l.ghost.reset();
    set_handle(l, false);
    if (l.job) forget_job(l.job, true);
    if (l.real) remove_real(l.real);
    l.still = false;
}

/// Paid for with the scanner in a hand, and nobody has taken it yet. My player sees neither merchant nor shelf there: for him it would hang in the air.
bool Core::left_on_a_shelf_unseen(const Item& l) const {
    return l.untouched && l.stood_known && !l.place.unpaid && distance(l.shown.p, l.stood) < kOffTheShelf && port_.on_a_shut_shelf(l.info.def, l.stood) && !COOP_MUT("what_is_paid_for_hangs_in_the_air");
}

/// Somebody else has locked it, and no hand of my player finds it. Who grips something in a holster that gives copies gets one: what is locked below that stays where it is.
bool Core::shut(const Item& l) const {
    return locked_for(l, self_) && (!(l.place.kind == Place::Kind::Slot && l.place.copies) || COOP_MUT("blue_holsters_are_shut"));
}

/// A bag that somebody else holds open, or that he has just shut and that still folds up.
bool Core::stands_open(const Item& l) const {
    if (l.place.kind != Place::Kind::Hand || l.up || !l.parts.empty() || !said(l) || l.guarded || l.bodiless || COOP_MUT("open_bags_are_pictures")) return false;
    return l.place.open || (l.real && l.shown_by == l.real && (l.real->told.open || l.real->folds) && !COOP_MUT("it_vanishes_unfolded"));
}

/// Nobody holds it any more: from now on it is open or shut as its content says.
void Core::straighten(Item& l) {
    if (l.real && l.real->bag && l.real->bent && !COOP_MUT("it_stays_as_he_had_it")) l.real->identity = 0;
}

void Core::show_open(Item& l) {
    Real* real = l.shown_by;
    if (!real || !real->bag) return;
    if (l.place.kind != Place::Kind::Hand) {
        real->told = {}, real->told_held = real->folds = false;
        return;
    }
    const Opened now{l.place.open, l.place.fixed};
    const bool held = l.place.hands != 0;
    if (now != real->told || held != real->told_held) {
        const Thing bag = real->members.front().thing;
        const bool untouched = real->identity && port_.mark(bag) == real->mark;
        port_.show_open(bag, now, held, now.open && !real->told.open && now_ - l.opened_at > tune_.unfolds);
        real->bent = true;
        if (untouched) real->mark = port_.mark(bag);
        real->folds = real->told.open && !now.open;
        real->told = now;
        real->told_held = held;
    }
    if (real->folds) l.dirty = true;
}

/// In somebody's hand it has no shapes, or a pit would eat it here, a machine count it and a beam of my player pull at it: for all of them nobody holds it. But a hand that is near finds what is in it.
void Core::hold(Real& real, bool in_hand, bool reachable) {
    if (real.in_hand == in_hand && real.reachable == reachable) return;
    real.in_hand = in_hand;
    real.reachable = reachable;
    if (const Thing bag = real.members.front().thing) port_.in_a_hand(bag, in_hand, reachable);
}

/// It is there for all to see, in a socket, or because there is no picture of it.
void Core::shut_real(Real& real, bool on) {
    if (real.shut == on || (on ? COOP_MUT("a_plugged_chip_answers_hands") : COOP_MUT("out_of_reach_for_ever"))) return;
    real.shut = on;
    for (const Real::Member& m : real.members)
        if (m.thing) port_.out_of_reach(m.thing, on);
}

/// My object is somebody else's: he was faster, or has pushed it, or I have given it away.
void Core::lose(Item& l) {
    game::Applying applying;
    std::vector<Item*> lost;
    each_member(l, [&](Item& m) {
        if (m.live) lost.push_back(&m);
    });
    std::vector<Thing> group;
    while (!lost.empty()) {
        const Thing any = lost.back()->live;
        const auto is_lost = [&](Thing t) { return std::any_of(lost.begin(), lost.end(), [&](const Item* m) { return m->live == t; }); };
        group.clear();
        group_of(any, group);
        if (group.empty()) {
            lost.back()->live = 0;
            lost.pop_back();
            forget_thing(any);
            continue;
        }
        // My player has put a shell of a friend's on some of his own that lie in his bag. Those stay in there.
        const auto lies_under_it = [&](Thing t) { const Known* k = known(t); return k && !k->item && !k->real && !k->in_doubt() && k->inside; };
        if (std::any_of(group.begin(), group.end(), lies_under_it) && !COOP_MUT("his_shells_go_with_it")) {
            std::erase_if(group, [&](Thing t) { return !is_lost(t); });
            take_off(std::vector<Thing>(group));
            group.clear();
            group_of(any, group);
        }
        // What is not lost with it stays with me. Also what my player has just taken out of a bag and joined to it: that is no item before somebody has said whose it is.
        // And what is surely his, but has not been said yet, because he had joined it to this: it is in no content, neither in that of this nor in that of the bag out of which it has come.
        const bool all_named = !l.members.empty() && !contains(l.members, Content::kUnknown);
        bool mixed = false;
        // And what only this game has, and has never been said. In a holster things cannot be taken apart.
        std::vector<Thing> only;
        for (Thing t : group)
            if (only_here(t)) only.push_back(t);
        if (!only.empty()) port_.take_away(any);
        for (Thing t : std::vector<Thing>(group))
            if (Known* k = known(t); k && (k->item ? !is_lost(t) : k->in_doubt() || (all_named && !k->real) || contains(only, t))) {
                mixed = true;
                port_.separate(t);
                if (contains(only, t)) k->next_look = now_;
            }
        if (mixed) {
            troubles_.mixed_groups++;
            group.clear();
            group_of(any, group);
        }
        bool intact = !mixed && contains(group, l.live) && l.saved_identity == l.identity && l.saved_mark == port_.mark(any) && group.size() == l.members.size();
        for (Thing t : group) {
            const Known* k = known(t);
            intact &= k && (!k->item || contains(l.members, k->item->id));
        }
        if (enemy_with(group) && !COOP_MUT("enemies_keep_what_is_taken")) {
            // A guest was faster than this enemy, or has taken it out of his hand.
            for (Thing t : group)
                if (at_enemy_.erase(t)) port_.let_player_take(t, l.entity->owner);
        }
        port_.take_away(any);
        // It sticks in an enemy: that goes on, whoever has it.
        Port::Cut cut;
        const bool sticks = port_.stuck_in(any, cut) && self_ == rep::kHost && port_.moved_here(cut.body) && !COOP_MUT("the_cut_ends_with_the_owner");
        // A stack of rounds is one only as long as it is put away. The others are what they were.
        if (!COOP_MUT("stacks_are_lost_as_a_whole")) {
            group.clear();
            group_of(any, group);
        }
        // In a friend it goes on as well, on the machine of whoever has it now, and he does not bleed because it changes hands. Only when he takes it himself it is out with that: on
        // his own machine nothing can stick in him.
        const rep::Entity* he = !sticks && cut.body != rep::kNoEntity ? registry_->find(cut.body) : nullptr;
        if (he && he->owner != l.entity->owner && !COOP_MUT("he_bleeds_when_it_changes_hands")) port_.leave_in_him(any);
        // And a knife of mine that is in it stays with me: nailed to something that somebody else moves it would drag my hand along.
        if (!COOP_MUT("he_leads_me_by_the_knife")) port_.comes_off_the_blades(any);
        if (sticks) port_.lead(any);
        else port_.put_on_rails(any);

        reals_.push_back(std::make_unique<Real>());
        Real& real = *reals_.back();
        real.active = true;
        real.led = sticks;
        real.mark = l.saved_mark;
        for (Thing t : group) {
            Known* k = known(t);
            Item* m = k ? k->item : nullptr;
            if (!m && contains(only, t) && !COOP_MUT("it_goes_with_the_gun")) {  // with the rest it would be lost
                caught_.push_back({t});
                continue;
            }
            real.members.push_back({t, m ? m->id : Content::kUnknown, m != nullptr, false});
            if (!k) continue;
            k->item = nullptr;
            k->real = &real;
            if (!m) continue;
            m->live = 0;
            if (m->look) m->look->stop();
            m->look.reset();
            m->shown_by = &real;
            m->shown = port_.pose(t);
            m->placed = m->jumped = true;
            m->beside_known = false;
            m->velocity = {};
            m->velocity_at = 0;
            // The game can refuse to separate what stays mine. Then that goes with the rest, and I get a new one.
            if (const auto it = std::find(lost.begin(), lost.end(), m); it != lost.end()) lost.erase(it);
            else look_again(*m);
        }
        intact &= !COOP_MUT("lost_object_counts_as_new");
        // A bag need not be what its content says to be of use.
        real.bag = !l.up && real.members.size() == 1 && real.members[0].item == l.id && port_.is_bag(any) && !COOP_MUT("bags_are_built_anew");
        if (intact || real.bag) {
            if (l.real) l.real->of = nullptr;
            real.identity = intact ? l.identity : 0;
            real.of = &l;
            l.real = &real;
        } else if (sticks && thing_of(real, l.id)) {
            stands_for(l, real);
        }
        // For everybody else nothing has gone into it or come out of it while I thought that it was mine.
        std::vector<Thing> back;
        for (Thing t : group) find_what_slipped_out(t, back);
        take_out_new(group);
        const size_t caught_before = caught_.size();
        if (!leave_it_here(group).empty() && real.identity) real.mark = port_.mark(group.front());
        const bool lacks = caught_.size() > caught_before;  // what others see in there has come out with it
        for (const auto& [thing, k] : known_) {
            if (!k.item && !k.real && k.out_of != rep::kNoEntity)
                for (const Real::Member& m : real.members)
                    if (m.item == k.out_of) back.push_back(thing);
        }
        for (Thing t : back) {
            port_.take_away(t);
            remove_thing(t);
        }
        if ((!back.empty() || lacks) && real.bag) spoil(real);  // that is in there still, and not in this object
    }
    sweep();
}

// ---- mine

void Core::enliven(Item& l) {
    // What it was joined to is gone, or its last owner had not said anything yet.
    if ((l.place.kind == Place::Kind::Part || l.place.kind == Place::Kind::Nowhere) && !open(l)) set_place(l, Place::hand(self_, 0));
    if (const u8 number = std::exchange(l.granted, u8(0)); number && !l.live && granted(l, number)) look_again(l);
    if (!l.live) {
        if (!check_objects(l)) return;
        straighten(l);
        find_a_place(l);
        if (!l.placed) {
            l.dirty = true;
            return;
        }
        if (l.into.bag != rep::kNoEntity && !put_into_my_bag(l)) {
            if (!owned(l)) return;
            if (!fits(l)) want_real(l);
            l.dirty = true;
            return;
        }
        if (!fits(l)) {
            want_real(l);
            // The hand that waits for it must not lose it.
            set_handle(l, l.handle && (reach_[0].item == l.id || reach_[1].item == l.id));
            each_member(l, [&](Item& m) { tidy(m); });
            return;
        }
        const bool moves = l.place.kind == Place::Kind::Free || (l.place.kind == Place::Kind::Hand && l.place.hands == 0);
        take_over(l, moves ? l.velocity : Vec3{}, reach_[0].item != l.id && reach_[1].item != l.id);
        for (int h = 0; h < 2; h++)
            if (reach_[h].item == l.id) {
                const bool has = port_.put_in_hand(Hand(h), l.live);
                if (has && l.place.kind == Place::Kind::Slot) port_.unholstered(l.live, Hand(h));
                if (has) l.into = {};  // he had asked for it when the other one was just putting it into his bag
                reach_[h] = {};
            }
    }
    // What is joined to it was given for the same place, and must not go there by itself when it is taken off.
    if (!COOP_MUT("it_goes_in_once_more"))
        each_member(l, [&](Item& m) {
            if (&m != &l) m.into = {};
        });
    if (l.into.bag != rep::kNoEntity && !put_into_my_bag(l)) {
        l.dirty = owned(l);
        return;
    }
    // Parts of it that my object does not have: the content did not say so. They stand for themselves. Also those of something that my player has joined to it
    // before that was seen.
    std::vector<Item*> missing;
    each_member(l, [&](Item& m) {
        if (m.up && !m.live && owned(m) && !open(m) && (m.up == &l || !COOP_MUT("parts_of_parts_are_missing"))) missing.push_back(&m);
    });
    for (Item* m : missing) set_place(*m, Place::hand(self_, 0));
    each_member(l, [&](Item& m) { tidy(m); });
}

/// The real one that stands or lies here, and fits, is my player's from now on. `by_itself`: he has not asked for it.
void Core::take_over(Item& l, Vec3 velocity, bool by_itself) {
    game::Applying applying;
    Real& real = *l.real;
    const bool parked = !real.active;
    std::vector<Thing> not_in_it;
    for (const Real::Member& rm : real.members) {
        Item* m = rm.item == Content::kUnknown ? nullptr : find(rm.item);
        if (rm.item != Content::kUnknown && (!m || &leader(*m) != &l)) {
            not_in_it.push_back(rm.thing);  // it has a life of its own by now
            continue;
        }
        if (rm.hidden || rm.gone) real.led && !rm.gone ? port_.unseen(rm.thing, false) : port_.hide(rm.thing, false);
        if (Known* k = known(rm.thing)) {
            k->real = nullptr;
            k->item = m;
            k->origin = Origin::Play;
            if (parked) k->put_there = now_;
        }
        if (!m) continue;
        if (m->shown_by == &real) m->shown_by = nullptr;
        show_nothing(*m);
        m->ghost.reset();
        m->live = rm.thing;
        m->hands = 0;
        m->track.clear();
        m->sent = {};
        m->stream_once = m->awake = true;
    }
    for (const Real::Member& rm : real.members)
        if (contains(not_in_it, rm.thing)) {
            if (Item* m = find(rm.item); m && m->shown_by == &real) m->shown_by = nullptr;
            remove_thing(rm.thing);
        }
    if (parked) port_.move(l.live, l.shown);
    port_.make_live(l.live, velocity);
    // What he has put into it while it was a friend's he has given to that one, who has not put it in: he had just given the bag away himself.
    for (Thing t : std::vector<Thing>(laid_))
        if (const Known* k = known(t); k && k->laid != rep::kNoEntity && k->inside == l.live && !COOP_MUT("what_he_has_given_stays_in_his_bag")) take_back(t);
    if (!COOP_MUT("blades_come_loose_in_other_hands")) stick_in_each_other(l);
    set_handle(l, false);
    Lists::Use group(lists_);
    group_of(l.live, *group);
    // It can have fallen apart a moment ago.
    for (const Real::Member& rm : real.members)
        if (rm.thing && !contains(*group, rm.thing) && !contains(not_in_it, rm.thing) && !gone_already(rm.thing)) port_.make_live(rm.thing, {});
    // Now and not at the end of the frame: a friend can stand in it, and the physics comes first. What it did here before somebody else had it counts no more.
    const bool thrown = length(velocity) >= tune_.thrown && !COOP_MUT("what_comes_flying_goes_through_him");
    for (Thing t : *group)
        if (Known* k = known(t)) {
            if (thrown) let_pass(*k, Known::Meets::Flies), k->lay = l.shown.p, k->lay_since = now_;
            else if (k->meets != Known::Meets::Lies && !COOP_MUT("what_he_threw_once_still_flies")) let_pass(*k, Known::Meets::New);
        }
    if (!COOP_MUT("what_he_takes_over_is_kicked")) meet_the_players(*group, hands_with(*group) != 0, COOP_MUT("what_is_left_waits_its_turn"));
    // What is not exactly its content has to be written down again.
    l.saved_identity = real.plain || !not_in_it.empty() ? 0 : l.identity;
    l.saved_mark = real.mark;  // my player can have done something to it in the frame in which he has taken it
    l.saved_shape = 0;
    for (Thing t : *group) l.saved_shape += mix64(t);
    l.saved_at = now_;
    l.differs_since = l.loose_since = kNever;
    l.failures = 0;
    // The record goes, the things stay.
    real.in_hand = false;
    real.members.clear();
    real.of = nullptr;
    l.real = nullptr;
    sweep();
    if (l.place.unpaid) port_.comes_to_me(l.live, by_itself && !COOP_MUT("nobody_says_that_it_came_by_itself"));
}

/// Mine, but my object is not what its last owner has written: he had not finished when my hand closed around it.
void Core::renew(Item& l) {
    Lists::Use group(lists_);
    group_of(l.live, *group);
    const u8 hands = hands_with(*group);
    lose(l);
    for (int h = 0; h < 2; h++)
        if (hands >> h & 1) reach_[h] = {l.id, now_, rep::kNoPeer, false, 0};
    look_again(l);
}

// ---- pictures

void Core::show_ghost(Item& m) {
    if (m.ghost_shown) return;
    if (m.ghost_old)
        if (const Thing t = stand_of(m.id).thing) m.ghost->fill_from(t);
    m.ghost_old = false;
    m.ghost->update(m.entity->owner);
    m.ghost->place({m.shown.p + leader(m).moved, m.shown.q}, leader(m).scale);
    m.ghost->show(true);
    m.ghost_shown = true;
    if (!COOP_MUT("real_stays_with_ghost")) hide_member(m);
}

/// By the object that was made from the content of its group, if it is in there.
void Core::show_real(Item& m, Real& real) {
    if (m.shown_by == &real) return;
    const auto it = std::find_if(real.members.begin(), real.members.end(), [&](const Real::Member& rm) { return rm.item == m.id; });
    if (it == real.members.end()) return;
    hide_member(m);
    it->shows = true;
    m.shown_by = &real;
    refresh(real);
    if (!m.ghost_shown || COOP_MUT("ghost_stays_with_real")) return;
    m.ghost->show(false);
    m.ghost_shown = false;
    m.ghost_old = true;
    m.ghost_idle = now_;
}

void Core::show_nothing(Item& m) {
    hide_member(m);
    if (!m.ghost_shown) return;
    m.ghost->show(false);
    m.ghost_shown = false;
    m.ghost_idle = now_;
}

void Core::hide_member(Item& m) {
    Real* real = m.shown_by;
    if (!real) return;
    m.shown_by = nullptr;
    for (Real::Member& rm : real->members)
        if (rm.item == m.id) rm.shows = false;
    refresh(*real);
}

/// Makes an object look as its members say: on rails with those of them that it shows, or parked.
void Core::refresh(Real& real) {
    if (real.led) {  // seen or not, it is there; but for what he has taken off since it was built
        for (Real::Member& m : real.members) {
            if (m.item == Content::kUnknown || !m.thing) continue;
            Item* item = find(m.item);
            const bool gone = real.of && (!item || &leader(*item) != &leader(*real.of)) && !COOP_MUT("he_strikes_with_two_magazines");
            if (gone != m.gone) {
                if (gone && std::exchange(m.hidden, false)) port_.unseen(m.thing, false);
                port_.hide(m.thing, m.gone = gone);
                if (std::exchange(m.shows, false) && item && item->shown_by == &real) item->shown_by = nullptr, look_again(*item);
            }
            if (!gone && m.hidden == m.shows) port_.unseen(m.thing, m.hidden = !m.shows);
        }
        return;
    }
    if (real.showing() == 0) {
        untidy_ = true;
        hold(real, false, false);
        real.told = {}, real.told_held = real.folds = false;
        if (real.active)
            for (const Real::Member& m : real.members)
                if (m.thing) port_.park(m.thing);
        real.active = false;
        return;
    }
    for (Real::Member& m : real.members) {
        // What has no entity comes along with the rest.
        const bool hidden = !m.shows && m.item != Content::kUnknown;
        if (hidden != m.hidden && m.thing) port_.hide(m.thing, hidden);
        m.hidden = hidden;
    }
    if (real.active) return;
    real.active = true;
    real.displaced = true;
    move_real(real);
    for (const Real::Member& m : real.members)
        if (m.thing) {
            port_.put_on_rails(m.thing);
            if (Known* k = known(m.thing)) k->put_there = now_;
        }
}

void Core::make_ghost(Item& m) {
    m.ghost = port_.picture(m.id, m.info.def);
    m.ghost_idle = now_;
    m.ghost_old = false;
    if (const Thing t = stand_of(m.id).thing) m.ghost->fill_from(t);
    m.ghost->read();
}

void Core::set_handle(Item& l, bool on) {
    if (on && l.placed) {
        move_handle(l);
        l.handle = true;
    } else if (!on && l.handle) {
        port_.no_handle(l.id);
        l.handle = false;
    }
}

void Core::move_handle(const Item& l) {
    port_.set_handle(l.id, l.info.def, l.shown, l.place.kind == Place::Kind::Slot || l.place.at_enemy() ? &l.place : nullptr, l.hung, stand_of(l.id).thing);
}

/// What an item keeps for later and will not need.
void Core::tidy(Item& m) {
    const Item& l = leader(m);
    if (m.ghost && !m.ghost_shown && l.place.kind == Place::Kind::Free) {
        if (now_ - m.ghost_idle >= tune_.ghost_kept) m.ghost.reset();
        else m.next_look = std::min(m.next_look, m.ghost_idle + tune_.ghost_kept);
    }
    // A real one is used again if its owner puts it down as he has picked it up.
    if (m.real && m.real->showing() == 0 && !m.real->led && (m.up || (!fits(m) && !strikes_still(m) && (!m.real->bag || COOP_MUT("shut_bags_are_thrown_away"))))) remove_real(m.real);
}

/// Objects that show nothing and that nobody would use again.
void Core::sweep() {
    untidy_ = false;
    for (size_t i = 0; i < reals_.size();) {
        Real* r = reals_[i].get();
        if (r->showing() == 0 && !r->of && !r->led && !r->waits) remove_real(r);
        else i++;
    }
}

bool Core::whole(const Real& real) {
    Lists::Use list(lists_);
    group_of(real.members.front().thing, *list);
    return list->size() == real.members.size() &&
           std::all_of(real.members.begin(), real.members.end(), [&](const Real::Member& m) { return contains(*list, m.thing); });
}

/// Everything that stands or lies here for this group. False: the group has ended.
bool Core::check_objects(Item& l) {
    Real* found[8] = {l.real};
    int n = l.real ? 1 : 0;
    each_member(l, [&](Item& m) {
        if (m.shown_by && n < 8 && std::find(found, found + n, m.shown_by) == found + n) found[n++] = m.shown_by;
    });
    for (int i = 0; i < n; i++)
        if (!check_real(l, *found[i])) return false;
    return true;
}

/// The game may have done something to an object that is there for others. False: this group has ended.
bool Core::check_real(Item& l, Real& real) {
    if (whole(real)) {
        if (real.led) return true;
        if (real.identity != 0 && port_.mark(real.members.front().thing) != real.mark && !(real.bag && asked_out_of(real.members.front().thing))) {
            // My player has done something to it that did not count, or its own scripts have.
            l.next_build = std::max(l.next_build, now_ + pause_after(l.breaks++));
            spoil(real);
            return true;
        }
        if (!real.active || port_.where(real.members.front().thing).in == Spot::In::Open) return true;
        // It has been put somewhere without my player's hand.
        port_.take_away(real.members.front().thing);
        port_.put_on_rails(real.members.front().thing);
        real.displaced = true;
        return true;
    }
    if (real.broken) return true;
    std::vector<EntityId> ended;
    bool some_gone = false;
    Lists::Use list(lists_);
    for (Real::Member& m : real.members) {
        list->clear();
        if (m.thing) group_of(m.thing, *list);
        if (!list->empty()) continue;
        some_gone = true;
        forget_thing(m.thing);
        m.thing = 0;
        if (m.item != Content::kUnknown) ended.push_back(m.item);
    }
    if (!some_gone) {
        // Something in it has moved by itself, a magazine that slides out. It stays as it is until there is a new one.
        l.next_build = std::max(l.next_build, now_ + pause_after(l.breaks++));
        real.broken = true;
        spoil(real);
        return true;
    }
    const bool cleared = clearing_ > 0 && self_ == rep::kHost;
    remove_real(&real);
    l.next_build = std::max(l.next_build, now_ + tune_.vanished);
    if (!cleared) return true;
    // The host has pressed a "clear" button or loaded a saved scene: that counts for everybody's things.
    const EntityId own = l.id;
    for (EntityId id : ended)
        if (Item* item = find(id)) {
            remove(*item);
            registry_->despawn(id);
        }
    return find(own) != nullptr;
}

/// It is not any more what the content says. It goes on being seen until there is a new one, or until it is that again.
void Core::spoil(Real& real) {
    real.identity = 0;
    if (real.of) {
        if (real.bag && !real.broken) return look_again(*real.of);
        real.of->real = nullptr;
        look_again(*real.of);
        real.of = nullptr;
    }
    sweep();
}

// ---- where it is shown

void Core::set_down(Item& m, const Pose& at) {
    if (!finite(at)) {
        troubles_.not_finite++;
        return;
    }
    m.shown = at;
    m.placed = true;
    const double since = now_ - m.velocity_at;
    if (since < 0.03) return;
    m.velocity = since > 0.5 ? Vec3{} : (at.p - m.velocity_from) / float(since);
    if (length(m.velocity) > kFastest) m.velocity = {};
    m.velocity_at = now_;
    m.velocity_from = at.p;
}

/// It has come to me before anything of it was to be seen here. Then it is where its owner has said last, and if he has not said it
/// comes to me as soon as I am on my feet: at the origin of the world nobody would find it.
void Core::find_a_place(Item& m) {
    if (m.placed) return;
    if (COOP_MUT("it_lies_at_the_origin")) return set_down(m, {});
    Pose at;
    if ((m.space == Motion::Space::World || m.in_a_stranger) && !m.track.empty()) at = m.track.newest();
    else if (!port_.stands_at(at.p)) return;
    set_down(m, at);
}

/// Where its owner had it at the moment that is shown now. As long as nothing fresh has been heard of him there is no
/// such moment, and what he has said last counts.
Pose Core::playing(Item& m) {
    const rep::Playback now = registry_->playback(m.entity->owner);
    return now.time > 0 ? m.track.at(now) : m.track.newest();
}

bool Core::settled(const Item& m) const {
    const rep::Playback now = registry_->playback(m.entity->owner);
    return now.time <= 0 || m.track.settled(now);
}

/// Where the registry wants it in this moment. False: nobody knows, it stays where it is.
bool Core::target(Item& l, Pose& out, float& scale) {
    Pose base;
    if (l.place.kind == Place::Kind::Slot) {
        Pose body;
        if (!said(l) || !port_.slot_pose(l.place.who, l.place.at, base, body)) return false;
        out = base * l.place.pose;
        scale = l.place.scale;
        const Vec3 move = from_the_pocket_to_his_clothes(l, relative(body, out));
        out.p += body.q * move;
        if (!COOP_MUT("pockets_stay_behind")) l.hung = move;
        return true;
    }
    if (l.place.kind == Place::Kind::EnemyBody) {
        if (!port_.pose_of(l.place.of, l.place.at, base)) return false;
        out = base * l.place.pose;
        return true;
    }
    if (l.track.empty() || owned(l)) return false;
    out = playing(l);
    if (l.space == Motion::Space::None || l.space == Motion::Space::World || l.in_a_stranger) return true;
    if (const Item* on = find(l.space_of)) {
        if (on == &l || !on->placed) return false;
        base = on->live ? port_.pose(on->live) : on->shown;
    } else if (!port_.pose_of(l.space_of, l.space_part, base)) {
        return false;
    }
    out = base * out;
    return true;
}

/// `at`: of the thing, in the space of the link of his body on which the pocket hangs.
Vec3 Core::from_the_pocket_to_his_clothes(Item& l, const Pose& at) {
    constexpr int kMost = 12;  // of one gun; more of them do not make it any thicker
    Hung things[kMost];
    int n = 0;
    each_member(l, [&](Item& m) {
        if (n == kMost || (&m != &l && !m.beside_known)) return;
        if (!m.measures) m.measures = port_.measures(m.info.def);
        things[n++] = {m.measures, &m == &l ? at : at * Pose{m.beside.p * l.place.scale, m.beside.q}, l.place.scale};
    });
    return to_his_clothes({things, size_t(n)}, l.place.at);
}

void Core::place(Item& l, float dt) {
    // Whoever is told of a knife can hear of the one in whom it sticks only later.
    if (l.space == Motion::Space::Person && in_a_stranger(l.space, l.space_of) != l.in_a_stranger) read_motion(l, true);
    Pose at;
    float scale = 1;
    const bool told = target(l, at, scale);
    using InTube = Port::InTube;
    // What is his and in neither of his hands is seen where it is, as a friend's locked gun that he has put into a terminal.
    const bool in_his_hand = l.place.kind == Place::Kind::Hand && (l.place.hands != 0 || COOP_MUT("what_he_let_go_of_waits_for_him")) && said(l) && !COOP_MUT("it_waits_below_the_tube");
    const InTube tube = in_his_hand ? port_.in_tube(l.place.who, l.place.hands, l.moved) : InTube::No;
    if (tube != InTube::Comes) l.moved = {};
    // It sticks in a stranger, also while a hand is just pulling at it, or he has it in his. Where it is counts all the same: a friend's hand is on it.
    const bool a_strangers = l.in_a_stranger || (!told && l.place.kind == Place::Kind::EnemyHand && port_.a_stranger(l.place.of) && !COOP_MUT("his_knife_hangs_in_the_air"));
    const bool bodiless = tube == InTube::Unseen || a_strangers ||
                          (!told && (l.place.kind == Place::Kind::Slot || l.place.kind == Place::Kind::EnemyBody) && said(l) && !COOP_MUT("holsters_without_a_body"));
    const bool guarded = tube != InTube::No || (l.place.kind == Place::Kind::Slot && said(l) && port_.away(l.place.who) && !COOP_MUT("who_is_away_is_robbed"));
    const bool unseen = l.bodiless;  // until now: it does not come from anywhere then
    if (bodiless != l.bodiless || guarded != l.guarded) {
        l.bodiless = bodiless;
        l.guarded = guarded;
        l.dirty = true;
    }
    if (told) {
        if (l.jumped && l.placed) {
            l.off_p = l.shown.p - at.p;
            l.off_q = normalized(l.shown.q * inverse(at.q));
            // Into the holster to which it is locked it flies from wherever it was, as in the game.
            const bool flies = l.place.locked() && !COOP_MUT("it_is_home_at_once");
            if (!flies && (unseen || length(l.off_p) > kLongestSlide || angle_between(l.off_q, {}) > kLargestTurn)) l.off_p = {}, l.off_q = {};
        } else if (!nothing(l.off_p, l.off_q) && dt > 0) {
            const float left = std::exp(-dt / float(l.place.locked() ? tune_.fly_home : tune_.hand_over));
            l.off_p *= left;
            l.off_q = slerp({}, l.off_q, left);
            if (length_sq(l.off_p) < 1e-7f && angle_between(l.off_q, {}) < 2e-3f) l.off_p = {}, l.off_q = {};
        }
        l.jumped = false;
        l.scale = scale;
        at = {at.p + l.off_p, normalized(l.off_q * at.q)};
    } else {
        if (!l.placed) return;
        at = l.shown;
    }
    set_down(l, at);
    // The magazine that he has put into it since it was built is no part of the object, and goes with it when somebody stops that.
    const Real* const awake = led(l);
    // What he has in a holster is seen there, also while the object is still in somebody (present).
    const bool in_a_holster = l.place.kind == Place::Kind::Slot && !COOP_MUT("it_is_seen_in_him_and_not_in_the_holster");
    const Thing stopped = awake && awake->itself && !in_a_holster && !COOP_MUT("his_magazine_stays_in_his_hand") ? thing_of(*awake, l.id) : 0;
    const Pose gun = stopped ? port_.pose(stopped) : Pose{};
    each_member(l, [&](Item& m) {
        if (&m != &l) {
            if (!m.track.empty() && m.space == Motion::Space::Thing && m.space_of == l.id) {
                m.beside = playing(m);
                m.beside_known = true;
            } else if (!m.beside_known) {
                // Its owner has not said yet where in the group it is.
                Pose world = m.shown;
                if (!m.track.empty() && m.space == Motion::Space::World) world = playing(m);
                else if (!m.placed) world = at;
                m.beside = relative(at, world);
            }
            set_down(m, at * Pose{m.beside.p * l.scale, m.beside.q});
        }
        if (!m.ghost_shown) return;
        m.ghost->update(m.entity->owner);
        if (stopped) m.ghost->place(gun * Pose{m.beside.p * l.scale, m.beside.q}, l.scale);
        else m.ghost->place({m.shown.p + l.moved, m.shown.q}, l.scale);
    });
    each_member(l, [&](Item& m) {
        if (m.shown_by) move_real(*m.shown_by);
    });
    if (l.handle) move_handle(l);
    l.still = told && (l.place.kind == Place::Kind::Free || l.place.kind == Place::Kind::Kept) && l.space == Motion::Space::World && nothing(l.off_p, l.off_q) &&
              settled(l);
}

/// An object on rails goes where the item is that it was made for, or else the first one that it shows.
void Core::move_real(Real& real) {
    if (!real.active || real.led) return;
    const Real::Member* by = nullptr;
    for (const Real::Member& m : real.members)
        if (m.shows && m.thing && (!by || (real.of && m.item == real.of->id))) by = &m;
    const Item* item = by ? find(by->item) : nullptr;
    if (!item || !item->placed) return;
    // It sticks in somebody, or he has it and there is no picture of it. Something solid that the mod moves inside of a body that the engine
    // moves would throw that across the room.
    const Item& l = leader(*item);
    // Also as long as its new owner has not said yet that he has it.
    const bool in_hand = real.bag && (stands_open(l) || (real.in_hand && l.place.kind == Place::Kind::Hand && !said(l))) && !COOP_MUT("open_bags_are_soft");
    hold(real, in_hand, in_hand && l.place.open && !l.guarded && (!shut(l) || COOP_MUT("locked_pouches_answer")) && !port_.away(l.place.who) && (port_.near_a_hand(by->thing) || COOP_MUT("the_beam_reaches_in")));
    const bool inside = !in_hand && (l.place.kind != Place::Kind::Free || in_a_body(l)) && !COOP_MUT("what_sticks_in_him_is_solid");
    if (inside != real.inside) port_.in_a_body(by->thing, real.inside = inside);
    if (!real.displaced && real.moved == by->thing && real.at == item->shown) return;
    port_.move(by->thing, item->shown);
    real.moved = by->thing;
    real.at = item->shown;
    real.displaced = false;
}

// ---- making real ones

void Core::want_real(Item& l) {
    if (l.job) return;
    // The pauses are for what stands here for others, and changes by itself again and again. What is mine a hand is waiting for. Only when
    // it could not be made it has to wait as well.
    const bool at_once = owned(l) && l.failures == 0 && !COOP_MUT("my_own_waits_too");
    if (now_ < l.next_build && !at_once) {
        l.next_look = std::min(l.next_look, l.next_build);
        return;
    }
    l.job = ++last_job_;
    jobs_.push_back({l.job, l.id, l.identity, now_, -1, 0});
}

void Core::order_copy(Item& l, int hand) {
    reach_[hand].copy_job = ++last_job_;
    jobs_.push_back({last_job_, l.id, l.identity, now_, hand, 0});
}

void Core::forget_job(u32 id, bool cancel) {
    const auto it = std::find_if(jobs_.begin(), jobs_.end(), [&](const Job& j) { return j.id == id; });
    if (it == jobs_.end()) return;
    if (cancel) port_.cancel_build(id);
    if (Item* item = it->copy_for < 0 ? find(it->item) : nullptr) item->job = 0;
    jobs_.erase(it);
}

/// The scene has made it here too, and nobody has changed it since: then it is this one.
void Core::bind(Item& l) {
    Thing here = 0;
    for (const auto& [thing, k] : known_)
        // Not what my player has just put into a friend's bag: that lies in there until he says what has become of it, and goes with that.
        if (k.key == l.info.key && !k.item && !k.real && !k.leftover && (k.laid == rep::kNoEntity || COOP_MUT("what_lies_in_his_bag_stands_for_it"))) here = thing;
    if (!here) return;
    std::vector<Thing> group;
    group_of(here, group);
    std::vector<EntityId> ids;
    for (Thing t : group) {
        const Known* k = known(t);
        ids.push_back(k ? entity_with_key(k->key) : rep::kNoEntity);
        if (!contains(l.members, ids.back())) return;
    }
    if (group.empty() || group.size() != l.members.size()) return;
    port_.take_away(here);
    port_.put_on_rails(here);
    make_real(l, group, ids, l.identity).active = true;
    // It is what is seen of the item, until something else is.
    if (l.placed) each_member(l, [&](Item& m) { show_real(m, *l.real); });
    refresh(*l.real);
}

Core::Real& Core::make_real(Item& l, const std::vector<Thing>& things, const std::vector<EntityId>& ids, u64 identity) {
    reals_.push_back(std::make_unique<Real>());
    Real& real = *reals_.back();
    real.identity = identity;
    for (size_t i = 0; i < things.size(); i++) {
        const EntityId id = i < ids.size() ? ids[i] : Content::kUnknown;
        real.members.push_back({things[i], id, false, false});
        const Item* m = find(id);
        Known* k = known(things[i]);
        if (!k) k = &learn(things[i], m ? m->info.def : u16(0xFFFF), Origin::Play, 0);
        k->real = &real;
        k->put_there = now_;
    }
    real.mark = port_.mark(things.front());
    real.bag = things.size() == 1 && port_.is_bag(things.front()) && !COOP_MUT("bags_are_built_anew");
    if (l.real) {
        l.real->of = nullptr;
        untidy_ |= !COOP_MUT("old_pairs_stay");  // nothing of it may have been seen for a while
    }
    real.of = &l;
    l.real = &real;
    return real;
}

float Core::urgency_of(const Job& j) const {
    float u = float(now_ - j.since);
    if (j.copy_for >= 0) return u + 100;
    if (j.ahead != Port::Strikes::No) return u - 1000;
    const Item* item = find(j.item);
    if (!item) return u;
    if (reach_[0].item == j.item || reach_[1].item == j.item) u += 100;
    if (owned(*item)) u += 20;
    Vec3 eyes;
    if (item->placed && port_.eyes(self_, eyes)) u -= distance(eyes, item->shown.p) / 5;
    return u;
}

float Core::urgency() {
    float best = -std::numeric_limits<float>::infinity();
    if (black_ && in_world() && stands_ && std::ranges::any_of(brought_, [](const Brought& b) { return !b.real; })) best = 0;
    for (const Job& j : jobs_) best = std::max(best, urgency_of(j));
    return best;
}

bool Core::work() {
    if (!in_world() || !stands_) return false;
    game::Applying applying;
    if (make_what_they_bring()) return true;
    if (jobs_.empty()) return false;
    // One that waits for something to be loaded lets the others go first.
    const auto before = [&](const Job& a, const Job& b) {
        const bool again = a.last == frame_, other = b.last == frame_;
        return again != other ? other : urgency_of(a) > urgency_of(b);
    };
    Job& j = *std::min_element(jobs_.begin(), jobs_.end(), before);
    if (j.last == frame_) return false;
    j.last = frame_;
    Item* item = find(j.item);
    const bool too_late = j.ahead == Port::Strikes::Gun && !black_;
    if (!item || item->up || item->identity != j.identity || is_used_up(*item) || item->live || too_late) {
        forget_job(j.id, true);
        if (item) look_again(*item);
        return true;
    }
    Content content;
    BuildOrder order = order_for(*item, content);
    order.copy = j.copy_for >= 0;
    std::vector<Thing> things;
    const bool stands = j.copy_for < 0 && !order.plain && item->real && item->real->bag && content.members.size() == 1;
    const Progress progress = stands ? change(*item, j.id, order) : port_.build(j.id, order, things);
    if (stands && !COOP_MUT("what_comes_into_it_is_met_later")) take_births();  // where it is now has to be known before a hand can have taken it out
    if (progress == Progress::Working) return true;
    if (progress == Progress::More) {
        j.last = 0;  // as long as there is time in this frame
        return true;
    }
    if (stands && progress == Progress::Failed) {
        item->real->bag = false;  // the same job makes a new one
        j.last = 0;
        return true;
    }
    const int hand = j.copy_for;
    const bool ahead = j.ahead != Port::Strikes::No;
    forget_job(j.id, false);
    look_again(*item);
    take_births();  // what is in the bags of what was just made
    if (progress == Progress::Failed) {
        troubles_.build_failed++;
        item->failures++;
        item->next_build = now_ + std::min(0.25 * double(1 << std::min(item->failures, 6)), tune_.longest_pause);
        if (owned(*item) && !open(*item) && item->failures >= kTries) {
            troubles_.given_up++;
            COOP_ERROR("items: %u (definition %u) cannot be built and is given up", item->id, unsigned(item->info.def));
            end(*item);
        }
        return true;
    }
    if (hand >= 0) {
        for (Thing t : things) learn(t, item->info.def, Origin::Play, 0).born_at = now_;
        port_.move(things.front(), item->shown);
        port_.make_live(things.front(), {});
        if (port_.put_in_hand(Hand(hand), things.front())) port_.unholstered(things.front(), Hand(hand));
        reach_[hand] = {};
        return true;
    }
    if (stands) {
        item->real->identity = item->identity;
        item->real->mark = port_.mark(item->real->members.front().thing);
        // If my player uses that up nothing else says that it is not in there any more.
        if (item->real->lacks) item->real->mark = ~item->real->mark;
    } else {
        Real* const old = led(*item);
        make_real(*item, things, order.plain ? std::vector<EntityId>{item->id} : content.members, item->identity ? item->identity : kFromDefinition).plain = order.plain;
        if (old) exchange(*item, *old);
        if (ahead) port_.can_strike(things.front());
    }
    const EntityId made = item->id;
    consider(*item);
    look_at_the_wishes();
    // What my player has out of the old one, and nobody has said yet that it is his, is in this one again.
    if (std::vector<Thing> again; !stands && !COOP_MUT("it_is_in_the_new_one_as_well")) {
        for (const auto& [thing, k] : known_)
            if (k.in_doubt() && k.out_from && k.out_of == made && k.out_from != stand_of(made).thing) again.push_back(thing);
        for (Thing t : again) take_back(t);
    }
    return true;
}

/// The bag that stands here for this item becomes what is written about it now.
Progress Core::change(Item& l, u32 job, const BuildOrder& order) {
    Real& real = *l.real;
    const Thing bag = real.members.front().thing;
    if (!bag || gone_already(bag)) return Progress::Failed;
    // My player has used up what he has taken out of it, and nobody has said yet that it was his. From what is left of that nothing in there can be told apart, so it waits.
    if (!COOP_MUT("the_box_is_in_it_again") && std::any_of(known_.begin(), known_.end(), [&](const auto& k) { return k.second.came_later && k.second.out_from == bag && k.second.in_doubt(); })) return Progress::Working;
    // He has taken it out in this frame, and that is looked at only later: until then it would be missing here, and be put in once more.
    bool slipped = false;
    for (auto& [thing, k] : known_)
        if (k.inside == bag && !k.item && !k.real && !k.out_from && port_.where(thing).inside != bag && !COOP_MUT("it_is_filled_before_he_is_seen")) slipped = true, k.next_look = now_;
    if (slipped) return Progress::Working;
    real.identity = 0;  // what is in it now is neither the one nor the other
    // What my player has put into it, also what he has just taken out of there, is looked at at the end of the frame, or as soon as it is known whose it is. Until then it is not touched, and what it lies on neither.
    Lists::Use own(lists_), out(lists_);
    own->push_back(bag);
    each_new_inside(*own, [&](Known& k) { slipped = true, k.next_look = now_; });
    if (slipped && !COOP_MUT("it_goes_with_what_changes")) return Progress::Working;
    for (const auto& [thing, k] : known_)
        if (k.in_doubt() && k.out_from == bag && !COOP_MUT("what_is_out_is_put_back")) out->push_back(thing);
    // What he has put into it is no item of his any more, and its new owner has not said yet that it is in there.
    std::vector<Went> went;
    for (const Passed& p : passed_)
        if (now_ - p.when <= tune_.passes) went.push_back(p.what);
    std::vector<u16> coming;
    for (const auto& item : items_)
        if (now_ - item->heard_at < tune_.coming && !COOP_MUT("it_is_nowhere_for_a_moment") && !item->live && !item->ghost_shown && !item->shown_by && item->place.kind != Place::Kind::Kept) coming.push_back(item->info.def);
    using Open = Changes::Open;
    const bool held = l.place.kind == Place::Kind::Hand && !owned(l);
    const Open open = !held ? Open::ByContent : l.shown_by == &real ? Open::AsItIs : l.place.open ? Open::Yes : Open::No;
    const Progress p = port_.follow(job, bag, {order, *out, laid_, coming, went, open});
    if (p == Progress::Done) real.bent = held, real.lacks = !out->empty();
    return p;
}

void Core::has_passed(u16 def, const Pose& at) {
    passed_[next_passed_] = {{def, at}, now_};
    next_passed_ = (next_passed_ + 1) % int(std::size(passed_));
}

/// The real thing as its owner has written it down. `content`: of the item; the order points into it.
BuildOrder Core::order_for(const Item& item, Content& content) const {
    Bytes bytes = item.entity->state(game::item_state::kContent);
    // I have joined it to something, and that has it in its content now. By the last word it stands for itself.
    if (bytes.empty() && last_word_ && !COOP_MUT("what_was_joined_is_a_new_one")) bytes = item.entity->told_state(game::item_state::kContent);
    if (!bytes.empty()) read(bytes, item.id, content);
    BuildOrder order;
    order.def = item.info.def;
    order.payload = content.payload;
    // From its definition alone it would be an empty box that no store sells: as if my player had paid for it.
    order.plain = (content.identity == 0 || item.failures >= kTriesWithAll) && (!item.place.unpaid || COOP_MUT("an_empty_box_is_paid_for"));
    order.pose = item.shown;
    for (size_t i = 0; i < content.members.size(); i++)
        if (content.members[i] == item.id) order.leads = int(i);
    return order;
}

/// The session ends in this moment, or the world.
void Core::make_at_once(Item& item) {
    Content content;
    BuildOrder order;
    std::vector<Thing> things;
    for (;; item.failures++) {
        order = order_for(item, content);
        order.at_once = true;
        const Progress p = port_.build(++last_job_, order, things);
        if (p == Progress::Done) break;
        if (p == Progress::Working || item.failures + 1 >= kTries || COOP_MUT("one_try_at_the_end")) return port_.cancel_build(last_job_);
    }
    take_births();
    make_real(item, things, order.plain ? std::vector<EntityId>{item.id} : content.members, item.identity ? item.identity : kFromDefinition).plain = order.plain;
}

}  // namespace coop::items
