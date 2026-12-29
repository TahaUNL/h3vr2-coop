// The end of a frame: what has my player done, what has become of my things? Everything is read from how the game
// looks now; how it came to that does not matter.
#include <algorithm>
#include <utility>

#include "base/hash.hpp"
#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/applying.hpp"
#include "game/items/core.hpp"
#include "game/schema.hpp"

namespace coop::items {

namespace {

constexpr rep::FieldId kPlaceField = game::item_state::kPlace;
constexpr rep::FieldId kContentField = game::item_state::kContent;
constexpr rep::FieldId kPoseField = game::item_stream::kPose;
constexpr u8 kTorso = 2;       // of an enemy (enemies::Link): what is in his hands is sent relative to it
constexpr float kJump = 1.5f;  // metres from one network tick to the next: nothing flies as fast as that
// The physics never lets some things come to rest quite, a gun that lies there open. As long as it is only this, it is no news.
constexpr float kTrembles = 0.0005f, kTremblesTurning = 0.1f * kDegToRad;
constexpr float kNearEnough = 0.5f;  // metres, of what he has in his bag
constexpr float kNearHim = 0.05f;    // metres, of what sticks in somebody who walks. Who does not see him sees at most a hand that takes hold of it

template <class T>
bool contains(const std::vector<T>& list, const T& value) {
    return std::find(list.begin(), list.end(), value) != list.end();
}

/// Which things are in a group, whatever their order.
u64 shape(const std::vector<Thing>& group) {
    u64 sum = 0;
    for (Thing t : group) sum += mix64(t);
    return sum;
}

}  // namespace

void Core::late(double now, bool black) {
    now_ = now;
    if (black && !black_)
        for (const auto& item : items_) item->dirty = true;  // now is the time for what takes long
    black_ = black;
    if (black) comes_until_ = now_ + tune_.comes;
    frame_++;
    passes_now_ = 0;
    game::Applying applying;
    take_births();
    if (!in_world() || !stands_) {
        born_.clear();
        gone_in_doubt_.clear();
        let_it_go();
        hold_back_leftovers();
        keep_it_with_him();
        forget_what_is_gone();
        return;
    }
    announced_now_ = 0;
    read_hands();
    reach_out();
    for (int h = 0; h < 2; h++)
        for (size_t i = 0; i < held_[h].size(); i++) see(held_[h][i]);
    for (size_t i = 0; i < slots_.size(); i++) see(slots_[i]);

    // What was in my hands and slots and is not any more, what moves, and by turns all the rest.
    turn_.clear();
    for (const auto& item : items_) {
        // My player can have asked for the whole and taken it apart before the host has answered. Then a part lies there by itself.
        const bool asked = open(*item) && !COOP_MUT("a_part_waits_for_the_answer");
        if (!item->live || (item->up && !asked)) continue;
        // What sits in a socket is asleep, and as soon as it is not locked any more the others can have it.
        bool due = item->up || item->place.kind != Place::Kind::Free || item->place.tied || item->awake || now_ >= item->next_see;
        if (!due && now_ >= item->next_glance) {
            item->next_glance = now_ + tune_.glance;
            due = !port_.asleep(item->live);
        }
        if (due) turn_.push_back(item->live);
    }
    for (const auto& [thing, k] : known_)
        if (!k.item && !k.real && !k.leftover && now_ >= k.next_look) turn_.push_back(thing);
    for (size_t i = 0; i < turn_.size(); i++) see(turn_[i]);

    let_it_go();
    doubt_births();
    // The host's own claims are answered at once. What has come out of something of his is settled before he gives that away.
    if (!COOP_MUT("gives_away_what_is_not_settled")) take_answers();
    hand_out();
    pass_on_gifts();
    answer_questions();
    decide_firsts();
    take_answers();

    waiting_ = false;
    for (const auto& [thing, k] : known_) waiting_ |= k.pending || (!k.item && !k.real && k.born == frame_);

    const bool tick = registry_->network_tick();
    for (const auto& item : items_) {
        if (!item->live || !owned(*item)) continue;
        if (tick) write_motion(*item);
        write_look(*item, tick);
    }
    for (int h = 0; h < 2; h++) {
        in_hand_[h] = {};
        const Known* k = held_[h].empty() ? nullptr : known(held_[h].front());
        if (!k || !k->item) continue;
        const Item& l = leader(*k->item);
        if (l.live && owned(l)) in_hand_[h] = {l.id, port_.pose(l.live)};
    }
    follow_bodies();
    hold_on_rails();
    gone_in_doubt_.clear();
    round_++;
}

/// Learns of new things. Where they are now counts as where they have always been.
void Core::take_births() {
    const size_t before = born_.size();
    port_.births(born_);
    for (size_t i = before; i < born_.size(); i++) {
        const Born& b = born_[i];
        if (b.origin == Origin::Nothing || known_.count(b.thing)) continue;
        Known& k = learn(b.thing, b.def, b.origin, b.key);
        k.born = frame_;
        k.born_at = now_;
        // What it came out of can be gone at the end of this frame.
        if (const Known* from = known(b.from)) {
            const Item* item = item_of(*from);
            // That stays behind with its world, or goes as soon as the host's things come, or has exploded and is only still seen.
            const bool nobodys = (from->leftover && !COOP_MUT("leftovers_are_plundered")) || (own_copy(*from) && !COOP_MUT("own_copies_have_children")) ||
                                 (from->real && !item && !COOP_MUT("remains_are_plundered"));
            if (nobodys) {
                take_back(b.thing);
                continue;
            }
            k.source = item ? Known::Source::Item : Known::Source::Itself;
            k.source_item = item ? leader(*item).id : rep::kNoEntity;
            if (!item) inherit_doubt(k, b.from);
        } else if (const auto gone = std::find_if(gone_in_doubt_.begin(), gone_in_doubt_.end(), [&](const GoneInDoubt& g) { return g.it.thing == b.from; }); b.from && gone != gone_in_doubt_.end()) {
            if (gone->refused) {
                take_back(b.thing);
                continue;
            }
            k.source = Known::Source::Itself;
            inherit_doubt(k, gone->it);
        }
        // From here on it is known what my player has put where, also while the world is not open yet.
        const Spot spot = port_.where(b.thing);
        k.inside = spot.in == Spot::In::Private ? spot.inside : 0;
        k.looked_at = spot.in == Spot::In::Private || !COOP_MUT("forgets_where_it_was_born");
        // In a friend's bag: how it is before my player's hand has had it says whether something has come out of it since.
        if (const Known* bag = k.inside ? known(outermost(k.inside)) : nullptr; bag && bag->real && !COOP_MUT("nobody_knows_how_it_was")) k.mark = port_.mark(b.thing);
        // At once: it can come out of a machine at which a friend stands.
        if (!in_world() || !stands_ || spot.in != Spot::In::Open || COOP_MUT("he_is_shot_at_by_a_machine")) continue;
        Lists::Use alone(lists_);
        alone->push_back(b.thing);
        meet_the_players(*alone, false);
    }
}

// ---- the pictures of the other players

bool Core::others_are_here() const {
    for (PeerId p = 0; p < rep::kMaxPeers; p++)
        if (p != self_ && registry_->phase(p) != rep::PeerPhase::Absent) return true;
    return COOP_MUT("who_is_alone_has_company");
}

/// In the game its player walks over things and moves none. The pictures of the others are solid and would kick away whatever lies there, so they go through it. What somebody has in his hand,
/// also an enemy, strikes them, and so does what comes out of a hand until it has come to rest. Only what is let go of inside of one of them does not: the physics would shoot it out of him.
/// `held`: or put away, where nothing meets it. `by_turns`: what is only news here can wait for a frame or two when there is a lot of it. False: it waits.
bool Core::meet_the_players(const std::vector<Thing>& group, bool held, bool by_turns) {
    using Meets = Known::Meets;
    bool was_held = false, flies = false, decided = true;
    for (Thing t : group) {
        const Known* k = known(t);
        if (!k) continue;
        was_held |= k->meets == Meets::Held;
        flies |= k->meets == Meets::Flies;
        decided &= k->meets == Meets::Lies;
    }
    Known* lead = known(group.front());
    if (!lead || (decided && !held)) return true;
    if (!others_are_here()) {
        // What he puts down now lies there for whoever joins him.
        for (Thing t : group)
            if (Known* k = known(t); k && !held && k->meets != Meets::Lies && !COOP_MUT("it_was_in_his_hand_once")) k->meets = Meets::New;
        return true;
    }
    Meets now = Meets::Lies;
    Opened bag;
    if (group.size() == 1 && port_.opened(group.front(), bag) && bag.open && !COOP_MUT("open_bags_strike")) {
        // Whoever looks into it leans over it.
    } else if (held && !COOP_MUT("clubs_go_through_him")) {
        now = Meets::Held;
    } else if (was_held) {
        lead->lay = port_.pose(group.front()).p;
        lead->lay_since = now_;
        if ((!port_.in_a_player(group.front()) || COOP_MUT("it_is_shot_out_of_him")) && !COOP_MUT("what_is_thrown_goes_through_him")) now = Meets::Flies;
    } else if (flies) {
        const Vec3 at = port_.pose(group.front()).p;
        if (distance(at, lead->lay) > tune_.rest_reach) lead->lay = at, lead->lay_since = now_;
        // What sticks in somebody goes where he goes, and has arrived.
        Port::Cut cut;
        const bool rests = port_.asleep(group.front()) || now_ - lead->lay_since >= tune_.rest || (port_.stuck_in(group.front(), cut) && !COOP_MUT("he_is_led_by_the_knife"));
        if (!rests || COOP_MUT("he_kicks_what_was_thrown")) now = Meets::Flies;
    } else if (by_turns && passes_now_++ >= tune_.let_pass_per_frame && !COOP_MUT("all_of_it_at_once")) {
        return COOP_MUT("it_waits_for_its_next_look");
    }
    if (now == Meets::Lies && COOP_MUT("he_kicks_what_lies_there")) return true;
    for (Thing t : group)
        if (Known* k = known(t)) let_pass(*k, now);
    return true;
}

void Core::let_pass(Known& k, Known::Meets now) {
    const Known::Meets was = std::exchange(k.meets, now);
    if ((was == Known::Meets::Lies) != (now == Known::Meets::Lies)) port_.let_players_pass(k.thing, now == Known::Meets::Lies);
}

/// Something new can have come out of something that turns out not to be mine; then there is no such thing. My hand may
/// have closed around that in this very frame. If the game does not say what it came out of: out of what has changed in
/// the same frame.
void Core::doubt_births() {
    if (COOP_MUT("births_do_not_wait")) born_.clear();
    Lists::Use group(lists_);
    const auto look = [&](Thing t, u32& mark) {
        group->clear();
        group_of(t, *group);
        const u32 before = mark;
        mark = group->empty() ? 0 : port_.mark(t);
        return group->empty() || mark != before;
    };
    for (Claim& c : claims_)
        for (Claim::Taken& t : c.taken)
            if (Item* l = find(t.leader); l && l->live) {
                t.changed = look(l->live, t.mark);
                u32 apart = 0;
                each_member(*l, [&](Item& m) { apart += m.live && !contains(*group, m.live) ? port_.mark(m.live) : 0; });
                t.changed |= std::exchange(t.apart, apart) != apart && !COOP_MUT("what_he_takes_off_is_not_looked_at");
            }
    for (auto& [thing, k] : known_)
        if (k.in_doubt()) k.changed = look(thing, k.mark);

    // First what is in his hand: of a gun with two barrels both shells come out at once, and the second one follows.
    for (const Born& b : born_)
        if (const Known* k = known(b.thing); k && k->born == frame_ && k->source == Known::Source::Item) ask_for_source(*k);
    for (const Born& b : born_) {
        Known* k = known(b.thing);
        if (!k || k->born != frame_) continue;
        if (k->source == Known::Source::Itself) continue;
        if (his_alone(b.thing) && !COOP_MUT("his_own_goes_with_a_lost_claim")) continue;  // nobody else has anything that it could have come out of
        const bool named = k->source == Known::Source::Item && !COOP_MUT("sources_are_forgotten");
        Item* const out_of = named ? find(k->source_item) : nullptr;
        // It is mine, also when my player's other hand has asked for it only in this frame, and stands there until I have got my own: what comes out of it is in there, too.
        if (out_of && owned(*out_of) && !out_of->live && !COOP_MUT("old_ones_are_plundered")) {
            take_back(b.thing);
            continue;
        }
        if (out_of && !owned(*out_of) && !COOP_MUT("whatever_comes_out_counts")) {
            // It has fallen out by itself: that happens on every machine, and exists only on the one that the gun belongs to. What
            // stands here is without it, and must not be taken for what its owner has. Also not when that is mine after all, because the scene is over before the next frame.
            take_back(b.thing);
            if (!COOP_MUT("nobody_waits_for_his_word")) out_of->next_build = std::max(out_of->next_build, now_ + tune_.his_word);
            if (COOP_MUT("he_goes_with_what_is_left_of_it")) look_again(*out_of);
            else if (!COOP_MUT("stands_there_without_it")) check_objects(*out_of);
            continue;
        }
        for (Claim& c : claims_) {
            const auto source = [&](const Claim::Taken& t) { return named ? k->source_item == t.leader || contains(c.ids, k->source_item) : t.changed; };
            const auto from = std::find_if(c.taken.begin(), c.taken.end(), source);
            if (from == c.taken.end() || c.birth(b.thing)) continue;
            const EntityId itself = named ? k->source_item : from->leader;
            const Item* source_item = find(itself);
            c.births.push_back({b.thing, from->leader, itself, source_item ? source_item->live : 0});
            k->waits++;
        }
        if (named) continue;
        for (const auto& [thing, other] : known_)
            if (other.changed && other.in_doubt() && other.born != frame_) inherit_doubt(*k, thing);
        const bool refused = std::any_of(gone_in_doubt_.begin(), gone_in_doubt_.end(), [](const GoneInDoubt& g) { return g.refused; });
        for (const GoneInDoubt& g : gone_in_doubt_)
            if (!refused) inherit_doubt(*k, g.it);
        if (refused) take_back(b.thing);
    }
    born_.clear();
    gone_in_doubt_.clear();
}

/// It has come out of something that lies there for everybody. If that is mine it has to be so for certain, or somebody else gets
/// it with the same round in it. If not, my player can have pulled the round out with his fingers: then he wants both.
void Core::ask_for_source(const Known& born) {
    const Item* from = find(born.source_item);
    if (!from) return;
    const bool wanted = owned(*from) ? contested(*from) && !COOP_MUT("own_guns_are_not_asked_for") : hands_with({born.thing}) || COOP_MUT("what_falls_out_is_wanted");
    if (wanted && !COOP_MUT("whatever_comes_out_counts")) secure(stand_of(from->id).thing);
}

/// The new thing is there only if the one that it came out of is.
void Core::inherit_doubt(Known& child, Thing from) {
    if (COOP_MUT("births_inherit_nothing")) return;
    Lists::Use group(lists_);
    group_of(from, *group);
    group->push_back(from);
    for (Thing t : *group)
        if (const Known* k = known(t); k && !k->item && !k->real) inherit_doubt(child, *k);
}

void Core::inherit_doubt(Known& child, const Known& from) {
    if (from.out_from) {
        child.out_of = from.out_of;
        child.out_from = from.out_from;
        child.came_later = true;
        child.wish = from.wish;
    } else if (const Thing bag = from.inside && port_.where(from.thing).inside != from.inside ? outermost(from.inside) : 0) {
        // It was in a bag until this frame.
        child.out_of = entity_of(bag);
        child.out_from = bag;
    }
    if (from.waits == 0) return;
    for (Claim& c : claims_)
        if (const Claim::Birth* b = c.birth(from.thing); b && !c.birth(child.thing)) {
            c.births.push_back({child.thing, b->from, b->source, b->out_of});
            child.waits++;
        }
}

void Core::read_hands() {
    for (int h = 0; h < 2; h++) {
        held_[h].clear();
        port_.held(Hand(h), held_[h]);
    }
    slots_.clear();
    port_.in_slots(slots_);
}

u8 Core::hands_with(const std::vector<Thing>& group) const {
    u8 hands = 0;
    for (int h = 0; h < 2; h++)
        for (Thing t : held_[h])
            if (contains(group, t)) hands |= u8(1 << h);
    return hands;
}

/// Between two worlds: whatever is not my player's comes out of his hands, his slots and his stash, again and again.
void Core::hold_back_leftovers() {
    // Also what he has let go of since: then it lies there with what he has clipped it to.
    Lists::Use his(lists_);
    const auto note = [&] {
        for (const auto& hand : held_)
            for (Thing t : hand)
                if (known(t)) his->push_back(t);
    };
    if (!COOP_MUT("what_he_has_let_go_of_is_forgotten")) note();
    read_hands();
    note();
    // Alone without a session there is nothing of that kind, and nothing is asked.
    if (std::none_of(known_.begin(), known_.end(), [](const auto& one) { return one.second.leftover; })) return;
    Lists::Use out(lists_), group(lists_), mine(lists_);
    for (Thing t : *his) {
        group->clear();
        group_of(t, *group);
        for (Thing m : *group)
            if (const Known* k = known(m); k && k->leftover) out->push_back(m);
    }
    take_apart(*out);  // he can have clipped a magazine of his to one of them
    for (const auto& [thing, k] : known_) {
        const Spot spot = port_.where(thing);
        const Known* bag = spot.in == Spot::In::Private ? known(spot.inside) : nullptr;
        const bool left_behind = bag && bag->leftover;
        if (!k.leftover) {
            // My player has put it in there only now, and nobody will ever hear of that.
            if (left_behind && !COOP_MUT("left_bags_take_what_is_mine")) mine->push_back(thing);
        } else if (spot.in == Spot::In::Slot || (spot.in == Spot::In::Private && !left_behind)) {
            out->push_back(thing);
        }
    }
    // Without the shells of the other one on which he has put his: those would lie there, and in the hub be collected for him.
    if (COOP_MUT("he_gets_what_he_has_put_it_on")) for (Thing t : *mine) port_.take_away(t);
    else take_off(*mine);
    for (Thing t : *mine)
        if (!port_.belongings_stay_with_their_owner()) with_him_.push_back(t);
    for (Thing t : *out) {
        port_.take_away(t);
        port_.put_on_rails(t);
    }
    for (const auto& [thing, hands] : std::exchange(along_, {})) come_along(thing, hands);
}

/// Nobody looks at things without a world. They must not be remembered for ever all the same.
void Core::forget_what_is_gone() {
    if (now_ < next_look_alone_ || COOP_MUT("remembers_the_dead")) return;
    next_look_alone_ = now_ + tune_.look_alone;
    std::erase_if(known_, [&](const auto& e) {
        const Known& k = e.second;
        if (k.real || k.born == frame_) return false;
        const Spot::In in = port_.where(k.thing).in;
        const bool gone = in == Spot::In::Gone || in == Spot::In::Nothing;
        if (gone) at_enemy_.erase(k.thing);
        return gone;
    });
}

// ---- hands that are closed around something that is not here

/// What my player has locked to a holster stays locked in his hand.
Place Core::in_my_hands(const Item& l, u8 hands) const {
    Place p = Place::hand(self_, hands);
    if (l.place.tied.who == self_ && !COOP_MUT("a_hand_opens_the_lock")) p.tied = l.place.tied;
    p.unpaid = l.place.unpaid;
    if (l.live && l.parts.empty()) say_open(p, {l.live});
    return p;
}

/// Whether he has it open is said with the hand that has it: the content follows some seconds later.
void Core::say_open(Place& p, const std::vector<Thing>& group) const {
    Opened now;
    if (p.kind != Place::Kind::Hand || group.size() != 1 || COOP_MUT("it_is_said_with_the_content") || !port_.opened(group.front(), now)) return;
    p.open = now.open;
    p.fixed = now.open && now.fixed;
}

void Core::stop_reaching(int hand, bool let_go) {
    if (let_go && port_.handle_in(Hand(hand)) != rep::kNoEntity) port_.open_hand(Hand(hand));
    if (reach_[hand].copy_job) forget_job(reach_[hand].copy_job, true);
    reach_[hand] = {};
}

void Core::reach_out() {
    for (int h = 0; h < 2; h++) {
        Reach& r = reach_[h];
        const EntityId handle = port_.handle_in(Hand(h));
        if (handle != rep::kNoEntity && (handle != r.item || !r.by_handle)) {
            stop_reaching(h, false);
            r = {handle, now_, rep::kNoPeer, true, 0};
        }
        if (r.item == rep::kNoEntity) continue;
        Item* item = find(r.item);
        const bool holds = r.by_handle ? handle == r.item : port_.grasping(Hand(h));
        // What is mine already only has to be made, and that may take a little longer.
        const double patience = tune_.reach * (item && owned(*item) ? 3 : 1);
        if (!item || item->up || !holds || now_ - r.since > patience) {
            stop_reaching(h, true);
            continue;
        }
        if (owned(*item) || !said(*item)) continue;
        if (item->place.kind == Place::Kind::Slot && item->place.copies) {
            if (!r.copy_job && item->identity != 0) order_copy(*item, h);
        } else if (locked_for(*item, self_)) {
            stop_reaching(h, true);
        } else if (can_take(*item, Why::Grab)) {
            claim({&item, 1}, Why::Grab);
        } else if (r.asked != item->entity->owner) {
            r.asked = item->entity->owner;
            args_bytes_.clear();
            write(args_bytes_, HandArgs{u8(h)});
            registry_->send_event(item->id, game::kAsk, args_bytes_, rep::Audience::owner(), rep::Delivery::Ordered);
        }
    }
}

/// What the host gives away is something that was asked for, as soon as others know of it.
void Core::pass_on_gifts() {
    std::erase_if(gifts_, [&](const Gift& g) {
        const Known* k = known(g.thing);
        if (k && k->item) asked_.push_back({leader(*k->item).id, g.to, g.hand, g.since, true});
        return (k && k->item) || now_ - g.since > tune_.reach || COOP_MUT("only_items_are_given");
    });
}

/// Somebody has gripped what I hold: it is his.
void Core::answer_questions() {
    for (size_t i = 0; i < asked_.size();) {
        const Asked a = asked_[i];
        Item* item = find(a.item);
        const bool valid = item && owned(*item) && !item->up && now_ - a.since <= tune_.reach;
        bool doubt = valid && (open(*item) || !item->live);  // I do not know yet whether it is mine, or it is still being made
        if (valid && !doubt && !COOP_MUT("he_gives_what_he_has_only_asked_for")) {
            // My player has joined something to it that he has just reached for in a friend's bag, or that has come out of what he has only asked for.
            Lists::Use all(lists_);
            group_of(item->live, *all);
            doubt = std::any_of(all->begin(), all->end(), [&](Thing t) { return known(t) && known(t)->in_doubt(); });
        }
        if (doubt) {
            i++;
            continue;
        }
        asked_.erase(asked_.begin() + std::ptrdiff_t(i));
        // If I have put it down meanwhile he sees that and claims it. A gift must not cross that claim. And out of my bag he gets nothing.
        if (!valid || (up_for_grabs(*item) && !a.gift) || (item->place.kind == Place::Kind::Kept && !COOP_MUT("friends_reach_into_my_bag"))) continue;
        if (item->place.tied && !COOP_MUT("he_gives_what_he_has_locked")) continue;
        if (only_here(item->live)) continue;  // since this frame, and in a moment nobody else knows of it
        Lists::Use group(lists_);
        group_of(item->live, *group);
        if (group->empty()) {
            gone(item->live);  // used up in this very frame
            continue;
        }
        if (enemy_with(*group)) {
            Thing his = item->live;
            for (Thing t : *group)
                if (at_enemy_.count(t)) his = t;
            if (!port_.let_player_take(his, a.who)) continue;
            for (Thing t : *group) at_enemy_.erase(t);
        }
        const u8 hands = hands_with(*group);
        // My player can have put it on some of his own in his bag in this moment. Those stay in there.
        std::vector<Thing> goes;
        for (Thing t : *group)
            if (const Known* k = known(t); !k || k->item || k->real || k->in_doubt() || !k->inside || COOP_MUT("his_own_come_out_with_it")) goes.push_back(t);
        take_off(goes);
        take_out_new(*group);
        // A stack of shells out of a holster is one no more: he gets the one that he has asked for, and the others are for themselves from now on.
        group_of(item->live, *group);
        std::vector<EntityId> loose;
        each_member(*item, [&](Item& m) {
            if (m.live && !contains(*group, m.live) && !COOP_MUT("he_gets_empty_shells")) loose.push_back(m.id);
        });
        for (EntityId id : loose) {
            set_place(*find(id), Place::hand(self_, 0));
            if (save(*find(id), content_, true)) set(*find(id), nullptr, &content_);
        }
        if (!COOP_MUT("gives_old_state")) bring_up_to_date(*item);
        const std::vector<Item*> with = on_the_blade_of(*item);
        pass_on(*item, a.who, a.hand, hands);
        // A piece of meat on it goes along, into no hand of his.
        for (Item* one : with) bring_up_to_date(*one), pass_on(*one, a.who, HandArgs::kNone, 0);
    }
}

/// Mine is his from now on, and it is where the others have been told, not where I have it.
bool Core::pass_on(Item& l, PeerId to, u8 hand, u8 out_of, u8 wish, const Into& into) {
    // He has had it a moment ago, and I have not even said that it is in my hand: nobody would hear that he has it again.
    if (hand == HandArgs::kInto && l.place.who == to) set_place(l, Place::hand(self_, 0));
    std::vector<EntityId> ids;
    each_member(l, [&](Item& m) { ids.push_back(m.id); });
    args_bytes_.clear();
    write(args_bytes_, HandArgs{.hand = hand, .into = into, .number = wish});
    if (!registry_->give(ids, to, args_bytes_)) return false;
    l.on_its_way = (wish != 0 || hand == HandArgs::kInto) && to != self_ && !COOP_MUT("it_stands_in_his_bag_in_full_size");
    COOP_DEBUG("items: %u goes to %d", l.id, to);
    l.hands = out_of;
    each_member(l, [&](Item& m) {
        read_motion(m, true);
        m.since = m.entity->epoch;
    });
    // Given back. The host himself could have it again at once.
    if (hand == HandArgs::kNone && self_ != rep::kHost) l.given_at = now_;
    consider(l);
    return true;
}

// ---- a bag that somebody holds open, and hands that reach into it

/// My player's hand has just taken this out of the real one that goes with a friend's hand. True: he is asked for it, or has been, and until he answers it stays there.
bool Core::ask_for_it(const std::vector<Thing>& group, const Item& bag) {
    if (known(group.front())->wish) return true;
    const Item& l = leader(bag);
    const Real* real = l.shown_by;
    if (COOP_MUT("it_is_taken_unasked") || owned(l) || (!said(l) && COOP_MUT("nothing_comes_out_on_its_way")) || l.place.kind != Place::Kind::Hand || !real || !real->in_hand || !real->reachable || !hands_with(group)) return false;
    OutArgs args;
    std::vector<Thing> all;
    if (!port_.lay_of(real->members.front().thing, group.front(), args.what, all) || !contains(all, group.front())) return false;
    // It has gone out of there already, and only what stands here still had it.
    if (Content now; !COOP_MUT("he_waits_for_the_no") && (!read(l.entity->state(kContentField), l.id, now) || !port_.lies_in(all, now))) return false;
    last_wish_ = args.number = u8(last_wish_ % kMostWishes + 1);
    args.hand = hands_with(group) & 1 ? 0 : 1;
    args_bytes_.clear();
    write(args_bytes_, args);
    if (!registry_->send_event(l.id, game::kOutOfBag, args_bytes_, rep::Audience::owner(), rep::Delivery::Ordered)) return false;
    COOP_DEBUG("items: thing %u has come out of the bag %u of %d, and he is asked for it (%d)", group.front(), l.id, l.entity->owner, args.number);
    for (Thing t : all) {
        Known* k = known(t);
        if (!k) continue;
        k->wish = args.number;
        k->out_of = l.id;
        k->out_from = real->members.front().thing;
        k->inside = k->entering = 0;
        k->looked_at = true;
        k->next_look = now_;
    }
    port_.unholstered(group.front(), Hand(args.hand));
    wishes_.push_back({args.number, l.id, real->members.front().thing, all, all, l.identity, args.hand, l.entity->owner, now_});
    return true;
}

bool Core::asked_out_of(Thing bag) const {
    return std::any_of(wishes_.begin(), wishes_.end(), [&](const Wish& w) { return w.out_of == bag; }) ||
           std::any_of(known_.begin(), known_.end(), [&](const auto& k) { return k.second.out_from == bag && k.second.in_doubt(); });
}

/// Those that end without his answer. And what my player has put into a friend's bag, when that one has said what has become of it: then the bag is what its content says.
void Core::look_at_the_wishes() {
    std::erase_if(laid_, [&](Thing t) {
        Known* k = known(t);
        if (!k) return true;
        const Item* item = find(k->laid);
        // It can have come back to me with the bag itself: then that waits for the bag, and the bag must not wait for this one.
        if (item && !said(leader(*item)) && (!owned(leader(*item)) || COOP_MUT("they_wait_for_each_other"))) return false;
        k->laid = rep::kNoEntity;
        if (COOP_MUT("what_did_not_go_in_stays")) return true;
        if (Known* bag = known(k->inside); bag && bag->real) spoil(*bag->real);
        // It is somewhere else, and seen there. It can lie in a stack with others that are not decided yet, and those stay.
        if (item) {
            has_passed(k->def, port_.pose(t));
            take_back(t);
        }
        return true;
    });
    for (size_t i = 0; i < wishes_.size();) {
        Wish& w = wishes_[i];
        std::erase_if(w.things, [&](Thing t) { return !known(t); });
        // He has said yes, whatever has become of his bag since. That is looked at when the item is.
        if (std::any_of(items_.begin(), items_.end(), [&](const auto& item) { return item->granted == w.number; })) {
            i++;
            continue;
        }
        Item* bag = find(w.bag);
        const Item* l = bag ? &leader(*bag) : nullptr;
        // It is my player's by now, or lies there: then this is an ordinary thing out of a bag that is his, or that he has to claim. A question and a claim do not cross, so its owner does not answer.
        // But not when he has left the hub and the bag goes with him.
        const bool ordinary = l && !l->orphan && (owned(*l) || (stands_as_said(*l) && !COOP_MUT("the_question_crosses_the_claim"))) && stand_of(l->id).thing == w.out_of;
        // He or somebody else had it first: the bag is told without it, and nothing has come to me together with that. Also when the bag itself has.
        bool elsewhere = false;
        if (l && (!ordinary || !COOP_MUT("a_bag_that_is_mine_had_it")) && l->identity != w.told && !COOP_MUT("he_waits_for_the_no")) {
            Content now;
            elsewhere = !read(l->entity->state(kContentField), l->id, now) || !port_.lies_in(w.all, now);
            w.told = l->identity;
        }
        // Another object stands for the bag by now, with all in it that its owner has: this one could not be changed any more.
        const bool replaced = l && stand_of(l->id).thing != w.out_of && !COOP_MUT("it_is_in_the_new_one_as_well");
        const bool lost = elsewhere || !l || replaced || l->orphan || (l->entity->owner != self_ && port_.away(l->entity->owner)) || (now_ - w.since > tune_.no_answer && !COOP_MUT("nobody_says_no"));
        if (!ordinary && !lost) {
            i++;
            continue;
        }
        Wish done = std::move(w);
        wishes_.erase(wishes_.begin() + std::ptrdiff_t(i));
        if (!ordinary || elsewhere) {
            give_up(std::move(done));
            continue;
        }
        for (auto& [thing, k] : known_)
            if (k.wish == done.number) k.wish = 0, k.next_look = now_;
    }
}

/// It is still in there for everybody else, and there it is again, gliding out of my player's hand.
void Core::give_up(Wish w) {
    COOP_DEBUG("items: what has come out of the bag %u goes back into it (%d)", w.bag, w.number);
    if (COOP_MUT("a_refused_thing_stays")) return;
    std::vector<Thing> all;
    for (const auto& [thing, k] : known_)
        if (k.wish == w.number) all.push_back(thing);
    for (Thing t : w.things)
        if (const Known* k = known(t)) has_passed(k->def, port_.pose(t));
    for (Thing t : all) take_back(t);
    if (Known* bag = known(w.out_of); bag && bag->real) spoil(*bag->real);
}

/// My player has put this into the real one that goes with a friend's hand. It is his from now on, with the place at which my player has let go of it: only his machine puts something into his bag. What lies in
/// there on this one stays until he has said what has become of it. False: he does not hold it open, and it does not stay in there.
bool Core::lay_into(const std::vector<Thing>& all_of_it, Thing box) {
    const Known* b = known(box);
    const Item* bag = b && b->real ? item_of(*b) : nullptr;
    if (!bag || COOP_MUT("he_takes_nothing_in_his_hand")) return false;
    const Item& l = leader(*bag);
    // It can be on its way from one hand to another: then it is the new one who is asked, as soon as he has it.
    if (owned(l) || (!said(l) && COOP_MUT("nothing_goes_in_on_its_way")) || l.place.kind != Place::Kind::Hand || !l.place.open || !b->real->in_hand || shut(l) || port_.away(l.entity->owner)) return false;
    // On a stack that lies in there already: that is his and stays what it is.
    std::vector<Thing> group;
    for (Thing t : all_of_it)
        if (known(t)->new_in(box) || COOP_MUT("he_gets_his_own_shells_once_more")) group.push_back(t);
    if (group.empty()) return true;
    const auto wait = [&] {
        for (Thing t : group) known(t)->entering = box, known(t)->next_look = now_;
        return true;
    };
    for (Thing t : group) {
        const Known& k = *known(t);
        if (k.in_doubt() || (k.item && (!owned(*k.item) || open(*k.item)))) return wait();
    }
    Into into;
    bool stack = false;
    if (!port_.laid(box, group.front(), into, stack)) return false;
    into.bag = l.id;
    // It has to be an item for itself first, and nobody need have heard of it: he can have pulled it off something in this frame. The rounds of a handful are one each.
    const Place mine = Place::hand(self_, 0);
    std::vector<EntityId> all;
    const auto alone = [&](Item& i) {
        if (i.up && !COOP_MUT("all_goes_in_that_it_was_joined_to")) set_place(i, mine);
        const EntityId id = leader(i).id;
        if (!contains(all, id)) all.push_back(id);
    };
    if (stack) {
        for (Thing t : group) {
            if (!announce({t}, mine, true)) return wait();
            Item& i = *known(t)->item;
            alone(i);
            // They have come out of a holster as one, and that is not said yet: another one of them is in his other hand, or in another cell. It does not go along.
            std::vector<Item*> others;
            each_member(i, [&](Item& m) {
                if (&m != &i && m.live && !COOP_MUT("the_other_shell_goes_along")) others.push_back(&m);
            });
            for (Item* m : others) {
                set_place(*m, mine);
                if (save(*m, content_, true)) set(*m, nullptr, &content_);
            }
        }
    } else {
        if (!announce(group, mine, true)) return wait();
        Item& lead = *known(group.front())->item;
        alone(lead);
        for (Thing t : group)
            if (Item& i = *known(t)->item; &i != &lead && i.up != &lead) set_place(i, Place::part(lead.id));
        // What was joined to it and has stayed outside stands for itself first.
        const auto left = [&] {
            std::vector<Thing> out;
            each_member(leader(*known(group.front())->item), [&](Item& m) {
                if (m.live && !contains(group, m.live)) out.push_back(m.live);
            });
            return out;
        };
        if (!COOP_MUT("what_has_stayed_outside_goes_in_as_well")) {
            for (Thing t : left()) see(t);
            if (!left().empty()) return wait();
        }
    }
    tell_the_bag(group);
    for (EntityId id : all) {
        Item& i = *find(id);
        if (i.live && save(i, content_, stack)) set(i, nullptr, &content_);  // not with the shells on which it lies by now
        std::vector<std::pair<Thing, EntityId>> things;  // each one by its own item, for he can take them apart at once
        each_member(i, [&](Item& m) {
            if (m.look) m.look->stop();
            m.look.reset();
            if (m.live) things.push_back({m.live, m.id});
            m.live = 0;
        });
        // If the world ends before the host has heard of it, it is my player's, as if he had it in his hand still.
        const bool gone = pass_on(i, l.entity->owner, HandArgs::kInto, 1, 0, into);
        for (const auto& [t, own] : things) {
            Known* k = known(t);
            k->item = nullptr;
            k->inside = box;
            k->entering = 0;
            k->looked_at = true;
            k->laid = gone ? own : EntityId(rep::kNoEntity);
            if (gone) laid_.push_back(t);
        }
    }
    COOP_DEBUG("items: %d things go into the bag %u of %d", int(all.size()), l.id, l.entity->owner);
    return true;
}

/// Somebody has put it into the bag that my player holds, and it is mine now. It goes in there if that was open when the other one let go of it: he has seen it open, and the way of his message is all that has passed
/// since. That is settled when it comes, and not when it is made here, which can take a while. What my player has done with the bag meanwhile does not matter: it goes in all the same when it is shut by now, hangs in the
/// air, lies there, is on his back or belongs to somebody else.
void Core::see_where_it_goes(Item& l, const Into& into) {
    l.into = into;
    l.into_that = 0;
    if (into.bag == rep::kNoEntity) return;
    bool was_open = into.sure;
    if (const Item* bag = find(into.bag)) {
        const Item& b = leader(*bag);
        was_open |= b.place.open || now_ - b.shut_at <= tune_.just_shut;
        l.into_that = stand_of(b.id).thing;
    } else {
        for (const PutOn& p : put_on_)
            if (p.id == into.bag && now_ - p.when <= tune_.just_shut) was_open = true, l.into_that = p.bag;
    }
    if (was_open || COOP_MUT("it_goes_into_a_shut_bag")) return;
    COOP_INFO("items: %u cannot go into my bag %u any more, and lies before it", l.id, into.bag);
    l.into = {};
}

/// Where that bag is now. It can have been put on, and be another item since it is off his back again. `mine`: my object of it, whether others know of it or not. 0: it is somebody else's, or not here yet, or gone.
Core::Item* Core::bag_for(const Item& l, Thing& mine) {
    mine = 0;
    Item* bag = find(l.into.bag);
    if (!bag)
        if (const Known* k = known(l.into_that); k && !k->leftover) {
            bag = item_of(*k);
            if (!bag && !k->real && !gone_already(k->thing)) mine = k->thing;
        }
    if (!bag) return nullptr;
    Item& b = leader(*bag);
    if (owned(b) && !open(b)) mine = b.live;
    return &b;
}

/// False: it has to wait for the bag, or has gone after it to whoever has that now. If there is no room for it, it lies before the bag.
bool Core::put_into_my_bag(Item& l) {
    Thing mine = 0;
    const Item* bag = bag_for(l, mine);
    if (mine) {
        if (!l.live) return true;
        const Into into = std::exchange(l.into, {});
        if (!port_.put_in(mine, l.live, into)) COOP_INFO("items: there is no room for %u in my bag %u, and it lies before it", l.id, into.bag);
        return true;
    }
    if (bag && owned(*bag) && !COOP_MUT("it_falls_before_the_bag_is_there")) return false;
    Into into = std::exchange(l.into, {});
    if (!bag || owned(*bag) || port_.away(bag->entity->owner) || COOP_MUT("it_does_not_go_after_the_bag")) return true;
    // All that is in it belongs to somebody else by now.
    into.bag = bag->id;
    into.sure = true;
    return !pass_on(l, bag->entity->owner, HandArgs::kInto, 0, 0, into);
}

/// Friends have reached into the bag that my player holds open. What is in it is decided here alone, after his own hands have been looked at. So nothing is there twice, and nothing is gone.
void Core::hand_out() {
    std::erase_if(pulls_, [&](const Pull& p) {
        Item* bag = find(p.bag);
        // It is on his back, in his stash or used up: the other one sees that.
        if (!bag) return true;
        Item& l = leader(*bag);
        const bool old = registry_->host_time() - p.at > tune_.reach && !COOP_MUT("old_questions_are_answered");
        bool yes = false;
        if (owned(l) && !old) {
            Lists::Use group(lists_);
            if (l.live) group_of(l.live, *group);
            // Not surely his yet, or still being made, or something in it is not settled.
            if (open(l) || group->empty() || undecided_inside(*group)) return false;
            // A gift does not cross a claim. He sees that it lies there, and claims it.
            if (l.place.kind == Place::Kind::Free && !COOP_MUT("the_question_crosses_the_claim")) return true;
            yes = hand_out(p, l);
        }
        if (yes || COOP_MUT("nobody_says_no")) return true;
        args_bytes_.clear();
        write(args_bytes_, NoArgs{p.what.number});
        registry_->send_event(p.bag, game::kOutOfBag, args_bytes_, rep::Audience::one(p.who), rep::Delivery::Ordered);
        return true;
    });
}

/// The item is made, the bag is told without it and the item is given away, all in one packet: so for everybody else it is in the bag or in his hand.
bool Core::hand_out(const Pull& p, Item& l) {
    const bool shut = !l.place.open && now_ - l.shut_at > tune_.just_shut && !COOP_MUT("he_gives_out_of_a_shut_bag");
    if (l.place.kind != Place::Kind::Hand || shut || (l.place.tied && !COOP_MUT("he_gives_what_he_has_locked")) || parting_ || registry_->phase(p.who) != rep::PeerPhase::InWorld) return false;
    const Thing bag = l.live;
    std::vector<Thing> out;
    if (!port_.take_out(bag, p.what.what, out) || out.empty()) return false;
    for (Thing t : out) {
        Known* k = known(t);
        if (!k) k = &learn(t, p.what.what.def, Origin::Play, 0);
        k->inside = k->entering = 0;
        k->out_of = l.id;
        k->out_from = bag;
        k->looked_at = true;
    }
    // A stack is one only as long as it lies in there.
    std::vector<std::vector<Thing>> groups;
    for (Thing t : out) {
        if (!groups.empty() && contains(groups.back(), t)) continue;
        Lists::Use one(lists_);
        group_of(t, *one);
        groups.push_back(*one);
        if (one->size() > 1) std::stable_sort(groups.back().begin(), groups.back().end(), [&](Thing a, Thing b) { return std::find(out.begin(), out.end(), a) < std::find(out.begin(), out.end(), b); });
    }
    bool told = true;
    for (const auto& group : groups) told = told && announce(group, Place::hand(self_, 0), true);
    if (!told) {
        for (const auto& group : groups)
            for (Thing t : group)
                if (Known* k = known(t)) {
                    if (k->item) end(*k->item);
                    k->out_of = rep::kNoEntity, k->out_from = 0, k->pending = false, k->inside = bag;
                }
        port_.put_back(bag, out);
        return false;
    }
    std::vector<EntityId> given;
    for (const auto& group : groups) {
        Item& lead = leader(*known(group.front())->item);
        given.push_back(lead.id);
        if (group.size() > 1) bring_up_to_date(lead);
    }
    if (!COOP_MUT("the_bag_is_told_later")) tell_the_bag(out);
    Lists::Use holds(lists_);
    group_of(bag, *holds);
    // Until somebody has heard of it, it is his who has had the bag: if the world ends now it goes along with that.
    const u8 hands = COOP_MUT("it_is_lost_with_the_world") ? u8(0) : hands_with(*holds);
    for (EntityId id : given) pass_on(*find(id), p.who, p.what.hand, hands, p.what.number);
    COOP_DEBUG("items: %d has taken %d things out of my bag %u", p.who, int(out.size()), l.id);
    return true;
}

/// It is mine by the answer to a wish. What my player has in his hand is that: nothing is made. False: it is another one, or he has given up already, and this is a gift like any other.
bool Core::granted(Item& l, u8 number) {
    const auto w = std::find_if(wishes_.begin(), wishes_.end(), [&](const Wish& one) { return one.number == number; });
    if (w == wishes_.end() || COOP_MUT("what_was_asked_for_is_built_twice")) return false;
    Content content;
    read(l.entity->state(kContentField), l.id, content);
    std::vector<Thing> mine;
    if (content.members.size() == 1) {
        // Of a handful the one that this is, else any of them.
        for (const bool exactly : {true, false})
            for (Thing t : w->things)
                if (mine.empty() && known(t) && known(t)->def == l.info.def && (!exactly || port_.as_told({t}, content))) mine.push_back(t);
    } else if (content.members.size() == w->things.size()) {
        mine = w->things;
    }
    const u8 hand = w->hand;
    bool here = !mine.empty(), held = false;
    for (Thing t : mine) {
        here &= known(t) != nullptr && !gone_already(t);
        held |= hands_with({t}) != 0;
    }
    const bool same = here && port_.as_told(mine, content);
    for (Thing t : mine) std::erase(w->things, t);
    const bool last = w->things.empty();
    if (here) set_down(l, port_.pose(mine.front()));
    if (!same) {
        // It has had a laser on that the bag did not know of. The one that is made comes into the hand that stays closed.
        for (Thing t : mine) take_back(t);
        if (held && reach_[hand].item == rep::kNoEntity) reach_[hand] = {l.id, now_, rep::kNoPeer, false, 0};
    } else {
        for (Thing t : mine) {
            Known* k = known(t);
            k->wish = 0;
            k->out_of = rep::kNoEntity;
            k->out_from = 0;
        }
        make_real(l, mine, content.members, l.identity ? l.identity : 1).active = true;
        // What he has done with it since is told as with everything in his hand.
        take_over(l, {});
        l.saved_identity = 0;
    }
    // What has come out of that meanwhile: it is his as well, or has never been.
    std::vector<Thing> children;
    for (const auto& [thing, k] : known_)
        if (last && k.wish == number) children.push_back(thing);
    for (Thing t : children) {
        if (!same) {
            take_back(t);
            continue;
        }
        Known* k = known(t);
        k->wish = 0;
        k->out_of = l.id;
        k->out_from = l.live;
        k->next_look = now_;
    }
    if (last) wishes_.erase(std::find_if(wishes_.begin(), wishes_.end(), [&](const Wish& one) { return one.number == number; }));
    return same;
}

// ---- looking at a group

/// The group of this thing as the game has it now, against what the registry says about it.
void Core::see(Thing any) {
    Known* const asked = known(any);
    if (!asked || asked->seen == frame_ || caught(any)) return;
    // Before anything else: what is joined to it and what is in its bag is looked at from inside of here, and the walk of a frame has to have an end.
    if (!COOP_MUT("it_is_looked_at_without_end")) asked->seen = frame_;
    Lists::Use list(lists_);
    std::vector<Thing>& group = *list;
    group_of(any, group);
    if (group.empty()) {
        gone(any);
        return;
    }
    // What is no item for anybody comes along with the rest.
    std::erase_if(group, [&](Thing t) { return !known(t); });
    if (group.empty()) return;
    for (Thing t : group)
        if (known(t)->born == frame_) return;  // not finished before the next frame
    for (Thing t : group) known(t)->seen = frame_;
    lead_as_before(group);
    Thing first = group.front();
    const u8 hands = hands_with(group);
    Spot spot = port_.where(first);
    if (hands) spot.in = Spot::In::Open, spot.inside = 0;
    if (spot.in == Spot::In::Nothing) {
        for (Thing t : std::vector<Thing>(group)) gone(t);
        return;
    }
    if (port_.more_here()) show_what_enemies_have(group, hands || spot.in == Spot::In::Slot || (spot.in == Spot::In::Private && spot.on_me));

    const bool stands_for_another = std::any_of(group.begin(), group.end(), [&](Thing t) { return known(t)->real != nullptr; });
    if (spot.goods == Spot::Goods::Own && !stands_for_another && !COOP_MUT("goods_of_his_own_are_shown")) {
        // For sale to my player alone: nobody hears of it, also not when it is in his hand. What was everybody's until now consider() gives back.
        const bool lies = meet_the_players(group, hands != 0) && !hands && known(first)->meets != Known::Meets::Flies;
        for (Thing t : group) known(t)->pending = false, known(t)->next_look = lies ? now_ + tune_.look : now_;
        return;
    }
    const bool goods = spot.goods == Spot::Goods::Common;
    if (goods && self_ != rep::kHost && !stands_for_another && std::none_of(group.begin(), group.end(), [&](Thing t) { return known(t)->item != nullptr; }) && !COOP_MUT("guests_put_out_goods")) {
        // What everybody can buy comes from the host.
        port_.take_away(first);
        for (Thing t : std::vector<Thing>(group)) remove_thing(t);
        return;
    }

    if (remove_own_copies(group)) return;
    // Somebody else has got a part of it, and that is not carried out here yet.
    if (std::any_of(group.begin(), group.end(), [&](Thing t) { return known(t)->item && !owned(*known(t)->item); })) return;
    if (!take_in(group, hands)) return;
    const bool met = meet_the_players(group, hands != 0 || spot.in != Spot::In::Open || (enemy_with(group) && !COOP_MUT("clubs_of_enemies_go_through_him")));
    // Also what lay about for everybody until my player joined it to something that is not decided yet: as long as it is told to lie there nothing that it is in can be settled, and so that would never be decided.
    const auto in_my_hands_now = [&] {
        for (Thing t : group)
            if (Known* k = known(t); k && k->item)
                if (Item& l = leader(*k->item); owned(l) && l.place.kind != Place::Kind::Part) set_place(l, in_my_hands(l, hands));
    };
    if (!come_out(group, spot)) {
        if (hands && !COOP_MUT("it_lies_there_in_his_hand")) in_my_hands_now();
        return;
    }

    // Until the host has answered nothing is said that others would build upon.
    const auto waiting = [&] {
        return std::any_of(group.begin(), group.end(), [&](Thing t) {
            const Item* i = known(t)->item;
            return i && open(*i);
        });
    };
    if (waiting() && !COOP_MUT("does_not_wait_for_answer")) {
        if (hands) in_my_hands_now();
        // He can have carried it somewhere meanwhile, in one piece with what he did not get in the end. Where it comes to rest has to be told.
        for (Thing t : group)
            if (Item* i = known(t)->item; i && owned(*i)) leader(*i).awake = true;
        return;
    }
    if (port_.more_here() && !leave_out_what_is_only_here(group, spot, met && !hands && known(first)->meets != Known::Meets::Flies)) return;
    // Of a stack the first one can have been his alone: then the next one leads those that the others see.
    if (group.front() != first) lead_as_before(group), first = group.front();
    if (spot.in == Spot::In::Private) return put_away(group, spot);

    // What my player has put into it stops being an item before the content of the bag names it.
    if (!COOP_MUT("bag_first")) {
        Lists::Use inside(lists_);
        each_new_inside(group, [&](Known& k) { inside->push_back(k.thing); });
        for (Thing t : *inside) see(t);
        // One of them can just have asked for it.
        if (waiting() && !COOP_MUT("told_before_the_answer")) return;
    }

    // Where the group is, in the words of the registry. `firm`: others build it from its content.
    Item* lead = known(first)->item;
    Place want;
    bool firm = false;
    const AtEnemy* enemy = enemy_with(group);
    if (hands) {
        // An enemy can have his hand on it as well: whether he has lost it is seen by those who look at the enemies.
        if (enemy && COOP_MUT("a_touch_disarms_him"))
            for (Thing t : group) at_enemy_.erase(t);
        want = Place::hand(self_, hands);
    } else if (enemy && (spot.in != Spot::In::Slot || COOP_MUT("he_believes_that_he_has_it"))) {
        // Not one that its lock has brought home out of his hand. The game does not tell him.
        want.kind = enemy->kind;
        want.of = enemy->enemy;
        want.at = enemy->at;
        want.pose = enemy->pose;
    } else if (lead && now_ < lead->busy_until && !up_for_grabs(*lead)) {
        want = Place::hand(self_, 0);
    } else if (spot.in == Spot::In::Slot) {
        want.kind = Place::Kind::Slot;
        want.who = self_;
        want.at = spot.slot;
        want.pocket = spot.pocket;
        want.pose = spot.pose;
        want.scale = spot.scale;
        want.copies = spot.copies;
        firm = true;
    } else {
        // Out of my hands. A gun may still be moving, and nobody should build it like that.
        if (lead && lead->loose_since == kNever) lead->loose_since = now_;
        const double since = lead ? lead->loose_since : known(first)->born_at;
        const bool lay = lead && lead->place.kind == Place::Kind::Free;
        firm = (lay || now_ - since >= tune_.settle || (now_ > since && port_.at_rest(first))) && !undecided_inside(group);
        if (firm || lay) want = Place::free();
        else if (lead && lead->place.kind == Place::Kind::Hand && lead->place.who == self_) want = lead->place;
        else want = Place::hand(self_, 0);
        // It has come out of my holster by itself, or off a gun that lies there, and somebody can have been taking it there.
        if (Item* whole = lead ? &leader(*lead) : nullptr; whole && want.kind == Place::Kind::Hand && contested(*whole) && !COOP_MUT("falls_out_unasked"))
            if ((whole == lead || !COOP_MUT("comes_off_unasked")) && !claim({&whole, 1}, Why::Grab)) return;
    }
    const Tie tie = spot.tied ? Tie{self_, spot.tied_slot, spot.tied_pocket} : Tie{};
    // The game brings back what he has locked. Until then he has it: for the others it never lies about. What sits in a socket all of them need there.
    if (want.kind == Place::Kind::Free && tie && (!spot.plugged || COOP_MUT("a_plugged_chip_is_a_picture")) && !COOP_MUT("locked_things_lie_about")) want = Place::hand(self_, 0), firm = false;
    want.tied = tie;
    want.open = want.fixed = false;
    say_open(want, group);
    if (goods && want.can_be_unpaid() && !COOP_MUT("unpaid_is_not_said")) want.unpaid = spot.store;
    if (lead && (hands || spot.in == Spot::In::Slot)) lead->loose_since = kNever;
    if (lead && hands && lead->lender != rep::kNoPeer) {
        for (Item* one : on_the_blade_of(*lead)) one->lender = rep::kNoPeer;
        lead->lender = rep::kNoPeer;
    }

    if (!lead && undecided_inside(group)) return;  // a belt that was just taken off
    const bool gift = std::any_of(gifts_.begin(), gifts_.end(), [&](const Gift& g) { return contains(group, g.thing); });
    if (!announce(group, want, hands != 0 || spot.in == Spot::In::Slot || gift)) return;
    lead = known(first)->item;

    // What was joined to it and is not any more has to stand for itself before it disappears from this content. Also what was joined to
    // something that has become a part of it only now: nobody else asks for that.
    const auto next = [&] {
        Thing t = 0;
        each_member(*lead, [&](Item& m) {
            const Known* k = known(m.live);
            if (k && k->seen != frame_ && owned(m) && (m.up == lead || !COOP_MUT("parts_of_parts_are_forgotten"))) t = m.live;
        });
        return t;
    };
    while (const Thing t = next()) see(t);
    // It cannot yet: my player has put it into a bag, and that is not settled, or has just come to nothing. Without it nothing is written, for then it would be nowhere.
    bool on_its_way = false;
    each_member(*lead, [&](Item& m) { on_its_way |= m.live && known(m.live) && owned(m) && !contains(group, m.live); });
    if (on_its_way) {
        lead->next_see = now_;
        lead->awake = true;  // it can have moved meanwhile, and where it comes to rest has to be told
        return;
    }

    const bool moved = !lead->place.same_as(want);
    // My player has just paid for it. That it is his and that it says so everybody hears in one word.
    const bool paid = lead->place.unpaid && !want.unpaid && !COOP_MUT("he_says_later_that_he_has_paid");
    // A pouch can go into a holster with something in it that is not settled yet.
    bool write = ((firm && moved && now_ >= lead->write_again) || content_due(*lead, group, firm) <= now_) &&
                 (!undecided_inside(group) || (spot.in == Spot::In::Slot && COOP_MUT("pouches_are_told_as_they_are")));
    if (COOP_MUT("lets_go_without_content") && moved) write = false;
    write |= paid;
    const bool written = write && save(*lead, content_);
    if (moved || written) set(*lead, moved ? &want : nullptr, written ? &content_ : nullptr);

    const Place part = Place::part(lead->id);
    for (size_t i = 1; i < group.size(); i++)
        if (Item* p = known(group[i])->item) set_place(*p, part);
    // A part needs a content of its own only as long as it is not in that of its leader.
    for (size_t i = 1; i < group.size(); i++) {
        Item* p = known(group[i])->item;
        if (!p || p->identity == 0 || lead->identity == 0 || !contains(lead->members, p->id)) continue;
        const Content none;
        set(*p, nullptr, &none);
        // My object is no content of its own any more. finish() would take what I have just written for the word of whoever had it before.
        if (!COOP_MUT("he_does_not_know_his_own_hand")) p->saved_identity = 0;
    }
    tell_the_bag(group);
    const double again = met ? now_ + tune_.look : now_;
    for (Thing t : group) known(t)->next_look = again;
    const bool awake = hands || !port_.asleep(first);
    if (lead->awake && !awake && !COOP_MUT("almost_there_will_do")) each_member(*lead, [](Item& m) { m.stream_once = true; });
    lead->awake = awake;
    lead->next_see = again;
    // All is told, and it lies there again: back to whose it was. If he is gone it stays. Not in the frame in which it was written
    // down: what my player has just taken out of it once more is still to be asked for.
    if (lead->lender == rep::kNoPeer || !up_for_grabs(*lead) || COOP_MUT("keeps_what_was_lent")) return;
    if (content_due(*lead, group, true) != kNever) return;
    if (lead->saved_at == now_ && !COOP_MUT("goes_back_at_once")) {
        lead->next_see = now_;
        return;
    }
    // With what was lent together with it, in one word, or a knife would fall out of the bag for both. So that waits for the bag.
    if (const Item* in = find(lead->stuck.body); in && leader(*in).live && leader(*in).lender == lead->lender && !COOP_MUT("the_knife_goes_back_alone")) return;
    std::vector<Item*> with = on_the_blade_of(*lead);
    std::erase_if(with, [&](const Item* one) { return one->lender != lead->lender; });
    pass_on(*lead, std::exchange(lead->lender, rep::kNoPeer), HandArgs::kNone, 0);
    for (Item* one : with) bring_up_to_date(*one), pass_on(*one, std::exchange(one->lender, rep::kNoPeer), HandArgs::kNone, 0);
}

/// Which of several equal parts leads a group can differ between machines. Whoever has led it goes on.
void Core::lead_as_before(std::vector<Thing>& group) {
    for (size_t i = 0; i < group.size(); i++) {
        const Item* item = item_of(*known(group[i]));
        if (!item || item->up) continue;
        const bool leads = std::any_of(group.begin(), group.end(), [&](Thing t) {
            const Item* p = item_of(*known(t));
            return p && p->up == item;
        });
        if (!leads) continue;
        std::rotate(group.begin(), group.begin() + std::ptrdiff_t(i), group.begin() + std::ptrdiff_t(i) + 1);
        return;
    }
}

/// It does not exist any more.
void Core::gone(Thing t) {
    Known* k = known(t);
    if (k->real) return;  // present() finds out
    if (Item* item = k->item) {
        if (open(*item)) return;  // it may turn out not to be mine; then it comes back
        end(*item);
    }
    goes_in_doubt(t, false);
    forget_thing(t);
}

/// Something new can have come out of it in this very frame. `refused`: it is somebody else's, with all that was in it, and so what has come out has never been.
void Core::goes_in_doubt(Thing t, bool refused) {
    const Known* k = known(t);
    if (!k || !k->in_doubt()) return;
    // Nothing has, if it is what it was in the last frame.
    if (refused && port_.mark(t) == k->mark) return;
    gone_in_doubt_.push_back({*k, refused});
}

/// On a client: what the scene has made for itself. The host's things come instead. True: this group is dealt with.
bool Core::remove_own_copies(const std::vector<Thing>& group) {
    bool own = false;
    for (Thing t : group) {
        const Known* k = known(t);
        if (!own_copy(*k)) continue;
        const Item* item = find(entity_with_key(k->key));
        // It stands for the item with its key, if that is still what it was in the beginning: present() takes it.
        if (item && !item->real && !item->live && !item->up && item->identity == item->info.original) return true;
        own = true;
    }
    if (!own) return false;
    // My player can have put something into it before the host's things came.
    for (auto& [thing, k] : known_) {
        if (k.real || (!k.item && k.origin == Origin::World)) continue;
        const Spot spot = port_.where(thing);
        const bool in_it = spot.in == Spot::In::Private && contains(group, spot.inside);
        if (in_it) port_.take_away(thing);
        // With a gun its magazine has come out as well.
        if ((in_it || !COOP_MUT("magazines_stay_in_the_bag")) && contains(group, k.inside) && !COOP_MUT("it_is_still_said_to_be_in_there")) k.inside = 0;
    }
    for (Thing t : std::vector<Thing>(group))
        if (const Known* k = known(t); !k->item && !k->real) remove_thing(t);
    return true;
}

/// Things of others in my player's hands or slots, or joined to mine: from now on they are mine. False: they cannot be
/// had, and my hand is open again.
bool Core::take_in(const std::vector<Thing>& group, u8 hands) {
    std::vector<Item*> want;
    bool others = false, possible = true;
    for (Thing t : group) {
        const Known* k = known(t);
        others |= k->leftover || k->real;
        possible &= !k->leftover;
        Item* item = item_of(*k);
        if (!item) continue;
        Item& l = leader(*item);
        if (k->real) {
            possible &= can_take(l, Why::Grab) && stands_as_said(l) && l.real == k->real;
        } else if (!hands || !contested(l)) {
            continue;
        }
        if (!contains(want, &l)) want.push_back(&l);
    }
    if (want.empty() && !others) return true;
    if (want.empty()) possible = false;  // its item has ended
    if (possible) with_what_is_on_the_blade(want);
    if (possible && (COOP_MUT("takes_without_claim") || claim(want, Why::Grab))) {
        for (Item* l : want)
            if (l->real && !l->live) take_over(*l, {});
        return true;
    }
    if (!others) return true;
    refuse(group, hands);
    return false;
}

void Core::refuse(const std::vector<Thing>& group, u8 hands) {
    const std::vector<Thing> all = group;
    const auto others = [&](Thing t) { return known(t)->real || known(t)->leftover; };
    if (!std::all_of(all.begin(), all.end(), others)) {
        troubles_.mixed_groups++;
        for (Thing t : all)
            if (others(t)) port_.separate(t);
    }
    for (Thing t : all) {
        Known* k = known(t);
        if (!others(t)) continue;
        port_.take_away(t);
        // Nothing of it is seen here: the game itself has switched it on again, as a slot does with the card that is pulled out of it.
        if (k->real && !k->real->active && !COOP_MUT("it_hangs_before_the_slot")) port_.park(t);
        // It is led for its owner and goes on like that, with whom it sticks in: only my player's hand is off it.
        else if (k->real && k->real->led && !COOP_MUT("a_grip_ends_the_leading")) port_.lead(t);
        else port_.put_on_rails(t);
        k->put_there = now_;
        if (!k->real) continue;
        k->real->displaced = true;
        Item* item = item_of(*k);
        if (!item) continue;
        Item& l = leader(*item);
        look_again(l);
        // It is in somebody's hand and only not shown so yet: that is a question to him.
        for (int h = 0; h < 2; h++)
            if ((hands >> h & 1) && reach_[h].item == rep::kNoEntity && said(l) && (l.place.kind == Place::Kind::Hand || l.place.at_enemy()))
                reach_[h] = {l.id, now_, rep::kNoPeer, false, 0};
    }
}

/// The item that a bag belongs to, if others know of it: the bag itself, or the one it is in.
Thing Core::outermost(Thing box) {
    for (int depth = 0; box && depth < 8; depth++) {
        const Known* k = known(box);
        if (!k) return 0;
        if (k->item || k->real) return box;
        const Spot spot = port_.where(box);
        if (spot.in != Spot::In::Private) return 0;
        box = spot.inside;
    }
    return 0;
}

/// The bag that it has come out of. Null: another object stands for that by now, or is being made for it, and this one has
/// everything in it.
Core::Item* Core::came_out_of(const Known& k) {
    Item* bag = find(k.out_of);
    if (!bag || COOP_MUT("any_bag_will_do")) return bag;
    const Item& l = leader(*bag);
    // His other hand can have claimed it in this frame: what stands there becomes his when it is needed (secure()).
    return stand_of(bag->id).thing == k.out_from && (!owned(l) || l.live || (stands_as_said(l))) ? bag : nullptr;
}

/// Nobody knows of things in a bag. One that comes out exists only if the bag is mine: somebody else can have taken it
/// out in the same moment. False: that is not decided yet, or it is not mine.
bool Core::come_out(const std::vector<Thing>& group, const Spot& spot) {
    const Thing now_in = spot.in == Spot::In::Private ? spot.inside : 0;
    // My player has put it into a friend's bag himself, and takes it out again before he has heard what has become of it. It is that one's item: his hand asks for that.
    for (Thing t : group)
        if (const Known* k = known(t); k->laid != rep::kNoEntity && k->inside != now_in && !COOP_MUT("he_takes_back_what_he_has_given")) {
            const EntityId id = k->laid;
            const u8 hands = hands_with(group);
            for (Thing one : std::vector<Thing>(group)) take_back(one);
            for (int h = 0; h < 2; h++)
                if (hands >> h & 1) reach_[h] = {id, now_, rep::kNoPeer, false, 0};
            return false;
        }
    for (Thing t : group) {
        Known* k = known(t);
        // No content has ever said that it is in there, so nobody is asked.
        if ((his_alone(t) || k->untold()) && !COOP_MUT("he_asks_for_what_nobody_knows")) {
            if (!now_in) k->inside = k->entering = 0;
            k->looked_at = true;
            continue;
        }
        // Out of something that my player has only taken out of a bag himself, and nobody has said yet that he has it.
        if (const Known* in = known(k->inside); in && in->wish && k->inside != now_in && !k->item && !k->real) k->out_of = in->out_of, k->out_from = in->out_from, k->wish = in->wish;
        const Thing box = k->inside && k->inside != now_in && !k->item && !k->real ? outermost(k->inside) : 0;
        if (!now_in) k->inside = k->entering = 0;
        k->looked_at = true;
        if (!box || (now_in && outermost(now_in) == box)) continue;
        k->out_of = entity_of(box);
        k->out_from = box;
        k->came_later = false;
    }
    for (Thing t : group) {
        Known* k = known(t);
        // `out_from` alone: out of a bag that has ended and is only still seen. There is nothing in it any more.
        if ((k->out_of == rep::kNoEntity && !k->out_from) || k->item || COOP_MUT("bag_is_not_asked")) continue;
        Item* bag = came_out_of(*k);
        const Thing where = bag ? stand_of(bag->id).thing : 0;
        if (k->wish || (bag && ask_for_it(group, *bag))) {
            for (Thing m : group) known(m)->next_look = now_;
            return false;
        }
        const bool his = where && secure(where);
        // It has become my player's with this in it, and what he has out of the other one is not there any more.
        if (std::any_of(group.begin(), group.end(), [&](Thing m) { return !known(m); })) return false;
        if (his) {
            // Its content has to be written in the same moment, and that must not name what may turn out not to be mine.
            Lists::Use all(lists_);
            group_of(where, *all);
            if (!undecided_inside(*all)) continue;
        }
        // I have just given it back to its owner, and can ask for it again as soon as the host has heard of that. Somebody else can be faster.
        const bool soon = bag && now_ - leader(*bag).given_at < tune_.his_word && !COOP_MUT("bags_are_shut_when_they_go_back");
        // Also when my player has let go of the thing meanwhile: else it would not be looked at for a while.
        if (!COOP_MUT("it_waits_for_its_turn"))
            for (Thing m : group) known(m)->next_look = now_;
        if (!bag || (!owned(leader(*bag)) && !soon)) {
            // It is still in there for everybody else. The object that it has come out of has to get it again, also when that is not seen in this moment.
            if (Known* b = known(where ? where : k->out_from); b && b->real) spoil(*b->real);
            // Not what is his own and settled for a while, wherever it has come from, nor what waits for an answer of its own, nor what lies in his own bag, nor what he has just taken out of that
            // together with it. What comes out of the one in doubt says out of which bag it is as well, or is new in this frame.
            const auto may_be_of_it = [&](const Known& one) {
                return one.out_from || (one.waits > 0 && COOP_MUT("what_waits_for_its_own_goes_as_well")) || (one.born == frame_ && !one.inside) || COOP_MUT("his_own_goes_as_well");
            };
            const auto out_of_his_own = [&](const Known& one) {
                const Item* from = one.out_from && one.out_from != k->out_from && !one.wish && !COOP_MUT("what_lay_under_it_goes_as_well") ? came_out_of(one) : nullptr;
                return from && owned(leader(*from));
            };
            std::vector<Thing> gone_with_it;
            for (Thing m : group)
                if (const Known* one = known(m); !one->item && may_be_of_it(*one) && !out_of_his_own(*one)) gone_with_it.push_back(m);
            for (Thing m : gone_with_it) goes_in_doubt(m, true);
            take_off(gone_with_it);
            for (Thing m : gone_with_it) remove_thing(m);
        }
        return false;
    }
    return true;
}

/// The bag that something came out of does not have it any more.
void Core::tell_the_bag(const std::vector<Thing>& group) {
    for (Thing t : group) {
        Known* k = known(t);
        if (k->out_of == rep::kNoEntity) continue;
        Item* bag = find(k->out_of);
        k->out_of = rep::kNoEntity;
        k->out_from = 0;
        if (bag && !COOP_MUT("bag_keeps_what_came_out")) bring_up_to_date(*bag);
    }
}

/// It has gone where nobody else sees it: a bag, a stash, a machine, my own body.
void Core::put_away(const std::vector<Thing>& group, const Spot& spot) {
    // What has always been in there is no news.
    const bool news = std::any_of(group.begin(), group.end(), [&](Thing t) { return known(t)->new_in(spot.inside); });
    // Out of a slot, together with the belt, or a round that a hand has gathered: somebody can be taking it in this moment. The
    // rounds of a handful are items each for itself.
    bool his = true;
    for (Thing t : group)
        if (const Known* k = known(t); k && k->item && contested(leader(*k->item))) his &= secure(COOP_MUT("only_the_first_is_asked_for") ? group.front() : t);
    // What becomes my player's in this moment can be another one than what he has had in his hand.
    const auto all_there = [&] { return std::all_of(group.begin(), group.end(), [&](Thing t) { return known(t) != nullptr; }); };
    if (!his || !all_there()) return;
    Lists::Use in_there(lists_);  // each look at what lies in his bags comes by here
    if (const Thing box = news ? outermost(spot.inside) : 0) {
        // The game has made the sound of that at the bag, and at somebody else's nobody hears it (sound/gate.cpp).
        const bool unheard = known(box)->real && std::none_of(group.begin(), group.end(), [&](Thing t) { return known(t)->entering == box; }) && !COOP_MUT("it_goes_in_without_a_sound");
        // The bag is out in the open. First it has to be mine, then this thing can become a part of its content.
        if (lay_into(group, box)) {
            if (unheard) port_.holstered(group.front());
            return;
        }
        Lists::Use bag(lists_);
        group_of(box, *bag);
        const bool sure = secure(box) && !undecided_inside(*bag);
        // The bag has become my player's, and what he had put into it for somebody else is not in there any more.
        if (!all_there()) return;
        const Known* b = known(box);  // it can have been an old one that has just been replaced
        const bool mine = b && b->item;
        if (mine && unheard) port_.holstered(group.front());
        if (!sure || !mine) {
            // Not what it lies on: that has always been in there.
            std::vector<Thing> new_ones;
            for (Thing t : group)
                if (known(t)->new_in(spot.inside)) new_ones.push_back(t);
            if (!mine) take_off(new_ones);
            for (Thing t : new_ones) known(t)->entering = mine ? box : 0;
            return;
        }
        if (!COOP_MUT("bag_forgets_what_went_in")) bring_up_to_date(*b->item);
        // With that it names whatever else of my player's has gone in there meanwhile and is settled by now. Those are no items any more either.
        if (!COOP_MUT("the_bag_names_what_is_an_item"))
            each_new_inside(*bag, [&](Known& k) {
                if (k.item && !contains(group, k.thing)) in_there->push_back(k.thing);
            });
    }
    // In a bag that nobody else sees it is as if he had that on his back, wherever it lies.
    const bool on_me = spot.on_me || in_what_is_only_here(spot.inside);
    const bool kept = on_me && std::any_of(group.begin(), group.end(), [&](Thing t) { return must_not_go_with_me(t); }) && !outermost(spot.inside);
    if (kept ? !announce(group, Place::kept(self_), true) : on_me && !keep_what_is_in(group)) return;
    in_there->insert(in_there->end(), group.begin(), group.end());
    tell_the_bag(*in_there);
    for (Thing t : *in_there) {
        Known* k = known(t);
        k->next_look = now_ + tune_.look_private;
        k->inside = contains(group, t) ? spot.inside : port_.where(t).inside;
        k->untold_in = 0;
        k->entering = 0;
        k->looked_at = true;
        k->pending = false;
        if (k->item && !kept) end(*k->item);
    }
    if (kept) set_place(leader(*known(group.front())->item), Place::kept(self_));
}

/// A guest has it on him, and the way out of the level hangs on it. It stays an item, although nobody sees it: so the host gets it like
/// all that is his, however he goes. What the host himself has needs no word, for with him the session ends.
bool Core::must_not_go_with_me(Thing t) {
    return self_ != rep::kHost && port_.irreplaceable(t) && !port_.belongings_stay_with_their_owner() && !COOP_MUT("the_card_goes_with_him");
}

/// With the bag that my player puts on ends all that the others know of what is in it. False: it must not end yet.
bool Core::keep_what_is_in(const std::vector<Thing>& bag) {
    if (std::none_of(bag.begin(), bag.end(), [&](Thing t) { return known(t)->item != nullptr; }) || COOP_MUT("the_card_is_told_later")) return true;
    Lists::Use inside(lists_);
    port_.stored_in(bag.front(), *inside);
    for (Thing t : *inside)
        if (const Known* k = known(t); k && !k->item && must_not_go_with_me(t)) {
            // Just out of somebody's bag, and nobody has said yet that it is his: until then he has the bag in his hand for everybody.
            if ((k->in_doubt() && !COOP_MUT("a_card_in_doubt_is_kept")) || !announce({t}, Place::kept(self_), true)) return false;
        }
    return true;
}

/// Something is in there that may turn out not to be mine, or that somebody can still be taking: it must not become a part of the content.
bool Core::undecided_inside(const std::vector<Thing>& bag) {
    if (COOP_MUT("names_what_is_not_settled")) return false;
    Lists::Use asked(lists_);
    return undecided_inside(bag, *asked);
}

/// Also when it has come out of another bag: that one has to be mine as well, and is written down in the same moment, so the
/// same goes for everything in there.
bool Core::undecided_inside(const std::vector<Thing>& bag, std::vector<Thing>& asked) {
    asked.insert(asked.end(), bag.begin(), bag.end());
    bool any = false;
    each_new_inside(bag, [&](Known& k) {
        if (any) return;
        any = k.waits > 0 || (k.item && (open(*k.item) || up_for_grabs(leader(*k.item))));
        if (any || k.item || !k.out_from || contains(asked, k.out_from) || COOP_MUT("other_bags_do_not_matter")) return;
        const Item* from = came_out_of(k);
        any = !from || !owned(leader(*from)) || open(leader(*from)) || up_for_grabs(leader(*from));
        if (any) return;
        Lists::Use other(lists_);
        group_of(k.out_from, *other);
        any = undecided_inside(*other, asked);
    });
    return any;
}

/// What only this machine has the others never hear of, and neither of what hangs on it: my player has it, uses it and puts it away as if he were alone. The rest of the group goes on as if that were not there.
/// `lies`: nobody has to look at it in every frame. False: there is no rest, or it has to wait.
bool Core::leave_out_what_is_only_here(std::vector<Thing>& group, const Spot& spot, bool lies) {
    Lists::Use only(lists_);
    for (Thing t : group)
        if (port_.only_here(t)) only->push_back(t);
    if (only->empty()) return true;
    const Thing in = spot.in == Spot::In::Private ? spot.inside : 0;
    const Thing bag = in ? outermost(in) : 0;
    if (const Known* box = known(bag); box && box->real && !COOP_MUT("he_gives_what_nobody_can_have")) {
        // One that lies there has to be his first, and from then on it is as with his own. Out of one that somebody holds he would not get it back.
        // Not what it lies on: that has always been in there.
        std::vector<Thing> new_ones;
        for (Thing t : group)
            if (contains(*only, t) || known(t)->new_in(in)) new_ones.push_back(t);
        const Item* of = item_of(*box);
        const bool sure = of && leader(*of).place.kind != Place::Kind::Hand && secure(bag);
        const bool mine = known(bag) && known(bag)->item;
        if (!mine) take_off(new_ones);
        for (Thing t : new_ones)
            if (Known* k = known(t); k && !sure) k->entering = mine ? bag : 0, k->next_look = now_;
        if (!sure || !mine) return false;
    }
    // Until now it was one of the others' things as well: a magazine that he has put into such a gun, or one into which he has put such a round. For them that is as if it went into a bag on his back.
    bool his = true;
    for (Thing t : *only)
        if (const Known* k = known(t); k && k->item && contested(leader(*k->item))) his &= secure(t);
    if (!his || std::any_of(only->begin(), only->end(), [&](Thing t) { return !known(t); })) return false;
    for (Thing t : *only) {
        Known* k = known(t);
        k->pending = false;
        k->entering = 0;
        k->inside = k->untold_in = in;
        k->looked_at = true;
        k->next_look = now_ + (in ? tune_.look_private : lies ? tune_.look : 0);
        if (k->item) end(*k->item);
    }
    std::erase_if(group, [&](Thing t) { return contains(*only, t); });
    return !group.empty();
}

/// Whom an enemy shoots at has to see the gun. As long as it is his, and lies where he has dropped it, the others see what the game itself has that is most like it, and who takes it has that. Not what my player has had
/// on him, whoever has picked it up since: that is his alone, and nobody else gets it. And from the moment in which he takes it, it is that again.
void Core::show_what_enemies_have(const std::vector<Thing>& group, bool his) {
    for (Thing t : group) {
        Known* k = known(t);
        if (his && !COOP_MUT("it_stays_what_it_was_told_as")) k->had = true;
        const bool as_another = !k->had && (k->as_another || (at_enemy_.count(t) && !k->real && port_.strange(t) && !COOP_MUT("an_enemy_has_empty_hands")));
        if (as_another == k->as_another || (k->had && k->real)) continue;
        k->def = port_.tell_as_another(t, as_another);
        k->as_another = as_another && k->def != 0xFFFF;
    }
}

bool Core::in_what_is_only_here(Thing box) {
    for (int depth = 0; box && depth < 8 && port_.more_here(); depth++) {
        if (port_.only_here(box)) return !COOP_MUT("the_card_goes_with_a_bag_that_nobody_sees");
        const Spot spot = port_.where(box);
        box = spot.in == Spot::In::Private ? spot.inside : 0;
    }
    return false;
}

/// Somebody else gets these, or they go. What is in there of which only this machine knows comes out and lies where they were: he does not see it, and it would be lost for nothing. Returns that.
std::vector<Thing> Core::leave_it_here(const std::vector<Thing>& bags) {
    std::vector<Thing> out;
    if (!port_.more_here() || COOP_MUT("it_goes_with_the_bag")) return out;
    Lists::Use inside(lists_), group(lists_);
    for (Thing bag : bags) port_.stored_in(bag, *inside);
    for (Thing t : *inside) {
        const Spot spot = port_.where(t);
        // In something that has just come out it stays.
        if (spot.in != Spot::In::Private || contains(out, t) || !port_.only_here(t) || in_what_is_only_here(spot.inside)) continue;
        group_of(t, *group);
        std::vector<Thing> only, rest;
        for (Thing m : *group) (port_.only_here(m) ? only : rest).push_back(m);
        port_.take_away(t);
        bool apart = true;
        if (!rest.empty())
            for (Thing m : only) apart &= port_.separate(m);
        if (apart && !rest.empty()) port_.put_back(spot.inside, rest);
        if (!apart && !COOP_MUT("it_goes_back_in_with_the_rest")) {
            for (Thing m : *group) caught_.push_back({m, !contains(only, m)});
        } else if (!apart) {
            port_.put_back(spot.inside, rest);
        }
        for (Thing m : only) {
            out.push_back(m);
            if (Known* k = known(m)) k->inside = k->entering = 0, k->looked_at = true, k->next_look = now_;
        }
    }
    if (!out.empty()) COOP_INFO("items: %d things that only my game has come out of what somebody else gets", int(out.size()));
    return out;
}

/// Until the game does, or the other one goes: that is made anew without it.
void Core::let_it_go(bool ends) {
    if (caught_.empty()) return;
    std::vector<Caught> still;
    std::swap(still, caught_);
    Lists::Use group(lists_);
    // First what stays: what goes would take it along.
    for (const bool goes : {false, true})
        for (const Caught& c : still) {
            if (c.goes != goes || !known(c.thing) || gone_already(c.thing)) continue;
            const bool waits = goes && std::any_of(caught_.begin(), caught_.end(), [](const Caught& one) { return !one.goes; });
            group_of(c.thing, *group);
            if (waits || (group->size() > 1 && !port_.separate(c.thing))) {
                caught_.push_back(c);
            } else if (goes) {
                port_.take_away(c.thing);
                remove_thing(c.thing);
            } else {
                port_.make_live(c.thing, {});
                known(c.thing)->next_look = now_;
                // The scene goes, or he has gone on alone meanwhile.
                if (ends) along_.push_back({c.thing, u8(0)});
                else if (!in_world() || !stands_) come_along(c.thing, 0);
            }
        }
}

/// The world ends, and the game has not let his own off what somebody else has got. That is only a stand-in here and goes first, so his is free as soon as it is gone. If it stays with my player after all, so do both.
void Core::lose_what_it_is_caught_on() {
    if (caught_.empty() || COOP_MUT("what_is_caught_is_forgotten")) return;
    std::vector<Caught> all;
    std::swap(all, caught_);
    Lists::Use group(lists_);
    for (const Caught& c : all)
        if (c.goes) remove_thing(c.thing);
    for (const Caught& c : all) {
        if (c.goes || !known(c.thing)) continue;
        group_of(c.thing, *group);
        for (Thing t : *group)
            if (const Known* k = known(t); k && k->real) remove_real(k->real);
        caught_.push_back(c);
    }
    let_it_go(true);
}

void Core::take_out_new(const std::vector<Thing>& bag) {
    Lists::Use out(lists_);
    each_new_inside(bag, [&](Known& k) {
        k.entering = k.inside = 0;
        out->push_back(k.thing);
    });
    take_off(*out);
}

/// New things get an entity. False: not yet, or never. `urgent`: my player has it.
bool Core::announce(const std::vector<Thing>& group, const Place& where, bool urgent) {
    if (std::any_of(group.begin(), group.end(), [&](Thing t) { return only_here(t); })) {
        std::vector<Thing> rest;
        for (Thing t : group)
            if (!only_here(t)) rest.push_back(t);
        return !rest.empty() && rest.front() == group.front() && announce(rest, where, urgent);
    }
    bool news = false, wait = false;
    for (Thing t : group) {
        Known* k = known(t);
        if (k->item) continue;
        if (k->origin == Origin::OnShow && urgent) k->origin = Origin::Play;
        if (k->origin == Origin::OnShow || k->origin == Origin::Private) {
            // Nobody needs to know of it, and there can be a hundred on the shelves. My hands and slots are looked at anyway.
            for (Thing one : group) known(one)->next_look = now_ + tune_.look;
            return false;
        }
        news = true;
        wait |= k->waits > 0 || now_ < k->not_before;
    }
    if (!news) return true;
    for (Thing t : group) known(t)->pending = !known(t)->item;
    if (wait || (parting_ && (where.kind != Place::Kind::Kept || COOP_MUT("who_leaves_says_nothing_new")))) return false;
    if (!urgent && announced_now_++ >= tune_.announce_per_frame * (black_ ? 10 : 1)) return false;

    const Thing first = group.front();
    if (!known(first)->item) port_.save(first, nullptr, saved_, group.size() == 1);
    for (Thing t : group) {
        Known* k = known(t);
        if (k->item) continue;
        const bool leads = t == first;
        info_bytes_.clear();
        write(info_bytes_, Info{k->def, k->key, k->key && leads ? saved_.identity : 0});
        place_bytes_.clear();
        write(place_bytes_, leads ? where : Place::part(known(first)->item->id));
        rep::FieldValue state[2] = {{kPlaceField, place_bytes_}, {}};
        size_t states = 1;
        if (leads && group.size() == 1) {
            content_bytes_.clear();
            write(content_bytes_, Content{saved_.identity, {Content::kSelf}, saved_.payload});
            state[states++] = {kContentField, content_bytes_};
        }
        Motion m;
        m.space = Motion::Space::World;
        m.pose = port_.pose(t);
        // The bag in which it is has stayed where he has put it on.
        if (where.kind == Place::Kind::Kept) port_.stands_at(m.pose.p);
        motion_bytes_.clear();
        const bool finite = write(motion_bytes_, m);
        const rep::FieldValue pose{kPoseField, motion_bytes_};
        const EntityId id = registry_->spawn(game::kItem, info_bytes_, std::span(state, states), std::span(&pose, finite ? 1 : 0));
        rep::Entity* e = registry_->find(id);
        if (!e) {
            // Perhaps there have been too many in this second.
            k->not_before = now_ + tune_.look;
            if (states < 2 || content_bytes_.size() <= rep::kMaxStateValue) return false;
            // The world must not wait for it for ever. Nobody else will ever see it.
            COOP_ERROR("items: %u (definition %u) is too large for the registry and stays here", t, unsigned(k->def));
            troubles_.unwritten++;
            for (Thing one : group) known(one)->pending = false;
            k->origin = Origin::Private;
            return false;
        }
        Item& item = add(*e);
        item.live = t;
        item.sent = m;
        item.stream_once = true;
        if (where.kind == Place::Kind::Hand && where.hands == 0) item.loose_since = k->born_at;
        if (states == 2) {
            item.saved_identity = saved_.identity;
            item.saved_mark = port_.mark(t);
            item.saved_shape = shape(group);
            item.saved_at = now_;
        }
        k->item = &item;
        k->pending = false;
    }
    return true;
}

// ---- content

/// When the content has to be written again. `firm`: others have the real thing standing there.
double Core::content_due(Item& l, const std::vector<Thing>& group, bool firm) {
    if (l.identity == 0) return now_;
    const bool other = l.identity != l.saved_identity || shape(group) != l.saved_shape;
    if (!other && port_.mark(group.front()) == l.saved_mark) {
        l.differs_since = kNever;
        return kNever;
    }
    if (l.differs_since == kNever) l.differs_since = now_;
    const double due = other ? (firm ? now_ : l.differs_since + tune_.refresh_joined)
                             : firm ? l.differs_since + tune_.refresh_lying : std::max(l.differs_since, l.saved_at + tune_.refresh_held);
    return std::max(due, l.write_again);
}

/// Writes my object down. False: the registry says the same already.
bool Core::save(Item& l, Content& out, bool alone) {
    Content before;
    const Bytes bytes = l.entity->state(kContentField);
    const bool has = !bytes.empty() && read(bytes, l.id, before);
    Lists::Use group(lists_);
    group_of(l.live, *group);
    if (group->empty()) return false;  // used up in this frame, and about to end
    if (port_.more_here()) std::erase_if(*group, [&](Thing t) { return port_.only_here(t); });
    if (!contains(*group, l.live)) return false;  // since this frame, and it is about to end as well
    port_.save(l.live, has ? &before : nullptr, saved_, alone);
    l.saved_mark = port_.mark(l.live);
    l.saved_shape = shape(*group);
    l.saved_at = now_;
    l.differs_since = kNever;

    out = {};
    for (Thing t : saved_.things) {
        const Known* k = known(t);
        out.members.push_back(k && k->item ? k->item->id : Content::kUnknown);
    }
    const bool same_things = has && out.members == before.members;
    if (saved_.same && same_things) {
        l.saved_identity = before.identity;
        return false;
    }
    // Equal things under other names are another content.
    out.identity = saved_.same ? mix64(before.identity) | 1 : saved_.identity;
    if (has && !same_things && out.identity == before.identity) out.identity = mix64(before.identity) | 1;
    out.payload = saved_.same ? before.payload : Bytes(saved_.payload);
    l.saved_identity = out.identity;
    return true;
}

void Core::bring_up_to_date(Item& item) {
    Item& l = leader(item);
    if (owned(l) && l.live && now_ >= l.write_again && save(l, content_)) set(l, nullptr, &content_);
}

// ---- what is streamed

void Core::write_motion(Item& item) {
    const Item& l = leader(item);
    if (!l.live || (!item.stream_once && l.place.kind == Place::Kind::Free && !l.awake)) return;
    if (!item.stream_once && l.place.kind == Place::Kind::EnemyHand && !port_.sample_due(l.place.of) && !COOP_MUT("far_enemies_cost_as_much")) return;
    Motion m;
    m.cut = item.sent.cut;
    if (&l != &item) {
        m.space = Motion::Space::Thing;
        m.of = l.id;
        m.pose = relative(port_.pose(l.live), port_.pose(item.live));
    } else if (l.place.kind == Place::Kind::Kept) {
        // It will lie where he was last on his feet. Until then nobody sees it.
        m.space = Motion::Space::World;
        if (!port_.stands_at(m.pose.p) || COOP_MUT("it_lies_where_he_took_it") || (item.sent.space == m.space && distance(m.pose.p, item.sent.pose.p) < kNearEnough)) return;
    } else if (l.place.kind != Place::Kind::Slot && l.place.kind != Place::Kind::EnemyBody) {
        const Pose at = port_.pose(item.live);
        const bool at_him = l.place.kind == Place::Kind::EnemyHand;
        EntityId body = at_him ? l.place.of : rep::kNoEntity;
        u8 link = kTorso;
        Pose base;
        Port::Cut cut;
        const bool sticks = !at_him && port_.stuck_in(item.live, cut);
        if (sticks) body = cut.body, link = cut.link;
        tell_cut(item, cut);
        if (sticks && body == rep::kNoEntity) {
            m.space = Motion::Space::Person;
            m.at = at;
        } else if ((at_him || sticks) && port_.pose_of(body, link, base)) {
            m.space = sticks && port_.is_person(body) ? Motion::Space::Person : Motion::Space::Thing;
            m.of = body;
            m.part = link;
            m.pose = relative(base, at);
            if (m.space == Motion::Space::Person) m.at = at;
            if (sticks) led_by_a_hand(l, body);
        } else {
            m.space = Motion::Space::World;
            m.pose = at;
        }
        const bool far = m.space == item.sent.space && m.of == item.sent.of && distance(m.pose.p, item.sent.pose.p) > kJump;
        if (port_.jumped(item.live) || far) m.cut = u8((m.cut + 1) % kCuts);
    } else {
        tell_cut(item, {});  // it has come home
    }
    const Motion& was = item.sent;
    if (!item.stream_once && (&l != &item || l.place.kind == Place::Kind::Free) && m.space == was.space && m.of == was.of && m.part == was.part && m.cut == was.cut &&
        distance(m.pose.p, was.pose.p) < kTrembles && angle_between(m.pose.q, was.pose.q) < kTremblesTurning && distance(m.at.p, was.at.p) < kNearHim && !COOP_MUT("every_tremble_is_told"))
        return;
    motion_bytes_.clear();
    if (!write(motion_bytes_, m)) {
        troubles_.not_finite++;
        return;
    }
    registry_->set_stream(item.id, kPoseField, motion_bytes_, registry_->host_time());
    item.sent = m;
    item.stream_once = false;
}

/// The others need its picture as long as it does not lie around.
void Core::write_look(Item& item, bool tick) {
    if (const Place::Kind kind = leader(item).place.kind; kind == Place::Kind::Free || kind == Place::Kind::Kept) {
        if (item.look) item.look->stop();
        item.look.reset();
        return;
    }
    if (!item.look) item.look = port_.look(item.id, item.info.def);
    if (tick && item.look) item.look->write(item.live);
}

}  // namespace coop::items
