// The feature as the mod sees it: what is open for all, and the others on the map. The two know nothing of each other.
#include "gen/Footlong/FacilityMap3D.hpp"
#include "gen/Footlong/Facility_Exploration.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/Singleton_1.hpp"
#include "gen/UnityEngine.CoreModule/Vector3Int.hpp"
#include "il2/il2.hpp"

#include "game/map/glue/drawn.hpp"
#include "game/map/glue/level.hpp"
#include "game/map/glue/parts.hpp"
#include "game/map/map.hpp"

#include <cstdio>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/bodies/bodies.hpp"
#include "game/map/explored.hpp"
#include "game/run/run.hpp"
#include "game/scene/scene.hpp"
#include "game/schema.hpp"
#include "mod/module.hpp"
#include "mod/session.hpp"
#include "rep/replicator.hpp"

namespace coop::map {

namespace app = mod::app;
using bodies::Life;

namespace {

/// My player is somewhere where he has really gone. The dead and those who only look on are not, and whoever waits for his tube stands at the origin of the
/// level meanwhile, alive for the game.
bool explores() {
    ::game::Player* me = ::game::Singleton_1<::game::Player*>::_instance();
    if (il2::alive(me) && me->_isDead() && !COOP_MUT("the_dead_explore")) return false;
    if (!app::works("bodies")) return true;
    const Life life = bodies::my_life();
    return (life != Life::Waiting || COOP_MUT("explores_where_he_never_stood")) && (life != Life::Dead || COOP_MUT("the_dead_explore"));
}

class MapModule;
MapModule* g_module = nullptr;

class MapModule final : public mod::Module {
public:
    MapModule() : Module("map", {game::kRun}, {game::kOpened}) { g_module = this; }
    ~MapModule() override { g_module = nullptr; }

    // ---- life
    void install() override {
        drawing_ = il2::Hook<::game::FacilityMap3D::M::UpdateMap>::after(feature, [this](::game::FacilityMap3D* map) {
            glue::run(parts_.marks, "draw the others on a map", [&] { maps_.drawn(map, marks_of(bodies::others())); });
        });
        exploring_ = il2::Hook<::game::Facility_Exploration::M::ExploreCell>::before(
            feature, [this](::game::Facility_Exploration*, ::game::Vector3Int&, bool& is_new, il2::Flow<void>& flow) {
                glue::run(parts_.places, "who explores", [&] {
                    if (explores()) return;
                    is_new = false;
                    book_.kept_shut();
                    flow.skip();
                });
            });
        switch_hooks();
    }
    void session_started() override {
        explored_.begin(app::registry(), app::is_host());
        switch_hooks();
    }
    void session_ended() override {
        // Still in a game: it is only this feature that stops, and the others play on.
        explored_.stop(mod::session::in_a_game());
        maps_.clear();
        switch_hooks();
    }
    void world_opened() override {
        explored_.world_opened();
        // At once: who hears that the run is lost goes in this very frame, and that is when his results are reckoned.
        glue::run(parts_.places, "what was open when the level had ended", [&] { explored_.ended(run::last_end().level, run::last_end().explored); });
    }
    void scene_leaving() override {
        book_.forget();
        maps_.scene_leaving();
        // What has failed may work in the next one.
        if (!parts_.places.feature.on() && app::role() != app::Role::None) explored_.begin(app::registry(), app::is_host());
        for (glue::Part* p : {&parts_.places, &parts_.marks}) {
            if (p->feature.state == Feature::State::Tripped) p->feature.set_on(true);
            p->told = false;
        }
    }

    // ---- frame
    void update(const mod::Frame& frame) override {
        switch_hooks();
        look_at_parts();
        glue::run(parts_.places, "open what the others have explored", [&] {
            const scene::Scene& here = scene::current();
            const Level* level = stands_in(here);
            explored_.update(frame.now, here.visit, level, level && shared() ? run::entity() : rep::kNoEntity);
        });
    }
    void late(const mod::Frame&) override {
        glue::run(parts_.places, "say what my player has explored", [&] { explored_.late(); });
    }

    // ---- registry
    void spawned(rep::Entity&) override { explored_.changed(); }
    void state_changed(rep::Entity&, rep::FieldId field) override {
        if (field == game::run_state::kOpen) explored_.changed();
    }
    void event(rep::Entity*, rep::EventKind, Bytes bytes, rep::PeerId from, double) override { explored_.heard(bytes, from); }
    void resynced() override { explored_.repaired(); }

    void numbers(std::string& line) override {
        char text[96];
        std::snprintf(text, sizeof text, "%d of %d places open%s, %d marks on %d maps", explored_.open().count(), explored_.level().size, explored_.shared() ? "" : " here alone",
                      maps_.marks(), maps_.maps());
        line += text;
    }

    std::vector<u8> explored() {
        std::vector<u8> all;
        if (feature.on()) glue::run(parts_.places, "what is open when the level ends", [&] { all = explored_.at_the_end(); });
        return all;
    }

private:
    static bool comes_back() { return mod::session::state() == mod::session::State::Reconnecting; }

    /// Who has lost the host and tries to get back to him may walk about dead as well, and all that he passes would come back with him.
    void switch_hooks() {
        const bool together = app::role() != app::Role::None;
        drawing_.set_on(together);
        exploring_.set_on(together || (comes_back() && !COOP_MUT("a_watcher_explores_without_a_host")));
    }

    void look_at_parts() {
        for (glue::Part* p : {&parts_.places, &parts_.marks}) {
            if (p->feature.state != Feature::State::Tripped || std::exchange(p->told, true)) continue;
            COOP_ERROR("map: %s: given up until the next scene. The last error: %s", p->title, p->feature.last_error);
            if (p == &parts_.places) explored_.stop(app::role() != app::Role::None);
            else maps_.clear();
        }
    }

    /// The level that stands in this scene, whatever world it belongs to: also one that my player has loaded for a session that is gone before its world was
    /// open for him. Null: it is not finished, or it is his alone. What it is called is asked as long as somebody can tell, and holds while the scene stands.
    const Level* stands_in(const scene::Scene& here) {
        if (here.kind != scene::Kind::Facility) return nullptr;
        if (app::role() != app::Role::None || comes_back()) {
            const run::LevelId id = run::level_here();
            const glue::Plan* plan = id.run ? book_.plan(here.visit) : nullptr;
            if (plan) level_ = {id.run, id.stage, plan->number, plan->places}, visit_ = here.visit;
        }
        return visit_ == here.visit ? &level_ : nullptr;
    }

    /// The scene that stands here is that of the registry's world. While somebody is on his way to another world the old level still stands, and nothing of it
    /// belongs to that one.
    static bool shared() {
        const rep::WorldId world = app::in_world() ? scene::world_here() : rep::WorldId(0);
        return world != 0 && world == app::registry().world();
    }

    glue::Parts parts_;
    glue::Book book_;
    Explored explored_{book_};
    glue::Maps maps_;
    il2::HookSwitch drawing_, exploring_;
    Level level_;
    u32 visit_ = 0;  // where it stands
};

}  // namespace

std::unique_ptr<mod::Module> make_module() { return std::make_unique<MapModule>(); }

std::vector<u8> explored() { return g_module ? g_module->explored() : std::vector<u8>(); }

}  // namespace coop::map
