// The hand of a guest in the host's game, as a feature of the mod.
#pragma once

#include "game/led/glue/guest.hpp"
#include "game/led/glue/hooks.hpp"
#include "game/led/glue/host.hpp"
#include "mod/module.hpp"

namespace coop::led::glue {

/// Before combat, which asks it about the strokes that the others tell, and after the items and the enemies.
class BlowsModule final : public mod::Module {
public:
    BlowsModule();
    ~BlowsModule() override;

    void install() override { hooks.install(); }
    void session_started() override { forget(); }
    void session_ended() override;
    void world_opened() override { forget(); }
    void scene_leaving() override { forget(); }

    void update(const mod::Frame&) override;
    void fixed(const mod::Frame&) override;
    void late(const mod::Frame&) override;

    void streamed(rep::Entity&, rep::FieldId) override;
    void owner_changed(rep::Entity&, rep::PeerId before, Bytes args) override;
    void despawned(rep::Entity&) override;
    void event(rep::Entity* about, rep::EventKind, Bytes, rep::PeerId from, double time) override;
    void resynced() override { forget(); }

    void numbers(std::string& line) override;

    Host host;
    Guest guest;
    Hooks hooks{feature, host, guest};

private:
    void forget();
};

}  // namespace coop::led::glue
