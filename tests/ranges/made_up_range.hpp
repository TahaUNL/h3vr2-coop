// One machine's copy of a made-up range. It does by itself what the game does (maps/13, sections 2, 3 and 8):
// steel goes down and comes up at the next place, a sheet keeps ten holes, the last hit of a challenge takes the targets
// away before it returns. What a player does here is the game's own code: no word to the mod, except from the hooks. A course
// is set up with the scene's own faults: the time of the last shot of the attempt before stands, the judge goes on with it after a
// retry, what is given back into a hand comes on top of what is in it.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "game/applying.hpp"
#include "game/ranges/core.hpp"
#include "net/random.hpp"
#include "testing.hpp"

namespace range_test {

using namespace coop;
using namespace coop::ranges;
// The lab has the game's own namespace of this name too, and the guards their own Running.
namespace game = coop::game;
using coop::ranges::Running;

enum class Scene : u8 { None, Sniper, Indoor, Practical, Challenges, Lessons };

/// A course of the practical range: how many of each it has.
struct Plan {
    const char* id;
    int paper, forbidden, steel, plates, posts, laid_out;
    bool kit;  // it has something in it
    Vec3 at;
    std::vector<Class> sheets{};  // their order; empty: first those that may be hit
};

class Range final : public Port {
public:
    explicit Range(int machine) : random_(u64(machine) + 77) {}

    Core* core = nullptr;  // for the hooks
    bool is_left = false;  // the world is another one already
    bool of_this_world() override { return !is_left; }

    // ---- the scene

    void build(Scene scene) {
        clear();
        scene_ = scene;
        switch (scene) {
            case Scene::Sniper:
                for (int i = 0; i < 12; i++) {
                    Target t{.cls = Class::Steel, .path = testing::format("BullsEye_Simple (%d)", i), .at = {i < 6 ? 4.0f : -4.0f, 1.2f, -60.0f - 50.0f * float(i % 6)}};
                    targets.push_back(t);
                }
                add_paper("PaperTargetGroup (1)/Target", 10);
                break;
            case Scene::Indoor: add_paper("PaperTargetGroup/Target", 7); break;
            case Scene::Practical:
                for (int i = 0; i < 9; i++)  // two of them have the same name
                    targets.push_back({.cls = Class::Scored, .path = i < 2 ? "OctagonalTarget_NoShoot" : testing::format("OctagonalTarget_Full (%d)", i),
                                       .at = {-47, 19, float(-151 + i)}, .no_shoot = i < 2});
                break;
            case Scene::Challenges: has_runner = true; break;
            case Scene::Lessons:
            case Scene::None: break;
        }
        feet_at = scene == Scene::Practical ? kUp.p : kLobby;
    }

    void clear() {
        targets.clear();
        bulls.clear();
        things.clear();
        challenge_runs = has_runner = false;
        lesson = false;
        scene_ = Scene::None;
        is_left = false;
        dark = false;
        stood = {};
        kept.reset();
        card = false;
    }

    /// In an order of this machine's own, as the game's search gives them.
    std::vector<Found> survey() {
        order_.clear();
        for (int i = 0; i < int(targets.size()); i++) order_.push_back(i);
        for (size_t i = order_.size(); i > 1; i--) std::swap(order_[i - 1], order_[size_t(random_.below(int(i)))]);
        std::vector<Found> found;
        for (size_t i = 0; i < order_.size(); i++) {
            const Target& t = targets[size_t(order_[i])];
            found.push_back({.cls = t.cls, .path = t.path, .at = t.at, .places = places(t), .look = {}});
        }
        return found;
    }

    // ---- targets that are part of the scene

