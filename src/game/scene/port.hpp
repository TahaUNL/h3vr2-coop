// What the core of scenes, runs and time needs from the game. The glue does it with the game's classes, the
// tests with a made-up game. Nothing here decides anything, and nothing here is called from inside a hook but
// the functions marked so. Nothing here throws either: what the game does not do goes to the log, and the core
// sees in one of the next frames that it was not done.
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/math.hpp"
#include "game/run/people.hpp"
#include "game/run/run.hpp"
#include "game/run/run_state.hpp"
#include "game/scene/world_info.hpp"
#include "mod/notes.hpp"
#include "mod/session.hpp"
#include "rep/types.hpp"

namespace coop::scene {

/// What the others see of a player's coming and going. The state of the player's own entity (bodies::Life).
enum class Life : u8 {
    None,      // he has no body in this world
    Waiting,   // in the scene, and not put into a tube yet
    Arriving,  // in his tube
    Alive,
    Dead,
    Leaving,   // a grinder takes him
};

enum class LevelState : u8 {
    None,      // the scene is not a facility level
    Building,  // it is generated; the player waits in the loading rig
    Built,     // done, and the player has not been put into it yet
    Playing,   // Facility.State
    Finished,  // the game has written the results and goes to the scoreboard
};

/// The player's own container in the tube station at the exit of a level.
enum class LootTube : u8 {
    None,     // no station, gone, or nothing in it
    Loaded,   // there is something in it, and its lever has not been pulled
    Leaving,  // on its way: what is in it counts only when it has arrived
};

/// The game as it is at one moment.
struct Seen {
    std::string_view scene;  // SceneDef of the scene that stands; empty: none
    u32 visit = 0;           // see Scene::visit
    bool loading = false;    // FLSceneManager.IsLoadingNewScene: another transition would be dropped
    LevelState level = LevelState::None;
    /// Any number that changes as long as the generator gets on (progress, status text).
    u64 progress = 0;
    /// Everything that the scene makes by itself is there and has been taken in by the other features: props have
    /// keys (world::ready()), on the host the enemies are complete (enemies::ready()) and the loose things have entities
    /// (items::announced()). The world can open. A feature that is switched off is not waited for.
    bool built = false;
    /// Client, once he is in the world: the things of the scene look as the host says (world::level_ready()).
    bool settled = false;
    /// Client: this is not the level of the host (world::Level::Different).
    bool other_level = false;
    bool dead = false;       // Player._isDead
    bool resetting = false;  // Player.IsResetting: also when he was not dead
    bool grinding = false;   // a grinder has him, or the view is going black for leaving
    bool in_tube = false;    // SosigExtruder.playerState.active
    float speed = 1;         // of the world: slow motion
    LootTube loot_tube = LootTube::None;
    /// This level has a gate that takes away what one carries (ItemDestroyerGate), and he has not been through it
    /// (world::past_airlock()). It stands before the exit to the hub, and only there.
    bool gate_ahead = false;
};

/// How FLSceneManager.SceneTransitionAsync carries the player's state (SceneTransitionPlayerState).
enum class Keep : u8 {
    Nothing = 0,
    Player = 1,  // what the living player of this scene has
    Last = 2,    // what was saved at the last change and has not been given back to a player yet
};

/// The end of a level as the game writes it down (FacilityRun.Level.results).
struct LevelResult {
    bool lost = false;
    run::Exit exit;
    float time = -1;  // seconds, for the results of everybody. Below 0: as my own game has counted
    bool alarm = false;  // one has rung in it, for whomever
};

/// What somebody has earned in a level: what he has sent off by tube, and his score. Only the port knows how it looks.
struct Earnings {
    virtual ~Earnings() = default;
    /// The mode gives its experience for results and for nothing else: a daily run. At home his points bring him nothing, and they count again when he is back in that level.
    bool only_for_results = false;
};

class Port {
public:
    virtual ~Port() = default;

    /// The game now: once per frame, and from hooks: a scene that has just started asks for a tube before the next
    /// frame begins.
    virtual Seen look() = 0;

