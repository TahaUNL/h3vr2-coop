#include "party.hpp"

#include <algorithm>
#include <cstdarg>
#include <cstdio>

#include "base/hash.hpp"
#include "base/log.hpp"
#include "game/schema.hpp"
#include "testing.hpp"

namespace coop::items {

namespace {

const char* const kNames[] = {"host", "anna", "ben", "cem"};
constexpr u8 kSceneStays = 1;
constexpr rep::EventKind kExplodes = 200, kGoodbye = 201;

bool contains(const std::vector<Thing>& all, Thing t) { return std::find(all.begin(), all.end(), t) != all.end(); }

}  // namespace

// ---- a machine

Machine::Machine(Party& party, PeerId id) : party(party), id(id), name(kNames[id]) {
    world = std::make_unique<World>(mix64(party.rules.seed * 31 + id), party.ledger, kNames[id]);
    core = std::make_unique<Core>(party.rules.between ? party.rules.between(*world) : *world);
    world->self = id;
    world->hub = party.rules.hub;
    world->pouches = party.rules.pouches;
    world->blades = world->pulls_slowly = party.rules.blades;
    world->mischief = party.rules.mischief;
    world->body = [this](PeerId p) { return Party::body(p, this->party.now); };
    world->enemy_pose = [this](EntityId e, Pose& out) {
        const rep::Entity* he = registry ? registry->find(e) : nullptr;
        if (e != World::kMyOwn && (!he || he->kind == game::kItem || world->strangers.contains(e))) return false;
        out = Party::enemy(e, this->party.now);
        return true;
    };
    world->player_at = [this](Vec3 at) {
        for (auto& m : this->party.machines)
            if (m && m->playing() && m->id != this->id && distance(Party::body(m->id, this->party.now).p + Vec3{0, at.y, 0}, at) < 0.25f) return true;
        return false;
    };
    world->secure = [this](Thing t) { return off_ || core->secure(t); };
    world->sells_here = [this](u8 store) { return registry && !off_ && (this->party.common & ~shut) >> (store - 1) & 1; };
    world->may_fly_home = [this](Thing t) { return !registry || off_ || core->mine(t); };
    world->spared = [this](Thing t) { return core->spared(t); };
    world->torn_away = [this](Thing t) { core->let_go(t); };
    world->told_of = [this](Thing t) {
        rep::Entity* e = registry ? registry->find(core->entity_of(t)) : nullptr;
        return e ? this->party.souls_of(*this, *e) : std::map<Soul, int>();
    };
    // What the player does to a thing counts if it is his by the registry, not only by his own belief.
    world->sure = [this](Thing t) {
        if (off_) return false;  // nobody hears of it
        const rep::Entity* e = registry ? registry->find(core->entity_of(t)) : nullptr;
        // One that nobody knows of can have come out of something that is not surely his.
        if (!e) return core->secure(t);
        if (e->owner != this->id || e->claiming || !e->confirmed) return false;
        // As long as it lies there somebody else can be taking it.
        Place p;
        read(e->state(game::item_state::kPlace), p);
        if (p.kind == Place::Kind::Part)
            if (const rep::Entity* l = registry->find(p.of)) read(l->state(game::item_state::kPlace), p);
        return p.kind != Place::Kind::Free && p.kind != Place::Kind::Slot;
    };
    world->write_look = [this](EntityId e, Soul s) {
        if (!registry) return;
        static std::vector<u8> bytes;
        bytes.clear();
        Writer(bytes).u32(s);
        registry->set_stream(e, game::item_stream::kMeta, bytes, registry->host_time());
    };
    world->look_of = [this](EntityId id) {
        const rep::Entity* e = registry ? registry->find(id) : nullptr;
        if (!e || e->stream(game::item_stream::kMeta).empty()) return Soul(0);
        return Reader(e->stream(game::item_stream::kMeta)).u32();
    };
}

Machine::~Machine() = default;

bool Machine::item(const rep::Entity& e) const { return e.kind == game::kItem && !off_; }

Beside* Machine::party_beside() const { return party.rules.beside; }

void Machine::connect() {
    link = id == rep::kHost ? party.net.host() : party.net.join(id);
    kinds_ = {Core::rules(), {.kind = game::kEnemy, .name = "enemy"}};
    kinds_[0].spawns_per_second = party.rules.spawns_per_second;
    if (party_beside()) kinds_.push_back({.kind = game::kRun, .name = "run"});
    registry = rep::Replicator::create(*link, *this, kinds_);
    if (party_beside()) party_beside()->session_started(*this);
    core->session_started(*registry, id != rep::kHost);
    phase_ = Phase::OldScene;
    leaves_at_ = ends_at_ = 1e9;
}

void Machine::look_around() {
    around.clear();
    if (registry && registry->in_world()) registry->each(game::kItem, [&](rep::Entity& e) { around.push_back(&e); });
}

void Machine::spawned(rep::Entity& e) {
    if (e.kind == game::kItem) around.push_back(&e);
    if (item(e)) core->spawned(e);
}

void Machine::despawned(rep::Entity& e) {
    std::erase(around, &e);
    if (item(e)) core->despawned(e);
}

void Machine::world_opened() {
    const bool was_off = off_;
    if (off_) switch_on();
    const Party::Share share = was_off || phase_ != Phase::Playing ? Party::Share() : party.share_of(*this);
    world->did_not_split.clear();
    if (party_beside()) party_beside()->world_opened(*this);
    write_off_what_lies_with_a_bag();
    core->world_opened();
    party.check_share(*this, share);
    around.clear();
    given.clear();
    orphaned.clear();
    if (phase_ == Phase::Loading) return;  // straight into the next one
    // The old scene stands for a while, and the player can still do something in it.
    phase_ = Phase::OldScene;
    leaves_at_ = party.now + (party.rules.seed % 3 == 0 ? 0.05 : party.random.between(0.05, 1.2));
}

void Machine::owner_changed(rep::Entity& e, PeerId before, Bytes args) {
    HandArgs gift;
    owners_told[e.id]++;
    given.erase(e.id), orphaned.erase(e.id);
    if (e.owner == id && read(args, gift) && gift.hand != HandArgs::kNone) given.insert(e.id);
    if (e.owner == id && args.empty()) orphaned.insert(e.id);
    if (!item(e)) return;
    if (before == id && e.owner != id) was_away.insert(e.id);
    core->owner_changed(e, before, args);
}

void Machine::ended() { ends_at_ = 0; }

/// What the level makes on every machine, and what this player has brought.
void Machine::start_scene() {
    world->unpack(luggage);
    luggage = {};
    Random dice(mix64(party.rules.seed + u64(party.scene) * 977));
    for (int i = 0; i < party.rules.loose + party.rules.keyed; i++) {
        const bool keyed = i >= party.rules.loose;
        const u64 key = keyed ? party.key(i - party.rules.loose) : 0;
        const u16 def = keyed ? u16(kJunk) : party.rules.cards > 0 && dice.chance(party.rules.cards) ? u16(kCard) : party.rules.bags > 0 && dice.chance(party.rules.bags / 2) ? u16(kBag) : u16(dice.below(kDefs));
        const Vec3 at{float(dice.between(-1.5, 1.5)), 0.2f, float(dice.between(-1.5, 1.5))};
        // On a guest's machine only the things with a key mean the same as the host's.
        Soul soul = keyed ? party.key_souls.at(key) : 0;
        if (id == rep::kHost && !keyed) soul = party.ledger.create(testing::format("%s of level %d", name_of(def), party.scene).c_str());
        Object& o = world->make(def, at, Origin::World, key, soul);
        o.pose.q = {};
        o.moves_until = 0;
    }
    if (party_beside()) {
        if (id == rep::kHost) registry->spawn(game::kRun, {});
        party_beside()->scene_starts(*this);
    }
    const auto shelf = [](int i) { return Vec3{0.25f * float(i % 7) - 0.75f, 0.9f, i % 2 ? 0.9f : -0.9f}; };
    if (id == rep::kHost) party.shelves.clear();
    if (id == rep::kHost)
        for (int i = 0; i < party.rules.goods; i++) party.shelves.push_back(world->put_on_sale(u8(1 + i % 2), shelf(i), 100 + 10 * i).soul);
    else if (party.rules.goods)
        for (int i = 0; i < 2; i++) world->put_on_sale(3, shelf(10 + i), 50);
    if (id == rep::kHost) {
        party.enemies.clear();
        for (int i = 0; i < party.rules.enemies; i++) {
            const EntityId e = registry->spawn(game::kEnemy, {});
            party.enemies.push_back(e);
            Object& o = world->make(i % 2 ? kJunk : kGun, {}, Origin::Play, 0, party.ledger.create("of an enemy"));
            o.enemy = e;
            core->with_enemy(o.id, e, Place::Kind::EnemyHand, 1, {});
        }
    }
    core->scene_built();
}

void Machine::end(double now) {
    if (!registry) return;
    party.speaks = kNames[id];
    const auto& watch = party.rules.watch_core;
    if (!off_ && registry->network_tick()) world->look_at_enemies();
    if (watch) watch(true);
    if (!off_) core->late(now, world->black);
    if (watch) watch(false);
    registry->flush(now);
}

void Machine::begin(double now, double dt) {
    if (!registry && party_beside() && world) {
        // He plays on alone: the scripts of the game run, and so does what stands beside the items.
        world->frame_is_over();
        party_beside()->update(*this, 0);
        world->step(now, dt);
        core->late(now);
        return;
    }
    if (!registry) return;
    party.speaks = kNames[id];
    world->frame_is_over();
    was_away.clear();
    look_around();
    registry->receive(now);
    if (now >= ends_at_) {
        const Party::Share share = !party.closed_ || off_ || phase_ != Phase::Playing ? Party::Share() : party.share_of(*this);
        world->did_not_split.clear();
        if (party_beside()) party_beside()->session_ended(*this, false);
        core->session_ended(true);
        if (party.closed_) party.check_share(*this, party.without_the_scenes_own(share));
        registry.reset();
        link.reset();
        phase_ = Phase::Alone;
        if (party_beside()) party_beside()->update(*this, 0);
        return;
    }
    if (phase_ == Phase::OldScene && now >= leaves_at_) {
        // What goes along with the players and into their stashes, one after the other: nothing twice.
        if (party_beside()) party_beside()->scene_leaving(*this);
        core->scene_leaving();
        const std::vector<Soul> with_the_others = was_away_himself_ ? party.known_to_the_host() : std::vector<Soul>();
        luggage = world->end_scene();
        for (Soul s : with_the_others) party.ledger.fate[s] = Ledger::Fate::There;
        was_away_himself_ = false;
        std::map<Soul, int> mine;
        luggage.souls(mine);
        std::map<Soul, int>& travellers = party.travellers_[played_in_];
        for (auto& [s, n] : mine) {
            // Somebody has vanished who was just taking it out of something: then he can have it twice.
            party.ledger.fate[s] = n == 1 || party.ledger.torn.count(s) ? Ledger::Fate::There : Ledger::Fate::Gone;
            if (played_in_ < 0) continue;
            const auto [it, first] = travellers.try_emplace(s, id);
            if (!first && it->second != id && !party.ledger.torn.count(s))
                party.fail(testing::format("#%u (%s) goes along with %s and with %s", s, party.ledger.story[s].c_str(), kNames[it->second], name.c_str()));
        }
        played_in_ = -1;
        phase_ = Phase::Loading;
        loaded_at_ = now + party.random.between(0.05, 0.6);
    }
    if (phase_ == Phase::Loading && now >= loaded_at_) {
        start_scene();
        phase_ = Phase::Ready;
        told_ready_ = false;
    }
    if (phase_ == Phase::Ready) {
        if (!told_ready_ && (id != rep::kHost || core->announced())) told_ready_ = registry->world_ready(registry->world());
        if (registry->in_world() && told_ready_) {
            phase_ = Phase::Playing;
            played_in_ = int(registry->world());
        }
    }
    std::erase_if(explosions_, [&](const auto& e) {
        if (now < e.first) return false;
        if (!off_) core->used_up(e.second);
        return true;
    });
    const auto& watch = party.rules.watch_core;
    if (party_beside()) party_beside()->update(*this, phase_ == Phase::Ready || phase_ == Phase::Playing ? registry->world() : 0);
    if (watch) watch(true);
    if (!off_) core->update(now);
    for (int i = 0; i < 4 && !off_ && core->work(); i++) {}
    if (watch) watch(false);
    world->step(now, dt);
}

void Machine::event(rep::Entity* about, rep::EventKind k, Bytes b, PeerId from, double at) {
    // It comes when everything has arrived that was said before, and a little later than the last of that.
    if (k == kGoodbye) ends_at_ = party.now + party.random.between(0, 0.2);
    if (off_) return;
    // mod::Modules brings a feature only what it has named.
    if (k != kExplodes && std::find(Core::kEvents.begin(), Core::kEvents.end(), k) == Core::kEvents.end()) return;
    if (k != kExplodes) return core->event(about, k, b, from, at);
    if (!about) return;
    core->keep_shown(about->id);
    // Sometimes nothing is to be seen of it.
    if (party.random.chance(0.8)) explosions_.push_back({party.now + 0.1, about->id});
}

void Machine::explode(Thing t) {
    if (const EntityId e = core->entity_of(t); e && playing()) registry->send_event(e, kExplodes, {}, rep::Audience::others(), rep::Delivery::Ordered);
    // If it was not surely his it has exploded all the same for everybody, and is there again.
    std::vector<Thing> all;
    world->group(t, all);
    for (Thing m : all)
        if (const Object* o = world->find(m); o && !world->sure(m)) party.ledger.torn.insert(o->soul);
    world->use_up(t, "exploded");
}

Object* Machine::of(EntityId e) {
    const Core::Stand s = core->stand_of(e);
    return s.thing ? world->find(s.thing) : nullptr;
}

void Machine::goes(const std::function<void()>& f) {
    party.count_kept(id);
    party.doubt_payments();
    const std::vector<Soul> known = party.rules.hub ? std::vector<Soul>() : party.known_to_the_host();
    f();
    for (Soul s : known)
        if (party.ledger.cards.count(s)) party.ledger.fate[s] = Ledger::Fate::There;
}

void Machine::vanish() {
    if (!registry) return;
    goes([&] {
        // What nobody else has heard of goes with him; what he has changed in the last seconds can be told wrongly.
        std::map<Soul, int> all;
        world->souls(all);
        luggage.souls(all);
        for (auto& [s, n] : all) {
            party.ledger.set(s, Ledger::Fate::Open, "was with somebody who has vanished");
            party.ledger.torn.insert(s);
        }
        is_heard_by_halves();
        for (auto& [when, s] : world->finished)
            if (party.now - when < 7) party.ledger.set(s, Ledger::Fate::Open, "used up by somebody who has vanished");
        party.doubt(id, "belonged to somebody who has vanished");
        count_bags();
        doubt_what_was_left_to_him();
    });
    party.net.lose(id);
    // He notices it at the same time.
    if (party_beside()) party_beside()->session_ended(*this, false);
    core->session_ended(true);
    registry.reset();
    link.reset();
}

void Machine::come_back() {
    if (registry) return;
    party.net.lose(id);
    party.disconnects_[id] = 0;
    off_ = false;
    was_away_himself_ = true;
    // What he has left to the others lies before him as well, and he can take it along. What his own level has made was nobody's copy as
    // long as he was alone in it.
    for (auto& [t, o] : world->objects()) {
        if (o->doomed || !world->live(*o)) continue;
        if (!o->soul) o->soul = party.ledger.create("of a level that he was alone in");
        for (Soul& s : o->rounds)
            if (!s) s = party.ledger.create("round of a level that he was alone in");
        o->handled = true;  // no copy of something that others have
    }
    std::map<Soul, int> all;
    world->souls(all);
    for (auto& [s, n] : all) party.ledger.torn.insert(s);
    connect();
}

/// As the module does it. What is his by the registry he can throw away now without a word, and others can take what lies there.
void Machine::switch_off() {
    if (off_ || !playing()) return;
    party.doubt_payments();
    for (auto& [t, o] : world->objects()) {
        party.ledger.torn.insert(o->soul);
        party.ledger.torn.insert(o->rounds.begin(), o->rounds.end());
        if (!core->taken(t)) continue;
        o->origin = Origin::Play;
        if (id != rep::kHost) o->key = 0;
    }
    is_heard_by_halves();
    // The others leave it to him, for he was there when the host went on; and now nobody is here who could make it.
    if (party.host().there() && registry->world() != party.host().registry->world())
        for (auto& [item, souls] : party.left_to_[id]) {
            const rep::Entity* e = registry->find(item);
            if (e && !e->claiming && core->stand_of(item).as == Standing::As::Live) continue;
            for (auto& [s, n] : souls)
                if (party.ledger.fate[s] == Ledger::Fate::There) party.ledger.set(s, Ledger::Fate::Open, "was to go along with somebody who has just switched the feature off");
        }
    core->session_ended(false);
    core->scene_leaving();
    off_ = true;
}

void Machine::switch_on() {
    if (!std::exchange(off_, false) || !registry) return;
    world->tell_again();
    core->session_started(*registry, false);
    core->world_opened();
    core->resynced();
    // The enemies say once more what they have.
    for (auto& [t, o] : world->objects())
        if (o->enemy && !o->doomed) core->with_enemy(t, o->enemy, Place::Kind::EnemyHand, 1, {});
    core->scene_built();
}

/// The host makes his things anew from what he has written down last, as far as the host has heard of it: a round that he has pulled out
/// of a magazine, and the magazine with that round in it.
void Machine::is_heard_by_halves() {
    for (auto& [t, o] : world->objects()) party.ledger.torn.insert(o->soul);
    for (Machine* m : {this, party.machines[rep::kHost].get()})
        if (m && m->playing())
            m->registry->each(game::kItem, [&](rep::Entity& e) {
                if (e.owner == id)
                    for (auto& [s, n] : party.souls_of(*m, e)) party.ledger.torn.insert(s);
            });
}

/// The host has gone on, and he goes before he has heard of that, or of what was his when it happened. Nobody has that then.
void Machine::doubt_what_was_left_to_him() {
    if (!party.host().there() || registry->world() == party.host().registry->world()) return;
    for (auto& [item, souls] : party.left_to_[id])
        for (auto& [s, n] : souls)
            if (party.ledger.fate[s] == Ledger::Fate::There) party.ledger.set(s, Ledger::Fate::Open, "was left to somebody who never heard of it");
}

/// Somebody has reached into the bag that he has just let go of, and nobody has heard of that when the level ends: it lies there with the bag.
void Machine::write_off_what_lies_with_a_bag() {
    if (party.rules.hub) return;
    std::for_each(around.begin(), around.end(), [&](const rep::Entity* one) {
        const rep::Entity& e = *one;
        Place p;
        if (e.told_owner() != id || e.owner == id || !read(e.state(game::item_state::kPlace), p) || p.kind != Place::Kind::Hand || p.who != id || p.hands) return;
        const Object* o = of(e.id);
        if (!o || !world->out_of_a_lying_bag.count(o->soul)) return;
        std::map<Soul, int> all;
        world->count_souls(*o, all);
        for (auto& [s, n] : all)
            if (party.ledger.fate[s] == Ledger::Fate::There) party.ledger.set(s, Ledger::Fate::Open, "came out of a bag that lay in a level that was over");
    });
}

/// He goes. What he has put into somebody else's bag in the last moment is with him all the same.
void Machine::count_bags() {
    for (auto& [t, o] : world->objects()) {
        if (!o->inside || o->stand != Object::Stand::Live) continue;
        std::map<Soul, int> his;
        world->count_souls(*o, his);
        for (auto& [s, n] : his)
            if (party.ledger.fate[s] == Ledger::Fate::There) party.ledger.set(s, Ledger::Fate::Open, "went with its owner in a bag that was not his");
    }
}

void Machine::leave() {
    goes([&] {
        party.doubt(id, "belonged to somebody who has left");
        count_bags();
        doubt_what_was_left_to_him();
        // With a lost packet his last words are lost as well, and all of them if he goes while nobody hears him.
        const Party::Outage& out = party.outages_[id];
        const double heard = party.now < out.until ? out.since : party.now;
        if (heard < party.now) is_heard_by_halves();
        for (auto& [when, s] : world->finished)
            if (heard - when < 1.5) party.ledger.set(s, Ledger::Fate::Open, "used up by somebody who has left");
    });
    if (party_beside()) party_beside()->session_ended(*this, false);
    core->session_ended(true);
    registry.reset();
    link.reset();
    party.disconnects_[id] = party.now + 1;
}

bool Machine::say_goodbye() {
    if (!registry) return true;
    if (!core->part_with_everything()) return false;
    registry->flush(party.now);
    std::map<Soul, int> all;
    world->souls(all);
    luggage.souls(all);
    for (auto& [s, n] : all) {
        // In the hub everybody keeps what is his. Elsewhere only what nobody has seen: his stash, his bag.
        const Object* o = world->find_soul(s, true);
        const bool shared = o && core->entity_of(o->id) != rep::kNoEntity;
        if (!shared) party.ledger.set(s, Ledger::Fate::Open, "left with its owner");
    }
    return true;
}

// ---- the party

namespace {
Party* g_party = nullptr;  // whose log it is
}

Party::Party(const Rules& r) : rules(r), net(mix64(r.seed * 7 + 1)), random(mix64(r.seed * 13 + 5)) {
    g_party = this;
    log::set_min_level(r.trace ? log::Level::Debug : log::Level::Warn);
    log::set_sink([](log::Level, const char* line) {
        if (g_party && g_party->rules.trace) g_party->note("  %s [%s]", g_party->speaks, line);
        else if (!g_party || !g_party->quiet_log) std::printf("      log: %s\n", line);
    });
    for (int p = 1; p < 4; p++) net.way[p] = r.way;
    machines[0] = std::make_unique<Machine>(*this, u8(0));
    machines[0]->connect();
    open_scene();
    for (int p = 1; p < r.players; p++) join(p);
}

Party::~Party() {
    for (auto& m : machines)
        if (m && m->registry) m->core->session_ended(true), m->registry.reset();
    g_party = nullptr;
}

void Party::join(int i, const std::function<void(World&)>& alone) {
    disconnects_[i] = 0;
    machines[i] = std::make_unique<Machine>(*this, u8(i));
    Machine& m = *machines[i];
    // He has something with him.
    World::Luggage& l = m.luggage;
    const auto piece = [&](u16 def) {
        World::Luggage::Piece p{ledger.create("brought by a guest"), def, {}, false, {}, {}};
        if (def == kMagazine)
            for (int n = 0; n < 3; n++) p.rounds.push_back(ledger.create("round brought by a guest"));
        return p;
    };
    l.slots[1].push_back(piece(kGun));
    l.stash.push_back(piece(kMagazine));
    l.hands[0].push_back(piece(kRound));
    if (rules.cards > 0 && random.chance(rules.cards)) l.worn.push_back(piece(kBag));
    m.world->unpack(l);
    l = {};
    if (alone) {
        m.core->scene_built();
        alone(*m.world);
        for (int n = 0; n < 3; n++) m.core->late(now);
    }
    m.connect();
    unseen_since_.clear();
}

bool Party::everybody_in() const {
    return std::all_of(std::begin(machines), std::end(machines), [](const auto& m) { return !m || !m->there() || m->playing(); });
}

void Party::tick() {
    finish_frame();
    start_frame();
}

void Party::finish_frame() {
    // Not in time for anybody to do something with them in the frame in which they come into his hand.
    std::erase_if(clothes_, [&](const Clothes& c) {
        if (now < c.at) return false;
        if (c.scene != scene || !host().playing()) return true;
        World& w = *host().world;
        Object& o = w.make(kJunk, {}, Origin::Play, 0, ledger.create("clothes of an enemy"));
        if (!enemies.empty()) o.pose = enemy(enemies.front(), now);
        o.velocity = {-4 * o.pose.p.x, 0, -4 * o.pose.p.z};
        o.moves_until = now + 0.3;
        const bool goes = host().core->give(o.id, u8(c.who), Hand(c.hand));
        note("the host %s clothes #%u to %s", goes ? "gives" : "cannot give", o.soul, kNames[c.who]);
        return true;
    });
    for (auto& m : machines)
        if (m) m->end(now);
    for (auto& m : machines)
        if (m && m->playing() && (closed_ || (host().there() && m->registry->world() != host().registry->world()))) before_he_hears(*m);
    check_always();
    // In the long games not in every frame.
    if (rules.patience < 1 || int(now / rules.frame) % 16 == 0) check_registry();
}

void Party::start_frame() {
    now += rules.frame;
    net.now = now;
    for (int p = 1; p < 4; p++)
        if (disconnects_[p] > 0 && now >= disconnects_[p]) {
            net.lose(u8(p));
            disconnects_[p] = 0;
        }
    for (auto& m : machines)
        if (m) m->begin(now, rules.frame);
}

void Party::strip(int who, int hand) {
    at(who).world->gripping[hand] = true;
    clothes_.push_back({now + (who ? 2 * net.way[who].latency + 0.01 : 0), who, hand, scene});
}

void Party::enemies_act(double chance) {
    Machine& h = host();
    if (!h.playing() || !random.chance(chance) || enemies.empty()) return;
    World& w = *h.world;
    const EntityId e = enemies[size_t(random.below(int(enemies.size())))];
    for (auto& [id, o] : w.objects())
        if (!o->doomed && o->enemy == e) {
            note("an enemy drops %s", w.describe(id).c_str());
            h.core->let_go(id);
            w.enemy_drops(id);
            return;
        }
    std::vector<Thing> all;
    for (auto& [id, o] : w.objects())
        if (w.enemy_can_take(id)) all.push_back(id);
    if (all.empty()) return;
    const Thing t = all[size_t(random.below(int(all.size())))];
    std::vector<Thing> g;
    w.group(t, g);
    note("an enemy picks up %s", w.describe(g.front()).c_str());
    w.enemy_takes(t, e);
    if (h.core->with_enemy(g.front(), e, Place::Kind::EnemyHand, 1, {})) return;
    note("… but may not have it");
    w.enemy_drops(t);
}

void Party::run(double seconds) {
    for (const double end = now + seconds; now < end;) tick();
}

void Party::settle(double seconds) {
    for (int p = 1; p < 4; p++) net.way[p] = {.latency = 0.02};
    for (auto& m : machines)
        if (m) {
            const Mischief was = m->world->mischief;
            m->world->mischief = {};
            m->world->mischief.ghost_fails = was.ghost_fails;
        }
    run(seconds);
}

/// Everything that is part of this item by what the registry of a machine says.
std::map<Soul, int> Party::told_of(const rep::Entity& e) const {
    std::map<Soul, int> all;
    if (const auto s = soul_of.find(e.id); s != soul_of.end()) all[s->second]++;
    Content c;
    if (read(e.state(game::item_state::kContent), e.id, c)) World::count_souls(c.payload, all);
    return all;
}

/// By that, or by what stands there for it.
std::map<Soul, int> Party::souls_of(Machine& m, rep::Entity& e) const {
    std::map<Soul, int> all = told_of(e);
    if (const Object* o = m.of(e.id)) m.world->count_souls(*o, all);
    return all;
}

std::vector<Soul> Party::known_to_the_host() {
    std::vector<Soul> all;
    if (!host().playing()) return all;
    host().registry->each(game::kItem, [&](rep::Entity& e) {
        // What has come out of his own is in the registry as a part of it until he writes it down once more. Of all else he knows what he was told:
        // what stands there for it can be older than that.
        const Object* his = e.owner == 0 && host().core->stand_of(e.id).as == Standing::As::Live ? host().of(e.id) : nullptr;
        std::map<Soul, int> souls;
        if (his) host().world->count_souls(*his, souls);
        else souls = told_of(e);
        for (auto& [s, n] : souls)
            if (ledger.fate[s] == Ledger::Fate::There) all.push_back(s);
    });
    return all;
}

void Party::count_kept(int who) {
    if (!host().playing()) return;
    host().registry->each(game::kItem, [&](rep::Entity& e) {
        Place p;
        read(e.state(game::item_state::kPlace), p);
        gone_with_a_card += p.kind == Place::Kind::Kept && (who < 0 || e.owner == who);
    });
}

void Party::outage(int who, double seconds) {
    Outage& out = outages_[who];
    if (now >= out.until) out = {now, now + seconds};
    net.outage(PeerId(who), seconds);
}

void Party::doubt(int who, const char* why) {
    for (auto& m : machines) {
        if (!m || !m->playing()) continue;
        m->registry->each(game::kItem, [&](rep::Entity& e) {
            const std::map<Soul, int> all = souls_of(*m, e);
            const auto s = soul_of.find(e.id);
            const auto given = handed_over_.find(s != soul_of.end() ? s->second : 0);
            const bool just_given = m->id == who && given != handed_over_.end() && now - given->second < 1.5;
            const bool nobodys = e.owner != who && (!machines[e.owner] || !at(e.owner).there());
            // The scene is over, and he has given it away, and nobody has heard of that.
            const bool over = host().there() && m->registry->world() != host().registry->world();
            const bool takes_it = over && m->id == who && e.told_owner() == who;
            if (e.owner != who && !just_given && !nobodys && !takes_it) return;
            if (!rules.hub && who >= 0 && !just_given && e.owner == who && e.confirmed && !e.claiming && m->id == rep::kHost) return;  // the host gets it
            for (auto& [soul, n] : all)
                if (ledger.fate[soul] == Ledger::Fate::There) ledger.set(soul, Ledger::Fate::Open, why);
        });
    }
}

void Party::share_out() {
    doubt(-1, "belonged to nobody who was still there when a scene ended");
    host().look_around();
    const auto open = [&](const std::map<Soul, int>& souls, const char* why) {
        for (auto& [s, n] : souls)
            if (ledger.fate[s] == Ledger::Fate::There) ledger.set(s, Ledger::Fate::Open, why);
    };
    // Who has not even heard of the last time still has to hear what was left to him then.
    for (int p = 0; p < 4; p++)
        if (!machines[p] || !machines[p]->playing() || machines[p]->registry->world() == host().registry->world()) left_to_[p].clear();
    for (rep::Entity* e : host().around) {
        const Heir his = heir(host(), *e);
        const std::map<Soul, int> told = told_of(*e);
        Machine* m = his.who < 0 ? nullptr : machines[his.who].get();
        if (m) left_to_[his.who][e->id] = told;
        if (!his.on_him && !rules.hub) {
            open(told, "lay in a level that is over");
            // With what its owner has put into it, which is not told at once.
            Machine* owner = e->told_owner() < rep::kMaxPeers ? machines[e->told_owner()].get() : nullptr;
            if (const Object* real = owner && owner->playing() ? owner->of(e->id) : nullptr) {
                Inside in = inside(*owner, *real);
                for (Soul s : in.things) in.all.erase(s);
                open(in.all, "was in something that lay in a level that is over");
            }
        }
        if (!m || !m->playing() || m->off()) open(told, "belonged to somebody who was not there when a scene ended");
    }
}

void Party::open_scene() {
    doubt_payments();
    share_out();
    scene++;
    for (int i = 0; i < rules.keyed; i++) key_souls[key(i)] = ledger.create(testing::format("thing %d that every machine makes for level %d", i, scene).c_str());
    host().registry->open_world(Bytes(&kSceneStays, 1));
}

Party::Inside Party::inside(Machine& m, const Object& o) {
    Inside in;
    m.world->count_souls(o, in.all);
    std::vector<Thing> g;
    m.world->group(o.id, g);
    for (Thing t : g) in.things.insert(m.world->find(t)->soul);
    return in;
}

Party::Inside Party::inside(const rep::Entity& told) {
    Inside in;
    Content c;
    if (!read(told.told_state(game::item_state::kContent), told.id, c)) return in;
    World::count_souls(c.payload, in.all);
    in.things = World::things_in(c.payload);
    return in;
}

/// Somebody has it in this state, and it goes to somebody else as the registry says.
void Party::goes_as_told(const Inside& has, const Inside& told, const char* why) {
    for (auto& [s, n] : has.all)
        if (!told.all.count(s) && !has.things.count(s) && ledger.fate[s] == Ledger::Fate::There) ledger.set(s, Ledger::Fate::Open, why);
    for (auto& [s, n] : told.all)
        if (!has.all.count(s) && !told.things.count(s)) ledger.torn.insert(s);
}

Party::Heir Party::heir(const Machine& m, const rep::Entity& e) const {
    const auto place_of = [](const rep::Entity& one) {
        Place p;
        read(one.told_state(game::item_state::kPlace), p);
        return p;
    };
    const rep::Entity* lead = &e;
    Place p = place_of(e);
    if (p.unpaid) return {};
    if (p.kind == Place::Kind::Part)
        if (const auto at = std::find_if(m.around.begin(), m.around.end(), [&](const rep::Entity* one) { return one->id == p.of; }); at != m.around.end()) p = place_of(*(lead = *at));
    const int owner = e.told_owner();
    // What he has locked and has just let go of is in its holster before the grinder is done with him. Not what lies in a terminal, or a pouch in the air.
    Machine* his = owner < 4 ? machines[owner].get() : nullptr;
    const Object* real = p.tied && his && his->there() ? his->of(lead->id) : nullptr;
    const bool flies = real && his->world->goes_along(real->id);
    const bool held = (p.kind == Place::Kind::Hand && (p.hands || flies)) || p.kind == Place::Kind::Slot || p.kind == Place::Kind::Kept;
    // Out of the hub somebody who leaves has taken his things along, but for what he was only just getting.
    if (rules.hub && p.who != owner && m.orphaned.count(lead->id)) return {};
    // What was given into his hand is there until he says where he has it.
    return {owner, p.who == owner ? held : m.given.count(lead->id) > 0};
}

Party::Share Party::share_of(Machine& m) const {
    Share share;
    for (const rep::Entity* e : m.around) {
        const auto soul = soul_of.find(e->id);
        if (soul == soul_of.end()) continue;
        const Heir who = heir(m, *e);
        if (who.who < 0) continue;
        if (who.who != m.id) {
            share.others[soul->second] = who.who;
            continue;
        }
        const Object* o = m.of(e->id);
        const bool live = m.core->stand_of(e->id).as == Standing::As::Live;
        // What he has let go of stays where it lies.
        if (live ? !o || !m.world->goes_along(o->id) : !who.on_him && !rules.hub) continue;
        std::map<Soul, int> all, told;
        // The content of a part is an old one as soon as it is in that of its leader.
        Place p;
        read(e->told_state(game::item_state::kPlace), p);
        const auto lead = std::find_if(m.around.begin(), m.around.end(), [&](const rep::Entity* one) { return p.kind == Place::Kind::Part && one->id == p.of; });
        Content c, whole;
        const bool in_it = lead != m.around.end() && read((*lead)->told_state(game::item_state::kContent), p.of, whole) && std::count(whole.members.begin(), whole.members.end(), e->id);
        if (!in_it && read(e->told_state(game::item_state::kContent), e->id, c)) World::count_souls(c.payload, told);
        // What was joined to it and stands for itself by now goes its own way, with all that is in it.
        for (const rep::Entity* x : m.around) {
            const auto other = soul_of.find(x->id);
            Place at;
            read(x->told_state(game::item_state::kPlace), at);
            if (x == e || other == soul_of.end() || !told.count(other->second) || (at.kind == Place::Kind::Part && (at.of == e->id || at.of == p.of))) continue;
            std::map<Soul, int> with_it;
            if (Content own; read(x->told_state(game::item_state::kContent), x->id, own)) World::count_souls(own.payload, with_it);
            with_it[other->second]++;
            for (auto& [s, n] : with_it) told.erase(s);
        }
        const bool given_away = e->told_owner() == m.id && e->owner != m.id;
        if (o && (live || given_away) && !m.was_away.count(e->id)) {
            // As he has it, also when he has given it away and nobody has heard of that. But not when others have had it while he heard nothing. What is joined to it can be somebody else's, and so can be what is in
            // his bag since a moment ago.
            all[o->soul]++;
            for (Soul s : o->rounds) all[s]++;
            std::map<Soul, int> inside;
            for (Thing in : o->stored) m.world->count_souls(*m.world->find(in), inside);
            for (auto& [s, n] : inside)
                if (told.count(s)) all[s]++;
        } else {
            all = told;
            all[soul->second]++;
        }
        for (auto& [s, n] : all)
            if (const auto fate = ledger.fate.find(s); fate != ledger.fate.end() && fate->second == Ledger::Fate::There) share.his[s] = e->id;
    }
    return share;
}

void Party::check_share(Machine& m, const Share& share) {
    std::map<Soul, int> goes, lies_here;
    m.world->goes_along().souls(goes);
    if (closed_ && !rules.hub) m.world->souls(lies_here);  // he goes on in this scene
    for (auto& [s, e] : share.his) {
        if (goes.count(s) || lies_here.count(s) || ledger.fate[s] != Ledger::Fate::There) continue;
        const Object* lies = m.world->find_soul(soul_of[e], true);
        if (lies && !m.world->has_room_for(lies->id)) ledger.set(s, Ledger::Fate::Open, "belonged to somebody who had no room for it when a scene ended");
        else fail(testing::format("a scene ends, and #%u (%s), entity %u, is %s's and does not go along with him", s, ledger.story[s].c_str(), e, m.name.c_str()));
    }
    for (auto& [s, who] : share.others) {
        // Rather twice than lost.
        if (goes.count(s) && m.world->did_not_split.count(s)) ledger.torn.insert(s);
        if (goes.count(s) && !ledger.torn.count(s)) fail(testing::format("a scene ends, and #%u (%s) goes along with %s, and it is player %d's", s, ledger.story[s].c_str(), m.name.c_str(), who));
    }
}

/// The host has gone on, or has ended the game, and he has not heard of it yet. What he has joined to something of his and given away with that is his again, and is made as it was
/// written down last.
void Party::before_he_hears(Machine& m) {
    m.registry->each(game::kItem, [&](rep::Entity& e) {
        Place is, told;
        read(e.state(game::item_state::kPlace), is), read(e.told_state(game::item_state::kPlace), told);
        const bool so = e.told_owner() == m.id && e.owner != m.id && is.kind == Place::Kind::Part && told.kind != Place::Kind::Part;
        if (const Object* o = so ? m.of(e.id) : nullptr) goes_as_told(inside(m, *o), inside(e), "went into something that he has joined to a thing and given away when it was over already");
    });
}

void Party::change_scene() {
    if (!host().playing()) return;
    note("the host changes the scene");
    // Those of the level that is over have stayed there, if nobody has taken them along.
    key_souls.clear();
    common = 3;
    open_scene();
}

u64 Party::key(int i) const { return mix64(u64(scene) * 100 + u64(i)) | 1; }

Pose Party::body(PeerId p, double now) {
    // Everybody walks around a little, close enough that all can reach all.
    const float t = float(now) * 0.5f + float(p) * 1.7f;
    return {{0.8f * std::cos(t), 0, 0.8f * std::sin(t)}, axis_angle({0, 1, 0}, t)};
}

Pose Party::enemy(EntityId id, double now) {
    const float t = float(now) * 0.3f + float(id);
    return {{std::cos(t), 0, std::sin(t)}, axis_angle({0, 1, 0}, -t)};
}

Thing Party::make(int machine, u16 def) {
    World& w = *at(machine).world;
    const Vec3 b = w.body(u8(machine)).p;
    return w.make(def, {b.x + 0.3f, 0.8f, b.z}, Origin::Play, 0, ledger.create(testing::format("%s made by %s", name_of(def), kNames[machine]).c_str())).id;
}

Thing Party::thing(int machine, Soul s) {
    const Object* o = at(machine).world->find_soul(s);
    return o ? o->id : 0;
}

EntityId Party::entity(Soul s) const {
    for (auto& [e, soul] : soul_of)
        if (soul == s && machines[0]->registry->find(e)) return e;
    return 0;
}

void Party::fail(const std::string& what) {
    if (problems.size() > 20) return;
    problems.push_back(testing::format("%.3f: %s", now, what.c_str()));
}

void Party::note(const char* format, ...) {
    if (!rules.trace) return;
    char line[512];
    va_list args;
    va_start(args, format);
    std::vsnprintf(line, sizeof line, format, args);
    va_end(args);
    lines.push_back(testing::format("%.3f: %s", now, line));
    if (rules.live) std::printf("%s\n", lines.back().c_str()), std::fflush(stdout);
}

std::string Party::report() const {
    std::string s;
    for (const std::string& p : problems) s += "\n      " + p;
    if (!lines.empty()) {
        s += "\n    what happened before:";
        for (const std::string& l : lines) s += "\n      " + l;
    }
    return s;
}

// ---- always

std::string Party::look_at(int i, Soul s) {
    static const char* const places[] = {"nowhere", "free", "hand", "slot", "enemy hand", "enemy body", "part", "kept"};
    Machine& m = at(i);
    std::string out;
    for (auto& [id, o] : m.world->objects()) {
        if (o->doomed) continue;
        const bool in_it = std::find(o->rounds.begin(), o->rounds.end(), s) != o->rounds.end();
        if (o->soul != s && !in_it) continue;
        std::string where = m.world->describe(id);
        const size_t at = where.find(" at (");
        where.erase(at, where.find(')', at) + 1 - at);
        out += (in_it ? " [a round in " : " [") + where + "]";
    }
    if (!m.registry) return out + " (alone)";
    m.registry->each(game::kItem, [&](rep::Entity& e) {
        const auto it = soul_of.find(e.id);
        if (it == soul_of.end() || it->second != s) return;
        Place p;
        read(e.state(game::item_state::kPlace), p);
        Content c;
        read(e.state(game::item_state::kContent), e.id, c);
        out += testing::format(" {entity %u of %d%s, %s", e.id, e.owner, e.claiming ? " claiming" : "", places[int(p.kind)]);
        if (p.who != rep::kNoPeer) out += testing::format(" of %d/%d", p.who, p.hands);
        if (p.of) out += testing::format(" of %u", p.of);
        out += testing::format(", content %04x of %d%s}", unsigned(c.identity >> 48), int(c.members.size()), m.world->ghost_shown(e.id) ? ", ghost" : "");
    });
    return out;
}

/// Whoever walks over what lies there does not kick it, and what somebody has in his hand strikes him. Without the others, and without the feature, everything is as the game has made it.
void Party::check_who_meets_what(Machine& m) {
    World& w = *m.world;
    const bool others = m.playing() && std::any_of(std::begin(machines), std::end(machines), [&](const auto& o) { return o && o->id != m.id && o->playing(); });
    for (auto& [id, o] : w.objects()) {
        const std::pair<int, Thing> it{m.id, id};
        const bool alone = !m.there() || m.off();
        if (alone && o->passes && !o->doomed) fail(m.name + ": players go through something although there is nobody: " + w.describe(id));
        std::vector<Thing> g;
        if (!alone && others && !o->doomed && o->stand == Object::Stand::Live && o->origin != Origin::Nothing && w.where(id).in == Spot::In::Open) w.group(id, g);
        const bool held = std::any_of(g.begin(), g.end(), [&](Thing t) { return w.find(t)->enemy || contains(w.in_hand(0), t) || contains(w.in_hand(1), t); });
        const bool moves = std::any_of(g.begin(), g.end(), [&](Thing t) { return now < w.find(t)->moves_until; });
        const bool looked_into = o->open && g.size() == 1;  // whoever does so leans over it
        if (g.empty() || (held && !looked_into ? !o->passes : o->passes || moves)) {
            wrongly_met_since_.erase(it);
            continue;
        }
        const double since = wrongly_met_since_.try_emplace(it, now).first->second;
        if (now - since > (held ? 0.1 : 0.7)) fail(m.name + (held ? ": what is in a hand goes through players: " : ": players kick what lies there: ") + w.describe(id));
    }
}

void Party::check_always() {
    if (rules.watch)
        for (int i = 0; i < 4; i++)
            if (machines[i])
                if (std::string l = look_at(i, rules.watch); l != watched_[i]) {
                    lines.push_back(testing::format("%.3f:     %s:%s", now, kNames[i], l.c_str()));
                    watched_[i] = std::move(l);
                }
    for (auto& m : machines)
        if (m) check_who_meets_what(*m);
    for (auto& m : machines) {
        if (!m || !m->there()) continue;
        World& w = *m->world;
        for (const std::string& c : w.crimes) fail(c);
        w.crimes.clear();
        for (auto& [id, o] : w.objects())
            if (o->shut && o->stand == Object::Stand::Live && !o->doomed) fail(m->name + " cannot grip what is his: " + w.describe(id));
        if (!m->playing() || m->off()) continue;
        for (auto& [id, o] : w.objects())
            if (!o->doomed && o->soul && w.live(*o))
                if (const EntityId e = m->core->entity_of(id)) soul_of[e] = o->soul;
        const auto seen = w.seen();
        for (auto& [s, n] : seen)
            if (n.all() > 1 && !ledger.torn.count(s))
                fail(testing::format("%s sees #%u (%s) %d times: %d live, %d on rails, %d ghosts", m->name.c_str(), s, ledger.story[s].c_str(), n.all(), n.live, n.rails, n.ghosts));
        // Whatever is out in the open is to be seen, apart from the time that it takes to make it.
        m->registry->each(game::kItem, [&](rep::Entity& e) {
            const auto [had, first] = owner_seen_[m->id].try_emplace(e.id, Seen{e.owner, e.epoch});  // it can have been given away in the moment in which it was made
            if (!first && had->second.owner != e.owner) {
                had->second = {e.owner, e.epoch};
                std::map<Soul, int> all;
                if (const Object* o = m->of(e.id)) w.count_souls(*o, all);
                for (auto& [soul, n] : all) handed_over_[soul] = now;
            }
            const auto s = soul_of.find(e.id);
            if (s == soul_of.end()) return;
            const auto it = seen.find(s->second);
            const std::pair<int, EntityId> at{m->id, e.id};
            Place place;
            read(e.state(game::item_state::kPlace), place);
            const bool at_a_stranger = std::any_of(std::begin(machines), std::end(machines), [&](auto& other) {
                const Object* o = other ? other->of(e.id) : nullptr;
                return o && o->slot < 0 && (w.strangers.contains(o->sticks_in) || w.strangers.contains(o->enemy) || (o->sticks_in == World::kMyOwn && other.get() != m.get()));
            });
            if (place.kind == Place::Kind::Kept || at_a_stranger || (it != seen.end() && it->second.all() > 0)) {
                unseen_since_.erase(at);
                return;
            }
            const auto [since, fresh] = unseen_since_.try_emplace(at, now);
            worst_gap = std::max(worst_gap, now - since->second);
        });
    }
}

/// What the host's registry says would be true for everybody if its owners were gone in this moment.
void Party::check_registry() {
    if (!host().playing()) return;
    rep::Replicator& r = *host().registry;
    std::map<Soul, EntityId> open;  // by itself or in a group
    std::map<std::string, double> wrong;
    r.each(game::kItem, [&](rep::Entity& e) {
        if (const auto s = soul_of.find(e.id); s != soul_of.end()) open[s->second] = e.id;
        Place p;
        read(e.state(game::item_state::kPlace), p);
        const rep::Entity* lead = p.kind == Place::Kind::Part ? r.find(p.of) : nullptr;
        if (lead && lead->owner != e.owner) wrong[testing::format("entity %u of %d is a part of %u of %d", e.id, e.owner, lead->id, lead->owner)] = now;
    });
    r.each(game::kItem, [&](rep::Entity& e) {
        Info info;
        Content c;
        if (!read(e.info(), info) || (info.def != kBag && info.def != kBelt) || !read(e.state(game::item_state::kContent), e.id, c)) return;
        std::map<Soul, int> in_it;
        World::count_souls(c.payload, in_it);
        for (auto& [s, n] : in_it)
            if (const auto o = open.find(s); o != open.end() && o->second != e.id && !ledger.torn.count(s))
                wrong[testing::format("#%u is in the bag %u and is entity %u", s, e.id, o->second)] = now;
    });
    for (auto& [what, since] : wrong) {
        if (const auto before = wrong_since_.find(what); before != wrong_since_.end()) since = before->second;
        if (now - since > rules.patience) fail("the registry says: " + what);
    }
    wrong_since_ = std::move(wrong);
}

/// All that has been in the host's level is in it still, also what somebody had on him. A round can be there twice, because what a guest has
/// done to a gun in his hand is told only now and then. In the hub everybody has his own.
void Party::check_the_end() {
    if (rules.hub || !host().playing() || host().off()) return;
    host().world->mischief = {};
    count_kept(-1);
    const std::vector<Soul> known = known_to_the_host();
    host().core->session_ended(true);
    host().registry.reset();
    for (const std::string& c : host().world->crimes) fail(c);
    std::map<Soul, int> count;
    host().world->souls(count);
    // What could not be built as it was before is made from its definition, and what was in it is not there then.
    for (Soul s : known)
        if (!count.count(s) && ledger.fate[s] == Ledger::Fate::There) fail(testing::format("the host plays on alone, and #%u (%s) is gone", s, ledger.story[s].c_str()));
}

Party::Share Party::without_the_scenes_own(Share share) const {
    for (auto& [key, s] : key_souls) share.his.erase(s), share.others.erase(s);
    return share;
}

bool Party::pay(int who, Thing t) {
    World& w = *at(who).world;
    if (!w.pay(t)) return false;
    buyers[w.find(t)->soul].push_back(who);
    note("%s pays for %s", kNames[who], w.describe(t).c_str());
    return true;
}

void Party::doubt_payments() {
    if (!host().playing()) return;
    host().registry->each(game::kItem, [&](rep::Entity& e) {
        Place p;
        read(e.state(game::item_state::kPlace), p);
        if (const auto s = soul_of.find(e.id); p.unpaid && s != soul_of.end() && buyers.count(s->second)) ledger.torn.insert(s->second);
    });
}

std::vector<Soul> Party::for_sale() {
    std::map<EntityId, Soul> told;
    std::vector<Soul> all;
    if (host().playing())
        host().registry->each(game::kItem, [&](rep::Entity& e) {
            Place p;
            read(e.state(game::item_state::kPlace), p);
            if (const auto s = soul_of.find(e.id); p.unpaid && s != soul_of.end()) all.push_back(s->second), told[e.id] = s->second;
        });
    for (auto& [id, o] : host().world->objects())
        if (!o->doomed && host().world->live(*o) && host().world->for_sale(*o) && !told.count(host().core->entity_of(id))) all.push_back(o->soul);
    std::sort(all.begin(), all.end());
    return all;
}

void Party::check_goods(bool over) {
    const std::vector<Soul> all = for_sale();
    for (Soul s : shelves) {
        const auto n = std::count(all.begin(), all.end(), s);
        const auto who = buyers.find(s);
        const size_t paid = who == buyers.end() ? 0 : who->second.size();
        if (ledger.torn.count(s) || ledger.fate[s] != Ledger::Fate::There) continue;
        if (paid > 1) fail(testing::format("#%u was paid for %d times", s, int(paid)));
        if (n + (paid > 0) != 1) fail(testing::format("#%u is for sale %d times, and %d have paid for it", s, int(n), int(paid)));
    }
    for (int i = 1; i < 4; i++) {
        if (!machines[i] || (!over && machines[i]->playing()) || rules.beside) continue;  // with stores of their own they have their own in the same places
        for (auto& [id, o] : at(i).world->objects())
            if (!o->doomed && at(i).world->for_sale(*o) && o->store < 3 && o->stand == Object::Stand::Live) fail(at(i).name + " has goods of the host's that nobody has paid for: " + at(i).world->describe(id));
    }
}

void Party::close_the_game() {
    host().end(now);  // his button counts at the start of the next frame
    doubt_payments();
    note("the host closes his game");
    share_out();
    closed_ = true;
    Machine& h = host();
    const Share share = h.off() || !h.playing() ? Share() : share_of(h);
    h.world->did_not_split.clear();
    known_at_the_end_ = known_to_the_host();
    if (rules.beside) rules.beside->session_ended(h, false);
    h.core->session_ended(true);
    if (rules.hub) check_share(h, without_the_scenes_own(share));  // in a level he has all
    h.registry->send_event(rep::kNoEntity, kGoodbye, {}, rep::Audience::others(), rep::Delivery::Ordered);
    h.registry->flush(now);
    h.registry.reset();
    h.link.reset();
}

void Party::check_what_is_left() {
    check_goods(true);
    std::map<Soul, int> count, his;
    std::map<Soul, std::string> who;
    for (auto& m : machines) {
        if (!m) continue;
        for (const std::string& c : m->world->crimes) fail(c);
        std::map<Soul, int> one;
        m->world->souls(one);
        m->luggage.souls(one);
        for (auto& [s, n] : one) count[s] += n, who[s] += testing::format(" %s %d", m->name.c_str(), n);
        if (m->id == rep::kHost) his = one;
    }
    std::set<Soul> everywhere;
    for (auto& [key, s] : key_souls) everywhere.insert(s);
    for (Soul s : known_at_the_end_)
        if (!rules.hub && !his.count(s) && ledger.fate[s] == Ledger::Fate::There) fail(testing::format("it is over, and the host has lost #%u (%s):%s", s, ledger.story[s].c_str(), who[s].c_str()));
    for (auto& [s, f] : ledger.fate) {
        if (everywhere.count(s)) continue;
        const int n = count.count(s) ? count[s] : 0;
        const bool twice = rules.hub && n > 1 && !ledger.torn.count(s), again = rules.hub && n > 0 && f == Ledger::Fate::Gone && !ledger.torn.count(s);
        if (f == Ledger::Fate::There && n == 0 && ledger.guessed.count(s)) guessed_wrong++;
        else if (f == Ledger::Fate::There && (n == 0 || twice)) fail(testing::format("it is over, and #%u (%s) is there %d times:%s", s, ledger.story[s].c_str(), n, who[s].c_str()));
        if (again) fail(testing::format("it is over, and #%u (%s) was used up and is there again:%s", s, ledger.story[s].c_str(), who[s].c_str()));
    }
}

void Party::lose_one_and_look(int who) {
    finish_frame();  // he hears of it at the start of one, and by then all have looked at what was done in the last
    note("%s has lost the connection", at(who).name.c_str());
    // What he can have as well as somebody else: all that they do not agree about in this moment, and what the host does not know him to know.
    std::set<Soul> doubtful = ledger.torn;
    const auto same = [](Bytes a, Bytes b) { return std::equal(a.begin(), a.end(), b.begin(), b.end()); };
    const auto not_reported = [&](const rep::Entity& e) {
        Place p;
        read(e.state(game::item_state::kPlace), p);
        const auto it = owner_seen_[0].find(p.kind == Place::Kind::Part ? p.of : e.id);
        return it != owner_seen_[0].end() && it->second.since > host().registry->seen_by(PeerId(who));
    };
    const auto compare = [&](Machine& m, const Machine& other) {
        m.registry->each(game::kItem, [&](rep::Entity& e) {
            const rep::Entity* there = other.registry->find(e.id);
            const bool agreed = there && there->owner == e.owner && there->told_owner() == e.told_owner() && same(there->state(game::item_state::kContent), e.state(game::item_state::kContent));
            if (agreed && !not_reported(e)) return;
            for (auto& [s, n] : souls_of(m, e)) doubtful.insert(s);
        });
    };
    for (auto& m : machines)
        if (m && m->playing()) compare(*m, host()), compare(host(), *m);
    const std::map<Soul, Ledger::Fate> before = ledger.fate;
    at(who).vanish();
    const std::map<Soul, std::string> then = ledger.story;
    start_frame();
    settle(6);
    // What could not be built several times in a row is tried again only after some seconds. Its owner has it all the same.
    until(10, [&] {
        bool all = true;
        for (auto& m : machines)
            if (m && m->playing())
                m->registry->each(game::kItem, [&](rep::Entity& e) { all &= e.owner != m->id || m->core->stand_of(e.id).as == Standing::As::Live; });
        return all;
    });
    check_goods(false);
    std::map<Soul, int> count;
    for (auto& m : machines)
        if (m) m->world->souls(count), m->luggage.souls(count);
    std::set<Soul> everywhere;
    for (auto& [key, s] : key_souls) everywhere.insert(s);
    for (auto& [s, f] : before) {
        if (count.count(s) && count[s] > 1 && f == Ledger::Fate::There && !doubtful.count(s) && !everywhere.count(s))
            fail(testing::format("#%u (%s) is there %d times, and all knew whose it is", s, ledger.story[s].c_str(), count[s]));
        if (f != Ledger::Fate::There || count.count(s) || everywhere.count(s) || ledger.left_out.count(s) || ledger.story[s] != then.at(s)) continue;
        if (ledger.guessed.count(s)) guessed_wrong++;
        else fail(testing::format("#%u (%s) is nowhere", s, ledger.story[s].c_str()));
    }
}

// ---- after a quiet moment

void Party::check_quiet() {
    if (rules.watch)
        for (int i = 0; i < 4; i++)
            if (machines[i]) lines.push_back(testing::format("%.3f: at the end %s:%s", now, kNames[i], look_at(i, rules.watch).c_str()));
    std::map<Soul, int> count;
    std::map<Soul, std::string> holders;
    for (auto& m : machines) {
        if (!m || !m->there()) continue;
        if (!m->playing()) {
            fail(m->name + " has not come into the world");
            continue;
        }
        m->world->souls(count);
        for (int h = 0; h < 2; h++)
            for (Thing t : m->world->in_hand(h)) {
                const Soul s = m->world->find(t)->soul;
                std::string& who = holders[s];
                if (!who.empty() && who != m->name && !ledger.torn.count(s)) fail(testing::format("#%u is in the hands of %s and of %s", s, who.c_str(), m->name.c_str()));
                who = m->name;
            }
    }
    if (!ok()) return;
    // Nothing twice, nothing lost.
    for (auto& [s, n] : count) {
        if (n > 1 && !ledger.torn.count(s)) fail(testing::format("#%u (%s) exists %d times", s, ledger.story[s].c_str(), n));
        if (ledger.fate[s] == Ledger::Fate::Gone && !ledger.torn.count(s)) fail(testing::format("#%u (%s) was used up and is there again", s, ledger.story[s].c_str()));
    }
    for (auto& [s, f] : ledger.fate) {
        if (f != Ledger::Fate::There || count.count(s)) continue;
        if (ledger.guessed.count(s)) {
            guessed_wrong++;
            ledger.set(s, Ledger::Fate::Open, "nobody knew what it had come out of");
        } else {
            fail(testing::format("#%u (%s) is lost", s, ledger.story[s].c_str()));
        }
    }

    // Each entity has one real thing at its owner's and one picture everywhere else, in the same state.
    host().registry->each(game::kItem, [&](rep::Entity& e) {
        Machine* owner = e.owner < 4 ? machines[e.owner].get() : nullptr;
        if (!owner || !owner->playing()) return fail(testing::format("entity %u belongs to %d, who is not here", e.id, e.owner));
        const Core::Stand real = owner->core->stand_of(e.id);
        const Object* o = real.as == Standing::As::Live ? owner->world->find(real.thing) : nullptr;
        if (!o) return fail(testing::format("entity %u (#%u) has no object at %s, who owns it: %s", e.id, soul_of[e.id], owner->name.c_str(), owner->core->describe(e.id).c_str()));
        if (!o->soul) return fail(testing::format("%s has told of something that only his level has made: %s, origin %d", owner->name.c_str(), owner->world->describe(o->id).c_str(), int(o->origin)));
        Place place;
        if (!read(e.state(game::item_state::kPlace), place)) return fail(testing::format("entity %u is nowhere", e.id));
        const Spot spot = owner->world->where(real.thing);
        const bool in_hand = std::any_of(std::begin(machines), std::end(machines), [&](const auto& m) {
            std::vector<Thing> g;
            if (m.get() == owner) m->world->group(real.thing, g);
            for (int h = 0; m.get() == owner && h < 2; h++)
                for (Thing t : m->world->in_hand(h))
                    if (std::find(g.begin(), g.end(), t) != g.end()) return true;
            return false;
        });
        const EntityId lead = place.kind == Place::Kind::Part ? place.of : e.id;
        Place at = place;
        if (const rep::Entity* l = host().registry->find(lead)) read(l->state(game::item_state::kPlace), at);
        // As long as what he has locked is not in its holster he has it. In a socket all can see it.
        const bool out = spot.tied && spot.in == Spot::In::Open && !spot.plugged;
        const Place::Kind expected = in_hand || out ? Place::Kind::Hand : spot.in == Spot::In::Slot ? Place::Kind::Slot : spot.in == Spot::In::Private ? Place::Kind::Kept :
                                     o->enemy || owner->world->find(real.thing)->enemy ? Place::Kind::EnemyHand : Place::Kind::Free;
        if (at.kind != expected && !(o->group && at.kind == Place::Kind::EnemyHand))
            fail(testing::format("entity %u (#%u) is said to be at %d and is at %d: %s", e.id, o->soul, int(at.kind), int(expected), owner->world->describe(real.thing).c_str()));
        if (at.kind == Place::Kind::Kept) {
            if (o->def != kCard || !(spot.on_me || owner->world->only_here(spot.inside)) || owner == machines[0].get() || rules.hub)
                fail(testing::format("%s tells of #%u in his bag, which is nobody's business: %s", owner->name.c_str(), o->soul, owner->world->describe(real.thing).c_str()));
            for (auto& m : machines) {
                if (!m || m.get() == owner || !m->playing()) continue;
                if (m->world->pictures(o->soul) > 0 && !ledger.torn.count(o->soul)) fail(testing::format("%s sees #%u, which %s has in his bag", m->name.c_str(), o->soul, owner->name.c_str()));
                if (m->world->has_handle(e.id)) fail(testing::format("%s can grip #%u, which %s has in his bag", m->name.c_str(), o->soul, owner->name.c_str()));
            }
            return;
        }
        // What is locked to a holster belongs to him who wears that, and to nobody else.
        if (at.tied != (spot.tied ? Tie{owner->id, spot.tied_slot, 0} : Tie{}))
            fail(testing::format("entity %u (#%u) of %s is said to be locked to holster %d of %d, and it is%s: %s", e.id, o->soul, owner->name.c_str(), at.tied.at, at.tied.who, spot.tied ? " to another one" : " not", owner->world->describe(real.thing).c_str()));
        const bool shut = at.tied && !(at.kind == Place::Kind::Slot && at.copies);
        const bool looked_into = at.kind == Place::Kind::Hand && at.open && real.as == Standing::As::Live;
        if (at.kind == Place::Kind::Hand && (at.open != o->open || at.fixed != (o->open && o->hangs)) && o->def == kBag)
            fail(testing::format("entity %u (#%u) of %s is said to be %s, and it is not so: %s", e.id, o->soul, owner->name.c_str(), at.open ? "open" : "shut", owner->world->describe(real.thing).c_str()));
        if (at.unpaid != (spot.goods == Spot::Goods::Common ? spot.store : 0))
            fail(testing::format("entity %u (#%u) of %s is said to be goods of store %d, and it is %s", e.id, o->soul, owner->name.c_str(), at.unpaid, owner->world->describe(real.thing).c_str()));
        for (auto& m : machines) {
            if (!m || m.get() == owner || !m->playing()) continue;
            if (at.unpaid && !m->world->sells_here(at.unpaid)) {
                if ((m->world->pictures(o->soul) > 0 && !ledger.torn.count(o->soul)) || m->of(e.id) || m->world->has_handle(e.id))
                    fail(testing::format("%s can see or grip entity %u (#%u), which a store sells whose merchant he has not found: %s", m->name.c_str(), e.id, o->soul, m->core->describe(e.id).c_str()));
                continue;
            }
            // (What he has put into a holster is seen there.)
            if (at.kind != Place::Kind::Slot && (o->sticks_in == World::kMyOwn || (o->sticks_in && m->world->strangers.contains(o->sticks_in)) || (o->enemy && m->world->strangers.contains(o->enemy)))) {
                if ((m->world->pictures(o->soul) > 0 && !ledger.torn.count(o->soul)) || m->world->has_handle(e.id))
                    fail(testing::format("%s can see or grip entity %u (#%u), which sticks in somebody who does not stand there, or is in his hand: %s", m->name.c_str(), e.id, o->soul, m->core->describe(e.id).c_str()));
                continue;
            }
            // Only the gun could be made here, from its definition: what is joined to it is missing, or left over from before.
            const Object* whole = lead != e.id ? m->of(lead) : nullptr;
            if (whole && whole->plain) continue;
            const int pictures = m->world->pictures(o->soul);
            if (pictures != 1 && !(pictures > 1 && ledger.torn.count(o->soul))) {
                fail(testing::format("%s sees entity %u (#%u, %s) of %s %d times; place %d: %s", m->name.c_str(), e.id, o->soul, ledger.story[o->soul].c_str(), owner->name.c_str(), pictures, int(at.kind), m->core->describe(e.id).c_str()));
                continue;
            }
            if (at.kind == Place::Kind::Free) {
                const Object* copy = m->of(e.id);
                if (!copy) fail(testing::format("%s has no object for entity %u, which lies around", m->name.c_str(), e.id));
                else if (!copy->plain && m->world->state_of(copy->id) != owner->world->state_of(real.thing))
                    fail(testing::format("%s has entity %u in another state than %s\n        %s; %s\n        %s; %s", m->name.c_str(), e.id, owner->name.c_str(), m->world->describe(copy->id).c_str(),
                                         m->core->describe(e.id).c_str(), owner->world->describe(o->id).c_str(), owner->core->describe(e.id).c_str()));
                // (Led it is joined to him, and has to be solid; and where in him it sits it knows by itself.)
                else if (const bool joined = copy->stand == Object::Stand::Led && copy->sticks_in == o->sticks_in; copy->soft != (o->sticks_in != 0 && !joined))
                    fail(testing::format("%s has entity %u (#%u) %s", m->name.c_str(), e.id, o->soul, o->sticks_in ? "in somebody's body, and it pushes him away" : "lying there, and it touches nothing"));
                else if (!(joined && o->sticks_in) && distance(copy->pose.p, o->pose.p) > (o->sticks_in ? 0.06f : 0.02f))  // he walks about, and is seen a moment later
                    fail(testing::format("%s has entity %u (#%u) %.2f m away from where it is\n        %s\n        %s", m->name.c_str(), e.id, o->soul, distance(copy->pose.p, o->pose.p),
                                         m->core->describe(e.id).c_str(), owner->core->describe(e.id).c_str()));
            } else if (looked_into) {
                // The real one, with all that he has in it, and nothing of it is in his way.
                const Object* copy = m->of(e.id);
                if (!copy || copy->stand != Object::Stand::Rails || m->world->ghost_shown(e.id))
                    fail(testing::format("%s sees only a picture of the open bag #%u: %s", m->name.c_str(), o->soul, m->core->describe(e.id).c_str()));
                else if (!copy->plain && m->world->state_of(copy->id) != owner->world->state_of(real.thing))
                    fail(testing::format("%s sees something else in the open bag #%u of %s\n        %s\n        %s", m->name.c_str(), o->soul, owner->name.c_str(), m->world->describe(copy->id).c_str(), owner->world->describe(o->id).c_str()));
                else if (!copy->in_hand || copy->soft)
                    fail(testing::format("%s runs into the open bag #%u", m->name.c_str(), o->soul));
            } else if (const Object* copy = m->of(e.id); m->world->mischief.ghost_fails == 0 && !m->world->ghost_shown(e.id) && !(copy && copy->stand == Object::Stand::Led && !copy->unseen)) {
                fail(testing::format("%s has no ghost of entity %u, which somebody has", m->name.c_str(), e.id));
            }
            if (lead != e.id && m->world->has_handle(e.id)) fail(testing::format("%s has a handle for entity %u, which is part of %u: it hangs in the air where they were joined", m->name.c_str(), e.id, lead));
            if (const Object* here = m->core->stand_of(e.id).as == Standing::As::OnRails ? m->of(e.id) : nullptr; here && here->shut != (shut || (here->stand == Object::Stand::Led && at.hands != 0)))
                fail(testing::format("%s %s entity %u (#%u, locked to a holster of %d): %s", m->name.c_str(), shut ? "can grip" : "cannot grip", e.id, o->soul, at.tied.who, m->world->describe(here->id).c_str()));
            if (const Object* here = m->of(e.id); here && here->in_hand && !looked_into) fail(testing::format("%s has #%u still in the hand of somebody", m->name.c_str(), o->soul));
            if (lead == e.id && m->world->has_handle(e.id) != (at.kind != Place::Kind::Free && !shut && !looked_into))
                fail(testing::format("%s has %s handle for entity %u at %d", m->name.c_str(), m->world->has_handle(e.id) ? "a" : "no", e.id, int(at.kind)));
        }
    });
    check_goods(false);
    // Nothing in the open that the others do not know of, and nothing left over.
    for (auto& m : machines) {
        if (!m || !m->playing()) continue;
        for (auto& [id, o] : m->world->objects()) {
            if (o->doomed) continue;
            if (o->def == kCard && m->world->where(id).on_me && m->id != rep::kHost && !rules.hub && !m->registry->find(m->core->entity_of(id)))
                fail(m->name + " does not say that he has the card in his bag: " + m->world->describe(id));
            if (o->enemy && o->stand != Object::Stand::Live) fail("an enemy holds something that somebody else has got: " + m->world->describe(id));
            if (o->stand == Object::Stand::Live) {
                const Spot s = m->world->where(id);
                if (s.in != Spot::In::Private && s.goods != Spot::Goods::Own && o->origin != Origin::Private && !m->world->only_here(id) && !m->registry->find(m->core->entity_of(id)))
                    fail(m->name + " has something that nobody knows of: " + m->world->describe(id));
            } else if (!o->inside && !(o->group && m->world->find(o->group->front())->inside) && m->core->entity_of(id) == 0) {
                fail(m->name + " has something left over: " + m->world->describe(id));
            }
        }
        // What somebody has out of a pack of his own nobody else hears of, and nothing that is told names it.
        for (auto& other : machines)
            if (other && other != m && other->playing())
                for (Soul s : m->world->only_mine)
                    if (!m->world->told_as_another.count(s) && other->world->pictures(s) > 0) fail(testing::format("%s sees #%u, which only %s has", other->name.c_str(), s, m->name.c_str()));
        for (auto& [id, o] : m->world->objects())
            if (m->world->only_here(id) && m->core->entity_of(id)) fail(m->name + " tells of something that only his game has: " + m->world->describe(id));
        const Troubles& t = m->core->troubles();
        const bool all_small = m->world->mischief.monster == 0xFFFF;
        if (t.malformed || t.not_finite || (all_small && t.unwritten))
            fail(testing::format("%s: %u malformed, %u not finite, %u not taken by the registry", m->name.c_str(), t.malformed, t.not_finite, t.unwritten));
    }
}

}  // namespace coop::items
