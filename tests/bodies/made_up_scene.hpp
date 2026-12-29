// A scene that is not there: figures, shapes and tags as plain data, a work queue, and strict rules about what may
// be asked of them. A broken rule is a failed test.
#pragma once

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "game/bodies/port.hpp"
#include "helpers.hpp"

namespace coop::bodies {

class MadeUpScene;

/// What stands there.
struct Doll {
    Figure::As as = Figure::As::Other;
    rep::PeerId peer = rep::kNoPeer;
    int steps_left = 0;
    bool built = false, visible = false, pale = false, gone = false, fell = false, solid = true;
    bool posed = false;  // since it was shown last
    Outfit outfit = local::Player::no_clothes();
    puppet::Links links{};
    Pose wrists[2];
    local::Fingers fingers[2]{};
    puppet::Motions motions{};
    std::vector<puppet::Mark> paint;
    int splashes = 0, wipes = 0;
    float bleeds = 0;
    u8 burst = 0, severed = 0, shot_off = 0;
    std::vector<puppet::Hit> hits;
    double born = 0;
};

/// One of the figures that the game draws of my player itself: in the menu on his wrist, behind the glass of the hub. It sleeps until he has looked at it once.
class MadeUpLikeness final : public Likeness {
public:
    explicit MadeUpLikeness(bool behind_the_glass) : glass_(behind_the_glass) {}
    void open(bool on) { open_ = on, awake_ |= on; }
    bool is_open() const { return open_; }

    std::vector<puppet::Mark> skin;
    int wipes = 0, asked = 0;

    bool seen() override { return asked++, open_; }
    bool begun() override { return awake_; }
    bool mirrored() const override { return glass_; }
    void wipe() override {
        CHECK_MSG(awake_, "somebody touches a figure that sleeps");
        skin.clear();
        wipes++;
    }
    void paint(const puppet::Mark& mark, bool) override {
        CHECK_MSG(awake_, "somebody paints on a figure that sleeps");
        skin.push_back(mark);
    }
    void bleed(const puppet::Mark&, float) override {}

private:
    bool glass_, open_ = false, awake_ = false;
};

class MadeUpScene final : public Stage {
public:
    explicit MadeUpScene(u64 seed) : random(seed) { steps.reserve(4096), new_likenesses(); }

    Random random;
    double now = 0;
    // What can go wrong. Chances per call.
    double step_fails = 0, call_fails = 0;
    bool no_figures = false;  // a scene without AIManager
    int steps_per_frame = 3;
    int most_steps = 8;
    std::set<std::string> forbidden_clothes_fail;

    std::vector<std::shared_ptr<Doll>> dolls;  // those that exist
    int built = 0, removed = 0, failures = 0;
    int touched = 0;  // raised by everything that changes the scene
    bool scripts_have_run = false;  // of the game, in this frame

    struct Around {
        bool shapes = false, boxes = false, tag = false;
        HitShapes hit;
        GameBoxes box;
        Blocker blocker;
        Tag tagged;
    };
    std::map<rep::PeerId, Around> around;
    std::set<rep::PeerId> hidden;
    std::map<rep::PeerId, scene::Birth> births;
    std::map<rep::EntityId, std::pair<rep::PeerId, Pose>> items;
    Held held[2];
    std::optional<Mirror> glass;
    std::vector<std::pair<std::string, std::string>> said;  // to my player
    /// Of others, as they are heard here.
    struct Step {
        double time;
        Vec3 at;
        float intensity, pitch;
    };
    std::vector<Step> steps;
    /// Of my own player, for the ears of the others.
    struct Cry {
        double time;
        rep::EntityId from;
        Vec3 head;
        bool dying;
    };
    std::vector<Cry> cries;
    bool ground = true;       // below everybody's feet
    int asked_for_ground = 0;
    std::optional<HitShapes> mine;       // what bullets meet of my player
    rep::EntityId i_am = rep::kNoEntity;  // whose they are

    /// The game's own figures of my player. They come with the scene.
    std::vector<std::unique_ptr<MadeUpLikeness>> likenesses;
    void new_likenesses() {
        listed_.clear(), likenesses.clear();
        for (const bool mirrored : {false, true}) listed_.push_back(likenesses.emplace_back(std::make_unique<MadeUpLikeness>(mirrored)).get());
    }

