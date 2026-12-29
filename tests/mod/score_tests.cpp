// What may go to a leaderboard: the gate with its three boards, and the book that outlives the game.
#include <stdexcept>

#include "helpers.hpp"
#include "mod/files.hpp"
#include "mod/score_book.hpp"
#include "mod/score_gate.hpp"

using namespace coop;
using namespace coop::mod;
using Why = Rest::Why;

namespace {

/// One game after the other with the same book. `clean`: the scene in which he is.
struct Scores {
    TestLog log;
    TestFolder folder;
    std::string file = folder / "coop-install.cfg";
    Rest rest;
    ScoreBook book;
    ScoreGate gate{rest, book};
    i64 experience = 0;
    int profile = 0;

    explicit Scores(const std::string& name) : folder(name) { book.open(file); }
    void scene(bool clean) { rest.begins({.off = clean}); }
    void next_start() { book.open(file); }
    /// The game adds it and sends the whole sum, from inside the same call.
    bool gains(i32 more) {
        gate.gains(profile, experience);
        experience += more;
        return gate.may_send("totalxp", experience);
    }
};

}  // namespace

TEST(Gate_TheThreeBoards) {
    Scores s("gate-boards");
    s.scene(false);
    CHECK(!s.gate.may_send("challenge_12", 900) && s.gate.last().why == Why::Mod);
    CHECK(!s.gate.may_send("challenge_course_3_ipsec", 1));
    CHECK(!s.gate.may_send("facility_dailyrun_4741", 5000));
    s.scene(true);
    CHECK(s.gate.may_send("challenge_12", 900) && s.gate.last().sent && s.gate.last().why == Why::Nothing);
    CHECK(s.gate.may_send("facility_dailyrun_4742", 5000));
    CHECK(s.gate.may_send("facility_dailyrun_4742", 5001));  // that he has played it for the board is the game's own business
    // Day 4741 was played with the mod just now.
    CHECK(!s.gate.may_send("facility_dailyrun_4741", 9000));
    CHECK(s.gate.last().day_used && s.gate.last().why == Why::Nothing && !s.gate.last().sent);
    CHECK(TestLog::count("facility_dailyrun_4741 is not sent: this day was played already") == 1 && TestLog::count("challenge_12 is not sent: the mod was awake") == 1);
    CHECK(s.gains(100));
}

/// The run ends while he is still loading: his game goes through its end for him, and the score of a level in which he has not been comes here.
TEST(Gate_ALevelInWhichHeHasNotBeen) {
    Scores s("gate-passes");
    s.scene(false);
    CHECK(!s.gate.may_send("facility_dailyrun_4741", 999, false) && !s.gate.lets_out([] { return std::string("facility_dailyrun_4741"); }, 999, false));
    CHECK(s.gate.last().board == ScoreGate::Board::Daily && !s.gate.last().sent && !s.book.day_used(4741));
    s.scene(true);
    CHECK(s.gate.may_send("facility_dailyrun_4741", 5000));  // later and alone it is his first
    s.scene(false);
    CHECK(!s.gate.may_send("facility_dailyrun_4742", 999) && s.book.day_used(4742));
}

TEST(Gate_AnUnknownBoard) {
    Scores s("gate-unknown");
    s.scene(false);
    CHECK(!s.gate.may_send("snowball_fight", 3) && !s.gate.may_send("", 3));
    s.scene(true);
    CHECK(s.gate.may_send("snowball_fight", 3));
    // A day that nobody can read is no day that he has not played.
    CHECK(!s.gate.may_send("facility_dailyrun_", 3) && !s.gate.may_send("facility_dailyrun_47x", 3) && !s.gate.may_send("facility_dailyrun_99999999999", 3));
}

/// In a hook an error means: as if nobody had been asked.
TEST(Gate_ItFails_NothingIsSent) {
    Scores s("gate-fails");
    s.scene(true);
    CHECK(s.gate.lets_out([] { return std::string("challenge_1"); }, 5));
    CHECK(!s.gate.lets_out([]() -> std::string { throw std::runtime_error("a string that is none"); }, 5));
    CHECK(!s.gate.lets_out([]() -> std::string { throw 5; }, 5));
    CHECK_EQ(TestLog::count("nobody can say what it is"), 2);
    CHECK(s.gate.lets_out([] { return std::string("challenge_1"); }, 5));
}