    static constexpr int kSteelPlaces = 3;
    struct Target {
        Class cls = Class::Steel;
        std::string path;
        Vec3 at;
        // Steel. The states of the game: 0 comes up, 1 stands, 2 goes down
        int state = 1, pos_index = 0;
        float lerp = 1;
        bool moved = false;
        int hits = 0;    // heard, whoever has fired
        int steps = 0;   // times it has come up elsewhere
        // Paper, as the game keeps it: a ring
        int stops = 1, stop = 0;
        std::array<Hole, 10> ring{};
        int next = 0, count = 0;
        int added = 0;   // holes since the start, whoever has made them
        // Scored
        bool no_shoot = false, struck = false;
        std::vector<int> best;
    };
    std::vector<Target> targets;
    static u8 places(const Target& t) {
        if (t.cls == Class::Steel) return kSteelPlaces;
        if (t.cls == Class::Paper) return u8(t.stops - 1);
        return t.no_shoot ? 1 : zones(3, 3);
    }

    void hit_steel(int i) {
        Target& t = targets[size_t(i)];
        t.state = 2;
        t.hits++;
    }
    bool stands(int i) const { return targets[size_t(i)].state == 1; }
    Hole shoot_paper(int i, float x, float y, float spread = 0, int bullets = 1) {
        const Hole h = Hole::of({x, y}, spread, 0.5f, bullets);
        add_hole(targets[size_t(i)], h);
        return h;
    }
    void wipe(int i) { targets[size_t(i)].count = targets[size_t(i)].next = 0; }
    void rail(int i, int by) {
        Target& t = targets[size_t(i)];
        t.stop = std::clamp(t.stop + by, 0, t.stops - 1);
    }
    void hit_zones(int i, std::vector<int> zones) {
        Target& t = targets[size_t(i)];
        if (t.no_shoot) {
            t.struck = true;
            return;
        }
        t.best.insert(t.best.end(), zones.begin(), zones.end());
        std::sort(t.best.begin(), t.best.end());
        if (t.best.size() > 2) t.best.resize(2);
    }
    std::vector<Hole> holes(int i) const {
        const Target& t = targets[size_t(i)];
        std::vector<Hole> out;
        for (int k = 0; k < t.count; k++) out.push_back(t.ring[size_t(((t.count < 10 ? 0 : t.next) + k) % 10)]);
        return out;
    }
    Look look_of(int i) const {
        const Target& t = targets[size_t(i)];
        Look look;
        if (t.cls == Class::Steel) {
            const int at = t.state == 2 ? (t.pos_index + 1) % kSteelPlaces : t.pos_index;
            look.place = u8(at == 0 && !t.moved ? 0 : 1 + at);
        } else if (t.cls == Class::Paper) {
            look.place = u8(t.stop);
            for (const Hole& h : holes(i)) look.add(h);
        } else {
            look.place = t.no_shoot ? u8(t.struck) : zones(t.best.empty() ? 0 : t.best[0], t.best.size() < 2 ? 0 : t.best[1]);
        }
        return look;
    }

    bool read(int number, Look& out) override {
        out = look_of(order_[size_t(number)]);
        return true;
    }
    void show(int number, const Look& look, bool hit) override {
        const int i = order_[size_t(number)];
        Target& t = targets[size_t(i)];
        shows++;
        if (!game::Applying::active()) problem("a target changed by the mod outside of Applying");
        if (look == look_of(i)) problem("a target changed to what it is already");
        if (broken == i) return;
        if (t.cls == Class::Steel) {
            if (hit) {
                t.pos_index = (look.place - 1 + kSteelPlaces - 1) % kSteelPlaces;
                t.state = 2;
                t.moved = true;
                t.hits++;
            } else {
                t.pos_index = std::max(look.place - 1, 0);
                t.moved = look.place != 0;
                t.state = 1;
                t.lerp = 1;
            }
        } else if (t.cls == Class::Paper) {
            const std::vector<Hole> before = holes(i);
            t.stop = look.place;
            t.count = look.count;
            t.next = look.count % 10;
            t.ring = look.holes;
            if (look.count > 0 && (before.empty() || !(before.back() == look.holes[size_t(look.count - 1)]))) t.added++;
        } else if (t.no_shoot) {
            t.struck = look.place != 0;
        } else {
            t.best.clear();
            for (int z : {look.place & 3, look.place >> 2})
                if (z) t.best.push_back(z);
        }
    }

