// A made-up game on up to four machines, and an account of every hit in it.
//
// Every machine has all things (players, enemies, drones, loose things, doors, walls), but like in the real game only
// one of them decides about each. Projectiles fly on every machine as the core of that machine lets them; which thing
// one hits is thrown with dice from its number and from the machine, because no two machines see exactly the same. The
// account does not ask the core or its table what should happen: it knows who decides and expects exactly one
// application there.
#pragma once

#include <array>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "base/hash.hpp"
#include "carrier.hpp"
#include "game/applying.hpp"
#include "game/combat/core.hpp"
#include "game/schema.hpp"
#include "testing.hpp"

namespace coop::combat {

inline u64 dice(u64 a, u64 b = 0, u64 c = 0, u64 d = 0) { return Digest().add(a).add(b).add(c).add(d).value(); }

template <class T>
bool same_bits(const T& a, const T& b) {
    return std::memcmp(&a, &b, sizeof(T)) == 0;
}

/// A collider, by a number that means the same everywhere.
struct Place {
    Thing thing = Thing::Scenery;
    int index = 0, piece = 0;

    i32 collider() const { return i32(thing) * 10000 + index * 10 + piece + 1; }
    static Place of(i32 collider) {
        const int n = collider - 1;
        return {Thing(n / 10000), n % 10000 / 10, n % 10};
    }
};

// Names of the entities. An enemy who has died is followed by another one with the next hundred.
inline constexpr rep::EntityId kEnemies = 100000, kDrones = 2000, kGuns = 3000, kBlades = 1u << 24;

struct Numbers {
    int enemies = 6, drones = 3, loose = 8, doors = 5;
};

/// One contact of a bullet with one thing, one blow, one explosion on one machine …
struct Due {
    int machine = -1;      // where it has to be applied, once
    int by = -1;           // who has found it
    bool on_body = false;  // of a player: it does not count when he is dead
    bool friendly = false; // and another player has done it: it does not count when friendly fire is off
    rep::EntityId enemy = rep::kNoEntity;  // who strikes: when he is gone nobody hears of it any more
    bool may_be_lost = false;
    Contact contact;       // as it was where it was found; places in the space of the thing
    int applied = 0;
};

struct Account {
    std::map<std::string, Due> due;
    int found = 0, wrong = 0, lost = 0;

    Due& expect(const std::string& key, int machine, int by) {
        Due& d = due[key];
        CHECK_MSG(d.machine < 0, "%s is expected twice: the test itself is wrong", key.c_str());
        d.machine = machine;
        d.by = by;
        found++;
        return d;
    }
    Due* apply(const std::string& key, int machine) {
        auto d = due.find(key);
        if (d == due.end() || d->second.machine != machine) {
            wrong++;
            CHECK_MSG(false, "%s was applied on machine %d%s", key.c_str(), machine, d == due.end() ? ", and nobody has done it" : ", which does not decide about it");
            return nullptr;
        }
        d->second.applied++;
        CHECK_MSG(d->second.applied == 1, "%s was applied %d times", key.c_str(), d->second.applied);
        return &d->second;
    }
    /// Those that are still under way and for which `f` is true may get lost: their world has ended, or their victim.
    template <class F>
    void excuse(F&& f) {
        for (auto& [key, d] : due)
            if (d.applied == 0 && !d.may_be_lost && f(key, d)) d.may_be_lost = true;
    }
    /// Everything was applied.
    void settle() {
        int missing = 0;
        for (const auto& [key, d] : due) {
            if (d.applied > 0) continue;
            if (d.may_be_lost) lost++;
            else if (missing++ < 10) CHECK_MSG(false, "%s of %d never arrived at machine %d", key.c_str(), d.by, d.machine);
        }
        CHECK_EQ(missing, 0);
    }
};

struct FakeWeapon {
    Item item;
    float own_damage;
};

class Machine;

/// How often things happen, per second and machine.
struct Script {
    double shots = 6, loads = 0.5, birdshot = 0.1, blows = 1.5, grenades = 0.3, capsules = 0.2, grips = 2;
    // at the host
    double enemy_shots = 8, enemy_loads = 1, enemy_blows = 1, enemy_grenades = 0.5, enemies_die = 0;
    double switches = 0;  // friendly fire off or on
    double players_die = 0;
};

struct World {
    Numbers numbers;
    std::unique_ptr<Carrier> net;
    std::vector<std::unique_ptr<Machine>> machines;
    std::vector<rep::PeerId> loose_owner;  // the registry's truth about loose things
    std::vector<u32> generation;           // of each enemy
    Account account;
    std::map<std::string, double> sent_at;  // shots by sender and number
    std::map<u32, std::pair<rep::PeerId, double>> exploded_at;
    std::array<double, rep::kMaxPeers> died{-10, -10, -10, -10}, back{-10, -10, -10, -10};
    std::array<bool, rep::kMaxPeers> friendly{true, true, true, true};  // friendly fire is on, as each machine has heard it
    double friendly_known_at = -10;  // from then on by everybody
    int spared = 0, turned = 0;      // hits of players on others that did nothing; how often the switch was turned
    struct Kill {
        int killer = -1;      // -1: nobody
        bool seen = false;    // on the killer's machine
        int counted = 0;
    };
    std::map<rep::EntityId, Kill> kills;
    struct Later {
        double at;
        std::function<void()> what;
    };
    std::vector<Later> later;
    u32 serial = 1;         // of projectiles, blows, explosions
    bool failures = false;  // pictures throw now and then

