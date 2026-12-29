// Enemies as a feature of the mod.
#pragma once

#include <memory>

#include "mod/module.hpp"

namespace coop::enemies::glue {

struct Inside;

class EnemiesModule final : public mod::Module {
public:
    EnemiesModule();
    ~EnemiesModule() override;

    std::vector<rep::KindRules> rules() const override;

    void install() override;
    void session_started() override;
    void session_ended() override;
    void world_opened() override;
    void scene_leaving() override;

    void update(const mod::Frame&) override;
    void fixed(const mod::Frame&) override;
    void late(const mod::Frame&) override;

    void spawned(rep::Entity&) override;
    void despawned(rep::Entity&) override;
    void state_changed(rep::Entity&, rep::FieldId) override;
    void streamed(rep::Entity&, rep::FieldId) override;
    void event(rep::Entity* about, rep::EventKind, Bytes, rep::PeerId from, double time) override;
    void resynced() override;
    void peer_left(rep::PeerId) override;
    float priority(const rep::Entity&, rep::PeerId receiver) override;

    void numbers(std::string& line) override;
    bool pose_of(const rep::Entity&, int part, Pose& out) override;
    bool identify(::game::Collider*, mod::Identity& out) override;

    Inside* inside() { return inside_.get(); }

private:
    std::unique_ptr<Inside> inside_;
};

}  // namespace coop::enemies::glue