    // ---- the timed challenge

    struct Bull {
        Vec3 at;
        bool no_shoot = false, completed = false;
    };
    struct Thing {
        Vec3 at;
        bool given = false;  // by a challenge or a course
        bool carried = false, gun = true, taken = false;  // taken: somebody else has it now
        bool in_hand = false, loose = false;  // carried: in a hand and not on him. loose: laid out by a course
        std::string name;
    };
    static constexpr Vec3 kLobby{0, 0, 1.6f};
    static constexpr Pose kBay{{0, -6, 9.6f}, {}};
    static constexpr Vec3 kTable{-0.43f, -5.26f, 10.51f};
    bool has_runner = false, challenge_runs = false;
    std::string definition;
    std::vector<Bull> bulls;
    u64 made = 0;
    float score = 0, clock = 0, speed = 1;
    std::vector<Result> results;  // that the game has shown and written down here
    std::map<ThingId, Thing> things;

    static int targets_of(const std::string& challenge) { return challenge == "many" ? 30 : challenge == "unknown" ? 0 : 4; }

    void start(const std::string& challenge) {
        reset_runner();
        definition = challenge;
        challenge_runs = true;
        start_group();
        feet_at = kBay.p;
    }
    void retry() {
        const std::string same = definition;
        start(same);
        start(same);
    }
    /// A bullet of this machine's player. `off`: from the middle.
    void hit_bull(int i, Vec3 off = {0.05f, 0, 0}) {
        if (i >= int(bulls.size()) || bulls[size_t(i)].completed) return;
        if (core) core->challenge_target_struck(i, off);
        on_hit(i, off);
    }

    Running running() override {
        Running r;
        r.on = challenge_runs;
        r.made = made;
        r.elapsed = clock;
        r.targets = int(bulls.size());
        for (int i = 0; i < r.targets; i++) r.done |= u64(bulls[size_t(i)].completed) << i;
        return r;
    }
    std::string challenge() override { return definition; }
    void strike(int i, Vec3 off) override {
        if (i >= int(bulls.size()) || bulls[size_t(i)].completed) problem("a target struck that is not there");
        if (game::Applying::foreign()) problem("a hit that nobody gets the credit for");
        else strikes++;
        on_hit(i, off);
    }
    int set_up(std::string_view challenge) override {
        take_down();
        if (challenge == "unknown") return -1;
        definition = challenge;
        sets_up++;
        start_group();
        return int(bulls.size());
    }
    void mark(int i, bool down, bool hit) override {
        if (bulls[size_t(i)].completed == down) problem("a target marked as what it is already");
        bulls[size_t(i)].completed = down;
        heard += hit;
    }
    void take_down() override {
        if (challenge_runs) own_ended++;
        reset_runner();
    }
    bool bay_is_there = true;
    bool bay(Pose& out) override {
        out = kBay;
        return bay_is_there;
    }
    void show_clock(float elapsed) override { shown_clock = elapsed; }
    std::string title(std::string_view challenge) override { return std::string(challenge); }
    void say(const std::string& title, const std::string& text) override { said.push_back(title + ": " + text); }

    // ---- the player

    Body state = Body::Free;
    Vec3 feet_at;
    bool dark = false;
    int jumps = 0;
    Body body() override { return state; }
    Vec3 feet() override { return feet_at; }
    void darken(bool on) override {
        if (dark == on) problem("dark twice, or light twice");
        dark = on;
        dark_for_ = 0;
    }
    void move_to(const Pose& p) override {
        if (!dark && !in_one_go) problem("moved before his eyes");
        feet_at = p.p;
        jumps++;
    }

    // ---- the kit, lessons