    World(int count, std::unique_ptr<Carrier> carrier, Numbers n = {});
    ~World();
    void frame(double dt, const Script* act);
    double now() const { return net->now(); }

    rep::EntityId enemy(int index) const { return kEnemies + generation[size_t(index)] * 100 + u32(index); }
    bool alive(int player) const { return now() >= back[size_t(player)]; }
    /// The others hear of it a moment later.
    bool looks_alive(int player) const { return now() - 0.1 < died[size_t(player)] || now() - 0.1 >= back[size_t(player)]; }
    void kill_player(int player);
    void turn_friendly_fire();
    bool friendly_known() const { return now() > friendly_known_at; }
    void kill_enemy(int index, int killer);
    void add_things();
};

/// What a bullet hits: thrown from its number. `variant`: the machine for which it is thrown, because each sees the
/// things a little elsewhere.
std::vector<Place> path_of(const World& w, u32 serial, int variant);

/// The number of a projectile is in its velocity, so that every contact names it.
inline Vec3 velocity_of(u32 serial) { return {250, float(serial) / 4096, 400}; }
inline u32 serial_of(Vec3 velocity) { return u32(velocity.y * 4096); }
inline float amount_of(u32 serial, int link) { return float(serial * 4 + u32(link)) / 64; }
/// Between 10 and 74, another one for each blow.
inline float number_as_damage(u32 serial) { return 10 + float(serial % 262144) / 4096; }

class Machine final : public Port {
public:
    Machine(World& world, int id) : world_(world), id_(id), core(*this, u32(dice(77, u64(id)))) { core.session_started(); }

    // ---- what the player and the game do here
    /// `enemy`: on the host, one of his fires.
    void fire_gun(int pellets, rep::EntityId enemy = rep::kNoEntity) {
        core.shot_begins(kGuns + u32(id_), start_of(enemy));
        for (int i = 0; i < pellets; i++) spawn(velocity_of(world_.serial++));
        core.recorder().sound(true, false);
        core.recorder().flash(0.5f, 0.25f);
        core.shot_ends();
    }
    /// It goes off here, for he has had it last. `by`: who has thrown it, which can be somebody else.
    void grenade(rep::PeerId by) {
        const u32 n = world_.serial++;
        world_.exploded_at[n] = {rep::PeerId(id_), world_.now()};
        Blast b;
        b.item = Item(n % 60000);
        b.entity = n;
        b.by = by;
        b.pose.p = {float(n), 0, 0};
        CHECK(core.explodes(i32(n), b));
        if (n % 3 == 0) CHECK(!core.explodes(i32(n), b));  // some do it twice in one frame
        everybody_sees(blast_key(n));
        world_.account.apply(blast_key(n) + at(id_), id_);
        fragments_.insert(fragments_.end(), 6, by);
    }
    /// An enemy throws something, and a second later it explodes.
    void enemy_grenade(rep::EntityId enemy) {
        const i32 object = i32(world_.serial++);
        core.shot_begins(kGuns + u32(id_), start_of(enemy));
        core.launched(object, {{{float(object), 1, 0}, {}}, {0, 5, 20}, {}});
        core.shot_ends();
        flying_things_.insert(object);
        world_.later.push_back({world_.now() + 0.05 + 2 * float(object % 7) / 7, [this, object] {
            CHECK(core.launched_explodes(object, {{float(object), 0, 0}, {}}));
            flying_things_.erase(object);
            if (in_hand_ == object) in_hand_ = 0;
            world_.exploded_at[u32(object)] = {rep::kHost, world_.now()};
            everybody_sees(blast_key(u32(object)));
            world_.account.apply(blast_key(u32(object)) + at(0), 0);
            fragments_.insert(fragments_.end(), 6, rep::kNoPeer);
        }});
    }
    /// He grips one of those things, or lets go of it.
    void grip_or_let_go() {
        const auto& here = id_ == 0 ? flying_things_ : copies;
        in_hand_ = in_hand_ == 0 && !here.empty() ? *here.rbegin() : 0;
        gripped_at_ = world_.now();
    }
    void empties_his_hand() { in_hand_ = 0; }
    /// What he has had in his hand for so long that all others have heard of it: the number of the host's thing. 0: nothing.
    i32 holds_for(double seconds) { return in_hand_ != 0 && world_.now() - gripped_at_ > seconds ? thing_of(in_hand_) : 0; }

