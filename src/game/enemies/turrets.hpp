// Turrets are parts of the level: every machine has them and lets them turn, aim and fire by the game's own code.
// Only the host's turrets choose their target; the others are told whom they have, and each machine lets the
// bullets hit its own player.
#pragma once

#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

#include "game/enemies/players.hpp"
#include "game/enemies/wire.hpp"

namespace coop::enemies {

/// Name of a turret on every machine (world::Key).
using TurretKey = u64;

/// Host: what a turret has in mind and where it stands, as read from it.
struct TurretNow {
    TurretKey key = 0;
    TurretAim aim;
    rep::EntityId entity = rep::kNoEntity;  // that the world feature keeps for it now
};

class TurretsHost {
public:
    /// Of all turrets of the level, once per network tick. Calls send(key, bytes) for those that have changed: the
    /// newest value of a stream of theirs. It answers with the entity that has it now; kNoEntity: again with the next tick.
    /// A turret that is as it was built is never sent: it has seen nobody and has not left its box.
    template <class F>
    void update(std::span<const TurretNow> turrets, F&& send) {
        for (const TurretNow& t : turrets)
            if (changed(t)) sent_[t.key] = {t.aim, send(t.key, pack(bytes_, t.aim))};
    }
    void clear() { sent_.clear(); }

private:
    bool changed(const TurretNow&) const;

    struct Sent {
        TurretAim aim;
        rep::EntityId entity = rep::kNoEntity;
    };
    std::unordered_map<TurretKey, Sent> sent_;
    std::vector<u8> bytes_;
};

/// What its game does with a turret at the moment.
enum class TurretState : u8 {
    Moves,
    InItsBox,  // it has power and stays down there until the next alarm
    NoPower,   // nothing until it has some again; also while its electronics are disturbed
};

/// Client: what is to be written into the turret (Threat) in every frame, from the newest value.
struct TurretOrder {
    TurretAim aim;
    double since = 0;  // when it came here

    /// How long ago it has seen its target; 0 while it sees it. After its own memory time it gives up by itself.
    double seen_ago(double now) const { return aim.sees ? 0 : double(aim.seen_ago) + (now - since); }

    /// How to put the one that stands like `here`, when its game leaves it alone. Null: it is right, or not now. `state()`: asked
    /// only when that decides.
    template <class F>
    const TurretRest* put(const TurretRest& here, F&& state) const {
        return aim.rest && *aim.rest != here && may_put(state()) ? &*aim.rest : nullptr;
    }

private:
    bool may_put(TurretState) const;
};

class TurretsClient {
public:
    /// False: it cannot be read.
    bool read(TurretKey, Bytes, double now);
    /// Null: nothing was ever said about it.
    const TurretOrder* order(TurretKey) const;
    /// How to put it, as TurretOrder::put() says. One of which nothing was ever said is as it was built.
    template <class F>
    const TurretRest* put(TurretKey key, const TurretRest& here, F&& state) const {
        static const TurretOrder as_built;
        const TurretOrder* said = order(key);
        return (said ? *said : as_built).put(here, state);
    }
    void clear() { orders_.clear(); }

private:
    std::unordered_map<TurretKey, TurretOrder> orders_;
};

/// Client: an enemy is a picture here and not in the AI world. A turret that shoots at one gets a point
/// at his head to aim at.
class AimPoints {
public:
    explicit AimPoints(AiWorld& world) : world_(world) {}

    /// The one for this enemy, moved to `head`; made when it is asked for the first time. To be asked again in every
    /// frame as long as somebody aims at him. Null: the AI world is not there.
    AiBody* at(rep::EntityId enemy, const Pose& head, double now);
    /// Once per frame, when all turrets have asked.
    void update(double now);
    void scene_leaving();
    bool busy() const { return !points_.empty() || !retired_.empty(); }

private:
    struct One {
        rep::EntityId enemy;
        std::unique_ptr<AiBody> body;
        double asked = 0;
    };
    AiWorld& world_;
    std::vector<One> points_;
    Retired retired_;
};

}  // namespace coop::enemies