    void carried(std::vector<ThingId>& out) override {
        for (const auto& [id, t] : things)
            if (t.carried && (t.gun || t.in_hand)) out.push_back(id);
    }
    void destroy(ThingId id) override {
        if (const auto it = things.find(id); it != things.end() && !it->second.taken) things.erase(it);
    }
    ThingId add_thing(Thing t) {
        things[++last_id_] = t;
        return last_id_;
    }
    bool card = false;    // hangs where the player was when his challenge ended
    void put_card_away() override {
        if (!card) problem("a card put away that is not there");
        if (state != Body::Free) problem("a card put away while he is not free");
        card = false;
        if (stood.on) clean_up();
    }
    bool lesson = false;  // its settings are in force
    bool lesson_runs() override { return lesson; }
    void end_lesson() override {
        if (!lesson) problem("a lesson ended that does not run");
        lesson = false;
    }

    // ---- the game's frame

    void play(double dt) {
        for (Target& t : targets) {
            if (t.cls != Class::Steel) continue;
            if (t.state == 2) {
                t.lerp -= float(dt) * 5;
                if (t.lerp > 0) continue;
                t.lerp = 0;
                t.pos_index = (t.pos_index + 1) % kSteelPlaces;
                t.moved = true;
                t.steps++;
                t.state = 0;
            } else if (t.state == 0) {
                t.lerp += float(dt) * 20;
                if (t.lerp < 1) continue;
                t.lerp = 1;
                t.state = 1;
            }
        }
        if (challenge_runs) clock += float(dt) * speed;
        dark_for_ += dt;
        if (stood.judged) stood.clock += float(dt) * speed;
        if (stood.kit_in > 0 && --stood.kit_in == 0) give_kit();
    }

    // ---- a course of the practical range

    static constexpr Pose kUp{{-57, 19, -149}, {}};
    static inline const std::array<Plan, 3> kPlans{{
        {"house", 4, 2, 2, 0, 2, 0, true, {0, 0, 93}},
        {"table", 2, 0, 1, 0, 0, 3, false, {160, 0, -53}},
        {"wheel", 3, 1, 3, 4, 0, 2, true, {-80, 0, 93}},
    }};
    /// Those of the real game, in the lab.
    static std::deque<Plan>& kMore() {
        static std::deque<Plan> more;
        return more;
    }
    static const Plan* plan_of(std::string_view id) {
        for (const Plan& p : kPlans)
            if (id == p.id) return &p;
        for (const Plan& p : kMore())
            if (id == p.id) return &p;
        return nullptr;
    }
    struct Mark {
        Class cls = Class::Scored;
        std::vector<int> best;  // letters of the best two
        int struck = 0;         // Forbidden: hits; Falls: OnHit
        int falls = 0;          // Falls: how often it was thrown down
        bool down = false, swings = false;
    };
    struct Stood {
        const Plan* plan = nullptr;
        bool on = false, running = false, judged = false, barrier = false;
        int mode = 0, shots = 0, outside = 0, kit_in = 0;
        float clock = 0, last_shot = 0;
        std::vector<Mark> marks;
        bool open[2] = {}, my_hand[2] = {};
        int sets = 0;  // laid out for others
    } stood;
    bool in_the_menu = false;  // "Restart Challenge" and "Return To Menu" are in the pause menu
    bool up = false;           // he has chosen the second one, and has been in no course since then
    u64 made_courses = 0;
    /// What the game has written down at the start of a course (ChallengesHelper), and what the mod has.
    using State = std::vector<Thing>;
    std::optional<State> helper, kept;
    std::set<const Plan*> cleared;  // set up since they were cleared away last
    std::string kept_name;
    int judged_here = 0, set_ups = 0;
    std::vector<Course> course_results;  // that the game has shown and written down here
    bool in_one_go = false;              // the feature was switched off: nothing is done in the dark then
    int target_error = 0;                // another version of the game has more of them

