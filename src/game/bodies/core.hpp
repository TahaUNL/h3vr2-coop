// All decisions of the feature "bodies" (docs/BODIES.md). The glue forwards the calls of the mod to it and does
// for it what port.hpp asks.
#pragma once

#include "game/bodies/cast.hpp"
#include "game/bodies/me.hpp"
#include "game/bodies/target.hpp"

namespace coop::bodies {

class Core {
public:
    explicit Core(Stage& stage) : cast(stage), me(stage, cast), target(stage) {}

    Cast cast;  // the others
    Me me;
    Target target;  // what bullets meet of me

    // ---- session, world, scene
    /// Null: the session is over.
    void session(rep::Replicator* registry);
    void world_opened();
    void scene_ready() { cast.scene_ready(); }
    void scene_leaving();

    // ---- from the registry, for entities of kind kPlayer
    void spawned(const rep::Entity& e) { if (!mine(e)) cast.spawned(e); }
    void despawned(const rep::Entity& e) { cast.despawned(e); }
    void state_changed(const rep::Entity& e, rep::FieldId field) { if (!mine(e)) cast.state_changed(e, field); }
    void streamed(const rep::Entity& e, rep::FieldId field) { if (!mine(e)) cast.streamed(e, field); }
    void resynced();

    // ---- frame. `my_player`: LocalPlayer, read in the last `late` for update() and in this one for late()
    void update(double now, float dt, const local::Player& my_player) { cast.update(now, dt, registry_, my_player); }
    void late(double now, float dt, const local::Player& my_player);

    // ---- bodies.hpp
    Lives lives() const;
    rep::EntityId entity_of(rep::PeerId) const;
    rep::PeerId player_of(rep::EntityId) const;
    bool part_pose(rep::PeerId, int part, Pose& out) const;
    /// The same as it is seen on this machine: my own body stands otherwise for my own eyes. `read`, `dt`: Me::seen_pose().
    bool seen_pose(rep::PeerId, int part, Pose& out, const local::Player& read, float dt) const;

private:
    bool mine(const rep::Entity& e) const { return registry_ && e.owner == registry_->self(); }

    rep::Replicator* registry_ = nullptr;
};

}  // namespace coop::bodies
