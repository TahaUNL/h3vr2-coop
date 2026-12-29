#include "mod/app.hpp"

#include "base/letters.hpp"
#include "base/log.hpp"
#include "il2/error.hpp"

namespace coop::mod {

App g_app;

namespace app {

Role role() { return g_app.modules ? g_app.modules->role() : Role::None; }

bool in_world() {
    if (g_app.modules == nullptr || g_app.modules->role() == Role::None) return false;
    const rep::Replicator& registry = *g_app.modules->registry();
    // A host may write into a new world before its scene stands; for the features it has not begun yet.
    return registry.in_world() && registry.phase(registry.self()) == rep::PeerPhase::InWorld;
}

rep::Replicator& registry() {
    rep::Replicator* registry = g_app.modules ? g_app.modules->registry() : nullptr;
    if (registry == nullptr) throw il2::Error(il2::Error::Kind::Other, "the registry was asked for without a session");
    return *registry;
}

rep::PeerId self() {
    const rep::Replicator* registry = g_app.modules ? g_app.modules->registry() : nullptr;
    return registry ? registry->self() : rep::kHost;
}

const Frame& frame() { return g_app.frame; }

bool pose_of(rep::EntityId id, int part, Pose& out) { return g_app.modules && g_app.modules->pose_of(id, part, out); }
bool identify(::game::Collider* collider, Identity& out) { return g_app.modules && g_app.modules->identify(collider, out); }

void toast(const char* title, const char* text) {
    if (g_app.toast == nullptr) return;
    // What he reads, without the names in it. (Most messages are of the mod itself, and so this title says nothing.)
    const std::string about = std::string_view(title) == "Co-op" ? "" : " (" + std::string(title) + ")";
    COOP_INFO("told: %s", log::plain(letters::as_written(text + about), log::By::Us).c_str());
    g_app.toast(title, text);
}

bool has_read(const char* title, const char* text, bool briefly) { return g_app.has_read == nullptr || g_app.has_read(title, text, briefly); }

Attempt attempt() { return {g_app.attempt && g_app.attempt()}; }
bool day_used(i32 day) { return g_app.day_used == nullptr || g_app.day_used(day); }
void use_day(i32 day) {
    if (g_app.use_day) g_app.use_day(day);
}

void end_day(i32 day) {
    if (g_app.end_day) g_app.end_day(day);
}

bool day_counts(i32 day) { return g_app.day_counts && g_app.day_counts(day); }
bool had_day(i32 day) { return g_app.had_day && g_app.had_day(day); }
bool day_again() { return g_app.day_again && g_app.day_again(); }

bool works(std::string_view name) { return g_app.modules && g_app.modules->works(name); }
bool scene_stands() { return g_app.modules && g_app.modules->scene_stands(); }

Module* find_module(const void* type_tag) { return g_app.modules ? g_app.modules->find(type_tag) : nullptr; }

Module& module_of(const void* type_tag) {
    Module* module = find_module(type_tag);
    if (module == nullptr) throw il2::Error(il2::Error::Kind::Other, "a feature was asked for that is not there");
    return *module;
}

}  // namespace app
}  // namespace coop::mod
