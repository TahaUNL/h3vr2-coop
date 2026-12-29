// What this feature needs from the game. The glue implements it with puppets, colliders and canvases, the tests
// with a made-up scene. A function may throw unless it says otherwise: then the player it was about is taken out of
// the scene, left alone for a while and tried again. What is called in every frame is called with the same values most
// of the time: only a change may cost something.
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <span>

#include "game/bodies/fields.hpp"
#include "game/bodies/playback.hpp"
#include "game/bodies/shapes.hpp"
#include "game/puppet/marks.hpp"
#include "game/puppet/puppet.hpp"
#include "game/scene/scene.hpp"

namespace coop::bodies {

/// Something on which the wounds of a player are painted.
class Skin {
public:
    /// What of it is ours leaves the scene, also when the game has destroyed a part of it before. Does not throw.
    virtual ~Skin() = default;
    /// He has no wounds any more: the paint goes, and nothing runs.
    virtual void wipe() = 0;
    /// `splash`: it happens now.
    virtual void paint(const puppet::Mark&, bool splash) = 0;
    /// Mustard runs from this wound and no longer from the last one: at first that much per second, then less and less by
    /// itself (Puppet::bleed()), also when he has fallen.
    virtual void bleed(const puppet::Mark&, float rate) = 0;
};

/// One of the figures that the game itself draws of my player: the small one in the menu on his wrist, on the page of what he wears, and the one
/// behind the glass of the hub. They are the game's; only what is painted on them is ours while others are there.
class Likeness : public Skin {
public:
    /// It is switched on: he sees it, or will in a moment. Only then painting it is worth the work.
    virtual bool seen() = 0;
    /// It has been switched on in this scene: the one in the menu when he has turned to its page for the first time, the one behind the glass from the start. From then on the
    /// game paints on it whatever hurts somebody who is alone, whether he looks or not.
    virtual bool begun() = 0;
    /// It stands behind the glass: what he has on his right is on its left.
    virtual bool mirrored() const = 0;
};

/// A figure of a player: a puppet with hands. Nothing of it is there until step() has built it. On every machine, the
/// host included, the game does nothing to it by itself: no speech, pits, healing or after-effects of blasts (map 02,
/// 6.8). SosigHands.DropAll passes when it comes from OnDisable.
class Figure : public Skin {
public:
    enum class As : u8 {
        Other,   // another player
        Image,   // of another player in the mirror; nothing can touch it
        Own,     // mine, seen from my eyes, which are in its head: without hands, not drawn by scopes
        Fallen,  // mine, as I leave it behind: without hands
    };

    /// One piece of the work that waits. True: nothing waits any more. Throws: there will be no body; a piece of
    /// clothing that cannot be put on is no reason for that, it is left out.
    virtual bool step() = 0;
    /// The game has destroyed it. Does not throw.
    virtual bool gone() const = 0;
    /// What it wears, from the next step on. Asked for before the first step, and again when it changes. Hard parts
    /// (helmet, glasses, backpack) are plain children of their link and never joined to it with Affix: otherwise both are
    /// one body for the physics, and moving the link moves something else.
    virtual void dress(const Outfit&) = 0;

    // ---- only when step() has been true once
    /// Nothing splashes and nothing runs from one that is not seen.
    virtual void show(bool visible) = 0;
    /// Hands, blades and blows reach it while it is shown.
    virtual void solid(bool) = 0;
    /// He is away: the colour goes.
    virtual void pale(bool) = 0;
    /// Once per frame, world. `late`: after the game's scripts, which have made the skin of this frame already. It has to
    /// be made again: SosigSkeleton.frameMatricesFrame = -1, then ApplySkinning of each of its skinners.
    virtual void pose(const puppet::Links&, const Pose (&wrists)[local::kHands], const local::Fingers (&)[local::kHands], bool late) = 0;

