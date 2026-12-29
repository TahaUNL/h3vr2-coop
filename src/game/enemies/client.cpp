#include "game/enemies/client.hpp"

#include <algorithm>
#include <bit>

#include "base/mutation.hpp"
#include "game/schema.hpp"

namespace coop::enemies {

using namespace game;
using puppet::kLinks;
using rep::EntityId;
using rep::kNoEntity;

namespace {

constexpr double kFresh = 2;          // seconds in which something that has happened is still shown with a bang
constexpr int kMarksPerFrame = 10;
constexpr double kLongestGap = 1;     // seconds that a fallen piece stays on him while its item is not there yet
constexpr double kPatience = 1;       // seconds that a hand waits for the host's answer
constexpr double kHurryEvery = 0.5;
constexpr double kGetsUp = 1.25;      // seconds (SosigBody.BodyUpdate)
constexpr float kSlips = 1, kSlipsStanding = 0.3f;  // metres between my hand and the place by which it holds him (SosigBody.BodyUpdate)
constexpr double kOldPicture = 0.25;   // seconds that it has to be so: what is seen here is as old as the way to the host and back

/// He or it is seen no more, and gets another picture from the beginning.
constexpr auto forget_picture = [](auto& x) {
    x.picture.reset();
    x.started = x.visible = x.posed = x.at_rest = false;
    x.on = {};
};

/// Steps go forward only: this one cannot be made to look like him.
bool lacks_something(const EnemyPicture::Shows& is, const Look& look, const Life& life) {
    return (look.worn & ~is.worn) || (is.burst & ~life.burst) || (is.cut & ~life.cut & ~life.burst) || (is.body == Body::Dead && !life.dead());
}

}  // namespace

struct Client::Common {
    EntityId id = kNoEntity;
    bool started = false;  // the picture is complete and has caught up once
    bool visible = false;
    double retry_at = 0, pause = 1;  // after an error
};

struct Client::Enemy : Common {
    EnemyInfo info;
    Look look;
    Life life;
    Mood mood = Mood::None;
    Wound wound;
    puppet::MarkView marks;
    rep::Track<Posture, 8> track;

