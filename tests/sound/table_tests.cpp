// Finding a row, and the real table if it is on this machine: tools/sounds makes src/gen/sound_table.hpp from the game. It is
// read when the test runs, so it does not matter when it was made.
#include "game/sound/table.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <deque>
#include <string>
#include <utility>

#include "game/sound/gate.hpp"
#include "game/sound/others.hpp"
#include "made_up_table.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::sound;

TEST(Table_EveryRowIsFoundByItsEventAndByItsName) {
    const Table& t = made_up_table();
    for (int i = 0; i < t.size(); i++) {
        CHECK_EQ(t.find(t[i].event), i);
        CHECK_EQ(t.find(t[i].name), i);
    }
    CHECK_EQ(t.find(made_up(kStrange)), -1);
    CHECK_EQ(t.find(Event{}), -1);
    Event almost = made_up(kBolt);
    almost.id[3]++;
    CHECK_EQ(t.find(almost), -1);
    CHECK_EQ(t.find("event:/nothing"), -1);
    CHECK_EQ(Table{}.find(made_up(kBolt)), -1);
    CHECK_EQ(t.short_name(made_up(kPain)), std::string("pc_Damage"));
    CHECK_EQ(t.short_name(Event{{0x1234abcd, 5, 0, 0xffffffff}}), std::string("event 1234abcd-00000005-00000000-ffffffff"));
}

namespace {

/// The rows of the generated file. Empty when it is not there.
struct RealTable {
    std::vector<Row> rows;
    std::deque<std::string> names;

    RealTable() {
        std::FILE* file = std::fopen(testing::option("table", "../../../src/gen/sound_table.hpp"), "rb");
        if (!file) return;
        char line[400];
        while (std::fgets(line, sizeof line, file)) {
            Row r;
            char roles[200] = "", held[8] = "", name[200] = "", others[16] = "";
            auto& id = r.event.id;
            const int read = std::sscanf(line, "    {{{0x%x, 0x%x, 0x%x, 0x%x}}, %199[^,], %7[a-z], \"%199[^\"]\", %15[^,}], %f", &id[0], &id[1], &id[2], &id[3], roles, held, name,
                                         others, &r.intensity);
            if (read < 7) continue;
            if (read > 7) r.others = std::strcmp(others, "kNothing") == 0 ? kNothing : i16(std::atoi(others));
            for (const char* word = std::strtok(roles, " |"); word; word = std::strtok(nullptr, " |")) r.roles |= role(word);
            r.held = std::strcmp(held, "true") == 0;
            r.name = names.emplace_back(name).c_str();
            rows.push_back(r);
        }
        std::fclose(file);
    }

    static u16 role(const char* word) {
        static constexpr struct {
            const char* name;
            u16 role;
        } kAll[] = {{"kHandling", kHandling}, {"kBlow", kBlow}, {"kClash", kClash}, {"kMind", kMind}, {"kWorked", kWorked}, {"kLevel", kLevel},
                    {"kFigure", kFigure}, {"kShot", kShot}, {"kImpact", kImpact}, {"kBlast", kBlast}, {"kPrivate", kPrivate}};
        for (const auto& r : kAll)
            if (std::strcmp(r.name, word) == 0) return r.role;
        CHECK_MSG(false, "the table has a role %s", word);
        return 0;
    }

    /// False: there is none, and nothing to test.
    explicit operator bool() const {
        if (rows.empty()) std::printf("    no table on this machine (python tools/sounds makes it)\n");
        return !rows.empty();
    }
};

const Row& row(const Table& t, const char* name) {
    const int at = t.find(std::string_view(name));
    REQUIRE_MSG(at >= 0, "%s is not in the table", name);
    return t[at];
}
}  // namespace

