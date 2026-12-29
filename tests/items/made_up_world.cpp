#include "made_up_world.hpp"

#include <algorithm>

#include "base/hash.hpp"
#include "testing.hpp"

namespace coop::items {

namespace {
constexpr float kReach = 3;
const Pose kInHand[2] = {{{-0.3f, 1.1f, 0.4f}, {}}, {{0.3f, 1.1f, 0.4f}, {}}}, kOnTheBack{{0, 1.3f, -0.2f}, {}};
const Pose kTorso{{0, 1.1f, 0}, {}};  // the link of a body on which everything hangs
Pose slot_offset(int slot) { return {{0.2f * float(slot) - 0.2f, 0.9f, 0.1f}, axis_angle({0, 1, 0}, 0.3f * float(slot))}; }
template <class T>
bool contains(const std::vector<T>& list, const T& value) {
    return std::find(list.begin(), list.end(), value) != list.end();
}
template <class T>
void drop_from(std::vector<T>& list, const T& value) {
    list.erase(std::remove(list.begin(), list.end(), value), list.end());
}
}  // namespace

Vec3 World::hand_of(const Pose& body, int hand) { return (body * kInHand[hand]).p; }

const char* name_of(u16 def) {
    static const char* const names[] = {"gun", "magazine", "sight", "round", "bag", "box", "belt", "junk", "card", "?", "goods"};
    return def <= kGoods ? names[def] : "?";
}

// ---- pictures

class FakePicture final : public Picture {
public:
    FakePicture(World& world, EntityId id, bool fails, int slow) : world_(world), id_(id), fails_(fails), wait_(slow) { world_.pictures_[id_] = this; }
    ~FakePicture() override {
        if (world_.pictures_[id_] == this) world_.pictures_.erase(id_);
    }
    void fill_from(Thing t) override {
        const Object* o = world_.alive(t);
        if (!o) return;
        soul = o->soul;
        filled_ = true;
    }
    void read() override {
        if (const Soul s = world_.look_of(id_)) soul = s, heard_ = true;
    }
    void streamed(rep::FieldId) override { read(); }
    void state_changed(rep::FieldId) override { read(); }
    bool complete() const override { return !fails_ && (filled_ || (heard_ && wait_ <= 0)); }
    bool failed() const override { return fails_; }
    void update(PeerId) override {}
    void place(const Pose& p, float) override { pose = p; }
    void show(bool on) override {
        if (on && !complete()) world_.crime("a picture is shown before it is complete");
        shown = on;
    }
    void frame() { wait_--; }

