// The items as a feature of the mod: the core, the game behind its port, and the hooks.
#pragma once

#include "game/items/core.hpp"
#include "game/items/glue/game_port.hpp"
#include "game/items/glue/hooks.hpp"
#include "game/items/glue/loose.hpp"
#include "game/items/glue/seen.hpp"
#include "mod/module.hpp"
#include "mod/work.hpp"

namespace coop::items {

class ItemsModule final : public mod::Module {
public:
    ItemsModule();
    ~ItemsModule() override;

    std::vector<rep::KindRules> rules() const override;

    void install() override { hooks.install(); }
    void session_started() override;
    bool ready_to_leave() override { return core.part_with_everything(); }
    void session_ended() override;
    void world_opened() override;
    void scene_ready() override;
    void scene_leaving() override;
    bool rest() override;

    void update(const mod::Frame&) override;
    void late(const mod::Frame&) override;

    void spawned(rep::Entity& e) override { core.spawned(e); }
    void despawned(rep::Entity& e) override { core.despawned(e); }
    void owner_changed(rep::Entity& e, rep::PeerId before, Bytes args) override { core.owner_changed(e, before, args); }
    void state_changed(rep::Entity& e, rep::FieldId field) override { core.state_changed(e, field); }
    void streamed(rep::Entity& e, rep::FieldId field) override { core.streamed(e, field); }
    void event(rep::Entity* about, rep::EventKind kind, Bytes bytes, rep::PeerId from, double at) override { core.event(about, kind, bytes, from, at); }
    bool approve(rep::PeerId who, std::span<rep::Entity* const> entities, Bytes args) override { return core.approve(who, entities, args); }
    void refused(std::span<rep::Entity* const> entities, Bytes) override { core.refused(entities); }
    void resynced() override;
    void peer_left(rep::PeerId p) override { core.peer_left(p); }
    float priority(const rep::Entity& e, rep::PeerId receiver) override { return core.priority(e, receiver); }

    void numbers(std::string& line) override;
    bool pose_of(const rep::Entity& e, int, Pose& out) override { return core.pose_of(e.id, out); }
    bool identify(::game::Collider*, mod::Identity& out) override;

    /// items.hpp
    void each_seen_on(rep::PeerId, const std::function<void(const Seen&)>&);
    void put_there(::game::GameObject* root);

    GamePort port;
    Core core{port};
    Hooks hooks{feature, core, port};
    OnMe on_me{port.singles, port.things, port.holding};
    Loose loose{port.things};

private:
    /// A part of a frame. It fails for itself, and too often it switches the feature off.
    template <class F>
    void step(const char* what, F&& f) {
        guard(feature, what, f);
    }
    /// A part of the end of something. Every one has its turn, also when the feature is switched off because of the last one.
    template <class F>
    void clean(const char* what, F&& f) {
        guard(port.singles, what, f);
    }
    void look_at_the_scene();
    void start_work();

    mod::JobId job_ = 0;
    rep::WorldId stands_ = 0;  // the core knows that the scene of this world is there
    bool warm_ = false;        // the game's text converter has been used once
};

}  // namespace coop::items