    // ---- going to another scene
    /// FLSceneManager.SceneTransitionAsync, after an open pause has been lifted: it would live on in the next scene.
    /// False: the game has not taken it, because another one runs, or for whatever reason.
    virtual bool travel(std::string_view scene, Keep keep, bool health) = 0;
    /// A grinder takes the player where he stands (the one of the exit if he stands at it), or the view goes black
    /// if there is none. Also after an open pause has been lifted. No scene change comes of it. Seen::grinding until
    /// it is over; the player is held after that.
    virtual void grind() = 0;

    // ---- tubes
    /// Puts the player into a tube: his own at this place, or the scene's own when null or shared. Whatever had
    /// happened to him before (ground, held, black view, no pausing) is over when he drops out. Seen::in_tube from
    /// now on.
    virtual void enter_tube(const run::Place* place) = 0;
    /// Something that is no player comes out of the scene's own tube at the moment. (What waits for it there comes after a player.)
    virtual bool tube_busy() = 0;
    /// He stands here at once. Only when a tube has just let him go: he sees nothing yet.
    virtual void put_down(const Pose& feet) = 0;
    /// Where he stands when he comes back from now on. A tube sets this too, so only after it.
    virtual void set_return_point(const Pose& feet) = 0;
    /// The exit of the scene's own tube that this machine's player has come out of or will come out of. Nothing: not
    /// known yet, or a scene without tubes.
    virtual std::optional<Pose> own_tube() = 0;
    /// Host: a tube can stand with its exit here: nothing and nobody in the way, floor at the same height, and nothing
    /// between this place and the tube of the host at `from`.
    virtual bool room_for_tube(const Pose& exit, const Pose& from) = 0;
    /// Host: a player can stand about here; the place of his feet. The same conditions: nobody else stands there.
    virtual std::optional<Vec3> room_to_stand(Vec3 near_here, const Pose& from) = 0;

    // ---- his things
    /// What a player has on him in the scene that stands is his own: in the hub, and in a run whose mode lets him bring
    /// it (FacilityGameMode.canBringEquipment). Asked once, when the scene has just started.
    virtual bool things_are_his() = 0;
    /// The same for a level of this run.
    virtual bool lets_bring_things(const RunInfo&) = 0;

    // ---- the run
    /// Facility.Run in full. Flags as the generator of the level that stands was told them, else as that level shows it, else as they are in his save.
    /// Nothing: there is none.
    virtual std::optional<RunInfo> read_run() = 0;
    /// RunInfo::id of it, for little money: every run that the game begins has another one. 0: there is none.
    virtual u64 run_id() = 0;
    /// Of the level that stands or has just been left. Also from hooks.
    virtual std::optional<LevelResult> read_result() = 0;
    /// Host: what is open for all in the level that ends (map::explored). From a hook.
    virtual std::vector<u8> explored() = 0;
    /// The first thing in it that this game does not have; empty: it has everything.
    virtual std::string missing(const WorldInfo&) = 0;
    /// Makes Facility.Run from it, by hand.
    virtual void build_run(const RunInfo&) = 0;
    /// The run is the one that was built last; its own results stay.
    virtual void set_stage(run::Stage) = 0;
    virtual void clear_run() = 0;
    /// What everybody is given in the first level of a run is on its way to him in the one that stands, or lies there, and he has not taken anything
    /// of it. Also from hooks.
    virtual bool set_untouched() = 0;
    /// PneumaticStation.LeaveLeverPulled of his own container. Seen::loot_tube from now on.
    virtual void send_off_loot() = 0;
    /// ItemDestroyerGate.DestroyItems for him, wherever he is. Seen::gate_ahead is over.
    virtual void pass_gate() = 0;
    /// What he has earned in the level that stands, which is this one. What comes in while it still stands is in it too. Null: there is no level. Also from
    /// hooks.
    virtual std::shared_ptr<Earnings> earnings(const run::LevelId& here) = 0;
    /// The level that stands goes on with that. False: it is not so far yet.
    virtual bool give_back(Earnings&) = 0;
    enum class Paid : u8 { NotNow, Points, Loot };
    /// It is his for good, as on the scoreboard: into his stash what the mode lets him keep, and experience for his points. But a level that has not ended for
    /// him brings nothing for its end: not for the time, and not for an alarm that has not rung. In his run the points stand on the board as soon as he is back in
    /// it. Points: nothing has come into his stash.
    virtual Paid pay_out(Earnings&) = 0;
    /// So many seconds stand in the results of the level that ends now.
    virtual void set_time(float seconds) = 0;
    /// An alarm has rung in the level that ends now: nobody has the points for none.
    virtual void set_alarm() = 0;
    /// The stock end of a level: results, score, loot, scoreboard. The player lives.
    virtual void finish_level(const run::Exit&) = 0;
    /// The stock end of a lost run.
    virtual void lose_level() = 0;
    /// The generator of this machine asks for how many players it is to make a level (Core::generator_asks). When it does not, because the
    /// feature is switched off that sees to it, every level is one for a single player.
    virtual bool levels_grow() const = 0;
    /// What the loadout of this run costs a player who has to pay for it. 0: nothing.
    virtual i32 loadout_price(const RunInfo&) = 0;
    virtual i32 money() = 0;
    virtual void pay(i32 amount) = 0;
    /// FacilityGameMode.canSaveAndQuit: the game lets him go on with this run another day.
    virtual bool can_be_saved(const RunInfo&) = 0;
    /// What the game calls the level of its stage.
    virtual std::string place_of(const RunInfo&) = 0;

