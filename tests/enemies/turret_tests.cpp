// Turrets: whom they have, and that one that stands still stands the same for everybody.
#include <cmath>
#include <map>
#include <optional>
#include <vector>

#include "air.hpp"
#include "game/enemies/turrets.hpp"
#include "testing.hpp"

using namespace enemies_test;
using namespace coop::enemies;

TEST(Turrets_SayOnlyWhatIsNew) {
    TurretsHost host;
    int sent = 0;
    TurretNow t{7, {}, rep::kNoEntity};
    const auto tick = [&] {
        host.update({&t, 1}, [&](TurretKey, Bytes) { return sent++, t.entity = 70; });
    };
    tick();
    CHECK_EQ(sent, 0);  // it is as it was built
    t.aim.rest.reset();
    tick(), tick();
    CHECK_EQ(sent, 1);  // an alarm: it leaves its box
    sent = 0;
    t.aim.at = TurretAim::At::Player, t.aim.player = 2, t.aim.sees = true;
    for (int i = 0; i < 100; i++) {
        t.aim.last_seen.x += 0.1f;  // he runs, and everybody can see where
        tick();
    }
    CHECK_EQ(sent, 1);
    t.aim.sees = false;
    for (int i = 0; i < 100; i++) {
        t.aim.seen_ago += 0.03f;
        tick();
    }
    CHECK_EQ(sent, 2);
    t.aim.at = TurretAim::At::Nobody, t.aim.player = rep::kNoPeer;
    tick(), tick();
    CHECK_EQ(sent, 3);
    // Its last fuse is pulled. The next alarm finds it like that, and another one with power.
    t.aim.rest = {true, 1, 36};
    for (int i = 0; i < 100; i++) tick();
    CHECK_EQ(sent, 4);
    t.aim.rest.reset();
    tick(), tick();
    CHECK_EQ(sent, 5);
    // The entity could not be had, and later there is another one that nobody has heard anything of.
    t.aim.rest = {false, 0, 100};
    for (int i = 0; i < 3; i++) host.update({&t, 1}, [&](TurretKey, Bytes) { return sent++, rep::kNoEntity; });
    CHECK_EQ(sent, 8);
    tick(), tick();
    CHECK_EQ(sent, 9);
    t.entity = 71;
    for (int i = 0; i < 3; i++) host.update({&t, 1}, [&](TurretKey, Bytes) { return sent++, t.entity; });
    CHECK_EQ(sent, 10);
}

TEST(Turrets_AimAtTheSameEverywhere) {
    Random r(3);
    for (int round = 0; round < 50; round++) {
        TurretsHost host;
        TurretsClient client;
        std::vector<TurretNow> real(6);
        std::map<TurretKey, std::vector<u8>> newest;  // a stream: values can be skipped, the last one arrives
        for (size_t i = 0; i < real.size(); i++) real[i].key = 100 + i;
        double now = 50;
        for (int i = 0; i < 2000; i++) {
            now += 1.0 / 36;
            for (TurretNow& t : real) {
                TurretAim& a = t.aim;
                if (r.chance(0.02)) {
                    a = {};
                    a.at = TurretAim::At(r.below(3));
                    if (a.at == TurretAim::At::Player) a.player = rep::PeerId(r.below(4));
                    if (a.at == TurretAim::At::Enemy) a.enemy = 1 + r.below(500);
                    a.sees = a.at != TurretAim::At::Nobody;
                }
                if (a.at != TurretAim::At::Nobody && r.chance(0.05)) a.sees = !a.sees, a.seen_ago = 0;
                if (a.sees) a.last_seen.x += 0.1f;
                else a.seen_ago += 1.0f / 36;
                if (r.chance(0.01)) a.shocked = !a.shocked;
            }
            host.update(real, [&](TurretKey k, Bytes b) {
                newest[k].assign(b.begin(), b.end());
                return real[size_t(k - 100)].entity = rep::EntityId(k);
            });
            for (auto it = newest.begin(); it != newest.end();) {
                if (!r.chance(0.3)) {
                    ++it;
                    continue;
                }
                CHECK(client.read(it->first, it->second, now));
                it = newest.erase(it);
            }
        }
        for (auto& [k, bytes] : newest) client.read(k, bytes, now);
        for (const TurretNow& t : real) {
            const TurretOrder* o = client.order(t.key);
            if (!o) {
                CHECK(t.aim.at == TurretAim::At::Nobody && !t.aim.shocked);
                continue;
            }
            CHECK(o->aim.at == t.aim.at && o->aim.player == t.aim.player && o->aim.enemy == t.aim.enemy);
            CHECK(o->aim.sees == t.aim.sees && o->aim.shocked == t.aim.shocked);
            if (t.aim.at == TurretAim::At::Nobody || t.aim.sees) continue;
            CHECK(distance(o->aim.last_seen, t.aim.last_seen) < 0.11f);
            CHECK_MSG(std::fabs(o->seen_ago(now) - double(t.aim.seen_ago)) < 0.4, "seen %g s ago, not %g", o->seen_ago(now), double(t.aim.seen_ago));
        }
    }
    TurretsClient client;
    const u8 junk[] = {0xFF, 0xFF};
    CHECK(!client.read(5, junk, 1) && !client.order(5));
}

