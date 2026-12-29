// A few machines that play together: real registries over a bad network, the whole core of this feature, and a
// made-up scene and player on each.
#pragma once

#include <array>
#include <deque>
#include <functional>
#include <memory>

#include "game/bodies/core.hpp"
#include "game/puppet/measured.hpp"
#include "game/schema.hpp"
#include "made_up_scene.hpp"
#include "rep/memory_link.hpp"
#include "rep/replicator.hpp"

namespace coop::bodies {

inline constexpr rep::KindRules kKinds[] = {
    {.kind = game::kPlayer, .name = "player", .anyone_creates = true, .when_owner_leaves = rep::KindRules::Orphan::Despawn},
    {.kind = game::kItem, .name = "item", .anyone_creates = true, .claimable = true},
};

/// One machine and the player on it.
class Seat final : public rep::Listener {
public:
    Seat(rep::MemoryNet& net, rep::PeerId id, u64 seed)
        : scene(seed * 31 + id), core(scene), link(id == rep::kHost ? net.host() : net.join(id)),
          registry(rep::Replicator::create(*link, *this, kKinds)), id(id), net_(net) {
        core.session(registry.get());
        player.rig = 1;
        player.health = player.most_health = 100;
    }

    MadeUpScene scene;
    Core core;
    std::unique_ptr<rep::MemoryLink> link;
    std::unique_ptr<rep::Replicator> registry;
    rep::PeerId id;

    // ---- my player, as the made-up game has him
    local::Player player;
    Vec3 at{}, going{};       // feet, m/s
    float height = 1.65f;     // of his eyes above the floor of his room
    float down = 10;          // degrees that he looks down
    float room = 0;           // so high the game has lifted that floor, because he plays sitting
    Vec3 reach{};             // of his right hand
    Quat turns{};             // his hands
    bool stuck_in_tube = false;  // his head is in it, although it has let him go
    rep::EntityId gun_in_hand = rep::kNoEntity;
    bool denies = false, was_refused = false;
    bool busy_fingers = false;
    bool scene_stands = false;
    double scene_ready_at = 1e9;
    bool still = false;       // the headset is off
    double woke_at = 0;
    Vec3 feet_before{};       // when the others were drawn in this frame
    double loading = 0.3;
    /// Where he really was.
    struct Moment {
        double time;
        Vec3 eyes;
    };
    std::deque<Moment> past;

    /// Around the calls into the core, for whoever wants to measure them.
    std::function<void(bool begins)> watch;

    void frame(float dt) {
        const double now = net_.now;
        if (still) woke_at = -1;
        if (still) return;
        if (woke_at < 0) woke_at = now;
        scene.now = now;
        registry->receive(now);
        if (now >= scene_ready_at) {
            scene_ready_at = 1e9;
            scene_stands = true;
            player.rig++;
            core.scene_ready();
            registry->world_ready(registry->world());
        }
        feet_before = player.feet;
        if (watch) watch(true);
        core.update(now, dt, player);
        if (watch) watch(false);
        scene.run_jobs();
        play(dt);
        scene.scripts_have_run = true;
        if (watch) watch(true);
        core.late(now, dt, player);
        if (watch) watch(false);
        scene.scripts_have_run = false;
        registry->flush(now);
    }

    /// The scene goes; the next one stands after `loading` seconds.
    void change_scene() {
        core.scene_leaving();
        CHECK_MSG(scene.dolls.empty(), "%d figures are left in a scene that is gone", int(scene.dolls.size()));
        CHECK(scene.around.empty());
        CHECK_EQ(scene.jobs(), size_t(0));
        scene.new_likenesses();
        scene_stands = false;
        scene_ready_at = net_.now + loading;
        core.me.set_life(Life::Waiting);
    }

    // ---- what happens to him
    void arrive(Vec3 where) {
        at = where;
        going = {};
        player.alive = true;
        player.health = 100;
        core.me.set_life(Life::Arriving);
        core.me.set_life(Life::Alive);
    }
    void die() {
        player.alive = false;
        player.health = 0;
    }

