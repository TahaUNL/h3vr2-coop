// The game's AI world, a world of Unity entities, behind the port of players.hpp.
#pragma once

#include <memory>
#include <vector>

#include "game/enemies/players.hpp"
#include "gen/Unity.Entities/Entity.layout.hpp"

namespace coop::enemies::glue {

class GameAiWorld final : public AiWorld {
public:
    std::unique_ptr<AiBody> make(rep::PeerId, const Pose& eyes) override;
    std::unique_ptr<AiBody> make_aim_point(const Pose&) override;
    void set_own_neutral(bool) override;

    /// This entity stands for one of the others, or for one who has been here in this scene and has left.
    bool is_somebody_elses(::game::Entity) const;
    void scene_leaving() { others_.clear(); }

private:
    std::vector<::game::Entity> others_;
};

inline bool same(::game::Entity a, ::game::Entity b) { return a.Index == b.Index && a.Version == b.Version; }
inline bool is_null(::game::Entity e) { return e.Index == 0 && e.Version == 0; }

/// The null entity for null.
::game::Entity entity_of(const AiBody*);
/// Our own player's, which the game has made.
::game::Entity own_entity();

}  // namespace coop::enemies::glue