// ---- one that stands still

TEST(Turrets_ArePutWhereTheHostsStandsWhenNothingMovesThem) {
    TurretOrder order;
    const TurretRest up{true, 1, 36}, on_its_way{false, 0.5f, 36}, down{false, 0, 36}, as_built;
    const auto put = [&](const TurretRest& here, TurretState state) { return order.put(here, [&] { return state; }); };
    for (const TurretRest& hers : {up, on_its_way, down}) {
        order.aim.rest = hers;
        CHECK(!put(as_built, TurretState::Moves));
        CHECK(put(as_built, TurretState::NoPower) && *put(as_built, TurretState::NoPower) == hers);
        CHECK(!order.put(hers, [] { return testing::report_failure(__FILE__, __LINE__, "nobody asks", ""), TurretState::NoPower; }));
        // Here it has power and stays down there by itself. If hers is up without any, the power has gone or come and not everybody knows.
        CHECK_EQ(put(as_built, TurretState::InItsBox) != nullptr, hers == down);
    }
    order.aim.rest.reset();
    for (TurretState state : {TurretState::Moves, TurretState::NoPower, TurretState::InItsBox}) CHECK(!put(up, state));
}

namespace {

/// A turret with the habits of the game's (TurretFloorCeiling.Update).
struct Real {
    bool power = true, alarm = false;
    double shocked = 0;  // seconds that are left
    bool raised = false, lifting = false, searching = false;
    float lift = 0, turned = 0;
    std::optional<float> target;  // the angle at which it sees somebody
    int risen = 0, sunk = 0;      // how often it was heard