    // ---- Listener
    void world_opened() override {
        core.world_opened();
        change_scene();
    }
    void resynced() override { core.resynced(); }
    void ended() override { core.session(nullptr); }
    bool approve(rep::PeerId, std::span<rep::Entity* const>, Bytes) override { return !denies; }
    void refused(std::span<rep::Entity* const>, Bytes) override { gun_in_hand = rep::kNoEntity, scene.held[1] = {}, was_refused = true; }
    void spawned(rep::Entity& e) override {
        if (e.kind != game::kPlayer) return;
        in_the_scene_ = scene.touched;
        core.spawned(e);
        const RemotePlayer* he = core.cast.find(e.owner);
        CHECK(he && he->entity == e.id);  // others can ask for him at once
        CHECK_MSG(scene.touched == in_the_scene_, "the scene was changed from inside a callback");
    }
    void despawned(rep::Entity& e) override {
        if (e.kind != game::kPlayer) return;
        in_the_scene_ = scene.touched;
        core.despawned(e);
        CHECK(core.player_of(e.id) == rep::kNoPeer || core.player_of(e.id) == id);
        CHECK_MSG(scene.touched == in_the_scene_, "the scene was changed from inside a callback");
    }
    void state_changed(rep::Entity& e, rep::FieldId f) override {
        if (e.kind != game::kPlayer) return;
        core.state_changed(e, f);
        LifeState life;
        if (f == game::player_state::kLife && read(e.state(f), life)) CHECK(core.cast.find(e.owner)->life == life.life);
    }
    void streamed(rep::Entity& e, rep::FieldId f) override { if (e.kind == game::kPlayer) core.streamed(e, f); }
    void event(rep::Entity*, rep::EventKind kind, Bytes bytes, rep::PeerId from, double) override { heard.push_back({kind, {bytes.begin(), bytes.end()}, from}); }

    /// What other features have told this machine; here is nobody whom it concerns.
    struct Heard {
        rep::EventKind kind;
        std::vector<u8> bytes;
        rep::PeerId from;
    };
    std::vector<Heard> heard;

private:
    void play(float dt) {
        player.there = scene_stands;
        if (!scene_stands) return;
        if (player.alive) at += going * dt;
        clock_ += dt;
        const float sway = 0.01f * std::sin(float(clock_) * 3);
        player.eyes = {at + Vec3{sway, room + height, 0}, look(20 * std::sin(float(clock_)), down, 0)};
        player.feet = at;
        player.room_floor = at.y + room;
        player.nodded = measured_.follow(player.calibrated, {{sway, height, 0}, player.eyes.q}, player.rig);
        player.yaw = 0.2f * std::sin(float(clock_));
        for (int h = 0; h < 2; h++) {
            player.hand[h].wrist = {at + Vec3{h ? 0.3f : -0.3f, height - 0.5f, 0.3f + sway}, turns};
            player.hand[h].palm = player.hand[h].wrist.p + Vec3{0, -0.06f, 0.1f};
            player.hand[h].fingers_known = true;
            if (busy_fingers)
                for (Quat& q : player.hand[h].fingers) q = turn(kX, 40 + 40 * std::sin(float(clock_) * 4 + float(h)));
        }
        player.hand[1].wrist.p += reach;
        if (gun_in_hand != rep::kNoEntity) scene.held[1] = {gun_in_hand, player.hand[1].wrist * Pose{{0, 0.05f, 0.1f}, {}}};
        past.push_back({registry->host_time(), player.eyes.p});
        if (past.size() > 72 * 2) past.pop_front();
    }

    rep::MemoryNet& net_;
    puppet::Measured measured_;
    double clock_ = 0;
    int in_the_scene_ = 0;
};

/// So high his chest is above the lower end of his legs.
inline float legs_of(const puppet::Links& links) { return puppet::lower_joint(links[puppet::kTorso]).y - puppet::lower_joint(links[puppet::kLowerLegs]).y; }
/// Metres between the same joint of two figures, at most.
inline float most_apart(const puppet::Links& a, const puppet::Links& b) {
    float most = 0;
    for (size_t i = 0; i < a.size(); i++) most = std::max({most, distance(puppet::upper_joint(a[i]), puppet::upper_joint(b[i])), distance(puppet::lower_joint(a[i]), puppet::lower_joint(b[i]))});
    return most;
}

struct Evening {
    rep::MemoryNet net;
    Random random;
    std::array<std::unique_ptr<Seat>, rep::kMaxPeers> seats;
    u64 seed;
    static constexpr float kFrame = 1.0f / 72;

    Evening(u64 seed, int players, const rep::Way& way) : net(seed), random(seed ^ 0xBEEF), seed(seed) {
        net.now = 100;
        for (rep::Way& w : net.way) w = way;
        seats[0] = std::make_unique<Seat>(net, rep::kHost, seed);
        open_world();
        for (int p = 1; p < players; p++) join(rep::PeerId(p));
    }