    // ---- for the tests
    MadeUpLikeness& wrist() const { return *likenesses[0]; }
    MadeUpLikeness& behind_the_glass() const { return *likenesses[1]; }
    std::vector<Doll*> of(rep::PeerId peer, Figure::As as) const {
        std::vector<Doll*> found;
        for (const auto& d : dolls)
            if (d->peer == peer && d->as == as) found.push_back(d.get());
        return found;
    }
    /// His body, if it is to be seen.
    Doll* body(rep::PeerId peer) const {
        Doll* seen = nullptr;
        for (Doll* d : of(peer, Figure::As::Other))
            if (d->visible && !d->fell) {
                CHECK_MSG(!seen, "two bodies of player %d are to be seen", int(peer));
                seen = d;
            }
        return seen;
    }
    std::vector<Doll*> corpses() const {
        std::vector<Doll*> found;
        for (const auto& d : dolls)
            if (d->fell) found.push_back(d.get());
        return found;
    }
    /// The work queue of the mod.
    void run_jobs() {
        for (int i = 0; i < steps_per_frame && !jobs_.empty(); i++) {
            auto next = std::max_element(jobs_.begin(), jobs_.end(), [](const Job& a, const Job& b) { return a.urgency < b.urgency; });
            const u32 id = next->id;
            bool done = true;
            running_ = id;
            try {
                done = next->step();
            } catch (...) {
                failures++;
            }
            running_ = 0;
            if (done) std::erase_if(jobs_, [&](const Job& j) { return j.id == id; });
        }
    }
    size_t jobs() const { return jobs_.size(); }

    // ---- Stage
    std::unique_ptr<Figure> figure(Figure::As as, rep::PeerId peer, rep::EntityId) override;
    u32 work(const char*, float urgency, std::function<bool()> step) override {
        jobs_.push_back({++last_job_, urgency, std::move(step)});
        return last_job_;
    }
    void hurry(u32 job, float urgency) override {
        for (Job& j : jobs_)
            if (j.id == job) j.urgency = urgency;
    }
    void cancel(u32 job) override {
        CHECK_MSG(job != running_, "a job was cancelled from inside its own step");
        std::erase_if(jobs_, [&](const Job& j) { return j.id == job; });
    }
    bool working(u32 job) override {
        return std::any_of(jobs_.begin(), jobs_.end(), [&](const Job& j) { return j.id == job; });
    }
    void shapes(rep::PeerId p, rep::EntityId, const HitShapes* s) override {
        may_fail();
        around[p].shapes = s != nullptr;
        if (s) around[p].hit = *s;
    }
    void boxes(rep::PeerId p, const GameBoxes* b) override {
        around[p].boxes = b != nullptr;
        if (b) around[p].box = *b;
    }
    void my_shapes(rep::EntityId entity, const HitShapes* s) override {
        i_am = entity;
        mine = s ? std::optional(*s) : std::nullopt;
    }
    void block(rep::PeerId p, const Blocker& b) override { around[p].blocker = b; }
    void tag(rep::PeerId p, const Tag* t) override {
        around[p].tag = t != nullptr;
        if (t) around[p].tagged = *t;
    }
    void forget(rep::PeerId p) override {
        touched++;
        around.erase(p);
    }
    bool hides(rep::PeerId p) override { return hidden.count(p) > 0; }
    std::optional<scene::Birth> birth(rep::PeerId p) override {
        const auto b = births.find(p);
        return b == births.end() ? std::nullopt : std::optional(b->second);
    }
    const Mirror* mirror() override { return glass ? &*glass : nullptr; }
    Held in_hand(int h) override { return held[h]; }
    bool ground_below(Vec3 feet) override {
        CHECK(finite(feet));
        asked_for_ground++;
        return ground;
    }
    void step(Vec3 at, float intensity, float pitch) override {
        CHECK(finite(at) && intensity > 0 && intensity <= 1 && std::fabs(pitch) < 12);
        steps.push_back({now, at, intensity, pitch});
    }
    void cry(rep::EntityId me, Vec3 head, bool dying) override {
        CHECK(finite(head) && me != rep::kNoEntity);
        cries.push_back({now, me, head, dying});
    }
    std::span<Likeness* const> my_images() override { return listed_; }
    void say(const char* title, const char* text) override { said.push_back({title, text}); }
    void failed(const char*) override { failures++; }
    bool shown_at(rep::EntityId item, rep::PeerId owner, Pose& out) override {
        const auto i = items.find(item);
        if (i == items.end() || i->second.first != owner) return false;
        out = i->second.second;
        return true;
    }

    void may_fail() {
        if (random.chance(call_fails)) throw 1;
    }

private:
    struct Job {
        u32 id;
        float urgency;
        std::function<bool()> step;
    };
    std::vector<Job> jobs_;
    u32 last_job_ = 0, running_ = 0;
    std::vector<Likeness*> listed_;
};

class MadeUpFigure final : public Figure {
public:
    MadeUpFigure(MadeUpScene& scene, std::shared_ptr<Doll> doll) : scene_(scene), doll_(std::move(doll)) {}
    ~MadeUpFigure() override {
        scene_.touched++;
        scene_.removed++;
        std::erase(scene_.dolls, doll_);
    }