    void strike(int victim, int link, float strength) {
        const u32 n = world_.serial++;
        FakeWeapon& w = weapons_.emplace_back(FakeWeapon{Item(300 + id_), number_as_damage(n)});
        struck_players_[size_t(victim)].push_back(blow(puppet::Blow::Blunt, puppet::Leaf::TookDamage, link, ++strokes_, &w, strength));
        if (spares(rep::PeerId(id_), victim)) world_.spared++;
        else if (can_be_hit(rep::PeerId(victim)) && strength > kTouch) expect_friendly(blow_key(id_, w.own_damage, victim), victim);
    }
    void swing_of_enemy(rep::EntityId enemy) {
        const u32 n = world_.serial++;
        Swing s;
        s.weapon = kBlades + n;
        s.item = 400;
        s.from = 0.25f;
        s.to = 0.6f;
        s.amount = number_as_damage(n);
        core.enemy_swings(enemy, s);
        for (const auto& m : world_.machines)
            if (m->id_ != 0 && swing_touches(s.weapon, m->id_)) expect_on_body(swing_key(s.weapon, m->id_), m->id_).enemy = enemy;
    }
    void crush() {
        Capsule c;
        c.item = 500;
        core.crushed(c);
    }

    // ---- the frame
    void update() {
        try {
            core.update(world_.now() + 1000 * id_);  // every machine has a clock of its own
        } catch (const std::runtime_error&) {
            failed_updates++;
        }
        for (const rep::PeerId by : std::exchange(fragments_, {})) {  // thrown anew on each machine
            core.enter(Tag::Shared, by);
            CHECK_EQ(core.spares_me(), spares(by, id_));
            spawn(velocity_of(world_.serial++), by);
            core.leave();
        }
    }
    /// Everything that flies meets something, once per frame like in the game.
    void physics() {
        frame_++;
        std::vector<Flying> now;
        std::swap(now, flying_);
        for (const Flying& f : now) {
            if (f.frame > frame_) {
                flying_.push_back(f);
                continue;
            }
            for (size_t i = 0; i < f.path.size(); i++) meet(f, f.path[i], int(i));
        }
    }
    void late(bool network_tick) {
        for (auto& [enemy, hits] : struck_enemies_) core.enemy_struck(enemy, hits);
        struck_enemies_.clear();
        for (size_t v = 0; v < struck_players_.size(); v++) {
            if (!struck_players_[v].empty()) core.player_struck(rep::PeerId(v), struck_players_[v]);
            struck_players_[v].clear();
        }
        core.late(network_tick);
    }

    // ---- Port
    rep::PeerId self() const override { return rep::PeerId(id_); }
    double host_time() const override { return world_.now(); }
    double playback(rep::PeerId p) const override { return world_.net->playback(rep::PeerId(id_), p); }
    bool friendly_fire() const override { return world_.friendly[size_t(id_)]; }
    bool send(rep::EntityId about, rep::EventKind kind, Bytes b, rep::Audience to, rep::Delivery how) override {
        sent_bytes += b.size();
        messages[kind]++;
        if (kind == game::kShot) {
            Shot s;
            CHECK(decode(b, s));
            world_.sent_at[shot_key(id_, s.number)] = world_.now();
        }
        return world_.net->send(rep::PeerId(id_), about, kind, b, to, how);
    }

    Struck what_is(i32 collider) override {
        const Place p = Place::of(collider);
        Struck s;
        s.thing = p.thing;
        s.frame = frame_of(p);
        switch (p.thing) {
            case Thing::Scenery: case Thing::Friend: s.here = true; break;
            case Thing::Level: s.here = id_ == 0; break;
            case Thing::Loose: s.here = world_.loose_owner[size_t(p.index)] == id_; break;
            case Thing::Player:
                s.here = p.index == id_;
                s.player = rep::PeerId(p.index);
                s.part = Part(p.piece);
                break;
            case Thing::Enemy: s.here = id_ == 0; break;
            case Thing::Drone:
                s.here = id_ == 0;
                s.drone = kDrones + u32(p.index);
                s.piece = p.piece;
                break;
        }
        return s;
    }
    bool wake(i32 collider) override {
        world_.loose_owner[size_t(Place::of(collider).index)] = rep::PeerId(id_);
        return true;
    }
    bool can_be_hit(rep::PeerId p) const override { return world_.looks_alive(p) && world_.net->present(p); }
    bool part_pose(rep::PeerId p, Part part, Pose& out) const override {
        out = frame_of({Thing::Player, p, int(part)});
        return true;
    }
    Weapon weapon(::game::Component* c) override {
        const FakeWeapon& w = *reinterpret_cast<const FakeWeapon*>(c);
        return {w.item, w.own_damage};
    }
    rep::EntityId item_of(::game::Component*) override { return rep::kNoEntity; }
    bool is_mine(rep::EntityId) const override { return true; }
    u8 fist(::game::Component*) const override { return 0; }
    led::Stroke stroke(rep::EntityId, u8, rep::EntityId, rep::PeerId, double, double) override { return led::Stroke::Counts; }
    bool in_play() const override { return world_.alive(id_); }
    Vec3 my_eyes() const override { return stance_of(id_).eyes.p; }
    puppet::Links my_links() const override { return puppet::body_links(stance_of(id_)); }
    float my_height() const override { return stance_of(id_).tall; }
    Vec3 my_hand(int h) const override { return frame_of({Thing::Player, id_, int(Part::LeftHand) + h}).p; }
    Shape my_box(Box box) const override {
        const puppet::Stance s = stance_of(id_);
        if (box == Box::Head) return {s.eyes, 0};
        if (box != Box::Torso) return {{my_hand(box == Box::RightHand), {}}, 0};
        return {{{s.eyes.p.x, s.feet, s.eyes.p.z}, s.eyes.q}, s.eyes.p.y - s.feet - 0.15f};
    }
    bool in_sight(Vec3, Vec3) const override { return true; }