    void update(float dt) {
        shocked = std::max(shocked - double(dt), 0.0);
        const bool works = power && shocked <= 0;
        searching = works && alarm;
        if (!works) return;
        if (searching && !raised && !lifting) raised = lifting = true, lift = 0, risen++;
        if (!searching && raised && !lifting) raised = false, lifting = true, lift = 1, sunk++;
        if (lifting) {
            lift = raised ? std::min(lift + dt / 0.4f, 1.0f) : std::max(lift - dt / 0.4f, 0.0f);
            if (lift == (raised ? 1.0f : 0.0f)) lifting = false;
        }
        if (!raised || lifting) return;
        if (!target) turned += 45 * dt;
        else turned += std::clamp(std::remainder(*target - turned, 360.0f), -90 * dt, 90 * dt);
    }
    // What the glue reads and writes.
    TurretState state() const {
        if (searching) return TurretState::Moves;
        if (shocked > 0 || !power) return TurretState::NoPower;
        return raised || lifting ? TurretState::Moves : TurretState::InItsBox;
    }
    TurretRest place() const { return {raised, lift, full_circle(turned)}; }
    void put(const TurretRest& at) { raised = at.raised, lift = at.lift, turned = at.turned, lifting = at.lift != (at.raised ? 1.0f : 0.0f); }
};

/// The machine of a guest, who hears of everything later: fuses, alarms and shocks in one order, the turret's word in another.
struct Guest {
    std::vector<Real> turrets;
    TurretsClient orders;
    struct News {
        double at;
        size_t turret;
        bool power, alarm;
        double shocked;  // until then
    };
    std::vector<News> news;
    struct Word {
        double at;
        std::vector<u8> bytes;
    };
    std::map<TurretKey, Word> words;  // the newest on its way: a stream
    double frame = 1.0 / 72, next = 0, here_since = 0, off_until = 0;
};

float apart(const TurretRest& a, const TurretRest& b) {
    return std::max(std::fabs(std::remainder(a.turned - b.turned, 360.0f)), 90 * std::max(std::fabs(a.lift - b.lift), float(a.raised != b.raised)));
}

struct Counts {
    int compared = 0, dead_and_up = 0, words = 0, alarms = 0, cuts = 0, jumps = 0;
};

/// Alarms, fuses and shocks as they come, for a host and three guests, who pull fuses too. One comes later, one has the feature
/// switched off for a while, and so has the host the one that keeps the entities.
Counts evening(u32 seed) {
    const int before = testing::failures();
    Random r(seed);
    constexpr size_t kTurrets = 4;
    Counts counts;
    std::vector<Real> hers(kTurrets);
    TurretsHost host;
    std::vector<Guest> guests(3);
    std::vector<std::vector<u8>> registry(kTurrets);  // the newest value of each
    std::vector<rep::EntityId> entity(kTurrets, rep::kNoEntity);
    rep::EntityId made = 0;
    double world_off_until = 0;
    for (Guest& g : guests) g.turrets.resize(kTurrets), g.frame = 1.0 / (r.chance(0.5) ? 72 : 90);

    const auto quiet = [&](double now, double last_event) { return now - last_event > 1.5; };
    double last_event = 0, next_tick = 0;
    bool alarm = false;
    std::vector<double> shocked_until(kTurrets, 0.0);
    struct Pulled {
        double at;
        size_t turret, by;
    };
    std::vector<Pulled> pulled;  // by a guest; the host has not heard of it yet
    for (double now = 0; now < 120; now += 1.0 / 72) {
        // ---- what happens
        const bool calm = std::fmod(now, 12) > 8;
        const auto happens = [&](double each_seconds) { return !calm && r.chance(1.0 / 72 / each_seconds); };
        const auto tell = [&](size_t i) {
            last_event = std::max(last_event, now);
            for (Guest& g : guests) {
                double at = now + 0.03 + 0.1 * r.d(0, 1);
                if (!g.news.empty()) at = std::max(at, g.news.back().at);  // in order
                g.news.push_back({at, i, hers[i].power, alarm, shocked_until[i] + at - now});
            }
        };
        for (; !pulled.empty() && pulled.front().at <= now; pulled.erase(pulled.begin())) hers[pulled.front().turret].power = false, tell(pulled.front().turret);
        if (happens(6)) {
            alarm = !alarm, counts.alarms++;
            for (size_t i = 0; i < kTurrets; i++) hers[i].alarm = alarm, tell(i);
        }
        for (size_t i = 0; i < kTurrets; i++) {
            if (happens(10)) hers[i].power = !hers[i].power, counts.cuts++, tell(i);
            if (happens(20) && hers[i].power && pulled.empty()) {
                const size_t by = r.below(2);
                guests[by].turrets[i].power = false, counts.cuts++;
                pulled.push_back({now + 0.03 + 0.1 * r.d(0, 1), i, by}), last_event = now;
            }
            if (happens(20)) hers[i].shocked = r.f(0.2f, 2), shocked_until[i] = now + hers[i].shocked, tell(i), last_event = std::max(last_event, shocked_until[i]);
            if (r.chance(0.01)) hers[i].target = r.chance(0.5) ? std::optional(r.f(0, 360)) : std::nullopt;
        }
        if (happens(30) && now > world_off_until) {
            // All that was said is taken back, and later the entities are others.
            world_off_until = now + 1;
            for (size_t i = 0; i < kTurrets; i++) entity[i] = rep::kNoEntity, registry[i].clear();
        }

        // ---- the host
        for (Real& t : hers) t.update(1.0f / 72);
        if (now >= next_tick) {
            next_tick += 1.0 / 36;
            std::vector<TurretNow> all;
            for (size_t i = 0; i < kTurrets; i++) {
                TurretNow& n = all.emplace_back(TurretNow{i, {}, entity[i]});
                n.aim.shocked = hers[i].shocked > 0;
                n.aim.rest.reset();
                if (hers[i].state() != TurretState::Moves) n.aim.rest = hers[i].place();
            }
            host.update(all, [&](TurretKey k, Bytes b) {
                if (now < world_off_until) return rep::kNoEntity;
                if (!entity[size_t(k)]) entity[size_t(k)] = ++made;
                counts.words++;
                registry[size_t(k)].assign(b.begin(), b.end());
                for (Guest& g : guests) g.words[k] = {now + 0.03 + 0.1 * r.d(0, 1) + (r.chance(0.1) ? r.d(0, 0.8) : 0), registry[size_t(k)]};
                return entity[size_t(k)];
            });
        }

        // ---- the guests
        for (size_t n = 0; n < guests.size(); n++) {
            Guest& g = guests[n];
            if (n == 2 && g.here_since == 0 && now > 40 + 20 * r.d(0, 1)) {
                // He builds the level anew and finds what the registry has: the last word about each, and fuses and the alarm as they are.
                g.here_since = now, g.next = now;
                g.turrets.assign(kTurrets, {});
                g.news.clear(), g.words.clear(), g.orders.clear();
                for (size_t i = 0; i < kTurrets; i++) {
                    g.news.push_back({now, i, hers[i].power, alarm, shocked_until[i]});
                    if (!registry[i].empty()) g.words[i] = {now + 0.05 * r.d(0, 1), registry[i]};
                }
            }
            if (n == 2 && g.here_since == 0) continue;
            if (n == 1 && happens(20) && now > g.off_until) g.off_until = now + 2;
            if (now < g.next) continue;
            g.next += g.frame;
            while (!g.news.empty() && g.news.front().at <= now) {
                const Guest::News what = g.news.front();
                g.news.erase(g.news.begin());
                Real& t = g.turrets[what.turret];
                // What he has pulled himself stays pulled: the host has not heard of it yet.
                const bool mine = std::ranges::any_of(pulled, [&](const Pulled& p) { return p.by == n && p.turret == what.turret; });
                t.power = what.power && !mine, t.alarm = what.alarm;
                t.shocked = std::max(what.shocked - now, 0.0);
            }
            if (now >= g.off_until)
                for (size_t i = 0; i < kTurrets; i++) {
                    if (const auto w = g.words.find(i); w != g.words.end() && w->second.at <= now) {
                        CHECK(g.orders.read(i, w->second.bytes, now));
                        g.words.erase(w);
                    }
                    Real& t = g.turrets[i];
                    if (const TurretRest* there = g.orders.put(i, t.place(), [&] { return t.state(); })) {
                        counts.jumps += n < 2 && std::fabs(there->lift - t.lift) > 0.6f;
                        t.put(*there);
                    }
                }
            for (size_t i = 0; i < kTurrets; i++) g.turrets[i].target = hers[i].target, g.turrets[i].update(float(g.frame));
        }

        // ---- the same for all
        if (!quiet(now, last_event) || now < world_off_until + 1.5) continue;
        for (size_t i = 0; i < kTurrets && testing::failures() < before + 10; i++) {
            if (hers[i].state() == TurretState::Moves) continue;
            for (size_t n = 0; n < guests.size(); n++) {
                const Guest& g = guests[n];
                if ((n == 2 && g.here_since == 0) || now < g.here_since + 1.5 || now < g.off_until + 1.5) continue;
                const TurretRest a = hers[i].place(), b = g.turrets[i].place();
                counts.compared++;
                counts.dead_and_up += a.raised && hers[i].state() == TurretState::NoPower;
                CHECK_MSG(apart(a, b) < 0.5f, "seed %d, %.2f s: turret %d stands %d %.2f %.1f for the host and %d %.2f %.1f for guest %d", int(seed), now, int(i), a.raised, double(a.lift), double(a.turned),
                          b.raised, double(b.lift), double(b.turned), int(n));
            }
        }
    }
    // Nobody hears one rise or sink that does not do so for the host. Who comes later has missed some.
    for (size_t i = 0; i < kTurrets; i++)
        for (size_t n = 0; n < 2; n++) {
            const Real& his = guests[n].turrets[i];
            CHECK_MSG(his.risen <= hers[i].risen + 2 && his.sunk <= hers[i].sunk + 2, "seed %d: turret %d has risen %d times and sunk %d times for guest %d, for the host %d and %d", int(seed), int(i), his.risen, his.sunk,
                      int(n), hers[i].risen, hers[i].sunk);
        }
    return counts;
}

}  // namespace

TEST(Turrets_OneThatStandsStillStandsTheSameForAll) {
    Counts all;
    const int before = testing::failures();
    for (u32 seed = 1; seed <= 60 && testing::failures() == before; seed++) {
        const Counts c = evening(seed);
        all.compared += c.compared, all.dead_and_up += c.dead_and_up, all.words += c.words, all.alarms += c.alarms, all.cuts += c.cuts, all.jumps += c.jumps;
    }
    std::printf("    compared %d times, %d of them up without power; %d alarms and %d fuses, %.1f words for each turret and event, %d jumps\n", all.compared, all.dead_and_up, all.alarms, all.cuts,
                double(all.words) / (4 * all.alarms + all.cuts), all.jumps);
    CHECK(all.compared > 100000 && all.dead_and_up > 10000);
    // It is said once where it stands, and not all the time.
    CHECK(all.words < 3 * (4 * all.alarms + all.cuts));
    // Whoever pulls its fuse knows before the host that it has no power. Until her word comes it stops where it is, and does not fall
    // into its box unless the word before that is very late.
    CHECK(all.jumps < 60);
}
