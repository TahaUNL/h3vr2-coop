// The players as bodies: where the others are and what they look like here, what they see of me, and who is
// alive (docs/BODIES.md). This is all that the other features see of it. Everything works without a session;
// there is nobody else then.
#pragma once

#include <memory>
#include <span>
#include <utility>

#include "base/math.hpp"
#include "game/local_player.hpp"
#include "game/puppet/marks.hpp"
#include "rep/types.hpp"

namespace coop::mod {
class Module;
}

namespace game {
struct Collider;
}

namespace coop::bodies {

enum class Life : u8 {
    Waiting,   // in the scene, but he has not come out of a tube yet
    Arriving,  // in his tube, and the others see it let him out
    Alive,
    Dead,
    Leaving,   // on his way to another scene
};

/// Parts of a player's entity, for app::pose_of() and app::identify(). For my own player app::pose_of() says where I see his links myself, for
/// what sticks in them; part_pose() below says where the others see them and where they are hit. For everybody else both say the same.
enum Part : int {
    // The links of his body, as in puppet::Link. A blade that sticks in him is sent relative to one of these.
    kLowerLegs, kUpperLegs, kTorso, kHead,
    // What bullets and the blows of enemies meet: the same links as they are drawn in this frame, with their swaying (kHitLinks +
    // puppet::Link), and his hands. identify() finds these for bullets.
    kHitLinks = 8, kHitLeftHand = 12, kHitRightHand,
    // Wrists, as drawn.
    kLeftWrist = 16, kRightWrist,
    // Where his slots hang: kSlots + local::Worn, or + local::kShoulder.
    kSlots = 32,
};

/// The layer of what bullets meet of the players. Nothing of the game is on it and nothing of the game asks for it: its own boxes of its
/// player stay on layer 11, for lasers and for whoever else looks for a player there.
inline constexpr int kLayerOfShapes = 14, kLayerOfBoxes = 11;

/// Another player, as this machine shows him in this frame. What he is called says mod::session::player().
struct RemotePlayer {
    rep::PeerId peer = rep::kNoPeer;
    rep::EntityId entity = rep::kNoEntity;

    Life life = Life::Waiting;
    float health = 0;          // 0 to 1
    bool ghost = false;        // enemies do not see him
    bool quad_damage = false;
    bool in_menu = false;
    bool sits = false;         // he plays sitting: his belt and his vest hang higher than those of the others
    bool silent = false;       // his headset is off or his network is gone: he stands where he was
    bool in_mirror = false;    // his image is seen in the mirror of the hub

    /// His body stands here. If not (grinder, dead, still being built), the poses below are old.
    bool shown = false;
    int deaths = 0;            // in this level, as he says
    /// They are of his present life, whether he is shown or not.
    bool here = false;
    /// A tube is letting him out: he is seen, and nothing reaches him.
    bool comes = false;
    Pose eyes;                 // world
    Vec3 feet;
    float yaw = 0;             // of the torso, radians
    Vec3 velocity;             // of his feet

