// What the log says about single events: enough to find the one with the wrong letter, and never more than a line for each.
#include <algorithm>
#include <string>
#include <vector>

#include "base/log.hpp"
#include "script_port.hpp"

namespace coop::sound {
void watch_the_log();  // party.cpp: an error in the log is a failure
}

using namespace coop;
using namespace coop::sound;

namespace {

using Is = Source::Is;

std::vector<std::string>* g_lines = nullptr;

void keep(log::Level level, const char* line) {
    if (g_lines) g_lines->push_back((level == log::Level::Warn ? "! " : level == log::Level::Info ? "> " : "") + std::string(line));
}

struct Room : Desk {
    std::vector<std::string> lines;
    Room() {
        g_lines = &lines;
        log::set_sink(keep);
        port.objects = {{1, thing(Is::Me, 11)}, {2, thing(Is::Item, 12, false)}};
        port.shown = {{12, {1, 0, 0}}};
        port.owners = {{12, rep::PeerId(2)}};
    }
    ~Room() {
        g_lines = nullptr;
        watch_the_log();
    }
    int with(const char* part) const {
        return int(std::count_if(lines.begin(), lines.end(), [&](const std::string& l) { return l.find(part) != std::string::npos; }));
    }
};

}  // namespace

TEST(Diary_OneLineForEachEvent) {
    Room r;
    for (int i = 0; i < 50; i++) {
        r.make(kGrip, 1);
        r.make(kBolt, 2);
        r.run(0.1);
    }
    CHECK_EQ(r.with("told: event:/grip (R), from my own body"), 1);
    CHECK_EQ(r.with("its owner tells it: event:/bolt (R), from an item"), 1);
    CHECK_EQ(r.lines.size(), size_t(2));
    r.core.session_ended();
    r.core.session_started();
    r.make(kGrip, 1);
    CHECK_EQ(r.lines.size(), size_t(3));
}

TEST(Diary_WhoIsHeardToCry) {
    Room r;
    r.port.players = {21, 22};
    Sound s = Desk::sound(kVoice, {12, 0, 0});
    for (int i = 0; i < 6; i++) {
        s.line = "line_" + std::to_string(i);
        s.urgent = i % 3 == 2;
        s.from = rep::EntityId(21 + i % 2);
        r.tells(rep::PeerId(1 + i % 2), {s}, r.port.time);
        r.run(0.5);
        // An enemy who lives on his machine speaks with the same voice.
        s.from = 23;
        r.tells(3, {s}, r.port.time);
        r.run(0.5);
    }
    CHECK_EQ(r.with("> sound: player 1 is hurt and cries, heard here 12 m away"), 1);
    CHECK_EQ(r.with("> sound: player 2 is hurt and cries, heard here 12 m away"), 1);
    CHECK_EQ(r.with("> sound: player 1 cries as in death, heard here 12 m away"), 1);
    CHECK_EQ(r.with("> sound: player 2 cries as in death, heard here 12 m away"), 1);
    CHECK_EQ(r.lines.size(), size_t(4));
}

TEST(Diary_WhatIsWrongIsAWarning) {
    Room r;
    // A button that every machine presses by itself: here it was heard, and then somebody tells it.
    Sound button = Desk::sound(kButton, {1, 0, 0});
    r.make(button);
    r.tells(2, {button, button}, r.port.time);
    Sound strange = Desk::sound(kStrange);
    r.port.unknown = {kStrange};
    r.tells(2, {strange, strange}, r.port.time);
    r.run(0.5);
    CHECK_EQ(r.with("! sound: player 2 told what was heard here already: event:/button (M)"), 1);
    CHECK_EQ(r.with("! sound: player 2 told something that this game does not have: event 0000"), 1);
    // A long one without an end.
    r.tells(2, Desk::goes(1, Desk::sound(kHorn, {1, 0, 0})), r.port.time);
    r.run(kNoWord + 1);
    CHECK_EQ(r.with("! sound: player 2 has never ended this: event:/horn (RH)"), 1);
}

TEST(Diary_TwoOwnersOfOneCollisionAreNothingSpecial) {
    Room r;
    Sound clack = Desk::sound(kClack, {1, 0, 0});
    clack.clash = true;
    clack.from = 12;
    clack.impact.with = 13;
    Sound clonk = clack;
    clonk.from = 13;
    clonk.impact.with = 12;
    r.port.owners[13] = 1;
    r.port.shown[13] = {1, 0, 0};
    r.tells(2, {clack}, r.port.time);
    r.tells(1, {clonk}, r.port.time);
    r.run(0.5);
    CHECK_EQ(r.core.counts().twice, 1u);
    CHECK_EQ(r.with("!"), 0);
}

TEST(Diary_StrangersDoNotFillTheLog) {
    Room r;
    for (int i = 0; i < 100; i++) {
        Sound s = Desk::sound(kGrip);
        s.event.id[2] = 1000u + u32(i);
        r.make(s, 1);
        r.run(0.1);
    }
    CHECK_EQ(r.with("told: event "), 20);
}

TEST(Diary_WhatOnlyHeWasToHearIsInEveryLog) {
    // Not only for whoever looks for mistakes: by this one sees afterwards why somebody was heard, or was not.
    Room r;
    for (int i = 0; i < 3; i++) {
        r.tells(2, {Desk::sound(kPain), Desk::sound(kHighFive, {1, 0, 0}), Desk::sound(kBolt, {1, 0, 0})}, r.port.time);
        r.run(0.5);
    }
    CHECK_EQ(r.with("> sound: player 2 has done pc_Damage, for his own ears only"), 1);
    CHECK_EQ(r.with("> sound: player 2 has done pc_HighFive, heard here as imp_Meat_Dent_Small"), 1);
    CHECK_EQ(r.lines.size(), size_t(2));
    // Of what nobody has heard it does not say that somebody has.
    Room far;
    far.tells(2, {Desk::sound(kHighFive, {kFarthest + 1, 0, 0})}, far.port.time);
    far.run(0.5);
    CHECK_EQ(far.core.counts().far, 1u);
    CHECK_EQ(far.lines.size(), size_t(0));
}