    State write_down() const {
        State s;
        for (const auto& [id, t] : things)
            if (t.carried && !t.taken) s.push_back(t);
        return s;
    }
    /// Player.RestoreState: what is in the slots is destroyed, what is in the hands is not.
    void restore(const State& s) {
        std::erase_if(things, [](const auto& t) { return t.second.carried && !t.second.in_hand && !t.second.taken; });
        for (const Thing& t : s) {
            if (t.in_hand && std::any_of(things.begin(), things.end(), [&](const auto& o) { return o.second.in_hand && o.second.carried && !o.second.taken && o.second.name == t.name; }))
                problem("twice in his hands: " + t.name);
            add_thing(t);
        }
    }
    /// PracticalShootingChallenge.Setup and its hooks.
    void set_up_stock(const Plan& p, int mode, bool lays_out) {
        if (core) core->course_sets_up(true);
        goes_ = false;
        std::erase_if(things, [&](const auto& t) { return t.second.loose && !t.second.taken; });  // SpawnedItems of the attempt before
        stood.plan = &p;
        stood.sets = 0;
        up = false;
        stood.on = stood.barrier = true;
        stood.running = false;
        stood.shots = stood.outside = 0;
        stood.mode = mode;
        stood.marks.clear();
        for (int i = 0; i < p.paper + p.forbidden; i++) stood.marks.push_back({.cls = !p.sheets.empty() ? p.sheets[size_t(i)] : i < p.paper ? Class::Scored : Class::Forbidden});
        for (int i = 0; i < p.steel + p.plates; i++) stood.marks.push_back({.cls = Class::Falls});
        cleared.insert(&p);
        sweep(p);
        stood.kit_in = 5;
        for (int i = 0; lays_out && i < p.laid_out; i++) add_thing({.at = p.at + Vec3{0, 1, 5}, .loose = true, .name = "laid out " + std::to_string(i)});
        made_courses++;
        set_ups++;
        if (core) core->course_sets_up(false);
    }
    /// ResetPlayerKit.
    void sweep(const Plan& p) {
        asked_ = &p;
        if (core && !core->kit_reset(cleared.contains(&p))) return;
        std::erase_if(things, [](const auto& t) { return t.second.gun; });
    }
    void give_kit() {
        if (stood.mode == 1) {
            if (stood.plan->kit) {
                std::erase_if(things, [](const auto& t) { return t.second.carried && !t.second.in_hand && !t.second.taken; });
                for (const char* what : {"kit gun", "kit magazine"}) add_thing({.given = true, .carried = true, .name = what});
            }
        } else if (open_carry) {
            restore(*open_carry);
        } else {
            problem("nothing was written down for a course with his own guns");
        }
        std::vector<ThingId> now;
        carried(now);
        if (core) core->kit_given(now);
        if (kept) open_carry.reset();  // of the mod's
    }
    std::optional<State> open_carry;
    /// The panel of the range, of the host.
    void choose(const char* id, int mode) {
        if (core && !core->may(Wish::Course)) return;
        if (distance(feet_at, kUp.p) < 20) {
            if (!helper) helper = write_down();
            if (mode == 0) open_carry = write_down();
        }
        set_up_stock(*plan_of(id), mode, true);
        feet_at = stood.plan->at;
        card = false;
    }
    void choose_again() {
        choose(stood.plan->id, stood.mode);
        choose(stood.plan->id, stood.mode);
    }
    /// Both hands on the panel, and away.
    void start_course() {
        if (!stood.barrier || (core && core->who() == Who::Guest)) return;
        stood.running = stood.judged = true;
        stood.clock = 0;
        stood.barrier = false;
    }
    /// One shot of this machine's player. `letter`: 1 A, 2 C, 3 D.
    void fire(int mark = -1, int letter = 1, bool outside = false) {
        if (stood.running) {
            stood.shots++;
            stood.outside += outside;
            stood.last_shot = stood.clock;
        }
        if (mark < 0) return;
        Mark& m = stood.marks[size_t(mark)];
        if (m.cls == Class::Scored) add_letter(m, letter);
        else m.struck++;
        if (m.cls == Class::Falls && !std::exchange(m.down, true)) m.falls++;
    }
    /// Too low: the steel rings and stands.
    void graze(int mark) {
        fire();
        stood.marks[size_t(mark)].struck++;
    }
    /// How many bullets the game takes for having met something that falls.
    int struck() const {
        int all = 0;
        for (const Mark& m : stood.marks) all += m.cls == Class::Falls ? m.struck : 0;
        return all;
    }
    /// "Return To Menu". The game makes it dark, puts him into the lobby, and gives him what it has written down of him itself.
    void return_to_menu() {
        feet_at = kUp.p;
        up = true;
        if (helper) restore(*helper);
        in_one_go = true;
        if (core) core->gone_up();
        in_one_go = false;
    }
    /// EndChallenge.
    void press_end() {
        if (!stood.on) return;
        stood.running = false;
        if (core && core->course_borrowed()) {
            core->course_ends_here();
            return;
        }
        if (core && !core->course_may_end()) return;
        if (stood.last_shot == 0 && time_forgotten_) stood.last_shot = std::max(stood.clock, 0.01f);
        Course c;
        c.phase = Course::Phase::Completed;
        c.course = stood.plan->id;
        c.points = points();
        c.elapsed = stood.last_shot;
        const float factor = c.elapsed > 0 ? float(c.points) / c.elapsed : 0;
        c.medal = factor > 6 ? 3 : factor > 4 ? 2 : factor > 2 ? 1 : 0;
        course_results.push_back(c);
        if (core) core->challenge_ended({true, c.elapsed, c.points, c.medal}, true);
        stood.judged = false;
        card = true;
    }
    int points() const {
        int sum = -10 * stood.outside;
        for (const Mark& m : stood.marks) {
            if (m.cls == Class::Scored) {
                for (size_t i = 0; i < 2; i++) sum += i < m.best.size() ? (m.best[i] == 1 ? 5 : m.best[i] == 2 ? 3 : 1) : -10;
            } else if (m.cls == Class::Forbidden) {
                sum -= 10 * m.struck;
            } else {
                sum += m.down ? 5 : -10;
            }
        }
        return sum;
    }
    /// He dies while it runs.
    void fail_course() {
        stood.judged = false;
        if (core) core->challenge_ended({}, true);
        card = true;
    }
    /// The card has gone: everything goes, and he has what he had before.
    void clean_up() {
        const Plan* const standing = stood.on ? stood.plan : nullptr;
        for (const Plan& p : kPlans) disable(p, standing == &p);
        for (const Plan& p : kMore()) disable(p, standing == &p);
        if (helper) restore(*helper);
        helper.reset();
        feet_at = kUp.p;
    }
    void disable(const Plan& p, bool stands) {
        // All fifteen are told to go, one after the other, and the first one opens the hands.
        if (core && !cleared.empty() && !std::exchange(goes_, true)) core->course_goes();
        for (auto& [id, t] : things)
            if (t.in_hand && t.carried) t.in_hand = t.carried = false, t.at = feet_at;  // both hands open
        sweep(p);
        cleared.erase(&p);
        if (!stands) return;
        std::erase_if(things, [](const auto& t) { return t.second.loose && !t.second.taken; });
        const float old = stood.last_shot;
        stood = {};
        stood.last_shot = old;
    }
    void hand(int post, bool on) {
        if (stood.my_hand[post] == on) return;
        stood.my_hand[post] = on;
        stood.open[post] = on;
    }
    void hand_forced_open(int post) { stood.my_hand[post] = false; }