    // ---- those who can be locked up in a level: run/people.hpp
    /// What his own save says of them, whatever a generator is told right now. Also from hooks. Nothing: nobody can be asked, because one scene has
    /// gone and the next is not there yet. The game would believe then that it has no save.
    virtual std::optional<run::Values> own_people() = 0;
    enum class Found : u8 { NotNow, HadHim, New };
    /// He is found in this save too, and it counts for my player like anybody whom he finds himself.
    virtual Found found(int who) = 0;
    /// My player stands not far from him, in the level where he was locked up, and sees for himself that he is free. Also from hooks.
    virtual bool stands_by(int who) = 0;
    /// Host: what this guest has said about himself last (run::encode). Empty: nothing. Valid until the next frame. Also from hooks.
    virtual Bytes told_by(rep::PeerId) = 0;
    /// The runs that he has been in (run/been.hpp): what keep() was told last in the profile that is played, also before this start of the game.
    /// Null: nobody knows which one that is. Valid until the next keep(). Both also from hooks.
    virtual const std::vector<u8>* kept() = 0;
    virtual void keep(std::vector<u8> runs) = 0;

    // ---- his things, in his own save
    /// Puts what he carries into the save of the hub (HubPlayerStateSaver.SaveHubPlayerState), where it waits for him at the next start of the
    /// game: what was saved at the last change when no player has been given it yet, else what the living player has on him. Also from hooks.
    /// False: there is nothing, or the game has not taken it.
    virtual bool keep_in_the_hub() = 0;
    /// ClearHubPlayerState. Also from hooks.
    virtual void take_out_of_the_hub() = 0;
    /// What the game writes into its files in this frame is on the disk at the end of it.
    virtual void settle_saves() = 0;

    // ---- the player
    /// He comes back into a level in which he is out: he is dead where he stands, without a cry and for no statistics, and his hands open. `deaths` as in
    /// set_life().
    virtual void lay_down(int deaths) = 0;
    /// Every security card that he has on him, also in his bags and what is locked to him, lies where he is.
    virtual void leave_cards() = 0;
    /// Player.ResetPlayer, dead or not: he stands at the point where he comes back, with full health and without
    /// status effects, and whatever had happened to him before (see enter_tube) is over. It takes a few frames, with
    /// Seen::resetting.
    virtual void revive() = 0;
    /// His hands open.
    virtual void drop_everything() = 0;
    /// The game does nothing by itself when the player dies (DeathHandling.Custom), or what it does without the mod.
    virtual void keep_dead(bool) = 0;
    /// `deaths`: how often he has died in this level by his own count. 0 also as long as it is not certain which level that is.
    virtual void set_life(Life, int deaths) = 0;
    virtual run::Difficulty own_difficulty() = 0;
    /// What my player has chosen for the games that he hosts. `respawns_here` says nothing. Asked in every frame.
    virtual run::Rules own_rules() const = 0;
    /// TimeManager.StartSlowdown. All in seconds of real time; a negative delay: it runs already for so long.
    virtual void slow_down(float speed, float duration, float ease_in, float ease_out, float delay) = 0;

