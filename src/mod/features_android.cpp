#if defined(__ANDROID__) && defined(__aarch64__)  // in the game; tests/mod/bionic.ps1 is Android on a PC

#include "mod/features_android.hpp"

#include <memory>
#include <string>

#include "base/log.hpp"
#include "game/bodies/bodies.hpp"
#include "game/content.hpp"
#include "game/panel/panel.hpp"
#include "game/run/run.hpp"
#include "game/scene/scene.hpp"
#include "game/scores/scores.hpp"
#include "mod/mod.hpp"

// Weak: the library links without a feature that is not written yet, and then the address is null. A feature
// is in the mod as soon as there is a make_module() in its namespace; the log names those that are not.
#define COOP_WEAK __attribute__((weak))
#define COOP_FEATURE(space)                                        \
    namespace coop::space {                                        \
    COOP_WEAK std::unique_ptr<mod::Module> make_module();          \
    }
COOP_FEATURE(content)
COOP_FEATURE(local)
COOP_FEATURE(scene)
COOP_FEATURE(run)
COOP_FEATURE(world)
COOP_FEATURE(puppet)
COOP_FEATURE(enemies)
COOP_FEATURE(stores)
COOP_FEATURE(items)
COOP_FEATURE(bodies)
COOP_FEATURE(mirror)
COOP_FEATURE(map)
COOP_FEATURE(led)
COOP_FEATURE(combat)
COOP_FEATURE(ranges)
COOP_FEATURE(sound)

// What the mod asks them, with the types of their headers.
namespace coop::content {
COOP_WEAK decltype(table_hash) table_hash;
}
namespace coop::scene {
COOP_WEAK decltype(current) current;
COOP_WEAK decltype(no_session_now) no_session_now;
COOP_WEAK decltype(black) black;
COOP_WEAK decltype(status) status;
COOP_WEAK decltype(in_own_run) in_own_run;
COOP_WEAK decltype(in_a_machine) in_a_machine;
COOP_WEAK decltype(plays_the_noted_run) plays_the_noted_run;
COOP_WEAK decltype(about) about;
COOP_WEAK decltype(set_out) set_out;
}  // namespace coop::scene
namespace coop::bodies {
COOP_WEAK decltype(show_own_body) show_own_body;
}
namespace coop::run {
COOP_WEAK decltype(rules) rules;
COOP_WEAK decltype(set_rules) set_rules;
COOP_WEAK decltype(watching) watching;
}  // namespace coop::run

namespace coop::mod {

namespace {

struct Entry {
    const char* name;
    std::unique_ptr<Module> (*make)();
};
const Entry kFeatures[] = {
    {"content", content::make_module},
    {"local player", local::make_module},
    {"scene", scene::make_module},
    {"run", run::make_module},
    {"world", world::make_module},
    {"puppets", puppet::make_module},  // before those that read its records of hits: enemies, bodies, combat
    {"enemies", enemies::make_module},
    {"stores", stores::make_module},  // before the items, which ask it whose goods they are
    {"items", items::make_module},
    {"bodies", bodies::make_module},
    {"mirror", mirror::make_module},
    {"map", map::make_module},
    {"blows", led::make_module},
    {"combat", combat::make_module},
    {"ranges", ranges::make_module},
    {"sound", sound::make_module},
};

Feature g_start = always_awake("mod");

}  // namespace

void link_features(Outside& o) {
    if (content::table_hash) o.content = content::table_hash;
    if (scene::no_session_now) o.why_not = scene::no_session_now;
    if (scene::black) o.black = scene::black;
    if (scene::status) o.doing = scene::status;
    if (run::watching) o.watching = run::watching;
    if (scene::in_own_run) o.own_run = scene::in_own_run;
    if (scene::in_a_machine) o.in_a_machine = scene::in_a_machine;
    if (scene::plays_the_noted_run) o.plays_the_noted_run = scene::plays_the_noted_run;
    if (scene::about) o.about = scene::about;
    if (scene::set_out) o.set_out = scene::set_out;
    if (scene::current) o.in_the_start_screen = [] { return scene::current().kind == scene::Kind::Start; };
    if (bodies::show_own_body) o.own_body = bodies::show_own_body;
    if (run::set_rules) o.own_rules = run::set_rules;
    if (run::rules) o.rules = run::rules;
}

void add_features(Mod& mod) {
    std::string missing;
    for (const Entry& e : kFeatures) {
        if (e.make) guard(g_start, e.name, [&] { mod.modules().add(e.make()); });
        else missing += (missing.empty() ? "" : ", ") + std::string(e.name);
    }
    guard(g_start, "scores", [&] { mod.modules().add(scores::make_module(mod)); });
    guard(g_start, "panel", [&] { mod.modules().add(panel::make_module(mod)); });
    if (!missing.empty()) COOP_WARN("features that are not in this build: %s", missing.c_str());
}

}  // namespace coop::mod

#endif
