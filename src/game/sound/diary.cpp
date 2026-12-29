#include "game/sound/diary.hpp"

#include <algorithm>
#include <cstdio>
#include <string>

#include "base/log.hpp"
#include "base/mutation.hpp"

namespace coop::sound {

namespace {

constexpr size_t kMostStrangers = 20;

const char* name_of(Source::Is is) {
    using Is = Source::Is;
    switch (is) {
        case Is::Nowhere: return "a bare place";
        case Is::Unknown: return "something that nobody knows";
        case Is::Own: return "somebody whom nobody else has";
        case Is::Me: return "my own body";
        case Is::Item: return "an item";
        case Is::Enemy: return "an enemy";
        case Is::Player: return "another player";
        case Is::Machine: return "a machine";
        case Is::Level: return "the level";
    }
    return "?";
}

/// As in roles.txt.
std::string letters(u16 roles) {
    constexpr struct {
        u16 role;
        char letter;
    } kAll[] = {{kHandling, 'R'}, {kBlow, 'B'},  {kClash, 'C'}, {kMind, 'H'},   {kWorked, 'M'}, {kLevel, 'W'},
                {kFigure, 'E'},   {kShot, 'S'}, {kImpact, 'I'}, {kBlast, 'X'}, {kPrivate, 'L'}};
    std::string all;
    for (const auto& [role, letter] : kAll)
        if (roles & role) all += letter;
    return all;
}

}  // namespace

Diary::Diary(const Table& table) : table_(table), said_(size_t(table.size())) { strangers_.reserve(kMostStrangers); }

void Diary::clear() {
    said_.assign(said_.size(), 0);
    strangers_.clear();
    cried_ = 0;
}

bool Diary::first(const Event& event, What what) {
    const int row = table_.find(event);
    u8* said = row >= 0 ? &said_[size_t(row)] : nullptr;
    if (!said) {
        const auto known = std::find_if(strangers_.begin(), strangers_.end(), [&](const auto& s) { return s.first == event; });
        if (known != strangers_.end()) said = &known->second;
        else if (strangers_.size() < kMostStrangers) said = &strangers_.emplace_back(event, u8(0)).second;
        else return false;
    }
    const u8 bit = u8(1 << int(what));
    if ((*said & bit) && !COOP_MUT("the_diary_repeats_itself")) return false;
    *said |= bit;
    return true;
}

void Diary::note(const Event& event, What what, Source::Is from) {
    if (first(event, what)) write(event, what, name_of(from));
}

void Diary::note(const Event& event, What what, rep::PeerId by) {
    if (!first(event, what)) return;
    char who[24];
    std::snprintf(who, sizeof who, "player %d", int(by));
    write(event, what, who);
}

void Diary::heard(const Event& his, const Event& as, rep::PeerId by) {
    if (!first(his, as ? What::ForOthers : What::HisOwn)) return;
    if (as) COOP_INFO("sound: player %d has done %s, heard here as %s", int(by), table_.short_name(his).c_str(), table_.short_name(as).c_str());
    else COOP_INFO("sound: player %d has done %s, for his own ears only", int(by), table_.short_name(his).c_str());
}

void Diary::cried(rep::PeerId by, bool dying, float metres) {
    static_assert(rep::kMaxPeers <= 16, "two bits for each");
    const u32 bit = 1u << (2 * int(by) + int(dying));
    if (by >= rep::kMaxPeers || ((cried_ & bit) && !COOP_MUT("the_diary_repeats_itself"))) return;
    cried_ |= bit;
    COOP_INFO("sound: player %d %s, heard here %.0f m away", int(by), dying ? "cries as in death" : "is hurt and cries", double(metres));
}

void Diary::write(const Event& event, What what, const char* about) {
    if ((what == What::Told || what == What::NotHere) && !log::wanted(log::Level::Debug)) return;
    const int row = table_.find(event);
    const std::string name = row >= 0 ? table_[row].name : table_.short_name(event);
    const std::string is = row >= 0 ? letters(table_[row].roles) : "no letters";
    switch (what) {
        case What::Told: COOP_DEBUG("sound: told: %s (%s), from %s", name.c_str(), is.c_str(), about); break;
        case What::NotHere: COOP_DEBUG("sound: not played here, its owner tells it: %s (%s), from %s", name.c_str(), is.c_str(), about); break;
        case What::ForOthers:
        case What::HisOwn: break;  // heard() says it, with both names
        case What::Twice: COOP_WARN("sound: %s told what was heard here already: %s (%s). Does every machine make it by itself?", about, name.c_str(), is.c_str()); break;
        case What::Unknown: COOP_WARN("sound: %s told something that this game does not have: %s", about, name.c_str()); break;
        case What::GivenUp: COOP_WARN("sound: %s has never ended this: %s (%s)", about, name.c_str(), is.c_str()); break;
    }
}

}  // namespace coop::sound
