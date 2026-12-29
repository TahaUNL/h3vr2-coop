// The picture of a drone on a client: the game's own prefab with its thinking taken out. It is moved by the host, shows what
// is broken on it, draws its beams, and its saw hurts my player.
#pragma once

#include "il2/il2.hpp"

#include <algorithm>
#include <functional>
#include <vector>

#include "game/content.hpp"
#include "game/enemies/client.hpp"
#include "mod/work.hpp"

namespace game {
struct GameObject;
struct ParticleSystem;
struct PulseMine;
struct SimpleFlyingRobit;
struct Transform;
struct Weenie;
struct WeenieModuleBuffing;
struct WeenieModuleSec;
}  // namespace game

namespace coop::enemies::glue {

class ShownDrone : public DronePicture {
public:
    /// Where the torso of an enemy is seen here.
    using Torso = std::function<bool(rep::EntityId, Vec3&)>;

    /// `splinters`: gets the prefab of a destroyed one, because what flies about still shows its meshes.
    ShownDrone(Feature& feature, Feature& singles, const DroneInfo&, Torso, std::vector<content::Prefab>& splinters);
    ~ShownDrone() override;

    bool complete() override;
    void hurry(float urgency) override { mod::work::set_urgency(job_, urgency); }
    void show() override;
    void pose(const Pose&) override;
    void look(const DroneLife&, bool loud) override;
    void destruct(const Pose& where) override;

    /// Once per frame.
    void step();
    /// Something is wrong with it: complete() says so, and the core makes another one later.
    void give_up() { broken_ = true, visible_ = false; }

    /// The object that carries its shapes. Null until it is built.
    ::game::GameObject* body() const { return body_.live(); }
    ::game::Weenie* weenie() const { return weenie_.live(); }
    /// Is this one of its rigid bodies? By instance id of the object.
    bool has_part(i32 instance) const { return std::ranges::find(parts_, instance) != parts_.end(); }

private:
    bool build();
    void make();
    void apply(bool loud);
    /// A break with its bang, or as if it had been broken for long.
    void break_eye(bool loud);
    void break_engine(bool loud);
    void beams();
    void door_beams();

    Feature& singles_;
    DroneInfo info_;
    Torso torso_;
    std::vector<content::Prefab>& splinters_;
    content::Prefab prefab_;
    mod::JobId job_ = 0;
    bool ready_ = false, broken_ = false, visible_ = false, destroyed_ = false;

    il2::Handle<::game::GameObject> holder_, root_, body_;
    std::vector<i32> parts_;
    il2::Handle<::game::Transform> root_transform_, body_transform_;
    il2::Handle<::game::Transform> goal_;  // the game takes it out of the drone when that begins to live
    Pose root_from_body_;
    il2::Handle<::game::Weenie> weenie_;
    il2::Handle<::game::WeenieModuleBuffing> helper_;
    il2::Handle<::game::WeenieModuleSec> warden_;
    il2::Handle<::game::SimpleFlyingRobit> hauler_;
    il2::Handle<::game::PulseMine> mine_;

    DroneLife life_;
    std::vector<il2::Handle<::game::GameObject>> beams_;  // one for each in life_.beams, of a helper
    std::vector<rep::EntityId> doors_;                    // to which there is a beam
};

}  // namespace coop::enemies::glue