    Standing standing() override {
        Standing s;
        if (!stood.on) return s;
        s.there = true;
        s.made = made_courses;
        s.mode = u8(stood.mode);
        s.targets = int(stood.marks.size()) + target_error;
        s.posts = stood.plan->posts;
        s.barrier = stood.barrier;
        s.running = stood.running;
        s.judged = stood.judged;
        s.elapsed = stood.clock;
        s.last_shot = stood.last_shot;
        s.laid_out = stood.sets > 0;
        return s;
    }
    std::string course() override { return stood.plan->id; }
    std::vector<Found> course_targets() override {
        std::vector<Found> found;
        for (const Mark& m : stood.marks) found.push_back({.cls = m.cls, .places = m.cls == Class::Falls ? u8(1) : m.cls == Class::Forbidden ? u8(255) : zones(3, 3)});
        return found;
    }
    struct OnCourse final : TargetPort {
        Range& r;
        explicit OnCourse(Range& range) : r(range) {}
        bool read(int n, Look& out) override {
            out = {};
            if (n >= int(r.stood.marks.size())) return false;
            const Mark& m = r.stood.marks[size_t(n)];
            if (m.cls == Class::Scored) out.place = zones(m.best.empty() ? 0 : m.best[0], m.best.size() < 2 ? 0 : m.best[1]);
            else out.place = m.cls == Class::Forbidden ? u8(m.struck) : u8(m.down && !m.swings);
            return true;
        }
        void show(int n, const Look& look, bool) override {
            Mark& m = r.stood.marks[size_t(n)];
            r.shows++;
            if (!game::Applying::active()) r.problem("a target of a course changed by the mod outside of Applying");
            if (m.cls == Class::Scored) {
                m.best.clear();
                for (int z : {look.place & 3, look.place >> 2})
                    if (z) m.best.push_back(z);
            } else if (m.cls == Class::Forbidden) {
                m.struck = look.place;
            } else {
                if (m.down && look.place) r.problem("steel thrown down that lies there");
                m.down = look.place != 0;
                m.swings = false;
                m.falls += look.place != 0;
            }
        }
    } on_course_{*this};
    TargetPort& on_course() override { return on_course_; }
    bool start_room(std::string_view id, Pose& out) override {
        const Plan* p = plan_of(id);
        if (p) out = {p->at, {}};
        return p != nullptr;
    }
    bool hand_on(int post) override { return stood.my_hand[post]; }
    void shutter(int post, bool open) override { stood.open[post] = open; }
    void forget_last_shot() override {
        stood.last_shot = 0;
        time_forgotten_ = true;
    }
    void lay_out(int nth) override {
        stood.sets++;
        for (int i = 0; i < stood.plan->laid_out; i++)
            add_thing({.at = stood.plan->at + Vec3{0.15f * float(nth), 1, 5}, .loose = true, .name = "laid out " + std::to_string(i)});
    }
    void count_shots(const ShotCount& shots, float last) override {
        if (!stood.judged) problem("a shot counted in a course that is over");
        stood.shots += shots.fired;
        stood.outside += shots.outside;
        stood.last_shot = last;
        for (Mark& m : stood.marks)
            if (m.cls == Class::Falls) {
                m.struck += shots.struck;
                break;
            }
    }
    void put_clock(float elapsed) override {
        if (elapsed < stood.clock) problem("the clock was put back");
        stood.clock = elapsed;
    }
    void end_course() override {
        if (game::Applying::foreign() || !game::Applying::active()) problem("nobody gets the medal of a course");
        press_end();
    }
    int asks = 0;                // how often his hands were asked for
    int not_his_for = 0;         // so many times what he holds is not his
    bool hands_are_mine() override {
        asks++;
        return not_his_for <= 0 || not_his_for-- <= 0;
    }
    void open_hands_of_others() override {
        for (auto& [id, t] : things)
            if (t.in_hand && t.taken) t.in_hand = t.carried = false;
    }
    bool save_me() override {
        if (kept) problem("written down twice");
        kept = write_down();
        return std::any_of(kept->begin(), kept->end(), [](const Thing& t) { return t.gun; });
    }
    void give_me_back() override {
        if (!in_the_dark("given back")) return;
        if (!kept) return problem("nothing to give back");
        restore(*kept);
        kept.reset();
        open_carry.reset();
    }
    void forget_me() override {
        kept.reset();
        if (!helper) open_carry.reset();
    }
    int set_up_course(std::string_view id, u8 mode) override {
        if (game::Applying::active()) problem("the kit of a course belongs to somebody else");
        if (!in_the_dark("set up")) return -1;
        const Plan* p = plan_of(id);
        if (!p) return -1;
        if (stood.on) problem("a course set up before the last one has gone");
        if (mode == 0) open_carry = kept;
        set_up_stock(*p, mode, false);
        return int(stood.marks.size()) + target_error;
    }
    void put_down_course() override {
        if (!in_the_dark("put down")) return;
        disable(*stood.plan, true);
    }
    void call_off_own_course() override {
        if (!in_the_dark("called off")) return;
        clean_up();
    }
    void open_barrier() override {
        if (!stood.barrier) problem("a barrier opened that is open");
        stood.barrier = false;
    }
    void let_run(bool on) override { stood.running = on; }
    ShotCount shots() override { return {stood.shots, stood.outside, struck()}; }
    void judge() override { judged_here++; }
    Pose way_back() override { return kUp; }
    void pause_menu(bool on) override { in_the_menu = on; }
    void lying_about(std::vector<ThingId>& out) override {
        for (const auto& [id, t] : things)
            if (!t.carried && !t.taken && t.gun && !t.loose && distance(t.at, asked_->at) < 45) out.push_back(id);
    }