    bool muzzle(rep::EntityId, int, Vec3& out) override {
        fail_sometimes();
        out = {0.1f, 1, 2};
        return true;
    }
    void show_shot(const Shot& s, rep::EntityId, rep::PeerId from) override {
        const std::string key = shot_key(from, s.number);
        CHECK_MSG(shown_[key]++ == 0, "shot %s is shown again on machine %d", key.c_str(), id_);
        CHECK(game::Applying::foreign());
        const double late = playback(from) - world_.sent_at[key], age = world_.now() - world_.sent_at[key];
        const double most = s.enemy != rep::kNoEntity ? kLateBullets : kLatePicture;
        CHECK_MSG(late <= most + 1e-3, "shot %s is shown %.3f s too late", key.c_str(), late);
        CHECK_MSG(late >= -1e-3 || playback(from) == 0 || age >= 0.69, "shot %s is shown %.3f s too early", key.c_str(), -late);
        fail_sometimes();
    }
    u64 fire(const Shot&, Vec3, Vec3 v, const Culprit& who) override { return spawn(v, who.player); }
    i32 launch(const Shot& s) override {
        const i32 copy = ++last_copy_;
        copies.insert(copy);
        copy_of_[copy] = i32(s.flight.pose.p.x);
        return copy;
    }
    void move_launched(i32 object, const Flight& f) override {
        CHECK(id_ == 0 ? flying_things_.count(object) : copies.count(object));
        CHECK_EQ(thing_of(object), i32(f.pose.p.x));  // it is this one that has moved
        CHECK_MSG(object != in_hand_, "machine %d: somebody pulls at what is in my hand", id_);
        moves++;
    }
    bool flight_of(i32 object, Flight& out) override {
        out = {{{float(thing_of(object)), 1, 0}, {}}, {1, 0, 0}, {}};
        return id_ == 0 ? flying_things_.count(object) != 0 : copies.count(object) != 0;
    }
    void remove_launched(i32 copy) override {
        CHECK_EQ(copies.erase(copy), size_t(1));
        if (in_hand_ == copy) in_hand_ = 0;
    }
    bool holds_launched(i32 object) override { return in_hand_ == object; }
    void let_go_of_launched(i32 object) override {
        if (in_hand_ == object) in_hand_ = 0, taken_away++;
    }
    void free_launched(i32 object) override { CHECK(id_ == 0 ? flying_things_.count(object) : copies.count(object)); }
    void noise(Vec3, rep::PeerId, bool, bool) override { noises++; }
    void explosion_coming(rep::EntityId) override {}
    rep::PeerId last_in_hand(rep::EntityId) override { return rep::kNoPeer; }
    bool explode(const Blast& b, const Culprit& who, rep::PeerId) override {
        CHECK(game::Applying::foreign());
        CHECK(Scope::current() == Tag::Shared);
        const u32 n = u32(b.pose.p.x);
        const auto [from, since] = world_.exploded_at[n];
        CHECK_MSG(playback(from) >= since - 1e-3 || playback(from) == 0 || world_.now() - since >= 0.69, "explosion %u is shown %.3f s too early", n,
                  since - playback(from));
        // The prefab is not always loaded at once.
        if (dice(n, u64(id_), 5) % 3 == 0 && ++explosion_tries_[n] < 20) return false;
        world_.account.apply(blast_key(n) + at(id_), id_);
        CHECK(who.player == (b.launch != 0 ? rep::kNoPeer : from));
        fragments_.insert(fragments_.end(), 6, b.by);
        return true;
    }
    void crush(const Capsule&, rep::PeerId) override { capsules++; }
    void painted(rep::EntityId, std::span<const puppet::Mark>) override {}
    void painted(rep::PeerId, std::span<const puppet::Mark>) override {}

