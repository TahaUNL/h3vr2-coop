// Sound as a feature of the mod.
#include "il2/runtime.hpp"

#include "gen/sound_table.hpp"

#include "base/mutation.hpp"
#include "game/schema.hpp"
#include "game/sound/core.hpp"
#include "game/sound/glue/game_port.hpp"
#include "game/sound/glue/hooks.hpp"
#include "mod/module.hpp"
#include "mod/session.hpp"
#include "rep/replicator.hpp"

namespace coop::sound {

namespace app = mod::app;

namespace {

const Table& game_table() {
    static const Table table{kGameSounds};
    return table;
}

class SoundModule;
SoundModule* g_module = nullptr;

class SoundModule final : public mod::Module {
public:
    SoundModule() : Module("sound", {}, {game::kSound, game::kLongSound, game::kTension}) { g_module = this; }
    ~SoundModule() override { g_module = nullptr; }

    void install() override { hooks_.install(); }
    void session_started() override { core.session_started(); }
    void session_ended() override { core.session_ended(mod::session::in_a_game()); }
    void world_opened() override { core.world_opened(); }
    void scene_leaving() override {
        core.scene_leaving();
        port.voices.scene_gone();
    }

    void update(const mod::Frame& frame) override {
        if (!COOP_MUT("a_failed_call_goes_on")) port.caller.reset();  // its function has thrown if it is still set
        port.cries = port.urgent = false;
        core.update(frame.now);
    }
    void late(const mod::Frame& frame) override {
        core.late(frame.now, app::role() != app::Role::None && app::registry().network_tick());
    }

    void event(rep::Entity*, rep::EventKind kind, Bytes bytes, rep::PeerId from, double time) override { core.event(kind, bytes, from, time); }
    void peer_left(rep::PeerId p) override { core.peer_left(p); }
    void peer_silent(rep::PeerId p, bool silent) override { core.peer_silent(p, silent); }
    void numbers(std::string& line) override { core.numbers(line); }

    glue::GamePort port{feature};
    Core core{game_table(), port};

private:
    glue::Hooks hooks_{core, port, feature};
};

}  // namespace

std::unique_ptr<mod::Module> make_module() { return std::make_unique<SoundModule>(); }

// ---- sound.hpp

Event named(std::string_view name) {
    const int row = game_table().find(name);
    return row >= 0 ? game_table()[row].event : Event{};
}

std::string name_of(const Event& event) { return game_table().short_name(event); }

Event for_others(const Event& event) { return for_others(game_table(), event).event; }
bool is_known(const Event& event) { return game_table().find(event) >= 0; }
Event shot_for_others(Gun gun, bool suppressed) { return shot_for_others(game_table(), gun, suppressed); }

void play(Event event, Vec3 where) {
    if (g_module) guard(g_module->feature, "a sound of the mod", [&] { g_module->core.play(event, where); });
}

void play(Event event, rep::EntityId from, int part) {
    if (g_module) guard(g_module->feature, "a sound of the mod", [&] { g_module->core.play(event, from, part); });
}

void cry(rep::EntityId from, int part, Vec3 where, bool dying) {
    if (g_module) guard(g_module->feature, "a cry", [&] { g_module->core.cry(from, part, where, dying); });
}

void Steps::walk(Vec3 legs, float dt) {
    if (float intensity = 0, pitch = 0; next(legs, dt, intensity, pitch)) step(legs, intensity, pitch);
}

void step(Vec3 where, float intensity, float pitch) {
    if (!g_module) return;
    static const Event foot = named("event:/Sfx/Sosig/Foley/fs_Sosig");
    guard(g_module->feature, "a step", [&] { g_module->port.voices.step(foot, where, intensity, pitch); });
}

}  // namespace coop::sound
