// Combat as a feature of the mod: the core, the game behind its port, and the hooks.
#pragma once

#include <unordered_map>
#include <vector>

#include "game/combat/core.hpp"
#include "game/combat/glue/game_port.hpp"
#include "game/combat/glue/hooks.hpp"
#include "mod/module.hpp"

namespace coop::combat::glue {

class CombatModule final : public mod::Module {
public:
    CombatModule();
    ~CombatModule() override;

    void install() override { hooks.install(); }
    void session_started() override;
    void session_ended() override;
    void world_opened() override;
    void scene_leaving() override;
    bool rest() override;

    void update(const mod::Frame&) override;
    void late(const mod::Frame&) override;

    // Things of others: guns, grenades and capsules are made ready before they are used for the first time.
    void spawned(rep::Entity& e) override { look_at(e); }
    void despawned(rep::Entity&) override;
    void owner_changed(rep::Entity&, rep::PeerId before, Bytes args) override;
    void state_changed(rep::Entity&, rep::FieldId) override;
    void resynced() override;
    void event(rep::Entity* about, rep::EventKind, Bytes, rep::PeerId from, double time) override;
    void peer_left(rep::PeerId p) override { core.peer_left(p); }

    void numbers(std::string& line) override;

    /// Sounds, sparks, flashes. When they fail again and again they stop, and the damage goes on.
    Feature effects{"combat"};
    GamePort port{effects};
    Core core;
    Hooks hooks;

private:
    void look_at(const rep::Entity&);
    void forget_things();

    std::unordered_map<rep::EntityId, Item> theirs_;  // things that others own, for the gear
    void* projectiles_ = nullptr;                     // the game's world for them; only compared
};

}  // namespace coop::combat::glue
