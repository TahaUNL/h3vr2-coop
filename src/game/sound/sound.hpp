// What one player does is heard by everybody, once, from the place where it is seen (docs/SOUND.md). For the sounds
// that the game makes nobody has to call anything: they are noticed where the game makes them. This is all that the
// other features see of it. Everything works without a session too; then only my player hears something.
#pragma once

#include <array>
#include <memory>
#include <string>
#include <string_view>

#include "base/math.hpp"
#include "base/types.hpp"
#include "rep/types.hpp"

namespace coop::mod {
class Module;
}

namespace coop::sound {

/// A sound of the game: the identifier in an FMODUnity.EventReference, in the order of its memory. All zero: none.
struct Event {
    std::array<u32, 4> id{};

    explicit operator bool() const { return id != std::array<u32, 4>{}; }
    friend bool operator==(const Event&, const Event&) = default;
};

/// By its name in the sound banks, "event:/Sfx/UI/ui_Fail". None when the content of the game does not use it.
Event named(std::string_view name);
/// The last part of that name, for the log: "ui_Fail". Of what the content does not use, its identifier.
std::string name_of(const Event&);

/// What the others hear when a player does something that sounds like this for himself. Nearly always the same. But some
/// sounds are for the ears of the game's own player only, his shots above all: they have no place and no distance, and
/// played for somebody else they are heard as if I had made them. For these it is the sound that the game has for an
/// enemy who does the same, or none: then nobody else hears anything of it.
/// Whoever plays what another player has done asks this first; what is told has gone through it already. Nobody asks it
/// for what my own player does.
Event for_others(const Event&);

/// The mod's table has it. If not, this is another build of the game or somebody has added something to it, and for_others() knows nothing about it.
bool is_known(const Event&);
enum class Gun : u8 { Pistol, Rifle, Shotgun };
/// What the others hear of a gun whose own shot is not known: that of an enemy with a gun of this kind.
Event shot_for_others(Gun, bool suppressed);

/// A sound of the mod's own, for everybody: here at once, for the others at the moment for which they see my player.
/// Inside Quiet and inside game::Applying it is heard here only.
void play(Event, Vec3 where);
/// The same from something that moves. `part`: as for app::pose_of().
void play(Event, rep::EntityId from, int part = 0);

/// While it lives, everything that is heard here is told to nobody: for what each machine shows by itself, outside of
/// game::Applying. (Inside game::Applying the gate knows by itself what the others hear anyway.)
class Quiet {
public:
    Quiet() { depth_++; }
    ~Quiet() { depth_--; }
    Quiet(const Quiet&) = delete;
    Quiet& operator=(const Quiet&) = delete;

    static bool active() { return depth_ > 0; }

private:
    inline static int depth_ = 0;
};

/// The steps of an enemy who is only a picture here: the game's own law (SosigBody.TickFootsteps) with the speed of his
/// legs as they are shown. Every machine makes them for itself.
class Steps {
public:
    /// Once per frame while he is on his feet. `legs`: his lowest link, world.
    void walk(Vec3 legs, float dt);
    /// He has fallen, is dead, or was put somewhere else.
    void stop() { *this = {}; }

    /// The law without the sound. True: a foot comes down now, this loud and this high.
    bool next(Vec3 legs, float dt, float& intensity, float& pitch);

private:
    bool walking_ = false;
    Vec3 legs_;
    float speed_ = 0;    // m/s, evened out
    float way_ = 0;      // to the next step, 0 to 1
    float average_ = 0;  // of the pace since the last step
    int samples_ = 0;
};

/// The steps of another player: the same law, and the same sound, lower and calmer than an enemy's at that speed, so that the ear can tell
/// them apart. What is known of him is where his head is. His feet stay where they are as long as he only leans, nods, crouches, turns on the
/// spot or trembles, and come along when his neck has gone further than that. When he sets out the first foot comes down as soon as he is
/// further away than anybody leans: so one also hears who goes one step at a time.
class PlayerSteps {
public:
    /// Once per frame while he is on his feet, as he is shown. True: a foot comes down now, this loud and this high.
    bool next(const Pose& eyes, float dt, float& intensity, float& pitch);
    /// He is not on his feet, or was put somewhere else.
    void stop() { *this = {}; }

private:
    Steps law_;
    bool known_ = false;
    Vec3 neck_, feet_;  // the height of `feet_` is that of his neck when he last stood still
    bool sets_out_ = true;
    float speed_ = 0;   // of his neck, m/s, evened out
    Vec3 gone_;         // the way of his feet, laid out straight
    float way_ = 0;     // of it since the last step, metres
    float rests_ = 0;   // seconds since they have moved
    bool due_ = false;  // by the law a foot comes down
    float intensity_ = 0, pitch_ = 0;
};
/// It is heard from there, quieter behind walls. Every machine makes it for itself.
void step(Vec3 where, float intensity, float pitch);

/// When a player who is hurt cries: the law of the game for its figures (SosigBody.TookDamage, AIManager.SetGlobalCooldown). Of the hundred that a
/// limb has they bear three before they say something, and then nothing for about a second, however often they are hit. A player has a
/// hundred too.
class Cries {
public:
    /// Whenever he has lost something, at most once per frame: so much of his hundred. True: he cries now.
    bool hurt(float lost, double now);
    /// Another life.
    void stop() { *this = {}; }

private:
    float bears_ = 0;  // what he has lost since he last wanted to cry
    double quiet_until_ = 0;
};
/// My player cries, because he is hurt or because he dies, with the voice that the game has for its figures: from this part of him, and quieter
/// behind walls. Everybody else hears it, once. He himself does not: for his own ears the game has another sound.
void cry(rep::EntityId from, int part, Vec3 where, bool dying);

std::unique_ptr<mod::Module> make_module();

// What the other features can rely on:
// - A sound is told to the others only when no other machine makes it by itself. Which kind of sound that is, says the
//   table in tools/sounds/roles.txt.
// - Not told, because it happens on every machine: what follows from a state of the level (doors, shared levers,
//   breakables, alarms), shots, impacts, explosions, bursting bodies, bleeding, steps, tubes and grinders.
// - Told from here: handling of things, collisions of what is mine, blows and cuts, what meets the armour of my player,
//   his cries, a powerup that is crushed, buttons, cash machines, vending machines and the like, and on the host what enemies and drones
//   say, their engines included.
// - Not told either: spent cases and splinters that fall. Every machine has its own.
// - The code of an item that somebody else owns may run here: its sounds are swallowed.

}  // namespace coop::sound