    /// It falls and lies by itself from now on. Bullets, blasts and hands reach it; it has no hands any more, and what
    /// hits it is no hit on the player. VirtualRigidbody.set_IsKinematic does nothing when its own flag says so already:
    /// it is set on both bodies. The links weigh what puppet::kLinkMass says. `tall`: its joints are open by
    /// puppet::joints_of_a_corpse(), and stay so.
    virtual void fall(const puppet::Motions&, float tall) = 0;
    /// Fallen: the link bursts, the joint below it opens. With sound and splash; the wound of the stump is painted already.
    /// `force`: 1 when it is shot to pieces, 0 when its time is over (Puppet::explode_link()).
    virtual void burst(int link, float force) = 0;
    virtual void sever(int link) = 0;
    /// Fallen: what my player has done to it since the last time.
    virtual std::span<const puppet::Hit> hits() const = 0;
};

struct Tag {
    Pose at;  // of its middle, world
    float health = 0;
    bool in_menu = false, away = false;
};

struct Mirror {
    Pose plane;  // its z axis is the direction in which it reflects
    Box box;     // whoever stands in it is seen
    bool on = false;  // I stand in it myself
};

class Stage : public Things {
public:
    virtual ~Stage() = default;

    // ---- figures
    /// Null: there can be none in this scene (start screen, scoreboard, not loaded yet).
    virtual std::unique_ptr<Figure> figure(Figure::As, rep::PeerId, rep::EntityId) = 0;
    /// The work queue (mod/work.hpp): calls `step` until it returns true or throws. `urgency`: seconds of head start.
    virtual u32 work(const char* what, float urgency, std::function<bool()> step) = 0;
    virtual void hurry(u32 job, float urgency) = 0;
    /// Not from inside its own step. Unknown and finished jobs are ignored. Does not throw.
    virtual void cancel(u32 job) = 0;
    virtual bool working(u32 job) = 0;

    // ---- what else belongs to another player; made when it is first needed
    /// What bullets and blows meet of him. Null: nothing. The entity and the part (kHitLinks …) are what identify() answers for these
    /// colliders.
    virtual void shapes(rep::PeerId, rep::EntityId, const HitShapes*) = 0;
    /// What the beams of lasers end at, and nothing else: only while my_shapes() stand, or bullets would meet these too. Null: nothing.
    virtual void boxes(rep::PeerId, const GameBoxes*) = 0;
    /// A kinematic body on the layer that only my mover feels. First its place (Rigidbody.position), then its radius:
    /// a new radius counts at once, a moved Transform one physics step later, and in between it would push me.
    virtual void block(rep::PeerId, const Blocker&) = 0;
    /// His name above his head, as he is called now. Null: no tag.
    virtual void tag(rep::PeerId, const Tag*) = 0;
    /// He is gone, or the scene is: all of these with him.
    virtual void forget(rep::PeerId) = 0;
    /// One hears his foot come down there (sound::step()).
    virtual void step(Vec3 at, float intensity, float pitch) = 0;

    /// My player cries (sound::cry()): from his head, which is there.
    virtual void cry(rep::EntityId me, Vec3 head, bool dying) = 0;

    // ---- questions
    /// Another player is not there yet, or a grinder has taken him (scene::hides_body()).
    virtual bool hides(rep::PeerId) = 0;
    /// A tube lets him out (scene::birth()).
    virtual std::optional<scene::Birth> birth(rep::PeerId) = 0;
    /// Null: no mirror in this scene.
    virtual const Mirror* mirror() = 0;
    /// Something on which a player can stand is just below his feet. Asked when somebody else makes a step.
    virtual bool ground_below(Vec3 feet) = 0;

    // ---- me
    /// What bullets and blows meet of my own player, while there is somebody who sees him. Null: nothing but the game's own boxes.
    virtual void my_shapes(rep::EntityId, const HitShapes*) = 0;
    /// What a hand of mine holds: the item and where it is, for the same moment that its own stream gets.
    struct Held {
        rep::EntityId item = rep::kNoEntity;
        Pose at;
    };
    virtual Held in_hand(int hand) = 0;
    /// The figures that the game draws of my player itself, always the same ones in the same order as long as the scene stands; none: they are not
    /// there yet. The first call in a scene looks for them. Valid until the scene goes.
    virtual std::span<Likeness* const> my_images() = 0;
    /// A short message, that only he sees.
    virtual void say(const char* title, const char* text) = 0;

    /// Called from inside a catch block: writes down what was thrown. Does not throw.
    virtual void failed(const char* what) = 0;
};

/// False: it has thrown. One player who makes trouble does not stop the others.
template <class F>
bool attempt(Stage& stage, const char* what, F&& f) {
    try {
        f();
        return true;
    } catch (...) {
        stage.failed(what);
        return false;
    }
}

}  // namespace coop::bodies