    void spare_me(float) override {}
    void really_hit(Vec3 told, Part part, Vec3 at) override {
        told_.push_back({told, part, at});
        if (told_.size() > 1000) told_.pop_front();
    }
    Harm hit_me(Box box, const PlayerHit::Bullets& b, const Culprit& who) override {
        CHECK(world_.alive(id_));
        CHECK(!spares(who.player, id_));
        CHECK(!b.contacts.empty());
        CHECK_EQ(int(b.gun), 100 + int(who.player));
        for (const Contact& c : b.contacts) {
            const Really& r = really(c.at);
            CHECK(box == box_of(r));
            arrived(c, {Thing::Player, id_, int(r.part)}, r.at);
        }
        return {100, 99, false};
    }
    Harm strike_me(Box box, const PlayerHit::Blow& b, const Culprit& who, std::span<const puppet::Mark>) override {
        CHECK(world_.alive(id_));
        CHECK(!spares(who.player, id_));
        // What an enemy's club touches can also be the box alone.
        if (who.enemy == rep::kNoEntity) CHECK(box == box_of(really(b.at)) && really(b.at).part == b.part);
        if (who.enemy != rep::kNoEntity) world_.account.apply(swing_key(last_blade_, id_), id_);
        else world_.account.apply(blow_key(who.player, is_hand(b.part) ? b.amount * 2 : b.amount, id_), id_);
        return {1, 1, false};
    }
    void mark_me(std::span<const puppet::Mark>) override {}
    void strain_me(int, float, float) override {}

    bool enemy_here(rep::EntityId enemy) override { return enemy == world_.enemy(int(enemy % 100)); }
    bool link_here(rep::EntityId, int) override { return true; }
    bool resist(rep::EntityId, const Culprit&, puppet::Hit&) override { return true; }
    void call(rep::EntityId enemy, const Culprit& who, const puppet::Hit& h) override {
        CHECK_EQ(id_, 0);
        CHECK(game::Applying::foreign());
        if (h.leaf != puppet::Leaf::TookDamage) return;
        const u32 serial = u32(h.mustard * 64) / 4;
        const Place p{Thing::Enemy, int(enemy % 100), h.link};
        if (Due* d = world_.account.apply(key_of(serial, p), 0)) {
            CHECK_EQ(h.mustard, amount_of(serial, h.link));
            CHECK_EQ(h.integrity, h.mustard * 2);
            CHECK(same_bits(h.at, d->contact.at));
        }
        expect("credit " + key_of(serial, p), who.player);
        core.damage_by(who.player, enemy, h.amount);
    }
    void paint(rep::EntityId, const puppet::Mark&) override {}
    void hit_weapon(rep::EntityId, int, float) override {}
    void push(rep::EntityId, int, Vec3, Vec3) override {}
    bool piece_pose(rep::EntityId drone, int piece, Pose& out) override {
        out = frame_of({Thing::Drone, int(drone - kDrones), piece});
        return true;
    }
    void hit_drone(rep::EntityId drone, const DroneHit& h, const Culprit& who) override {
        CHECK_EQ(id_, 0);
        CHECK_EQ(int(h.gun), 100 + int(who.player));
        for (const Contact& c : h.contacts) {
            const Place p{Thing::Drone, int(drone - kDrones), h.piece};
            arrived(c, p, inverse(frame_of(p)).point(c.at));
        }
    }
    void credit_damage(rep::EntityId enemy, float amount, bool) override {
        CHECK(game::Applying::active() && !game::Applying::foreign());
        const u32 n = u32(amount * 64);
        world_.account.apply("credit " + key_of(n / 4, {Thing::Enemy, int(enemy % 100), int(n % 4)}), id_);
        credits++;
    }

    bool blade(rep::EntityId weapon, Item, Stick& out) override {
        last_blade_ = weapon;
        const Pose torso = frame_of({Thing::Player, id_, puppet::kTorso});
        // Through him or past him.
        const float side = swing_touches(weapon, id_) ? 0.0f : 5.0f;
        const float x = side + 0.3f * std::sin(float(std::fmod(world_.now(), 1.0)) * 40);
        out = {torso.point({x, 0, -0.1f}), torso.point({x, 0, 0.2f}), 0.1f};
        return true;
    }
    void blade_sound(rep::EntityId, Item) override {}

    int id() const { return id_; }

private:
    struct Flying {
        u64 id;
        Vec3 velocity;
        Tag tag;
        rep::PeerId by;  // the player behind it
        int frame;  // in which it arrives
        std::vector<Place> path;
    };

