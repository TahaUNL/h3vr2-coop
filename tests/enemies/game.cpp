#include "game.hpp"

namespace enemies_test {

namespace {
constexpr float kGravity = 9.81f;
const char* const kProfiles[] = {"extref://footlong.base/SosigProfile/SProfile_SoSecGuard_T0", "extref://footlong.base/SosigProfile/SProfile_Greydog_Heavy",
                                 "extref://footlong.base/SosigProfile/SProfile_Worker_Office", "extref://footlong.base/Blank Sosig Profile"};
}  // namespace

Mark random_mark(Random& r, int link) {
    const auto on_skin = [&] {
        const float a = r.f(-3.14f, 3.14f);
        return Vec3{0.15f * std::cos(a), r.f(-0.28f, 0.28f), 0.15f * std::sin(a)};
    };
    Mark m;
    m.link = u8(link);
    m.at = on_skin();
    m.radius = r.f(0.03f, 0.2f);
    m.damage = m.deform = r.f(0.1f, 3);
    if (r.chance(0.1)) {
        m.line = true;
        m.to = on_skin();
        m.to_radius = r.f(0.03f, 0.2f);
    }
    return m;
}

Mark as_sent(const Mark& m) {
    u8 memory[32];
    Writer w{memory};
    puppet::write_mark(w, m);
    Reader r{w.bytes()};
    return puppet::read_mark(r);
}

Sosig& Scene::spawn_sosig() {
    sosigs.push_back(std::make_unique<Sosig>());
    Sosig& s = *sosigs.back();
    s.serial = ++serial_;
    const u32 kind = random_.below(4);
    s.info.profile = kProfiles[kind];
    s.info.seed = i32(random_.r());
    s.nobody = random_.chance(0.1);
    for (u32 n = random_.below(7); n > 0; n--) {
        Piece p;
        p.object = &new_object();
        p.item = u16(random_.below(845));
        p.link = int(random_.below(kLinks));
        p.may_steal = random_.chance(0.5), p.falls_on_death = random_.chance(0.4), p.falls_on_burst = random_.chance(0.5);
        s.clothes.push_back(p);
        s.info.clothes.push_back(p.item);
    }
    if (kind == 1) s.growths = (u64(random_.r()) << 32 | random_.r()) & ((u64(1) << 48) - 1);
    s.team = u8(random_.below(3));
    if (random_.chance(0.8)) s.hand[0] = &new_object();
    if (random_.chance(0.2)) s.hand[1] = &new_object();
    for (u32 n = random_.below(3); n > 0; n--) s.stored.push_back({&new_object(), int(random_.below(kLinks)), {{0.1f, 0.05f * float(n), 0.1f}, {}}});
    const Vec3 at{random_.f(-40, 40), 0, random_.f(-40, 40)};
    s.yaw = random_.f(-3, 3);
    s.links = puppet::standing_links();
    const Pose root{at, axis_angle({0, 1, 0}, s.yaw)};
    for (Pose& link : s.links) link = root * link;
    return s;
}

puppet::Links standing_at(const Pose& at) {
    puppet::Links links = puppet::standing_links();
    for (Pose& link : links) link = at * link;
    return links;
}

void walk_home(puppet::Links& links, const Pose& home, float dt) {
    constexpr float kWalks = 3;
    Vec3 at = links[puppet::kTorso].p;
    at.y = 0;
    // First he gets up.
    const float up = puppet::standing_links()[puppet::kTorso].p.y, height = std::min(links[puppet::kTorso].p.y + dt, up);
    const Vec3 way = height < up ? Vec3{} : home.p - at;
    const float far = length(way);
    links = standing_at({far <= kWalks * dt ? at + way : at + way * (kWalks * dt / far), home.q});
    for (Pose& link : links) link.p.y -= up - height;
}

void drop_down(puppet::Links& links, float dt) {
    for (Pose& link : links)
        if (link.p.y > 0.15f) link.p.y = std::max(link.p.y - 3 * dt, 0.15f);
}

void Scene::open_shops(int people, int come_back, int merchants) {
    places.clear();
    for (int i = 0; i < people; i++) {
        Place p;
        p.like.person = true;
        p.like.profile = "extref://footlong.base/SosigProfile/SProfile_NPC_" + std::to_string(i);
        p.like.seed = i < merchants ? seed_of_person(kMerchants[size_t(i)]) : i32(1000 + i);
        p.home = {{3.0f * float(i), 0, 5}, axis_angle({0, 1, 0}, float(i))};
        p.comes_back = i >= people - come_back;
        // Trousers, a hat and glasses. The game lets one take the hat and the glasses off every second one.
        for (int k = 0; k < 3; k++) {
            p.dress.push_back({nullptr, u16(100 + 10 * i + k), k == 0 ? puppet::kUpperLegs : puppet::kHead, true, k > 0 && i % 2 == 1, k > 0 && p.comes_back, k > 0 && i % 2 == 1});
            p.like.clothes.push_back(p.dress.back().item);
        }
        places.push_back(std::move(p));
    }
    for (Place& p : places)
        if (!p.never) spawn_person(p);
}

Sosig& Scene::spawn_person(Place& p) {
    sosigs.push_back(std::make_unique<Sosig>());
    Sosig& s = *sosigs.back();
    s.serial = ++serial_;
    s.person = true;
    s.info = p.like;
    s.comes_back = p.comes_back;
    s.home = p.home;
    s.clothes = p.dress;
    for (Piece& piece : s.clothes) piece.object = &new_object();
    s.links = standing_at(p.home);
    s.team = 0;
    p.he = &s;
    p.again_at = -1;
    return s;
}

Bot& Scene::spawn_bot() {
    bots.push_back(std::make_unique<Bot>());
    Bot& b = *bots.back();
    b.serial = ++serial_;
    b.info = {u16(random_.below(845)), DroneKind(random_.below(3))};
    b.pose = {{random_.f(-40, 40), random_.f(1, 3), random_.f(-40, 40)}, axis_angle({0, 1, 0}, random_.f(-3, 3))};
    return b;
}

// ---- damage, as in SosigLink and SosigBody

void Scene::add_damage(Sosig& s, const Mark& m) {
    s.painted.push_back(m);
    if (hooks) hooks->wounded(&s, m);
}

void Scene::hit(Sosig& s, const Hit& h, PeerId source) {
    if (s.destroyed) return;
    if (s.burst >> h.link & 1) {  // that link is gone: only what the body loses
        if (h.mustard > 0) deplete_mustard(s, h.mustard, source);
        return;
    }
    if (h.integrity > 0) damage_integrity(s, h.link, h.integrity, source);
    if (h.mustard > 0) deplete_mustard(s, h.mustard, source);
    if (h.bleeding > 0) add_bleeding(s, h.bleeding, h.link, {0.1f, 0, 0}, source);
    if (h.sever > 0) partially_sever(s, h.link, h.sever, source);
    if (!(s.burst >> h.link & 1))
        for (const Mark& m : h.marks) add_damage(s, m);
    if (s.body == Body::InControl && random_.chance(0.2)) {
        s.body = Body::KnockedDown;
        s.up_at = now + random_.d(1, 3);
    }
    if (s.body == Body::InControl) s.mood = Mood::InCombat;
}

void Scene::damage_integrity(Sosig& s, int link, float amount, PeerId source) {
    if ((s.integrity[link] -= amount) <= 0) explode_link(s, link, amount, source);
}

void Scene::deplete_mustard(Sosig& s, float amount, PeerId source) {
    if (s.mustard <= 0) return;
    s.bleeds_for = source;
    if ((s.mustard -= amount) <= 0) die(s, source);
}

void Scene::add_bleeding(Sosig& s, float amount, int link, Vec3 at, PeerId source) {
    if (s.mustard <= 0) return;
    s.bleeds_for = source;
    s.bleed_since = 0;
    s.bleed_rate = std::max(s.bleed_rate, 0.0f) + amount;
    if (hooks) hooks->bleeds(&s, link, at, {1, 0, 0});
}

void Scene::partially_sever(Sosig& s, int link, float amount, PeerId source) {
    if (link == 0 || (s.cut >> link & 1)) return;
    if ((s.severed[link] += amount) >= 1) sever_link(s, link, source);
}

void Scene::explode_link(Sosig& s, int link, float amount, PeerId source) {
    // RemoveLinkClothingCoroutine, big mark, Explode, Die.
    for (size_t i = 0; i < s.clothes.size(); i++)
        if (s.clothes[i].worn && s.clothes[i].link == link) remove_wearable(s, i, !s.clothes[i].falls_on_burst);
    Mark m;
    m.link = u8(link);
    m.radius = 0.28f, m.damage = 15, m.deform = 5;
    add_damage(s, m);
    const bool was = s.burst >> link & 1;
    s.burst |= u8(1u << link);
    if (link > 0) s.cut |= u8(1u << link);  // SosigLink.Explode calls SeverJoint
    for (int k : {link - 1, link + 1})
        if (k >= 0 && k < kLinks) s.loose[k] = {random_.f(-2, 2), random_.f(0, 3), random_.f(-2, 2)};
    std::erase_if(s.stored, [&](const Sosig::Stored& stored) {
        if (stored.link != link) return false;
        if (random_.chance(0.5)) stored.object->destroyed = true;
        return true;
    });
    if (s.body != Body::Dead) die(s, source);
    if (!was && hooks) hooks->burst(&s, link, clamp01(amount / 10));
}

void Scene::sever_link(Sosig& s, int link, PeerId source) {
    if (s.cut >> link & 1) return;
    s.cut |= u8(1u << link);
    s.loose[link] = {random_.f(-3, 3), random_.f(1, 4), random_.f(-3, 3)};
    if (s.body != Body::Dead) die(s, source);
}

void Scene::die(Sosig& s, PeerId source) {
    if (s.body == Body::Dead) return;
    s.body = Body::Dead;
    s.mood = Mood::None;
    s.killed = true;
    s.killer = source;
    s.killer_serial = serial_of(source);
    if (source == rep::kHost) s.counted[0]++;  // EventTracker on this machine
    for (size_t i = 0; i < s.clothes.size(); i++)
        if (s.clothes[i].worn && s.clothes[i].falls_on_death) remove_wearable(s, i, false);
    drop(s, 0), drop(s, 1);
    for (int k = 0; k < kLinks; k++) s.loose[k] = {random_.f(-1, 1), random_.f(0, 1), random_.f(-1, 1)};
    s.despawn_at = now + random_.d(4, 9);
    if (hooks) hooks->died(&s, source);
}

void Scene::remove_wearable(Sosig& s, size_t piece, bool destroy) {
    Piece& p = s.clothes[piece];
    if (!p.worn) return;
    p.worn = false;
    if (destroy) p.object->destroyed = true;
}

void Scene::drop(Sosig& s, int hand) { s.hand[hand] = nullptr; }

void Scene::destroy(Sosig& s) {
    s.destroyed = true;
    // What he still wears and what is in his pockets goes with him; his hands let go.
    for (Piece& p : s.clothes)
        if (p.worn) p.object->destroyed = true;
    for (Sosig::Stored& stored : s.stored) stored.object->destroyed = true;
}

void Scene::hit(Bot& b, float damage, PeerId source) {
    if (b.destroyed) return;
    b.life.is |= DroneLife::kAggressive;
    if (random_.chance(0.2)) b.life.is |= DroneLife::kBlind;
    if ((b.health -= damage) < 0) destruct(b, source);
}

void Scene::destruct(Bot& b, PeerId source) {
    if (b.destroyed) return;
    b.destroyed = true;
    b.killed = true;
    b.killer = source;
    b.killer_serial = serial_of(source);
    if (source == rep::kHost) b.counted[0]++;
    if (hooks) hooks->destroyed(&b, source, b.pose);
}

// ---- movement

void Scene::pose(Sosig& s, float dt) {
    if (random_.chance(0.01)) {
        s.velocity = random_.chance(0.4) ? Vec3{} : Vec3{random_.f(-2, 2), 0, random_.f(-2, 2)};
        s.turning = length_sq(s.velocity) > 0 ? random_.f(-1, 1) : 0;
    }
    s.yaw += s.turning * dt;
    Vec3 root = s.links[puppet::kTorso].p + s.velocity * dt;
    root.x = clamp(root.x, -60, 60), root.z = clamp(root.z, -60, 60);
    root.y = 0;
    const float lean = 0.1f * std::min(length(s.velocity), 1.0f);
    s.links = puppet::standing_links();
    const Pose at{root, axis_angle({0, 1, 0}, s.yaw) * axis_angle({1, 0, 0}, lean)};
    for (Pose& link : s.links) link = at * link;
}

void Scene::fly(Sosig& s, float dt) {
    // The torso falls, what still hangs on it follows; what has come off flies for itself.
    const auto fall = [&](Pose& link, Vec3& v) {
        if (link.p.y <= 0.15f && length_sq(v) < 0.02f) {
            v = {};
            return;
        }
        v.y -= kGravity * dt;
        link.p += v * dt;
        link.q = normalized(axis_angle(normalized(Vec3{v.z, 0, -v.x}, {1, 0, 0}), std::min(length(v), 3.0f) * dt * 2) * link.q);
        if (link.p.y < 0.15f) {
            link.p.y = 0.15f;
            v.y = 0;
            v *= 0.8f;
        }
    };
    const auto alone = [&](int link) { return (s.burst >> link & 1) == 0; };
    int root = puppet::kTorso;
    while (root >= 0 && !alone(root)) root--;
    if (root < 0) root = puppet::kHead;
    if (alone(root)) fall(s.links[size_t(root)], s.loose[root]);
    for (int k = 0; k < kLinks; k++) {
        if (k == root || !alone(k)) continue;
        const int near = k > root ? k - 1 : k + 1, joint = std::max(k, near);
        if (!alone(near) || (s.cut >> joint & 1)) {
            fall(s.links[size_t(k)], s.loose[k]);
            continue;
        }
    }
    for (int k = root + 1; k < kLinks; k++)
        if (alone(k) && alone(k - 1) && !(s.cut >> k & 1)) s.links[size_t(k)].p = puppet::upper_joint(s.links[size_t(k - 1)]) + s.links[size_t(k)].q * Vec3{0, 0.2f, 0};
    for (int k = root - 1; k >= 0; k--)
        if (alone(k) && alone(k + 1) && !(s.cut >> (k + 1) & 1)) s.links[size_t(k)].p = puppet::lower_joint(s.links[size_t(k + 1)]) - s.links[size_t(k)].q * Vec3{0, 0.2f, 0};
}

void Scene::step(float dt) {
    for (size_t i = 0; i < places.size(); i++) {
        Place& p = places[i];
        if (!p.comes_back || !p.he || (!p.he->destroyed && p.he->body != Body::Dead)) continue;
        if (p.again_at < 0) p.again_at = now + 1;
        else if (now > p.again_at) spawn_person(p);
    }
    for (auto& p : sosigs) {
        Sosig& s = *p;
        if (s.destroyed) continue;
        if (s.mustard > 0 && s.bleed_rate > 0.1f) {
            s.bleed_rate = std::max(s.bleed_rate - dt * (0.5f * s.bleed_rate + 0.2f + 0.1f * clamp01(s.bleed_since / 5)), 0.0f);
            s.bleed_since += dt;
            deplete_mustard(s, std::min(s.bleed_rate, 20.0f) * dt, s.bleeds_for);
        }
        if (s.mustard < 0) s.bleed_rate = 0;
        if (now >= s.clear_at) s.dazed = false;
        if (s.person && s.body == Body::InControl && !s.dazed && !s.ground) {
            walk_home(s.links, s.home, dt);
            continue;
        }
        if (frozen) continue;
        if (s.body == Body::Dead) {
            fly(s, dt);
            if (now >= s.despawn_at) {
                int left = -1;
                for (int k = 0; k < kLinks; k++)
                    if (!(s.burst >> k & 1) && (left < 0 || random_.chance(0.5))) left = k;
                if (left >= 0) explode_link(s, left, 0, kNoPeer);
                else destroy(s);
                s.despawn_at = now + random_.d(0.01, 0.03);
            }
            continue;
        }
        if (s.body == Body::KnockedDown) {
            fly(s, dt);
            s.mood = Mood::Concussed;
            if (now >= s.up_at && !(s.person && s.gripped)) {
                s.body = Body::InControl;
                s.mood = Mood::None;
            }
            continue;
        }
        if (s.person) {
            if (s.dazed) for (Pose& link : s.links) link.p += Vec3{0.8f * std::sin(float(now) * 2), 0, 0.8f * std::cos(float(now) * 3)} * dt;
            continue;
        }
        if (random_.chance(0.003)) s.mood = Mood(random_.below(8));
        if (s.walks) pose(s, dt);
    }
    if (frozen) return;
    for (auto& p : bots) {
        Bot& b = *p;
        if (b.destroyed) continue;
        if (random_.chance(0.02)) b.velocity = {random_.f(-4, 4), random_.f(-0.5f, 0.5f), random_.f(-4, 4)};
        b.pose.p += b.velocity * dt;
        b.pose.p.y = clamp(b.pose.p.y, 0.5f, 4);
        b.pose.q = normalized(axis_angle({0, 1, 0}, b.velocity.x * dt) * b.pose.q);
        if (random_.chance(0.003)) b.life.is ^= DroneLife::kAggressive;
        if (random_.chance(0.003)) b.life.is ^= DroneLife::kShocked;
    }
}

void Scene::forget_player(PeerId p) {
    for (auto& s : sosigs)
        if (s->bleeds_for == p) s->bleeds_for = kNoPeer;
}

}  // namespace enemies_test
