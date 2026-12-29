#include "game/enemies/host.hpp"

#include <algorithm>
#include <limits>
#include <utility>

#include "base/mutation.hpp"
#include "game/enemies/people.hpp"
#include "game/schema.hpp"

namespace coop::enemies {

using namespace game;
using puppet::kLinks;
using rep::EntityId;
using rep::kNoEntity;
using rep::kNoPeer;
using rep::PeerId;

namespace {

constexpr int kTicksPerShare = 9;        // the paces are shared out four times a second
constexpr double kMovedLately = 1;       // seconds
constexpr double kStirred = 2;           // seconds after a hit in which he counts as busy
constexpr double kLed = 1;               // and after the last word of a hand that holds a blade in him
constexpr u64 kWaitForItem = 12;         // ticks until a piece of clothes that has come off counts as destroyed
constexpr u8 kSomeForce = 8;             // of a burst that no hook has reported
constexpr double kJustNow = 2, kLongAgo = 10;  // seconds: what is younger the others show with a bang (Client), and what is older without
constexpr float kStealReach = 3;         // metres from the eyes to any link: an arm, and he walks on meanwhile
constexpr double kHandSilent = 0.3;      // seconds without a word from a hand that holds a body: it does not any more
constexpr double kTearsAgain = 1;        // seconds between two joints that tear, as in SosigBody.BodyPhysics
constexpr float kNobodyNear = 1000;

bool finite(const puppet::Links& links, u8 there) {
    for (int i = 0; i < kLinks; i++)
        if ((there >> i & 1) && !coop::finite(links[size_t(i)])) return false;
    return true;
}

/// What SosigBody.ExplodeLink paints.
puppet::Mark stump_wound(int link) {
    puppet::Mark m;
    m.link = u8(link);
    m.radius = 0.28f;
    m.damage = 15;
    m.deform = 5;
    return m;
}

Bytes pack_wounds(std::vector<u8>& buffer, puppet::MarkList& marks) {
    buffer.clear();
    Writer w(buffer);
    marks.write(w);
    return w.bytes();
}

}  // namespace

// ---- records

struct Host::Common {
    Thing thing = nullptr;
    EntityId id = kNoEntity;
    bool stirred = false;  // something was noted: look at once
    bool ended = false, stays = false;  // the entity stays when he has gone: whoever comes later has to know it
    double retry_at = 0, pause = 1;  // after an error

    Mover mover;
    u32 phase = 0;
    bool at_once = false;  // the next sample does not wait for its turn
    double sampled_at = 0, moved_at = 0;

    bool due(u64 tick) const { return at_once || (tick + phase) % u64(ticks(mover.pace)) == 0; }
};

struct Host::Enemy : Common {
    std::unique_ptr<RealEnemy> real;
    EnemyInfo info;

    // What the registry says, and which of it is new.
    Look look;
    Life life;
    Mood mood = Mood::None;
    Wound wound;
    puppet::MarkList marks{puppet::MarkList::kEnemies};
    Posture sent;
    bool new_look = false, new_life = false, new_mood = false, new_wound = false;
    double marks_due = 0;

    // Noted by hooks since the last look.
    struct Notes {
        bool died = false;
        PeerId killer = kNoPeer;
        u8 burst = 0;
        std::array<u8, kLinks> force{};
        bool bleeds = false;
        Wound place;
        float healed = 0;
    } notes;

