// Enemies, civilians, drones and turrets, for the other features. They live on the host, everybody else
// has pictures of them: docs/ENEMIES.md. Of the people one can talk to every machine has one that its own
// game has made, and shows that one; they are the only ones of the hub who are known here.
//
// An enemy or a drone is named by its entity. Everything here answers with null, kNoPeer or false when
// the thing is gone, and without a session.
#pragma once

#include <functional>
#include <memory>
#include <span>

#include "base/math.hpp"
#include "game/local_player.hpp"
#include "game/puppet/figure.hpp"
#include "rep/types.hpp"

namespace game {
struct Entity;  // of the game's AI world
struct GameObject;
struct Sosig;
struct SosigLink;
struct SosigProfile;
}  // namespace game

namespace coop::mod {
class Module;
}
namespace coop::puppet {
class Puppet;
struct Mark;
}  // namespace coop::puppet

namespace coop::enemies {

// ---- players in the game's AI world

/// What stands for this player in the AI world of this machine; for our own player the game's own entity.
/// Every damage that a player does carries it as its source. On the host the enemies see it, shoot at it
/// and remember it; on a client it is a name and something that turrets can aim at. The null entity while
/// he has no body in this world.
::game::Entity ai_entity(rep::PeerId);

/// The player behind the source of a damage or behind a target. kNoPeer: an enemy, a trap, nobody.
rep::PeerId player_of(::game::Entity);

enum class Noise : u8 { Shot, SubsonicShot, SuppressedShot, SuppressedSubsonicShot, Explosion };

/// Host: enemies hear what this player did there. For noises that the host's copy of the game does not
/// make by itself. Does nothing on a client.
void alert_noise(Vec3 where, rep::PeerId who, Noise);

/// Host: who of the others has made such a noise within the last second and a half. `heard` is asked for each: where it was, and how
/// loud in the numbers of the game. kNoPeer: nobody. For what hears it here and on his own machine as well, and counts for him.
rep::PeerId noise_by(const std::function<bool(Vec3 where, float volume)>& heard);

// ---- one enemy

/// The `part` of app::pose_of() and app::identify() for an enemy. For a drone it is 0.
using puppet::Link, puppet::kLowerLegs, puppet::kUpperLegs, puppet::kTorso, puppet::kHead, puppet::kLinks;

/// Host: the real one.
::game::Sosig* sosig_of(rep::EntityId enemy);
/// Host: null when that link has exploded.
::game::SosigLink* host_link(rep::EntityId enemy, int link);
/// Client: its picture. Null until it is complete.
puppet::Puppet* puppet_of(rep::EntityId enemy);
/// Both: what it is; its name is the one that a killed player reads.
::game::SosigProfile* profile_of(rep::EntityId enemy);

/// The object with the shapes of a drone: of the real one on the host, of its picture on a client. Both have the same parts in
/// the same order.
::game::GameObject* drone_of(rep::EntityId drone);

/// The enemy or drone that this object is a part of (a link, a piece of clothes, a module): of the real one on the host, of the
/// picture on a client. `link` as for app::pose_of(). What he holds in his hands is an item. kNoEntity: none, or a person whom only
/// this machine has.
rep::EntityId entity_of(::game::GameObject* part, int* link = nullptr);
/// Somebody in whom this machine's own game lives alone: he has no entity, and is no body of a player either. Nobody else sees him.
bool only_here(::game::SosigLink*);

// ---- the people one can talk to

/// This enemy is one of them.
bool is_person(rep::EntityId enemy);
/// Host: he is a merchant, or Canned Meat. What a guest does to him throws him down and is seen on him, and takes nothing from his life: only the host can kill him (docs/ENEMIES.md, 3b).
bool spared_by_guests(rep::EntityId enemy);
/// Client: this one of my own game is a picture of the host's. What happens to him has happened there, and is not for this machine to write down; his death does not cost
/// my player his merchant.
bool common_person(::game::Sosig*);
/// Client: whom my own game has made, and who is the picture of this person here. Null: he is no person, or does not stand here.
::game::Sosig* own_person(rep::EntityId);
/// Client: a person who does not stand here, because my player has not found him or this feature is switched off. Nothing of him is to be seen or heard.
bool unseen(rep::EntityId);
/// Client: so near to this place stands one of the people whom my own game has made and who is nobody's picture (only_here). At the host nobody is there.
bool mine_alone_near(Vec3 at, float within);
/// Client: this hand is closed around what such a person wears, and the thing itself is to come into it (items::give).
bool waits_for_a_piece(local::Hand);

/// Client: my hit has painted these marks on his picture here, and this is how they are sent to the host, if they are. When they
/// come back among his wounds they are not painted again; when they do not, they go after a few seconds.
void painted_here(rep::EntityId enemy, std::span<const puppet::Mark>);

/// Host, on a network tick: a sample of him is taken now, and of what he has in his hands as well. Far ones are
/// sent seldom; what they carry has to go the same way, or it costs more than they do.
bool sample_due(rep::EntityId enemy);
/// Both: the time between two of them, for rep::Track::push().
double sample_interval(rep::EntityId enemy);
/// Host: a hand of a player holds a blade in him. The others see that hand where they see him, so he is told as often as somebody who fights, for a second from now on.
void led_by_a_blade(rep::EntityId enemy);

/// Host, before an item goes to a player who has asked for it: the enemy who has it in his hand or on his
/// body lets go, and notices who took it. False: no enemy has this item.
bool let_player_take(::game::GameObject* item, rep::PeerId player);

/// Host: a blade that a guest's hand pulls at is in this link, or is not any more. The game makes what is joined to something in a hand as light as what is in the hand
/// itself, and heavier when that one has Muscle Meat (`strong`), and asks only the hands of its own player. To be said before every step of the physics.
void hangs_on_a_hand(rep::EntityId enemy, int link, bool is, bool strong);

/// Host, for the items when they were switched off for a while: what the enemies have in their hands and on their bodies is told
/// to them once more. Otherwise only what changes is told.
void tell_belongings_again();

/// Host: everybody whom the level has from its beginning is there, also those who come on top for more than one player. Nobody is let
/// in before. True in any other scene.
bool ready();
/// Host: who that was. `added_…` are not in the others; there are none in a level for one.
struct Crowd {
    int fighters = 0, civilians = 0, drones = 0;
    int added_fighters = 0, added_drones = 0;
};
Crowd crowd();

std::unique_ptr<mod::Module> make_module();

}  // namespace coop::enemies