    void open_world() { seats[0]->registry->open_world(Bytes{}); }
    void join(rep::PeerId p) { seats[p] = std::make_unique<Seat>(net, p, seed); }
    double out_until[rep::kMaxPeers] = {};
    void outage(rep::PeerId p, double seconds) {
        net.outage(p, seconds);
        out_until[p] = std::max(out_until[p], net.now + seconds);
    }
    void leave(rep::PeerId p) {
        net.lose(p);
        seats[p].reset();
    }
    template <class F>
    void each(F&& f) {
        for (auto& s : seats)
            if (s) f(*s);
    }
    void frame() {
        net.now += kFrame;
        each([](Seat& s) { s.frame(kFrame); });
        each([&](Seat& s) { look_around(s); });
    }
    void run(double seconds) {
        for (const double until = net.now + seconds; net.now < until;) frame();
    }

    /// The rules that hold in every frame on every machine.
    void look_around(Seat& s) {
        if (s.still) return;
        for (const RemotePlayer& other : s.core.cast.others()) {
            Doll* body = s.scene.body(other.peer);
            const auto& around = s.scene.around[other.peer];
            CHECK_MSG(!body || other.shown, "seed %d: player %d is to be seen but does not count as shown", int(seed), int(other.peer));
            CHECK_MSG(!body || other.life == Life::Alive || other.life == Life::Leaving || other.comes, "seed %d: a body in life %d", int(seed), int(other.life));
            CHECK(!body || !s.scene.hides(other.peer));
            CHECK(!other.comes || (s.scene.births.contains(other.peer) && !around.tag));
            CHECK(!body || body->solid == !other.comes);
            CHECK_MSG(!around.shapes || (other.can_be_hit() && other.shown), "seed %d: bullets can hit who is not there", int(seed));
            CHECK_EQ(around.boxes, around.shapes);
            // What one sees of him is what one hits, whatever he does.
            if (around.shapes)
                for (size_t i = 0; body && i < around.hit.links.size(); i++) CHECK(around.hit.links[i] == body->links[i]);
            CHECK(!around.tag || (other.shown && other.life == Life::Alive));
            if (around.blocker.on) {
                CHECK(other.can_be_hit());
                const float apart = std::hypot(s.feet_before.x - around.blocker.foot.x, s.feet_before.z - around.blocker.foot.z);
                CHECK_MSG(around.blocker.radius + kMoverRadius < apart, "seed %d: the blocker of %d touches me", int(seed), int(other.peer));
            }
            if (body && !other.comes && !other.silent && seats[other.peer] && !seats[other.peer]->still) near_the_truth(s, *seats[other.peer], *body);
        }
        my_own_shapes(s);
        CHECK_MSG(s.scene.corpses().size() <= 12 + rep::kMaxPeers, "%d corpses", int(s.scene.corpses().size()));
        for (Doll* corpse : s.scene.corpses()) CHECK_MSG(net.now - corpse->born < 120 && !corpse->gone, "a corpse that stays");
    }
    /// My own player is hit where the others see him, as long as there are others. Else he is as the game has him.
    void my_own_shapes(Seat& s) {
        CHECK_MSG(s.scene.mine.has_value() == (s.player.there && s.player.alive && !s.core.cast.others().empty()), "seed %d: my own shapes stand there: %d", int(seed), int(s.scene.mine.has_value()));
        if (!s.scene.mine) return;
        for (size_t i = 0; i < s.scene.mine->links.size(); i++) CHECK(s.scene.mine->links[i] == s.core.me.drawn()[i]);
        for (int h = 0; h < local::kHands; h++) CHECK(s.scene.mine->hand[h] == s.player.hand[h].palm);
        CHECK_EQ(s.scene.i_am, s.core.me.entity());
        Pose part;
        CHECK(s.core.part_pose(s.id, kHitLinks + int(puppet::kTorso), part) && part == s.scene.mine->links[puppet::kTorso]);
        CHECK(s.core.part_pose(s.id, kHitRightHand, part) && part.p == s.player.hand[1].palm);
    }
    /// He is drawn where he has been a moment ago, in no other life and in no other place. Only for machines that
    /// have heard each other for a while, with the host between them.
    void near_the_truth(Seat& viewer, Seat& he, const Doll& body) {
        if (viewer.core.cast.find(he.id)->entity != he.core.me.entity()) return;  // the last one is still leaving
        if (he.stuck_in_tube) return;  // the others see him below it
        for (const Seat* s : {&viewer, &he, seats[0].get()})
            if (s->still || net.now < std::max(s->woke_at, out_until[s->id]) + 1.2) return;
        const Vec3 eyes = body.links[puppet::kHead].point(puppet::kEyes);
        float nearest = 1e9f;
        for (const Seat::Moment& m : he.past)
            if (m.time > net.now - 1.2) nearest = std::min(nearest, distance(m.eyes, eyes));
        CHECK_MSG(he.past.empty() || nearest < 0.4f, "seed %d, %.2f s: player %d is drawn %.2f m beside every place where he was", int(seed), net.now, int(he.id), nearest);
    }

