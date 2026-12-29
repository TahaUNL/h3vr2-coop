#include "game/bodies/core.hpp"

#include "base/mutation.hpp"

namespace coop::bodies {

void Core::session(rep::Replicator* registry) {
    cast.nobody();
    registry_ = registry;
    me.session(registry);
}

void Core::world_opened() {
    cast.nobody();
    me.world_opened();
}

void Core::scene_leaving() {
    cast.scene_leaving();
    me.scene_leaving();
    target.scene_leaving();
}

void Core::resynced() {
    if (registry_) cast.resynced(*registry_, registry_->self());
}

void Core::late(double now, float dt, const local::Player& my_player) {
    cast.late(now);
    me.late(now, dt, my_player);
    target.late(my_player, COOP_MUT("i_am_hit_where_i_see_myself") ? me.seen() : me.drawn(), me.entity(), !cast.others().empty());
}

Lives Core::lives() const {
    Counted everybody[rep::kMaxPeers];
    size_t count = 0;
    for (int p = 0; p < rep::kMaxPeers; p++) {
        const rep::PeerId peer = rep::PeerId(p);
        if (!registry_ ? p == 0 : peer == registry_->self()) everybody[count++] = {me.here() || !registry_, false, me.life()};
        else if (const RemotePlayer* other = cast.find(peer)) everybody[count++] = {true, other->silent, other->life};
        else if (registry_ && registry_->phase(peer) != rep::PeerPhase::Absent) everybody[count++] = {};  // still loading
    }
    return count_lives({everybody, count});
}

rep::EntityId Core::entity_of(rep::PeerId peer) const {
    if (registry_ && peer == registry_->self()) return me.entity();
    const RemotePlayer* p = cast.find(peer);
    return p ? p->entity : rep::kNoEntity;
}

rep::PeerId Core::player_of(rep::EntityId entity) const {
    if (entity == rep::kNoEntity || !registry_) return rep::kNoPeer;
    if (entity == me.entity()) return registry_->self();
    for (const RemotePlayer& p : cast.others())
        if (p.entity == entity) return p.peer;
    return rep::kNoPeer;
}

bool Core::part_pose(rep::PeerId peer, int part, Pose& out) const {
    if (registry_ && peer != registry_->self()) return cast.part_pose(peer, part, out);
    return me.part_pose(part, out) || target.part_pose(part, out);
}

bool Core::seen_pose(rep::PeerId peer, int part, Pose& out, const local::Player& read, float dt) const {
    if (registry_ && peer != registry_->self()) return cast.part_pose(peer, part, out);
    return me.seen_pose(part, out, read, dt) || target.part_pose(part, out);
}

}  // namespace coop::bodies
