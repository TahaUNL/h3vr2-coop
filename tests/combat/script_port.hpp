// One machine whose game and network are a script: what it answers is set by the test, what the core asks of it is
// written down.
#pragma once

#include <cmath>
#include <functional>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include "game/applying.hpp"
#include "game/combat/core.hpp"
#include "game/schema.hpp"
#include "testing.hpp"

namespace coop::combat {

struct Sent {
    rep::EntityId about;
    rep::EventKind kind;
    std::vector<u8> bytes;
    rep::Audience to;
    rep::Delivery how;

    template <class M>
    M as() const {
        M m;
        CHECK_MSG(decode(bytes, m), "the core has sent something unreadable");
        return m;
    }
};

class ScriptPort final : public Port {
public:
    explicit ScriptPort(int self = 1) : me(rep::PeerId(self)) {}

    // ---- the script
    rep::PeerId me;
    double time = 100, delay = 0.1;            // host time; how far behind the others are shown
    std::map<i32, Struck> colliders;
    bool alive = true;
    bool friendly = true;                      // friendly fire is on
    bool wall = false;                         // between everybody
    std::array<bool, 4> hittable{true, true, true, true};
    // My player stands upright at the origin, his eyes above it, and looks along z: the game's boxes, and his body as the others see him.
    Vec3 eyes{0, 1.6f, 0};
    float room_floor = 0;
    puppet::Links body = puppet::body_links({{{0, 1.6f, 0}, {}}, 0, 0});
    std::array<Vec3, 2> hands{Vec3{-1, 1, 0}, Vec3{1, 1, 0}};
    /// He is somewhere else, looks elsewhere, crouches: body and boxes as the game and the others have them.
    void stand(const Pose& head, float feet = 0, float yaw = 0) {
        eyes = head.p;
        look = head.q;
        body = puppet::body_links({head, feet, yaw});
    }
    Quat look;
    Pose other_body;                           // all links and parts of the others, but for their hands
    std::array<Vec3, 2> other_hands{Vec3{-9, 0, 0}, Vec3{9, 0, 0}};
    Weapon in_use{kNoItem, 0};
    rep::EntityId in_his_hand = rep::kNoEntity;  // the item with which he strikes
    bool lost = false;                           // and it is somebody else's by now
    u8 with_his_fist = 0;
    bool bare = false;  // the last that was called or credited: nobody is named
    std::function<led::Stroke(u8 fist)> of_his_fist;
    std::function<led::Stroke(rep::EntityId thing, double said, double waited)> of_the_copy;  // what stands here of a guest's weapon; none: nothing
    bool muzzle_shown = true;
    Vec3 shown_muzzle{0.1f, 0, 0};
    bool hook_works = true;                    // Ballistics.Spawn tells the core
    int explosion_not_ready = 0;
    std::array<bool, 4> links{true, true, true, true};
    bool enemy_exists = true, drone_exists = true;
    float weakens_to = 1;                      // what resist() leaves; 0: ignores the hit
    bool enemy_alive = true;
    Stick weapon_at{{50, 0, 0}, {50, 1, 0}, 0.1f};
    bool blade_shown = true;
    int throws = 0;                            // so many of the next hits throw
    Flight real_one;                           // of what an enemy has launched here
    bool in_my_hand = false;                   // I have gripped it
    bool real_one_gone = false;

    // ---- what has happened
    std::vector<Sent> sent;
    std::vector<std::string> log;
    std::vector<PlayerHit::Bullets> hits;
    std::vector<PlayerHit::Blow> blows;
    std::vector<Box> boxes;                    // of both, in the order in which they came
    struct Really {
        Vec3 told;
        Part part;
        Vec3 at;
    };
    std::vector<Really> really;
    std::vector<Culprit> culprits;
    std::vector<Blast> blasts;
    std::vector<rep::PeerId> last_hands;  // in whose each of them has been last
    rep::PeerId last_hand = rep::kNoPeer;
    std::vector<puppet::Hit> calls;
    std::vector<DroneHit> drone_hits;
    std::vector<EnemyHit::Push> pushes;
    std::vector<puppet::Mark> my_marks;
    std::vector<Vec3> fired_from, fired_at;    // the muzzle, the velocity
    std::vector<float> credited;
    std::vector<u64> fired;
    std::vector<Flight> flights;
    Core* core = nullptr;

    int count(const std::string& what) const {
        int n = 0;
        for (const std::string& l : log) n += l.rfind(what, 0) == 0;
        return n;
    }
    std::vector<Sent> take(rep::EventKind kind) {
        std::vector<Sent> out;
        for (const Sent& s : sent)
            if (s.kind == kind) out.push_back(s);
        std::erase_if(sent, [&](const Sent& s) { return s.kind == kind; });
        return out;
    }

