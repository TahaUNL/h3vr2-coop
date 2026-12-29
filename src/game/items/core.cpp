#include "game/items/core.hpp"

#include <algorithm>
#include <cstdio>
#include <utility>

#include "base/hash.hpp"
#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/applying.hpp"
#include "game/schema.hpp"

namespace coop::items {

namespace {

constexpr rep::FieldId kPlaceField = game::item_state::kPlace;
constexpr rep::FieldId kContentField = game::item_state::kContent;
constexpr rep::FieldId kPoseField = game::item_stream::kPose;
constexpr double kPatience = 5;  // take_first(): longer than any answer takes

template <class T>
bool contains(const std::vector<T>& list, const T& value) {
    return std::find(list.begin(), list.end(), value) != list.end();
}
template <class T>
void drop_from(std::vector<T>& list, const T& value) {
    list.erase(std::remove(list.begin(), list.end(), value), list.end());
}

bool told_unpaid(const rep::Entity& e) {
    Place told;
    return read(e.told_state(kPlaceField), told) && told.unpaid;
}

}  // namespace

Core::Core(Port& port, const Tuning& tuning) : port_(port), tune_(tuning) {}
Core::~Core() = default;

// ---- life

void Core::session_started(rep::Replicator& registry, bool alone_until_now) {
    registry_ = &registry;
    self_ = registry.self();
    if (registry.world() == 0) had_.clear();  // another session
    stands_ = false;
    own_scene_ = alone_until_now && self_ != rep::kHost && !COOP_MUT("he_comes_empty_handed");
    parting_ = false;
    waiting_ = true;
}

rep::KindRules Core::rules() {
    // The loot of a level comes within a second or two.
    return {.kind = game::kItem, .name = "item", .anyone_creates = true, .claimable = true, .when_owner_leaves = rep::KindRules::Orphan::HostTakes, .spawns_per_second = 400};
}

void Core::session_ended(bool for_good) {
    if (!registry_) return;
    game::Applying applying;
    had_.clear();
    over_ = for_good;
    // Whoever goes by himself has said everything before his goodbye, and it counts.
    if (for_good && !parting_) go_by_his_last_word();
    // Who leaves a level as one does leaves there what he had on him.
    if (for_good && (!parting_ || port_.belongings_stay_with_their_owner())) take_what_is_mine(part_with_what_is_outdated());
    // Without this feature the stores are the host's alone, and the others play on. A guest has none of their goods from now on.
    if (!for_good) sells_ = 0, self_ == rep::kHost ? take_goods_back() : give_all_goods_back();
    for (const auto& item : items_)
        if (!for_good && item->live && certain(*item)) had_.push_back({item->id, item->entity->epoch});
    // Everybody goes on alone where he stands. What the scene itself has placed stands in his own as well. And what the others
    // have brought into the host's world stays there; but in the hub it has come out of their stashes, and is theirs.
    const bool everything = self_ == rep::kHost && !port_.belongings_stay_with_their_owner();
    for (const auto& item : items_) {
        if (item->up || !for_good) continue;
        if (item->place.unpaid && self_ == rep::kHost && !COOP_MUT("goods_stay_with_him_who_had_them")) {
            // They are out of the host's own save, whoever had them in his hand.
            item->stays = true;
            if (!item->live) stay_here(*item, true);
            continue;
        }
        bool placed = !COOP_MUT("the_scene_goes_with_the_host");
        each_member(*item, [&](Item& m) { placed &= m.info.key != 0; });
        if (!placed && (!everything || COOP_MUT("friends_take_it_along"))) continue;
        each_member(*item, [](Item& m) { m.stays = true; });
        if (!item->live) stay_here(*item, everything);
    }
    // What was joined to something a moment ago is not in the content of that yet.
    for (const auto& item : items_)
        if (everything && item->stays && item->up && !item->live) {
            unlink(*item);
            stay_here(*item, true);
        }
    leave_behind(for_good);
    if (for_good && parting_) take_his_own_along();
    for (const auto& [thing, hands] : std::exchange(along_, {}))
        if (for_good) come_along(thing, hands);
    if (COOP_MUT("nobody_looks_after_the_end")) with_him_.clear();
    alone_since_ = now_;
    nobody_brings_anything();
    while (!reals_.empty()) remove_real(reals_.back().get());
    std::vector<Thing> over;
    for (const auto& [thing, k] : known_)
        if (k.leftover) over.push_back(thing);
    for (Thing t : over) remove_thing(t);
    if (!COOP_MUT("alone_nobody_meets_them"))
        for (auto& [thing, k] : known_) let_pass(k, Known::Meets::New);
    registry_ = nullptr;
    self_ = rep::kNoPeer;
    stands_ = over_ = last_word_ = false;
    std::vector<First> firsts = std::move(firsts_);
    firsts_.clear();
    for (First& f : firsts) f.then(false);
}

/// Whoever plays on alone has it from now on, also when a friend has it on him: of that there is a hidden object here, or none.
/// `make`: then there is no later frame to make one.
void Core::stay_here(Item& l, bool make) {
    find_a_place(l);
    const auto stands = [&] { return l.placed && fits(l) && whole(*l.real); };
    if (make && !stands() && !COOP_MUT("only_what_is_here_stays")) {
        // My hand can have closed around what stands here in this very frame.
        Lists::Use group(lists_);
        each_member(l, [&](Item& m) {
            const Thing t = stand_of(m.id).thing;
            if (!t || COOP_MUT("the_old_one_stays_in_my_hand")) return;
            port_.take_away(t);
            // Or clipped a magazine of his to it. That does not go with the old one.
            group->clear();
            group_of(t, *group);
            for (Thing own : *group)
                if (const Known* k = known(own); k && !k->real && !COOP_MUT("his_own_goes_with_it")) port_.separate(own);
        });
        make_at_once(l);
    }
    if (!stands()) return;
    // The next one can be ready already while the one before is still seen, and my hand has closed around that.
    each_member(l, [&](Item& m) {
        if (m.shown_by && m.shown_by != l.real && !COOP_MUT("the_old_one_stays_in_my_hand")) port_.take_away(thing_of(*m.shown_by, m.id));
    });
    take_over(l, {}, true);
}

/// A world ends, or the session without my having asked for it. What is still on its way to the host is void then, and nobody knows of it but me. So all go by
/// what he has said last: that is the same on every machine, and each thing has one of them who takes it along. When it is the connection that has broken he can have heard more of me than I know
/// of, and then it is there twice.
void Core::go_by_his_last_word() {
    if (COOP_MUT("he_believes_what_he_has_done")) return;
    last_word_ = true;
    for (const auto& item : items_) read_place(*item);
}

/// Others have had it while I have heard nothing, and I hear of all that together with the end. My object is what I had, and not what I have got: a friend can have put
/// something of his into my bag, or taken something out.
std::vector<EntityId> Core::part_with_what_is_outdated() {
    std::vector<EntityId> outdated, on_me;
    for (const auto& item : items_) {
        if (item->up || COOP_MUT("he_goes_with_what_he_had")) continue;
        bool lost = false;
        each_member(*item, [&](Item& m) { lost |= std::exchange(m.lost, false) && m.live; });
        if (lost && item->live && certain(*item)) outdated.push_back(item->id);
    }
    for (EntityId id : outdated) {
        Item& l = *find(id);
        Lists::Use group(lists_);
        group_of(l.live, *group);
        l.hands = hands_with(*group);
        if (carried_by_me(l.live)) on_me.push_back(id);
        lose(l);
    }
    return on_me;
}

/// Mine, but it does not stand here as mine: I have given it away, and nobody has heard of that, or somebody has given it to me, and my hand has not got it yet.
/// Also what I have taken off something of mine before, and by his last word it is still a part of that. What lies in a level that is over stays there; when it is the session that is over I
/// go on in this scene, and there it lies.
void Core::take_what_is_mine(const std::vector<EntityId>& was_on_me) {
    if (COOP_MUT("gifts_are_lost_on_the_way")) return;
    std::vector<std::pair<EntityId, u8>> all;
    std::vector<EntityId> lying, in_a_bag;
    for (const auto& item : items_) {
        const Item& l = *item;
        if ((l.up && (!leader(l).live || COOP_MUT("what_was_a_part_is_lost"))) || l.live || l.orphan || !certain(l)) continue;
        u8 hands = l.hands;
        for (int h = 0; h < 2; h++)
            if (reach_[h].item == l.id) hands |= u8(1 << h);
        // Somebody has put it into my bag, and it is not made here yet. There it goes along, or stays.
        if (Thing mine = 0; l.into.bag != rep::kNoEntity && !COOP_MUT("it_is_lost_on_its_way_into_the_bag") && (bag_for(l, mine), mine)) {
            in_a_bag.push_back(l.id);
            continue;
        }
        const bool on_me = hands || contains(was_on_me, l.id) || (l.place.who == self_ && ((l.place.kind == Place::Kind::Hand && l.place.hands) || l.place.kind == Place::Kind::Slot));
        if (on_me || port_.belongings_stay_with_their_owner()) all.push_back({l.id, hands});
        else if (over_ && !COOP_MUT("what_lies_there_is_gone")) lying.push_back(l.id);
    }
    for (EntityId id : in_a_bag) {
        Item& l = *find(id);
        Thing mine = 0;
        bag_for(l, mine);
        const Into into = std::exchange(l.into, {});
        const std::vector<Thing> made = make_mine(l);
        if (l.live && mine && port_.put_in(mine, l.live, into)) continue;
        for (Thing t : made) along_.push_back({t, u8(0)});
    }
    for (const auto& [id, hands] : all) take_along(*find(id), hands);
    for (EntityId id : lying) make_mine(*find(id));
}

/// There is no later frame in which it could be made. What of it was not here until now.
std::vector<Thing> Core::make_mine(Item& l) {
    std::vector<Item*> whole;
    std::vector<Thing> made;
    each_member(l, [&](Item& m) { whole.push_back(&m); });
    for (Item* m : whole) {
        m->stays = true;
        if (m->live) continue;  // it has come along with the one before
        if (m->up) unlink(*m);
        stay_here(*m, true);
        if (m->live) made.push_back(m->live);
        else COOP_WARN("items: %u is my player's and cannot be made", m->id);
    }
    return made;
}

/// Whether there is a hand for it is known when all that is not his has gone out of his hands.
void Core::take_along(Item& l, u8 hands) {
    for (Thing t : make_mine(l)) along_.push_back({t, hands});
}

/// The scene goes, and this has to be on my player, or it stays there. `hands`: those that wait for it, or had it until a moment ago; they get it if he still
/// keeps them closed. In the hub the game collects what lies about.
void Core::come_along(Thing t, u8 hands) {
    if (const Known* k = known(t); !k || k->leftover || gone_already(t)) return;
    const bool hub = port_.belongings_stay_with_their_owner();
    const auto into = [&](int h) {
        Lists::Use held(lists_);
        port_.held(Hand(h), *held);
        return held->empty() && port_.put_in_hand(Hand(h), t);
    };
    bool has = carried_by_me(t);
    if (has) hands = 0;
    for (int h = 0; h < 2; h++)
        if (hands >> h & 1 && port_.grasping(Hand(h)) && !COOP_MUT("closed_hands_wait_in_vain")) has |= into(h);
    if (hub) return;
    if (!has && !COOP_MUT("he_has_only_two_hands")) has = port_.put_on_him(t);
    for (int h = 0; h < 2 && !has; h++) has = into(h);
    if (has) with_him_.push_back(t);
    else COOP_WARN("items: thing %u is my player's, he has no room for it, and it stays in a scene that is over", t);
}

/// An open hand lets go of it after a moment, or he has just opened it himself, and the game asks what he has only when the next scene is nearly loaded.
/// Where he has put it away himself it stays. Without a session he goes on in this scene as soon as he sees it, but for a run: that is over for him too, and the grinder comes at once.
void Core::keep_it_with_him() {
    if (!registry_ && !black_ && now_ - alone_since_ > tune_.goes_home && !COOP_MUT("he_never_gets_rid_of_it")) with_him_.clear();
    for (size_t i = with_him_.size(); i-- > 0;) {
        const Thing t = with_him_[i];
        if (carried_by_me(t) || COOP_MUT("open_hands_lose_it")) continue;
        with_him_.erase(with_him_.begin() + std::ptrdiff_t(i));
        if (port_.where(t).in == Spot::In::Open || COOP_MUT("he_gets_it_back_out_of_his_stash")) come_along(t, 0);
    }
}

/// In the game something that stays can be one with something that goes: my player has just clipped a magazine of his to one of a friend's, and nobody has heard of it.
void Core::take_apart(std::vector<Thing>& stay) {
    if (COOP_MUT("what_is_joined_stays_joined")) return;
    Lists::Use group(lists_), held(lists_);
    std::vector<Thing> stays, goes;
    const auto look = [&](Thing any) {
        stays.clear(), goes.clear(), group->clear();
        group_of(any, *group);
        for (Thing t : *group)
            if (contains(stay, t)) stays.push_back(t);
            else if (const Known* k = known(t); k && !k->leftover) goes.push_back(t);
        return !stays.empty() && !goes.empty();
    };
    for (Thing any : std::vector<Thing>(stay)) {
        if (!contains(stay, any) || !look(any)) continue;
        // On a stack in a bag, his own or a friend's. Only that one comes out, and the others lie in there as before: his own go with the bag, and a friend's shell never goes with him.
        const Spot spot = port_.where(any);
        // In the stash nobody has said since when. What is no item because only his game has it he can have clipped to it a moment ago.
        const auto lay_there = [&](Thing t) { const Known* k = known(t); return !k->item && !k->new_in(spot.inside) && (spot.inside || !only_here(t) || COOP_MUT("his_own_has_always_lain_there")); };
        if (spot.in == Spot::In::Private && std::all_of(goes.begin(), goes.end(), lay_there) && !COOP_MUT("his_own_comes_out_from_under_it")) {
            take_off(std::vector<Thing>(stays));
            continue;
        }
        u8 hands = 0;
        for (int h = 0; h < 2; h++) {
            held->clear();
            port_.held(Hand(h), *held);
            if (std::any_of(held->begin(), held->end(), [&](Thing t) { return contains(*group, t); })) hands |= u8(1 << h);
        }
        // Not the one that leads the others: with that they would come out of his hand.
        const bool his_come_off = contains(stays, group->front());
        for (Thing t : std::vector<Thing>(his_come_off ? goes : stays)) {
            if (his_come_off) along_.push_back({t, hands});
            port_.separate(t);
        }
        // The game does not let go of it. Then better twice than not at all.
        if (look(any)) std::erase_if(stay, [&](Thing t) { return contains(stays, t); });
    }
}

/// By the last word of the registry it is mine. A claim that has not been answered counts for nothing, unless it was mine
/// before: then nobody else has got it.
bool Core::certain(const Item& item) const {
    if (item.stays) return true;
    if (!owned(item)) return false;
    // What nobody has paid for is the host's when it ends. If I have, and the host does not know it yet, my money is gone all the same, and nobody else can have got it.
    if (item.place.unpaid && !COOP_MUT("he_takes_goods_along"))
        return item.live && (self_ == rep::kHost || (item.entity->told_owner() == self_ && paid_here(item) && !COOP_MUT("paid_things_go_back")));
    if (last_word_ || !item.entity->claiming) return true;
    for (const Claim& c : claims_)
        for (const Claim::Taken& t : c.taken)
            if (t.leader == item.id || (contains(c.ids, item.id) && t.leader == leader(item).id)) return t.mine;
    return false;
}

/// What is not certainly mine stays where it is when my player goes: somebody else can have it too.
void Core::leave_behind(bool alone) {
    game::Applying applying;
    lose_what_it_is_caught_on();
    std::vector<Thing> stay;
    // What has come out of something that I have not got. That can have ended, too, and I hear of it together with the end of the world. Or somebody else has had it in between: then it
    // is not the object any more that this came out of, and he can have it.
    for (const Claim& c : claims_)
        for (const Claim::Birth& b : c.births)
            if (const Item* i = find(b.source); i ? !certain(*i) || (c.lost && i->live != b.out_of && !COOP_MUT("nobody_was_at_it_meanwhile")) : !COOP_MUT("out_of_what_is_gone_it_is_mine"))
                stay.push_back(b.thing);
    for (const auto& item : items_)
        if (item->live && !certain(*item)) stay.push_back(item->live);
    for (auto& [thing, k] : known_) {
        if (own_copy(k)) {
            // Of a level that my player has not been in with the others. If he goes on in it alone it is an ordinary one.
            if (!alone || COOP_MUT("his_own_level_vanishes")) stay.push_back(thing);
            continue;
        }
        if (k.real || k.untold() || (COOP_MUT("what_he_clips_to_his_own_is_his") ? only_here(thing) : his_alone(thing))) continue;
        // Taken out of a bag that is not mine, or put into one: for everybody else that has not happened.
        const auto foreign = [&](const Item* bag) { return !bag || !certain(leader(*bag)); };
        const auto stays_here = [&](Thing bag) {
            for (int depth = 0; bag && depth < 8; depth++) {
                const Known* b = known(bag);
                if (!b) break;
                // Also in one that this machine has made for the level by itself: that is nobody's.
                if (own_copy(*b) && !COOP_MUT("own_copies_swallow")) return !alone;
                // What is not made here as mine by now goes away with the rest, whoever it belongs to.
                if (b->real) return true;
                if (b->item || b->real) return foreign(item_of(*b));
                bag = port_.where(bag).inside;
            }
            return false;
        };
        // The bag that I go with is another object than the one that it has come out of, made as it was written down: that has it in it.
        const auto in_there_still = [&](const Item* bag) { return bag && bag->live && bag->live != k.out_from; };
        const Spot spot = port_.where(thing);
        // The host can go on in the frame in which it has come out: then I have not looked since.
        const bool slipped = k.inside && k.inside != spot.inside && !k.item && !COOP_MUT("the_last_moment_is_not_seen");
        const Item* bag = k.out_from ? find(k.out_of) : nullptr;
        if (k.out_from ? foreign(bag) || in_there_still(bag) : slipped && stays_here(k.inside)) {
            stay.push_back(thing);
            continue;
        }
        if (spot.in == Spot::In::Private && k.new_in(spot.inside) && stays_here(spot.inside) && (!k.item || certain(*k.item))) {
            // A stack of rounds comes out as a whole, and then each of them is for itself.
            Lists::Use group(lists_);
            group_of(thing, *group);
            // But for those that have always been in there, and that he has put his own on.
            if (!COOP_MUT("he_takes_them_all_along")) std::erase_if(*group, [&](Thing t) { const Known* one = known(t); return one && t != thing && !one->new_in(spot.inside); });
            take_off(std::vector<Thing>(*group));
            for (Thing t : *group) {
                if (Known* one = known(t)) one->inside = 0;
                if (!COOP_MUT("out_of_the_bag_it_falls") && (t == thing || !COOP_MUT("one_of_a_stack_is_enough"))) along_.push_back({t, u8(0)});
            }
        }
    }
    take_apart(stay);
    for (Thing t : leave_it_here(stay)) along_.push_back({t, u8(0)});
    for (Thing t : stay) {
        Known* k = known(t);
        if (!k || COOP_MUT("carries_what_is_not_his")) continue;
        k->leftover = true;
        let_pass(*k, Known::Meets::New);
        port_.take_away(t);
        // A knife of my player's that is in it goes with him, and must not hang on something that stays.
        if (!COOP_MUT("his_knife_stays_in_what_stays")) port_.comes_off_the_blades(t);
        port_.put_on_rails(t);
    }
    for (int h = 0; h < 2; h++) stop_reaching(h, std::none_of(along_.begin(), along_.end(), [&](const auto& a) { return a.second >> h & 1; }));
    forget_entities();
    // What is in a bag that stays, stays.
    for (auto& [thing, k] : known_) {
        Thing at = thing;
        for (int depth = 0; !k.leftover && depth < 8 && !COOP_MUT("bags_are_emptied_later"); depth++) {
            const Spot spot = port_.where(at);
            const Known* bag = spot.in == Spot::In::Private ? known(spot.inside) : nullptr;
            if (!bag) break;
            k.leftover = bag->leftover;
            at = spot.inside;
        }
    }
}

void Core::forget_entities() {
    for (int h = 0; h < 2; h++) {
        reach_[h] = {};
        in_hand_[h] = {};
    }
    for (const Job& j : jobs_) port_.cancel_build(j.id);
    for (const auto& r : reals_) r->of = nullptr;
    for (const auto& item : items_) {
        if (item->handle) port_.no_handle(item->id);
        item->entity->user = nullptr;
    }
    for (auto& [thing, k] : known_) {
        k.item = nullptr;
        k.waits = 0;
        k.out_of = rep::kNoEntity;
        k.out_from = 0;
        k.wish = 0;
        k.laid = rep::kNoEntity;
        k.entering = 0;
        k.pending = false;
        k.leftover |= k.real != nullptr;
    }
    jobs_.clear();
    by_id_.clear();
    items_.clear();
    rootless_.clear();
    claims_.clear();
    asked_.clear();
    gifts_.clear();
    wishes_.clear();
    pulls_.clear();
    laid_.clear();
    remains_.clear();
    for (HadIt& h : had_it_) h = {};
    if (COOP_MUT("what_is_caught_is_forgotten")) caught_.clear();
    at_enemy_.clear();
}

void Core::world_opened() {
    game::Applying applying;
    note_what_they_bring();
    if (stands_) {
        go_by_his_last_word();
        take_what_is_mine(part_with_what_is_outdated());
    }
    leave_behind(false);
    for (const auto& [thing, hands] : std::exchange(along_, {})) come_along(thing, hands);
    stands_ = last_word_ = false;
    waiting_ = true;
}

void Core::scene_built() {
    stands_ = true;
    clearing_ = 0;
    with_him_.clear();
}

void Core::scene_leaving() {
    forget_entities();
    stands_ = false;
    own_scene_ = false;
    waiting_ = true;
    for (Brought& b : brought_) b.real = nullptr, b.job = 0;
    reals_.clear();
    known_.clear();
    held_[0].clear();
    held_[1].clear();
    slots_.clear();
    with_him_.clear();
    caught_.clear();
    std::vector<First> firsts = std::move(firsts_);
    firsts_.clear();
    for (First& f : firsts) f.then(false);
}

// ---- things

Core::Known* Core::known(Thing t) {
    const auto it = known_.find(t);
    return it == known_.end() ? nullptr : &it->second;
}
const Core::Known* Core::known(Thing t) const {
    const auto it = known_.find(t);
    return it == known_.end() ? nullptr : &it->second;
}

/// What it is joined to, and itself, whatever the game says: whoever goes through all the groups takes that for granted, and would never come to an end.
void Core::group_of(Thing any, std::vector<Thing>& out) {
    out.clear();
    port_.group(any, out);
    if (out.empty() || contains(out, any)) return;
    if (troubles_.strange_groups++ == 0)
        COOP_ERROR("items: the game joins thing %u (item %u) to thing %u (item %u), which does not have it: it counts as alone", any, entity_of(any), out.front(), entity_of(out.front()));
    if (!COOP_MUT("the_game_is_always_right")) out.assign(1, any);
}

Core::Known& Core::learn(Thing thing, u16 def, Origin origin, u64 key) {
    Known& k = known_[thing];
    k.thing = thing;
    k.def = def;
    k.origin = origin;
    k.key = key;
    return k;
}

void Core::forget_thing(Thing t) {
    at_enemy_.erase(t);
    known_.erase(t);
}

void Core::remove_thing(Thing t) {
    if (!t) return;
    // My player can have put something into it that has nothing to do with it.
    Lists::Use bag(lists_), slipped(lists_);
    bag->push_back(t);
    find_what_slipped_out(t, *slipped);  // before his own things are taken out as well
    take_out_new(*bag);
    leave_it_here(*bag);
    port_.destroy(t);
    forget_thing(t);
    for (Thing s : *slipped) {
        port_.take_away(s);
        remove_thing(s);
    }
}

/// What has left this bag since I looked into it last, which is not done in every frame. I have not asked anybody for it, so
/// for everybody else it is still in there: with the bag it goes.
void Core::find_what_slipped_out(Thing bag, std::vector<Thing>& out) {
    for (const auto& [thing, k] : known_)
        if (k.inside == bag && !k.item && !k.real && !k.out_from && port_.where(thing).inside != bag && !k.untold() && !his_alone(thing)) out.push_back(thing);
}

void Core::remove_real(Real* real) {
    for (const Real::Member& m : real->members) {
        if (Item* item = m.shows ? find(m.item) : nullptr; item && item->shown_by == real) item->shown_by = nullptr;
        remove_thing(m.thing);
    }
    if (real->of) real->of->real = nullptr;
    reals_.erase(std::find_if(reals_.begin(), reals_.end(), [&](const auto& r) { return r.get() == real; }));
}

// ---- entities

Core::Item* Core::find(EntityId id) const {
    const auto it = by_id_.find(id);
    return it == by_id_.end() ? nullptr : it->second;
}

Core::Item* Core::item_of(const Known& k) const {
    if (k.item) return k.item;
    if (k.real)
        for (const Real::Member& m : k.real->members)
            if (m.thing == k.thing) return find(m.item);
    return nullptr;
}

Core::Item& Core::leader(Item& item) {
    Item* at = &item;
    for (int hops = 0; at->up && hops < 8; hops++) at = at->up;
    return *at;
}

void Core::link(Item& item) {
    if (item.place.kind != Place::Kind::Part) return;
    Item* up = item.place.of == item.id ? nullptr : find(item.place.of);
    item.up = up;
    (up ? up->parts : rootless_).push_back(&item);
    // It was in his hand a moment ago. The handle would stay there in the air, and take every hand that closes near it.
    if (up && !COOP_MUT("parts_keep_their_handles")) set_handle(item, false);
}

void Core::unlink(Item& item) {
    if (item.up) {
        look_again(*item.up);
        drop_from(item.up->parts, &item);
        item.up = nullptr;
    }
    drop_from(rootless_, &item);
}

void Core::look_again(Item& item) {
    item.dirty = true;
    item.still = false;
    Item& l = leader(item);
    l.dirty = true;
    l.still = false;
}

Core::Item& Core::add(rep::Entity& e) {
    items_.push_back(std::make_unique<Item>());
    Item& item = *items_.back();
    item.entity = &e;
    item.id = e.id;
    item.next_look = now_ + tune_.look * double(e.id % 32) / 32;  // not all in the same frame
    if (!read(e.info(), item.info)) troubles_.malformed++;
    e.user = &item;
    item.heard_at = now_;
    by_id_[item.id] = &item;
    read_place(item);
    read_content(item);
    read_cut(item);
    for (size_t i = 0; i < rootless_.size();) {
        Item* p = rootless_[i];
        if (p->place.of != item.id || p == &item) {
            i++;
            continue;
        }
        rootless_.erase(rootless_.begin() + std::ptrdiff_t(i));
        p->up = &item;
        item.parts.push_back(p);
    }
    return item;
}

/// The entity has ended. What stood for it here goes with it.
void Core::remove(Item& item) {
    show_nothing(item);
    if (item.hand != rep::kNoPeer) had_it_[std::exchange(next_had_it_, (next_had_it_ + 1) % int(std::size(had_it_)))] = {item.id, item.hand, now_};
    if (item.handle) port_.no_handle(item.id);
    if (item.job) forget_job(item.job, true);
    if (item.real) item.real->of = nullptr, item.real->led = false;
    if (item.live)
        if (Known* k = known(item.live)) k->item = nullptr;
    unlink(item);
    for (Item* p : item.parts) {
        p->up = nullptr;
        rootless_.push_back(p);
        look_again(*p);
    }
    if (item.entity) item.entity->user = nullptr;
    by_id_.erase(item.id);
    some_ended_ = true;
    items_.erase(std::find_if(items_.begin(), items_.end(), [&](const auto& i) { return i.get() == &item; }));
    sweep();
}

void Core::read_place(Item& item) {
    Place now;
    const Bytes bytes = last_word_ ? item.entity->told_state(kPlaceField) : item.entity->state(kPlaceField);
    if (!bytes.empty() && !read(bytes, now)) troubles_.malformed++;
    const bool lies = now.kind == Place::Kind::Free || (now.kind == Place::Kind::Hand && now.hands == 0);
    if (!lies) item.untouched = false;
    else if (item.place.kind == Place::Kind::Nowhere || item.place.unpaid) item.untouched = true, item.stood_known = false;
    const bool relink = item.place.kind == Place::Kind::Part ? now.kind != Place::Kind::Part || now.of != item.place.of : now.kind == Place::Kind::Part;
    if (relink) unlink(item);
    if (now.open && !item.place.open && item.place.kind != Place::Kind::Nowhere) item.opened_at = now_;
    if (!now.open && item.place.open) item.shut_at = now_;
    item.place = now;
    if (now.kind == Place::Kind::Hand && now.hands != 0 && !COOP_MUT("nobody_knows_who_has_had_it")) item.hand = now.who;
    if (item.entity->owner == self_ || said(item)) item.on_its_way = false;
    if (relink) link(item);
}

void Core::read_content(Item& item) {
    Content c;
    const Bytes bytes = item.entity->state(kContentField);
    if (!bytes.empty() && !read(bytes, item.id, c)) {
        troubles_.malformed++;
        c = {};
    }
    // Another thing than the one that could not be built or did not stay as it was made.
    if (c.identity != item.identity && !COOP_MUT("old_pauses_count")) item.breaks = item.failures = 0, item.next_build = 0;
    item.identity = c.identity;
    item.members = std::move(c.members);
}

bool Core::in_a_stranger(Motion::Space space, EntityId of) {
    return space == Motion::Space::Person && (of == rep::kNoEntity || port_.a_stranger(of)) && !COOP_MUT("his_knife_hangs_in_the_air");
}

/// `fresh`: whatever was heard of it before is of no use any more.
void Core::read_motion(Item& item, bool fresh) {
    if (fresh) item.track.clear();
    const Bytes bytes = item.entity->stream(kPoseField);
    if (bytes.empty()) return;
    Motion m;
    if (!read(bytes, m)) {
        troubles_.malformed++;
        return;
    }
    const bool stranger = in_a_stranger(m.space, m.of);
    if (m.space != item.space || m.of != item.space_of || m.part != item.space_part || stranger != item.in_a_stranger) {
        item.track.clear();
        item.space = m.space;
        item.space_of = m.of;
        item.space_part = m.part;
        item.in_a_stranger = stranger;
        item.jumped = true;
    }
    if (m.space != Motion::Space::None) {
        const Place& place = leader(item).place;
        const double interval = place.kind == Place::Kind::EnemyHand ? port_.sample_interval(place.of) : rep::kNetworkTick;
        item.track.push(item.entity->stream_time(kPoseField), stranger && !COOP_MUT("nobody_says_where_it_sticks") ? m.at : m.pose, m.cut, interval);
    }
    item.still = false;
    leader(item).still = false;
    if (!item.up && (m.space == Motion::Space::Thing || m.space == Motion::Space::Person) && m.of != rep::kNoEntity) led_by_a_hand(item, m.of);
}

/// The hand that holds it is seen where he is, and he who is far away is seen seldom.
void Core::led_by_a_hand(const Item& l, EntityId enemy) {
    if (self_ == rep::kHost && l.place.kind == Place::Kind::Hand && l.place.hands && !COOP_MUT("a_far_hand_waits_for_him")) port_.led_by_a_blade(enemy);
}

void Core::spawned(rep::Entity& e) {
    // One that is known already: our own despawn was refused, because somebody else had got it before.
    Item& item = e.user ? *static_cast<Item*>(e.user) : add(e);
    read_motion(item, true);
    look_again(item);
}

void Core::despawned(rep::Entity& e) {
    Item* item = static_cast<Item*>(e.user);
    if (!item) return;
    game::Applying applying;
    if (const Thing t = item->live) {
        // The host has taken his goods back in the moment in which I have paid for this: then it is an ordinary thing, of which nobody knows yet.
        const bool paid = e.told_owner() == self_ && told_unpaid(e) && paid_here(*item) && !COOP_MUT("paid_things_vanish_with_their_entity");
        item->live = 0;
        if (e.confirmed && !paid) {
            // He can have put it on some of his own in his bag. Those stay in there.
            COOP_MUT("his_own_go_with_what_has_ended") ? port_.take_away(t) : take_off({t});
            remove_thing(t);
        } else if (Known* k = known(t); k && paid) {
            k->item = nullptr;
            k->next_look = 0;
        } else if (k) {
            // The host does not want to hear of it, for a reason that will pass. It is mine all the same.
            k->item = nullptr;
            k->not_before = now_ + 1;
        }
    }
    if (item->placed && (item->ghost_shown || item->shown_by)) has_passed(item->info.def, item->shown);
    if (now_ - item->end_announced <= tune_.end_announced && !is_used_up(*item) && !COOP_MUT("vanishes_at_its_end")) leave_remains(*item);
    remove(*item);
}

/// The entity has ended, but what is seen of it is needed for a moment longer.
void Core::leave_remains(Item& item) {
    Remains r{item.id, nullptr, 0, item.shown, now_ + tune_.remains};
    if (item.ghost_shown) {
        r.ghost = std::move(item.ghost);
        item.ghost_shown = false;
    } else if (item.shown_by) {
        for (const Real::Member& m : item.shown_by->members)
            if (m.item == item.id) r.thing = m.thing;
        item.shown_by = nullptr;  // it still shows it, so it stays
    } else {
        return;
    }
    remains_.push_back(std::move(r));
}

void Core::clear_away(Remains r) {
    if (r.ghost) r.ghost->show(false);
    const Known* k = known(r.thing);
    if (!k || !k->real) return;
    Real& real = *k->real;
    for (Real::Member& m : real.members)
        if (m.thing == r.thing) m.shows = false;
    refresh(real);
    sweep();
}

/// Of this entity; kNoEntity: all that have been there long enough.
void Core::clear_remains(EntityId id) {
    for (size_t i = 0; i < remains_.size();) {
        if (id != rep::kNoEntity ? remains_[i].id != id : now_ < remains_[i].until) {
            i++;
            continue;
        }
        Remains r = std::move(remains_[i]);
        remains_.erase(remains_.begin() + std::ptrdiff_t(i));
        clear_away(std::move(r));
    }
}

void Core::owner_changed(rep::Entity& e, PeerId before, Bytes args) {
    Item* item = static_cast<Item*>(e.user);
    if (!item) return;
    read_place(*item);
    read_content(*item);
    read_cut(*item);
    item->jumped = true;
    item->given_at = -1e9;
    // What I had asked for is void, and nobody has heard what I have done with it. Also when it has come to me by a gift, or is mine
    // again.
    for (Claim& c : claims_)
        if (contains(c.ids, e.id) && !COOP_MUT("back_again_is_won") && !(e.owner == self_ && COOP_MUT("a_gift_is_an_answer"))) c.lost = true;
    if (e.owner == self_) {
        item->used_up = -kNever;  // whoever has said so did not have it
        // A gift says for which hand it is. Without that its owner has left the session. What has just been given to him, or what he has just gripped, he leaves behind when he has not heard
        // that it is his.
        item->orphan = self_ == rep::kHost && before != self_ && args.empty() && (!leader(*item).place.unpaid || COOP_MUT("a_leaver_takes_the_goods")) && (registry_->seen_by(before) >= leader(*item).since || COOP_MUT("leaver_takes_what_he_never_had")) &&
                       port_.belongings_stay_with_their_owner();
        find_a_place(*item);
        item->track.clear();
        HandArgs gift;
        const bool given = before != self_ && read(args, gift);
        item->hands = given && gift.hand < HandArgs::kNone ? u8(1 << gift.hand) : 0;
        see_where_it_goes(*item, given && gift.hand == HandArgs::kInto ? gift.into : Into{});
        item->granted = item->hands ? gift.number : u8(0);
        // My player can have asked for it before it was an item.
        if (item->hands && !item->up && reach_[gift.hand].item == rep::kNoEntity &&
            (port_.grasping(Hand(gift.hand)) || COOP_MUT("gifts_into_open_hands")))
            reach_[gift.hand] = {item->id, now_, rep::kNoPeer, false, 0};
    } else {
        item->hands = 0;
        item->lender = rep::kNoPeer;
        item->lost = !COOP_MUT("nobody_else_has_had_it");  // it can be mine again before I look
        if (before != e.owner || COOP_MUT("he_does_not_know_his_own_things")) item->since = e.epoch;  // he can ask for what is his already
        // It falls past my own hand, which has just let go of it, before he can say that it is in his.
        if (before == self_ && !COOP_MUT("my_open_hand_takes_it_back")) item->claim_again = now_ + tune_.after_loss;
        read_motion(*item, true);
    }
    // Also when it is mine: it can go on to somebody else before it is made here, and what has come together with it is not said again.
    if (item->ghost && (e.owner != self_ || !COOP_MUT("he_does_not_see_what_went_through_his_hands"))) item->ghost->read();
    look_again(*item);
}

void Core::state_changed(rep::Entity& e, rep::FieldId field) {
    Item* item = static_cast<Item*>(e.user);
    if (!item) return;
    if (field == kPlaceField) {
        read_place(*item);
        item->jumped = true;
        item->given_at = -1e9;
    } else if (field == kContentField) {
        read_content(*item);
        if (item->ghost) item->ghost->state_changed(field);
    } else if (field == game::item_state::kCut) {
        read_cut(*item);
    } else {
        if (item->ghost) item->ghost->state_changed(field);
        return;
    }
    look_again(*item);
}

void Core::streamed(rep::Entity& e, rep::FieldId field) {
    Item* item = static_cast<Item*>(e.user);
    if (!item) return;
    if (field == kPoseField) read_motion(*item, false);
    else if (item->ghost && field != game::item_stream::kWish) item->ghost->streamed(field);
}

void Core::refused(std::span<rep::Entity* const> entities) {
    for (rep::Entity* e : entities) {
        Item* item = static_cast<Item*>(e->user);
        if (!item) continue;
        read_place(*item);
        read_content(*item);
        read_cut(*item);
        read_motion(*item, true);
        if (item->ghost) item->ghost->read();
        if (item->look) item->look->restart();
        look_again(*item);
    }
}

void Core::resynced() {
    // This feature is back. The others have had these as mine all the time, and what stands here for them is announced as new. What has
    // come to me since then, by a claim that was under way or because its owner has left, is not here yet and is made.
    int anew = 0;
    for (const auto& [id, epoch] : std::exchange(had_, {})) {
        const rep::Entity* e = registry_->find(id);
        if (e && e->owner == self_ && e->epoch == epoch && !e->user && !COOP_MUT("everything_comes_back_twice")) anew += registry_->despawn(id);
    }
    if (anew > 0) COOP_INFO("items: back in the session, %d things are announced anew", anew);

    std::vector<Item*> ended;
    for (const auto& item : items_) {
        rep::Entity* e = registry_->find(item->id);
        item->entity = e && e->user == item.get() ? e : nullptr;
        if (!item->entity) ended.push_back(item.get());
    }
    game::Applying applying;
    for (Item* item : ended) {
        // If it is mine it is announced anew.
        if (Known* k = known(item->live)) k->item = nullptr;
        item->live = 0;
        remove(*item);
    }
    registry_->each(game::kItem, [&](rep::Entity& e) {
        rep::Entity* one = &e;
        if (e.user) refused({&one, 1});
        else spawned(e);
    });
}

void Core::peer_left(PeerId peer) {
    asked_.erase(std::remove_if(asked_.begin(), asked_.end(), [&](const Asked& a) { return a.who == peer; }), asked_.end());
    std::erase_if(pulls_, [&](const Pull& p) { return p.who == peer; });
}

void Core::event(rep::Entity* about, rep::EventKind kind, Bytes bytes, PeerId from, double at) {
    if (kind == game::kOutOfBag) {
        if (NoArgs no; read(bytes, no)) {
            game::Applying applying;
            for (size_t i = 0; i < wishes_.size(); i++)
                if (wishes_[i].number == no.number && (!about || wishes_[i].bag == about->id)) {
                    Wish w = std::move(wishes_[i]);
                    wishes_.erase(wishes_.begin() + std::ptrdiff_t(i));
                    return give_up(std::move(w));
                }
            return;
        }
        // It can have come to belong to him while he was asking: then it goes to himself.
        if (OutArgs what; about && about->user && from != self_ && read(bytes, what)) pulls_.push_back({about->id, from, what, at});
        return;
    }
    if (kind == game::kClearItems) {
        ClearArgs args;
        if (!read(bytes, args)) return;
        if (self_ == rep::kHost) return clear(args.what);
        // He has done it. What my player has locked and left outside is only a picture there, and what he has just let go of can be. Alone that goes, too.
        if (from != rep::kHost || !in_world() || !stands_ || COOP_MUT("guests_keep_what_they_left_outside")) return;
        only_mine_ = true;
        port_.clear(args.what);
        only_mine_ = false;
        return;
    }
    HandArgs args;
    if (kind != game::kAsk || !about || !about->user || !read(bytes, args)) return;
    if (args.hand >= HandArgs::kNone) return;
    // Both hands ask, or he has pressed twice, and the second question goes to whom it belongs by then: that is he himself.
    if (from == self_ && !COOP_MUT("he_answers_himself")) return;
    asked_.push_back({about->id, from, args.hand, now_});
}

// ---- claims

/// The host's rule. What somebody has in his hand is asked for, not claimed.
bool Core::approve(PeerId who, std::span<rep::Entity* const> entities, Bytes bytes) {
    if (COOP_MUT("approves_everything")) return true;
    ClaimArgs args;
    if (!read(bytes, args)) return false;
    for (rep::Entity* e : entities) {
        Item* item = static_cast<Item*>(e->user);
        if (!item) return false;
        Item& l = leader(*item);
        const bool stored = l.place.kind == Place::Kind::Slot && (args.why == Why::Grab || l.entity->owner == who);
        if (!said(l) || (l.place.kind != Place::Kind::Free && !stored)) return false;
        // He may have asked before he could hear of the lock.
        if (locked_for(l, who) && !COOP_MUT("the_host_does_not_look_at_the_lock")) return false;
        // A group goes as a whole. He can have missed that something was joined to it.
        bool whole = true;
        each_member(l, [&](Item& m) {
            whole &= m.entity->owner == l.entity->owner && std::find(entities.begin(), entities.end(), m.entity) != entities.end();
        });
        if (!whole) return false;
    }
    return true;
}

/// He to whose holster it is locked has it himself, and nobody else gets it. When it belongs to somebody else by now, because he has gone, the lock counts no more.
bool Core::locked_for(const Item& l, PeerId who) {
    const Tie& t = l.place.tied;
    return t && t.who != who && (t.who == l.entity->owner || COOP_MUT("the_lock_outlives_its_owner"));
}

/// A claim for this group makes sense, as far as is known here.
bool Core::can_take(const Item& l, Why why) const {
    if (l.up || owned(l) || !said(l)) return false;
    if (locked_for(l, self_) && !COOP_MUT("he_claims_what_is_locked")) return false;
    if (why != Why::Grab && now_ < l.claim_again) return false;
    return l.place.kind == Place::Kind::Free || (l.place.kind == Place::Kind::Slot && why == Why::Grab);
}

/// Mine, but somebody can be claiming it in this moment: it lies there for everybody, and he may have been faster. Also
/// when a claim is under way already: that one says nothing about what I do with it from now on. And also right after a
/// loss: `claim_again` is for things of others.
bool Core::contested(const Item& l) const {
    return owned(l) && up_for_grabs(l) && (now_ >= l.claim_again || !COOP_MUT("own_things_can_wait")) && !COOP_MUT("own_things_are_safe");
}

bool Core::stands_as_said(const Item& l) {
    return l.place.kind == Place::Kind::Free && l.real && l.shown_by == l.real && l.identity != 0 && l.real->identity == l.identity &&
           !gone_already(stand_of(l.id).thing);
}

/// All of these groups for me, or none. They count as mine at once.
bool Core::claim(std::span<Item* const> leaders, Why why) {
    Claim c;
    c.round = round_;
    for (Item* l : leaders) {
        each_member(*l, [&](Item& m) {
            if (!contains(c.ids, m.id)) c.ids.push_back(m.id);
        });
        c.taken.push_back({l->id, l->identity, owned(*l), l->live || !l->real ? l->saved_mark : l->real->mark});
    }
    // Each round of a stack that comes out of a holster asks for all of them. Said twice at the same time it says nothing new; later it does (contested()).
    const auto said_already = [&](const Claim& one) {
        const auto asked = [&](EntityId id) { return contains(one.ids, id); };
        const auto leads = [&](const Claim::Taken& t) { return std::any_of(one.taken.begin(), one.taken.end(), [&](const Claim::Taken& other) { return other.leader == t.leader; }); };
        return (one.round == round_ || COOP_MUT("one_claim_until_the_answer")) && !one.lost && std::all_of(c.ids.begin(), c.ids.end(), asked) && std::all_of(c.taken.begin(), c.taken.end(), leads);
    };
    if (!COOP_MUT("each_round_asks_for_all") && std::any_of(claims_.begin(), claims_.end(), said_already)) return true;
    args_bytes_.clear();
    write(args_bytes_, ClaimArgs{why});
    if (!registry_->claim(c.ids, args_bytes_)) return false;
    static const char* const why_names[] = {"grabbed", "touched", "to be used up"};
    for (const Item* l : leaders) COOP_DEBUG("items: %u claimed, %s", l->id, why_names[int(why)]);
    for (EntityId id : c.ids)
        if (Item* m = find(id)) {
            m->track.clear();
            look_again(*m);
        }
    claims_.push_back(std::move(c));
    return true;
}

void Core::take_answers() {
    for (size_t i = 0; i < claims_.size();) {
        bool ours = !claims_[i].lost, waiting = false;
        for (EntityId id : claims_[i].ids) {
            const rep::Entity* e = registry_->find(id);
            if (!e || e->owner != self_) ours = false;
            else if (e->claiming) waiting = true;
        }
        if (waiting && (ours || !COOP_MUT("half_an_answer_will_do"))) {
            // Also when one is lost already: until the host has said so the others look like mine. But what has come out of that one somebody else can show in the next frame.
            claims_[i].lost = !ours;
            for (size_t b = 0; !ours && b < claims_[i].births.size() && !COOP_MUT("it_waits_for_all_the_answers"); b++)
                if (const Item* source = find(claims_[i].births[b].source); !source || !owned(*source)) take_back(claims_[i].births[b].thing);
            i++;
            continue;
        }
        Claim done = std::move(claims_[i]);
        claims_.erase(claims_.begin() + std::ptrdiff_t(i));
        finish(done, ours);
    }
}

/// Something new, out of something that is not what my player had in his hand.
/// Out of wherever they are. The game lets a stack in a bag out as a whole: what else lies on it goes back into its cell, for that is his whose bag it is.
void Core::take_off(const std::vector<Thing>& all) {
    Lists::Use group(lists_);
    for (Thing t : all) {
        group->clear();
        const Spot spot = port_.where(t);
        if (spot.in == Spot::In::Private && spot.inside && !COOP_MUT("stacks_come_out_as_a_whole")) group_of(t, *group);
        port_.take_away(t);
        std::vector<Thing> others;
        Lists::Use joined(lists_);
        if (!group->empty() && port_.more_here()) group_of(t, *joined);
        for (Thing m : *group) {
            Known* k = known(m);
            if (contains(all, m) || !k || port_.where(m).in != Spot::In::Open) continue;
            // What is his alone and still hangs on it comes along: with it that would go back in as well.
            if ((contains(*joined, m) || COOP_MUT("his_round_comes_out_with_hers")) && only_here(m) && !COOP_MUT("his_sight_draws_it_back_in")) k->inside = k->entering = 0, k->next_look = now_;
            else others.push_back(m);
        }
        if (others.empty()) continue;
        port_.put_back(spot.inside, others);
        // It is looked through once more. Not spoil(): the bag itself can be about to go.
        if (const Known* bag = known(spot.inside); bag && bag->real) {
            bag->real->identity = 0;
            if (bag->real->of) look_again(*bag->real->of);
        }
    }
}

void Core::take_back(Thing born) {
    Known* const it = known(born);
    if (!it) return;
    if (COOP_MUT("what_he_clips_to_his_own_is_his") ? only_here(born) : his_alone(born)) {  // it was joined to what goes back
        it->waits = it->wish = 0;
        it->laid = it->out_of = rep::kNoEntity;
        it->out_from = 0;
        return;
    }
    COOP_DEBUG("items: thing %u goes back to where it has come from", born);
    goes_in_doubt(born, true);
    take_off({born});
    remove_thing(born);
}

void Core::finish(Claim& c, bool ours) {
    game::Applying applying;
    for (const Claim::Taken& t : c.taken) COOP_DEBUG("items: %u is %s", t.leader, ours ? "mine" : "not mine");
    if (ours) {
        for (const Claim::Taken& t : c.taken) {
            Item* l = find(t.leader);
            if (!l || !l->live || l->identity == t.identity || l->saved_identity != t.identity || COOP_MUT("keeps_outdated_object")) continue;
            // Its owner has written it down once more before it became mine: that is what I have got. What has come out of
            // my object meanwhile is still in there.
            if (!COOP_MUT("keeps_what_came_out"))
                for (const Claim::Birth& b : c.births)
                    if (b.from == t.leader) take_back(b.thing);
            renew(*l);
            // He has taken it apart: what was joined to it stands for itself now, as he has written it down. (He asks before he does that, so I
            // have heard of his asking, and what he has done then is in a packet that is still on its way.)
            for (EntityId id : c.ids) {
                Item* part = find(id);
                const bool alone = part && !part->up && part->live && std::none_of(c.taken.begin(), c.taken.end(), [&](const Claim::Taken& other) { return other.leader == id; });
                if (alone) renew(*part);
            }
        }
        for (const Claim::Birth& b : c.births)
            if (Known* k = known(b.thing)) k->waits--;
        return;
    }
    if (!COOP_MUT("births_stay"))
        for (const Claim::Birth& b : c.births) {
            // It has come out of something that I have asked for together with the rest and have not lost: a magazine that has just slid out of the gun.
            const Item* source = b.source == b.from || COOP_MUT("all_that_came_out_goes_back") ? nullptr : find(b.source);
            if (source && b.out_of && source->live == b.out_of && owned(*source) && !source->lost) {
                if (Known* k = known(b.thing)) k->waits--;
                continue;
            }
            take_back(b.thing);
            // If it is mine by a gift I have it as it was given to me, with that still in it.
            if (Item* from = find(b.from); from && !from->up && owned(*from) && from->live) renew(*from);
        }
    for (EntityId id : c.ids) {
        Item* item = find(id);
        if (!item) continue;
        item->claim_again = now_ + tune_.after_loss;
        look_again(*item);
        if (owned(*item)) continue;
        for (int h = 0; h < 2; h++)
            if (reach_[h].item == id) stop_reaching(h, true);
    }
}

// ---- writing

void Core::set(Item& item, const Place* place, const Content* content) {
    rep::FieldValue fields[2];
    size_t n = 0;
    if (place) {
        place_bytes_.clear();
        write(place_bytes_, *place);
        fields[n++] = {kPlaceField, place_bytes_};
    }
    if (content) {
        content_bytes_.clear();
        if (content->identity != 0) write(content_bytes_, *content);
        fields[n++] = {kContentField, content_bytes_};
    }
    if (!registry_->set_state(item.id, std::span(fields, n))) {
        COOP_WARN("items: the registry does not take what is new about %u: %s%s, %u bytes, of player %d", item.id, place ? "its place" : "",
                  content ? " its content" : "", content ? unsigned(content_bytes_.size()) : 0u, item.entity->owner);
        troubles_.unwritten++;
        if (content) item.write_again = now_ + tune_.write_again;
        if (content && place) set(item, place, nullptr);  // where it is can still be said
        return;
    }
    static const char* const place_names[] = {"nowhere", "free", "in my hands", "in my slot", "in the hand of an enemy", "on an enemy", "part of a group", "in my bag"};
    COOP_DEBUG("items: %u%s%s%s", item.id, place ? " is " : "", place ? place_names[int(place->kind)] : "", content ? ", with a new content" : "");
    if (place) {
        read_place(item);
        item.stream_once = true;
    }
    if (content) {
        read_content(item);
        // Now it is said that what came out of it is not in there any more.
        for (auto& [thing, k] : known_)
            if (k.out_of != rep::kNoEntity)
                if (const Item* bag = find(k.out_of); bag && &leader(*bag) == &item) k.out_of = rep::kNoEntity, k.out_from = 0;
    }
    look_again(item);
}

void Core::set_place(Item& item, const Place& place) {
    if (!item.place.same_as(place)) set(item, &place, nullptr);
}

/// Mine, and it does not exist any more or is nobody else's business.
void Core::end(Item& item) {
    const EntityId id = item.id;
    if (item.place.unpaid && self_ != rep::kHost && !paid_here(item) && !COOP_MUT("a_guest_ends_the_goods")) return give_back(item);
    COOP_DEBUG("items: %u ends", id);
    if (item.live && (item.place.open || now_ - item.shut_at <= tune_.just_shut)) {
        put_on_[next_put_on_] = {id, item.live, now_};
        next_put_on_ = (next_put_on_ + 1) % int(std::size(put_on_));
    }
    if (Known* k = known(item.live)) k->item = nullptr;
    item.live = 0;
    // What came out of it stands for itself.
    for (auto& [thing, k] : known_)
        if (k.out_of == id) k.out_of = rep::kNoEntity, k.out_from = 0;
    remove(item);
    registry_->despawn(id);
}

// ---- asked by other features

EntityId Core::entity_of(Thing t) const {
    const Known* k = known(t);
    const Item* item = k ? item_of(*k) : nullptr;
    return item ? item->id : rep::kNoEntity;
}

bool Core::mine(Thing t) const {
    const Known* k = known(t);
    return !k || (!k->real && !k->leftover && !own_copy(*k));
}

bool Core::taken(Thing t) const {
    const Known* k = known(t);
    return k && k->origin == Origin::Play && !k->real && !k->leftover;
}

bool Core::secure(Thing t) {
    Known* k = known(t);
    if (!k) return true;
    if (k->leftover || own_copy(*k)) return false;
    if (!in_world() || !stands_) return !k->real;
    Item* item = item_of(*k);
    if (!item) {
        // Nobody else knows of it, unless it has just come out of something that he knows of.
        if (k->real || k->in_doubt()) return false;
        return !k->inside || port_.where(t).inside == k->inside || !outermost(k->inside);
    }
    if (COOP_MUT("secure_without_asking")) return !k->real;
    Item& l = leader(*item);
    Item* one = &l;
    if (!owned(l)) {
        const PeerId before = l.entity->owner;
        if (!can_take(l, Why::UseUp) || !stands_as_said(l) || gone_already(t)) return false;
        // A knife that sticks in a bag stays in there when a hand reaches into it.
        std::vector<Item*> all{one};
        if (l.real->bag && !COOP_MUT("the_knife_falls_out_of_the_bag")) with_what_is_on_the_blade(all);
        if (!claim(all, Why::UseUp)) return false;
        for (Item* other : all) take_over(*other, other->velocity);
        // A bag that hangs in the air falls when the one whose it is goes away, so it stays his who has hung it up.
        if (somebodys_own(l) || (port_.hangs(l.live) && !COOP_MUT("hanging_bags_change_hands")))
            for (Item* other : all) other->lender = before;
    } else {
        const bool stands = !l.live && stands_as_said(l) && !COOP_MUT("both_hands_have_their_own");
        if (contested(l) && !claim({&one, 1}, Why::UseUp)) return false;
        // His other hand has claimed it in this frame. What stands there is his, and not one that is made for him.
        if (stands) take_over(l, l.velocity);
    }
    l.busy_until = now_ + tune_.busy;
    if (l.place.kind != Place::Kind::Hand && l.place.kind != Place::Kind::Part && l.place.kind != Place::Kind::Kept && !l.place.at_enemy()) set_place(l, in_my_hands(l, 0));
    bool sure = l.live != 0;
    each_member(l, [&](Item& m) { sure &= owned(m) && !open(m); });
    return sure;
}

void Core::take_first(std::vector<Thing> things, std::function<void(bool)> then) {
    firsts_.push_back({std::move(things), std::move(then), now_});
    decide_firsts();
}

void Core::decide_firsts() {
    for (size_t i = 0; i < firsts_.size(); i++) {
        First& f = firsts_[i];
        bool all = true, never = now_ - f.since > kPatience;
        std::vector<Item*> others;
        for (Thing t : f.things) {
            const Known* k = known(t);
            if (!k) continue;
            Item* item = in_world() && stands_ ? item_of(*k) : nullptr;
            if (k->leftover || own_copy(*k) || (k->real && !item) || gone_already(t)) never = true;
            if (!item) continue;
            Item& l = leader(*item);
            if (owned(l)) continue;
            all = false;
            never |= f.claimed || !can_take(l, Why::UseUp) || !stands_as_said(l);
            if (!contains(others, &l)) others.push_back(&l);
        }
        if (!never && !others.empty()) {
            // In one claim, so that none is taken when one of them is lost.
            f.claimed = true;
            if (claim(others, Why::UseUp)) {
                for (Item* l : others) {
                    take_over(*l, l->velocity);
                    l->busy_until = now_ + tune_.busy;
                    set_place(*l, in_my_hands(*l, 0));
                }
            } else {
                never = true;
            }
        }
        if (!never) {
            all = true;
            for (Thing t : f.things) all &= secure(t);
            if (!all) continue;
        }
        const std::function<void(bool)> then = std::move(f.then);
        firsts_.erase(firsts_.begin() + std::ptrdiff_t(i));
        then(!never);
        i = size_t(-1);  // it can have asked for something else
    }
}

/// Of the hub, and neither placed there by the scene nor for sale: it has come out of somebody's stash, and changes hands only when it is gripped.
bool Core::somebodys_own(const Item& leading) {
    return leading.info.key == 0 && (!leading.place.unpaid || COOP_MUT("the_shelf_gives_way_to_nobody")) && port_.belongings_stay_with_their_owner();
}

// ---- the goods of the common stores

bool Core::paid_here(const Item& l) const {
    if (!l.live) return false;
    const Spot spot = port_.where(l.live);
    return spot.goods == Spot::Goods::None && spot.in != Spot::In::Gone && spot.in != Spot::In::Nothing;
}

/// A store has begun to sell here, or does not any more: everything of it is looked at in this frame.
void Core::look_at_the_stores() {
    u8 now = 0;
    for (int n = 1; n <= stores::kMost; n++) now |= u8(port_.sells(u8(n)) ? 1 << (n - 1) : 0);
    if (std::exchange(sells_, now) == now) return;
    if (self_ == rep::kHost) take_goods_back();
    for (const auto& item : items_) item->dirty |= item->place.unpaid != 0;
}

/// Host: what a store has that sells to nobody else any more is his alone again. It ends for the others, whoever has it, and stays with him.
void Core::take_goods_back() {
    std::vector<EntityId> all;
    for (const auto& item : items_)
        if (!item->up && item->place.unpaid && !sells(*item)) all.push_back(item->id);
    for (EntityId id : all) {
        Item* l = find(id);
        if (!l) continue;
        l->stays = true;
        if (!l->live) stay_here(*l, true);
        end(*l);
    }
    if (!all.empty()) COOP_INFO("items: %d things of the stores are the host's alone again", int(all.size()));
}

/// Guest: nobody has paid for it, so it does not end with my object of it and does not stay with me. The host has it from now on.
void Core::give_back(Item& l) {
    COOP_DEBUG("items: %u goes back to its store", l.id);
    if (l.live && gone_already(l.live)) {
        if (Known* k = known(l.live)) k->item = nullptr;
        l.live = 0;
    }
    pass_on(l, rep::kHost, HandArgs::kNone, 0);
}

/// The same for all that I have, when there is no later frame.
void Core::give_all_goods_back() {
    std::vector<EntityId> all;
    for (const auto& item : items_)
        if (!item->up && item->place.unpaid && owned(*item) && !certain(*item)) all.push_back(item->id);
    args_bytes_.clear();
    write(args_bytes_, HandArgs{HandArgs::kNone});
    for (EntityId id : all) registry_->give({&id, 1}, rep::kHost, args_bytes_);
}

u64 Core::for_sale_version() const {
    u64 sum = 0;
    for (const auto& item : items_)
        if (!item->up && item->place.unpaid) sum += mix64(u64(item->id) << 32 | stand_of(item->id).thing);
    return sum;
}

bool Core::unseen(EntityId id) const {
    const Item* item = find(id);
    if (!item) return false;
    const Item& l = leader(*item);
    return l.place.unpaid ? !sells(l) : !l.live && left_on_a_shelf_unseen(l);
}

bool Core::wake(Thing t) {
    const Known* k = known(t);
    if (!k) return true;
    if (k->leftover || own_copy(*k)) return false;
    if (!k->real) return true;
    Item* item = in_world() && stands_ ? item_of(*k) : nullptr;
    if (!item) return false;
    Item* l = &leader(*item);
    if (somebodys_own(*l) && !COOP_MUT("a_touch_is_a_grip")) return false;
    if (port_.hangs(t) && !COOP_MUT("a_touch_brings_it_down")) return false;  // nor would he move his own
    if (!can_take(*l, Why::Touch) || !stands_as_said(*l) || l->real != k->real || gone_already(t)) return false;
    std::vector<Item*> all{l};
    with_what_is_on_the_blade(all);
    if (!claim(all, Why::Touch)) return false;
    for (Item* one : all) take_over(*one, one->velocity);
    return true;
}

Core::Stand Core::stand_of(EntityId id) const {
    const Item* item = find(id);
    if (!item) {
        for (const Remains& r : remains_)
            if (r.id == id && known(r.thing)) return {Standing::As::OnRails, r.thing};
        return {};
    }
    if (item->live) return {Standing::As::Live, item->live};
    for (const Real* real : {static_cast<const Real*>(item->shown_by), static_cast<const Real*>(item->real), static_cast<const Real*>(leader(*item).real)})
        if (real)
            for (const Real::Member& m : real->members)
                if (m.item == id && m.thing) return {m.shows ? Standing::As::OnRails : Standing::As::Parked, m.thing};
    return {};
}

Picture* Core::picture_of(EntityId id) const {
    if (const Item* item = find(id)) return item->ghost_shown ? item->ghost.get() : nullptr;
    for (const Remains& r : remains_)
        if (r.id == id) return r.ghost.get();
    return nullptr;
}

bool Core::pose_of(EntityId id, Pose& out) const {
    const Item* item = find(id);
    if (!item)
        for (const Remains& r : remains_)
            if (r.id == id) {
                out = r.at;
                return true;
            }
    if (!item || (!item->live && !item->placed)) return false;
    out = item->live ? port_.pose(item->live) : item->shown;
    return true;
}

bool Core::carried_by_me(Thing t) {
    Lists::Use group(lists_);
    for (int depth = 0; t && depth < 8; depth++) {
        group->clear();
        group_of(t, *group);
        for (int h = 0; h < 2; h++) {
            Lists::Use held(lists_);
            port_.held(Hand(h), *held);
            for (Thing other : *held)
                if (contains(*group, other)) return true;
        }
        const Spot spot = port_.where(t);
        if (spot.in == Spot::In::Slot || (spot.in == Spot::In::Private && spot.on_me)) return true;
        t = spot.in == Spot::In::Private ? spot.inside : 0;
    }
    return false;
}

std::optional<Pose> Core::in_a_friends_hand(Thing t) const {
    const Known* k = known(t);
    const Item* item = k ? item_of(*k) : nullptr;
    if (!item || item->live || !item->placed) return std::nullopt;
    const Item& l = leader(*item);
    if (owned(l) || l.place.kind != Place::Kind::Hand || l.place.hands == 0) return std::nullopt;
    return item->shown;
}

PeerId Core::last_in_hand(EntityId id) const {
    if (const Item* item = find(id)) return item->hand;
    if (id == rep::kNoEntity || COOP_MUT("nobody_knows_who_had_what_has_ended")) return rep::kNoPeer;
    const auto had = std::ranges::find_if(had_it_, [&](const HadIt& h) { return h.item == id && now_ - h.ended < tune_.end_announced; });
    return had != std::end(had_it_) ? had->who : rep::kNoPeer;
}

bool Core::settling(Thing t) const {
    const Known* k = known(t);
    return k && now_ - k->put_there < tune_.settling;
}

bool Core::spared(Thing t) {
    const Known* k = known(t);
    if (only_mine_ && !taken(t) && !COOP_MUT("guests_clear_what_nobody_knows")) return true;
    if (!k) return false;
    // What lies in a bag that stands here for somebody else is as safe as that.
    if (!k->real && !k->item && !COOP_MUT("the_buttons_reach_into_his_bag"))
        if (const Known* bag = known(outermost(port_.where(t).inside)); bag && bag->real) k = bag;
    if (k->real) {
        const Item* item = item_of(*k);
        return !item || leader(*item).place.kind != Place::Kind::Free;
    }
    return carried_by_me(t);
}

void Core::drop_everything() {
    for (int h = 0; h < 2; h++) open_hand(Hand(h));
}

void Core::open_hand(Hand hand) {
    game::Applying applying;
    stop_reaching(int(hand), false);
    port_.open_hand(hand);
}

/// The cards of whoever is out until the next level: nobody shall stand before a door because of him. They are moved, and nothing is made anew. What is locked to
/// him gives them back as well, also while it is on its way home to its holster, or a card that has just fallen down would fly back to a dead man. And so does what only his game has, wherever it lies: nobody
/// else sees a bag there.
void Core::leave_cards() {
    if (COOP_MUT("the_card_goes_with_the_watcher")) return;
    game::Applying applying;
    Lists::Use cards(lists_);
    for (const auto& [thing, k] : known_)
        if ((port_.card(thing) || COOP_MUT("everything_is_left_behind")) &&
            (carried_by_me(thing) || locked_to_me(thing) || (in_what_is_only_here(port_.where(thing).inside) && !COOP_MUT("nobody_finds_the_bag_that_he_has_put_down"))))
            cards->push_back(thing);
    for (Thing t : *cards) port_.take_away(t);
    if (!cards->empty()) COOP_INFO("items: my player is out, and %d of his cards lie where he is", int(cards->size()));
}

/// It is locked to a holster of my player's, or in something that is, wherever that is now.
bool Core::locked_to_me(Thing t) {
    for (int depth = 0; t && depth < 8; depth++) {
        const Spot spot = port_.where(t);
        if (spot.tied && !COOP_MUT("a_locked_pouch_keeps_its_card")) return true;
        t = spot.in == Spot::In::Private ? spot.inside : 0;
    }
    return false;
}

/// This hand holds something, and nobody who stays here knows of it.
bool Core::his_own_in(Hand hand) {
    Lists::Use held(lists_);
    port_.held(hand, *held);
    return !held->empty() && std::all_of(held->begin(), held->end(), [&](Thing t) { return only_here(t); }) && !COOP_MUT("he_leaves_it_to_nobody");
}

/// He leaves the level, and what he has had in his hands and holsters stays there for the others. What nobody else can have goes with him, off a gun and out of a bag as well.
void Core::take_his_own_along() {
    std::vector<Thing> bags;
    for (Thing t : leaves_with_)
        if (known(t) && !carried_by_me(t))
            if (const Thing bag = port_.where(t).inside) bags.push_back(bag);
    leave_it_here(bags);
    Lists::Use group(lists_);
    for (Thing t : std::exchange(leaves_with_, {})) {
        if (!known(t) || caught(t)) continue;
        if (!carried_by_me(t)) {
            group_of(t, *group);
            if (std::any_of(group->begin(), group->end(), [&](Thing m) { return !only_here(m); }) && !port_.separate(t)) {
                caught_.push_back({t});
                continue;
            }
        }
        along_.push_back({t, u8(0)});
    }
}

bool Core::part_with_everything() {
    if (!in_world() || !stands_) return true;
    game::Applying applying;
    const bool keeps = port_.belongings_stay_with_their_owner();
    if (!parting_) {
        parting_since_ = now_;
        leaves_with_.clear();
        for (const auto& [thing, k] : known_)
            if (!keeps && !k.real && his_alone(thing) && carried_by_me(thing) && !COOP_MUT("he_leaves_it_to_nobody")) leaves_with_.push_back(thing);
    }
    parting_ = true;
    for (int h = 0; h < 2; h++) {
        stop_reaching(h, true);
        if (!keeps && !his_own_in(Hand(h))) port_.open_hand(Hand(h));
    }
    bool done = claims_.empty();
    std::vector<Item*> own;
    for (const auto& item : items_)
        if (owned(*item)) own.push_back(item.get());
    for (Item* item : own) {
        if (open(*item)) continue;
        if (keeps && item->lender != rep::kNoPeer) {
            done = false;  // it goes back in a moment
        } else if (keeps) {
            // Somebody can be taking it in this moment, and then it does not go with him. And what was given to him in the
            // last moment has to be in his hand first.
            const Thing t = leader(*item).live;
            if (t && secure(t)) end(*item);
            else done = false;
        } else if (const bool locked = item->place.tied && !COOP_MUT("it_flies_after_him"); !item->up && (item->place.kind != Place::Kind::Free || locked)) {
            // What he has locked to a holster of his has to forget that, wherever it is, or the game brings it to him when he is gone.
            if ((locked || item->place.kind == Place::Kind::Slot || item->place.kind == Place::Kind::Kept) && item->live) port_.take_away(item->live);
            done = false;
        }
    }
    return done || now_ - parting_since_ > tune_.parting;
}

void Core::keep_shown(EntityId id) {
    if (Item* item = find(id)) item->end_announced = now_;
}

void Core::used_up(EntityId id) {
    game::Applying applying;
    clear_remains(id);
    Item* item = find(id);
    if (!item || owned(*item)) return;
    item->used_up = now_;
    if (item->real) remove_real(item->real);
    show_nothing(*item);
}

bool Core::with_enemy(Thing t, EntityId enemy, Place::Kind kind, int at, const Pose& pose) {
    Known* k = known(t);
    // An enemy picks up what a guest has left there.
    if (k && k->real && (!secure(t) || !(k = known(t)))) return false;
    if (k && k->leftover) return false;
    if (k) {
        k->next_look = 0;
        if (k->item) leader(*k->item).busy_until = 0;
    }
    at_enemy_[t] = {enemy, kind, u8(at), pose};
    // What he strikes with was only something that lay there until now, and the core looks at that twice in a second.
    if (k && k->meets == Known::Meets::Lies && !COOP_MUT("his_first_blow_goes_through_him")) {
        Lists::Use group(lists_);
        group_of(t, *group);
        meet_the_players(*group, true);
    }
    return true;
}

void Core::let_go(Thing t) { at_enemy_.erase(t); }

/// The enemy who has a thing of this group in his hand or on his body.
const Core::AtEnemy* Core::enemy_with(const std::vector<Thing>& group) const {
    if (at_enemy_.empty()) return nullptr;
    for (Thing t : group)
        if (const auto it = at_enemy_.find(t); it != at_enemy_.end()) return &it->second;
    return nullptr;
}

bool Core::give(Thing t, PeerId to, Hand hand) {
    if (!in_world() || self_ != rep::kHost) return false;
    game::Applying applying;
    if (to == self_) {
        at_enemy_.erase(t);
        port_.take_away(t);
        return port_.put_in_hand(hand, t);
    }
    if (registry_->phase(to) != rep::PeerPhase::InWorld || only_here(t)) return false;
    const Known* k = known(t);
    if (k && (k->real || k->leftover || k->origin == Origin::Private)) return false;
    // It gets an entity in the usual way, if it has none yet.
    gifts_.push_back({t, to, u8(hand), now_});
    return true;
}

void Core::keyed(Thing t, u64 key) {
    Known* k = known(t);
    if (!k || k->key == key) return;
    k->key = key;
    k->next_look = 0;
    // An entity keeps the key that it was made with, so the others get a new one.
    if (Item* item = k->item; item && in_world() && owned(*item) && !open(*item)) end(*item);
}

Thing Core::find_keyed(u64 key) const {
    if (const EntityId id = entity_with_key(key)) return stand_of(id).thing;
    for (const auto& [thing, k] : known_)
        if (k.key == key && !k.real) return thing;
    return 0;
}

EntityId Core::entity_with_key(u64 key) const {
    if (key != 0)
        for (const auto& item : items_)
            if (item->info.key == key) return item->id;
    return rep::kNoEntity;
}

void Core::release(Thing t) {
    if (Known* k = known(t)) {
        k->origin = Origin::Play;
        k->next_look = 0;
    }
}

void Core::clear(Clear what) {
    if (in_world() && self_ != rep::kHost) {
        args_bytes_.clear();
        write(args_bytes_, ClearArgs{what});
        registry_->send_event(rep::kNoEntity, game::kClearItems, args_bytes_, rep::Audience::host(), rep::Delivery::Ordered);
        return;
    }
    port_.clear(what);
    cleared(what);
}

/// They go at the end of the frame, and that counts for everybody. The next update() can still be in the same frame; the one after
/// it is not, however long that frame has taken.
void Core::cleared(Clear what) {
    clearing_ = COOP_MUT("cleared_at_once") ? 1 : 2;
    for (const auto& item : items_) item->dirty = true;
    if (!in_world()) return;
    args_bytes_.clear();
    write(args_bytes_, ClearArgs{what});
    registry_->send_event(rep::kNoEntity, game::kClearItems, args_bytes_, rep::Audience::others(), rep::Delivery::Ordered);
}

float Core::priority(const rep::Entity& e, PeerId receiver) {
    const Item* item = static_cast<const Item*>(e.user);
    if (!item) return 1;
    const Item& l = leader(*item);
    const float held = l.place.kind == Place::Kind::Hand ? 3.0f : 1.0f;
    Vec3 eyes;
    Pose at;
    if (!pose_of(l.id, at)) return held;
    float far = 1e9f;
    if (port_.eyes(receiver, eyes)) {
        far = distance(eyes, at.p);
    } else if (!COOP_MUT("who_watches_gets_it_as_it_comes")) {
        // He is dead, and may stand unseen beside anybody who lives.
        for (PeerId p = 0; p < rep::kMaxPeers; p++)
            if (p != receiver && port_.eyes(p, eyes)) far = std::min(far, distance(eyes, at.p));
    }
    return far < 1e9f ? held / (1 + far / 5) : held;
}

std::string Core::describe(EntityId id) const {
    const Item* i = find(id);
    if (!i) return "unknown";
    char text[500];
    const Item& l = leader(*i);
    Motion last;
    if (!read(i->entity->stream(kPoseField), last)) last.space = Motion::Space::None;
    const double heard = i->entity->stream_time(kPoseField), playing = registry_->playback(i->entity->owner).time;
    std::snprintf(text, sizeof text,
                  "%u of %d%s: place %d of %d/%d, leader %u, content %016llx, live %u, real %s%s, ghost %s, at %.3f %.3f %.3f%s, left %.3f, space %d (%d), track %s, heard %.3f, playing %.3f, still %d, awake %d, "
                  "saved %016llx, job %u, failures %d, breaks %d",
                  id, i->entity->owner, open(*i) ? "?" : "", int(i->place.kind), i->place.who, i->place.hands, l.id, static_cast<unsigned long long>(i->identity), i->live,
                  i->shown_by ? "shown" : "no", i->real ? ", kept" : "", !i->ghost ? "no" : i->ghost_shown ? "shown" : i->ghost->complete() ? "ready" : "coming", i->shown.p.x, i->shown.p.y,
                  i->shown.p.z, i->placed ? "" : " (unknown)", length(i->off_p), int(i->space), int(last.space), i->track.empty() ? "empty" : "there", heard, playing, i->still, i->awake,
                  static_cast<unsigned long long>(i->saved_identity), i->job, i->failures, i->breaks);
    return text;
}

void Core::numbers(std::string& line) const {
    int own = 0, rails = 0, parked = 0, ghosts = 0, passes = 0;
    for (const auto& item : items_) {
        own += item->live != 0;
        ghosts += item->ghost_shown;
    }
    for (const auto& r : reals_) (r->active ? rails : parked)++;
    for (const auto& [thing, k] : known_) passes += k.meets == Known::Meets::Lies;
    line += "items " + std::to_string(items_.size()) + ", mine " + std::to_string(own) + ", on rails " + std::to_string(rails) + ", parked " +
            std::to_string(parked) + ", ghosts " + std::to_string(ghosts) + ", walked over " + std::to_string(passes) + ", to build " + std::to_string(jobs_.size());
    const Troubles& t = troubles_;
    if (t.malformed + t.not_finite + t.build_failed + t.given_up + t.mixed_groups + t.unwritten + t.strange_groups)
        line += "; malformed " + std::to_string(t.malformed) + ", not finite " + std::to_string(t.not_finite) + ", build failed " +
                std::to_string(t.build_failed) + ", given up " + std::to_string(t.given_up) + ", mixed " + std::to_string(t.mixed_groups) + ", unwritten " +
                std::to_string(t.unwritten) + ", strange " + std::to_string(t.strange_groups);
}

}  // namespace coop::items
