#include "game/scene/world_info.hpp"

#include <cmath>

#include "base/bytes.hpp"
#include "base/hash.hpp"
#include "base/mutation.hpp"
#include "game/run/size.hpp"

namespace coop::scene {

namespace {

constexpr u8 kFormat = 6;
constexpr size_t kMaxRef = 200, kMaxBiomes = 32, kMaxLevels = 64, kMaxFlags = 64, kMaxExplored = 256;

void put(Writer& w, const LevelInfo& level) {
    w.str(level.level, kMaxRef);
    w.i32(level.seed);
    w.u8(level.played);
}

LevelInfo get_level(Reader& r) {
    LevelInfo level;
    level.level = r.str(kMaxRef);
    level.seed = r.i32();
    level.played = r.u8() != 0;
    return level;
}

void put(Writer& w, const RunInfo& run) {
    w.u64(run.id);
    w.str(run.mode, kMaxRef);
    w.bools(run.campaign_run, run.vendo_at_start, run.vendo_is_sandbox, run.spawn_locking);
    w.str(run.campaign, kMaxRef);
    w.str(run.wanted_level, kMaxRef);
    w.str(run.wanted_loadout, kMaxRef);
    w.i32(run.wanted_seed);
    w.i32(run.seed);
    w.str(run.loadout, kMaxRef);
    w.varint(u64(run.stage.biome));
    w.varint(u64(run.stage.stage));
    w.u8(run.players);
    put(w, run.single);
    w.varint(run.biomes.size());
    for (const BiomeInfo& biome : run.biomes) {
        w.str(biome.biome, kMaxRef);
        w.varint(biome.levels.size());
        for (const LevelInfo& level : biome.levels) put(w, level);
    }
    w.varint(run.flags.size());
    for (const FlagInfo& flag : run.flags) {
        w.str(flag.flag, kMaxRef);
        w.zigzag(flag.value);
    }
    w.zigzag(COOP_MUT("the_day_stays_at_home") ? RunInfo::kNoDay : run.day);
}

RunInfo get_run(Reader& r) {
    RunInfo run;
    run.id = r.u64();
    run.mode = r.str(kMaxRef);
    r.bools(run.campaign_run, run.vendo_at_start, run.vendo_is_sandbox, run.spawn_locking);
    run.campaign = r.str(kMaxRef);
    run.wanted_level = r.str(kMaxRef);
    run.wanted_loadout = r.str(kMaxRef);
    run.wanted_seed = r.i32();
    run.seed = r.i32();
    run.loadout = r.str(kMaxRef);
    run.stage.biome = i32(r.count(kMaxBiomes));
    run.stage.stage = i32(r.count(kMaxLevels));
    run.players = r.u8();
    run.single = get_level(r);
    run.biomes.resize(r.count(kMaxBiomes));
    for (BiomeInfo& biome : run.biomes) {
        biome.biome = r.str(kMaxRef);
        biome.levels.resize(r.count(kMaxLevels));
        for (LevelInfo& level : biome.levels) level = get_level(r);
    }
    run.flags.resize(r.count(kMaxFlags));
    for (FlagInfo& flag : run.flags) {
        flag.flag = r.str(kMaxRef);
        flag.value = i32(r.zigzag());
    }
    const i64 day = r.zigzag();
    if (day != RunInfo::kNoDay && !run::is_day(day)) r.fail();
    else run.day = i32(day);
    // A run whose current level does not exist would throw in the game, in the middle of a scene start.
    if (run.id == 0 || !run.level()) r.fail();
    if (run.players < 1 || run.players > run::kMostPlayers) r.fail();
    return run;
}

}  // namespace

const LevelInfo* RunInfo::level() const {
    if (!campaign_run) return single.level.empty() ? nullptr : &single;
    if (stage.biome < 0 || size_t(stage.biome) >= biomes.size()) return nullptr;
    const auto& levels = biomes[size_t(stage.biome)].levels;
    if (stage.stage < 0 || size_t(stage.stage) >= levels.size()) return nullptr;
    return &levels[size_t(stage.stage)];
}

bool RunInfo::in_the_last_level() const {
    if (!level() || COOP_MUT("there_is_always_a_next_level")) return false;
    return !campaign_run || (size_t(stage.biome) + 1 == biomes.size() && size_t(stage.stage) + 1 == biomes.back().levels.size());
}

u64 run_key(const RunInfo& run) {
    Digest key;
    key.add(u64(run.campaign_run)).add(u64(u32(run.seed))).add(run.biomes.size());
    for (const BiomeInfo& biome : run.biomes) {
        key.add(biome.levels.size());
        for (const LevelInfo& level : biome.levels) key.add(u64(u32(level.seed)));
    }
    return key.value() | 1;
}

void encode(const WorldInfo& info, std::vector<u8>& out) {
    Writer w(out);
    w.u8(kFormat);
    w.str(info.scene, kMaxRef);
    w.u8(u8(info.reason));
    w.bools(info.things, info.health, info.run.has_value(), info.exit.to_hub);
    w.zigzag(info.difficulty.player_damage);
    w.zigzag(info.difficulty.enemy_damage);
    w.zigzag(info.difficulty.powerup_duration);
    w.varint(u64(info.exit.stage.biome));
    w.varint(u64(info.exit.stage.stage));
    if (info.run) put(w, *info.run);
    run::write(w, info.freed);
    w.blob(info.explored, kMaxExplored);
    w.f32(info.time);
    w.bools(info.alarm);
}

std::optional<WorldInfo> decode_world(Bytes bytes) {
    Reader r(bytes);
    WorldInfo info;
    if (r.u8() != kFormat) return std::nullopt;
    info.scene = r.str(kMaxRef);
    info.reason = r.enumeration(Reason::Again);
    bool run = false;
    r.bools(info.things, info.health, run, info.exit.to_hub);
    info.difficulty.player_damage = i32(r.zigzag());
    info.difficulty.enemy_damage = i32(r.zigzag());
    info.difficulty.powerup_duration = i32(r.zigzag());
    info.exit.stage.biome = i32(r.count(kMaxBiomes));
    info.exit.stage.stage = i32(r.count(kMaxLevels));
    if (run) info.run = get_run(r);
    info.freed = run::read_freed(r);
    const Bytes explored = r.blob(kMaxExplored);
    info.explored.assign(explored.begin(), explored.end());
    info.time = r.f32();
    r.bools(info.alarm);
    const Kind kind = info.kind();
    if (!std::isfinite(info.time)) r.fail();
    if (info.scene.empty() || ((kind == Kind::Facility || kind == Kind::Scoreboard) && !info.run)) r.fail();
    if (!r.done()) return std::nullopt;
    return info;
}

bool same_place(const WorldInfo& a, const WorldInfo& b) {
    if (a.scene != b.scene) return false;
    if (COOP_MUT("any_level_is_the_level")) return true;
    if (a.kind() != Kind::Facility && a.kind() != Kind::Scoreboard) return true;
    if (!a.run || !b.run || a.run->id != b.run->id || a.run->stage != b.run->stage) return false;
    return a.kind() == Kind::Scoreboard || same_level(*a.run, b.run->players, b.run->flags);
}

bool same_level(const RunInfo& run, int players, const std::vector<FlagInfo>& flags) {
    return (run.players == players || COOP_MUT("a_level_for_any_number")) && (run.flags == flags || COOP_MUT("any_cell_is_the_same_level"));
}

Kind kind_of(std::string_view ref) {
    if (ref.empty()) return Kind::None;
    if (ref == kHubRef) return Kind::Hub;
    if (ref == kFacilityRef) return Kind::Facility;
    if (ref == kScoreboardRef) return Kind::Scoreboard;
    if (ref == kStartRef) return Kind::Start;
    if (has_board(ref) || ref == "extref://footlong.base/SceneDef_CertificationRange") return Kind::Range;
    return Kind::Sandbox;
}

bool has_board(std::string_view ref) { return ref == "extref://footlong.base/SceneDef_ChallengesRange" || ref == "extref://footlong.base/Scene/ChallengesRangeLarge"; }

}  // namespace coop::scene