    bool step() override {
        CHECK(!doll_->gone);
        if (scene_.random.chance(scene_.step_fails)) throw 1;
        if (doll_->steps_left > 0) doll_->steps_left--;
        if (doll_->steps_left > 0) return false;
        if (!doll_->built) scene_.built++;
        return doll_->built = true;
    }
    bool gone() const override { return doll_->gone; }
    void dress(const Outfit& outfit) override {
        CHECK(!doll_->fell);
        for (local::ItemIndex item : outfit) doll_->steps_left += item != local::kNothing;
        doll_->outfit = outfit;
        if (doll_->steps_left == 0) doll_->steps_left = 1;
    }
    void show(bool visible) override {
        ready();
        CHECK_MSG(!visible || doll_->posed, "shown before it had a pose");
        doll_->visible = visible;
        if (!visible) doll_->posed = false, doll_->bleeds = 0;
    }
    void solid(bool on) override {
        ready();
        doll_->solid = on;
    }
    void pale(bool on) override {
        ready();
        doll_->pale = on;
    }
    void pose(const puppet::Links& links, const Pose (&wrists)[2], const local::Fingers (&fingers)[2], bool late) override {
        ready();
        CHECK_EQ(late, scene_.scripts_have_run);
        CHECK_MSG(!doll_->fell, "a corpse was posed");
        for (const Pose& p : links) CHECK(finite(p));
        doll_->links = links;
        doll_->wrists[0] = wrists[0];
        doll_->wrists[1] = wrists[1];
        doll_->fingers[0] = fingers[0];
        doll_->fingers[1] = fingers[1];
        doll_->posed = true;
    }
    void wipe() override {
        ready();
        doll_->paint.clear();
        doll_->bleeds = 0;
        doll_->wipes++;
    }
    void paint(const puppet::Mark& mark, bool splash) override {
        ready();
        CHECK_MSG(!(doll_->burst >> mark.link & 1), "paint on a link that is not there any more");
        doll_->paint.push_back(mark);
        doll_->splashes += splash && doll_->visible;
    }
    void bleed(const puppet::Mark&, float rate) override {
        ready();
        if (doll_->visible) doll_->bleeds = rate;
    }
    void fall(const puppet::Motions& motions, float tall) override {
        ready();
        CHECK_MSG(!doll_->fell, "it fell twice");
        CHECK(doll_->posed);
        doll_->solid = true;
        for (int i = 1; i < puppet::kLinks; i++) {
            const Vec3 joint = doll_->links[size_t(i - 1)].point({0, puppet::kHalfLink + puppet::joints_of_a_corpse(tall)[size_t(i - 1)], 0});
            CHECK_MSG(distance(puppet::lower_joint(doll_->links[size_t(i)]), joint) < 0.001f, "it falls with a stretched joint");
        }
        for (const puppet::Motion& m : motions) CHECK_MSG(length(m.velocity) < 20.5f && length(m.spin) < 12.1f, "%.1f m/s, %.1f rad/s", length(m.velocity), length(m.spin));
        doll_->fell = true;
        doll_->motions = motions;
    }
    void burst(int link, float force) override {
        CHECK(doll_->fell && !(doll_->burst >> link & 1));
        doll_->burst |= u8(1 << link);
        if (force > 0) doll_->shot_off |= u8(1 << link);
        // The links that stay show that there was one.
        CHECK_MSG(doll_->burst == 0b1111 || (!doll_->paint.empty() && doll_->paint.back().link == link && doll_->paint.back().damage == 15), "a clean stump");
    }
    void sever(int link) override {
        CHECK(doll_->fell && link > 0 && !(doll_->severed >> link & 1));
        doll_->severed |= u8(1 << link);
    }
    std::span<const puppet::Hit> hits() const override { return doll_->hits; }

private:
    void ready() {
        CHECK_MSG(doll_->built, "used before it was built");
        scene_.may_fail();
    }
    MadeUpScene& scene_;
    std::shared_ptr<Doll> doll_;
};

inline std::unique_ptr<Figure> MadeUpScene::figure(Figure::As as, rep::PeerId peer, rep::EntityId) {
    if (no_figures) return nullptr;
    touched++;
    auto doll = std::make_shared<Doll>();
    doll->as = as;
    doll->peer = peer;
    doll->steps_left = 2 + random.below(most_steps - 1);
    doll->born = now;
    dolls.push_back(doll);
    return std::make_unique<MadeUpFigure>(*this, doll);
}

}  // namespace coop::bodies