    Soul soul = 0;
    bool shown = false;
    Pose pose;

private:
    World& world_;
    EntityId id_;
    bool fails_, filled_ = false, heard_ = false;
    int wait_;
};

namespace {
class FakeLook final : public Look {
public:
    FakeLook(World& world, EntityId id) : world_(world), id_(id) {}
    void write(Thing t) override {
        if (const Object* o = world_.find(t)) world_.write_look(id_, o->soul);
    }
    void stop() override {}
    void restart() override {}

private:
    World& world_;
    EntityId id_;
};
}  // namespace

World::~World() = default;

std::unique_ptr<Picture> World::picture(EntityId id, u16) {
    return std::make_unique<FakePicture>(*this, id, random.chance(mischief.ghost_fails), mischief.slowest_ghost ? random.below(mischief.slowest_ghost + 1) : 0);
}
std::unique_ptr<Look> World::look(EntityId id, u16) { return std::make_unique<FakeLook>(*this, id); }

bool World::ghost_shown(EntityId id) const {
    const auto it = pictures_.find(id);
    return it != pictures_.end() && it->second->shown;
}

Pose World::ghost_at(EntityId id) const {
    const auto it = pictures_.find(id);
    return it != pictures_.end() ? it->second->pose : Pose{};
}

// ---- objects

Object& World::put(Soul soul, u16 def, const Pose& at) {
    auto o = std::make_unique<Object>();
    o->id = ++last_;
    o->soul = soul;
    o->def = def;
    o->pose = at;
    o->born = now;
    if (soul && def == kCard) ledger.cards.insert(soul);
    Object& r = *o;
    objects_[r.id] = std::move(o);
    return r;
}

Object& World::come_out(Soul soul, u16 def, const Object& from) {
    Object& o = put(soul, def, from.pose);
    if (random.chance(mischief.silent_births)) ledger.guessed.insert(soul);
    else o.from = from.id;
    return o;
}

Object& World::make(u16 def, Vec3 at, Origin origin, u64 key, Soul soul) {
    Object& o = put(soul, def, {at, axis_angle({0, 1, 0}, float(random.between(0, 6)))});
    o.origin = origin;
    o.key = key;
    o.moves_until = now + random.between(0, 0.5);
    const bool counts = soul != 0;
    const auto fill = [&](int n) {
        for (int i = 0; i < n; i++) o.rounds.push_back(counts ? ledger.create("round in it") : 0);
    };
    if (def == kMagazine) fill(3 + random.below(4));
    if (def == kGun) fill(random.below(2));
    if (def == kBox) fill(3);
    return o;
}

Object& World::put_on_sale(u8 store, Vec3 at, int price, Soul soul) {
    Object& o = put(soul ? soul : ledger.create("goods of a store"), kGoods, {at, {}});
    o.store = store;
    o.price = price;
    o.home = o.pose;
    o.moves_until = now + random.between(0, 0.3);
    return o;
}

void World::carry_out(Thing t) {
    Object* o = alive(t);
    if (!o || o->stand == Object::Stand::Parked || !for_sale(*o) || !may_fly_home(t)) return;
    drop_from_hands(t);
    o->pose = o->home;
    o->velocity = {};
    o->moves_until = 0;
    o->teleported = true;
    complaints++;
}

bool World::pay(Thing t) {
    Object* o = alive(t);
    // What is switched off stands before nobody's scanner: the counter asks whether it is there before it asks whose it is. (secure() may take another object of the
    // same thing, and throw this one away.)
    if (!o || o->stand == Object::Stand::Parked || !for_sale(*o) || !secure(t)) return false;
    if (!alive(t)) return crime("it was exchanged for another one while it was being paid for"), false;
    o->paid = true;
    return true;
}

Object* World::alive(Thing t) {
    const auto it = objects_.find(t);
    return it == objects_.end() || it->second->doomed ? nullptr : it->second.get();
}
const Object* World::alive(Thing t) const { return const_cast<World*>(this)->alive(t); }
Object* World::find(Thing t) { return alive(t); }

Object* World::find_soul(Soul s, bool live_only) {
    for (auto& [id, o] : objects_)
        if (!o->doomed && o->soul == s && (!live_only || top(*o).stand == Object::Stand::Live)) return o.get();
    return nullptr;
}

/// The outermost thing that it is in.
const Object& World::top(const Object& o) const {
    const Object* at = &o;
    for (int depth = 0; depth < 8; depth++) {
        const Object* lead = at->group ? alive(at->group->front()) : at;
        const Object* bag = lead ? alive(lead->inside) : nullptr;
        if (!bag) break;
        at = bag;
    }
    return *at;
}

std::vector<Thing> World::group_of(Thing t) const {
    const Object* o = alive(t);
    if (!o) return {};
    return o->group ? *o->group : std::vector<Thing>{t};
}

/// The game switches off what is put away, and takes the shapes of an open bag in somebody's hand away: a blade slips out of that, and its own come out of whatever they are in.
void World::nothing_sticks(Thing t, bool its_own) {
    for (Thing m : group_of(t)) {
        if (its_own) objects_.at(m)->on_it = 0;
        for (auto& [id, o] : objects_)
            if (o->on_it == m) o->on_it = 0, o->moves_until = now + 0.3;
    }
}

void World::lay_into(Object& bag, Object& lead, int cell) {
    nothing_sticks(lead.id, true);
    const auto taken = [&](int c) { return std::any_of(bag.stored.begin(), bag.stored.end(), [&](Thing t) { return alive(t)->cell == c; }); };
    if (cell == kFree)
        for (cell = 0; taken(cell);) cell++;
    lead.cell = cell;
    lead.inside = bag.id;
    bag.stored.push_back(lead.id);
}

void World::leave_group(Object& o) {
    if (!o.group) return;
    std::vector<Thing>* g = o.group;
    // Whatever was said about the first of the group is true for the next one.
    if (g->front() == o.id && g->size() > 1) {
        Object& next = *objects_.at((*g)[1]);
        next.inside = o.inside;
        next.cell = o.cell;
        next.slot = o.slot;
        next.tied = o.tied;
        next.stash = o.stash;
        next.enemy = o.enemy;
        if (Object* bag = alive(o.inside)) std::replace(bag->stored.begin(), bag->stored.end(), o.id, next.id);
        for (Thing& s : slot_)
            if (s == o.id) s = next.id;
        o.inside = 0;
        o.slot = o.tied = -1;
        o.stash = false;
        o.enemy = 0;
    }
    drop_from(*g, o.id);
    o.group = nullptr;
    o.half_in = false;
    if (g->size() == 1) {
        objects_.at(g->front())->group = nullptr;
        g->clear();
    }
}

void World::join_groups(Object& a, Object& b) {
    std::vector<Thing> all = group_of(a.id), other = group_of(b.id);
    all.insert(all.end(), other.begin(), other.end());
    // The heaviest leads. Among equals it depends on the machine.
    std::stable_sort(all.begin(), all.end(), [&](Thing x, Thing y) { return (objects_.at(x)->def == kGun) > (objects_.at(y)->def == kGun); });
    if (objects_.at(all.front())->def != kGun && random.chance(0.5)) std::rotate(all.begin(), all.begin() + 1, all.end());
    groups_.push_back(std::make_unique<std::vector<Thing>>(all));
    for (Thing t : all) objects_.at(t)->group = groups_.back().get();
    // What was locked to a holster stays so if it leads the others.
    for (Thing t : all)
        if (t != all.front()) objects_.at(t)->tied = -1;
}

void World::drop_from_hands(Thing t) {
    const std::vector<Thing> g = group_of(t);
    for (HandState& h : hand_) std::erase_if(h.things, [&](Thing x) { return x == t || contains(g, x); });
}

void World::set_group_pose(Thing by, const Pose& to) {
    const Object* o = alive(by);
    if (!o) return;
    const Pose from = o->pose;
    for (Thing t : group_of(by)) {
        Object& m = *objects_.at(t);
        m.pose = t == by ? to : to * relative(from, m.pose);
    }
}

void World::doom(Object& o, bool by_the_game) {
    if (o.doomed) return;
    for (Thing t : std::vector<Thing>(o.stored))
        for (Thing m : group_of(t)) {
            doom(*objects_.at(m), by_the_game);
            objects_.at(m)->left = by_the_game;
        }
    if (!o.group) {
        drop_from_hands(o.id);
        if (Object* bag = alive(o.inside)) drop_from(bag->stored, o.id);
        for (Thing& s : slot_)
            if (s == o.id) s = 0;
    } else {
        for (HandState& h : hand_)
            for (Thing& x : h.things)
                if (x == o.id) x = o.group->front() == o.id ? (*o.group)[1] : o.group->front();
        leave_group(o);
    }
    o.doomed = true;
}

// ---- the player

bool World::can_grip(const Object& o) const {
    if (o.doomed || o.hidden || o.shut || (o.in_hand && !o.reachable) || o.stand == Object::Stand::Parked || o.def == kDefs) return false;
    const Object* lead = o.group ? alive(o.group->front()) : &o;
    return !lead->inside && lead->slot < 0 && !lead->stash && !lead->worn && distance(o.pose.p, body(self).p) < kReach;
}

std::vector<Thing> World::in_reach() {
    std::vector<Thing> out;
    for (auto& [id, o] : objects_)
        if (can_grip(*o) && o->born < now) out.push_back(id);
    return out;
}

std::vector<EntityId> World::handles_in_reach() {
    std::vector<EntityId> out;
    for (auto& [id, h] : handles_)
        if (distance(h.pose.p, body(self).p) < kReach) out.push_back(id);
    return out;
}

void World::look_at_enemies() {
    for (Thing t : std::exchange(torn_, {}))
        if (const Object* o = alive(t); o && !o->enemy) torn_away(t);
}

bool World::tear(int h) {
    bool any = false;
    for (Thing t : hand_[h].things)
        for (Thing x : group_of(t))
            if (Object& o = *objects_.at(x); o.enemy) any = true, o.enemy = 0, torn_.push_back(x);
    return any;
}

bool World::grab(int h, Thing t, bool tears) {
    Object* o = alive(t);
    if (!o || !can_grip(*o) || holds(h) || hand_[h].handle) return false;
    const std::vector<Thing> g = group_of(t);
    for (Thing x : hand_[1 - h].things)
        if (contains(g, x) && objects_.at(g.front())->def != kGun) {
            drop_from_hands(t);
            break;
        }
    hand_[h].things = {t};
    for (Thing x : g) {
        Object& one = *objects_.at(x);
        one.marked = false;  // the game takes the marker off
        if (!pulls_slowly) one.sticks_in = 0;
        one.plugged = false;
        if (one.enemy && tears) one.enemy = 0, torn_.push_back(x);
    }
    gripping[h] = true;
    return true;
}

bool World::grab_handle(int h, EntityId id) {
    if (holds(h) || hand_[h].handle || !handles_.count(id)) return false;
    // A picture is for as many hands as the thing itself.
    if (hand_[1 - h].handle == id && handles_.at(id).def != kGun) hand_[1 - h].handle = 0;
    hand_[h].handle = id;
    gripping[h] = true;
    return true;
}

bool World::scoop(int h, Thing t) {
    Object* o = alive(t);
    if (!o || !can_grip(*o) || !holds(h) || o->group || hand_[h].things.size() > 4) return false;
    const Object* first = alive(hand_[h].things.front());
    if (!first || first->group || first->def != o->def || (o->def != kRound && o->def != kMagazine)) return false;
    for (const HandState& s : hand_)
        if (contains(s.things, t)) return false;
    hand_[h].things.push_back(t);
    o->marked = false;
    return true;
}

void World::release(int h, bool throws) {
    gripping[h] = false;
    hand_[h].opens_at = 1e9;
    hand_[h].handle = 0;
    const std::vector<Thing> had = std::move(hand_[h].things);
    hand_[h].things.clear();
    for (Thing t : had) {
        const std::vector<Thing> g = group_of(t);
        const bool other = std::any_of(hand_[1 - h].things.begin(), hand_[1 - h].things.end(), [&](Thing x) { return contains(g, x); });
        if (other) continue;
        const Vec3 v{float(random.between(-1, 1)) * (throws ? 4 : 0.5f), 0, float(random.between(-1, 1)) * (throws ? 4 : 0.5f)};
        const double flight = throws ? random.between(0.5, 1.5) : random.between(0.05, 0.6);
        const double rest = random.chance(0.1) ? 0.4 : random.between(0, 0.1);
        for (Thing x : g) {
            Object& o = *objects_.at(x);
            if (o.stand != Object::Stand::Live) continue;
            o.velocity = v;
            o.moves_until = now + flight;
            if (o.def == kGun) o.settles_at = now + rest;
            if (o.tied >= 0) o.back_at = now + 1;
        }
    }
}

bool World::goes_into(const Object& o, int slot) const {
    if (slot_[slot] || (o.def == kBag && !pouches) || o.def == kBelt || o.def == kBox || for_sale(o) || o.stand != Object::Stand::Live) return false;
    if (o.tied >= 0 && o.tied != slot) return false;
    return std::none_of(objects_.begin(), objects_.end(), [&](const auto& e) { return !e.second->doomed && e.first != o.id && e.second->tied == slot; });
}

bool World::store(int h, int slot) {
    const std::vector<Thing> all = hand_[h].things;
    if (all.empty()) return false;
    const Thing lead = group_of(all.front()).front();
    Object& o = *objects_.at(lead);
    if (!goes_into(o, slot) || (all.size() > 1 && o.def != kRound)) return false;
    drop_from_hands(lead);
    // A handful of rounds is one stack in there.
    for (Thing t : all) {
        drop_from_hands(t);
        if (t != all.front()) join_groups(o, *objects_.at(t));
    }
    gripping[h] = false;
    Object& leads = *objects_.at(group_of(lead).front());
    nothing_sticks(leads.id, true);
    slot_[slot] = leads.id;
    leads.slot = slot;
    leads.open = leads.hangs = false;
    return true;
}

bool World::lock(int slot) {
    Object* o = alive(slot_[slot]);
    if (!o || copies[slot] || !(can_be_locked(o->def) || ((o->def == kBag || o->def == kCard) && pouches))) return false;
    o->tied = o->tied == slot ? -1 : slot;
    return true;
}

bool World::other_belt(int slot) {
    if (slot_[slot]) return false;
    for (auto& [id, o] : objects_)
        if (o->tied == slot) o->tied = -1;
    return true;
}

/// What is locked to a holster and in no hand the game puts back there by itself.
void World::go_back(Object& o) {
    if (slot_[o.tied]) crime("a holster is full twice: " + describe(o.id));
    slot_[o.tied] = o.id;
    o.slot = o.tied;
    o.moves_until = 0;
}
/// It is not there yet, and will be before a grinder is done with him.
bool World::flies_home(const Object& o) const { return o.tied >= 0 && o.slot < 0 && !o.enemy && !stays_there(o) && hand_with(o) < 0; }

bool World::open_bag(int h) {
    if (hand_[h].things.size() != 1) return false;
    Object& o = *objects_.at(hand_[h].things.front());
    if (o.def != kBag || o.stand != Object::Stand::Live) return false;
    o.open = !o.open;
    if (!o.open) o.hangs = false;
    return true;
}

bool World::hang_up(int h) {
    if (hand_[h].things.size() != 1) return false;
    Object& o = *objects_.at(hand_[h].things.front());
    if (o.def != kBag || o.stand != Object::Stand::Live) return false;
    o.hangs = !o.hangs;
    if (o.hangs) o.open = true;
    return true;
}

Thing World::into_a_slot(int h) {
    if (hand_[h].things.size() != 1) return 0;
    const Thing t = hand_[h].things.front();
    drop_from_hands(t);
    objects_.at(t)->in_a_slot = true;
    return t;
}
void World::out_of_the_slot(int h, Thing t) {
    Object* o = alive(t);
    if (!o) return;
    o->in_a_slot = false;
    // The game knows nothing of rails and of what the mod has put aside.
    if (o->stand == Object::Stand::Parked) o->stand = Object::Stand::Rails;
    hand_[h].things = {t};
    gripping[h] = true;
}

Thing World::plug_in(int h) {
    if (hand_[h].things.size() != 1) return 0;
    const Thing t = hand_[h].things.front();
    Object& o = *objects_.at(t);
    if (o.group || o.enemy || o.stand != Object::Stand::Live) return 0;
    drop_from_hands(t);
    gripping[h] = false;
    o.plugged = true;
    o.velocity = {};
    o.moves_until = 0;
    return t;
}

void World::goes_into_him(Thing t, EntityId enemy) {
    Pose at;
    Object& o = *objects_.at(t);
    if (!enemy_pose(enemy, at)) return;
    o.sticks_in = enemy;
    o.sticks_at = relative(at, o.pose);
}
void World::comes_out_of_him(Thing t) {
    if (Object* o = alive(t)) o->sticks_in = 0, o->moves_until = now + 0.3;
}

bool World::stab(int h, EntityId enemy, bool lets_go) {
    Pose at;
    if (hand_[h].things.size() != 1 || !enemy_pose(enemy, at)) return false;
    Object& o = *objects_.at(hand_[h].things.front());
    if (o.def != kJunk || o.group || o.stand != Object::Stand::Live) return false;
    if (lets_go) drop_from_hands(o.id), gripping[h] = false;
    o.sticks_in = enemy;
    o.sticks_at = {{0.1f, 0.2f, 0.1f}, {}};
    set_group_pose(o.id, at * o.sticks_at);
    return true;
}

bool World::draw(int h, int slot) {
    if (holds(h) || hand_[h].handle || !slot_[slot] || copies[slot]) return false;
    Object& o = *objects_.at(slot_[slot]);
    o.slot = -1;
    slot_[slot] = 0;
    set_group_pose(o.id, body(self) * kInHand[h]);
    const std::vector<Thing> all = group_of(o.id);
    comes_apart(all);
    if (!grab(h, o.id)) return false;
    if (o.def == kRound) hand_[h].things = all;
    return true;
}

bool World::draw_one(int h, int slot) {
    if (holds(h) || hand_[h].handle || !slot_[slot] || copies[slot]) return false;
    Object& o = *objects_.at(slot_[slot]);
    if (o.def != kRound || group_of(o.id).size() < 2) return draw(h, slot);
    leave_group(o);  // the next one has the holster
    set_group_pose(o.id, body(self) * kInHand[h]);
    return grab(h, o.id);
}

bool World::put_in_bag(int h, Thing bag) {
    Object* b = alive(bag);
    if (!holds(h) || !b || b->def != kBag || !(can_grip(*b) || b->worn)) return false;
    const std::vector<Thing> all = hand_[h].things;
    const Thing lead = group_of(all.front()).front();
    Object& o = *objects_.at(lead);
    if (o.def == kBag || o.def == kBelt || for_sale(o) || lead == bag || b->stored.size() > 5 || (all.size() > 1 && o.def != kRound)) return false;
    o.tied = -1;
    drop_from_hands(lead);
    // A handful of rounds goes in as one stack.
    for (Thing t : all) {
        drop_from_hands(t);
        if (t != all.front()) join_groups(o, *objects_.at(t));
    }
    gripping[h] = false;
    Object& leads = *objects_.at(group_of(lead).front());
    shares_its_fate(*b, leads);
    // On a stack of the same, if he holds it there.
    if (leads.def == kRound && random.chance(mischief.stacks))
        for (Thing in : b->stored)
            if (Object& there = *alive(in); there.def == kRound) {
                const int cell = there.cell;
                join_groups(there, leads);
                Object& first = *objects_.at(group_of(leads.id).front());
                std::replace(b->stored.begin(), b->stored.end(), in, first.id);
                for (Thing t : group_of(first.id)) objects_.at(t)->inside = 0;
                first.inside = bag, first.cell = cell;
                return true;
            }
    lay_into(*b, leads);
    return true;
}

bool World::put_in_stash(int h) {
    if (hand_[h].things.size() != 1) return false;
    const Thing lead = group_of(hand_[h].things.front()).front();
    if (for_sale(*objects_.at(lead))) return false;
    drop_from_hands(lead);
    gripping[h] = false;
    nothing_sticks(lead, true);
    objects_.at(lead)->tied = -1;
    objects_.at(lead)->stash = true;
    objects_.at(lead)->hangs = false;
    return true;
}

/// He puts it into something that a clear button has taken already, and has not heard of that yet: it goes as well.
void World::shares_its_fate(const Object& into, const Object& what) {
    if (const auto it = ledger.fate.find(into.soul); it == ledger.fate.end() || it->second == Ledger::Fate::There) return;
    std::map<Soul, int> all;
    count_souls(what, all);
    for (auto& [s, n] : all)
        if (s) ledger.set(s, Ledger::Fate::Open, "put into what was gone");
}

/// Rounds are one thing as long as they are put away together.
void World::comes_apart(const std::vector<Thing>& stack) {
    for (Thing t : stack)
        if (Object& o = *objects_.at(t); o.def == kRound) leave_group(o);
}

bool World::take_from_bag(int h, Thing bag, size_t which) {
    Object* b = alive(bag);
    if (holds(h) || hand_[h].handle || !b || !(can_grip(*b) || b->worn) || b->stored.empty()) return false;
    Object& o = *objects_.at(b->stored[which % b->stored.size()]);
    drop_from(b->stored, o.id);
    o.inside = 0;
    const std::vector<Thing> all = group_of(o.id);
    note_taken(*b, o.cell, false, all);
    for (Thing t : all) objects_.at(t)->stand = Object::Stand::Live;  // the game knows nothing of rails
    set_group_pose(o.id, body(self) * kInHand[h]);
    comes_apart(all);
    if (!grab(h, all.front())) return false;
    if (o.def == kRound) hand_[h].things = all;
    return true;
}

bool World::take_one_from_bag(int h, Thing bag, size_t which) {
    Object* b = alive(bag);
    if (holds(h) || hand_[h].handle || !b || !(can_grip(*b) || b->worn) || b->stored.empty()) return false;
    Object& o = *objects_.at(b->stored[which % b->stored.size()]);
    if (o.def != kRound || group_of(o.id).size() < 2) return take_from_bag(h, bag, which);
    note_taken(*b, o.cell, true, {o.id});
    leave_group(o);  // the next one has its place
    o.stand = Object::Stand::Live;
    set_group_pose(o.id, body(self) * kInHand[h]);
    return grab(h, o.id);
}

bool World::take_from_stash(int h, size_t which) {
    const std::vector<Thing> all = stash();
    if (holds(h) || hand_[h].handle || all.empty()) return false;
    Object& o = *objects_.at(all[which % all.size()]);
    o.stash = false;
    set_group_pose(o.id, body(self) * kInHand[h]);
    return grab(h, o.id);
}

bool World::join(int h, Thing t, bool half, bool asks) {
    Object* to = alive(t);
    if (hand_[h].things.size() != 1 || !to || !can_grip(*to)) return false;
    Object& part = *objects_.at(hand_[h].things.front());
    if (part.group || part.stand != Object::Stand::Live) return false;
    const bool coupled = part.def == kMagazine && to->def == kMagazine && !to->group;
    if (!coupled) {
        if (to->def != kGun || (part.def != kMagazine && part.def != kSight)) return false;
        for (Thing m : group_of(t))
            if (objects_.at(m)->def == part.def) return false;
    }
    if (to->id == part.id || ((asks || !coupled) && (!secure(part.id) || !secure(to->id)))) return false;
    part.half_in = half && part.def == kMagazine && !coupled;
    part.pose = to->pose * Pose{{0, part.def == kSight ? 0.1f : -0.15f, 0}, {}};
    shares_its_fate(*to, part);
    join_groups(*to, part);
    return true;
}

/// Takes the magazine or the sight that the hand is at, or any, out of the group.
bool World::split(int h) {
    if (hand_[h].things.size() != 1 || holds(1 - h)) return false;
    const std::vector<Thing> g = group_of(hand_[h].things.front());
    if (g.size() < 2) return false;
    Object& part = *objects_.at(g[1 + size_t(random.below(int(g.size()) - 1))]);
    const Thing keeps = g.front();
    leave_group(part);
    if (random.chance(0.5)) {
        hand_[h].things = {part.id};  // the gun falls
        for (Thing t : group_of(keeps)) objects_.at(t)->moves_until = now + 0.3;
    } else {
        hand_[h].things = {keeps};
        part.moves_until = now + 0.4;
        part.velocity = {0.5f, 0, 0};
    }
    return true;
}

bool World::load(int h, Thing into) {
    Object* o = alive(into);
    if (!holds(h) || !o || (o->def != kMagazine && o->def != kGun) || !can_grip(*o)) return false;
    Object& round = *objects_.at(hand_[h].things.back());
    if (round.def != kRound || o->rounds.size() >= (o->def == kGun ? 1u : 8u)) return false;
    if (!secure(round.id) || !secure(into)) return false;
    shares_its_fate(*o, round);
    o->rounds.push_back(round.soul);
    doom(round);
    if (!holds(h)) gripping[h] = false;
    return true;
}

bool World::eject(int h) {
    if (!holds(h)) return false;
    for (Thing t : group_of(hand_[h].things.front())) {
        Object& o = *objects_.at(t);
        if (o.def == kBox || o.rounds.empty()) continue;
        const Soul s = o.rounds.back();
        o.rounds.pop_back();
        Object& r = come_out(s, kRound, o);
        r.pose.p.x += 0.1f;
        r.velocity = {0.8f, 0, 0};
        r.moves_until = now + 0.6;
        return true;
    }
    return false;
}

bool World::pull(int h, Thing t) {
    Object* o = alive(t);
    if (!o || !can_grip(*o) || holds(h) || hand_[h].handle || o->def == kBox || o->rounds.empty()) return false;
    const Soul s = o->rounds.back();
    o->rounds.pop_back();
    Object& r = put(s, kRound, body(self) * kInHand[h]);
    r.from = o->id;  // for this the game has a function of its own
    hand_[h].things = {r.id};
    gripping[h] = true;
    return true;
}

bool World::fire(int h) {
    if (!holds(h)) return false;
    for (Thing t : group_of(hand_[h].things.front())) {
        Object& o = *objects_.at(t);
        if (o.def != kMagazine && o.def != kGun) continue;
        if (o.rounds.empty()) continue;
        finish(o.rounds.back(), sure(t), "fired");
        o.rounds.pop_back();
        return true;
    }
    return false;
}

bool World::toggle_laser(Thing t) {
    Object* o = alive(t);
    if (!o || o->def != kGun || o->stand != Object::Stand::Live) return false;
    o->laser = !o->laser;
    return true;
}

bool World::open_box(int h) {
    if (!holds(h)) return false;
    Object& o = *objects_.at(hand_[h].things.front());
    if (o.def != kBox) return false;
    for (Soul s : o.rounds) {
        Object& r = come_out(s, kRound, o);
        r.pose.p.y += 0.05f;
        r.moves_until = now + 0.4;
        r.velocity = {float(random.between(-1, 1)), 0, 0};
    }
    finish(o.soul, sure(o.id), "opened");
    o.rounds.clear();
    doom(o);
    gripping[h] = false;
    return true;
}

bool World::wear(int h) {
    if (!holds(h)) return false;
    Object& o = *objects_.at(hand_[h].things.front());
    for (auto& [id, other] : objects_)
        if (other->worn && !other->doomed && other->def == o.def) return false;
    if ((o.def != kBelt && o.def != kBag) || o.stand != Object::Stand::Live) return false;
    drop_from_hands(o.id);
    nothing_sticks(o.id, true);
    gripping[h] = false;
    o.worn = true;
    o.hangs = o.open = false;
    o.tied = -1;
    return true;
}

bool World::take_off(int h, u16 def) {
    if (holds(h) || hand_[h].handle) return false;
    for (auto& [id, o] : objects_)
        if (o->worn && !o->doomed && o->def == def) {
            o->worn = false;
            o->open = def == kBag && bags_open_off_the_back;
            set_group_pose(id, body(self) * kInHand[h]);
            return grab(h, id);
        }
    return false;
}

void World::push(Thing t, Vec3 velocity) {
    for (Thing m : group_of(t)) {
        Object& o = *objects_.at(m);
        if (o.stand != Object::Stand::Live) continue;
        o.velocity = velocity;
        o.moves_until = now + 0.5;
    }
}

bool World::enemy_can_take(Thing t) const {
    const Object* o = alive(t);
    if (!o || o->hidden || o->stand == Object::Stand::Parked || for_sale(*o)) return false;
    const std::vector<Thing> g = group_of(t);
    const Object& lead = *objects_.at(g.front());
    if (lead.inside || lead.slot >= 0 || lead.stash || lead.worn || lead.enemy || lead.plugged) return false;
    for (const HandState& h : hand_)
        for (Thing x : h.things)
            if (contains(g, x)) return false;
    return true;
}

void World::enemy_takes(Thing t, EntityId enemy) { objects_.at(group_of(t).front())->enemy = enemy; }

void World::enemy_drops(Thing t) {
    const std::vector<Thing> g = group_of(t);
    for (Thing m : g) {
        objects_.at(m)->enemy = 0;
        objects_.at(m)->moves_until = now + 0.4;
        objects_.at(m)->velocity = {0.3f, 0, 0};
    }
}

/// Of its group, with everything that is in it.
void World::count_souls(const Object& o, std::map<Soul, int>& count) const {
    for (Thing t : group_of(o.id)) {
        const Object& m = *objects_.at(t);
        if (m.soul) count[m.soul]++;
        for (Soul s : m.rounds)
            if (s) count[s]++;
        for (Thing in : m.stored) count_souls(*objects_.at(in), count);
    }
}

/// Used up here. If it is not surely mine nobody can say what becomes of it.
void World::finish(Soul s, bool mine, const char* how) {
    ledger.set(s, mine ? Ledger::Fate::Gone : Ledger::Fate::Open, how);
    finished.push_back({now, s});
}

/// Destroys a group with everything that is in it.
void World::use_up(Thing t, const char* how) {
    const std::vector<Thing> g = group_of(t);
    if (g.empty()) return;
    const Object& first = *objects_.at(g.front());
    // What a level makes on the machine of a guest is not a thing of its own.
    const bool own_copy = first.origin == Origin::World && self != rep::kHost && !first.handled;
    const bool real = (top(first).stand == Object::Stand::Live || first.stand == Object::Stand::Live) && !own_copy;
    std::function<void(Thing, bool)> finish_all;
    const auto finish_one = [&](const Object& o, bool mine) {
        if (o.soul) finish(o.soul, mine, how);
        for (Soul s : o.rounds)
            if (s) finish(s, mine, how);
        for (Thing in : o.stored) finish_all(in, mine);
    };
    finish_all = [&](Thing any, bool mine) {
        // Something in it can be the subject of a dispute of its own, also when nobody has heard of it yet.
        mine = mine && sure(any);
        for (Thing m : group_of(any)) finish_one(*objects_.at(m), mine && sure(m));  // (a friend's magazine can be clipped to it)
    };
    if (real) finish_all(t, sure(t));
    else if (!own_copy)  // a magazine that has just been clipped to one of a friend's
        for (Thing m : g)
            if (objects_.at(m)->stand == Object::Stand::Live) finish_one(*objects_.at(m), sure(m));
    for (Thing m : g) doom(*objects_.at(m), true);
}

void World::step(double time, double dt) {
    now = time;
    dt_ = dt;
    std::erase_if(objects_, [](const auto& e) { return e.second->doomed && !e.second->left; });
    for (auto& [id, p] : pictures_) p->frame();
    for (auto& [id, o] : objects_)
        if (o->folds_until > 0 && now >= o->folds_until) o->folds_until = 0, o->open = false;

    std::vector<Thing> all;
    for (auto& [id, o] : objects_) all.push_back(id);
    for (Thing t : all) {
        Object* o = alive(t);
        if (!o || (o->group && o->group->front() != t) || o->inside || o->stash || o->worn || o->slot >= 0) continue;
        const bool rails = o->stand == Object::Stand::Rails, parked = o->stand == Object::Stand::Parked;
        if (parked) continue;
        const bool in_hand = std::any_of(std::begin(hand_), std::end(hand_), [&](const HandState& h) {
            return std::any_of(h.things.begin(), h.things.end(), [&](Thing x) { return contains(group_of(t), x); });
        });
        if (Object* on = o->on_it ? alive(o->on_it) : nullptr; on && !in_hand && std::any_of(std::begin(hand_), std::end(hand_), [&](const HandState& h) { return contains(h.things, on->id); })) {
            // What it is in is in his hand, and it goes along with that.
            if (const Pose at = on->pose * inverse(o->sticks_at); distance(at.p, o->pose.p) > 1e-4f) set_group_pose(t, at), o->moves_until = now + 0.1;
            continue;
        }
        if (o->on_it)
            if (Object* on = alive(o->on_it)) {
                if (const Pose at = o->pose * o->sticks_at; distance(at.p, on->pose.p) > 1e-4f) set_group_pose(on->id, at), on->moves_until = now + 0.1;
            }
        if (in_hand || o->enemy) continue;
        if (o->stand == Object::Stand::Led && !o->sticks_in) continue;  // whoever has asked for that moves it
        // The game knows only of the hands of its own player.
        const auto mine_is_there = [&] { return distance(hand_of(body(self), 0), o->pose.p) < 0.25f || distance(hand_of(body(self), 1), o->pose.p) < 0.25f; };
        if (stays_there(*o)) o->back_at = now + 1;
        else if (o->tied >= 0 && o->stand == Object::Stand::Live && (now >= o->back_at || !mine_is_there())) {
            o->sticks_in = 0;
            go_back(*o);
            continue;
        }
        if (o->plugged) continue;
        if (o->sticks_in) {
            if (Pose at; enemy_pose(o->sticks_in, at)) set_group_pose(t, at * o->sticks_at);
            else o->sticks_in = 0, o->moves_until = now + 0.3;  // he is gone, and it falls
            continue;
        }
        // No stack of rounds is left lying about, unless it stands on rails.
        if (o->group && o->def == kRound && o->stand == Object::Stand::Live) comes_apart(group_of(t));
        if (random.chance(mischief.pit * dt)) {
            // The game puts back what must not be lost.
            if (never_lost(*o)) {
                if (!rails) set_group_pose(t, {{0, 0.2f, 0}, {}}), o->velocity = {}, o->moves_until = now + 0.3;
                continue;
            }
            // Somebody else can have his hand on it in this moment. And in the moment of a "clear" it counts for everybody.
            std::map<Soul, int> fallen;
            count_souls(*o, fallen);
            for (Thing m : group_of(t)) fallen.merge(told_of(m));
            use_up(t, "fell into a pit");
            for (auto& [s, n] : fallen) ledger.set(s, Ledger::Fate::Open, "or not");
            continue;
        }
        if (o->group) {
            const std::vector<Thing> g = *o->group;
            for (size_t i = 1; i < g.size(); i++) {
                Object& m = *objects_.at(g[i]);
                if (random.chance((rails ? mischief.restless : m.half_in ? 2.0 : 0.0) * dt)) {
                    const bool falls = m.half_in;
                    leave_group(m);
                    m.moves_until = now + (falls ? 0.4 : 0.1);
                    break;
                }
            }
        }
        if (rails && random.chance(mischief.lets_loose * dt)) o->loose = true;
        if (random.chance(mischief.spills * dt)) {
            Object& gun = *objects_.at(group_of(t).front());
            if (gun.def == kGun && !gun.rounds.empty()) {
                Object& r = put(gun.rounds.back(), kRound, gun.pose);
                r.from = gun.id;
                r.moves_until = now + 0.3;
                gun.rounds.pop_back();
            }
        }
        if (o->loose) {
            Pose p = o->pose;
            p.p.y -= 0.5f * float(dt);
            set_group_pose(t, p);
        }
        if (rails) continue;
        if (now < o->moves_until) {
            Pose p = o->pose;
            p.p += o->velocity * float(dt);
            // Nobody throws anything out of everybody's reach.
            if (length(p.p) > 2.5f) o->velocity = -o->velocity;
            else set_group_pose(t, p);
        } else if (mischief.trembles > 0) {
            if (!o->trembles_around) o->trembles_around = o->pose;
            const auto some = [&] { return mischief.trembles * float(random.between(-1, 1)); };
            set_group_pose(t, *o->trembles_around * Pose{{some(), some(), some()}, axis_angle({0, 1, 0}, some())});
        }
    }
    for (int h = 0; h < 2; h++) {
        if (now >= hand_[h].opens_at) release(h);
        if (hand_[h].handle && !handles_.count(hand_[h].handle)) hand_[h].handle = 0;
        std::erase_if(hand_[h].things, [&](Thing t) { return !alive(t); });
        for (size_t i = 0; i < hand_[h].things.size(); i++) {
            const Thing t = hand_[h].things[i];
            if (alive(t)->stand != Object::Stand::Live) continue;  // hangs where it is
            Pose p = body(self) * kInHand[h];
            p.p.y += 0.05f * float(i);
            set_group_pose(t, p);
        }
    }
    for (auto& [id, o] : objects_) {
        // The script of the box is on every machine that has one. It lets go of the hands and puts it back.
        if (!o->doomed && for_sale(*o) && length(Vec3{o->pose.p.x, 0, o->pose.p.z}) >= kStoreEnds) carry_out(id);
    }
    for (auto& [id, o] : objects_)
        if (o->enemy)
            if (Pose p; enemy_pose(o->enemy, p)) set_group_pose(id, p * kInHand[1] * Pose{{0, 0.1f * std::sin(float(now) * 3), 0}, {}});
}

std::vector<Thing> World::stash() const {
    std::vector<Thing> out;
    for (auto& [id, o] : objects_)
        if (!o->doomed && o->stash) out.push_back(id);
    return out;
}

// ---- looking at it from outside

std::map<Soul, World::Seen> World::seen() const {
    std::map<Soul, Seen> out;
    for (auto& [id, o] : objects_) {
        if (o->doomed || !o->soul) continue;
        const Object& t = top(*o);
        // What is in a bag that is not surely mine cannot be seen, and can be somewhere else by now.
        const bool inside = o->inside || (o->group && alive(o->group->front())->inside);
        if (inside && !sure(t.id)) continue;
        if (t.stand == Object::Stand::Live) out[o->soul].live++;
        else if (t.stand == Object::Stand::Led) out[o->soul].rails += !o->unseen && !o->hidden;
        else if (t.stand == Object::Stand::Rails && !o->hidden && (&t == o.get() || (o->group && !alive(o->group->front())->inside))) out[o->soul].rails++;
    }
    for (auto& [id, p] : pictures_)
        if (p->shown && p->soul) out[p->soul].ghosts++;
    return out;
}

int World::pictures(Soul s) const {
    const auto all = seen();
    const auto it = all.find(s);
    return it == all.end() ? 0 : it->second.all();
}

void World::souls(std::map<Soul, int>& count) const {
    for (auto& [id, o] : objects_) {
        if (o->doomed || top(*o).stand != Object::Stand::Live) continue;
        if (o->soul) count[o->soul]++;
        for (Soul s : o->rounds)
            if (s) count[s]++;
    }
}

/// `alike`: the same for groups that are led by different things on different machines.
void World::write_object(std::vector<u8>& out, const Object& o, bool alike) const {
    Writer w(out);
    w.varint(o.soul);
    w.u8(u8(o.def));
    w.bit(o.laser);
    w.bit(o.hangs);
    w.bit(o.half_in);
    w.bit(o.open);
    if (o.def == kGoods) {
        w.u8(o.store);
        w.bit(o.paid);
        w.varint(u64(o.price));
        for (float f : {o.home.p.x, o.home.p.y, o.home.p.z}) w.f32(f);
    }
    w.varint(o.rounds.size());
    for (Soul s : o.rounds) w.varint(told_round(s));
    w.varint(size_t(std::count_if(o.stored.begin(), o.stored.end(), [&](Thing t) { return !what_all_have(t).empty(); })));
    for (Thing t : o.stored) {
        std::vector<std::vector<u8>> all;
        for (Thing m : what_all_have(t)) write_object(all.emplace_back(), *objects_.at(m), alike);
        if (all.empty()) continue;
        if (alike) std::sort(all.begin(), all.end());
        w.u8(u8(alive(t)->cell + 1));
        w.varint(all.size());
        for (const auto& one : all) w.blob(one, 60000);
    }
}

std::vector<Thing> World::what_all_have(Thing t) const {
    std::vector<Thing> all = group_of(t);
    if (!all.empty() && is_strange(*objects_.at(all.front())) && objects_.at(all.front())->def != kRound) all.clear();
    std::erase_if(all, [&](Thing m) { return is_strange(*objects_.at(m)); });
    return all;
}

bool World::is_strange(const Object& o) const {
    return (only_mine.count(o.soul) && !told_as_another.count(o.soul)) || std::any_of(o.rounds.begin(), o.rounds.end(), [&](Soul s) { return only_mine.count(s) && nothing_like_it.count(s); });
}
Soul World::told_round(Soul s) const {
    if (!only_mine.count(s) || nothing_like_it.count(s)) return s;
    Soul& instead = instead_of_[s];
    if (!instead) {
        instead = ledger.create("a round of the game, told instead of one that only one player has");
        ledger.set(instead, Ledger::Fate::Open, "it is there when somebody else has got what that was in");
    }
    if (ledger.fate[s] == Ledger::Fate::There) ledger.set(s, Ledger::Fate::Open, "somebody else can get another one instead of it");
    return instead;
}
u16 World::tell_as_another(Thing t, bool on) {
    const Object* o = alive(t);
    if (!o || o->def == kBag || !on) {
        if (o) told_as_another.erase(o->soul);
        return 0xFFFF;
    }
    told_as_another.insert(o->soul);
    return o->def;
}
bool World::strange(Thing t) {
    const Object* o = alive(t);
    return o && is_strange(*o);
}

bool World::only_here(Thing t) { return alive(t) && !contains(what_all_have(t), t); }

std::string World::state_of(Thing t) const {
    std::vector<std::string> parts;
    for (Thing m : what_all_have(t)) {
        std::vector<u8> one;
        write_object(one, *objects_.at(m), true);
        parts.emplace_back(one.begin(), one.end());
    }
    std::sort(parts.begin(), parts.end());
    std::string all;
    for (const std::string& p : parts) all += p + "|";
    return all;
}

std::string World::describe(Thing t) const {
    const Object* o = alive(t);
    if (!o) return "nothing";
    static const char* const stands[] = {"live", "on rails", "parked", "led"};
    std::string s = testing::format("%s #%u (thing %u) %s at (%.2f %.2f %.2f)", name_of(o->def), o->soul, t, stands[int(o->stand)], o->pose.p.x, o->pose.p.y, o->pose.p.z);
    if (o->group) s += testing::format(", group of %d led by #%u", int(o->group->size()), alive(o->group->front())->soul);
    if (!o->rounds.empty() || !o->stored.empty()) s += testing::format(", with %d rounds and %d things in it", int(o->rounds.size()), int(o->stored.size()));
    if (o->def == kGoods) s += testing::format(", of store %d, %s", o->store, o->paid ? "paid for" : "for sale");
    if (o->laser) s += ", laser on";
    if (o->half_in) s += ", half in";
    if (o->hidden) s += ", hidden";
    if (o->inside) s += testing::format(", in the bag #%u", alive(o->inside)->soul);
    if (o->slot >= 0) s += testing::format(", in slot %d", o->slot);
    if (o->tied >= 0) s += testing::format(", locked to slot %d", o->tied);
    if (o->plugged) s += ", in a socket";
    if (o->shut) s += ", out of reach";
    if (o->passes) s += ", players pass it";
    if (o->stash) s += ", in the stash";
    if (o->worn) s += ", worn";
    for (int h = 0; h < 2; h++)
        if (contains(hand_[h].things, t)) s += h ? ", in the right hand" : ", in the left hand";
    return s;
}

// ---- the end of a scene

World::Luggage::Piece World::pack(const Object& o) const {
    Luggage::Piece p{o.soul, o.def, o.rounds, o.laser, {}, {}, o.tied >= 0 && (o.tied == o.slot || flies_home(o))};
    for (Thing t : o.stored) p.stored.push_back(pack(*objects_.at(t)));
    if (o.group && o.group->front() == o.id)
        for (size_t i = 1; i < o.group->size(); i++) {
            Object part = *objects_.at((*o.group)[i]);
            part.group = nullptr;
            p.joined.push_back(pack(part));
        }
    return p;
}

int World::hand_with(const Object& lead) const {
    int hand = -1;
    for (int h = 0; h < 2; h++)
        for (Thing t : hand_[h].things)
            if (contains(group_of(lead.id), t)) hand = h;
    return hand;
}
bool World::goes_along(Thing t) const {
    const std::vector<Thing> g = group_of(t);
    if (g.empty()) return false;
    const Object& o = *objects_.at(g.front());
    if (o.inside) return goes_along(o.inside);
    return !o.doomed && o.stand == Object::Stand::Live && !for_sale(o) && (hand_with(o) >= 0 || o.slot >= 0 || o.worn || o.stash || flies_home(o) || (hub && !o.marked));
}
World::Luggage World::goes_along() const {
    Luggage all;
    for (auto& [id, o] : objects_) {
        if (o->doomed || (o->group && o->group->front() != id) || o->inside || o->stand != Object::Stand::Live || for_sale(*o)) continue;
        const int hand = hand_with(*o);
        if (hand >= 0) all.hands[hand].push_back(pack(*o));
        else if (o->slot >= 0) all.slots[o->slot].push_back(pack(*o));
        else if (flies_home(*o)) all.slots[o->tied].push_back(pack(*o));
        else if (o->worn) all.worn.push_back(pack(*o));
        else if (o->stash || (hub && !o->marked)) all.stash.push_back(pack(*o));
    }
    return all;
}

World::Luggage World::end_scene() {
    const Luggage all = goes_along();
    std::map<Soul, int> here, goes;
    souls(here);
    for (auto& [id, o] : objects_) {
        // Put into somebody else's bag in the last moment.
        const bool inside = !o->doomed && (o->inside || (o->group && alive(o->group->front())->inside));
        if (inside && o->stand == Object::Stand::Live && top(*o).stand != Object::Stand::Live) {
            ledger.set(o->soul, Ledger::Fate::Open, "in a bag of a scene that is over");
            for (Soul s : o->rounds) ledger.set(s, Ledger::Fate::Open, "in a bag of a scene that is over");
        }
        if (o->doomed || (o->group && o->group->front() != id) || o->inside || o->stand == Object::Stand::Live) continue;
        const std::vector<Thing> g = group_of(id);
        const bool in_hand = std::any_of(std::begin(hand_), std::end(hand_), [&](const HandState& h) { return std::any_of(h.things.begin(), h.things.end(), [&](Thing t) { return contains(g, t); }); });
        if (in_hand || o->slot >= 0 || o->stash || o->worn) crime("my player takes something along that is not his: " + describe(id));
    }
    all.souls(goes);
    for (auto& [s, n] : here)
        if (!goes.count(s)) ledger.set(s, Ledger::Fate::Open, "stayed in a scene that is over");
    objects_.clear();
    groups_.clear();
    handles_.clear();
    builds_.clear();
    hand_[0] = hand_[1] = {};
    slot_[0] = slot_[1] = slot_[2] = 0;
    gripping[0] = gripping[1] = false;
    return all;
}

void World::Luggage::souls(std::map<Soul, int>& count) const {
    const std::function<void(const Piece&)> add = [&](const Piece& p) {
        if (p.soul) count[p.soul]++;
        for (Soul s : p.rounds)
            if (s) count[s]++;
        for (const Piece& i : p.stored) add(i);
        for (const Piece& i : p.joined) add(i);
    };
    for (const auto* list : {&hands[0], &hands[1], &slots[0], &slots[1], &slots[2], &stash, &worn})
        for (const Piece& p : *list) add(p);
}

Object& World::unpack(const Luggage::Piece& p, Vec3 at) {
    Object& o = put(p.soul, p.def, {at, {}});
    o.rounds = p.rounds;
    o.laser = p.laser;
    if (p.def == kGoods) o.paid = true, o.store = 1;
    for (const Luggage::Piece& i : p.stored) {
        Object& in = unpack(i, at);
        const Thing lead = group_of(in.id).front();
        objects_.at(lead)->inside = o.id;
        lay_into(o, *objects_.at(lead));
    }
    for (const Luggage::Piece& i : p.joined) join_groups(o, unpack(i, at));
    return o;
}

void World::unpack(const Luggage& all) {
    const Vec3 at = body(self).p;
    for (int h = 0; h < 2; h++)
        for (const auto& p : all.hands[h]) {
            hand_[h].things.push_back(unpack(p, at).id);
            gripping[h] = true;
        }
    for (int s = 0; s < 3; s++)
        for (const auto& p : all.slots[s]) {
            const Thing lead = group_of(unpack(p, at).id).front();
            objects_.at(lead)->slot = s;
            objects_.at(lead)->tied = p.tied ? s : -1;
            slot_[s] = lead;
        }
    for (const auto& p : all.stash) objects_.at(group_of(unpack(p, at).id).front())->stash = true;
    for (const auto& p : all.worn) unpack(p, at).worn = true;
}

void World::tell_again() {
    for (auto& [id, o] : objects_) o->told = false, o->from = 0;
}

// ---- the port

void World::births(std::vector<Born>& out) {
    for (auto& [id, o] : objects_) {
        if (o->told || o->doomed) continue;
        o->told = true;
        out.push_back({id, o->def, o->origin, o->key, o->from});
    }
}

void World::held(Hand hand, std::vector<Thing>& out) {
    for (Thing t : hand_[hand].things)
        if (alive(t)) out.push_back(t);
}

void World::in_slots(std::vector<Thing>& out) {
    for (Thing t : slot_)
        if (alive(t)) out.push_back(t);
    for (auto& [id, o] : objects_)
        if (!o->doomed && o->worn && o->def == kBelt) out.insert(out.end(), o->stored.begin(), o->stored.end());
}

bool World::hangs(Thing t) {
    const Object* o = alive(t);
    return o && o->hangs;
}

bool World::irreplaceable(Thing t) {
    const Object* o = alive(t);
    return o && o->def == kCard;
}

/// Or something that is in it.
bool World::never_lost(const Object& o) const {
    for (Thing m : group_of(o.id)) {
        const Object& one = *objects_.at(m);
        if (one.def == kCard || std::any_of(one.stored.begin(), one.stored.end(), [&](Thing in) { return never_lost(*objects_.at(in)); })) return true;
    }
    return false;
}

/// A bag on his back has stayed where he put it on, but what comes out of it is where he is.
Pose World::comes_out_at(const Object& bag) const { return bag.worn ? body(self) * kOnTheBack : bag.pose; }

Spot World::where(Thing t) {
    Spot s;
    if (const auto it = objects_.find(t); it != objects_.end() && it->second->left) return {Spot::In::Nothing};
    const Object* any = alive(t);
    if (!any) return s;
    const Object& o = *objects_.at(group_of(t).front());
    s.tied = o.tied >= 0;
    s.tied_slot = u8(std::max(o.tied, 0));
    s.plugged = s.tied && o.plugged;
    s.in = Spot::In::Open;
    if (for_sale(o)) {
        s.goods = sells_here(o.store) ? Spot::Goods::Common : Spot::Goods::Own;
        s.store = o.store;
    }
    if (o.slot >= 0) {
        s.in = Spot::In::Slot;
        s.slot = u8(o.slot);
        s.pose = {{0.05f, 0, 0}, {}};
        s.scale = 0.5f;
        s.copies = copies[o.slot];
    } else if (o.stash) {
        s.in = Spot::In::Private;
    } else if (o.worn) {
        s.in = Spot::In::Private;
        s.on_me = true;
    } else if (const Object* bag = alive(o.inside)) {
        if (bag->worn && bag->def == kBelt) {
            s.in = Spot::In::Slot;
            s.slot = 5;
            s.pose = {{0.1f * float(std::find(bag->stored.begin(), bag->stored.end(), o.id) - bag->stored.begin()), 0, 0}, {}};
        } else {
            s.in = Spot::In::Private;
            s.inside = o.inside;
            s.on_me = bag->worn;
        }
    }
    return s;
}

void World::group(Thing t, std::vector<Thing>& out) {
    if (const auto it = objects_.find(t); it != objects_.end() && it->second->left) return out.push_back(t);
    if (const auto it = misnamed.find(t); it != misnamed.end() && ++asked_misnamed) {
        if (asked_misnamed > 20'000) std::printf("FAILED it is looked at without end\n"), std::fflush(stdout), std::_Exit(1);  // the stack would not last
        t = it->second;
    }
    const std::vector<Thing> g = group_of(t);
    out.insert(out.end(), g.begin(), g.end());
}

void World::stored_in(Thing t, std::vector<Thing>& out) {
    for (Thing m : group_of(t))
        for (Thing in : objects_.at(m)->stored) {
            const std::vector<Thing> g = group_of(in);
            out.insert(out.end(), g.begin(), g.end());
            stored_in(in, out);
        }
}

Pose World::pose(Thing t) {
    const Object* o = alive(t);
    return o ? o->pose : Pose{};
}

bool World::jumped(Thing t) {
    Object* o = alive(t);
    return o && std::exchange(o->teleported, false);
}

bool World::asleep(Thing t) {
    if (!alive(t)) return false;
    const Object& first = *objects_.at(group_of(t).front());
    return now >= first.moves_until && !first.sticks_in && (mischief.trembles == 0 || first.stand != Object::Stand::Live);
}

void World::goes_into(Thing blade, Thing other) {
    Object &o = *objects_.at(blade), &on = *objects_.at(other);
    o.on_it = other;
    o.sticks_at = relative(o.pose, on.pose);
    o.moves_until = on.moves_until = now + 0.3;
}

bool World::stuck_in(Thing t, Cut& cut) {
    cut = {};
    for (Thing m : group_of(t))
        if (const Object* o = alive(m); o && o->on_it && alive(o->on_it)) cut = {rep::kNoEntity, 0, m, 0, false, o->on_it};
    for (Thing m : group_of(t))
        if (const Object* o = alive(m); o && o->sticks_in) return cut = {o->sticks_in == kMyOwn ? EntityId(rep::kNoEntity) : o->sticks_in, 2, m, 0, false}, true;
    return false;
}

void World::lead(Thing t) {
    for (Thing m : group_of(t)) {
        Object& o = *objects_.at(m);
        for (const HandState& h : hand_)
            if (contains(h.things, m)) crime("led in my hand: " + describe(m));
        if (o.soft || o.hidden) crime("led, and it touches nothing: " + describe(m));
        o.stand = Object::Stand::Led;
        o.tied = -1;
        o.loose = o.plugged = false;
        o.marked = o.handled = true;
    }
}

void World::unseen(Thing t, bool on) {
    Object* o = alive(t);
    if (!o) return;
    if (o->stand != Object::Stand::Led) crime("said to be unseen, and it is not led: " + describe(t));
    o->unseen = on;
}

/// The game finds it out in the first frame in which it stands there.
bool World::can_strike(Thing t) { return !started_.insert(t).second; }

bool World::adopt(Thing t, const Cut& cut) {
    Pose at;
    Object* o = alive(cut.with);
    if (cut.in) {
        if (!o || !alive(cut.in)) return false;
        for (Thing one : {cut.with, cut.in})
            if (top(*alive(one)).stand != Object::Stand::Live) crime("joined, and one of the two is on rails: " + describe(one));
        goes_into(cut.with, cut.in);
        return adopted++, true;
    }
    if (!o || !contains(group_of(t), cut.with) || !enemy_pose(cut.body, at) || !pulls_slowly) return false;
    if (top(*o).stand != Object::Stand::Live && top(*o).stand != Object::Stand::Led) crime("joined to somebody on rails: " + describe(t));
    goes_into_him(cut.with, cut.body);
    adopted++;
    return true;
}

void World::hand_over(Thing from, Thing to) {
    Object *a = alive(from), *b = alive(to);
    if (!a || !b || !a->sticks_in) return;
    goes_into_him(to, a->sticks_in);
    a->sticks_in = 0;
    handed_over++;
}

/// Also where each part of a group sits: one that was taken off and put back somewhere else looks different.
u32 World::mark(Thing t) {
    std::string all = state_of(t);
    const std::vector<Thing> g = group_of(t);
    for (Thing m : g) {
        const Vec3 p = relative(objects_.at(g.front())->pose, objects_.at(m)->pose).p;
        for (float f : {p.x, p.y, p.z}) all += testing::format(" %ld", std::lround(f * 100));
    }
    return u32(hash64({reinterpret_cast<const u8*>(all.data()), all.size()}));
}

bool World::at_rest(Thing t) {
    for (Thing m : group_of(t))
        if (now < objects_.at(m)->settles_at) return false;
    return true;
}

void World::save(Thing t, const Content* before, Saved& out, bool alone) {
    saves++;
    out = {};
    std::vector<Thing> g = what_all_have(t);
    if (alone && !g.empty()) g = {t};
    if (g.empty()) {
        crime("something is written down that is gone, or that nobody else has");
        return;
    }
    if (g.size() > 2 && random.chance(0.5)) std::swap(g[1], g[2]);  // the order is the game's business
    // First where each one is in the group, then what it is. The first is never the same to the last bit.
    std::vector<u8> state;
    Writer w(state);
    w.varint(g.size());
    for (Thing m : g) {
        std::vector<u8> one;
        write_object(one, *objects_.at(m));
        w.blob(one, 60000);
    }
    Writer all(out.payload);
    all.u8(u8(g.size()));
    for (Thing m : g) {
        const Pose rel = relative(objects_.at(g.front())->pose, objects_.at(m)->pose);
        for (float f : {rel.p.x, rel.p.y, rel.p.z, rel.q.x, rel.q.y, rel.q.z, rel.q.w}) all.f32(f);
    }
    all.raw(state);
    if (mischief.monster != 0xFFFF) {
        std::vector<Thing> with_content = g;
        stored_in(t, with_content);
        for (Thing m : with_content)
            if (objects_.at(m)->def == mischief.monster) out.payload.resize(70000);
    }
    std::vector<Thing> bags = g;
    for (size_t i = 0; i < bags.size(); i++)
        for (Thing lead : objects_.at(bags[i])->stored) {
            const std::vector<Thing> group = what_all_have(lead);
            for (size_t n = 0; n < group.size(); n++) objects_.at(group[n])->written = int(n);
            bags.insert(bags.end(), group.begin(), group.end());
        }
    out.things = g;
    out.identity = hash64(state) | 1;
    if (!before || before->payload.empty() || before->payload[0] != g.size()) return;
    const size_t poses = 28 * g.size();
    const Bytes old = before->payload.subspan(1 + poses);
    if (!std::equal(old.begin(), old.end(), state.begin(), state.end())) return;
    Reader was(before->payload.subspan(1, poses)), is(Bytes(out.payload).subspan(1, poses));
    out.same = true;
    for (size_t i = 0; i < poses / 4; i++) out.same &= std::abs(was.f32() - is.f32()) < 0.01f;
    if (!out.same) out.identity = hash64(out.payload) | 1;
}

Object* World::read_object(Reader& r, const Pose& at, bool plain, bool copy) {
    const auto renew = [&](Soul s) { return copy && s ? ledger.create("copy") : s; };
    const Soul soul = renew(Soul(r.varint()));
    Object& o = put(soul, r.u8(), at);
    o.stand = Object::Stand::Parked;
    o.plain = plain;
    o.laser = r.bit() && !plain;
    o.hangs = r.bit() && !plain;
    o.half_in = r.bit() && !plain;
    o.open = r.bit() && !plain;
    if (o.def == kGoods) {
        o.store = r.u8();
        o.paid = r.bit();
        o.price = int(r.varint());
        o.home = {{r.f32(), r.f32(), r.f32()}, {}};
    }
    const size_t rounds = r.count(1000);
    for (size_t i = 0; i < rounds; i++) {
        const Soul s = renew(Soul(r.varint()));
        // What it was joined to could not be made, and what is written about itself is how it was before that.
        if (!plain && ledger.left_out.count(soul)) ledger.torn.insert(s);
        if (!plain) o.rounds.push_back(s);
        else if (s) ledger.leave_out(s, "was in something that could only be made from its definition");
    }
    const size_t stored = r.count(1000);
    for (size_t i = 0; i < stored; i++) {
        const int cell = int(r.u8()) - 1;
        const size_t n = r.count(64);
        Object* first = nullptr;
        for (size_t m = 0; m < n; m++) {
            Reader one(r.blob(60000));
            Object* in = read_object(one, at, plain, copy);
            in->written = int(m);
            if (!first) first = in;
            else join_groups(*first, *in);
        }
        if (!first) continue;
        lay_into(o, *objects_.at(group_of(first->id).front()), cell);
    }
    return &o;
}

namespace {
void count_written(Reader& r, std::map<Soul, int>& count) {
    if (const Soul s = Soul(r.varint())) count[s]++;
    const u8 def = r.u8();
    r.bit(), r.bit(), r.bit(), r.bit();
    if (def == kGoods) r.u8(), r.bit(), r.varint(), r.f32(), r.f32(), r.f32();
    for (size_t n = r.count(1000); n > 0 && r.ok(); n--)
        if (const Soul s = Soul(r.varint())) count[s]++;
    for (size_t n = r.count(1000); n > 0 && r.ok(); n--) {
        r.u8();
        for (size_t m = r.count(64); m > 0 && r.ok(); m--) {
            Reader one(r.blob(60000));
            count_written(one, count);
        }
    }
}
}  // namespace

void World::count_souls(Bytes payload, std::map<Soul, int>& count) {
    Reader r(payload);
    r.raw(28 * size_t(r.u8()));
    for (size_t n = r.count(64); n > 0 && r.ok(); n--) {
        Reader one(r.blob(60000));
        count_written(one, count);
    }
}

bool World::paid_in(Bytes payload) {
    Reader r(payload);
    r.raw(28 * size_t(r.u8()));
    if (r.count(64) != 1) return false;
    Reader one(r.blob(60000));
    one.varint();
    if (one.u8() != kGoods) return false;
    one.bit(), one.bit(), one.bit(), one.bit(), one.u8();
    return one.bit() && one.ok();
}

std::set<Soul> World::things_in(Bytes payload) {
    std::set<Soul> all;
    Reader r(payload);
    r.raw(28 * size_t(r.u8()));
    for (size_t n = r.count(64); n > 0 && r.ok(); n--)
        if (const Soul s = Soul(Reader(r.blob(60000)).varint())) all.insert(s);
    return all;
}

Progress World::build(u32 job, const BuildOrder& order, std::vector<Thing>& out) {
    const auto [it, fresh] = builds_.try_emplace(job, random.below(mischief.slowest_build));
    if (it->second-- > 0 && !order.at_once) return Progress::Working;
    builds_.erase(it);
    if (!order.plain && random.chance(mischief.build_fails)) {
        failed_builds++;
        return Progress::Failed;
    }
    builds++;
    if (order.payload.empty()) {
        // Nobody knows which one it was.
        Object& o = put(ledger.create("made from its definition"), order.def, order.pose);
        ledger.set(o.soul, Ledger::Fate::Open, "of an unknown one");
        o.stand = Object::Stand::Parked;
        o.told = true;
        out.push_back(o.id);
        return Progress::Done;
    }
    Reader r(order.payload);
    std::vector<Pose> places(r.u8());
    for (Pose& p : places)
        for (float* f : {&p.p.x, &p.p.y, &p.p.z, &p.q.x, &p.q.y, &p.q.z, &p.q.w}) *f = r.f32();
    const size_t n = r.count(64);
    Object* first = nullptr;
    for (size_t i = 0; i < n; i++) {
        Reader one(r.blob(60000));
        if (order.plain && int(i) != order.leads) {
            // It has to be made from its definition as well, and then nobody knows which one it was.
            const Soul s = Soul(one.varint());
            if (s) ledger.leave_out(s, "was joined to something that could only be made from its definition");
            one.u8(), one.bit(), one.bit(), one.bit(), one.bit();
            for (size_t rounds = one.count(1000); rounds > 0; rounds--)
                if (const Soul in = Soul(one.varint())) ledger.leave_out(in, "was in something that could not be made");
            continue;
        }
        Object* o = read_object(one, order.pose * places[i], order.plain, order.copy);
        o->told = true;
        out.push_back(o->id);
        if (first) join_groups(*first, *o);
        else first = o;
    }
    return Progress::Done;
}

bool World::is_bag(Thing t) {
    const Object* o = alive(t);
    return o && o->def == kBag && !o->group;
}

bool World::cells_of(Bytes bytes, Soul& bag, bool& hangs, bool& open, std::vector<Lies>& out) {
    Reader payload(bytes);
    payload.raw(28 * size_t(payload.u8()));
    if (payload.count(64) != 1) return false;
    Reader r(payload.blob(60000));
    bag = Soul(r.varint());
    if (r.u8() != kBag) return false;
    r.bit();
    hangs = r.bit();
    r.bit();
    open = r.bit();
    for (size_t n = r.count(1000); n > 0; n--) r.varint();
    out.resize(r.count(1000));
    for (Lies& w : out) {
        w.cell = int(r.u8()) - 1;
        w.all.resize(r.count(64));
        for (auto& one : w.all) {
            const Bytes blob = r.blob(60000);
            one.assign(blob.begin(), blob.end());
            w.souls.push_back(Soul(Reader(blob).varint()));
        }
        w.sorted = w.all;
        std::sort(w.sorted.begin(), w.sorted.end());
    }
    return r.ok();
}

/// As the glue does it: what is there and stays is not touched, and one thing comes or goes with each call.
Progress World::follow(u32 job, Thing bag, const Changes& c) {
    Object* b = alive(bag);
    if (!b || !is_bag(bag)) return Progress::Failed;
    if (b->stand == Object::Stand::Live) crime("changed although it is mine: " + describe(bag));
    const auto [it, fresh] = builds_.try_emplace(job, random.below(mischief.slowest_build));
    if (it->second-- > 0) return Progress::Working;
    it->second = 0;
    const auto end = [&](Progress p) { return builds_.erase(job), p; };
    if (random.chance(std::max(mischief.build_fails, mischief.changes_fail))) return failed_builds++, end(Progress::Failed);

    Soul of = 0;
    bool hangs = false, open = false;
    std::vector<Lies> wants;
    if (!cells_of(c.order.payload, of, hangs, open, wants) || of != b->soul) return end(Progress::Failed);
    for (Lies& w : wants)
        for (Thing t : c.out)
            if (const Object* o = alive(t)) w.out |= contains(w.souls, o->soul);
    std::vector<Thing> gone;
    bool waits = false;
    for (Thing lead : b->stored) {
        // What my player has put on a stack does not count, neither for that nor against it.
        std::vector<Thing> told;
        for (Thing m : group_of(lead))
            if (std::find(c.in.begin(), c.in.end(), m) == c.in.end()) told.push_back(m);
        if (told.empty()) continue;
        std::vector<std::vector<u8>> all;
        for (Thing m : told) write_object(all.emplace_back(), *objects_.at(m));
        std::sort(all.begin(), all.end());
        const int cell = alive(lead)->cell;
        // Of a stack that a round has been taken off the rest still lies there.
        const auto rest = [&](const Lies& w) {
            return w.out && std::all_of(told.begin(), told.end(), [&](Thing m) { return contains(w.souls, objects_.at(m)->soul); });
        };
        const auto same = std::find_if(wants.begin(), wants.end(), [&](const Lies& w) { return !w.here && w.cell == cell && (w.sorted == all || rest(w)); });
        if (same != wants.end()) {
            same->here = lead;
            for (Thing m : group_of(lead)) {
                Object& one = *objects_.at(m);
                one.written = int(std::find(same->souls.begin(), same->souls.end(), one.soul) - same->souls.begin());
            }
        }
        else if (told.size() == group_of(lead).size()) gone.push_back(lead);
        else waits = true;  // it has gone, but for what my player has put on it
    }
    const auto take_out = [&](Thing lead) {
        emptied++;
        for (Thing m : group_of(lead)) destroy(m);
    };
    for (Lies& w : wants) {
        if (w.here || w.out) continue;
        for (Thing t : std::vector<Thing>(b->stored))
            if (alive(t)->cell == w.cell) take_out(t);
        Object* first = nullptr;
        for (const auto& blob : w.all) {
            Reader one(blob);
            Object* in = read_object(one, b->pose, false, false);
            in->written = int(&blob - w.all.data());
            if (first) join_groups(*first, *in);
            else first = in;
        }
        filled++;
        lay_into(*b, *objects_.at(group_of(first->id).front()), w.cell);
        return Progress::More;
    }
    if (!gone.empty()) {
        if (contains(std::vector<u16>(c.coming.begin(), c.coming.end()), alive(gone.front())->def)) return Progress::Working;
        take_out(gone.front());
        return Progress::More;
    }
    if (waits) return Progress::Working;
    // One of a stack is out, and another one is neither there nor in his hand.
    for (const Lies& w : wants) {
        std::vector<Thing> known = w.here ? group_of(w.here) : std::vector<Thing>{};
        for (Thing t : c.out)
            if (const Object* o = alive(t); w.out && o && contains(w.souls, o->soul)) known.push_back(t);
        if (w.out && known.size() < w.souls.size()) return Progress::Working;
    }
    b->hangs = hangs;
    if (c.open != Changes::Open::AsItIs) b->open = c.open == Changes::Open::ByContent ? open : c.open == Changes::Open::Yes;
    // Written down again it says the same.
    std::vector<Thing> order;
    for (const Lies& w : wants)
        if (w.here) order.push_back(w.here);
    for (Thing t : b->stored)
        if (!contains(order, t)) order.push_back(t);
    b->stored = order;
    return end(Progress::Done);
}

bool World::opened(Thing t, Opened& out) {
    const Object* o = alive(t);
    if (!o || o->def != kBag) return false;
    out = {o->open, o->hangs};
    return true;
}

void World::destroy(Thing t) {
    if (Object* o = alive(t)) doom(*o);
}

void World::make_live(Thing t, Vec3 velocity) {
    for (Thing m : group_of(t)) {
        Object& o = *objects_.at(m);
        if (o.unseen) crime("my player has it, and it is unseen: " + describe(m));
        o.stand = Object::Stand::Live;
        o.marked = o.loose = o.soft = o.shut = o.in_hand = false;
        o.velocity = velocity;
        o.moves_until = now + (length(velocity) > 0.05f ? 0.4 : 0.05);
        if (o.hidden) crime("a hidden thing is given to the player: " + describe(m));
    }
    if (group_of(t).empty()) crime("something is made live that is gone");
}

void World::put_on_rails(Thing t) {
    for (Thing m : group_of(t)) {
        Object& o = *objects_.at(m);
        for (const HandState& h : hand_)
            if (contains(h.things, m)) crime("on rails in my hand: " + describe(m));
        if (o.unseen) crime("on rails and unseen: " + describe(m));
        o.stand = Object::Stand::Rails;
        o.tied = -1;
        o.loose = o.plugged = false;
        o.sticks_in = 0;  // the mod carries it along now
        o.on_it = 0;
        for (const auto& [id, other] : objects_)
            if (other->on_it == m) crime("on rails, and somebody's blade is in it: " + describe(m));
        o.marked = o.handled = true;
        o.velocity = {};
    }
}

bool World::off_the_rails(Thing t) {
    for (Thing m : group_of(t))
        if (objects_.at(m)->loose) return true;
    return false;
}

void World::park(Thing t) {
    nothing_sticks(t, true);
    for (Thing m : group_of(t)) {
        Object& o = *objects_.at(m);
        for (const HandState& h : hand_)
            if (contains(h.things, m)) crime("parked in my hand: " + describe(m));
        if (o.stand == Object::Stand::Live) crime("parked although it is mine: " + describe(m));
        o.stand = Object::Stand::Parked;
        o.tied = -1;
        o.loose = false;
        o.marked = true;
    }
}

void World::move(Thing t, const Pose& to) {
    const Object* o = alive(t);
    if (!o) return;
    if (o->stand == Object::Stand::Live) crime("moved although it is mine: " + describe(t));
    if (!finite(to)) crime("moved to nowhere");
    set_group_pose(t, to);
}

void World::hide(Thing t, bool hidden) {
    Object* o = alive(t);
    if (!o) return;
    if (hidden && o->stand == Object::Stand::Live) crime("hidden although it is mine: " + describe(t));
    o->hidden = hidden;
}

void World::in_a_body(Thing t, bool inside) {
    for (Thing m : group_of(t)) {
        Object& o = *objects_.at(m);
        if (o.stand == Object::Stand::Live) crime("soft although it is mine: " + describe(m));
        o.soft = inside;
    }
}

void World::out_of_reach(Thing t, bool on) {
    for (Thing m : group_of(t)) {
        Object& o = *objects_.at(m);
        if (o.stand == Object::Stand::Live) crime("out of reach although it is mine: " + describe(m));
        for (const HandState& h : hand_)
            if (on && contains(h.things, m)) crime("out of reach, and in my hand: " + describe(m));
        o.shut = on;
    }
}

void World::in_a_hand(Thing t, bool on, bool reachable) {
    Object* o = alive(t);
    if (!o) return;
    if (o->stand == Object::Stand::Live) crime("in the hand of somebody else although it is mine: " + describe(t));
    if (!on && reachable) crime("within reach of a hand and in none");
    if (on) nothing_sticks(t, false);
    o->in_hand = on;
    o->shows_lock &= on;
    o->reachable = reachable;
}

void World::show_open(Thing t, const Opened& now_so, bool, bool at_once) {
    Object* o = alive(t);
    if (!o) return;
    if (o->stand == Object::Stand::Live) crime("opened or shut although it is mine: " + describe(t));
    o->shows_lock = now_so.fixed;
    if (o->open && !now_so.open && !at_once) {
        o->folds_until = now + 0.2;
    } else {
        o->folds_until = 0;
        o->open = now_so.open;
    }
}

void World::note_taken(const Object& bag, int cell, bool one, const std::vector<Thing>& things) {
    if (bag.stand == Object::Stand::Live) return;
    if (taken_.size() > 50) taken_.erase(taken_.begin());
    // The last one of a stack that others have been taken off a moment ago: the bag is told with all of them still.
    one |= things.size() == 1 && std::any_of(taken_.begin(), taken_.end(), [&](const Taken& t) {
        const Object* before = alive(t.things.front());
        return t.bag == bag.id && t.cell == cell && t.one && before && before->inside != bag.id && before->def == alive(things.front())->def;
    });
    Taken& t = taken_.emplace_back(Taken{bag.id, cell, one, things, {}});
    std::stable_sort(t.things.begin(), t.things.end(), [&](Thing a, Thing b) { return objects_.at(a)->written < objects_.at(b)->written; });
    for (Thing m : t.things) write_object(t.as_made.emplace_back(), *objects_.at(m));
}

bool World::lay_of(Thing bag, Thing what, Lay& out, std::vector<Thing>& all) {
    for (auto t = taken_.rbegin(); t != taken_.rend(); ++t)
        if (t->bag == bag && contains(t->things, what)) {
            const Object* first = alive(t->things.front());
            if (!first || t->cell < 0) return false;
            out = {0, u8(t->cell), 0, first->def, u8(t->things.size()), t->one};
            all = t->things;
            return true;
        }
    return false;
}

bool World::as_told(const std::vector<Thing>& all, const Content& content) {
    Reader r(content.payload);
    r.raw(28 * size_t(r.u8()));
    std::vector<std::vector<u8>> told, made;
    for (size_t n = r.count(64); n > 0; n--) {
        const Bytes one = r.blob(60000);
        told.emplace_back(one.begin(), one.end());
    }
    for (Thing t : all)
        for (auto taken = taken_.rbegin(); taken != taken_.rend(); ++taken)
            if (const auto at = std::find(taken->things.begin(), taken->things.end(), t); at != taken->things.end()) {
                made.push_back(taken->as_made[size_t(at - taken->things.begin())]);
                break;
            }
    return told == made;  // also in this order, for so they are matched with the items
}

bool World::lies_in(const std::vector<Thing>& all, const Content& bag) {
    Soul of = 0;
    bool hangs = false, open = false;
    std::vector<Lies> lie;
    if (!cells_of(bag.payload, of, hangs, open, lie)) return false;
    for (auto t = taken_.rbegin(); t != taken_.rend(); ++t) {
        if (t->things != all) continue;
        std::vector<std::vector<u8>> made = t->as_made;
        std::sort(made.begin(), made.end());
        return std::any_of(lie.begin(), lie.end(), [&](const Lies& l) { return l.cell == t->cell && (t->one ? contains(l.all, made.front()) : l.sorted == made); });
    }
    return false;
}

bool World::take_out(Thing bag, const Lay& at, std::vector<Thing>& out) {
    Object* b = alive(bag);
    out.clear();
    if (!b || b->stand != Object::Stand::Live) return crime("taken out of a bag that is not mine"), false;
    for (Thing lead : b->stored) {
        const Object& o = *alive(lead);
        if (o.cell != at.x) continue;
        const std::vector<Thing> all = what_all_have(lead);
        if (all.empty()) return false;
        if (o.def != at.def || (at.one ? o.def != kRound : all.size() != at.many)) return false;
        const Pose where = comes_out_at(*b);
        const bool held = std::any_of(std::begin(hand_), std::end(hand_), [&](const HandState& h) { return contains(h.things, bag); });
        for (Thing t : all) held ? void(out_of_a_lying_bag.erase(objects_.at(t)->soul)) : void(out_of_a_lying_bag.insert(objects_.at(t)->soul));
        if (at.one && all.size() > 1) {
            Object& first = *alive(lead);
            leave_group(first);
            set_group_pose(first.id, where);
            first.moves_until = now + 0.3;
            out = {lead};
        } else {
            take_away(lead);
            out = all;
            std::stable_sort(out.begin(), out.end(), [&](Thing a, Thing b) { return objects_.at(a)->written < objects_.at(b)->written; });
            if (objects_.at(lead)->group && out.size() == objects_.at(lead)->group->size()) *objects_.at(lead)->group = out;  // and so it is written down when it is one for itself
        }
        return true;
    }
    return false;
}

bool World::laid(Thing bag, Thing what, Into& out, bool& stack) {
    const Object* o = alive(what);
    if (!o || !alive(bag)) return false;
    const Object& lead = *objects_.at(group_of(what).front());
    if (lead.inside != bag || lead.cell < 0) return false;
    const std::vector<Thing> group = group_of(what);
    for (size_t n = 0; n < group.size(); n++) objects_.at(group[n])->written = int(n);
    out.x = u8(lead.cell);
    stack = lead.def == kRound;
    return true;
}

bool World::put_in(Thing bag, Thing what, const Into& at) {
    Object* b = alive(bag);
    if (!b || !alive(what)) return false;
    if (b->stand != Object::Stand::Live || alive(what)->stand != Object::Stand::Live) crime("put into a bag although one of them is not mine: " + describe(what));
    Object& lead = *objects_.at(group_of(what).front());
    if (lead.def == kBag || lead.def == kBelt || lead.inside || lead.id == bag) return false;
    lead.tied = -1;
    for (Thing in : b->stored)
        if (Object& there = *alive(in); there.cell == at.x && there.def == kRound && lead.def == kRound) {
            const int cell = there.cell;
            join_groups(there, lead);
            Object& leads = *objects_.at(group_of(lead.id).front());
            std::replace(b->stored.begin(), b->stored.end(), in, leads.id);
            there.inside = lead.inside = 0;
            leads.inside = bag, leads.cell = cell;
            return true;
        }
    if (b->stored.size() > 5) return false;
    const bool taken = std::any_of(b->stored.begin(), b->stored.end(), [&](Thing in) { return alive(in)->cell == at.x; });
    lay_into(*b, lead, taken ? kFree : at.x);
    return true;
}

void World::put_back(Thing bag, const std::vector<Thing>& all) {
    Object* b = alive(bag);
    if (!b) return;
    for (Thing t : all) {
        Object& lead = *alive(group_of(t).front());
        if (lead.inside == bag) continue;
        const int cell = lead.cell;
        const auto there = std::find_if(b->stored.begin(), b->stored.end(), [&](Thing in) { return alive(in)->cell == cell && alive(in)->def == kRound && lead.def == kRound; });
        if (there == b->stored.end()) {
            lay_into(*b, lead, cell);
            continue;
        }
        if (b->stand != Object::Stand::Live)
            for (Thing m : group_of(lead.id)) objects_.at(m)->stand = Object::Stand::Parked;
        Object& other = *alive(*there);
        join_groups(other, lead);
        Object& first = *objects_.at(group_of(lead.id).front());
        *there = first.id;
        for (Thing m : group_of(first.id)) objects_.at(m)->inside = 0;
        first.inside = bag, first.cell = cell;
    }
}

bool World::folds(Thing t) {
    const Object* o = alive(t);
    return o && o->folds_until > 0;
}

bool World::near_a_hand(Thing t) {
    const Object* o = alive(t);
    return o && !dead && !no_body.count(self) && distance(o->pose.p, body(self).p) < kReach + 0.3f;
}

bool World::separate(Thing t) {
    Object* o = alive(t);
    if (!o) return false;
    // Two magazines always come apart: the game has a function of its own for that.
    const std::vector<Thing> g = group_of(t);
    const bool clipped = std::all_of(g.begin(), g.end(), [&](Thing x) { return objects_.at(x)->def == kMagazine; });
    if (random.chance(mischief.refuses_to_split) && !clipped) {
        for (Thing x : g) did_not_split.insert(objects_.at(x)->soul);
        return false;
    }
    for (HandState& h : hand_)
        for (Thing& x : h.things)
            if (x == t && o->group) x = o->group->front() == t ? (*o->group)[1] : o->group->front();
    // A stack that is put away comes out as a whole.
    if (const Object& lead = top(*o); o->group && o->def == kRound && (lead.inside || lead.stash || lead.slot >= 0)) return take_away(t), true;
    leave_group(*o);
    return true;
}

bool World::in_a_player(Thing t) {
    const Object* o = alive(t);
    return o && player_at(o->pose.p);
}
void World::let_players_pass(Thing t, bool on) {
    Object* o = alive(t);
    if (!o) return;
    let_pass++;
    if (on && o->stand != Object::Stand::Live && o->stand != Object::Stand::Led) crime("players pass what is not mine: " + describe(t));
    if (o->passes == on) crime(std::string("said twice, that players ") + (on ? "pass it: " : "meet it: ") + describe(t));
    o->passes = on;
}

void World::take_away(Thing t) {
    const std::vector<Thing> g = group_of(t);
    if (g.empty()) return;
    drop_from_hands(t);
    Object& o = *objects_.at(g.front());
    if (Object* bag = alive(o.inside)) {
        drop_from(bag->stored, o.id);
        set_group_pose(o.id, comes_out_at(*bag));
        // The game has never heard of rails: what comes out of a bag is an ordinary object.
        for (Thing m : g) objects_.at(m)->stand = Object::Stand::Live, objects_.at(m)->cell = o.cell;
    }
    for (int s = 0; s < 3; s++)
        if (slot_[s] == o.id) {
            slot_[s] = 0;
            set_group_pose(o.id, body(self) * slot_offset(s));
        }
    o.inside = 0;
    o.slot = o.tied = -1;
    o.stash = o.worn = false;
    for (Thing m : g)
        if (!objects_.at(m)->plugged) objects_.at(m)->moves_until = now + 0.3;
    comes_apart(g);  // a stack of rounds is one only as long as it is in there
}

/// He goes on pressing the button: the game asks that, and not what the mod has done.
void World::open_hand(Hand hand) {
    const bool presses = gripping[hand];
    release(hand);
    gripping[hand] = presses;
}

bool World::put_in_hand(Hand hand, Thing t) {
    const Object* o = alive(t);
    if (!o) return false;
    if (o->stand != Object::Stand::Live) crime("put into the hand although it is not mine: " + describe(t));
    if (holds(hand)) release(hand);
    hand_[hand].handle = 0;
    const std::vector<Thing> g = group_of(t);
    if (objects_.at(g.front())->def != kGun && std::any_of(hand_[1 - hand].things.begin(), hand_[1 - hand].things.end(), [&](Thing x) { return contains(g, x); })) drop_from_hands(t);
    set_group_pose(t, body(self) * kInHand[hand]);
    hand_[hand].things = {t};
    // A stack is one only in a holster or a bag: what a hand holds is each for itself.
    if (o->def == kRound) comes_apart(g), hand_[hand].things = g;
    hand_[hand].opens_at = gripping[hand] ? 1e9 : now + 0.2;
    return true;
}

bool World::put_on_him(Thing t) {
    const std::vector<Thing> g = group_of(t);
    if (g.empty()) return false;
    Object& o = *objects_.at(g.front());
    if (o.stand != Object::Stand::Live) crime("put into a holster although it is not mine: " + describe(t));
    if (for_sale(o)) crime("put into a holster although nobody has paid for it: " + describe(t));
    if (o.stash || o.inside || o.slot >= 0) crime("put into a holster although it does not lie there: " + describe(t));
    for (const HandState& h : hand_)
        for (Thing x : h.things)
            if (contains(g, x)) crime("put into a holster out of a hand: " + describe(t));
    for (int slot = 0; slot < 3; slot++) {
        if (!goes_into(o, slot)) continue;
        nothing_sticks(o.id, true);
        slot_[slot] = o.id;
        o.slot = slot;
        return true;
    }
    Object* bag = bag_for(o);
    if (!bag) return false;
    lay_into(*bag, o);
    return true;
}
/// On his back or in his hand.
Object* World::bag_for(const Object& o) const {
    if (o.def == kBag || o.def == kBelt) return nullptr;
    for (auto& [id, bag] : objects_)
        if ((bag->worn || contains(hand_[0].things, id) || contains(hand_[1].things, id)) && !bag->doomed && bag->def == kBag && bag->stored.size() <= 5) return bag.get();
    return nullptr;
}
bool World::has_room_for(Thing t) const {
    const std::vector<Thing> g = group_of(t);
    if (g.empty()) return false;
    const Object& o = *objects_.at(g.front());
    for (int slot = 0; slot < 3; slot++)
        if (goes_into(o, slot)) return true;
    return hand_[0].things.empty() || hand_[1].things.empty() || bag_for(o);
}

bool World::stands_at(Vec3& out) {
    if (no_body.count(self)) return false;
    out = body(self).p + Vec3{0, 1, 0};
    return true;
}

void World::set_handle(EntityId id, u16 def, const Pose& at, const Place* pocket, Vec3 moved, Thing) { handles_[id] = {at, def, pocket && pocket->kind == Place::Kind::Slot ? pocket->who : rep::kNoPeer, moved}; }
void World::no_handle(EntityId id) {
    handles_.erase(id);
    for (HandState& h : hand_)
        if (h.handle == id) h.handle = 0;
}

bool World::pose_of(EntityId id, int, Pose& out) { return enemy_pose(id, out); }
bool World::slot_pose(PeerId p, u8 slot, Pose& out, Pose& link) {
    if (no_body.count(p)) return false;
    out = body(p) * slot_offset(slot);
    link = body(p) * kTorso;
    return true;
}
const Measures* World::measures(u16 def) {
    // A gun is long, flat on one side, and hangs by a point that is not its root. All the others are small.
    static const Measures gun{{0, 0.05f, 0}, {0.02f, 0.3f, 0.1f}, {0, 0.1f, 0.05f}}, small{{}, {0.03f, 0.03f, 0.03f}, {}};
    if (now < sizes_known_at) return nullptr;
    return def == kGun ? &gun : &small;
}
void World::unholstered(Thing t, Hand h) {
    const Object* o = alive(t);
    if (!o || o->stand != Object::Stand::Live) crime("the sound of a holster for something that is not mine: " + describe(t));
    else if (std::vector<Thing> has; held(h, has), std::find(has.begin(), has.end(), t) == has.end()) crime("the sound of a holster in a hand that does not have it: " + describe(t));
    else out_of_holsters.push_back(o->soul);
}
bool World::eyes(PeerId p, Vec3& out) {
    if (no_body.count(p)) return false;
    out = body(p).p;
    out.y += 1.6f;
    return true;
}
bool World::let_player_take(Thing t, PeerId) {
    Object* o = alive(t);
    if (!o || !o->enemy) return false;
    for (Thing m : group_of(t)) objects_.at(m)->enemy = 0;
    return true;
}

void World::clear(Clear what) {
    clears.push_back(now);
    std::vector<Thing> all;
    for (auto& [id, o] : objects_) all.push_back(id);
    for (Thing t : all) {
        const Object* o = alive(t);
        if (!o || (o->group && o->group->front() != t) || (o->stand == Object::Stand::Parked && !o->inside)) continue;
        if (what == Clear::EmptyMagazines && !(o->def == kMagazine && o->rounds.empty())) continue;
        if (what == Clear::AllMagazines && o->def != kMagazine) continue;
        if (what == Clear::Weapons && o->def != kGun) continue;
        // The game asks what my player has on him or in his hand, and so it goes through every bag that lies there.
        if (o->stash || o->worn || o->slot >= 0 || o->enemy || spared(t)) continue;
        // It counts for everybody, whoever owns it.
        std::map<Soul, int> gone;
        count_souls(*o, gone);
        for (Thing m : group_of(t)) gone.merge(told_of(m));
        for (auto& [s, n] : gone)
            if (s) ledger.set(s, Ledger::Fate::Open, "cleared");
        for (Thing m : group_of(t)) destroyed_.push_back(m);
    }
}

void World::frame_is_over() {
    for (Thing t : destroyed_)
        if (Object* o = alive(t)) doom(*o);
    destroyed_.clear();
}

}  // namespace coop::items
