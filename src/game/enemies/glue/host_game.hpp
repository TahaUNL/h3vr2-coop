// What the host's side of the core asks of the game and of the other features.
#pragma once

#include "il2/il2.hpp"

#include <random>
#include <unordered_map>

#include "game/enemies/glue/own_people.hpp"
#include "game/enemies/host.hpp"
#include "il2/guard.hpp"

namespace game {
struct ItemDef;
struct Sosig;
}  // namespace game

namespace coop::enemies::glue {

class GameHost final : public HostGame {
public:
    /// `singles`: the guard around one enemy, drone or order. When it fails, the others go on.
    explicit GameHost(Feature& singles) : singles_(singles), random_(std::random_device{}()) {}
    /// The core that this serves, which is made after it.
    void set_core(const Host* core) { core_ = core; }

    void list_enemies(std::vector<Thing>&) override;
    void list_drones(std::vector<Thing>&) override;
    bool only_people() override { return in_the_hub(); }
    void missing(std::vector<EnemyInfo>& out) override { OwnPeople::missing(out); }
    std::unique_ptr<RealEnemy> enemy(Thing) override;
    std::unique_ptr<RealDrone> drone(Thing) override;
    bool eyes(rep::PeerId, Vec3&) override;
    bool looks_on(rep::PeerId) override;
    bool own_eyes(Vec3&) override;
    Thing carry_out(const Order&, Thing about) override;
    void held(Thing item, rep::EntityId by, int hand) override;
    void carried(Thing item, rep::EntityId by, int link, const Pose& at) override;
    void let_go(Thing item) override;
    void give(Thing item, rep::PeerId to, int hand) override;
    rep::EntityId entity_of(Thing item) override;
    bool attempt(const char* what, void (*step)(void*), void* context) override;

    /// His growths are about to be made: by this number, which the others get as well.
    i32 seed_for_growths(::game::Sosig*);
    /// The drone that this rigid body belongs to, by instance id of its object. Null: none.
    Thing drone_with_part(i32 instance) const;
    void scene_leaving();
    void session_ended();

private:
    ::game::Sosig* make_enemy(const Order&);
    i32 number() { return i32(random_()); }

    Feature& singles_;
    const Host* core_ = nullptr;
    std::mt19937 random_;
    std::unordered_map<i32, i32> seeds_;    // by instance id of the sosig
    std::unordered_map<i32, Thing> parts_;  // of drones; only compared
    struct Kind {
        il2::Handle<::game::ItemDef> definition;  // held, or its address could be another one's some day
        bool drone = false;
        DroneKind kind = DroneKind::Weenie;
        u16 item = 0;
    };
    std::unordered_map<const ::game::ItemDef*, Kind> kinds_;
};

}  // namespace coop::enemies::glue