    std::unique_ptr<EnemyPicture> picture;
    // What the picture shows.
    struct On {
        u32 worn = 0;
        u64 growths = 0;
        u8 burst = 0, cut = 0;
        Body body = Body::InControl;
        Mood mood = Mood::None;
        double wound = 0;  // Wound::since
        std::array<std::optional<double>, kMostClothes> off_since{};
    } on;
    Posture posture;
    bool posed = false, at_rest = false;
    bool own_feet() const { return info.person && posture.pace == Pace::Own; }
};

struct Client::Drone : Common {
    DroneInfo info;
    DroneLife life;
    rep::Track<DronePose, 8> track;
    std::unique_ptr<DronePicture> picture;
    DroneLife on;
    Pose pose;
    bool posed = false, at_rest = false;
};

Client::Client(rep::Replicator& registry, ClientGame& game) : registry_(registry), game_(game) {}
Client::~Client() = default;

// ---- registry

void Client::world_opened() {
    const auto keep = [](auto& list, auto& old) {
        for (auto& x : list)
            if (x->picture) old.push_back({x->id, x->started, std::move(x->picture)});
    };
    keep(enemies_, old_enemies_);
    keep(ended_enemies_, old_enemies_);
    keep(drones_, old_drones_);
    keep(ended_drones_, old_drones_);
    enemies_.clear();
    ended_enemies_.clear();
    drones_.clear();
    ended_drones_.clear();
    enemy_by_id_.clear();
    drone_by_id_.clear();
    grips_ = {};
    // The last kills of the old world still count.
    if (COOP_MUT("forgets_last_kills")) deaths_.clear();
}

void Client::scene_leaving() {
    old_enemies_.clear();
    old_drones_.clear();
    ended_enemies_.clear();
    ended_drones_.clear();
    for (auto& e : enemies_) forget_picture(*e);
    for (auto& d : drones_) forget_picture(*d);
    grips_ = {};
}

void Client::spawned(const rep::Entity& entity) {
    if (entity.kind == kEnemy) {
        if (find_enemy(entity.id)) return;
        auto e = std::make_unique<Enemy>();
        e->id = entity.id;
        if (!unpack(entity.info(), e->info)) return;
        for (rep::FieldId f : {enemy_state::kLook, enemy_state::kLife, enemy_state::kMarks, enemy_state::kWound, enemy_state::kMood})
            read_state(*e, entity, f, true);
        enemy_by_id_[e->id] = e.get();
        enemies_.push_back(std::move(e));
        streamed(entity, enemy_stream::kLinks);
    } else if (entity.kind == kDrone) {
        if (find_drone(entity.id)) return;
        auto d = std::make_unique<Drone>();
        d->id = entity.id;
        if (!unpack(entity.info(), d->info)) return;
        read_state(*d, entity, true);
        drone_by_id_[d->id] = d.get();
        drones_.push_back(std::move(d));
        streamed(entity, drone_stream::kPose);
    }
}

void Client::despawned(const rep::Entity& entity) {
    // What was said about him last is read already. It is shown in the next update, then he goes.
    const auto end = [&](auto& list, auto& ended, auto& by_id) {
        const auto it = std::ranges::find_if(list, [&](const auto& x) { return x->id == entity.id; });
        if (it == list.end()) return;
        ended.push_back(std::move(*it));
        list.erase(it);
        by_id.erase(entity.id);
    };
    if (entity.kind == kEnemy) end(enemies_, ended_enemies_, enemy_by_id_);
    else if (entity.kind == kDrone) end(drones_, ended_drones_, drone_by_id_);
}

void Client::state_changed(const rep::Entity& entity, rep::FieldId field) {
    if (Enemy* e = find_enemy(entity.id)) read_state(*e, entity, field, false);
    else if (Drone* d = find_drone(entity.id)) read_state(*d, entity, false);
}

void Client::streamed(const rep::Entity& entity, rep::FieldId field) {
    if (Enemy* e = find_enemy(entity.id)) {
        Posture p;
        if (field != enemy_stream::kLinks || !unpack(entity.stream(field), p)) return;
        e->track.push(entity.stream_time(field), p, p.cut, seconds(p.pace));
        e->at_rest = false;
    } else if (Drone* d = find_drone(entity.id)) {
        DronePose p;
        if (field != drone_stream::kPose || !unpack(entity.stream(field), p)) return;
        d->track.push(entity.stream_time(field), p, p.cut, seconds(p.pace));
        d->at_rest = false;
    }
}

void Client::read_state(Enemy& e, const rep::Entity& entity, rep::FieldId field, bool first) {
    const Bytes value = entity.state(field);
    switch (field) {
        case enemy_state::kLook: unpack(value, e.look); break;
        case enemy_state::kLife: {
            const bool was_dead = e.life.dead() || first;
            if (!unpack(value, e.life)) break;
            // Not when he is found dead: then somebody has counted him before we came.
            if (e.life.dead() && (!was_dead || COOP_MUT("counts_found_corpses"))) deaths_.push_back({e.id, e.life.killer, e.info});
            e.at_rest = false;
            break;
        }
        case enemy_state::kMarks: e.marks.read(value); break;
        case enemy_state::kWound: unpack(value, e.wound); break;
        case enemy_state::kMood: unpack(value, e.mood); break;
        default: break;
    }
}

void Client::read_state(Drone& d, const rep::Entity& entity, bool first) {
    const bool was = d.life.destroyed() || first;
    if (unpack(entity.state(drone_state::kLife), d.life) && d.life.destroyed() && !was) deaths_.push_back({d.id, d.life.killer, d.info});
}

void Client::resynced() {
    // Whoever is not in the new registry has ended, without a word about how.
    const auto sort_out = [&](auto& list, auto& ended, auto& by_id) {
        for (auto& x : list) {
            if (registry_.find(x->id)) continue;
            by_id.erase(x->id);
            ended.push_back(std::move(x));
        }
        std::erase(list, nullptr);
    };
    sort_out(enemies_, ended_enemies_, enemy_by_id_);
    sort_out(drones_, ended_drones_, drone_by_id_);
    registry_.each(kEnemy, [&](rep::Entity& entity) {
        Enemy* e = find_enemy(entity.id);
        if (!e) return spawned(entity);
        for (rep::FieldId f : {enemy_state::kLook, enemy_state::kLife, enemy_state::kMarks, enemy_state::kWound, enemy_state::kMood})
            read_state(*e, entity, f, false);
        streamed(entity, enemy_stream::kLinks);
    });
    registry_.each(kDrone, [&](rep::Entity& entity) {
        Drone* d = find_drone(entity.id);
        if (!d) return spawned(entity);
        read_state(*d, entity, false);
        streamed(entity, drone_stream::kPose);
    });
}

// ---- frame

void Client::update(double now) {
    count_deaths();

    const auto look_at_all = [&](auto& list, const char* what) {
        for (auto& x : list) {
            if (now < x->retry_at) continue;
            if (attempt(what, [&] { look(*x, now, false); })) {
                x->pause = 1;
                continue;
            }
            // What is there may be half finished: away with it, and once more from the beginning.
            x->retry_at = now + x->pause;
            x->pause = std::min(x->pause * 2, 16.0);
            forget_picture(*x);
        }
    };
    look_at_all(enemies_, "enemy");
    look_at_all(drones_, "drone");
    for (auto& e : ended_enemies_)
        if (e->visible) attempt("end of an enemy", [&] { look(*e, now, true); });
    ended_enemies_.clear();
    for (auto& d : ended_drones_)
        if (d->started) attempt("end of a drone", [&] { look(*d, now, true); });
    ended_drones_.clear();

    look_at_hands(now);

    if (now < hurried_ + kHurryEvery) return;
    hurried_ = now;
    const Vec3 eyes = game_.my_eyes();
    for (auto& e : enemies_)
        if (e->picture && !e->started && !e->track.empty()) e->picture->hurry(-distance(eyes, middle(e->track.newest())) / 5);
    for (auto& d : drones_)
        if (d->picture && !d->started && !d->track.empty()) d->picture->hurry(-distance(eyes, d->track.newest().pose.p) / 5);
}

void Client::count_deaths() {
    // Before anything is taken away: whoever counts may want to look at him.
    for (const Death& death : deaths_) {
        const auto picture = [&](const auto& present, const auto& ended, const auto& old) {
            for (const auto* list : {&present, &ended})
                for (const auto& x : *list)
                    if (x->id == death.id) return x->started ? x->picture.get() : nullptr;
            const auto it = std::ranges::find_if(old, [&](const auto& x) { return x.id == death.id && x.started; });
            return it == old.end() ? nullptr : it->picture.get();
        };
        attempt("death", [&] {
            if (const auto* enemy = std::get_if<EnemyInfo>(&death.info))
                game_.died(death.id, *enemy, death.killer, picture(enemies_, ended_enemies_, old_enemies_));
            else if (const auto* drone = std::get_if<DroneInfo>(&death.info))
                game_.died(death.id, *drone, death.killer, picture(drones_, ended_drones_, old_drones_));
        });
    }
    deaths_.clear();
}

void Client::look(Enemy& e, double now, bool last) {
    if (e.picture && ((e.picture->taken_away() && !COOP_MUT("no_body_is_an_error")) || e.picture->lost())) {
        forget_picture(e);
        if (last) return;
    }
    if (!e.picture) {
        if (e.info.person && !may_take_him(e)) {
            // Another one stands in his place already, and this machine's game has made only that one. As long as the dead one lies there he is shown like an enemy.
            if (!e.life.dead() || COOP_MUT("the_dead_one_is_not_seen")) return;
            e.info.person = false;
        }
        e.picture = game_.picture(e.id, e.info, e.look.worn);
        if (!e.picture) {
            if (!e.info.person) e.retry_at = now + 1;
            return;
        }
        e.marks.repaint();
    }
    if (!e.picture->complete()) return;
    if (!e.started) {
        const EnemyPicture::Shows is = e.picture->shows();
        if (e.info.person && lacks_something(is, e.look, e.life) && !COOP_MUT("he_stays_as_he_was_hurt_alone")) {
            const bool another = e.picture->renew(), dead = is.body == Body::Dead && !e.life.dead();
            if (dead && !another) e.retry_at = now + 1;  // the next one is on his way, or he has died here before anybody was told of him
            if (dead || another) return forget_picture(e);
        }
        e.on.worn = is.worn, e.on.growths = is.growths, e.on.burst = is.burst, e.on.cut = is.cut;
        // One who lies there by himself gets up by himself, so he is told once more that he does not.
        e.on.body = is.body == Body::Dead ? is.body : Body::InControl;
    }
    e.started = true;
    if (e.track.empty()) return;  // nobody knows where he is

    EnemyPicture& p = *e.picture;
    Enemy::On& on = e.on;
    const bool loud = e.visible && (registry_.host_time() - e.life.since < kFresh || COOP_MUT("always_loud"));
    pose(e);

    for (u32 off = on.worn & ~e.look.worn; off; off &= off - 1) {
        const int i = std::countr_zero(off);
        const EntityId item = e.look.became[size_t(i)];
        std::optional<double>& since = on.off_since[size_t(i)];
        if (!since) since = now;
        // Until the item is there he keeps it on: nothing blinks.
        if (e.visible && !last && item != kNoEntity && now - *since < kLongestGap && registry_.find(item) && !game_.item_shown(item) &&
            !COOP_MUT("pieces_blink"))
            continue;
        p.take_off(i);
        on.worn &= ~(1u << i);
    }
    for (u64 off = on.growths & ~e.look.growths; off; off &= off - 1) p.lose_growth(std::countr_zero(off), e.visible);
    on.growths &= e.look.growths;

    // Paint first: a link that has burst takes no paint any more, and the wound around it is one of the marks.
    bool painted = false;
    for (int n = 0; !painted && (n < kMarksPerFrame || last); n++) {
        const puppet::MarkView::Work work = e.marks.next(now);
        if (work.what == puppet::MarkView::Work::Nothing) painted = true;
        else if (work.what == puppet::MarkView::Work::Wipe) p.wipe();
        else if (work.what == puppet::MarkView::Work::Paint) p.paint(*work.mark, work.fresh && e.visible);
    }
    if (painted || COOP_MUT("bursts_before_paint")) {
        for (int i = 0; i < kLinks; i++) {
            const u8 bit = u8(1u << i);
            if (e.life.burst & ~on.burst & bit) {
                p.burst(i, float(e.life.force[size_t(i)]) / 15, loud);
                if (!COOP_MUT("bursts_twice")) on.burst |= bit;
            } else if (e.life.cut & ~on.cut & bit) {
                p.cut(i, loud);
                on.cut |= bit;
            }
        }
        on.cut |= e.life.cut;
        if (e.life.body != on.body) {
            p.body(e.life.body, loud);
            on.body = e.life.body;
        }
        if (e.info.person && on.body == Body::InControl && e.posed && !e.own_feet() && registry_.playback(rep::kHost).time - e.life.since > kGetsUp &&
            !COOP_MUT("dazed_he_counts_as_lying"))
            p.stands();
    }
    if (e.wound.since != on.wound) {
        Wound now_left = e.wound;
        now_left.rate = bled(e.wound.rate, registry_.host_time() - e.wound.since);
        p.bleed(now_left);
        on.wound = e.wound.since;
    }
    if (e.mood != on.mood) {
        p.mood(e.mood);
        on.mood = e.mood;
    }
    if (!e.visible && painted) {
        p.show();
        e.visible = true;
    }
}

void Client::pose(Enemy& e) {
    if (e.at_rest) return;
    const rep::Playback now = registry_.playback(rep::kHost);
    Posture p = e.track.at(now);
    if (e.info.person && p.pace == Pace::Own && !COOP_MUT("he_stays_on_rails")) {
        if (!e.posed || !e.own_feet()) e.picture->own_feet();
        e.posture = p;
        e.posed = true;
        e.at_rest = e.track.settled(now);
        return;
    }
    // Poses and state come on different ways: a link that is no longer sent stays where it was until it bursts.
    for (int i = 0; i < kLinks; i++) {
        const u8 bit = u8(1u << i);
        if ((p.there & bit) || (e.on.burst & bit) || !e.posed) continue;
        p.links[size_t(i)] = e.posture.links[size_t(i)];
        p.there |= bit;
    }
    hang_missing(p);
    e.picture->pose(p.links, e.posed && p.cut != e.posture.cut);
    e.posture = p;
    e.posed = true;
    e.at_rest = e.track.settled(now) && e.on.burst == e.life.burst;
}

/// A dead quest giver lies there for a while beside the one who has come after him. The body that this machine has made last is for the last one.
bool Client::may_take_him(const Enemy& e) const {
    if (COOP_MUT("the_old_one_takes_the_new_body")) return true;
    return std::ranges::none_of(enemies_, [&](const auto& x) { return x && x->info.person && x->info.seed == e.info.seed && x->id > e.id; });
}

void Client::look(Drone& d, double now, bool last) {
    if (!d.picture) {
        d.picture = game_.picture(d.id, d.info);
        if (!d.picture) {
            d.retry_at = now + 1;
            return;
        }
    }
    if (!d.picture->complete()) return;
    d.started = true;
    if (last && d.life.destroyed()) {
        d.picture->destruct(d.life.end);
        return;
    }
    if (d.track.empty()) return;
    if (!d.at_rest) {
        const rep::Playback play = registry_.playback(rep::kHost);
        d.pose = d.track.at(play).pose;
        d.picture->pose(d.pose);
        d.posed = true;
        d.at_rest = d.track.settled(play);
    }
    if (d.life != d.on && !d.life.destroyed()) {
        d.picture->look(d.life, d.visible);
        d.on = d.life;
    }
    if (!d.visible) {
        d.picture->show();
        d.visible = true;
    }
}

// ---- clothes in my hands

void Client::look_at_hands(double now) {
    for (int hand = 0; hand < 2; hand++) {
        Grip& grip = grips_[size_t(hand)];
        EntityId enemy = kNoEntity;
        int piece = 0;
        if (!game_.in_hand(hand, enemy, piece)) {
            grip = {};
            continue;
        }
        const Enemy* e = find_enemy(enemy);
        if (grip.enemy != enemy || grip.piece != piece) {
            grip = {enemy, piece, now};
            u8 bytes[4];
            Writer w(bytes);
            write(w, Steal{u8(piece), u8(hand)});
            if (e) registry_.send_event(enemy, kSteal, w.bytes(), rep::Audience::host(), rep::Delivery::Ordered);
        }
        // It is mine: the item will take the place of the handle in a moment.
        const bool gone = !e || !(e->look.worn >> piece & 1);
        const rep::Entity* item = e && gone ? registry_.find(e->look.became[size_t(piece)]) : nullptr;
        const bool mine = item && item->owner == registry_.self();
        if (((gone && !mine) || now - grip.since > kPatience) && !COOP_MUT("hand_waits_forever")) game_.open_hand(hand);
    }
}

// ---- bodies in my hands

void Client::tell_hands(double now) {
    for (int hand = 0; hand < 2; hand++) {
        EntityId enemy = kNoEntity;
        auto& [told, near_at] = bodies_[size_t(hand)];
        BodyPull pull;
        pull.closed = game_.body_in_hand(hand, enemy, pull) && find_enemy(enemy) && !COOP_MUT("guests_hold_nobody");
        pull.hand = u8(hand);
        Pose there;
        const Enemy* e = pull.closed ? find_enemy(enemy) : nullptr;
        const float slips = e && e->life.body == Body::InControl ? kSlipsStanding : kSlips;
        if (!pull.closed || enemy != told || !pose_of(enemy, pull.link, there) || length(pull.how.way(there)) < slips) near_at = now;
        if (now - near_at > kOldPicture) {
            // He goes his way, is stuck, or I have walked away.
            game_.open_hand(hand);
            pull.closed = false;
        }
        const auto say = [&](EntityId about, rep::Delivery how) {
            u8 bytes[24];
            Writer w(bytes);
            write(w, pull);
            registry_.send_event(about, kBodyPull, w.bytes(), rep::Audience::host(), how);
        };
        if (pull.closed) say(enemy, rep::Delivery::Loose);
        else if (told != kNoEntity && find_enemy(told)) say(told, rep::Delivery::Ordered);
        told = pull.closed ? enemy : kNoEntity;
    }
}

// ---- for others

Client::Enemy* Client::find_enemy(EntityId id) const {
    const auto it = enemy_by_id_.find(id);
    return it == enemy_by_id_.end() ? nullptr : it->second;
}

Client::Drone* Client::find_drone(EntityId id) const {
    const auto it = drone_by_id_.find(id);
    return it == drone_by_id_.end() ? nullptr : it->second;
}

EnemyPicture* Client::enemy(EntityId id) const {
    const Enemy* e = find_enemy(id);
    return e && e->started ? e->picture.get() : nullptr;
}

DronePicture* Client::drone(EntityId id) const {
    const Drone* d = find_drone(id);
    return d && d->started ? d->picture.get() : nullptr;
}

const EnemyInfo* Client::info_of(EntityId id) const {
    const Enemy* e = find_enemy(id);
    return e ? &e->info : nullptr;
}

bool Client::pose_of(EntityId id, int link, Pose& out) const {
    if (const Enemy* e = find_enemy(id)) {
        if (!e->visible || link < 0 || link >= kLinks) return false;
        if (e->own_feet()) return e->picture->link(link, out);
        out = e->posture.links[size_t(link)];
        return true;
    }
    if (const Drone* d = find_drone(id); d && d->visible) {
        out = d->pose;
        return true;
    }
    return false;
}

double Client::interval(EntityId id) const {
    const Enemy* e = find_enemy(id);
    return e && !e->track.empty() ? seconds(e->track.newest().pace) : rep::kNetworkTick;
}

void Client::painted_here(EntityId id, std::span<const puppet::Mark> marks, double now) {
    Enemy* e = find_enemy(id);
    if (!e || COOP_MUT("own_paint_twice")) return;
    for (const puppet::Mark& mark : marks) e->marks.painted_here(mark, now);
}

void Client::growth_broken(EntityId id, int point) {
    Enemy* e = find_enemy(id);
    if (!e || point < 0 || point >= kMostGrowths || !(e->on.growths >> point & 1)) return;
    e->on.growths &= ~(u64(1) << point);
    u8 bytes[4];
    Writer w(bytes);
    write(w, GrowthHit{u8(point)});
    registry_.send_event(id, kGrowthHit, w.bytes(), rep::Audience::host(), rep::Delivery::Ordered);
}

}  // namespace coop::enemies