    World& world_;
    int id_;

public:
    Core core;
    bool in_session = true;
    int visit = 0;  // raised with every scene: nothing of the old one lives any more
    size_t sent_bytes = 0;
    std::map<rep::EventKind, int> messages;
    std::set<i32> copies;  // of what enemies have thrown
    int noises = 0, capsules = 0, failed_updates = 0, credits = 0, moves = 0, taken_away = 0;

private:
    static std::string key_of(u32 serial, const Place& p) { return testing::format("bullet %u on thing %d.%d.%d", serial, int(p.thing), p.index, p.piece); }
    static std::string at(int machine) { return testing::format(" at %d", machine); }
    static std::string blast_key(u32 n) { return testing::format("explosion %u", n); }
    static std::string blow_key(int from, float amount, int victim) { return testing::format("blow of %d with %.6f on %d", from, amount, victim); }
    static std::string swing_key(rep::EntityId weapon, int victim) { return testing::format("swing %u on %d", weapon, victim); }
    static std::string shot_key(int from, u32 number) { return testing::format("%d/%u", from, number); }
    static bool swing_touches(rep::EntityId weapon, int machine) { return dice(weapon, u64(machine), 9) % 2 == 0; }

    Shot start_of(rep::EntityId enemy) const {
        Shot s;
        s.enemy = enemy;
        s.gun = Item(100 + id_);
        s.ammo = enemy != rep::kNoEntity ? kNoItem : Item(200 + id_);
        s.muzzle = {float(id_), 1, 2};
        return s;
    }
    /// Somebody who is just loading another scene, or is not here at all, misses it.
    Due& expect(const std::string& key, int machine) {
        Due& d = world_.account.expect(key, machine, id_);
        d.may_be_lost = machine != id_ && !(world_.net->present(rep::PeerId(id_)) && world_.net->present(rep::PeerId(machine)));
        return d;
    }
    /// He can be dead already without the others knowing.
    Due& expect_on_body(const std::string& key, int player) {
        Due& d = expect(key, player);
        d.on_body = true;
        if (!world_.alive(player)) d.may_be_lost = true;
        return d;
    }
    /// By another player. He can have fired it before the switch was turned, or not have heard of it yet.
    Due& expect_friendly(const std::string& key, int player) {
        Due& d = expect_on_body(key, player);
        d.friendly = true;
        if (!world_.friendly_known()) d.may_be_lost = true;
        return d;
    }
    /// The rule, as it stands in COOP-RULES.md: what a player does hurts no other one.
    bool spares(rep::PeerId by, int victim) const { return !world_.friendly[size_t(id_)] && by != rep::kNoPeer && int(by) != victim; }
    void everybody_sees(const std::string& key) {
        for (const auto& m : world_.machines) expect(key + at(m->id_), m->id_);
    }

    void fail_sometimes() {
        if (world_.failures && dice(world_.serial, u64(++calls_), u64(id_)) % 20 == 0) throw std::runtime_error("the game has thrown");
    }

    /// How a player stands, as this machine sees him: everywhere almost the same, and he bends his knees at this moment.
    puppet::Stance stance_of(int player) const {
        const u64 d = dice(u64(player), 71);
        puppet::Stance s;
        s.feet = float(d >> 8 & 3);
        s.yaw = float(d >> 24 & 7) + 0.05f * float(id_);
        s.eyes = {{float(d % 100) - 50, s.feet + 0.7f + 0.25f * float(player) + (player == id_ ? 0 : 0.1f * float(1 + id_)), float(d >> 16 & 63)}, axis_angle({0, 1, 0}, s.yaw)};
        s.eyes.p += Vec3{0.02f, 0, 0.03f} * float(id_);
        return s;
    }
    /// Where a thing stands on this machine: everywhere almost the same.
    Pose frame_of(const Place& p) const {
        if (p.thing == Thing::Player) {
            const puppet::Stance s = stance_of(p.index);
            return is_hand(Part(p.piece)) ? Pose{s.eyes.point({p.piece == int(Part::LeftHand) ? -0.6f : 0.6f, -0.2f, 0.2f}), {}} : puppet::body_links(s)[size_t(p.piece)];
        }
        const u64 d = dice(u64(p.collider()));
        const Vec3 at{float(d % 100) - 50, float(d >> 8 & 3), float(d >> 16 & 63)};
        const float turn = float(d >> 24 & 7) + 0.05f * float(id_);
        const Vec3 off = Vec3{0.02f, 0, 0.03f} * float(id_);
        return {at + off, axis_angle(normalized(Vec3{1, 2, float(d >> 32 & 3)}), turn)};
    }

    /// What the core has said last about a hit of which the game was told there.
    struct Really {
        Vec3 told;
        Part part;
        Vec3 at;
    };
    Box box_of(const Really& r) const {
        const puppet::Links links = my_links();
        return box_for(r.part, is_hand(r.part) ? r.at : links[size_t(r.part)].point(r.at), links);
    }
    const Really& really(Vec3 told) {
        for (auto r = told_.rbegin(); r != told_.rend(); ++r)
            if (r->told == told) return *r;
        throw std::runtime_error("nobody has said where that hit was");
    }