    // ---- Port
    rep::PeerId self() const override { return me; }
    double host_time() const override { return time; }
    double playback(rep::PeerId) const override { return time - delay; }
    bool friendly_fire() const override { return friendly; }
    bool send(rep::EntityId about, rep::EventKind kind, Bytes b, rep::Audience to, rep::Delivery how) override {
        if (to.to == rep::Audience::To::Peer && to.peer == me) return false;
        sent.push_back({about, kind, {b.begin(), b.end()}, to, how});
        return true;
    }
    Struck what_is(i32 collider) override {
        log.push_back("what_is");
        return colliders[collider];
    }
    bool wake(i32) override {
        log.push_back("wake");
        return true;
    }
    bool can_be_hit(rep::PeerId p) const override { return hittable[p]; }
    bool part_pose(rep::PeerId, Part part, Pose& out) const override {
        out = other_body;
        if (part == Part::LeftHand) out.p = other_hands[0];
        if (part == Part::RightHand) out.p = other_hands[1];
        return true;
    }
    Weapon weapon(::game::Component*) override { return in_use; }
    rep::EntityId item_of(::game::Component*) override { return in_his_hand; }
    bool is_mine(rep::EntityId) const override { return !lost; }
    u8 fist(::game::Component*) const override { return with_his_fist; }
    led::Stroke stroke(rep::EntityId thing, u8 fist, rep::EntityId, rep::PeerId, double said, double waited) override {
        if (fist != 0) return of_his_fist ? of_his_fist(fist) : led::Stroke::Counts;
        return of_the_copy ? of_the_copy(thing, said, waited) : led::Stroke::Counts;
    }
    bool in_play() const override { return alive; }
    Vec3 my_eyes() const override { return eyes; }
    puppet::Links my_links() const override { return body; }
    float my_height() const override { return puppet::kStandingEyes; }
    Vec3 my_hand(int h) const override { return hands[size_t(h)]; }
    Shape my_box(Box box) const override {  // Player.Update_Hitboxes
        if (box == Box::Head) return {{eyes, look}, 0};
        if (box != Box::Torso) return {{hands[box == Box::RightHand], {}}, 0};
        const Vec3 ahead = look * Vec3{0, 0, 1};
        return {{{eyes.x, room_floor, eyes.z}, axis_angle({0, 1, 0}, std::atan2(ahead.x, ahead.z))}, eyes.y - room_floor - 0.15f};
    }
    bool in_sight(Vec3, Vec3) const override { return !wall; }
    bool muzzle(rep::EntityId, int, Vec3& out) override {
        out = shown_muzzle;
        return muzzle_shown;
    }
    void show_shot(const Shot&, rep::EntityId, rep::PeerId) override { log.push_back("show_shot"); }
    u64 fire(const Shot&, Vec3 at, Vec3 v, const Culprit& c) override {
        CHECK(game::Applying::foreign());
        fired_from.push_back(at);
        fired_at.push_back(v);
        culprits.push_back(c);
        const u64 id = 5000 + fired.size();
        fired.push_back(id);
        if (hook_works) core->projectile_made(id, v);
        return id;
    }
    i32 launch(const Shot& s) override {
        log.push_back("launch");
        flights.push_back(s.flight);
        return 77;
    }
    void move_launched(i32 copy, const Flight& f) override {
        log.push_back("move " + std::to_string(copy));
        flights.push_back(f);
    }
    bool flight_of(i32, Flight& out) override {
        out = real_one;
        return !real_one_gone;
    }
    void remove_launched(i32 copy) override { log.push_back("remove " + std::to_string(copy)); }
    bool holds_launched(i32) override { return in_my_hand; }
    void let_go_of_launched(i32 copy) override {
        log.push_back("let go " + std::to_string(copy));
        in_my_hand = false;
    }
    void free_launched(i32 copy) override { log.push_back("free " + std::to_string(copy)); }
    void noise(Vec3, rep::PeerId, bool, bool) override { log.push_back("noise"); }
    void explosion_coming(rep::EntityId thing) override { log.push_back("coming " + std::to_string(thing)); }
    rep::PeerId last_in_hand(rep::EntityId) override { return last_hand; }
    bool explode(const Blast& b, const Culprit& c, rep::PeerId whose) override {
        CHECK(game::Applying::foreign());
        if (explosion_not_ready > 0) {
            explosion_not_ready--;
            return false;
        }
        culprits.push_back(c);
        blasts.push_back(b);
        last_hands.push_back(whose);
        log.push_back("explode");
        return true;
    }
    void crush(const Capsule&, rep::PeerId) override { log.push_back("crush"); }
    void painted(rep::EntityId, std::span<const puppet::Mark> m) override { log.push_back("painted enemy " + std::to_string(m.size())); }
    void painted(rep::PeerId, std::span<const puppet::Mark> m) override { log.push_back("painted player " + std::to_string(m.size())); }

