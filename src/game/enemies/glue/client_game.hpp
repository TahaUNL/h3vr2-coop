// What the client's side of the core asks of the game and of the other features.
#pragma once

#include "il2/il2.hpp"

#include <unordered_map>
#include <vector>

#include "game/content.hpp"
#include "game/enemies/client.hpp"
#include "game/enemies/glue/own_people.hpp"
#include "il2/guard.hpp"

namespace coop::enemies::glue {

class ShownBody;
class ShownDrone;

class GameClient final : public ClientGame {
public:
    /// `singles`: the guard around one enemy or drone. When it fails, the others go on.
    GameClient(Feature& feature, Feature& singles) : feature_(feature), singles_(singles) {}
    /// The core that this serves, which is made after it.
    void set_core(const Client* core) { core_ = core; }

    std::unique_ptr<EnemyPicture> picture(rep::EntityId, const EnemyInfo&, u32 worn) override;
    std::unique_ptr<DronePicture> picture(rep::EntityId, const DroneInfo&) override;
    void died(rep::EntityId, const EnemyInfo&, rep::PeerId killer, EnemyPicture*) override;
    void died(rep::EntityId, const DroneInfo&, rep::PeerId killer, DronePicture*) override;
    bool item_shown(rep::EntityId) override;
    bool in_hand(int hand, rep::EntityId& enemy, int& piece) override;
    bool body_in_hand(int hand, rep::EntityId& enemy, BodyPull& how) override;
    void open_hand(int hand) override;
    Vec3 my_eyes() override;
    bool attempt(const char* what, void (*step)(void*), void* context) override;

    /// Once per frame, when the core has moved everybody.
    void step(float dt);
    /// Whose picture this rigid body belongs to, by instance id of its object. kNoEntity: it is no drone's.
    rep::EntityId drone_with_part(i32 instance) const;
    void scene_leaving() {
        splinters_.clear();
        people_.scene_leaving();
    }
    /// The core is gone, and with it all pictures.
    void session_over() { people_.session_over(); }
    /// This hand of my player is closed around a piece of somebody's clothes that can be taken off him, and the thing itself is to come into it.
    bool waits_for_a_piece(int hand) const;
    int shown_enemies() const { return int(enemies_.size()); }
    /// How many people are shown, and how many of them are led.
    void people(int& shown, int& led) const;
    int exchanged() const { return people_.exchanged(); }
    int shown_drones() const { return int(drones_.size()); }

private:
    template <class Picture, class Base>
    class Listed;

    Feature &feature_, &singles_;
    const Client* core_ = nullptr;
    std::unique_ptr<EnemyPicture> person(rep::EntityId, const EnemyInfo&);

    OwnPeople people_;
    std::unordered_map<rep::EntityId, ShownBody*> enemies_;
    std::unordered_map<rep::EntityId, ShownDrone*> drones_;
    std::vector<content::Prefab> splinters_;
};

}  // namespace coop::enemies::glue
