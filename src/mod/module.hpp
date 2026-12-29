// The base of every feature, and what a feature may ask the mod for. When what is called:
// docs/MOD.md, sections 2 and 3. Every call of the mod into a module runs inside the guard of its
// `feature`.
#pragma once

#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "base/math.hpp"
#include "base/types.hpp"
#include "il2/guard.hpp"
#include "rep/types.hpp"

namespace game {
struct Collider;
}

namespace coop::rep {
struct Entity;
class Replicator;
}  // namespace coop::rep

namespace coop::mod {

struct Frame {
    double now = 0;   // monotonic seconds of this machine; never Unity's time
    float dt = 0;     // since the last frame, at most 0.1
    u64 number = 0;
    bool black = false;  // nothing can be seen (loading, black fade)
};

/// What a collider of the game stands for.
struct Identity {
    rep::Entity* entity = nullptr;
    int part = 0;       // link of a body, part of a hit shape, item of a group; the module says
    bool mine = false;  // this machine decides what happens to it
};

/// Every feature has one, and gives it to the mod with a function in its public header:
///     std::unique_ptr<mod::Module> make_module();
class Module {
public:
    Feature feature;

    /// The registry callbacks below come for entities of these kinds and for these events only.
    explicit Module(const char* name, std::initializer_list<rep::Kind> of_kinds = {}, std::initializer_list<rep::EventKind> of_events = {})
        : feature{name}, kinds(of_kinds), events(of_events) {}
    virtual ~Module() = default;
    Module(const Module&) = delete;
    Module& operator=(const Module&) = delete;

    const std::vector<rep::Kind> kinds;
    const std::vector<rep::EventKind> events;

    /// How the kinds that this feature is in charge of may be used; every kind has one such feature. Asked
    /// for every session, also when the feature is switched off: all machines need the same table.
    virtual std::vector<rep::KindRules> rules() const { return {}; }

    // life. A feature that is switched off gets session_ended() and scene_leaving() first; one that is
    // switched on again gets whatever has begun meanwhile, and resynced() at the end.
    virtual void install() {}          // once: hooks and what lives as long as the game
    virtual void session_started() {}  // app::role() is Host or Client from now on
    /// My player has chosen to leave a game that goes on without him: whatever the others are to keep has to
    /// be put down now, while the registry can still be changed. Asked in every frame until all say yes, for
    /// two seconds at most.
    virtual bool ready_to_leave() { return true; }
    /// Give back everything that was borrowed. app::role() is None already; the registry can still be read
    /// during this call. session::state() says whether the mod tries to get back in.
    virtual void session_ended() {}
    /// The registry is empty and has a new description. On the host from inside Replicator::open_world().
    /// The entities of the old world have ended without despawned().
    virtual void world_opened() {}
    virtual void scene_ready() {}  // Player.I is there; comes without a session too
    /// Forget every pointer and handle into the scene. Its objects can be gone already.
    virtual void scene_leaving() {}

    // asleep: he plays alone and has switched the mod off for that (docs/ARCHITECTURE.md, "Alone"). Then nothing of a feature
    // runs, whatever it does; it does not have to ask. Only what it borrows beyond a scene is its own business. The answers
    // that stand here are right for one that borrows nothing like that.
    /// May I stop at this moment? `between`: the old scene is gone, and the next does not live yet; else he stands in a scene
    /// and plays on in it. Asked in every frame until all say yes.
    virtual bool can_rest(bool between) {
        (void)between;
        return true;
    }
    /// Behind scene_leaving() of all, then once per frame until it is true: what outlives a scene and is given back by later
    /// frames at other times goes now. The features rest in the reverse of their order, each when those behind it are done, so
    /// that content has everybody's prefabs. It can be woken before it is done.
    virtual bool rest() { return true; }
    /// In every scene in which it sleeps, once per frame until it is true: what only the beginning of a scene shows, for the
    /// case that he opens his game in it. It may only read: the game must not notice.
    virtual bool watch(const Frame&) { return true; }

    // frame
    virtual void update(const Frame&) {}  // before the game's scripts
    virtual void fixed(const Frame&) {}   // before a physics step
    virtual void late(const Frame&) {}    // after the game's scripts, before anything is drawn or sent