TEST(Book_TheTotalOfAProfile) {
    Scores s("book-total");
    s.scene(true);
    CHECK(s.gains(100) && s.gains(50));
    s.next_start();
    CHECK(s.gains(10) && s.book.total(0) == 160);
    s.profile = 1;  // another one, from the beginning
    const i64 first = std::exchange(s.experience, 0);
    CHECK(s.gains(7) && s.book.total(1) == 7);
    s.profile = 0;
    s.experience = first;
    CHECK(s.gains(1) && s.book.total(0) == 161 && s.book.total(1) == 7);
    s.profile = 7;
    s.experience = 0;
    CHECK(!s.gains(1) || !s.book.total(7));  // the game has three
}

/// Everything from before this book was kept, or a save that the installer has brought.
TEST(Book_ATotalFromBefore) {
    Scores s("book-before");
    s.experience = 12345;
    s.scene(true);
    CHECK(!s.gains(100) && !s.gains(100));
    CHECK(!s.gate.may_send("totalxp", 5));  // nobody has gained anything
}

TEST(Book_OneDirtyGainAndItIsOver) {
    Scores s("book-dirty");
    s.scene(true);
    CHECK(s.gains(100));
    s.scene(false);
    CHECK(!s.gains(0) && !s.book.total(0));  // nothing at all, but nobody has to work that out
    s.scene(true);
    CHECK(!s.gains(5) && !s.gains(5));
    s.next_start();
    CHECK(!s.gains(5));
    s.experience = 0;  // the profile was deleted
    CHECK(s.gains(5) && s.gains(5));
    // The first gain of a new profile together, and then alone.
    s.profile = 2;
    s.experience = 0;
    s.scene(false);
    CHECK(!s.gains(10));
    s.scene(true);
    CHECK(!s.gains(10));
}

/// The game says it too when he has gained nothing, for a challenge without a medal for example, and on a new profile that is a total of 0.
TEST(Book_NothingGainedYet) {
    Scores s("book-nothing");
    s.scene(true);
    CHECK(s.gains(0));
    s.next_start();
    CHECK(s.book.readable() && !s.book.day_used(4800) && s.gate.may_send("facility_dailyrun_4800", 5000));
    CHECK(s.gains(0) && s.gains(100));
    s.next_start();
    CHECK(s.gains(100) && s.book.total(0) == 200);
}

/// The mod was taken off, he has played on, and it is back: the number does not fit.
TEST(Book_BegunTogetherGoesOnAlone) {
    Scores s("book-gap");
    s.scene(true);
    CHECK(s.gains(100));
    s.experience += 40;
    s.next_start();
    CHECK(!s.gains(1) && !s.book.total(0));
}

TEST(Book_Days) {
    Scores s("book-days");
    CHECK(!s.book.day_used(4741));
    s.book.use_day(4741);
    s.book.use_day(4741);
    CHECK(s.book.day_used(4741) && !s.book.day_used(4742));
    CHECK_EQ(read_all(s.file), std::string("days=4741\n"));
    for (int day = 5000; day < 5040; day++) s.book.use_day(day);
    s.next_start();
    CHECK(s.book.readable() && s.book.day_used(5039) && s.book.day_used(5010) && !s.book.day_used(5009) && !s.book.day_used(4741));
    // It stands beside the number of the headset, which stays.
    write_all(s.file, "install=00ff\ndays=1\nxp0=5\n");
    s.next_start();
    s.book.use_day(2);
    CHECK_EQ(read_all(s.file), std::string("install=00ff\ndays=1,2\nxp0=5\n"));
}