TEST(Table_TheRealOneIsCompleteAndInOrder) {
    const RealTable real;
    if (!real) return;
    const Table t{real.rows};
    CHECK(t.size() > 500 && t.size() < 1023);
    int told = 0;
    for (int i = 0; i < t.size(); i++) {
        CHECK_MSG(t[i].roles != 0, "%s has no role", t[i].name);
        CHECK_MSG(std::strncmp(t[i].name, "event:/", 7) == 0, "%s", t[i].name);
        CHECK(bool(t[i].event));
        if (i > 0) CHECK_MSG(t[i - 1].event.id < t[i].event.id, "%s is not in its place", t[i].name);
        CHECK_EQ(t.find(t[i].event), i);
        told += (t[i].roles & (kHandling | kBlow | kClash | kMind | kWorked)) != 0;
    }
    std::printf("    %d events, %d of them can be told\n", t.size(), told);
}

TEST(Table_TheRealOneKnowsWhatMatters) {
    const RealTable real;
    if (!real) return;
    const Table t{real.rows};
    // The mistakes that would be heard most. He hears his own pain, and his machine does not tell it: how he cries it tells.
    for (const char* name : {"event:/Sfx/Player/pc_Damage", "event:/Sfx/Player/pc_Death"}) CHECK_EQ(int(row(t, name).roles), int(kPrivate));
    CHECK_EQ(int(row(t, "event:/Sfx/Wpn/Pistol/M1911/wpn_pis_M1911_Trigger_Reset").roles), int(kHandling));
    CHECK_EQ(int(row(t, "event:/Sfx/Sosig/Gore/gor_Sosig_Sword_Slash").roles), int(kBlow));
    CHECK_EQ(int(row(t, "event:/Sfx/Interactable/CardboardBox/intr_CardboardBox_Open").roles), int(kHandling));
    CHECK_EQ(int(row(t, "event:/Sfx/Interactable/Doors/intr_Button_Press_A").roles), int(kWorked));
    CHECK_EQ(int(row(t, "event:/Sfx/Interactable/Doors/intr_Door_Sliding_SciFi_Move").roles), int(kWorked | kLevel));
    CHECK_EQ(int(row(t, "event:/Sfx/H3VR/Misc/GenericLever_Engage").roles), int(kWorked | kLevel));
    CHECK(!(row(t, "event:/Sfx/Wpn/Bot/Shots/Pistol/bwpn_Pistol_Shot_A").roles & kHandling));  // the toy gun: its shot is an event
    CHECK(row(t, "event:/Sfx/UI/ui_Select").roles & kPrivate);
    CHECK(row(t, "event:/Sfx/PowerUps/pwr_Generic_Active").roles & kBlast);

    // These go on until they are ended; the cut fades out by itself, and nobody ends a box that falls apart.
    for (const char* name : {"event:/Sfx/Wpn/Goofy/wpn_AirHorn", "event:/Sfx/TG/TG_Cloner_PlaceLoop", "event:/VO/Sosigs/vo_Sosig",
                             "event:/Sfx/Interactable/CardboardBox/intr_CardboardBox_Tear"})
        CHECK_MSG(row(t, name).held, "%s", name);
    for (const char* name : {"event:/Sfx/Sosig/Gore/gor_Sosig_Cut_Start", "event:/Sfx/Interactable/CardboardBox/intr_CardboardBox_Open"})
        CHECK_MSG(!row(t, name).held, "%s", name);

    // Whatever my player can do with an event that is also in his menus: the menu itself is never told.
    for (int i = 0; i < t.size(); i++)
        if (t[i].roles & kPrivate) {
            Source me;
            me.is = Source::Is::Me;
            CHECK(decide(t[i].roles, me, Because::OfPlay) == Verdict::Play);
            me.is = Source::Is::Nowhere;
            CHECK_MSG(decide(t[i].roles, me, Because::OfPlay) == Verdict::Play, "%s", t[i].name);
        }
}

