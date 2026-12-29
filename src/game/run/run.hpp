// The run through the facility that everybody shares: which level, how far it is, who wants to leave, who is
// dead and when he comes back (docs/SCENES.md, 3 to 5). This is all that the other features see of it.
#pragma once

#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "base/types.hpp"
#include "rep/types.hpp"

namespace coop::mod {
class Module;
}

namespace coop::run {

enum class Phase : u8 {
    None,       // not in a level
    Building,   // the host's level does not stand yet
    Gathering,  // it stands, and the first start of a run waits for the others, at most 20 seconds
    Playing,
    Over,       // the level has ended or the run is lost: everybody goes to the scoreboard
};

/// Which level of a campaign. A single level (free play) is {0, 0}.
struct Stage {
    i32 biome = 0, stage = 0;
    friend bool operator==(const Stage&, const Stage&) = default;
};

/// Which level it is: every run has another number, on all machines the same.
struct LevelId {
    u64 run = 0;  // see Run::id
    Stage stage;
    friend bool operator==(const LevelId&, const LevelId&) = default;
};

struct Exit {
    bool to_hub = true;
    Stage stage;  // when not to the hub
    friend bool operator==(const Exit&, const Exit&) = default;
};

/// Somebody is at an exit and others are not. When the time is over everybody is taken along.
struct Countdown {
    bool running = false;
    Exit exit;
    rep::PeerId who = rep::kNoPeer;  // waits there
    double left = 0;                 // seconds, at least 0
};

struct Run {
    Phase phase = Phase::None;
    /// Another number: another run. The levels of one run have the same.
    u64 id = 0;
    bool campaign = false;
    Stage stage;
    std::string level;  // reference id of its FacilityLevel
    Countdown countdown;
};

/// The host's run while there is a session, else the own one as far as it is known: phase None or Playing.
const Run& current();

/// For how many players the level that stands here was made (size.hpp); 1: for one, as the game makes it, or there is none. Decided
/// when the host set out for it: who comes later or leaves changes only the next one.
int level_is_for();

/// The level that stands in this scene. That is known also when its world is not open for my player yet, or the session is gone. Run 0: there is none, or he
/// has gone into it alone and nobody has come since.
LevelId level_here();

/// How a level has ended for the host.
struct Ended {
    LevelId level;
    std::vector<u8> explored;  // what was open in it for all (game/map); empty: nobody kept it
};
/// Client: the last one of which he has heard. Whoever still stands in it, or is just on his way into it, goes through its end by himself. Right from
/// world_opened() on. Run 0: none.
const Ended& last_end();

struct Death {
    bool dead = false;
    double back_in = 0;  // seconds until I come out of my tube. Not when I am out
    /// The game ends the run (or reloads the scene) as always: I am alone.
    bool stock = false;
    /// Which one it is of this level, and after how many one comes back. 0: nobody counts here.
    int number = 0, of = 0;
    bool out = false;  // until the next level
    bool last = false;  // there is no next level: until the run ends
};
/// My own.
const Death& my_death();
/// He is out until the next level: he watches, and for everybody and everything else he is not there. Also of my own player.
bool watching(rep::PeerId);

/// The entity for what belongs to nobody: there is one in every world, in the hub too, owned by the host. Its
/// fields are in schema.hpp (run_state). kNoEntity: this machine is not in a world.
rep::EntityId entity();

/// As in DifficultyManager.
struct Difficulty {
    i32 player_damage = 1, enemy_damage = 1, powerup_duration = 1;
    friend bool operator==(const Difficulty&, const Difficulty&) = default;
};
/// What DifficultyManager.GetCurrentDifficulty has to answer here: the host's values while we are his guest, also when "scene" stops in the
/// middle of a game. Null: the game's own answer.
const Difficulty* difficulty();

/// How a player who dies in a level comes back (deaths.hpp). In the hub and in sandboxes and ranges it is always after ten seconds.
enum class Respawns : u8 {
    None,     // not before the next level
    Strict,   // once
    Relaxed,  // three times, and each time he waits longer
};
/// As it stands in the settings.
constexpr const char* word_for(Respawns r) { return r == Respawns::None ? "none" : r == Respawns::Strict ? "strict" : "relaxed"; }
/// Whatever is no word for one is Relaxed.
constexpr Respawns respawns_from(std::string_view word) {
    for (const Respawns r : {Respawns::None, Respawns::Strict})
        if (word == word_for(r)) return r;
    return Respawns::Relaxed;
}

/// What the host has chosen for everybody, in the panel.
struct Rules {
    /// What a player does can hurt another player. If not, nothing of it does: COOP-RULES.md, "Players against each other".
    bool friendly_fire = true;
    /// Counts for the level that begins next.
    Respawns respawns = Respawns::Relaxed;
    /// Of the level that stands: what he had chosen when it began. Outside of a level the same as `respawns`. Whoever comes late or
    /// comes back has it too.
    Respawns respawns_here = Respawns::Relaxed;
    friend bool operator==(const Rules&, const Rules&) = default;
};
/// The host's while we are his guest, else my player's own, which are for the games that he hosts. They change between two frames only, and go on
/// when "scene" stops in the middle of a game.
const Rules& rules();
/// My player has chosen (but for `respawns_here`, which nobody chooses). In a game that he hosts it counts for everybody from the next
/// frame on.
void set_rules(const Rules&);

/// What the facility needs besides: the host's run and its level, exits, results.
std::unique_ptr<mod::Module> make_module();

}  // namespace coop::run
