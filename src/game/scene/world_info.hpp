// The description of a world in the registry: all that a client has to know to go where the host goes, and to
// build the same level there. Reference ids are the game's own ("extref://footlong.base/SceneDef_Hub").
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/types.hpp"
#include "game/run/daily.hpp"
#include "game/run/people.hpp"
#include "game/run/run.hpp"
#include "game/scene/scene.hpp"

namespace coop::scene {

inline constexpr std::string_view kHubRef = "extref://footlong.base/SceneDef_Hub";
inline constexpr std::string_view kFacilityRef = "extref://footlong.base/SceneDef_Facility";
inline constexpr std::string_view kScoreboardRef = "extref://footlong.base/SceneDef_FacilityScoreboard";
inline constexpr std::string_view kStartRef = "extref://footlong.base/SceneDef_StartScreen";

/// Why the host is there.
enum class Reason : u8 {
    Here,       // he was there when he opened the session
    Travel,     // he went there: lever, panel, menu
    RunStart,   // first level of a new run
    RunGoesOn,  // next level, or a run that he had saved
    LevelEnd,   // to the scoreboard: everybody leaves the level through an exit
    RunLost,    // to the scoreboard: nobody was left alive
    Again,      // the same scene was loaded once more
};

struct LevelInfo {
    std::string level;  // FacilityLevel
    i32 seed = 0;
    bool played = false;
    friend bool operator==(const LevelInfo&, const LevelInfo&) = default;
};
struct BiomeInfo {
    std::string biome;  // FacilityBiome
    std::vector<LevelInfo> levels;
    friend bool operator==(const BiomeInfo&, const BiomeInfo&) = default;
};
/// Somebody who can be locked up in the level, and what every generator is told of him (run::for_all). Another value can make another level.
struct FlagInfo {
    std::string flag;  // FacilityFlagDef
    i32 value = 0;
    friend bool operator==(const FlagInfo&, const FlagInfo&) = default;
};

/// The host's Facility.Run with everything decided: nothing in it is drawn again on another machine.
struct RunInfo {
    u64 id = 0;  // see run::Run::id; 0: no run
    std::string mode;  // FacilityGameMode
    bool campaign_run = false;
    std::string campaign;  // FacilityCampaign
    // what the config says besides
    std::string wanted_level, wanted_loadout;
    bool vendo_at_start = false, vendo_is_sandbox = false, spawn_locking = false;
    i32 wanted_seed = 0;
    // what the run says
    i32 seed = 0;
    std::string loadout;  // FacilityLoadout
    run::Stage stage;
    /// The level of `stage` is made for so many players (run/size.hpp). Decided once, when the host sets out for it.
    u8 players = 1;
    LevelInfo single;               // without a campaign
    std::vector<BiomeInfo> biomes;  // with one
    std::vector<FlagInfo> flags;
    /// The daily run: which day it is that is played. The game keeps it beside the run, and asks it for the list at the results; the mod for its book of the
    /// days.
    static constexpr i32 kNoDay = run::kNoDay;
    i32 day = kNoDay;

    /// The level of `stage`. Null: there is none.
    const LevelInfo* level() const;
    /// No level comes after that one: it is the only one, or the end of the campaign.
    bool in_the_last_level() const;
    friend bool operator==(const RunInfo&, const RunInfo&) = default;
};

struct WorldInfo {
    std::string scene;  // SceneDef
    Reason reason = Reason::Here;
    /// Everybody takes along what he wears, holds and has in his pockets, and his health too.
    bool things = false, health = false;
    run::Difficulty difficulty;
    /// For a level: that one. For the scoreboard: the one that has just ended.
    std::optional<RunInfo> run;
    /// For Reason::LevelEnd: where the exit leads. For every place that is not reached through an exit see broken_off().
    run::Exit exit;
    /// Whom the last runs of the host have freed by now. In every description, for whoever was still loading then, or was away. In one with a `run` the
    /// first of them is that one, if anybody can be locked up in it (a campaign).
    run::FreedRuns freed;
    /// When a level ends (ends_level()): what was open in it for all, as game/map writes it. For whoever goes through its end later than the host: he was
    /// still loading it, was away, or comes back. Empty: nobody keeps it.
    std::vector<u8> explored;
    /// When a level ends (ends_level()): the seconds that it took, as the host's game has written them into his results. They are the same for everybody,
    /// whenever he has come. Below 0: nobody has said it.
    float time = -1;
    /// … and whether an alarm has rung in it, whoever has tripped it. For whoever was away when it did, and for whoever has come after it.
    bool alarm = false;

    Kind kind() const { return kind_of(scene); }
    /// Everybody goes from the level of `run` to its results, each through its end by himself.
    bool ends_level() const { return reason == Reason::LevelEnd || reason == Reason::RunLost; }
    /// The host has broken off his last run: he has gone home by his menu, in the middle of a level into which everybody brings what is his own. Alone that costs
    /// whoever does it all that he carries, and here it costs everybody who was in that run. It stands in `exit`, that he has come home through none, and in every
    /// description until one of his levels ends otherwise: he goes on at once, and somebody else is still loading that level, or away.
    bool broken_off() const { return !ends_level() && !exit.to_hub; }
    /// He stands in the hub since then. Whoever comes to him there and gives up a run of his own for it loses the same.
    bool home_by_the_menu() const { return kind() == Kind::Hub && reason == Reason::Travel && broken_off(); }
    friend bool operator==(const WorldInfo&, const WorldInfo&) = default;
};

/// The run itself, whoever plays it: the same number on every machine, after every start of the game and in every version of the mod. So this
/// function never changes. It goes by what the game has drawn when the run began and keeps in its save; 0 is never one.
u64 run_key(const RunInfo& run);

/// Appends to `out`.
void encode(const WorldInfo& info, std::vector<u8>& out);
/// Nothing when the bytes make no sense.
std::optional<WorldInfo> decode_world(Bytes bytes);

/// Both lead to the same place: a scene that was loaded for one of them and that nobody has used yet will do
/// for the other.
bool same_place(const WorldInfo& a, const WorldInfo& b);
/// The level of this run and stage, made for so many players and with these answers about who is locked up, is the one that `run` describes.
bool same_level(const RunInfo& run, int players, const std::vector<FlagInfo>& flags);

}  // namespace coop::scene
