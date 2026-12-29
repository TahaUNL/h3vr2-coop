// What others have done, as it is seen and heard here: shots, the impacts of bullets that the game must not get, what
// enemies have launched, explosions, crushed capsules.
#pragma once

#include <deque>
#include <map>
#include <vector>

#include "game/combat/glue/carrier.hpp"
#include "game/combat/glue/gear.hpp"
#include "game/combat/port.hpp"
#include "game/combat/shots.hpp"
#include "il2/runtime.hpp"

namespace game {
struct GameObject;
struct Interactable;
struct ProjectileImpactEffectDef;
struct Rigidbody;
struct SurfaceMaterial;
struct Transform;
}  // namespace game

namespace coop::combat::glue {

class Pictures {
public:
    explicit Pictures(Gear& gear) : gear_(gear) {}
    /// Once per frame in a session: what the first hit needs is loaded before it comes, and what others hold goes on with their hands.
    void prepare(float dt, bool friendly_fire);
    /// The session is over. Those that still fly go too: nobody would hold them back any more.
    void end(double now);
    /// Nothing of the scene lives any more.
    void forget();

    // ---- shots
    /// The muzzle of this gun as it stands here. Null: it does not.
    ::game::Transform* muzzle(rep::EntityId gun, int barrel);
    /// Its sound and its flash. `from`: the player who has fired it, or the host for an enemy of hers.
    void shot(const Shot&, rep::EntityId gun, rep::PeerId from);
    /// A real projectile of the game. The number is 0 when there is no world for it, or nobody knows it.
    u64 fire(const Shot&, Vec3 at, Vec3 velocity, const Culprit&);

    /// Shows all that bullets of others have hit in this frame. While their projectiles live: from inside HandleFrame. `harmless`: on players
    /// whom friendly fire spares. One sees that something has met them, and no wound.
    void impacts(std::vector<::game::ProjectileEvent>& events, bool harmless);

    // ---- what enemies launch
    i32 launch(const Shot&);
    void move(i32 copy, const Flight&);
    void remove(i32 copy);
    /// In the hand of my player.
    bool held(i32 id) const;
    void let_go(i32 id);
    /// It is in no hand of another player any more.
    void release(i32 id);
    /// Host: a real one. Its name is its instance id.
    void watch(i32 id, ::game::GameObject*);
    bool flight_of(i32 id, Flight& out);

    // ----
    /// False: its prefab is still on the way.
    bool explode(const Blast&, const Culprit&, rep::PeerId hand = rep::kNoPeer);
    /// The player who has thrown what explodes here, my own too. kNoPeer: it is an enemy's, or nobody's.
    rep::PeerId thrower(::game::Component* explosion) const { return whose(explosion).by; }
    /// Core::enter()
    rep::PeerId doer(::game::Component* explosion) const { return whose(explosion).doer; }
    /// This explosion has come out of a grenade that `by` has thrown and `doer` has had in his hand last, or out of a drone that `doer` has shot.
    void note(::game::GameObject* explosion, rep::PeerId by, rep::PeerId doer = rep::kNoPeer);
    void crush(const Capsule&);

private:
    ::game::Interactable* handle_of(i32 launched) const;
    ::game::Rigidbody* body_of(i32 launched) const;
    void glide(float dt);
    ::game::Transform* flash_point(const Shot&, rep::EntityId gun);
    void write_down(const Shot&, const Kind& gun, rep::PeerId from, Vec3 at);
    /// What the body of another player is made of. Null: the game has no world for projectiles in this moment.
    ::game::SurfaceMaterial* flesh();
    /// The impact that the game shows where it does not know what something is made of. Null: not loaded.
    ::game::ProjectileImpactEffectDef* plain();

    Gear& gear_;
    std::map<i32, il2::Handle<::game::GameObject>> launched_;
    std::map<i32, Vec3> in_hands_;  // of others: how fast such a hand moves
    i32 next_copy_ = 1;
    std::map<i32, il2::Handle<::game::Transform>> behind_devices_;  // one child for each muzzle that needs it
    FirstHeard first_heard_;
    struct Fired {
        ::game::Entity entity;
        double at;
    };
    std::deque<Fired> fired_;
    il2::Handle<::game::SurfaceMaterial> flesh_, concrete_;
    struct Thrown {
        il2::Handle<::game::GameObject> explosion;
        rep::PeerId by = rep::kNoPeer, doer = rep::kNoPeer;
    };
    const Thrown& whose(::game::Component* explosion) const;
    std::vector<Thrown> thrown_;  // explosions of what players have thrown
};

/// Seconds after which the game has removed every projectile by itself.
inline constexpr double kLongestFlight = 130;

}  // namespace coop::combat::glue
