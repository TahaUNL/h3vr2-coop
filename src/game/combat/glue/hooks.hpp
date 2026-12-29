// Where the game tells the core what happens on this machine, and asks what it may do.
#pragma once

#include <array>
#include <optional>
#include <vector>

#include "game/combat/core.hpp"
#include "game/combat/glue/game_port.hpp"
#include "gen/Footlong.Ballistics/ProjectileEvent.layout.hpp"
#include "gen/UnityEngine.CoreModule/NativeArray.layout.hpp"
#include "il2/guard.hpp"

namespace game {
struct Barrel;
struct BluntHitSummary;
struct Chamber;
struct Collider;
struct Component;
struct FirearmBase;
struct SimpleGun;
struct SosigGun;
struct SosigHands_Hand;
struct Weenie;
enum class EventTracker_EventType : coop::i32;
}  // namespace game

namespace coop::combat::glue {

class Hooks {
public:
    Hooks(Core& core, GamePort& port, Feature& combat, Feature& effects) : core_(core), port_(port), combat_(combat), effects_(effects) {}
    /// Once. Without a session every callback lets the game do what it wants.
    void install();

    /// combat::touches_me()
    bool touches_me(Vec3 a, Vec3 b, float radius, ::game::Collider*& box);
    void frame() { blow_at_.reset(), goes_off_ = {}; }

private:
    using Events = ::game::NativeArray<::game::ProjectileEvent>;

    void install_projectiles();
    void install_guns();
    void install_explosions();
    void install_blows();
    void install_player();

    void filter(::game::NativeArray<Events>&);
    void hurt_me();
    void show_impacts();
    /// What others' bullets have struck, for the ears of the enemies (docs/COMBAT.md, 5).
    void cow();
    void firearm_fires(::game::FirearmBase*, ::game::Chamber*, ::game::Barrel*);
    void toy_fires(::game::SimpleGun*);
    void enemy_fires(::game::SosigGun*);
    void enemy_has_fired(::game::SosigGun*);
    /// False: it must not happen here.
    bool may_explode(::game::Component* grenade, ::game::GameObject* bursts, const Pose&);
    /// Takes out of what the physics has found for an explosion whom that must not reach. How many are left.
    i32 without_the_spared(il2::Array<::game::Collider*>& found, i32 n);
    /// Part of the body of another player whom my weapons do not hurt.
    bool is_spared(::game::Component*) const;
    void swings(::game::SosigHands_Hand*);
    /// False: the picture of a drone was struck; it goes to the host.
    bool drone_may_feel(::game::Weenie*, const ::game::BluntHitSummary&);
    bool counts(::game::EventTracker_EventType, il2::Object* source, il2::Array<il2::Object*>* data);

    Core& core_;
    GamePort& port_;
    Feature &combat_, &effects_;

    std::vector<Core::Verdict> verdicts_;
    std::vector<::game::ProjectileEvent> shown_, harmless_, heard_;   // of this frame, to be seen; to be heard by enemies
    std::array<std::vector<::game::ProjectileEvent>, kBoxes> on_me_;  // of this frame, as the game is told of them
    std::optional<Vec3> blow_at_;                                     // the same of the blow that comes now
    /// A gun fires that is not told about: only its projectiles get a tag.
    void untold(Tag);
    bool was_untold();
    bool untold_ = false;
    /// Whose grenade makes its explosion on this machine in this moment, and whose deed that is (Core::enter()): in whose hand it has been last, or who has shot this drone.
    struct {
        rep::PeerId by = rep::kNoPeer, doer = rep::kNoPeer;
    } goes_off_;
    i32 rounds_ = 0;  // of the gun of an enemy that fires
};

}  // namespace coop::combat::glue