    // ---- the others
    /// As the registry has it. Also of this machine's own player.
    virtual Life life_of(rep::PeerId) = 0;
    /// What he has said with it in set_life().
    virtual int deaths_of(rep::PeerId) = 0;
    /// Host: the number of his headset for good (mod::session::lasting_id). 0: nobody knows.
    virtual u64 lasting_id(rep::PeerId) = 0;
    /// The opening of the tube in which he hangs in his present life, as he is seen here. Nothing: it is not known yet where he is, or there
    /// is no tube above him.
    virtual std::optional<Pose> tube_over(rep::PeerId) = 0;
    /// The opening of the tube that stands with its exit here. `beside`: of the scene's own one that is nearest to it. Nothing: there is none.
    virtual std::optional<Pose> tube_at(const Pose& exit, bool beside) = 0;
    /// Host: he stands in the room with the exits.
    virtual bool at_exit(rep::PeerId) = 0;
    virtual letters::Name name_of(rep::PeerId) = 0;

    // ---- watching: only while he is out until the next level
    struct Haunt {
        Vec3 feet, eyes;
        float yaw = 0;
        bool on_his_feet = false;
        bool teleports = false;   // by his own hand, right now
        bool in_menu = false;     // the pause menu is open
        bool next = false;        // he has just pressed the button for the next one
        bool is_carried = false;  // carry() is not over
    };
    /// My own player. Nothing: he is not there. Called in every frame in which he watches: from then on he can walk and see, and is a ghost for everything.
    virtual std::optional<Haunt> haunt() = 0;
    struct Friend {
        rep::PeerId peer = rep::kNoPeer;
        bool lives = false, silent = false;
        bool can_be_joined = false;  // he stands somewhere: he is in no tube and no grinder, and it is known where he is
        Vec3 feet, eyes;
        float yaw = 0;
    };
    /// Another player. Nothing: he is not in this world.
    virtual std::optional<Friend> friend_of(rep::PeerId) = 0;
    /// Nothing solid stands between the two.
    virtual bool sees(Vec3 from, Vec3 to) = 0;
    /// Where somebody can stand from where he sees the head of whoever stands there, facing him; or in the same place, if nothing else will do.
    virtual std::optional<Pose> room_beside(Vec3 feet, Vec3 eyes, float yaw) = 0;
    /// It goes dark, he stands there, and he sees again.
    virtual void carry(const Pose& feet) = 0;

    // ---- the mod
    /// A short text in front of the player.
    virtual void say(std::string_view title, std::string_view text) = 0;
    /// The same, before everything else that waits to be said. True: he has had the time to read it and to do something about it. Asked in every frame until
    /// then; whoever stops asking takes it back. `briefly`: there is nothing for him to do about it, and it has only to have been up once.
    virtual bool has_read(std::string_view title, std::string_view text, bool briefly) = 0;
    /// My player's run of this day is still his: he could play it alone, and its score would go to the leaderboard.
    virtual bool day_counts(i32 day) = 0;
    /// He has had it. Then a run of it that somebody else has begun brings him no experience.
    virtual bool had_day(i32 day) = 0;
    /// Ends the session here; session_ended() comes later. Also from hooks. `his_doing`: he knows why. Otherwise it has to be read afterwards too.
    virtual void leave_session(std::string_view why, bool his_doing, mod::session::Leave how) = 0;
    /// session::host(). Also from hooks.
    virtual void open_session() = 0;
    /// The session is over, but the mod is trying to get back into it.
    virtual bool may_come_back() const = 0;
    /// session::offline(). Also from hooks.
    virtual bool offline() const = 0;

    // ---- the note about a common run: mod/session.hpp. Also from hooks
    virtual const mod::Note* noted() = 0;
    virtual void note(mod::Note) = 0;
    virtual void forget_run(u64 run) = 0;
    virtual void plays(u64 run) = 0;
    virtual u64 joined_for() = 0;
};

}  // namespace coop::scene
