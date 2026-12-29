// Enemies that are nothing but four links and a pair of legs, a guest who sees them late, and what his hand wants, which the host hears of late.
#pragma once

#include <algorithm>
#include <cmath>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <vector>

#include "game/led/law.hpp"
#include "net/random.hpp"
#include "rep/interp.hpp"
#include "testing.hpp"

namespace coop::led::toy {

inline constexpr float kStep = 1 / 72.0f;

/// Stands on the ground, looks along -z, and does what `lives` says.
struct Enemy {
    rep::EntityId id = 1;
    Vec3 at;             // his feet
    float turned = 0;    // radians, about the vertical axis through his middle
    Vec3 legs;           // the root: it goes only when he walks
    bool limp = false, touched = false, in = false;
    std::function<void(Enemy&, double t)> lives;   // one step of him

    Links links() const {
        Links all = puppet::standing_links();
        const Pose here{at, axis_angle({0, 1, 0}, turned + kPi)};
        for (Pose& l : all) l = here * l;
        return all;
    }
    void walk(Vec3 speed) { at += speed * kStep, legs += speed * kStep; }
    /// By something that strikes him.
    void thrown(Vec3 speed) { at += speed * kStep; }
};

/// What a guest sees: all their links.
struct Seen {
    std::vector<Links> of;
};
inline Seen blend(const rep::Stretch<Seen>& s) {
    Seen out = s.a;
    for (size_t e = 0; e < out.of.size(); e++)
        for (size_t i = 0; i < size_t(kLinks); i++)
            out.of[e][i] = rep::blend(rep::Stretch<Pose>{s.before.of[e][i], s.a.of[e][i], s.b.of[e][i], s.after.of[e][i], s.to_a, s.length, s.from_b, s.u});
    return out;
}

struct Network {
    double way = 0.04, jitter = 0.012, loss = 0.01;
};
/// One direction, with the mod's own playback at its end.
template <class T>
struct Line {
    Network net;
    net::Random dice;
    struct Packet {
        double arrives, said;
        T what;
        u32 cut;
    };
    std::vector<Packet> under_way;
    rep::PlaybackClock clock;
    rep::Track<T> track;
    double sent = -1;

    Line(Network n, u64 seed) : net(n), dice(seed) {}
    bool due(double now) const { return now - sent >= rep::kNetworkTick - 0.001; }
    void send(double now, const T& what, u32 cut = 0) {
        sent = now;
        if (dice.unit() >= net.loss) under_way.push_back({now + net.way + net.jitter * dice.unit(), now, what, cut});
    }
    bool receive(double now) {
        std::sort(under_way.begin(), under_way.end(), [](const Packet& a, const Packet& b) { return a.arrives < b.arrives; });
        while (!under_way.empty() && under_way.front().arrives <= now) {
            const Packet& p = under_way.front();
            clock.arrived(p.said, now);
            track.push(p.said, p.what, p.cut);
            under_way.erase(under_way.begin());
        }
        clock.advance(now);
        return !track.empty() && clock.playback().time > 0;
    }
    double shown() const { return clock.playback().time; }
};

/// Both machines. The guest's hand holds a rod of a metre, whose grip is at its origin.
struct World {
    explicit World(std::vector<Enemy> them, Network n = {}, u64 seed = 7) : all(std::move(them)), to_guest(n, seed), to_host(n, seed + 1), records(all.size()) {}

    std::vector<Enemy> all;
    Line<Seen> to_guest;
    Line<Wish> to_host;
    std::vector<Record> records;
    Law law;
    double t = 100;
    std::vector<Box> boxes{{{{0, 0, 0.5f}, {}}, {0.02f, 0.02f, 0.5f}}};

    // the guest's
    Seen seen;                       // now
    std::function<Pose(World&)> hand;  // where he wants the rod; asked in every step in which he sees somebody
    u8 leaps = 0;
    std::optional<Wish::Leap> leap;
    std::map<double, std::vector<Vec3>> beside;   // when: from the middle of each chest to the rod, as he sees it

    // the host's
    Wish wish;
    bool led = false;
    std::optional<Wish::Leap> leapt;  // before this step
    Pose copy;                       // where the rod is when the step is over
    std::function<void(World&)> after;  // each step in which it is led

    Vec3 chest(size_t e) const { return all[e].links()[puppet::kTorso].p; }
    /// The same as the guest has seen it at the moment that the host is shown.
    Vec3 as_seen(size_t e) const {
        const double when = to_host.shown();
        const auto next = beside.lower_bound(when);
        if (next == beside.begin()) return next->second[e];
        if (next == beside.end()) return beside.rbegin()->second[e];
        const auto last = std::prev(next);
        return lerp(last->second[e], next->second[e], float((when - last->first) / (next->first - last->first)));
    }
    /// How far the copy is beside the real one from where he has seen his rod beside the picture.
    float off(size_t e) const { return distance(copy.p - chest(e), as_seen(e)); }

    void one() {
        // The host: what stands here now, and what the hand wants. The physics comes after it.
        for (size_t e = 0; e < all.size(); e++) records[e].add({t, all[e].links(), {}, all[e].legs, all[e].limp});
        const std::vector<Enemy> were = all;
        for (Enemy& e : all)
            if (e.lives) e.lives(e, t);
        if (to_host.receive(t)) {
            wish = to_host.track.at(to_host.clock.playback());
            std::vector<Near> near_;
            for (size_t e = 0; e < all.size(); e++) {
                Near n{all[e].id, &records[e], {}, were[e].touched, were[e].in};
                // The physics knows how they go: where they are when the step is over.
                const Vec3 speed = (all[e].at - were[e].at) / kStep, spin{0, (all[e].turned - were[e].turned) / kStep, 0};
                for (size_t i = 0; i < size_t(kLinks); i++) n.links[i] = {speed + cross(spin, were[e].links()[i].p - were[e].at), spin};
                near_.push_back(n);
            }
            leapt = law.leap(wish);
            copy = law.step(wish, boxes, near_, kStep);
            led = true;
        }
        t += kStep;
        if (led && after) after(*this);

        // The guest.
        if (to_guest.due(t)) {
            Seen s;
            for (const Enemy& e : all) s.of.push_back(e.links());
            to_guest.send(t, s);
        }
        if (!to_guest.receive(t)) return;
        seen = to_guest.track.at(to_guest.clock.playback());
        const Pose rod = hand(*this);
        std::vector<Vec3> now;
        for (const Links& l : seen.of) now.push_back(rod.p - l[puppet::kTorso].p);
        beside[t] = now;
        if (!to_host.due(t)) return;
        Wish w;
        w.place = rod, w.saw = to_guest.shown(), w.hand = 2, w.leaps = leaps, w.leap = leap;
        std::vector<u8> bytes;
        REQUIRE(write(bytes, w, t));
        Wish heard;
        REQUIRE(read(bytes, t, heard));
        to_host.send(t, heard, leaps);
    }
    void run(double seconds) {
        for (const double end = t + seconds; t < end;) one();
    }
};

/// The rod before the chest of somebody, pointing at him.
inline Pose before(Vec3 chest, float away) { return {chest + Vec3{0, 0, -away - 1}, {}}; }

}  // namespace coop::led::toy