    // registry, as rep::Listener (rep/replicator.hpp) describes it. From inside Replicator::receive(): mark
    // what has to be looked at, do the work in update()
    virtual void spawned(rep::Entity&) {}
    virtual void despawned(rep::Entity&) {}
    virtual void owner_changed(rep::Entity&, rep::PeerId before, Bytes args) { (void)before, (void)args; }
    virtual void state_changed(rep::Entity&, rep::FieldId) {}
    virtual void streamed(rep::Entity&, rep::FieldId) {}
    virtual void event(rep::Entity* about, rep::EventKind, Bytes, rep::PeerId from, double time) {
        (void)about, (void)from, (void)time;
    }
    virtual bool approve(rep::PeerId who, std::span<rep::Entity* const>, Bytes args) {  // host only
        (void)who, (void)args;
        return true;
    }
    virtual void refused(std::span<rep::Entity* const>, Bytes args) { (void)args; }
    virtual void resynced() {}
    virtual void peer_joined(rep::PeerId) {}
    virtual void peer_left(rep::PeerId) {}
    virtual void peer_silent(rep::PeerId, bool silent) { (void)silent; }
    virtual float priority(const rep::Entity&, rep::PeerId receiver) {
        (void)receiver;
        return 1;
    }

    /// Asked every ten seconds while there is a session: a few numbers for the log ("ghosts 12, real 40").
    virtual void numbers(std::string& line) { (void)line; }

    // asked by other modules through app::
    /// World pose of `part` of an entity of my kinds as it is shown on this machine right now.
    virtual bool pose_of(const rep::Entity&, int part, Pose& out) {
        (void)part, (void)out;
        return false;
    }
    /// Is this collider part of something of mine?
    virtual bool identify(::game::Collider*, Identity& out) {
        (void)out;
        return false;
    }
};

namespace app {

enum class Role : u8 { None, Host, Client };

/// None without a session. Everything that stops or answers the game asks this first.
Role role();
inline bool is_host() { return role() == Role::Host; }
inline bool is_client() { return role() == Role::Client; }
/// My scene is the scene of the current world, and the registry can be read and written.
bool in_world();
/// Only while there is a session; throws otherwise.
rep::Replicator& registry();
/// My number in the session; 0, the host's, without one.
rep::PeerId self();

/// The frame that runs, or the last one.
const Frame& frame();

/// The mod sleeps. For whoever is awake always; the others do not run then.
inline bool asleep() { return g_bolt.shut; }

/// Asks the module that shows this entity. False when it is not shown.
bool pose_of(rep::EntityId, int part, Pose& out);
/// Asks all modules. False for things of the plain scene.
bool identify(::game::Collider*, Identity& out);

/// A short text in front of the player's hand ("Ayse has joined"). Queued.
void toast(const char* title, const char* text);
/// The same, before all that waits, for what costs him something that he can still keep. True: he has had the time to read it and to do something about it.
/// Asked in every frame until then; whoever stops asking takes it back. `briefly`: there is nothing for him to do about it, so it stands there as long as any
/// message.
bool has_read(const char* title, const char* text, bool briefly = false);

struct Attempt {
    bool counts = false;
};
/// What my player does in this scene goes to a leaderboard: he was alone and the mod asleep since before it began, in a
/// range with challenges or in a daily run. Whoever wakes the mod or brings somebody in spoils that, and asks him first.
Attempt attempt();
/// The level of this day (DailyRun's own number) was played together or with the mod awake: its score is not sent any more.
/// Who begins such a level says it himself when he can; it is noticed in any case.
bool day_used(i32 day);
void use_day(i32 day);
/// The makers' server says that he has had his run of this day: no further one brings him experience (decided 12-27).
void end_day(i32 day);
/// His run of this day is still his: he could play it alone and without the mod, and its score would go out.
bool day_counts(i32 day);
/// He has had it: if he comes along into somebody else's run of this day, that one brings him no experience. A run that was broken off before its results is none.
bool had_day(i32 day);
/// The level in which he is, or whose results he reads, is a daily run of a day that he had had before. It brings him no experience (decided 12-27).
bool day_again();

/// Is the feature of this name ("items") there and switched on? To be asked by whoever can do without it.
/// The functions of its public header are there in any case.
bool works(std::string_view name);
/// My player stands in a scene. While it is true inside of scene_leaving() the scene does not leave: only this feature stops, and he plays on in it.
bool scene_stands();

/// For modules that were added with their type. There is one of each; throws when it is not there.
template <class T>
T& get();
template <class T>
bool works();

Module* find_module(const void* type_tag);
Module& module_of(const void* type_tag);
template <class T>
inline char kTypeTag = 0;  // only its address counts
template <class T>
T& get() {
    return static_cast<T&>(module_of(&kTypeTag<T>));
}
template <class T>
bool works() {
    const Module* module = find_module(&kTypeTag<T>);
    return module != nullptr && module->feature.on();
}

}  // namespace app
}  // namespace coop::mod
