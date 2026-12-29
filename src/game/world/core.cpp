#include "game/world/core.hpp"

#include <algorithm>

#include "base/log.hpp"
#include "base/mutation.hpp"

namespace coop::world {

namespace {

constexpr double kNoList = 10;      // seconds in the world: the host's side of this feature must be off
constexpr double kCratesLate = 5;   // seconds that a player waits for crates that are still being built
constexpr size_t kMostScanned = 200;  // bytes of a reference id
constexpr int kFirstCrate = 1 << 20;  // numbers of crates that were built here

}  // namespace

World::World(Port& port) : port_(port), props_(port), moved_(port, port), alarm_(port), airlocks_(port, props_), stocks_(port), vending_(port, props_), uploads_(port) {
    props_.own_part = [this](int thing, int) { return props_.thing(thing).cls == Class::Airlock ? airlocks_.my_part(thing) : vending_.my_part(thing); };
    props_.may = [this](int thing, int which, u64 value, rep::PeerId who) { return airlocks_.may(thing, which, value, who, now_); };
}

// ---- the scene

void World::level_stands(Survey survey, bool hub, bool generated, bool again) {
    level_goes();
    survey_ = std::move(survey);
    generated_ = generated;
    hub_ = hub;
    again_ = again;
    stands_ = true;

    listed_ = {survey_.roots, {}};
    numbers_.clear();
    for (size_t i = 0; i < survey_.things.size(); i++) {
        const ClassRules& rules = rules_of(survey_.things[i].cls);
        const bool shared = survey_.things[i].cls != Class::Crate &&
                            (!hub || rules.by_hand || std::any_of(rules.values.begin(), rules.values.end(), [](const ValueRules& v) { return v.in_hub; }));
        if (!shared) continue;
        listed_.things.push_back(survey_.things[i]);
        numbers_.push_back(int(i));
    }
    props_.set_level(survey_, hub);
    airlocks_.set_level();
    vending_.set_level();

    // Without a session, and for the host, our own names are the names.
    std::vector<u8> bytes;
    std::vector<int> order;
    Survey list;
    write_list(listed_, bytes, order);
    read_list(bytes, list);
    const std::vector<Key> names = keys_of(list);
    keys_.assign(survey_.things.size(), 0);
    for (size_t k = 0; k < names.size(); k++) keys_[size_t(numbers_[size_t(order[k])])] = names[k];
}

/// Host: the registry does not speak about things of a level any more.
void World::withdraw() {
    std::vector<rep::EntityId> ids;
    const auto collect = [&](rep::Entity& e) { ids.push_back(e.id); };
    registry_->each(game::kProp, collect);
    registry_->each(game::kCrate, collect);
    for (rep::EntityId id : ids) registry_->despawn(id);
}

void World::level_goes() {
    if (!stands_) return;
    if (entered_ && host() && world_ == registry_->world()) withdraw();
    leave(false);
    moved_.forget();
    stands_ = false;
    survey_ = {};
    listed_ = {};
    numbers_.clear();
    keys_.clear();
    airlocks_.clear();
    vending_.clear();
    props_.clear();
}

// ---- the session

void World::session_started(rep::Replicator& registry) {
    session_ended(registry.serial == session_ || COOP_MUT("another_game_goes_on"));
    session_ = registry.serial;
    registry_ = &registry;
}

void World::session_ended(bool goes_on) {
    // Nobody answers the others any more. Without the list each of them has his level for himself, until there is a new one.
    if (goes_on && entered_ && host() && !COOP_MUT("goes_without_a_word")) withdraw();
    // A tray would stay out for him.
    if (goes_on && entered_ && !COOP_MUT("needs_are_left_behind")) props_.takes_his_parts_back();
    leave(true);
    uploads_.session_ended(goes_on);
    registry_ = nullptr;
    levels_.fill(Level::Unknown);
}

void World::leave(bool stays) {
    const bool standing = stands_ && port_.standing();
    moved_.leave(standing, stays);
    alarm_.leave(standing);
    stocks_.leave();
    uploads_.leave();
    props_.leave();
    parts_.clear();
    entered_ = again_ = false;
    world_ = 0;
    verdict_ = Level::Unknown;
    waiting_since_ = -1;
}

void World::world_opened() {
    leave(false);  // everybody goes somewhere else
    levels_.fill(Level::Unknown);
}

void World::enter_as_host() {
    if (now_ < try_again_) return;
    withdraw();  // what is left of an earlier time when this feature was switched off meanwhile
    std::vector<u8> bytes;
    std::vector<int> order;
    write_list(listed_, bytes, order);
    std::vector<rep::FieldValue> pieces;
    for (size_t at = 0; at < bytes.size(); at += kListPiece)
        pieces.push_back({value_field(int(pieces.size())), Bytes(bytes).subspan(at, std::min(kListPiece, bytes.size() - at))});
    if (registry_->spawn(game::kProp, Small(PropInfo{}), pieces) == rep::kNoEntity) {
        COOP_ERROR("world: the registry does not take the list of the level, %d bytes", int(bytes.size()));
        try_again_ = now_ + 1;
        return;
    }

    world_ = registry_->world();
    entered_ = true;
    visit_++;
    verdict_ = Level::Same;
    vending_.begin(registry_->self());
    props_.host(*registry_, keys_, now_);
    std::vector<Moved::Lever> levers;
    std::vector<int> crates;
    for (int i = 0; i < props_.size(); i++) {
        if (props_.thing(i).cls == Class::Lever && props_.thing(i).key) levers.push_back({i, props_.thing(i).at, props_.entity_for(i)});
        if (props_.thing(i).cls == Class::Crate) crates.push_back(i);
    }
    moved_.host(*registry_, levers, crates);
    alarm_.begin(*registry_, true);
    airlocks_.begin(registry_->self());
    begin_stocks();
    begin_uploads();
}

void World::begin_uploads() {
    rep::EntityId run = rep::kNoEntity;
    registry_->each(game::kRun, [&](rep::Entity& e) { run = e.id; });
    uploads_.begin(*registry_, host(), run);
}

/// In the hub everybody works with his own savings.
void World::begin_stocks() {
    stocks_.begin(*registry_, host());
    if (hub_ && !COOP_MUT("the_savings_are_common")) return;
    registry_->each(game::kRun, [&](rep::Entity& e) { stocks_.add(StockPort::kVending, 0, {}, e.id); });
    for (int i = 0; i < props_.size() && host(); i++)
        if (props_.thing(i).cls == Class::AmmoTerminal && props_.thing(i).key) stocks_.add(i, props_.thing(i).key, props_.thing(i).at, props_.entity_for(i));
}

void World::enter_as_guest() {
    rep::Entity* from_host = nullptr;
    registry_->each(game::kProp, [&](rep::Entity& e) {
        if (PropInfo info; read(e.info(), info) && !info.key) from_host = &e;
    });
    if (!from_host) {
        if (waiting_since_ < 0) waiting_since_ = now_;
        return;
    }
    std::vector<u8> bytes;
    for (int i = 0;; i++) {
        const Bytes piece = from_host->state(value_field(i));
        if (piece.empty()) break;
        bytes.insert(bytes.end(), piece.begin(), piece.end());
    }
    world_ = registry_->world();
    Survey list;
    if (!read_list(bytes, list)) {
        COOP_ERROR("world: the host's list of the level cannot be read");
        verdict_ = Level::Different;
    } else {
        const Comparison c = compare(listed_, list, generated_);
        verdict_ = c.verdict;
        for (const std::string& line : c.report) COOP_INFO("world: %s", line.c_str());
        if (verdict_ != Level::Different || COOP_MUT("plays_in_another_level")) {
            const std::vector<Key> names = keys_of(list);
            std::vector<Props::Named> named(survey_.things.size());
            keys_.assign(survey_.things.size(), 0);
            for (size_t i = 0; i < listed_.things.size(); i++) {
                const size_t number = size_t(numbers_[i]);
                if (const int t = c.theirs[i]; t >= 0) {
                    named[number] = {names[size_t(t)], list.things[size_t(t)].values};
                    keys_[number] = named[number].key;
                }
            }
            entered_ = true;
            visit_++;
            entered_at_ = now_;
            vending_.begin(registry_->self());
            props_.guest(*registry_, named, again_, now_);
            again_ = false;
            moved_.guest(*registry_, kFirstCrate);
            begin_stocks();
            begin_uploads();
            registry_->each(game::kProp, [&](rep::Entity& e) { attach(e); });
            registry_->each(game::kCrate, [&](rep::Entity& e) { attach(e); });
            alarm_.begin(*registry_, false);
            airlocks_.begin(registry_->self());
        }
    }
    std::array<u8, 2> found{0, u8(verdict_)};  // message number 0
    registry_->send_event(rep::kNoEntity, game::kPropose, found, rep::Audience::host(), rep::Delivery::Ordered);
}

void World::attach(rep::Entity& e) {
    if (e.kind == game::kCrate) return moved_.attach_crate(e);
    if (!props_.attach(e)) return;
    const int thing = int(reinterpret_cast<uintptr_t>(e.user)) - 1;
    if (props_.thing(thing).cls == Class::Lever) moved_.attach_lever(thing, props_.thing(thing).at, e);
    if (props_.thing(thing).cls == Class::AmmoTerminal) stocks_.add(thing, props_.thing(thing).key, props_.thing(thing).at, e.id);
}

// ---- callbacks

void World::spawned(rep::Entity& e) {
    if (entered_ && !host()) attach(e);
}

void World::despawned(rep::Entity& e) {
    if (!entered_ || host()) return;
    PropInfo info;
    if (e.kind == game::kProp && read(e.info(), info) && !info.key) {
        leave(true);  // until there is a new list
        again_ = true;
        return;
    }
    if (e.kind == game::kProp) props_.detach(e);
    moved_.detach(e);
}

void World::owner_changed(rep::Entity& e) {
    if (entered_) moved_.owner_changed(e);
}

void World::state_changed(rep::Entity& e, rep::FieldId field) {
    if (!entered_) return;
    if (e.kind == game::kProp) props_.changed(e, field);
    moved_.state_changed(e);
    stocks_.changed(e);
    if (e.kind == game::kRun && field == game::run_state::kUploads) uploads_.changed(e);
}

void World::streamed(rep::Entity& e, rep::FieldId field) {
    if (entered_) moved_.streamed(e, field);
}

void World::refused(std::span<rep::Entity* const> entities) {
    if (entered_)
        for (rep::Entity* e : entities) moved_.owner_changed(*e);
}

void World::resynced() {
    if (!entered_ || host()) return;
    props_.repaired();
    moved_.repaired();
    stocks_.repaired();
    uploads_.repaired();
    registry_->each(game::kProp, [&](rep::Entity& e) { attach(e); });
    registry_->each(game::kCrate, [&](rep::Entity& e) { attach(e); });
}

bool World::approve(rep::PeerId who, std::span<rep::Entity* const> entities) const {
    return entered_ && std::all_of(entities.begin(), entities.end(), [&](const rep::Entity* e) { return moved_.approve(who, *e); });
}

void World::event(rep::EventKind kind, Bytes bytes, rep::PeerId from) {
    if (kind == game::kScanned) {
        if (bytes.size() <= kMostScanned) port_.scanned({reinterpret_cast<const char*>(bytes.data()), bytes.size()});
        return;
    }
    if (kind == game::kAlarmAsk) {
        if (AlarmAsk ask; entered_ && host() && read(bytes, ask)) alarm_.asked(ask, from);
        return;
    }
    if (kind == game::kStockUse) {
        if (entered_) stocks_.used(bytes, from);
        return;
    }
    if (kind == game::kUploaded) {
        if (entered_) uploads_.told(bytes, from);
        return;
    }
    if (kind != game::kPropose) return;
    Reader r(bytes);
    const u32 number = u32(r.varint());
    if (!host()) {
        if (entered_ && r.done() && from == rep::kHost) props_.answered(number);
    } else if (number) {
        if (entered_ && r.ok()) props_.wished(from, number, r);
    } else if (const Level found = r.enumeration(Level::Different); r.done() && from < levels_.size()) {
        levels_[from] = found;
        if (found == Level::Different) COOP_ERROR("world: the level of player %d is not the same as ours", int(from));
    }
}

void World::peer_left(rep::PeerId p) {
    if (p < levels_.size()) levels_[p] = Level::Unknown;
    if (entered_) props_.left(p);
    if (host()) uploads_.peer_left(p);
}

void World::peer_silent(rep::PeerId p, bool silent) {
    if (entered_) props_.silent(p, silent);
}

// ---- frame

void World::update(const Moment& m) {
    now_ = m.now;
    if (!registry_ || !stands_ || (!port_.standing() && !COOP_MUT("reads_a_scene_that_has_gone"))) return;
    if (world_ != registry_->world() || !world_) {
        if (!m.steady || !registry_->world()) return;
        if (host()) enter_as_host();
        else if (registry_->in_world()) enter_as_guest();
        // Without a list he plays all the same, after a while.
        again_ |= !entered_ && m.out && level_ready() && !COOP_MUT("deeds_without_a_list_are_lost");
    }
    if (!entered_) return;
    forget_parts_of_gone_items();
    if (m.out && props_.settled()) props_.player_is_out();
    vending_.look(m.now);
    props_.update(m.now, m.black);
    moved_.update(m.now, m.dt, m.black || !props_.settled());
    alarm_.update(m.now);
    airlocks_.update(m.now, port_.head());
    stocks_.update(port_.head());
    uploads_.update(m.now, m.out && !m.black);
}

void World::late(const Moment& m) {
    now_ = m.now;
    if (!entered_ || (!port_.standing() && !COOP_MUT("reads_a_scene_that_has_gone"))) return;
    vending_.look(m.now);
    props_.late(m.now, m.dt);
    moved_.late(m.now, port_.head());
    alarm_.late(m.now);
    stocks_.late();
}

void World::scanned(std::string_view ref_id) {
    if (!registry_ || !registry_->in_world() || ref_id.empty() || ref_id.size() > kMostScanned) return;
    registry_->send_event(rep::kNoEntity, game::kScanned, {reinterpret_cast<const u8*>(ref_id.data()), ref_id.size()}, rep::Audience::others(),
                          rep::Delivery::Ordered);
}

// ---- answers

bool World::ready() const { return stands_ && (!host() || (entered_ && world_ == registry_->world())); }

Level World::level() const {
    if (!registry_ || host()) return ready() ? Level::Same : Level::Unknown;
    return verdict_;
}

bool World::level_ready() const {
    if (!registry_ || host()) return ready();
    if (waiting_since_ >= 0 && !world_ && now_ - waiting_since_ > kNoList) return true;
    return entered_ && props_.settled() && (moved_.complete() || now_ - entered_at_ > kCratesLate);
}

int World::thing_of(Key key) const {
    if (!key) return -1;
    if (entered_) return props_.find(key);
    const auto it = std::find(keys_.begin(), keys_.end(), key);
    return it == keys_.end() ? -1 : int(it - keys_.begin());
}

int World::thing_of(rep::EntityId id) const {
    const rep::Entity* e = entered_ ? registry_->find(id) : nullptr;
    const int thing = e && e->kind == game::kProp && e->user ? int(reinterpret_cast<uintptr_t>(e->user)) - 1 : -1;
    return thing < props_.size() ? thing : -1;
}

// ---- parts of items

void World::add_parts(rep::EntityId item, std::span<const Found> parts, std::vector<int>& numbers) {
    remove_parts(item);
    numbers.clear();
    for (const Found& f : parts) {
        const Key key = item_part_key(item, f.path);
        const int thing = entered_ && item != rep::kNoEntity && props_.find(key) < 0 ? props_.add(f, key) : -1;
        numbers.push_back(thing);
        if (thing < 0) continue;
        const auto old = std::find_if(parts_.begin(), parts_.end(), [&](const Part& p) { return p.key == key; });
        if (old == parts_.end()) parts_.push_back({item, key, thing});
        else old->thing = thing;
    }
}

void World::remove_parts(rep::EntityId item) {
    for (Part& p : parts_)
        if (p.item == item && p.thing >= 0) {
            props_.remove(p.thing);
            p.thing = -1;
        }
}

void World::forget_parts_of_gone_items() {
    std::erase_if(parts_, [&](const Part& p) {
        if (registry_->find(p.item)) return false;
        if (p.thing >= 0) props_.remove(p.thing);
        if (host())
            registry_->each(game::kProp, [&](rep::Entity& e) {
                if (PropInfo info; read(e.info(), info) && info.key == p.key) registry_->despawn(e.id);
            });
        return true;
    });
}

rep::EntityId World::entity_for(Key key) {
    const int thing = thing_of(key);
    return thing >= 0 && entered_ && host() ? props_.entity_for(thing) : rep::kNoEntity;
}

bool World::propose(Key key, u64 value, int which) { return props_.act(thing_of(key), which, value); }

}  // namespace coop::world