TEST(Book_DaysThatWereSent) {
    Scores s("book-sent");
    s.scene(true);
    CHECK(!s.book.has_sent(4741) && s.gate.may_send("facility_dailyrun_4741", 5) && s.gate.may_send("facility_dailyrun_4741", 6));
    CHECK(s.book.has_sent(4741) && !s.book.day_used(4741));
    CHECK_EQ(read_all(s.file), std::string("sent=4741\n"));
    s.scene(false);
    CHECK(!s.gate.may_send("facility_dailyrun_4742", 5));
    s.next_start();
    CHECK(s.book.has_sent(4741) && !s.book.has_sent(4742) && s.book.day_used(4742) && !s.book.day_used(4741));
    for (int day = 5000; day < 5040; day++) s.book.day_sent(day);
    s.next_start();
    CHECK(s.book.readable() && s.book.has_sent(5039) && s.book.has_sent(5010) && !s.book.has_sent(5009) && !s.book.has_sent(4741));
    // The file of a version that did not know it.
    write_all(s.file, "days=4741\n");
    s.next_start();
    CHECK(s.book.readable() && s.book.day_used(4741) && !s.book.has_sent(4741));
}

/// A day that has brought him its experience, or of which the server says that he has had it, brings none any more. One that he has begun himself is used up for the runs of others.
TEST(Book_WhatADayStillBrings) {
    Scores s("book-experience");
    const auto is = [&](i32 day, bool own, bool of_another, bool untouched) { return s.book.pays(day, false) == own && s.book.pays(day, true) == of_another && s.book.untouched(day) == untouched; };
    CHECK(is(4741, true, true, true));
    s.book.use_day(4741);
    s.next_start();  // his game has crashed in it, and he comes back
    CHECK(is(4741, true, true, false));
    s.book.end_day(4741), s.book.end_day(4741);
    s.book.begins_day(4742);
    s.book.day_sent(4743);
    s.next_start();
    CHECK(s.book.readable() && is(4741, false, false, false) && is(4742, true, false, false) && is(4743, true, false, false) && is(4744, true, true, true));
    CHECK(s.book.day_ended(4741) && !s.book.day_ended(4742) && !s.book.day_used(4742) && !s.book.has_sent(4742));
    CHECK_EQ(read_all(s.file), std::string("days=4741\nended=4741\nbegun=4742\nsent=4743\n"));
    for (int day = 5000; day < 5040; day++) s.book.begins_day(day), s.book.end_day(day);
    s.next_start();
    CHECK(s.book.readable() && !s.book.pays(5010, false) && !s.book.pays(5010, true) && s.book.untouched(5009));
    for (const char* text : {"begun=4741,x\n", "ended=4741:5\n"}) {
        write_all(s.file, text);
        s.next_start();
        CHECK_MSG(!s.book.readable(), "%s", text);
    }
}

TEST(Book_ADamagedFileIsNo) {
    Scores s("book-damaged");
    s.scene(true);
    for (const char* text : {"days=4741,47", "days=4741,x\nxp0=100\n", "days=4741\nxp0=10o\n", "xp1=-4\n"}) {
        write_all(s.file, text);
        s.next_start();
        const bool whole = std::string_view(text) == "days=4741,47";
        CHECK_MSG(s.book.readable() == whole, "%s", text);
        if (whole) continue;
        s.experience = 0;
        CHECK(!s.gate.may_send("facility_dailyrun_4800", 1) && !s.gains(1));
        CHECK(s.gate.may_send("challenge_1", 1));  // that needs no book
        s.next_start();  // what was played meanwhile is written down, and the rest is as it was
        CHECK(s.book.readable() && s.book.day_used(4800) && !s.book.day_used(4801));
    }
    // One that is there and cannot be read at all: too large for what it should be.
    write_all(s.file, std::string(70000, 'x'));
    s.next_start();
    s.experience = 0;
    CHECK(!s.book.readable() && s.book.day_used(4900) && !s.gate.may_send("facility_dailyrun_4900", 1) && !s.gains(1));
}

/// Then it counts until the game ends.
TEST(Book_CannotBeWritten) {
    Scores s("book-locked");
    std::filesystem::create_directories(s.file + ".new");  // the place where the new one would be made
    s.scene(true);
    s.book.use_day(4741);
    CHECK(s.book.day_used(4741) && !files::exists(s.file) && TestLog::count("cannot be written") == 1);
    CHECK(s.gains(10) && s.gains(10));
}