    u64 spawn(Vec3 v, rep::PeerId by = rep::kNoPeer) {
        const u64 id = u64(++projectiles_) << 32 | u32(id_ + 1);
        core.projectile_made(id, v);
        const Tag tag = Scope::current();
        if (tag == Tag::Own) by = rep::PeerId(id_);
        const u32 serial = serial_of(v);
        int variant = 0;
        if (tag == Tag::Shared) variant = id_ + 1;
        if (tag == Tag::Ghost && dice(serial, u64(id_), 3) % 3 == 0) variant = id_ + 1;
        flying_.push_back({id, v, tag, by, frame_ + 1 + int(dice(serial, 4) % 12), path_of(world_, serial, variant)});
        return id;
    }

    puppet::Hit blow(puppet::Blow b, puppet::Leaf leaf, int link, u32 stroke, FakeWeapon* w, float strength) {
        puppet::Hit h;
        h.blow = b;
        h.leaf = leaf;
        h.link = link;
        h.stroke = stroke;
        h.strength = strength;
        h.weapon = reinterpret_cast<::game::Component*>(w);
        h.at = {0.05f, 0.1f, 0.05f};
        h.normal = {0, 0, 1};
        h.direction = {3, 0, 1};
        return h;
    }

    /// The contact as this machine sees it, and what the game makes of it if the core lets it.
    void meet(const Flying& f, const Place& p, int order) {
        const u32 serial = serial_of(f.velocity);
        if (!in_session) {
            // He plays alone, and whatever flies is his business alone. Only the pictures of the others stay pictures.
            CHECK_EQ(core.judge(f.id, p.collider(), {}).keep, f.tag != Tag::Ghost || p.thing == Thing::Scenery);
            return;
        }
        Contact c;
        c.depth = u8(order);
        c.type = dice(serial, 8) % 5 == 0 ? Contact::Type::Ricochet : Contact::Type::Enter;
        c.velocity = c.after_shell = f.velocity;
        c.mass = c.mass_after_shell = c.mass_after = 0.004f;
        c.after = p.thing == Thing::Player && is_hand(Part(p.piece)) ? f.velocity * 0.6f : Vec3{};
        Contact local = c;
        local.at = {0.05f, 0.05f, 0.1f * float(serial % 10) / 10};
        local.normal = normalized(Vec3{1, 0, float(serial % 7)});
        const Pose frame = frame_of(p);
        c.at = frame.point(local.at);
        c.normal = frame.q * local.normal;

        // Who has to do something about it, whatever the core says. A loose thing can change hands while the bullet of an
        // enemy is in the air; then it is pushed by both, each at his time.
        std::string key = key_of(serial, p);
        if (p.thing == Thing::Loose && f.tag == Tag::Shared) key += at(id_);
        const bool spared = p.thing == Thing::Player && spares(f.by, p.index), on_me = p.thing == Thing::Player && p.index == id_;
        world_.spared += spared && f.tag != Tag::Ghost;
        if (f.tag != Tag::Ghost && !spared) {
            const bool own = f.tag == Tag::Own;
            int decides = -1;
            switch (p.thing) {
                case Thing::Scenery: case Thing::Friend: break;
                case Thing::Level: decides = own ? id_ : 0; break;
                case Thing::Loose: decides = own ? id_ : world_.loose_owner[size_t(p.index)]; break;
                case Thing::Player:
                    if (p.index == id_ ? world_.alive(id_) : can_be_hit(rep::PeerId(p.index))) decides = p.index;
                    break;
                case Thing::Enemy: case Thing::Drone: decides = 0; break;
            }
            if (decides >= 0 && (own || decides == id_)) {
                Due& d = p.thing != Thing::Player ? expect(key, decides) : own && decides != id_ ? expect_friendly(key, decides) : expect_on_body(key, decides);
                d.contact = local;
                // This machine has not heard of the enemy yet.
                if (p.thing == Thing::Enemy && !world_.net->knows(rep::PeerId(id_), world_.enemy(p.index))) d.may_be_lost = true;
            }
        }

        // It moves on before and after, and comes out again: none of that is a hit.
        Contact way = c;
        way.type = Contact::Type::Move;
        CHECK(core.judge(f.id, 0, way).keep);
        const Core::Verdict v = core.judge(f.id, p.collider(), c);
        CHECK_EQ(v.keep || v.show, !(on_me && (f.tag == Tag::Ghost || spared)));
        CHECK_EQ(v.harmless, spared);
        way.type = Contact::Type::Exit;
        CHECK_EQ(core.judge(f.id, p.collider(), way).keep, v.keep);
        CHECK(!core.judge(f.id, p.collider(), way).show);
        CHECK_EQ(v.told.has_value(), on_me && v.keep);
        if (v.told) {  // the place goes with it, whatever the game is told
            const Really& r = really(v.told->at);
            CHECK(v.told->box == box_of(r));
            CHECK(int(r.part) == p.piece && distance(r.at, local.at) < 1e-3f);
        }
        if (v.keep) game_acts(serial, p, local, key);
    }