    Scene scene() const { return scene_; }
    void problem(std::string text) { problems.push_back(std::move(text)); }

    int broken = -1;  // the game does not make this target look as it is told
    int shows = 0, strikes = 0, sets_up = 0, own_ended = 0, heard = 0;
    float shown_clock = -1;
    std::vector<std::string> said, problems;

private:
    static void add_letter(Mark& m, int letter) {
        m.best.push_back(letter);
        std::sort(m.best.begin(), m.best.end());
        if (m.best.size() > 2) m.best.resize(2);
    }
    bool in_the_dark(const char* what) {
        // Going black takes a quarter of a second.
        if ((!dark || dark_for_ < 0.2) && !in_one_go) problem(std::string("before his eyes: ") + what);
        return true;
    }
    const Plan* asked_ = nullptr;
    bool goes_ = false;
    double dark_for_ = 0;
    bool time_forgotten_ = false;

    void add_paper(const char* path, int stops) { targets.push_back({.cls = Class::Paper, .path = path, .at = {1, 1, 1}, .stops = stops}); }

    static void add_hole(Target& t, const Hole& h) {
        t.ring[size_t(t.next)] = h;
        t.next = (t.next + 1) % 10;
        t.count = std::min(t.count + 1, 10);
        t.added++;
    }

    void start_group() {
        bulls.clear();
        for (int i = 0; i < targets_of(definition); i++) bulls.push_back({.at = {float(i), 1, 20}, .no_shoot = definition == "many" && i >= 26});
        made = ++last_made_;
        add_thing({.at = core ? core->give_out_at(kBay, kTable) : kTable, .given = true});
    }
    void reset_runner() {
        std::erase_if(things, [](const auto& t) { return t.second.given && !t.second.taken; });
        bulls.clear();
        challenge_runs = false;
        score = clock = 0;
    }
    /// ConfigurableRespawningBullseye.OnHit and what hangs on it.
    void on_hit(int i, Vec3 off) {
        bulls[size_t(i)].completed = true;
        if (!challenge_runs) return;
        if (bulls[size_t(i)].no_shoot) {
            reset_runner();
            results.push_back({});
            if (core) core->challenge_ended(results.back());
            return;
        }
        score += 100 - std::round(length(off) * 100);
        if (!std::all_of(bulls.begin(), bulls.end(), [](const Bull& b) { return b.completed || b.no_shoot; })) return;
        const int bonus = int(10 * std::max(60 - clock, 0.0f));
        results.push_back({true, clock, i32(score) + bonus, 2});
        challenge_runs = false;
        if (core) core->challenge_ended(results.back());
        reset_runner();
    }

    net::Random random_;
    Scene scene_ = Scene::None;
    std::vector<int> order_;
    u64 last_made_ = 0;
    ThingId last_id_ = 0;
};

}  // namespace range_test