    void spare_me(float) override { log.push_back("spare"); }
    void really_hit(Vec3 told, Part part, Vec3 at) override { really.push_back({told, part, at}); }
    Harm hit_me(Box box, const PlayerHit::Bullets& b, const Culprit& c) override {
        CHECK(!game::Applying::active());  // it is my own misfortune
        if (throws > 0) {
            throws--;
            throw std::runtime_error("the game has thrown");
        }
        hits.push_back(b);
        boxes.push_back(box);
        culprits.push_back(c);
        return {100, 90, false};
    }
    Harm strike_me(Box box, const PlayerHit::Blow& b, const Culprit& c, std::span<const puppet::Mark> marks) override {
        blows.push_back(b);
        boxes.push_back(box);
        culprits.push_back(c);
        log.push_back("strike_me with " + std::to_string(marks.size()) + " marks");
        return {50, 0, true};
    }
    void mark_me(std::span<const puppet::Mark> m) override { my_marks.insert(my_marks.end(), m.begin(), m.end()); }
    void strain_me(int link, float, float) override { log.push_back("strain " + std::to_string(link)); }
    bool enemy_here(rep::EntityId) override { return enemy_exists; }
    bool link_here(rep::EntityId, int link) override { return links[size_t(link)]; }
    bool resist(rep::EntityId, const Culprit&, puppet::Hit& h) override {
        for (float puppet::Hit::*n : {&puppet::Hit::amount, &puppet::Hit::integrity, &puppet::Hit::mustard, &puppet::Hit::bleeding}) h.*n *= weakens_to;
        return weakens_to > 0;
    }
    void call(rep::EntityId enemy, const Culprit& c, const puppet::Hit& h) override {
        CHECK(game::Applying::foreign());
        calls.push_back(h);
        log.push_back("call " + std::to_string(int(h.leaf)));
        bare = c.bare;
        if (h.leaf == puppet::Leaf::TookDamage && enemy_alive) core->damage_by(c.player, enemy, h.amount, c.bare);
    }
    void paint(rep::EntityId, const puppet::Mark&) override { log.push_back("paint"); }
    void hit_weapon(rep::EntityId enemy, int hand, float joules) override {
        CHECK(game::Applying::foreign());
        log.push_back("weapon of " + std::to_string(enemy) + " in " + std::to_string(hand) + " " + std::to_string(int(joules)));
    }
    void push(rep::EntityId enemy, int what, Vec3 push, Vec3 turn) override {
        CHECK(game::Applying::foreign());
        log.push_back("push " + std::to_string(enemy) + " at " + std::to_string(what));
        pushes.push_back({push, turn});
    }
    bool piece_pose(rep::EntityId, int, Pose& out) override {
        out = {{10, 0, 0}, axis_angle({0, 1, 0}, 1)};
        return drone_exists;
    }
    void hit_drone(rep::EntityId, const DroneHit& h, const Culprit&) override { drone_hits.push_back(h); }
    void credit_damage(rep::EntityId, float amount, bool by_hand) override {
        CHECK(game::Applying::active() && !game::Applying::foreign());
        bare = by_hand;
        credited.push_back(amount);
    }
    bool blade(rep::EntityId, Item, Stick& out) override {
        out = weapon_at;
        return blade_shown;
    }
    void blade_sound(rep::EntityId, Item) override { log.push_back("blade_sound"); }
};

/// A core on its script, already in a session.
struct Desk {
    ScriptPort port;
    Core core;

    explicit Desk(int self = 1) : port(self), core(port, 1000) {
        port.core = &core;
        core.session_started();
        frame(0);
    }
    void frame(double dt = 1.0 / 72, bool tick = true) {
        port.time += dt;
        core.update(port.time);
        core.late(tick);
    }
    template <class M>
    void receive(rep::PeerId from, rep::EventKind kind, const M& m, rep::EntityId about = rep::kNoEntity, double age = 0.05) {
        std::vector<u8> b;
        encode(m, b);
        core.event(about, kind, b, from, port.time - age);
    }
};

}  // namespace coop::combat