    std::vector<Belonging> has;
    struct Off {
        bool seen = false, given = false;
        u64 since = 0;
    };
    std::array<Off, kMostClothes> off{};
    double busy_until = 0;
    bool led = false, ground = false;  // a person: he does not move by himself now; a grinder has him
    double torn = -kTearsAgain;  // when the hands of a guest have torn something off him
};

struct Host::Drone : Common {
    std::unique_ptr<RealDrone> real;
    DroneInfo info;
    DroneLife life;
    DronePose sent;
    bool new_life = false;
    bool destroyed = false;
    PeerId killer = kNoPeer;
    Pose end;
};

Host::Host(rep::Replicator& registry, HostGame& game) : registry_(registry), game_(game) {}
/// This game goes on when the session ends or the feature is switched off. Whom a guest still holds would hang in the air here.
Host::~Host() {
    if (!COOP_MUT("held_beyond_the_end")) let_go_if([](const Pull&) { return true; });
}

void Host::world_opened() {
    let_go_if([](const Pull&) { return true; });
    opened_ = {}, taken_out_of_ = {};
    enemies_.clear();
    drones_.clear();
    enemy_by_thing_.clear();
    drone_by_thing_.clear();
    enemy_by_id_.clear();
    drone_by_id_.clear();
    later_.clear();
    untold_.clear();
    missed_ = false;
    from_guns_.clear();
    eyes_ = {};
}

void Host::begin_again() {
    world_opened();
    for (rep::Kind kind : {kEnemy, kDrone}) registry_.each(kind, [this](rep::Entity& e) { registry_.despawn(e.id); });
}

void Host::tell_belongings_again() {
    if (COOP_MUT("host_tells_only_changes")) return;
    for (const auto& e : enemies_) e->has.clear();
}

// ---- frame

void Host::late(double now) {
    now_ = now;
    if (!registry_.in_world()) return;
    const bool tick = registry_.network_tick();
    if (tick) {
        tick_++;
        bool somebody = false;
        Vec3 at;
        for (PeerId p = 1; p < rep::kMaxPeers; p++) {
            somebody |= looks_on_[p] = game_.looks_on(p) && !COOP_MUT("who_watches_sees_it_where_he_died");
            eyes_[p] = !looks_on_[p] && game_.eyes(p, at) ? std::optional<Vec3>(at) : std::nullopt;
        }
        own_eyes_ = somebody && game_.own_eyes(at) ? std::optional<Vec3>(at) : std::nullopt;
    }

    const auto look_at_all = [&](auto& list, auto& by_thing, auto& by_id, const char* what) {
        for (auto& x : list) {
            if ((!tick && !x->stirred) || now < x->retry_at) continue;
            x->stirred = false;
            if (attempt(what, [&] { look(*x, now); })) {
                x->pause = 1;
            } else {
                x->retry_at = now + x->pause;
                x->pause = std::min(x->pause * 2, 8.0);
            }
            if (!x->ended) continue;
            by_thing.erase(x->thing);
            by_id.erase(x->id);
            if (!x->stays) registry_.despawn(x->id);  // here, so that he goes even if his last look has failed
        }
        std::erase_if(list, [](const auto& x) { return x->ended; });
    };
    look_at_all(enemies_, enemy_by_thing_, enemy_by_id_, "enemy");
    look_at_all(drones_, drone_by_thing_, drone_by_id_, "drone");

    if (!tick) return;
    if (!missed_) missed_ = attempt("who is gone", [&] { tell_of_the_missing(); });
    find_new(now);
    if (tick_ % kTicksPerShare == 1) share_out_paces(now);
}

void Host::find_new(double now) {
    const auto find = [&](const auto& known, auto add) {
        for (Thing t : things_) {
            if (known.contains(t) || untold_.contains(t)) continue;
            if (const auto wait = later_.find(t); wait != later_.end() && now < wait->second) continue;
            later_.erase(t);
            if (!attempt("new", [&] { add(t); }) || !(known.contains(t) || untold_.contains(t))) later_[t] = now + 1;
        }
    };
    things_.clear();
    game_.list_enemies(things_);
    const auto gone = [this](Thing t) { return std::ranges::find(things_, t) == things_.end(); };
    std::erase_if(untold_, gone);
    std::erase_if(from_guns_, [&](FromGun& g) {
        if (const Enemy* e = find_enemy(g.enemy)) return e->life.dead();
        return gone(g.enemy) && --g.waits < 0;
    });
    find(enemy_by_thing_, [this](Thing t) { add_enemy(t); });
    things_.clear();
    if (!game_.only_people()) game_.list_drones(things_);
    find(drone_by_thing_, [this](Thing t) { add_drone(t); });
}

/// Whoever comes here makes them all by himself, those too whom somebody has killed before anybody was told of them.
void Host::tell_of_the_missing() {
    std::vector<EnemyInfo> missing;
    game_.missing(missing);
    if (COOP_MUT("who_was_dead_before_is_alive")) return;
    Life life;
    life.body = Body::Dead;
    life.burst = kAllLinks;
    life.since = registry_.host_time();
    Posture nowhere;
    nowhere.there = 0;
    nowhere.pace = Pace::Own;
    for (const EnemyInfo& he : missing) {
        const rep::FieldValue state[] = {{enemy_state::kLook, pack(fields_[0], Look{})}, {enemy_state::kLife, pack(fields_[1], life)}};
        const rep::FieldValue stream[] = {{enemy_stream::kLinks, pack(fields_[2], nowhere)}};
        registry_.spawn(kEnemy, pack(bytes_, he), state, stream);
    }
}

namespace {
/// Limp, dazed or dead: everywhere he is where the host has him. By himself he only walks home, on every machine by the same way.
bool leads(const RealEnemy::Reading& r) { return r.body != Body::InControl || r.dazed; }
}  // namespace

void Host::add_enemy(Thing t) {
    auto e = std::make_unique<Enemy>();
    e->thing = t;
    e->real = game_.enemy(t);
    if (!e->real || !e->real->exists()) return;
    const RealEnemy::Who who = e->real->who();
    if (who == RealEnemy::Who::Nobody || (who == RealEnemy::Who::Enemy && game_.only_people() && !COOP_MUT("the_hub_tells_of_everybody"))) {
        untold_.insert(t);
        return;
    }
    e->info = e->real->info();
    e->info.person = who == RealEnemy::Who::Person;
    if (e->info.clothes.size() > size_t(kMostClothes)) e->info.clothes.resize(size_t(kMostClothes));
    e->phase = made_++;

    RealEnemy::Reading r;
    e->real->read(r);
    e->look.team = r.team;
    e->look.worn = r.worn;
    e->look.growths = r.growths;
    e->life.body = r.body;
    e->life.burst = r.burst;
    e->life.cut = r.cut;
    e->life.since = registry_.host_time();
    e->mood = r.mood;
    // Wounds from before the mod knew him are lost, but no stump is clean.
    for (int i = 0; i < kLinks; i++)
        if (r.burst >> i & 1) e->marks.add(stump_wound(i));
    e->sent.there = kAllLinks & ~r.burst;
    e->real->pose(e->sent.links);
    if (!finite(e->sent.links, e->sent.there)) return;
    e->mover.distance = nearest_player(middle(e->sent));
    e->mover.pace = wanted(e->mover.distance, false);
    e->led = leads(r);
    e->sent.pace = e->info.person && !e->led && !COOP_MUT("whoever_stands_is_taken_over_first") ? Pace::Own : e->mover.pace;

    const rep::FieldValue state[] = {{enemy_state::kLook, pack(fields_[0], e->look)},
                                     {enemy_state::kLife, pack(fields_[1], e->life)},
                                     {enemy_state::kMood, pack(fields_[2], e->mood)},
                                     {enemy_state::kMarks, pack_wounds(fields_[3], e->marks)}};
    const rep::FieldValue stream[] = {{enemy_stream::kLinks, pack(fields_[4], e->sent)}};
    e->id = registry_.spawn(kEnemy, pack(bytes_, e->info), std::span(state).first(e->marks.size() ? 4u : 3u), stream);
    if (e->id == kNoEntity) return;

    enemy_by_thing_[t] = enemy_by_id_[e->id] = e.get();
    enemies_.push_back(std::move(e));
    Enemy& known = *enemies_.back();
    // He can have lost something in his very first frame.
    for (size_t i = 0; i < known.info.clothes.size(); i++)
        if (!(known.look.worn >> i & 1))
            if (const Thing item = known.real->piece(int(i))) game_.let_go(item);
    if (!known.info.person) look_at_belongings(known);
}

void Host::add_drone(Thing t) {
    auto d = std::make_unique<Drone>();
    d->thing = t;
    d->real = game_.drone(t);
    if (!d->real || !d->real->exists()) return;
    d->info = d->real->info();
    d->phase = made_++;
    d->real->read(d->life);
    d->sent.pose = d->real->pose();
    if (!coop::finite(d->sent.pose)) return;
    d->mover.distance = nearest_player(d->sent.pose.p);
    d->sent.pace = d->mover.pace = Pace::Medium;

    const rep::FieldValue state[] = {{drone_state::kLife, pack(fields_[0], d->life)}};
    const rep::FieldValue stream[] = {{drone_stream::kPose, pack(fields_[1], d->sent)}};
    d->id = registry_.spawn(kDrone, pack(bytes_, d->info), state, stream);
    if (d->id == kNoEntity) return;

    drone_by_thing_[t] = drone_by_id_[d->id] = d.get();
    drones_.push_back(std::move(d));
}

/// To whom others look: also to our own player while somebody can stand beside him unseen.
float Host::nearest_player(Vec3 at) const {
    float nearest = own_eyes_ ? distance(*own_eyes_, at) : kNobodyNear;
    for (const auto& eyes : eyes_)
        if (eyes) nearest = std::min(nearest, distance(*eyes, at));
    return nearest;
}

void Host::share_out_paces(double now) {
    const auto share = [&](auto& list, auto where, auto busy, float budget) {
        movers_.clear();
        for (auto& x : list) {
            x->mover.distance = nearest_player(where(*x));
            x->mover.busy = busy(*x);
            // Who lies or stands still costs nothing and takes nothing away from the others.
            if (now - x->moved_at < kMovedLately) movers_.push_back(&x->mover);
            else x->mover.pace = wanted(x->mover.distance, x->mover.busy);
        }
        share_out(movers_, budget);
    };
    share(enemies_, [](const Enemy& e) { return middle(e.sent); },
          [now](const Enemy& e) {
              return e.mood == Mood::InCombat || e.life.body != Body::InControl || now < e.busy_until;
          },
          kEnemyBudget);
    share(drones_, [](const Drone& d) { return d.sent.pose.p; },
          [](const Drone& d) { return (d.life.is & DroneLife::kAggressive) != 0; }, kDroneBudget);
    for (auto& d : drones_)
        if (d->info.kind == DroneKind::Hauler && d->mover.pace == Pace::Fast) d->mover.pace = Pace::Medium;
}

// ---- one enemy

void Host::look(Enemy& e, double now) {
    if (!e.real->exists()) {
        finish(e);
        return;
    }
    RealEnemy::Reading r;
    e.real->read(r);
    look_at_life(e, r);
    look_at_clothes(e, r);
    look_at_bleeding(e, r);
    if (r.mood != e.mood) {
        e.mood = r.mood;
        e.new_mood = true;
    }
    if (e.notes.healed >= 1) {
        e.marks.clear();
        e.notes.healed = 0;
    }
    if (e.new_life) {
        // He begins to fall, or something flies off him: not a third of a second later.
        stirs(e, kStirred);
        e.at_once = true;
    }
    e.ground = r.ground;
    if (const bool led = leads(r); e.info.person && led != e.led) {
        e.led = led;
        e.at_once = true;
    }
    publish(e, now);

    if (!registry_.network_tick()) return;
    // What a person has in his hand comes out of the pocket of a player who talks with him.
    if (!e.info.person) look_at_belongings(e);
    if (e.due(tick_)) send_posture(e, now);
}

/// At once, and not when the paces are shared out the next time.
void Host::stirs(Enemy& e, double seconds_) {
    e.busy_until = std::max(e.busy_until, now_ + seconds_);
    e.mover.busy = true;
    e.mover.pace = std::min(e.mover.pace, wanted(e.mover.distance, true));
}

void Host::look_at_life(Enemy& e, const RealEnemy::Reading& r) {
    Life next = e.life;
    const u8 burst = u8(r.burst & ~e.life.burst);
    for (int i = 0; i < kLinks; i++)
        if (burst >> i & 1) next.force[size_t(i)] = e.notes.burst >> i & 1 ? e.notes.force[size_t(i)] : kSomeForce;
    next.burst |= r.burst;
    next.cut |= r.cut;
    next.body = e.life.dead() ? Body::Dead : r.body;
    if (next.dead() && !e.life.dead()) next.killer = e.notes.killer;
    if (next == e.life) return;
    next.since = registry_.host_time();
    e.life = next;
    e.new_life = true;
}

void Host::look_at_clothes(Enemy& e, const RealEnemy::Reading& r) {
    Look next = e.look;
    next.team = r.team;
    next.growths = r.growths;
    for (size_t i = 0; i < e.info.clothes.size(); i++) {
        const u32 bit = 1u << i;
        if (!(e.look.worn & bit) || (r.worn & bit)) continue;
        // The others keep it on him until they know which item it has become, so that it never vanishes in between.
        const Thing item = e.real->piece(int(i));
        Enemy::Off& off = e.off[i];
        if (!off.seen) {
            off.seen = true;
            off.since = tick_;
            if (item && !off.given) game_.let_go(item);
        }
        const EntityId id = item ? game_.entity_of(item) : kNoEntity;
        if (item && id == kNoEntity && tick_ - off.since < kWaitForItem) continue;
        next.worn &= ~bit;
        next.became[i] = id;
    }
    if (next == e.look) return;
    e.look = next;
    e.new_look = true;
}

void Host::look_at_bleeding(Enemy& e, const RealEnemy::Reading& r) {
    // The others let it run dry by the game's rule. They hear of a new wound, and when it goes another way.
    const double t = registry_.host_time();
    const float expected = bled(e.wound.rate, t - e.wound.since);
    const float rate = r.bleeding > 0.1f ? r.bleeding : 0;
    if (e.notes.bleeds && rate > 0) {
        e.wound = e.notes.place;
    } else if (std::fabs(rate - expected) <= (COOP_MUT("tells_every_drop") ? 0.0f : std::max(1.0f, rate * 0.25f))) {
        return;
    }
    e.notes.bleeds = false;
    e.wound.rate = rate;
    e.wound.since = t;
    e.new_wound = true;
}

void Host::publish(Enemy& e, double now) {
    std::array<rep::FieldValue, 5> values;
    size_t n = 0;
    const auto add = [&](rep::FieldId field, Bytes value) { values[n++] = {field, value}; };

    // Wounds in the same operation as the burst that follows them: they are painted while the link is still there.
    if (e.marks.changed() && (now >= e.marks_due || e.new_life)) {
        add(enemy_state::kMarks, pack_wounds(fields_[0], e.marks));
        // A long list is not sent for every single bullet: at most about 4 KB per second.
        e.marks_due = now + double(fields_[0].size()) / 4000;
    }
    if (e.new_look) add(enemy_state::kLook, pack(fields_[1], e.look));
    if (e.new_life) add(enemy_state::kLife, pack(fields_[2], e.life));
    if (e.new_wound) add(enemy_state::kWound, pack(fields_[3], e.wound));
    if (e.new_mood) add(enemy_state::kMood, pack(fields_[4], e.mood));
    if (n == 0) return;
    if (!registry_.set_state(e.id, std::span(values).first(n))) return;
    e.new_look = e.new_life = e.new_wound = e.new_mood = false;
    e.notes.burst = 0;
}

void Host::send_posture(Enemy& e, double now) {
    Posture p = e.sent;
    p.there = kAllLinks & ~e.life.burst;
    e.real->pose(p.links);
    e.at_once = false;
    if (!finite(p.links, p.there)) return;
    const bool own = e.info.person && !e.led && !COOP_MUT("he_is_told_while_he_stands"), was_own = e.sent.pace == Pace::Own;
    p.pace = own ? Pace::Own : e.mover.pace;
    if (own && was_own) {
        e.sent = p;  // nobody has to hear it; whose hand reaches him is asked by it
        return;
    }
    // Nobody comes from where he lay the last time, so nobody has to wait for the way from there.
    if (was_own ? !COOP_MUT("he_falls_a_moment_late") : jumped(e.sent, p, now - e.sampled_at)) p.cut = (p.cut + 1) & 3;
    e.sampled_at = now;
    if (!own && !differs(e.sent, p)) {
        if (COOP_MUT("host_compares_with_the_last_look")) e.sent = p;
        return;
    }
    e.moved_at = now;
    if (!registry_.set_stream(e.id, enemy_stream::kLinks, pack(bytes_, p), registry_.host_time())) return;
    // Compared is what the others have, not what was true: small steps add up otherwise.
    Posture theirs;
    if (!unpack(bytes_, theirs)) return;
    for (int i = 0; i < kLinks; i++)
        if (!(theirs.there >> i & 1)) theirs.links[size_t(i)] = p.links[size_t(i)];
    e.sent = theirs;
}

void Host::look_at_belongings(Enemy& e) {
    has_.clear();
    e.real->belongings(has_);
    const auto same_item = [](Thing item) { return [item](const Belonging& b) { return b.item == item; }; };
    for (const Belonging& b : e.has)
        if (std::ranges::none_of(has_, same_item(b.item))) game_.let_go(b.item);
    for (const Belonging& b : has_) {
        const auto old = std::ranges::find_if(e.has, same_item(b.item));
        if (old != e.has.end() && old->hand == b.hand &&
            (b.hand >= 0 || (old->link == b.link && distance_sq(old->at.p, b.at.p) < 4e-6f && angle_between(old->at.q, b.at.q) < 0.02f)))
            continue;
        if (b.hand >= 0) game_.held(b.item, e.id, b.hand);
        else game_.carried(b.item, e.id, b.link, b.at);
    }
    e.has.assign(has_.begin(), has_.end());
}

void Host::finish(Enemy& e) {
    e.ended = true;
    // What has happened to him in his last frame could only be noted.
    Life last = e.life;
    if (COOP_MUT("no_last_words")) e.notes = {};
    if (e.notes.died && !last.dead()) {
        last.body = Body::Dead;
        last.killer = e.notes.killer;
    }
    for (int i = 0; i < kLinks; i++)
        if ((e.notes.burst & ~last.burst) >> i & 1) last.force[size_t(i)] = e.notes.force[size_t(i)];
    last.burst |= e.notes.burst;
    // Every machine has made the people by itself. That one is gone for good they all have to know, and whoever comes later too.
    const bool for_good = e.info.person && !e.ground && !e.real->comes_back() && !COOP_MUT("who_comes_late_meets_him_alive");
    if (for_good) last.body = Body::Dead, last.burst = kAllLinks;
    if (last != e.life) {
        // Nothing has torn him to pieces here: the gun that removes enemies has taken him, or a pit. Then nobody else is to see and hear him burst either.
        const double now = registry_.host_time();
        const bool torn = e.notes.died || e.notes.burst || (e.life.dead() && now - e.life.since < kJustNow);
        last.since = torn || COOP_MUT("he_is_taken_away_with_a_bang") ? now : now - kLongAgo;
        e.life = last;
        e.new_life = true;
        publish(e, std::numeric_limits<double>::max());
    }
    e.stays = for_good && !e.new_life;
    for (const Belonging& b : e.has) game_.let_go(b.item);
    // What he wore is gone with him. What still exists had come off in his last frame.
    for (size_t i = 0; i < e.info.clothes.size(); i++)
        if ((e.look.worn >> i & 1) && !e.off[i].seen && !e.off[i].given)
            if (const Thing item = e.real->piece(int(i))) game_.let_go(item);
}

// ---- one drone

void Host::look(Drone& d, double now) {
    const bool here = d.real->exists();
    d.ended = !here || d.destroyed;
    if (here) {
        DroneLife next;
        d.real->read(next);
        next.is &= u8(~DroneLife::kDestroyed);
        if (next != d.life) {
            d.life = next;
            d.new_life = true;
        }
    }
    if (d.destroyed) {
        d.life.is |= DroneLife::kDestroyed;
        d.life.killer = d.killer;
        d.life.end = d.end;
        d.new_life = true;
    }
    publish(d);
    if (!d.ended && registry_.network_tick() && d.due(tick_)) send_pose(d, now);
}

void Host::publish(Drone& d) {
    if (d.new_life && registry_.set_state(d.id, drone_state::kLife, pack(bytes_, d.life))) d.new_life = false;
}

void Host::send_pose(Drone& d, double now) {
    DronePose p{d.real->pose(), d.sent.cut, d.mover.pace};
    if (!coop::finite(p.pose)) return;
    const float way = distance(p.pose.p, d.sent.pose.p);
    if (way > 1 && way > 40 * float(now - d.sampled_at)) p.cut = (p.cut + 1) & 3;
    d.sampled_at = now;
    if (way < 0.003f && angle_between(p.pose.q, d.sent.pose.q) < 0.5f * kDegToRad) return;
    d.moved_at = now;
    if (registry_.set_stream(d.id, drone_stream::kPose, pack(bytes_, p), registry_.host_time())) unpack(bytes_, d.sent);
}

// ---- hooks

Host::Enemy* Host::find_enemy(Thing t) const {
    const auto it = enemy_by_thing_.find(t);
    return it == enemy_by_thing_.end() ? nullptr : it->second;
}

void Host::wounded(Thing t, const puppet::Mark& mark) {
    Enemy* e = find_enemy(t);
    if (!e || !finite(mark.at) || !finite(mark.to)) return;
    e->marks.add(mark);
}

void Host::healed(Thing t, float share) {
    if (Enemy* e = find_enemy(t); e && e->marks.size() > 0) e->notes.healed += share;
}

void Host::bleeds(Thing t, int link, Vec3 at, Vec3 direction) {
    Enemy* e = find_enemy(t);
    if (!e || !finite(at) || link < 0 || link >= kLinks) return;
    e->notes.bleeds = true;
    e->notes.place.link = u8(link);
    e->notes.place.at = at;
    e->notes.place.direction = normalized(direction);
}

void Host::burst(Thing t, int link, float force) {
    Enemy* e = find_enemy(t);
    if (!e || link < 0 || link >= kLinks) return;
    e->notes.burst |= u8(1u << link);
    e->notes.force[size_t(link)] = u8(clamp01(force) * 15 + 0.5f);
    e->stirred = true;
}

void Host::died(Thing t, PeerId killer) {
    Enemy* e = find_enemy(t);
    if (!e || e->notes.died) return;
    e->notes.died = true;
    e->notes.killer = killer;
    e->stirred = true;
}

void Host::destroyed(Thing t, PeerId killer, const Pose& where) {
    const auto it = drone_by_thing_.find(t);
    if (it == drone_by_thing_.end() || it->second->destroyed) return;
    Drone& d = *it->second;
    d.destroyed = true;
    d.killer = killer;
    d.end = coop::finite(where) ? where : d.sent.pose;
    d.stirred = true;
}

// ---- registry

void Host::event(rep::Entity* about, rep::EventKind kind, Bytes bytes, PeerId from, double time) {
    if (kind == kSteal) steal(about, bytes, from);
    else if (kind == kGrowthHit) growth_hit(about, bytes);
    else if (kind == kBodyPull) body_pull(about, bytes, from, time);
    else if (kind == kOrder) order(about, bytes);
}

void Host::steal(rep::Entity* about, Bytes bytes, PeerId from) {
    Steal wish;
    Enemy* e = about ? find_enemy(about->id) : nullptr;
    if (!e || !unpack(bytes, wish) || wish.piece >= e->info.clothes.size()) return;
    // Two hands at the same piece: the first request finds it on him, the second does not.
    if (e->off[wish.piece].given || !(e->look.worn >> wish.piece & 1)) return;
    if (from < rep::kMaxPeers && eyes_[from]) {
        float nearest = kNobodyNear;  // of all links: his head can lie far from the rest of him
        for (int i = 0; i < kLinks; i++)
            if (e->sent.there >> i & 1) nearest = std::min(nearest, distance(*eyes_[from], e->sent.links[size_t(i)].p));
        if (nearest > kStealReach) return;
    }
    attempt("steal", [&] {
        if (!e->real->exists()) return;
        const Thing item = e->real->take_off(wish.piece, from);
        if (!item) return;
        e->off[wish.piece].given = true;
        game_.give(item, from, wish.hand);
    });
}

/// Loose messages can be lost and overtake each other: the newest one counts, none for a while means that he has let go, and what comes
/// after his letting go and was said before does not take hold again, or nothing could be thrown.
void Host::body_pull(rep::Entity* about, Bytes bytes, PeerId from, double time) {
    BodyPull now;
    if (!about || from >= rep::kMaxPeers || !unpack(bytes, now)) return;
    double& opened = opened_[from][now.hand];
    if (time <= opened && !COOP_MUT("late_hands_hold_on")) return;
    const auto of_this_hand = [&](const Pull& p) { return p.who == from && p.hand.hand == now.hand; };
    const auto known = std::ranges::find_if(pulls_, of_this_hand);
    if (known != pulls_.end() && time < known->time) return;
    if (!now.closed) opened = time;
    // It has not seen yet that he is elsewhere, and says that it has him until then.
    EntityId& out = taken_out_of_[from][now.hand];
    if (!now.closed || out != about->id) out = kNoEntity;
    if (out != kNoEntity && !COOP_MUT("they_get_hold_of_him_again_at_once")) return;
    if (known != pulls_.end() && now.closed && known->enemy == about->id && known->hand.link == now.link) {
        const double since = time - known->time;
        known->speed = since > 0 ? (now.how.hand - known->hand.how.hand) * float(1 / since) : Vec3{};
        known->hand = now;
        known->time = time;
        known->heard = now_;
        return;
    }
    let_go_if(of_this_hand, true);
    Enemy* e = now.closed ? find_enemy(about->id) : nullptr;
    if (!e || (e->life.burst >> now.link & 1)) return;
    const bool told = e->sent.there >> now.link & 1;
    const Vec3 seen = e->sent.links[now.link].p;
    if (told && eyes_[from] && distance(*eyes_[from], seen) > kStealReach) return;
    attempt("take hold of a body", [&] {
        if (!e->real->exists()) return;
        // He has been taken away from where this hand sees him.
        if (Pose is; told && pose_of(about->id, now.link, is) && distance(is.p, seen) > kStealReach && !COOP_MUT("they_reach_where_he_was")) return;
        if (e->real->gripped(now.link, now.strong)) pulls_.push_back({from, about->id, now, time, now_, {}});
    });
}

template <class F>
void Host::let_go_if(F&& which, bool opened) {
    for (size_t i = 0; i < pulls_.size();) {
        if (!which(std::as_const(pulls_[i]))) {
            i++;
            continue;
        }
        const Pull gone = pulls_[i];
        pulls_.erase(pulls_.begin() + std::ptrdiff_t(i));
        let_go(gone, opened);
    }
}

void Host::let_go(const Pull& gone, bool opened) {
    const bool others = std::ranges::any_of(pulls_, [&](const Pull& p) { return p.enemy == gone.enemy && p.hand.link == gone.hand.link; });
    Enemy* e = find_enemy(gone.enemy);
    if (!e || (others && !COOP_MUT("one_lets_go_for_all"))) return;
    attempt("let go of a body", [&] {
        if (e->real->exists()) e->real->let_go(gone.hand.link, opened ? gone.hand.arm : 0);
    });
}

void Host::physics_step() {
    if (pulls_.empty()) return;
    let_go_if([&](const Pull& p) {
        const Enemy* e = find_enemy(p.enemy);
        return !e || (e->life.burst >> p.hand.link & 1) || (now_ - p.heard > kHandSilent && !COOP_MUT("the_absent_hold_on"));
    });
    // Everybody pulls with the force of his own hand, also the host's player, for whom the game does it: together they add up.
    let_go_if([&](const Pull& p) {
        Enemy* e = find_enemy(p.enemy);
        // There are more steps than words of him. If the place jumped from one to the next, the hand would seem to be faster than it is.
        puppet::Hold how = p.hand.how;
        if (!COOP_MUT("hands_move_in_steps")) how.hand = how.hand + p.speed * float(std::clamp(now_ - p.heard, 0.0, rep::kNetworkTick));
        return !attempt("pull at a body", [&] {
            if (e->real->exists()) e->real->pull(p.hand.link, how, p.hand.strong);
        });
    });
    for (const Pull& a : pulls_)
        for (const Pull& b : pulls_) {
            if (a.who != b.who || a.enemy != b.enemy || a.hand.link >= b.hand.link || !a.hand.strong || !b.hand.strong) continue;
            Enemy* e = find_enemy(a.enemy);
            if (now_ < e->torn + kTearsAgain || COOP_MUT("guests_tear_nobody") || (is_merchant(a.enemy) && !e->life.dead() && !COOP_MUT("guests_tear_merchants"))) continue;
            attempt("tear somebody apart", [&] {
                if (e->real->exists() && e->real->tear(a.hand.link, b.hand.link, a.who)) e->torn = now_;
            });
        }
}

void Host::growth_hit(rep::Entity* about, Bytes bytes) {
    GrowthHit hit;
    Enemy* e = about ? find_enemy(about->id) : nullptr;
    if (!e || !unpack(bytes, hit) || COOP_MUT("growth_hits_are_lost")) return;
    attempt("growth", [&] {
        if (e->real->exists()) e->real->break_growth(hit.point);
    });
}

void Host::order(rep::Entity* about, Bytes bytes) {
    Order wish;
    if (!unpack(bytes, wish)) return;
    Thing thing = nullptr;
    if (wish.what == Order::What::Remove) {
        if (!about) return;
        const Enemy* e = find_enemy(about->id);
        if (e && is_merchant(e->id) && !e->life.dead() && !COOP_MUT("a_guests_gun_takes_a_merchant_away")) return;
        if (e) thing = e->thing;
        else if (const Drone* d = find_drone(about->id)) thing = d->thing;
        if (!thing) return;
    } else if (wish.profile.empty() || !gun_may_make()) {
        return;
    }
    attempt("order", [&] {
        if (const Thing made = game_.carry_out(wish, thing)) made_by_gun(made);
    });
}

bool Host::gun_may_make() const { return from_guns_.size() < size_t(kMostFromGuns) || COOP_MUT("guns_without_limit"); }

void Host::peer_left(PeerId p) {
    let_go_if([p](const Pull& one) { return one.who == p; });
    if (p < rep::kMaxPeers) opened_[p] = {}, taken_out_of_[p] = {};
    // His number goes to somebody else some day, and that one has killed nobody.
    if (COOP_MUT("host_keeps_killer")) return;
    for (auto& e : enemies_) {
        if (e->notes.killer == p) e->notes.killer = kNoPeer;
        if (e->life.killer != p) continue;
        e->life.killer = kNoPeer;
        e->new_life = true;
        e->stirred = true;
    }
    for (auto& d : drones_)
        if (d->killer == p) d->killer = kNoPeer;
}

float Host::priority(const rep::Entity& entity, PeerId receiver) const {
    const std::optional<Vec3> eyes = receiver < rep::kMaxPeers ? eyes_[receiver] : std::nullopt;
    const bool looks_on = receiver < rep::kMaxPeers && looks_on_[receiver];
    const auto weight = [&](Vec3 at, bool busy) { return enemies::priority(eyes ? distance(*eyes, at) : looks_on ? nearest_player(at) : 30, busy); };
    if (const Enemy* e = find_enemy(entity.id)) return weight(middle(e->sent), e->mover.busy);
    if (const Drone* d = find_drone(entity.id)) return weight(d->sent.pose.p, d->mover.busy);
    return 1;
}

// ---- for others

Host::Enemy* Host::find_enemy(EntityId id) const {
    const auto it = enemy_by_id_.find(id);
    return it == enemy_by_id_.end() ? nullptr : it->second;
}

Host::Drone* Host::find_drone(EntityId id) const {
    const auto it = drone_by_id_.find(id);
    return it == drone_by_id_.end() ? nullptr : it->second;
}

EntityId Host::entity_of(Thing t) const {
    if (const Enemy* e = find_enemy(t)) return e->id;
    const auto it = drone_by_thing_.find(t);
    return it == drone_by_thing_.end() ? kNoEntity : it->second->id;
}

RealEnemy* Host::enemy(EntityId id) const {
    const Enemy* e = find_enemy(id);
    return e && e->real->exists() ? e->real.get() : nullptr;
}

RealDrone* Host::drone(EntityId id) const {
    const Drone* d = find_drone(id);
    return d && d->real->exists() ? d->real.get() : nullptr;
}

bool Host::is_merchant(EntityId id) const {
    const Enemy* e = find_enemy(id);
    return e && e->info.person && enemies::is_merchant(e->info.seed);
}

void Host::out_of_their_hands(EntityId id) {
    for (const Pull& p : pulls_)
        if (p.enemy == id) taken_out_of_[p.who][p.hand.hand] = id;
    let_go_if([id](const Pull& p) { return p.enemy == id; });
}

bool Host::pose_of(EntityId id, int link, Pose& out) const {
    if (const Enemy* e = find_enemy(id)) {
        if (link < 0 || link >= kLinks || (e->life.burst >> link & 1) || !e->real->exists()) return false;
        puppet::Links links = e->sent.links;
        e->real->pose(links);
        out = links[size_t(link)];
        return coop::finite(out);
    }
    if (const Drone* d = find_drone(id); d && d->real->exists()) {
        out = d->real->pose();
        return coop::finite(out);
    }
    return false;
}

bool Host::due(EntityId id) const {
    const Enemy* e = find_enemy(id);
    return !e || e->due(tick_);
}

double Host::interval(EntityId id) const {
    const Enemy* e = find_enemy(id);
    return e ? seconds(e->mover.pace) : rep::kNetworkTick;
}

void Host::led_by_a_blade(EntityId id) {
    if (Enemy* e = find_enemy(id); e && !COOP_MUT("who_is_led_is_told_seldom")) stirs(*e, kLed);
}

bool Host::let_player_take(Thing item, PeerId who) {
    for (auto& e : enemies_) {
        const auto it = std::ranges::find_if(e->has, [item](const Belonging& b) { return b.item == item; });
        if (it == e->has.end()) continue;
        bool done = false;
        attempt("hand over", [&] { done = e->real->exists() && e->real->hand_over(item, who); });
        // From here on it is the taker's: nobody says that the enemy has dropped it.
        if (done) e->has.erase(it);
        return done;
    }
    return false;
}

}  // namespace coop::enemies