    /// Something that wants to shoot or follow somebody may take him.
    bool targetable() const { return life == Life::Alive && !ghost && !silent; }
    /// Bullets and blows can reach him here.
    bool can_be_hit() const { return shown && life == Life::Alive && !silent && !comes; }
};

/// Everybody else who is in this world, as of now: also inside the callbacks of the registry. Look again in the
/// next frame.
std::span<const RemotePlayer> others();
/// Null: not in this world, or it is me.
const RemotePlayer* other(rep::PeerId);

/// The entity that stands for this player, me included. kNoEntity: he is not in this world.
rep::EntityId entity_of(rep::PeerId);
/// The player whose entity this is. kNoPeer: it is something else.
rep::PeerId player_of(rep::EntityId);

/// World pose of a Part. False: he is not here, or not shown.
bool part_pose(rep::PeerId, int part, Pose& out);

/// What becomes of something that he has in this hand while he is in a tube.
enum class InTube : u8 {
    No,      // he is in none
    Unseen,  // nothing of him has come out of it yet
    Comes,   // it is seen with his hand, `moved` from where it is
};
InTube in_tube(rep::PeerId, int hand, Vec3& moved);

/// What another player wears in a slot (local::Worn), also the belt that nobody sees. kNothing: nothing, or he is not here.
local::ItemIndex worn(rep::PeerId, int slot);

// ---- the mirror in the hub

/// The glass, while my player stands before it: its z axis is the direction in which it reflects. Null: he does not, or this scene has none.
/// Valid from the game's scripts of this frame on.
const Pose* glass();
/// World pose of a Part of the body whose reflection is seen in it. For my own player that is the figure that the game shows there: it hangs from
/// his head, and is a little beside the body that the others see. False: no image of him is seen.
bool reflected(rep::PeerId, int part, Pose& out);

struct Lives {
    int alive = 0;  // also who is in his tube or on his way out
    int dead = 0;
    int away = 0;   // silent, loading, not arrived yet: they count for nothing
    /// The run is lost: somebody is dead and nobody is alive.
    bool lost() const { return alive == 0 && dead > 0; }
};
/// Of everybody, me included.
Lives lives();

// ---- me

/// What the others see me do. The scene and run features say it; Alive after Dead, and Arriving, begin a new
/// life with a clean body. Dead also happens by itself when the game says so.
/// `deaths`: how often he has died in this level by his own count; the host hears it by this.
void set_life(Life, int deaths = 0);
/// He comes back into a level in which he is out until the next one: he is dead from now on, and has not died here.
void lie_down(int deaths);
Life my_life();

/// My own body below my eyes, with or without a session.
void show_own_body(bool);

/// Somebody else sees my player here, and what he sees of him stands there for bullets and blows to meet (kHitLinks …). False: the
/// game's own boxes are all that there is of him.
bool body_can_be_hit();
/// The part of my player that this collider is: kHitLinks …. -1: none.
int part_of_me(::game::Collider*);
/// The game is about to hear of a hit at `told`, where its own box stands for his body. Really it was this place of this link, in its
/// space; link -1: a hand. The wound goes there. Forgotten with the frame.
void really_hit(Vec3 told, int link, Vec3 at);

/// While it lives, what my player suffers leaves these wounds on him and not the one that the game's rule
/// gives; none: it leaves nothing. For blades and blows of other players: their machine has painted them already.
/// Not for those of enemies.
class Wounds {
public:
    explicit Wounds(std::span<const puppet::Mark> marks) : before_(current_), marks_(marks) { current_ = this; }
    ~Wounds() { current_ = before_; }
    Wounds(const Wounds&) = delete;
    Wounds& operator=(const Wounds&) = delete;

    static Wounds* current() { return current_; }
    /// Once: the game can take one blow for several.
    std::span<const puppet::Mark> take() { return std::exchange(marks_, {}); }

private:
    inline static Wounds* current_ = nullptr;
    Wounds* before_;
    std::span<const puppet::Mark> marks_;
};

/// Wounds that hurt nobody any more: of a blow that was taken into account already.
void add_wounds(std::span<const puppet::Mark>);

/// What a hit on me would have done to the limbs of an enemy. I feel nothing of it while I live, but it decides
/// what comes off when I die. `integrity` out of 100, `severed` out of 1 for the joint below the link.
void strain(int link, float integrity, float severed);

// ---- what I do to others

/// My blade or fist has painted these marks on his body here, and this is how they are sent to him, if they are. When they come
/// back among his wounds they are not painted a second time; when they do not come back they did not count, and
/// go after a few seconds.
void painted_here(rep::PeerId, std::span<const puppet::Mark>);

/// Comes after the items, whose places the hands need.
std::unique_ptr<mod::Module> make_module();

}  // namespace coop::bodies
