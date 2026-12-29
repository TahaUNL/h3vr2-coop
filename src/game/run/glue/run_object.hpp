// Facility.Run, the game's object for a run, in both directions: read on the host, made by hand on the others. Its own
// constructor draws lots, and some of them from the player's save (docs/SCENES.md, 3; map 01, 2.1).
#pragma once

#include <optional>
#include <string>

#include "game/scene/port.hpp"
#include "il2/runtime.hpp"

namespace game {
struct FacilityRun;
struct FacilityRun_Level;
}

namespace coop::run::glue {

class RunObject {
public:
    /// All of it but the save flags. Nothing: there is no run.
    std::optional<scene::RunInfo> read();
    /// The number of the one that the game has now. 0: there is none.
    u64 id();
    /// How the level of the current stage has ended.
    static std::optional<scene::LevelResult> result();
    /// The one of this run that was played. Null: the game has another run now.
    ::game::FacilityRun_Level* level(const LevelId& which);

    /// One that he has had already keeps the results that he had in it: his total is made of them.
    void build(const scene::RunInfo& info);
    static void set_stage(Stage stage);
    static void clear();

    /// The first reference that this game does not have.
    static std::string missing(const scene::WorldInfo& info);
    /// FacilityGameMode.canBringEquipment: of this run, or of the one that the scene has.
    static bool lets_bring_things(const scene::RunInfo& info);
    static bool lets_bring_things_now();
    static i32 loadout_price(const scene::RunInfo& info);
    /// FacilityGameMode.canSaveAndQuit.
    static bool can_be_saved(const scene::RunInfo& info);
    /// FacilityLevel.displayName of the level of its stage.
    static std::string place_of(const scene::RunInfo& info);

private:
    /// Every run object has a number of its own, for all machines and as long as the game lives.
    il2::Handle<::game::FacilityRun> known_;
    u64 id_ = 0;
    il2::Handle<::game::FacilityRun> built_;  // the last one that was made here, also when the game has it no more
    u64 built_id_ = 0;
};

}  // namespace coop::run::glue
