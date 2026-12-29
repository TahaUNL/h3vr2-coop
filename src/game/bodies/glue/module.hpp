// The module of the feature: hands what the mod says to the core, and the core's answers to the other features.
#pragma once

#include <array>

#include "game/bodies/core.hpp"
#include "game/bodies/glue/own_switch.hpp"
#include "game/bodies/glue/stage.hpp"
#include "game/bodies/glue/suffering.hpp"
#include "mod/module.hpp"

namespace coop::bodies::glue {

class BodiesModule final : public mod::Module {
public:
    BodiesModule();
    ~BodiesModule() override;

    std::vector<rep::KindRules> rules() const override;
    void install() override;
    void session_started() override;
    void session_ended() override;
    void world_opened() override;
    void scene_ready() override;
    void scene_leaving() override;
    void update(const mod::Frame&) override;
    void late(const mod::Frame&) override;
    void spawned(rep::Entity&) override;
    void despawned(rep::Entity&) override;
    void state_changed(rep::Entity&, rep::FieldId) override;
    void streamed(rep::Entity&, rep::FieldId) override;
    void resynced() override;
    void numbers(std::string& line) override;
    bool pose_of(const rep::Entity&, int part, Pose& out) override;
    bool identify(::game::Collider*, mod::Identity& out) override;
    bool rest() override;

    void show_own_body(bool on) { core.me.show_own_body(on), own_switch_.show(on); }
    void really_hit(Vec3 told, int link, Vec3 at);

    GameStage stage;
    Core core;

private:
    void hands_know_players(const local::Player&);

    /// Of parts that this feature can do without.
    Feature extras_{.name = "bodies", .trip_seconds = -1};
    OwnSwitch own_switch_;
    Suffering suffering_;
    u32 rig_ = 0;  // whose hands know the bodies of players
    std::array<bool, local::kHands> taught_{};  // by us
};

}  // namespace coop::bodies::glue