    /// Nothing happens any more: everybody sees everybody as he is.
    void settled() {
        each([&](Seat& viewer) {
            each([&](Seat& he) {
                if (viewer.id == he.id) return;
                const RemotePlayer* seen = viewer.core.cast.find(he.id);
                CHECK_MSG(seen, "seed %d: %d does not know %d", int(seed), int(viewer.id), int(he.id));
                if (!seen) return;
                Doll* body = viewer.scene.body(he.id);
                const bool stands = he.core.me.life() == Life::Alive;
                CHECK_MSG((body != nullptr) == stands, "seed %d: %d %s %d, who is %s", int(seed), int(viewer.id), body ? "sees" : "does not see", int(he.id), stands ? "alive" : "not");
                CHECK(seen->life == he.core.me.life());
                CHECK_MSG(std::fabs(seen->health - (stands ? he.player.health / 100 : 0)) < 0.01f, "seed %d: health %.2f", int(seed), seen->health);
                if (!body) return;
                CHECK(distance(body->links[puppet::kHead].point(puppet::kEyes), he.player.eyes.p) < 0.03f);
                const float legs = legs_of(body->links), own = legs_of(he.core.me.links());
                CHECK_MSG(std::fabs(legs - own) < 0.03f, "seed %d: the legs of %d are %.2f m high at %d, and %.2f for himself", int(seed), int(he.id), legs, int(viewer.id), own);
                for (int h = 0; h < local::kHands; h++) {
                    const float off = most_turned(body->fingers[h], he.player.hand[h].fingers);
                    CHECK_MSG(off < 2.5f, "seed %d: a finger of %d is turned by %.1f degrees at %d", int(seed), int(he.id), off, int(viewer.id));
                }
                // What could not be built twice in a row comes without clothes: better than nobody.
                const bool bare = viewer.scene.failures > 1 && body->outfit == local::Player::no_clothes();
                CHECK_MSG(bare || body->outfit == seen_on(Figure::As::Other, he.player.worn), "seed %d: other clothes", int(seed));
                CHECK(viewer.scene.around[he.id].shapes && viewer.scene.around[he.id].tag);
                CHECK_MSG(body->paint.size() >= he.core.me.wounds(), "seed %d: %d wounds painted of %d", int(seed), int(body->paint.size()), int(he.core.me.wounds()));
                if (he.core.me.wounds() == 0) CHECK_MSG(body->paint.empty(), "seed %d: wounds on who is healed", int(seed));
                CHECK(!body->pale);
            });
            // The game's own figures of him, when he looks at them.
            for (const auto& likeness : viewer.scene.likenesses) {
                if (!likeness->is_open() || !viewer.core.me.paints_my_images()) continue;
                const size_t has = viewer.core.me.wounds(true);
                CHECK_MSG(likeness->skin.size() >= has && (has > 0 || likeness->skin.empty()), "seed %d: %d wounds painted on a figure of the game of %d", int(seed), int(likeness->skin.size()), int(has));
            }
            // One body for each other player, one of my own at most, and corpses. Nothing else, and no work.
            size_t bodies = 0;
            for (const auto& d : viewer.scene.dolls) bodies += d->as == Figure::As::Other && !d->fell;
            size_t others = 0;
            each([&](Seat& he) { others += he.id != viewer.id; });
            CHECK_MSG(bodies == others, "seed %d: %d bodies for %d players", int(seed), int(bodies), int(others));
            CHECK_EQ(viewer.scene.jobs(), size_t(0));
        });
    }
};

}  // namespace coop::bodies
