#include "game/world/props.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/applying.hpp"

namespace coop::world {

namespace {

constexpr float kNear = 10;            // metres from my head: looked at every frame
constexpr double kRound = 0.25;        // the others: once in so many seconds
constexpr size_t kStepsSeen = 6;       // changes per frame when the player can see them
constexpr size_t kStepsBlack = 60;
constexpr int kRounds = 3;             // in one frame, when one change brings another
constexpr double kPatience = 5;        // seconds for an answer of a host who is there. It never takes that long
constexpr u8 kMostTries = 6;           // of something that the game does and that does not show
constexpr float kMostHeat = 10;        // changes in a row; it cools down by four per second
constexpr float kCooling = 4;
constexpr double kHotPause = 5;
constexpr double kEarly = 10;          // seconds that a wish waits for a thing that is still being built here
constexpr size_t kMostEarly = 64;
constexpr double kComesBack = 20;      // seconds that a socket waits at the host for the object of the item that belongs into it
constexpr size_t kMostWishes = 2000;   // in one message: 20 bytes each at most

}  // namespace

// ---- the level

void Props::set_level(const Survey& survey, bool hub) {
    clear();
    things_.reserve(survey.things.size());
    for (const Found& f : survey.things) {
        Thing t;
        t.cls = f.cls;
        t.at = f.at;
        const auto rules = rules_of(f.cls).values;
        for (size_t n = 0; n < rules.size(); n++) {
            t.values[n].seen = t.values[n].built = t.values[n].truth = f.values[n];
            t.values[n].shared = (!hub || rules[n].in_hub) && (!(f.private_values >> n & 1) || COOP_MUT("private_values_are_shared")) &&
                                 (f.cls != Class::VendingMachine || !COOP_MUT("screens_stay_private"));
        }
        things_.push_back(t);
    }
    surveyed_ = things_.size();
}

void Props::clear() {
    leave();
    things_.clear();
    surveyed_ = 0;
}

// ---- the registry

void Props::bind(rep::Replicator& registry, bool host, double now) {
    leave();
    now_ = now;  // the last frame of this can be long ago
    registry_ = &registry;
    host_ = host;
    self_ = registry.self();
    settled_ = player_out_ = host;
    for (Thing& t : things_) t.there = true;  // asked again: it can have been destroyed without a session
}

void Props::host(rep::Replicator& registry, const std::vector<Key>& keys, double now) {
    bind(registry, true, now);
    for (size_t i = 0; i < things_.size(); i++) {
        Thing& t = things_[i];
        t.key = keys[i];
        if (t.key) by_key_[t.key] = int(i);
        // Everything that has changed since the level was built is news for the registry.
        for (Value& v : t.values) v.truth = v.seen = v.built;
    }
    if (port_.standing()) look_at_all(true);
}

void Props::guest(rep::Replicator& registry, const std::vector<Named>& named, bool again, double now) {
    bind(registry, false, now);
    for (size_t i = 0; i < things_.size(); i++) {
        Thing& t = things_[i];
        const Named& name = named[i];
        t.key = name.key;
        if (t.key) by_key_[t.key] = int(i);
        if (!t.key) {
            for (Value& v : t.values) v.shared = false;
            continue;
        }
        const auto rules = rules_of(t.cls).values;
        for (size_t n = 0; n < rules.size(); n++) {
            t.values[n].built = t.values[n].truth = name.built[n];
            if (t.values[n].shared) open({int(i), int(n)});
        }
        if (rules_of(t.cls).acts_alone && !COOP_MUT("guests_close_doors")) {
            t.still = true;
            port_.hold_still(int(i), true);
        }
    }
    if (port_.standing()) look_at_all(false);
    // What my player has broken or used up meanwhile cannot be undone, so the host has to hear of it.
    if (again && !COOP_MUT("deeds_of_a_deaf_time_are_lost"))
        for (int i = 0; i < size(); i++)
            for (size_t n = 0; n < rules_of(thing(i).cls).values.size(); n++) {
                const Spot s{i, int(n)};
                if (rules(s).one_way && value(s).shared && value(s).seen && !value(s).truth) wish(s);
            }
}

void Props::leave() {
    if (registry_ && port_.standing())
        for (size_t i = 0; i < things_.size(); i++)
            if (things_[i].still && things_[i].there) port_.hold_still(int(i), false);
    things_.resize(surveyed_);
    arrived_.clear();
    free_.clear();
    early_.clear();
    for (Thing& t : things_) {
        t.still = t.near = false;
        t.key = 0;
        t.entity = rep::kNoEntity;
        for (Value& v : t.values) {
            const Value old = v;
            v = {};
            v.seen = old.seen;
            v.built = v.truth = old.built;
            v.shared = old.shared;
        }
    }
    by_key_.clear();
    near_.clear();
    open_.clear();
    wishes_.clear();
    told_.clear();
    next_ = 0;
    registry_ = nullptr;
    host_silent_ = false;
}

void Props::takes_his_parts_back() {
    if (!registry_ || host_) return;
    send_wishes();
    for (size_t i = 0; i < things_.size(); i++)
        for (size_t n = 0; n < rules_of(things_[i].cls).values.size(); n++) {
            const Spot s{int(i), int(n)};
            Value& v = value(s);
            if (!rules(s).own_part || !v.shared || (!v.asked && !(v.truth & part_of(self_, rules(s).own_part)))) continue;
            v.seen = 0;
            wish(s);
        }
    send_wishes();
}

bool Props::attach(rep::Entity& e) {
    PropInfo info;
    if (!read(e.info(), info)) return false;
    const int i = find(info.key);
    if (i < 0 || things_[size_t(i)].cls != info.cls) return false;
    things_[size_t(i)].entity = e.id;
    e.user = reinterpret_cast<void*>(uintptr_t(i) + 1);
    e.each_state([&](rep::FieldId field, Bytes) { take(e, field); });
    return true;
}

void Props::detach(const rep::Entity& e) {
    const auto i = reinterpret_cast<uintptr_t>(e.user);
    if (i && i <= things_.size() && things_[i - 1].entity == e.id) things_[i - 1].entity = rep::kNoEntity;
}

void Props::changed(const rep::Entity& e, rep::FieldId field) {
    if (!host_) take(e, field);
}

void Props::take(const rep::Entity& e, rep::FieldId field) {
    if (!e.user) return;
    const Spot s{int(reinterpret_cast<uintptr_t>(e.user) - 1), int(field) - int(game::prop_state::kValue)};
    if (s.thing >= size() || s.which < 0 || size_t(s.which) >= rules_of(thing(s.thing).cls).values.size()) return;
    Reader r(e.state(field));
    const u64 said = r.varint();
    if (!r.done() || said > rules(s).most) {
        COOP_WARN("world: the host says something impossible about %s", rules(s).name);
        return;
    }
    Value& v = value(s);
    v.truth = said;
    v.tries = 0;
    v.never = false;
    if (!v.hot) v.again = 0;
    open(s);
}

void Props::wished(rep::PeerId from, u32 number, Reader r) {
    if (!host_) return;
    Message m{from, number, {}};
    while (r.ok() && r.remaining() > 0) {
        const Wish w = read_wish(r);
        if (r.ok()) m.wishes.push_back(w);
    }
    if (!r.done()) COOP_WARN("world: a message of player %d cannot be read to the end", int(from));
    told_.push_back(std::move(m));
}

void Props::answered(u32 number) {
    for (const Spot& s : open_)
        if (Value& v = value(s); v.asked && v.asked <= number) {
            if (!equal(s)) counters_.wishes_refused++;
            v.asked = 0;
            v.again = 0;
        }
}

void Props::repaired() {
    if (host_) return;
    for (size_t i = 0; i < things_.size(); i++) {
        Thing& t = things_[i];
        t.entity = rep::kNoEntity;
        for (size_t n = 0; n < rules_of(t.cls).values.size(); n++) {
            Value& v = t.values[n];
            if (!v.shared) continue;
            v.truth = v.built;
            v.never = false;
            v.tries = 0;
            open({int(i), int(n)});
            if (v.asked && !COOP_MUT("wishes_lost_in_repair")) wish({int(i), int(n)});
        }
    }
}

// ---- things that come later

int Props::add(const Found& f, Key key) {
    int i = size();
    if (free_.empty()) {
        things_.emplace_back();
    } else {
        i = free_.back();
        free_.pop_back();
        things_[size_t(i)] = {};
    }
    Thing& t = things_[size_t(i)];
    t.cls = f.cls;
    t.at = f.at;
    t.key = key;
    t.fresh = true;
    for (size_t n = 0; n < rules_of(f.cls).values.size(); n++) {
        Value& v = t.values[n];
        v.seen = f.values[n];
        v.shared = true;  // built: 0, as every new object of this item is whole and upright
    }
    by_key_[key] = i;
    arrived_.push_back(i);
    // The registry can know more about it than its new object.
    registry_->each(game::kProp, [&](rep::Entity& e) {
        if (PropInfo info; read(e.info(), info) && info.key == key) attach(e);
    });
    return i;
}

/// The port knows them now.
void Props::welcome() {
    for (int i : arrived_) {
        Thing& t = things_[size_t(i)];
        if (rules_of(t.cls).acts_alone && !host_) {
            t.still = true;
            port_.hold_still(i, true);
        }
        for (size_t n = 0; n < rules_of(t.cls).values.size(); n++) {
            const Spot s{i, int(n)};
            if (equal(s)) continue;
            // Something has happened to this object before anybody spoke of it. What the registry says of it comes first, and what
            // cannot be undone goes for all.
            if (t.entity == rep::kNoEntity && (host_ || rules(s).one_way) && !COOP_MUT("old_damage_is_not_told")) changed_here(s);
            else open(s);
        }
        for (size_t k = 0; k < early_.size();) {
            if (early_[k].wish.key != t.key) {
                k++;
                continue;
            }
            const Early e = early_[k];
            early_.erase(early_.begin() + std::ptrdiff_t(k));
            handle(e.wish, e.from);
        }
    }
    arrived_.clear();
}

void Props::remove(int i) {
    if (i < int(surveyed_) || i >= size() || !things_[size_t(i)].key) return;
    Thing& t = things_[size_t(i)];
    by_key_.erase(t.key);
    std::erase(near_, i);
    std::erase(arrived_, i);
    const auto of_it = [&](const Spot& s) { return s.thing == i; };
    std::erase_if(open_, of_it);
    std::erase_if(wishes_, of_it);
    if (rep::Entity* e = t.entity == rep::kNoEntity ? nullptr : registry_->find(t.entity)) e->user = nullptr;
    t = {};
    t.there = false;
    free_.push_back(i);
}

// ---- looking

void Props::open(const Spot& s) {
    Value& v = value(s);
    if (v.open) return;
    v.open = true;
    v.missing = 0;
    open_.push_back(s);
}

/// `ours`: what is different now was done by the game on this machine, not by us.
void Props::look(int i, bool ours) {
    Thing& t = things_[size_t(i)];
    const auto rules = rules_of(t.cls).values;
    if (!t.there || rules.empty()) return;
    Values now{};
    for (size_t n = 0; n < rules.size(); n++) now[n] = t.values[n].seen;
    if (!rules[0].own_part && !port_.read(i, now)) {
        t.there = false;
        for (size_t n = 0; n < rules.size(); n++)
            if (rules[n].gone) now[n] = 1;
        if (!rules[0].gone) COOP_WARN("world: a %s has vanished", rules_of(t.cls).name);
    }
    for (size_t n = 0; n < rules.size(); n++)
        if (rules[n].own_part) now[n] = own_part ? own_part(i, int(n)) << (rules[n].own_part * self_) : 0;
    for (size_t n = 0; n < rules.size(); n++) {
        Value& v = t.values[n];
        const Spot s{i, int(n)};
        // The items feature has destroyed an object of somebody else's to make a new one. It is put in again when that is there.
        const bool lost = rules[n].item && now[n] == kLostItem;
        if (lost) now[n] = kNoItem;
        if (!v.shared || now[n] == v.seen || now[n] > rules[n].most) continue;
        v.seen = now[n];
        v.never = false;
        if (ours && (!lost || COOP_MUT("lost_items_were_taken_out")) && (player_out_ || COOP_MUT("deeds_before_he_is_there"))) changed_here(s);
        else if (!equal(s)) open(s);
    }
}

void Props::look_at_all(bool ours) {
    for (int i = 0; i < size(); i++) look(i, ours);
}

void Props::changed_here(const Spot& s) {
    Value& v = value(s);
    v.heat = std::max(0.0f, v.heat - float(now_ - v.heated) * kCooling) + 1;
    v.heated = now_;
    if (v.heat > kMostHeat && !v.hot && !COOP_MUT("passes_on_everything")) {
        COOP_WARN("world: %s of a %s changes all the time, not everything is passed on", rules(s).name, rules_of(thing(s.thing).cls).name);
        counters_.hot++;
        v.hot = true;
        v.again = now_ + kHotPause;
        open(s);
    }
    if (v.hot) return;
    if (host_) {
        if (!equal(s)) publish(s, ours(s));
    } else if (v.asked || !equal(s)) {
        wish(s);
    }
}

// ---- telling

void Props::publish(const Spot& s, u64 said) {
    Thing& t = things_[size_t(s.thing)];
    Value& v = value(s);
    v.truth = said;
    v.tries = 0;
    v.never = false;
    v.again = 0;
    v.missing = 0;
    // What was not passed on until now is older than this, and must not come after it.
    if (v.hot && !COOP_MUT("what_was_held_back_comes_last")) v.hot = false, v.heat = 0;
    const Small bytes(said);
    const rep::FieldValue field{value_field(s.which), bytes};
    if (t.entity == rep::kNoEntity) {
        t.entity = registry_->spawn(game::kProp, Small(PropInfo{t.key, t.cls}), {&field, 1});
        v.unsent = t.entity == rep::kNoEntity;
    } else {
        v.unsent = !registry_->set_state(t.entity, {&field, 1});
    }
    if (v.unsent || !equal(s)) open(s);
}

void Props::wish(const Spot& s) {
    if (!things_[size_t(s.thing)].key) return;
    if (wishes_.size() >= kMostWishes) send_wishes();
    Value& v = value(s);
    if (v.asked != number_ + 1) wishes_.push_back(s);
    v.asked = number_ + 1;
    v.since = now_;
    open(s);
}

void Props::send_wishes() {
    if (wishes_.empty()) return;
    buffer_.clear();
    Writer w(buffer_, rep::kMaxEventBytes);
    w.varint(number_ + 1);
    for (const Spot& s : wishes_) write(w, Wish{things_[size_t(s.thing)].key, u8(s.which), value(s).seen});
    if (!registry_->send_event(rep::kNoEntity, game::kPropose, w.bytes(), rep::Audience::host(), rep::Delivery::Ordered)) return;
    number_++;
    counters_.wishes += u32(wishes_.size());
    wishes_.clear();
}

// ---- the host decides

/// False: it makes no sense.
bool Props::handle(const Wish& w, rep::PeerId from) {
    const int i = find(w.key);
    if (i < 0 || w.which >= rules_of(thing(i).cls).values.size() || w.value > rules({i, w.which}).most || !thing(i).values[w.which].shared) return false;
    counters_.handled++;
    decide(i, w.which, w.value, from);
    return true;
}

void Props::handle_messages() {
    std::erase_if(early_, [&](const Early& e) {
        if (now_ < e.until) return false;
        COOP_WARN("world: player %d speaks of something that is not here", int(e.from));
        return true;
    });
    if (told_.empty()) return;
    for (const Message& m : told_)
        for (const Wish& w : m.wishes) {
            if (handle(w, m.from)) continue;
            if (find(w.key) < 0 && early_.size() < kMostEarly && !COOP_MUT("early_wishes_are_dropped")) early_.push_back({m.from, w, now_ + kEarly});
            else COOP_WARN("world: player %d says something impossible", int(m.from));
        }
    // What else has come of it, before he is told that his wish is done.
    look_at_all(true);
    if (COOP_MUT("no_answers")) return told_.clear();
    for (const Message& m : told_)
        registry_->send_event(rep::kNoEntity, game::kPropose, Small(u64(m.number)), rep::Audience::one(m.from), rep::Delivery::Ordered);
    told_.clear();
}

void Props::decide(int i, int n, u64 said, rep::PeerId who) {
    look(i, true);  // what our own game has done to it comes first
    const Spot s{i, n};
    const ValueRules& r = rules(s);
    Value& v = value(s);
    if (r.own_part) {
        said = (v.truth & ~part_of(who, r.own_part)) | (said & part_of(who, r.own_part));
        if (said != v.truth) publish(s, said);
        return;
    }
    if (v.truth == said || (r.one_way && said == 0 && !COOP_MUT("broken_becomes_whole"))) return;
    if (!r.one_way && !r.item) {
        const Value* block = r.blocked_by < 0 ? nullptr : &thing(i).values[size_t(r.blocked_by)];
        if (said != 0 && block && block->shared && block->truth != 0 && !COOP_MUT("locks_are_ignored")) return;
        if (may && !may(i, n, said, who)) return;
    }
    if (thing(i).there && v.seen != said) v.asleep = make(s, said, {.by = who}) == Applied::Asleep;
    look(i, true);
    // These are decided whatever our own object says; it follows when it can.
    if ((r.one_way || r.item || (r.leads && !COOP_MUT("a_busy_host_refuses"))) && v.truth != said) publish(s, said);
}

// ---- following the registry

/// What the registry would have to say if everything were as here.
u64 Props::ours(const Spot& s) const {
    const Value& v = value(s);
    const int bits = rules(s).own_part;
    return bits ? (v.truth & ~part_of(self_, bits)) | v.seen : v.seen;
}

bool Props::equal(const Spot& s) const { return ours(s) == value(s).truth; }

bool Props::at_rest(const Spot& s) const {
    const Value& v = value(s);
    return !v.asked && !v.unsent && !v.hot && (equal(s) || v.never || v.asleep || !v.shared);
}

bool Props::due(const Spot& s) const {
    const Value& v = value(s);
    return v.shared && !equal(s) && (!v.asked || COOP_MUT("does_not_wait_for_the_answer")) && !v.never && !v.asleep && !v.hot && now_ >= v.again;
}

Applied Props::make(const Spot& s, u64 said, const How& how, bool mine) {
    mine |= rules(s).for_each && !COOP_MUT("nobody_counts_his_own_flag");
    const game::Applying applying(mine ? game::Applying::Credit::LocalPlayer : game::Applying::Credit::Nobody);
    counters_.applied++;
    return port_.apply(s.thing, s.which, said, how);
}

void Props::follow(bool instantly) {
    for (int round = 0; round < (instantly ? kRounds : 1); round++) {
        due_.clear();
        for (size_t k = 0; k < open_.size();) {
            const Spot s = open_[k];
            Value& v = value(s);
            if (v.hot && now_ >= v.again) {
                v.hot = false;
                v.heat = 0;
                if (host_ && !equal(s)) publish(s, ours(s));
            }
            if (v.unsent && !v.hot) publish(s, v.truth);
            // An item that has ended does not come back: the socket is empty for everybody then.
            if (host_ && rules(s).item && !v.hot) {
                if (equal(s)) v.missing = 0;
                else if (v.missing == 0) v.missing = now_;
                else if (now_ - v.missing > kComesBack && !COOP_MUT("sockets_wait_for_ever")) publish(s, ours(s));
            }
            if (v.asked && host_silent_) v.since = now_;
            if (v.asked && now_ - v.since > kPatience) {
                COOP_WARN("world: no answer about %s of a %s", rules(s).name, rules_of(thing(s.thing).cls).name);
                counters_.impatient++;
                v.asked = 0;
            }
            // Our own part of a value is what we say it is: the registry follows.
            if (rules(s).own_part && !v.asked && !v.hot && !equal(s)) changed_here(s);
            if (at_rest(s)) {
                v.open = false;
                open_[k] = open_.back();
                open_.pop_back();
                continue;
            }
            if (due(s) && due_.size() < (instantly ? kStepsBlack : kStepsSeen)) due_.push_back(s);
            k++;
        }
        if (due_.empty()) break;

        if (!COOP_MUT("own_changes_lost_on_apply")) look_at_all(true);  // what my player has just done stays his
        for (const Spot& s : due_) {
            Value& v = value(s);
            if (!COOP_MUT("does_not_look_again")) look(s.thing, host_);  // one of the changes before can have brought it along
            if (!due(s)) continue;
            Thing& t = things_[size_t(s.thing)];
            const Applied a = t.there ? make(s, v.truth, {.instantly = instantly || t.fresh}) : Applied::Never;
            v.tries = u8(std::min(v.tries + 1, 100));
            if (a == Applied::Done) v.again = now_ + std::min(0.25 * std::exp2(double(v.tries)), 8.0);
            else if (a == Applied::Later) v.again = now_ + std::min(0.1 * v.tries, 1.0);
            else if (a == Applied::Failed) v.again = now_ + std::min(std::exp2(double(v.tries)), 30.0);
            v.never = a == Applied::Never || (a == Applied::Done && v.tries >= kMostTries);
            v.asleep = a == Applied::Asleep;
        }
        // Everything that is different now has come of it, also on other things. That is nobody's wish.
        look_at_all(host_ || COOP_MUT("echo"));
        for (const Spot& s : due_) {
            Value& v = value(s);
            if (equal(s)) {
                things_[size_t(s.thing)].fresh = false;
                v.tries = 0;
                v.again = 0;
            } else if (v.never) {
                COOP_WARN("world: %s of a %s stays %llu, the host says %llu", rules(s).name, rules_of(thing(s.thing).cls).name,
                          static_cast<unsigned long long>(v.seen), static_cast<unsigned long long>(v.truth));
                counters_.gave_up++;
            }
        }
    }
    if (!settled_) settled_ = std::none_of(open_.begin(), open_.end(), [&](const Spot& s) { return due(s) && value(s).tries == 0; });
}

// ---- frame

void Props::update(double now, bool black) {
    now_ = now;
    if (!running()) return;
    welcome();
    if (host_) handle_messages();
    follow(black || !settled_);
    send_wishes();
}

void Props::late(double now, float dt) {
    now_ = now;
    if (!running() || things_.empty()) return;
    if (next_ >= things_.size()) next_ = 0;
    const Vec3 head = port_.head();
    size_t count = std::min(size_t(std::ceil(double(things_.size()) * dt / kRound)) + 1, things_.size());
    for (; count > 0; count--) {
        const int i = int(next_);
        next_ = (next_ + 1) % things_.size();
        Thing& t = things_[size_t(i)];
        if (const bool near = distance_sq(t.at, head) < kNear * kNear; near != t.near) {
            t.near = near;
            if (near) near_.push_back(i);
            else near_.erase(std::find(near_.begin(), near_.end(), i));
        }
        if (!t.near) look(i, true);
    }
    for (int i : near_) look(i, true);
    send_wishes();
}

void Props::silent(rep::PeerId who, bool silent) {
    if (!host_) {
        if (who == rep::kHost) host_silent_ = silent;
        return;
    }
    if (silent && !COOP_MUT("silent_players_stay_inside")) take_away_parts_of(who, COOP_MUT("silent_players_need_nothing"));
}

void Props::left(rep::PeerId who) {
    if (host_) take_away_parts_of(who, !COOP_MUT("who_has_left_stands_there"));
    else silent(who, true);
}

void Props::take_away_parts_of(rep::PeerId who, bool all) {
    if (!registry_) return;
    for (size_t i = 0; i < things_.size(); i++)
        for (size_t n = 0; n < rules_of(things_[i].cls).values.size(); n++) {
            const Spot s{int(i), int(n)};
            const ValueRules& r = rules(s);
            if (!r.own_part) continue;
            // What he has said of a thing that lies somewhere nobody can take back for him when it has gone. The others see it themselves.
            const u64 stays = all ? 0 : (r.stays && COOP_MUT("silent_players_hold_what_has_gone") ? part_of(0, r.own_part) : r.stays) << (r.own_part * who);
            if (const u64 left = value(s).truth & (~part_of(who, r.own_part) | stays); left != value(s).truth) publish(s, left);
        }
}

// ---- answers

int Props::find(Key key) const {
    const auto it = by_key_.find(key);
    return it == by_key_.end() ? -1 : it->second;
}

rep::EntityId Props::entity_for(int i) {
    Thing& t = things_[size_t(i)];
    if (host_ && registry_ && t.key && t.entity == rep::kNoEntity) t.entity = registry_->spawn(game::kProp, Small(PropInfo{t.key, t.cls}));
    return t.entity;
}

bool Props::act(int i, int n, u64 said) {
    if (i < 0 || i >= size() || n < 0 || size_t(n) >= rules_of(thing(i).cls).values.size() || said > rules({i, n}).most || !thing(i).there) return false;
    look(i, registry_ != nullptr);
    if (value({i, n}).seen != said) make({i, n}, said, {}, true);
    if (registry_) {
        look_at_all(true);
        send_wishes();
    }
    return true;
}

void Props::part_changed(int i) {
    if (running()) look(i, true);
}

void Props::wake(int i) {
    for (size_t n = 0; n < rules_of(thing(i).cls).values.size(); n++) {
        const Spot s{i, int(n)};
        Value& v = value(s);
        if (COOP_MUT("screens_sleep_on") || !std::exchange(v.asleep, false)) continue;
        v.again = 0;
        v.tries = 0;
        if (!equal(s)) open(s);
    }
}

u64 Props::believed(int i, int n) const {
    const Value& v = thing(i).values[size_t(n)];
    return v.asked ? v.seen : v.truth;
}

}  // namespace coop::world
