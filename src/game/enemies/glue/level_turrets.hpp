// The turrets of the level: on the host it is read whom they have and where they stand still, on a client that is written.
#pragma once

#include "il2/il2.hpp"

#include <vector>

#include "game/enemies/client.hpp"
#include "game/enemies/host.hpp"
#include "game/enemies/turrets.hpp"
#include "il2/guard.hpp"

namespace game {
struct TurretFloorCeiling;
}

namespace coop::enemies::glue {

class LevelTurrets {
public:
    /// `singles`: the guard around one of them.
    LevelTurrets(AiWorld& world, Feature& singles) : singles_(singles), aims_(world) {}

    void world_opened();
    void scene_leaving();

    /// Host, on every network tick.
    void tell(const Host&);
    /// Client, before the game's scripts.
    void aim(const Client&, double now);
    /// Without a world or a session: the points that were aimed at go.
    void rest(double now) { aims_.update(now); }

    int count() const { return int(all_.size()); }

private:
    struct One {
        TurretKey key = 0;
        il2::Handle<::game::TurretFloorCeiling> turret;  // the only kind there is
        double heard = 0;  // the newest value that was read
        int failures = 0;
        /// After five errors it is left alone until the next scene.
        bool works() const;
    };
    void find();
    TurretAim read(::game::TurretFloorCeiling&, const Host&) const;
    void write(One&, ::game::TurretFloorCeiling&, const TurretOrder&, const Client&, float level_time, double now);

    Feature& singles_;
    TurretsHost host_;
    TurretsClient client_;
    AimPoints aims_;
    std::vector<One> all_;
    bool found_ = false;
    std::vector<TurretNow> now_;
};

}  // namespace coop::enemies::glue
