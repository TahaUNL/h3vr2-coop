// The feature as the mod sees it: hands everything on to the core, and tells it when a scene stands.
#include "game/ranges/ranges.hpp"

#include <cstdio>

#include "base/log.hpp"
#include "game/ranges/core.hpp"
#include "game/ranges/glue/game_port.hpp"
#include "game/ranges/glue/hooks.hpp"
#include "game/scene/scene.hpp"
#include "game/schema.hpp"
#include "mod/module.hpp"
#include "mod/session.hpp"
#include "rep/replicator.hpp"

namespace coop::ranges {

namespace app = mod::app;

namespace {

class RangesModule;
RangesModule* g_module = nullptr;

class RangesModule final : public mod::Module {
public:
    RangesModule() : Module("ranges", {game::kRun}, {game::kTargetHit}) { g_module = this; }
    ~RangesModule() override { g_module = nullptr; }

    void before_leaving_scene() {
        run(parts_.lessons, "before leaving", [&] { core_.before_leaving_scene(); });
    }

    // ---- life
    void install() override { hooks_.install(); }
    void session_started() override { core_.session_started(app::registry()); }
    void session_ended() override {
        hooks_.frame();
        core_.session_ended(mod::session::in_a_game());
    }
    void world_opened() override { core_.world_opened(); }
    void scene_ready() override {
        port_.scene_ready();
        scene_frames_ = 0;
        awaited_ = true;
    }
    void scene_leaving() override {
        hooks_.frame();
        core_.scene_gone();
        port_.forget();
        awaited_ = false;
        parts_.start_anew();  // now: the next scene puts its things out before it is ready
    }

    /// Not while a course of somebody else still stands here: he would be left in it.
    bool can_rest(bool between) override { return between || !core_.course_borrowed(); }

    // ---- frame
    void update(const mod::Frame& frame) override {
        hooks_.frame();
        parts_.look();
        if (awaited_ && stands()) {
            awaited_ = false;
            std::vector<Found> found;
            run(parts_.targets, "look for targets", [&] { found = port_.targets.survey(); });
            if (!found.empty()) COOP_INFO("ranges: %d targets", int(found.size()));
            core_.scene_stands(std::move(found));
        }
        core_.update(frame.now);
    }
    void late(const mod::Frame& frame) override { core_.late(frame.now); }

    // ---- registry
    void spawned(rep::Entity& e) override { core_.spawned(e); }
    void state_changed(rep::Entity& e, rep::FieldId field) override { core_.state_changed(e, field); }
    void event(rep::Entity*, rep::EventKind, Bytes bytes, rep::PeerId from, double) override { core_.event(bytes, from); }
    void resynced() override {
        core_.resynced();
        hooks_.look_at_dispensers();
    }

    void numbers(std::string& line) override {
        const Counts& c = core_.counts();
        const Timed& t = core_.timed();
        char text[160];
        std::snprintf(text, sizeof text, "%d targets, %u hits sent, %u heard, %u of them counted%s%s", core_.targets().size(), c.sent, c.heard, c.counted,
                      t.phase == Timed::Phase::Running ? ", challenge " : "", t.phase == Timed::Phase::Running ? t.challenge.c_str() : "");
        line = text;
        if (const ranges::Course& course = core_.course(); course.phase == ranges::Course::Phase::Ready || course.phase == ranges::Course::Phase::Running)
            line += ", course " + course.course + " (" + std::to_string(course.number) + ")";
        if (const u32 along = core_.along().stands()) line += ", along in course " + std::to_string(along);
        parts_.each([&](glue::Part& p) {
            if (!p.feature.on()) line += std::string(", without ") + p.title;
        });
    }

private:
    /// Everything that the scene makes by itself is there: its scripts have begun, and the default things are on their way.
    bool stands() {
        scene_frames_++;
        return app::works("scene") ? scene::built() : scene_frames_ > 3;
    }

    glue::Parts parts_;
    glue::GamePort port_{parts_};
    Core core_{port_};
    glue::Hooks hooks_{feature, core_, port_, parts_};
    bool awaited_ = false;  // a scene is there, and nobody has looked for its targets yet
    int scene_frames_ = 0;
};

}  // namespace

void before_leaving_scene() {
    if (g_module && g_module->feature.on()) g_module->before_leaving_scene();
}

std::unique_ptr<mod::Module> make_module() { return std::make_unique<RangesModule>(); }

}  // namespace coop::ranges