// 57 events of the game have no place: his shots, birth, pain, death and high five, the alarm and the music (map 10b). None of them may come out
// of a friend. That these are all of them, and that what stands in has a place and an end, tools/sounds has looked up in the sound banks.
TEST(Others_EveryShotHasAStandIn) {
    const RealTable real;
    if (!real) return;
    const Table t{real.rows};
    const auto has = [](const std::string& name, const char* part) { return name.find(part) != std::string::npos; };
    int shots = 0, silent = 0, themselves = 0;
    for (int i = 0; i < t.size(); i++) {
        const std::string his = t[i].name;
        const StandIn s = for_others(t, t[i].event);
        if (s.event == t[i].event) {
            themselves++;
            CHECK_MSG(!has(his, "/Wpn/Fire/") && !has(his, "/Music/") && s.intensity < 0, "%s", his.c_str());
            continue;
        }
        // Only short ones are asked about when they are told (Ears::event).
        CHECK_MSG(!t[i].held, "%s goes on for a while", his.c_str());
        if (!s.event) {
            silent++;
            continue;
        }
        const std::string here = t[t.find(s.event)].name;
        if (his == "event:/Sfx/Player/Foley/pc_HighFive") {
            CHECK_MSG(here == "event:/Sfx/Imp/Sosig/imp_Meat_Dent_Small" && s.intensity == 0.3f, "%s with %g", here.c_str(), double(s.intensity));
            continue;
        }
        shots++;
        CHECK_MSG(has(his, "/Wpn/Fire/") && has(here, "/Wpn/Bot/Shots/"), "%s is heard as %s", his.c_str(), here.c_str());
        CHECK_MSG(t[t.find(s.event)].roles & kShot, "%s comes from his gun, and the gate would swallow it", here.c_str());
        CHECK_MSG(has(his, "/Suppressed/") == has(here, "/Suppressed/"), "%s is heard as %s", his.c_str(), here.c_str());
        CHECK_MSG((has(his, "/Shotgun/") || has(his, "_12ga")) == has(here, "Shotgun"), "%s is heard as %s", his.c_str(), here.c_str());
    }
    for (const char* name : {"event:/Sfx/Player/pc_Damage", "event:/Sfx/Player/pc_Death", "event:/Sfx/Player/Teleport/pc_Extrude"})
        CHECK_MSG(!for_others(t, row(t, name).event).event, "%s", name);
    // Which gun sounds like which: one of each kind.
    const std::pair<const char*, const char*> guns[] = {
        {"Pistol/wpn_pis_M1911_Fire", "Pistol/bwpn_Pistol_Shot_A"}, {"SMG-PCC/wpn_smg_Sterling_Fire", "Pistol/bwpn_Pistol_Shot_A"},
        {"Rifle/wpn_rfl_Trapdoor 1884_Fire", "Rifle/bwpn_RifleIntermediate_Shot_A"}, {"Shotgun/wpn_shg_CoachGun_Fire", "Shotgun/bwpn_Shotgun_Shot_A"},
        {"Suppressed/wpn_Supp_22LR_Fire", "Suppressed/bwpn_Suppressed_Pistol_Shot"}, {"Suppressed/wpn_Supp_223_Fire", "Suppressed/bwpn_Suppressed_IntermediateRifle_Shot"},
        {"Suppressed/wpn_Supp_762x39_Fire", "Suppressed/bwpn_Suppressed_IntermediateRifle_Shot"}, {"Suppressed/wpn_Supp_308_Fire", "Suppressed/bwpn_Suppressed_FullPowerRifle_Shot"},
        {"Suppressed/wpn_Supp_12gaSuperShort_Fire", "Suppressed/bwpn_Suppressed_Shotgun_Shot"}};
    for (const auto& [his, here] : guns)
        CHECK_MSG(for_others(t, row(t, ("event:/Sfx/Wpn/Fire/" + std::string(his)).c_str()).event).event == row(t, ("event:/Sfx/Wpn/Bot/Shots/" + std::string(here)).c_str()).event, "%s", his);
    CHECK_EQ(shots, 48);
    CHECK_EQ(silent, 8);
    CHECK_EQ(themselves, 514);
}