    void game_acts(u32 serial, const Place& p, const Contact& local, const std::string& key) {
        switch (p.thing) {
            case Thing::Scenery: case Thing::Friend: return;
            case Thing::Level: world_.account.apply(key, id_); return;  // breaks here; the world feature passes it on
            case Thing::Loose:
                if (world_.loose_owner[size_t(p.index)] == id_) world_.account.apply(key, id_);
                return;  // on rails: nothing moves
            case Thing::Player:
                if (p.index == id_ && world_.alive(id_)) world_.account.apply(key, id_);
                return;  // the shapes of others have no function of the game behind them
            case Thing::Drone: world_.account.apply(key, id_); return;
            case Thing::Enemy: break;
        }
        if (id_ == 0) {
            world_.account.apply(key, 0);
            return;
        }
        // A picture: the hit code runs and its leaves are written down.
        auto& hits = struck_enemies_[world_.enemy(p.index)];
        puppet::Hit h = blow(puppet::Blow::Bullet, puppet::Leaf::DamageIntegrity, p.piece, ++strokes_, nullptr, 0);
        h.at = local.at;
        h.normal = local.normal;
        const float amount = amount_of(serial, p.piece);
        h.amount = amount * 2;
        hits.push_back(h);
        h.leaf = puppet::Leaf::DepleteMustard;
        h.amount = amount;
        hits.push_back(h);
        h.leaf = puppet::Leaf::TookDamage;
        h.mustard = amount;
        h.integrity = amount * 2;
        hits.push_back(h);
        h = {};
        h.leaf = puppet::Leaf::Paint;
        h.stroke = strokes_;
        h.link = p.piece;
        h.mark.link = u8(p.piece);
        h.mark.at = local.at;
        h.mark.radius = 0.05f;
        h.mark.damage = 1;
        hits.push_back(h);
    }

    /// A contact has come over the network: it is the one that was found, to the bit. `at`: in the space of the thing.
    void arrived(const Contact& c, const Place& p, Vec3 at) {
        const u32 serial = serial_of(c.velocity);
        Due* d = world_.account.apply(key_of(serial, p), id_);
        if (!d) return;
        const Contact& was = d->contact;
        CHECK(c.type == was.type && c.depth == was.depth);
        CHECK(same_bits(c.velocity, was.velocity) && same_bits(c.after_shell, was.after_shell) && same_bits(c.after, was.after));
        CHECK(same_bits(c.mass, was.mass) && same_bits(c.mass_after_shell, was.mass_after_shell) && same_bits(c.mass_after, was.mass_after));
        CHECK_MSG(distance(at, was.at) < 1e-3f, "%f m off", distance(at, was.at));
        CHECK(length(inverse(frame_of(p).q) * c.normal - was.normal) < 1e-3f);
    }

    std::deque<Really> told_;  // the last ones
    std::vector<Flying> flying_;
    std::map<rep::EntityId, std::vector<puppet::Hit>> struck_enemies_;
    std::array<std::vector<puppet::Hit>, rep::kMaxPeers> struck_players_;
    std::deque<FakeWeapon> weapons_;
    std::map<std::string, int> shown_;
    std::map<u32, int> explosion_tries_;
    std::set<i32> flying_things_;  // the host's
    std::map<i32, i32> copy_of_;
    i32 thing_of(i32 here) { return id_ == 0 ? here : copy_of_[here]; }
    i32 in_hand_ = 0;  // one of those
    double gripped_at_ = 0;
    rep::EntityId last_blade_ = 0;
    int frame_ = 0;
    std::vector<rep::PeerId> fragments_;  // that come out of explosions with the next frame, by whose they are
    i32 last_copy_ = 0;
    u32 projectiles_ = 0, strokes_ = 0;
    u64 calls_ = 0;
};

inline std::vector<Place> path_of(const World& w, u32 serial, int variant) {
    const u64 d = dice(serial, u64(variant), 1);
    const int which = int(d % 100), n = int(d >> 8 & 0xFFFF);
    const int players = int(w.machines.size());
    if (which < 35) {
        const int p = n % players;
        const int kind = int(d >> 32) & 7;
        if (kind < 5) return {{Thing::Player, p, kind & 3}};  // a link
        return {{Thing::Player, p, int(kind == 5 ? Part::LeftHand : Part::RightHand)}, {Thing::Player, p, puppet::kTorso}};  // through the hand into the chest
    }
    if (which < 60) {
        const int e = n % w.numbers.enemies, link = int(d >> 32) & 3;
        std::vector<Place> path{{Thing::Enemy, e, link}};
        if (link > 0 && (d >> 40 & 1)) path.push_back({Thing::Enemy, e, link - 1});
        return path;
    }
    if (which < 70) return {{Thing::Drone, n % w.numbers.drones, int(d >> 32) & 3}};
    if (which < 80) return {{Thing::Loose, n % w.numbers.loose, 0}};
    if (which < 90) return {{Thing::Level, n % w.numbers.doors, 0}, {Thing::Scenery, n % 7, 0}};
    return {{Thing::Scenery, n % 7, 0}};
}

}  // namespace coop::combat
