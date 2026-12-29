// The three doors behind which a score begins that a leaderboard knows: what he reads there, what his answer does, and that sheet and gate
// never say two things. And the words afterwards.
#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "game/panel/layout.hpp"
#include "game/panel/text.hpp"
#include "game/panel/toasts.hpp"
#include "game/scores/core.hpp"
#include "mod/helpers.hpp"

using namespace coop;
using namespace coop::mod;
using namespace coop::scores;
using panel::View;
using What = panel::Command::What;
using Why = Rest::Why;
using Texts = std::vector<std::string>;

namespace {

std::string in_one_line(std::string text) {
    std::replace(text.begin(), text.end(), '\n', ' ');
    return text;
}

constexpr i32 kToday = 4741;
constexpr Way kDaily{.door = Door::Daily, .day = kToday}, kRange{.door = Door::Range}, kHere{.door = Door::Challenge, .loads = false}, kOther{.door = Door::Challenge};
constexpr Way kDayAgain{.door = Door::Daily, .day = kToday, .again = true};  // the server knows that he has had it, and his friends are here

/// A player with his game, the mod's rule, book and gate, and three terminals.
struct Bench final : Port {
    TestLog log;
    TestFolder folder;
    Rest rest;
    Rest::Now now;
    ScoreBook book;
    ScoreGate gate{rest, book};
    Core core{{rest, book, gate}, *this};

    bool has_note = true, can_be_kept = true, can_show = true, ready = true, near_it = true, guest = false, in_a_range = false, black = false;
    std::optional<View> sheet;
    int drawn = 0;
    Texts did, said;
    i32 page_day = 0;               // the game has loaded the page anew
    std::optional<Way> on_his_way;  // the grinder has him, or the range is being loaded

    explicit Bench(const std::string& name, bool off = false) : folder("scores-" + name) {
        book.open(folder / "coop-install.cfg");
        now.off = off;
        rest.begins(now);
        frame();
    }

    void at_a_door() override { rest.at_a_door(); }
    void without_it() override { rest.without_it(); }
    void goes_in() override { rest.goes_in(); }
    bool note() const override { return asked++, has_note; }
    mutable int asked = 0;  // it stands in the settings, and reading there costs memory
    bool set_note(bool on) override { return has_note = on, can_be_kept; }
    void say(std::string_view title, std::string_view text) override {
        said.push_back(std::string(title) + ": " + std::string(text));
        CHECK_MSG(panel::width(title, 1) <= 14 && panel::width(text, 1) <= panel::Toasts::kTextRoom, "too long for a message: %s", said.back().c_str());
    }
    bool show(const Way&, const View& view) override {
        if (!can_show) return false;
        drawn += !sheet || !(*sheet == view);
        sheet = view;
        return true;
    }
    void hide() override { sheet.reset(); }
    void enter(const Way& way) override {
        did.push_back("again");
        Way there = way;
        if (page_day != 0 && page_day != way.day) there.day = page_day, there.again = false;
        if (ready) pull(there);
    }
    void load(const Way& way) override {
        did.push_back("loads");
        on_his_way = way;
    }

    void frame() {
        now.can_rest = true;
        rest.look(now);
        core.update({sheet.has_value() && near_it, guest, in_a_range && !black});
    }
    /// The lever, or "Start Challenge". True: the game has let him in.
    bool pull(const Way& way) {
        if (!core.at_door(way)) return false;
        did.push_back("in");
        if (way.loads) on_his_way = way;
        return true;
    }
    bool press(What what) {
        const std::vector<panel::Button> all = sheet ? sheet->buttons : std::vector<panel::Button>();
        const auto b = std::find_if(all.begin(), all.end(), [&](const panel::Button& one) { return one.command.what == what; });
        if (b == all.end() && !(sheet && what == What::Tick)) return false;
        core.press(what == What::Tick ? sheet->tick.command : b->command);
        frame();
        return true;
    }
    std::string buttons() const {
        std::string all;
        for (const panel::Button& b : sheet ? sheet->buttons : std::vector<panel::Button>())
            if (!b.label.empty()) all += (all.empty() ? "" : ", ") + b.label;
        return all;
    }
    std::string words() const { return sheet ? in_one_line(sheet->info) : ""; }
    void company(bool session, bool others) {
        if (session && !now.session) rest.session_begins();
        now.session = session;
        now.others = others;
        frame();
    }
    void scene(bool board, bool results = false) {
        core.scene_leaving();
        rest.scene_over(now, {results, board, true, true});
        on_his_way.reset();
        in_a_range = board;
        frame();
    }
    Texts take(Texts& from) { return std::exchange(from, {}); }
};

void check_fits(const View& v) {
    const panel::Layout l = panel::lay_out(v);
    CHECK_MSG(std::fabs(l.height - kSheetHeight) < 0.1f, "%.1f high: %s", l.height, v.info.c_str());
    CHECK_MSG(v.title.find("…") == v.title.npos && v.info.find("…") == v.info.npos, "cut: %s", v.info.c_str());
    for (const panel::Piece& p : l.pieces) {
        const bool button = p.kind == panel::Piece::Kind::Button || p.kind == panel::Piece::Kind::SmallButton;
        std::string_view rest = p.text;
        if (rest.starts_with("<alpha=#99>")) rest.remove_prefix(11);
        while (!rest.empty()) {
            const size_t end = std::min(rest.find('\n'), rest.size());
            CHECK_MSG(panel::width(rest.substr(0, end), p.font) <= p.box.width - (button ? 2 * panel::kLabelMargin : 0) + 1e-3f, "too wide: %s", p.text.c_str());
            rest.remove_prefix(std::min(end + 1, rest.size()));
        }
        CHECK(p.box.x >= panel::kInset && p.box.x + p.box.width <= panel::kPanelWidth - panel::kInset && p.box.y >= panel::kInset && p.box.y + p.box.height <= l.height - panel::kInset);
        for (const panel::Piece& q : l.pieces)
            CHECK_MSG(&p == &q || p.box.x + p.box.width <= q.box.x + 1e-3f || q.box.x + q.box.width <= p.box.x + 1e-3f || p.box.y + p.box.height <= q.box.y + 1e-3f ||
                          q.box.y + q.box.height <= p.box.y + 1e-3f, "%s covers %s", p.text.c_str(), q.text.c_str());
    }
}

}  // namespace

TEST(Sheet_NothingWhenItCounts) {
    Bench b("counts", true);
    for (const Way& way : {kDaily, kRange}) CHECK(b.pull(way) && !b.sheet);
    b.scene(true);
    CHECK(b.pull(kHere) && b.pull(kOther) && !b.sheet && b.said.empty());
    CHECK(b.gate.may_send("challenge_1", 5) && b.gate.may_send("facility_dailyrun_4741", 5));
    b.frame();
    CHECK(b.said.empty() && b.core.note_for_results().empty());
}

TEST(Sheet_EveryReasonAndEveryButton) {
    struct Case {
        const char* what;
        Way way;
        bool session, others, played;  // played: it has brought him its experience
        const char *words, *buttons;
        bool broken_off = false;
    };
    const Case cases[] = {
        {"the mod is on", kDaily, false, false, false, "The co-op mod is on. Only what you do alone and without it is sent. It is still your run of today.", "Go in without it, Go in anyway, Back"},
        {"his game is open", kDaily, true, false, false, "Your game is open to others. Only what you do alone and without the co-op mod is sent. It is still your run of today.", "Go in anyway, Back"},
        {"with others", kDaily, true, true, false, "You are not alone. Only what you do alone and without the co-op mod is sent. It is still your run of today.", "Go in anyway, Back"},
        {"a day from before", kDaily, false, false, true, "You have played today's level: not sent, and no experience.", "Go in anyway, Back"},
        {"a day from before, and open", kDaily, true, false, true, "You have played today's level: not sent, and no experience.", "Go in anyway, Back"},
        {"a day from before, and others", kDaily, true, true, true, "You have played today's level: not sent, and no experience. It is today's run for whoever has not played it.", "Go in anyway, Back"},
        {"once more, with others", kDayAgain, true, true, false, "You have played today's level: not sent, and no experience. It is today's run for whoever has not played it.", "Go in anyway, Back"},
        {"a day that was broken off", kDaily, false, false, false, "You have been in today's level already, so this is not sent.", "Go in anyway, Back", true},
        {"a day that was broken off, and others", kDaily, true, true, false, "You have been in today's level already, so this is not sent. It is today's run for whoever has not played it.", "Go in anyway, Back", true},
        {"to a range, the mod is on", kRange, false, false, false, "The co-op mod is on. Only what you do alone and without it is sent.", "Go in without it, Go in anyway, Back"},
        {"to a range, with others", kRange, true, true, false, "You are not alone. Only what you do alone and without the co-op mod is sent.", "Go in anyway, Back"},
        {"to the other range", kOther, false, false, false, "The co-op mod is on. Only what you do alone and without it is sent.", "Load without it, Start anyway, Back"},
        {"to the other range, open", kOther, true, false, false, "Your game is open to others. Only what you do alone and without the co-op mod is sent.", "Start anyway, Back"},
        {"in the range", kHere, false, false, false, "The co-op mod was on in this range. Load it again without it and it counts, but what lies here is gone.", "Load without it, Start anyway, Back"},
        {"in the range, with others", kHere, true, true, false, "You are not alone. Only what you do alone and without the co-op mod is sent.", "Start anyway, Back"},
    };
    for (const Case& c : cases) {
        Bench b("reasons");
        if (c.played || c.broken_off) b.book.use_day(kToday);
        if (c.played) b.book.end_day(kToday);
        b.scene(c.way.door == Door::Challenge);
        if (c.session) b.company(true, c.others);
        CHECK(!b.pull(c.way) && b.sheet);
        CHECK_MSG(in_one_line(b.sheet->title) == "This will not count for the leaderboard" && b.words() == c.words && b.buttons() == c.buttons, "%s: %s | %s", c.what, b.words().c_str(), b.buttons().c_str());
        check_fits(*b.sheet);
        // Back: nothing has happened, and the lever works again.
        CHECK(!b.pull(c.way));
        CHECK(b.press(What::GoBack) && !b.sheet && b.did.empty());
        CHECK(!b.pull(c.way) && b.sheet);
        CHECK(b.press(What::GoAnyway) && !b.sheet && b.take(b.did) == Texts({"again", "in"}));
        CHECK_MSG(!b.rest.for_this_time(), "%s", c.what);
    }
    // What the range knows of the past, and he is alone again.
    for (const bool others : {false, true}) {
        Bench b("past", true);
        b.scene(true);
        b.company(true, others);
        b.company(false, false);
        CHECK(!b.pull(kHere));
        CHECK_EQ(b.words(), std::string(others ? "You have not been alone in this range." : "Your game was open in this range.") + " Load it again without the co-op mod and it counts, but what lies here is gone.");
        check_fits(*b.sheet);
    }
}

/// He presses it in the hub: the mod is off for this attempt and not longer, and the score is sent.
TEST(Sheet_WithoutItOnlyWhenItCountsThen) {
    Bench b("without");
    CHECK(!b.pull(kRange) && b.press(What::GoWithout) && b.take(b.did) == Texts({"again", "in"}));
    b.frame();
    CHECK(!b.rest.asleep());  // until the grinder has him he keeps his body
    b.scene(true);
    CHECK(b.rest.asleep() && b.rest.clean() && b.pull(kHere) && b.gate.may_send("challenge_1", 5));
    CHECK(b.pull(kOther) && !b.sheet);  // to the other range it goes on
    b.scene(true);
    CHECK(b.pull(kHere) && b.gate.may_send("challenge_2", 5));
    b.scene(false);
    CHECK(!b.rest.asleep());
    // In the range it was on: the same range once more, and the challenge begins there.
    b.pull(kRange), b.press(What::GoAnyway);
    b.take(b.did);
    b.scene(true);
    b.rest.with_it();
    Bench c("without-range");
    c.scene(true);
    CHECK(!c.pull(kHere) && c.press(What::GoWithout) && c.take(c.did) == Texts{"loads"} && c.on_his_way);
    c.scene(true);
    CHECK(c.rest.clean() && c.pull(kHere));
    // A friend comes in the moment in which he presses it: it would not count any more, so it does nothing.
    Bench d("without-late");
    CHECK(!d.pull(kDaily));
    const panel::Command from_before = d.sheet->buttons[0].command;
    CHECK(from_before.what == What::GoWithout);
    d.rest.session_begins();
    d.now.session = d.now.others = true;
    d.core.press(from_before);
    d.frame();
    CHECK(d.sheet && d.did.empty() && !d.rest.for_this_time());
    d.frame();
    CHECK_EQ(d.buttons(), std::string("Go in anyway, Back"));
}

/// He points at a button, and in the moment in which he pulls the trigger somebody comes or goes: every button has its own place on each sheet of a
/// door, and nothing else is ever there.
TEST(Sheet_NothingMovesUnderHisRay) {
    for (const Door door : {Door::Daily, Door::Range, Door::Challenge}) {
        std::map<std::string, panel::Box> places;
        for (int reason = int(Reason::DayPlayed); reason <= int(Reason::WasMod); reason++) {
            if (door != Door::Daily && Reason(reason) <= Reason::DayUnknown) continue;
            for (int i = 0; i < 8; i++) {
                const View v = draw({.door = door, .reason = Reason(reason), .counts_without = (i & 1) != 0, .with_others = (i & 2) != 0, .ticked = (i & 4) != 0});
                if (door == Door::Challenge || Reason(reason) < Reason::WasOthers) check_fits(v);
                for (const panel::Piece& p : panel::lay_out(v).pieces) {
                    if (p.command.what == What::None) continue;
                    const auto [first, is_new] = places.try_emplace(p.command.what == What::Tick ? "the box" : p.text, p.box);
                    CHECK_MSG(is_new || first->second == p.box, "%s: at %.1f and at %.1f", p.text.c_str(), first->second.y, p.box.y);
                }
            }
        }
        CHECK_EQ(places.size(), size_t(4));
        for (const auto& [a, one] : places)
            for (const auto& [b, other] : places) CHECK_MSG(a == b || one.y + one.height <= other.y || other.y + other.height <= one.y, "%s and %s", a.c_str(), b.c_str());
    }
}

/// The grinder lets him go, and he goes in somewhere else: what he has pressed at the first door is over.
TEST(Sheet_FromADoorThatLedNowhere) {
    Bench b("nowhere");
    CHECK(!b.pull(kDaily) && b.press(What::GoWithout));
    CHECK(b.rest.for_this_time());
    CHECK(!b.pull(kRange) && b.sheet && !b.rest.for_this_time());  // here he is asked anew
    b.press(What::GoBack);
    // Told no at one door, and at the next one nothing stands in the way any more.
    b.company(true, true);
    CHECK(!b.pull(kDaily) && b.press(What::GoAnyway));
    b.company(false, false);
    b.now.off = true;
    b.scene(false);
    CHECK(b.pull(kRange) && !b.sheet);
    b.scene(true);
    CHECK(b.rest.clean() && b.pull(kHere) && !b.sheet);
    // Told no at the lever, let go, and in without the mod: in that range he has not been told anything yet.
    Bench c("nowhere-told");
    CHECK(!c.pull(kRange) && c.press(What::GoAnyway));
    CHECK(!c.pull(kRange) && c.press(What::GoWithout));
    c.scene(true);
    CHECK(c.rest.clean() && c.pull(kHere));
    c.rest.with_it();  // he turns the mod on there
    c.frame();
    CHECK(!c.pull(kHere) && c.sheet);
    // "Start anyway" at a challenge of the other range, which does not come. That no is over when he loads this one without the mod.
    Bench d("nowhere-no");
    d.scene(true);
    CHECK(!d.pull(kOther) && d.press(What::GoAnyway) && d.on_his_way);
    CHECK(!d.pull(kHere) && d.press(What::GoWithout) && d.did.back() == "loads");
    d.scene(true);
    CHECK(d.rest.clean() && d.pull(kHere) && d.gate.may_send("challenge_1", 5));
    // A button of one sheet and the lever of another terminal in the same frame.
    Bench e("nowhere-press");
    CHECK(!e.pull(kRange));
    e.core.press(e.sheet->buttons[1].command);
    CHECK(!e.pull(kDaily));
    e.frame();
    CHECK(e.sheet && e.did.empty());
}

/// The day changes while he reads, and the game loads his page anew. His "Go in anyway" was said to the day that he has read of.
TEST(Sheet_TheDayChangesWhileHeReads) {
    Bench b("midnight");
    b.company(true, true);
    CHECK(!b.pull(kDayAgain) && b.words().starts_with("You have played today's level: not sent"));
    b.page_day = kToday + 1;
    CHECK(b.press(What::GoAnyway) && b.take(b.did) == Texts{"again"} && !b.on_his_way && b.sheet);
    CHECK_EQ(b.words(), std::string("You are not alone. Only what you do alone and without the co-op mod is sent. It is still your run of today."));
    CHECK(b.press(What::GoAnyway) && b.take(b.did) == Texts({"again", "in"}) && b.on_his_way->day == kToday + 1);
    // The other way round, and where it changes nothing of what he has read.
    Bench c("midnight-had");
    c.book.use_day(kToday + 1), c.book.end_day(kToday + 1);
    CHECK(!c.pull(kDaily));
    c.page_day = kToday + 1;
    CHECK(c.press(What::GoAnyway) && c.sheet && !c.on_his_way && c.words() == "You have played today's level: not sent, and no experience.");
    c.page_day = kToday + 2;
    CHECK(c.press(What::GoAnyway) && c.sheet && c.words().starts_with("The co-op mod is on."));
    c.page_day = kToday + 3;
    c.take(c.did);
    CHECK(c.press(What::GoAnyway) && !c.sheet && c.take(c.did) == Texts({"again", "in"}));
    // It would count now, and he has read that it does not: nobody lets him in for that, and the lever is as it was.
    Bench d("midnight-counts", true);
    d.book.use_day(kToday);
    CHECK(!d.pull(kDaily));
    d.page_day = kToday + 1;
    CHECK(d.press(What::GoAnyway) && !d.sheet && !d.on_his_way);
    Way next = kDaily;
    next.day = kToday + 1;
    CHECK(d.pull(next) && !d.sheet && d.on_his_way);
}

/// He is back in his own game, and the mod tries to get back to the host: nobody is there, and it does not count.
TEST(Sheet_WhileItLooksForTheHost) {
    for (const bool off : {false, true}) {
        Bench b("lost", off);
        const auto looks = [&](bool on) {
            b.now.session = b.now.lost = on;
            b.frame();
        };
        looks(true);
        CHECK(!b.pull(kDaily));
        CHECK_EQ(b.words(), std::string("The co-op mod is looking for your host. Only what you do alone and without it is sent. It is still your run of today."));
        CHECK_EQ(b.buttons(), std::string("Go in anyway, Back"));
        check_fits(*b.sheet);
        b.press(What::GoBack);
        b.scene(true);
        CHECK(!b.pull(kHere) && b.words() == "The co-op mod is looking for your host. Only what you do alone and without it is sent." && b.buttons() == "Start anyway, Back");
        CHECK(!b.gate.may_send("challenge_1", 5));
        b.frame();
        CHECK_EQ(b.take(b.said), Texts{"Not sent to the leaderboard: The co-op mod was looking for your host."});
        looks(false);  // it has given up
        CHECK_EQ(b.words(), std::string("The co-op mod has looked for your host here. Load the range again without it and it counts, but what lies here is gone."));
        CHECK_EQ(b.buttons(), std::string("Load without it, Start anyway, Back"));
        check_fits(*b.sheet);
        CHECK(b.press(What::GoWithout));
        b.scene(true);
        CHECK(b.pull(kHere) && b.gate.may_send("challenge_1", 5));
        // Where he has been with him that is the reason, now and later.
        b.company(true, true);
        looks(false);
        b.now.others = false;
        looks(true);
        CHECK(!b.pull(kHere) && b.words().starts_with("The co-op mod is looking"));
        looks(false);
        CHECK(b.words().starts_with("You have not been alone in this range."));
    }
}

TEST(Sheet_WhatItHasSaidHolds) {
    Bench b("holds", true);
    b.company(true, true);
    CHECK(!b.pull(kRange) && b.press(What::GoAnyway) && b.on_his_way);
    b.company(false, false);  // the last friend goes while the grinder has him
    b.scene(true);
    CHECK(b.rest.asleep() && !b.rest.clean() && !b.gate.may_send("challenge_1", 5));
    CHECK(b.pull(kHere) && !b.sheet);  // he has been told at the terminal
    b.scene(true);
    CHECK(b.pull(kHere) && b.gate.may_send("challenge_1", 5));
    // With the box ticked nothing is shown, and it holds all the same.
    b.has_note = false;
    b.company(true, true);
    CHECK(b.pull(kRange));
    b.company(false, false);
    b.scene(true);
    CHECK(!b.gate.may_send("challenge_1", 5));
}

TEST(Sheet_OncePerVisit) {
    Bench b("visit", true);
    b.scene(true);
    CHECK(b.pull(kHere));
    b.now.off = false;  // he switches the mod on there
    b.frame();
    CHECK(!b.pull(kHere) && b.sheet);
    b.press(What::GoBack);
    CHECK(!b.pull(kHere) && b.press(What::GoAnyway));
    for (int i = 0; i < 3; i++) CHECK(b.pull(kHere) && !b.sheet);
    CHECK(!b.pull(kOther) && b.sheet);  // that one could still count
    b.press(What::GoBack);
    b.scene(true);  // the next visit
    CHECK(!b.pull(kHere) && b.sheet);
    // Back in his hub from a range that he has been told about, and there again.
    b.press(What::GoAnyway);
    b.scene(false);
    CHECK(!b.pull(kRange) && b.sheet);
}

TEST(Sheet_TheOtherRange) {
    Bench b("other", true);
    b.scene(true);
    b.company(true, false);
    b.company(false, false);
    CHECK(!b.rest.clean() && b.rest.next_is_clean());
    CHECK(b.pull(kOther) && !b.sheet);  // it is loaded for it, and counts
    b.scene(true);
    CHECK(b.pull(kHere) && b.gate.may_send("challenge_1", 5));
}

TEST(Sheet_TheBoxIsForAll) {
    Bench b("box");
    CHECK(!b.pull(kDaily) && !b.sheet->tick.on && b.sheet->tick.label == "Do not show this again");
    CHECK(b.press(What::Tick) && !b.has_note && b.sheet && b.sheet->tick.on);
    CHECK(panel::lay_out(*b.sheet).pieces.size() > 4 && b.press(What::Tick) && b.has_note && !b.sheet->tick.on);
    b.press(What::Tick);
    CHECK(b.press(What::GoBack) && b.did.empty());
    b.scene(true);
    b.guest = true;
    for (const Way& way : {kDaily, kRange, kHere, kOther}) CHECK(b.pull(way) && !b.sheet);
    b.gate.may_send("challenge_1", 5);
    b.frame();
    CHECK(b.said.empty());
    b.has_note = true;  // "Leaderboard note" in the options
    b.guest = false;
    b.frame();
    CHECK(b.said.empty() && !b.pull(kHere) && b.sheet);
}

/// His settings cannot be written: the box holds until the game ends, and he reads that once.
TEST(Sheet_TheBoxThatCannotBeKept) {
    Bench b("box-not-kept");
    b.can_be_kept = false;
    CHECK(!b.pull(kDaily) && b.press(What::Tick) && b.sheet->tick.on);
    CHECK_EQ(b.take(b.said), Texts{"Leaderboard: This cannot be saved. It counts until the game ends."});
    CHECK(b.press(What::Tick) && b.press(What::Tick) && b.said.empty());
    CHECK(b.press(What::GoBack) && b.pull(kDaily) && !b.sheet);
}

TEST(Sheet_ItCannotBeBuilt) {
    Bench b("not-built");
    b.can_show = false;
    CHECK(b.pull(kDaily) && b.take(b.said) == Texts{"Leaderboard: This will not count for the leaderboard."});
    b.scene(true);
    CHECK(!b.gate.may_send("facility_dailyrun_4741", 5));
    // While it lies there the page loses what it is made of.
    Bench c("lost");
    CHECK(!c.pull(kRange));
    c.can_show = false;
    c.frame();
    CHECK(!c.sheet);
    c.can_show = true;
    CHECK(!c.pull(kRange) && c.sheet);
}

TEST(Sheet_FollowsWhoComes) {
    Bench b("follows");
    CHECK(!b.pull(kRange));
    for (int i = 0; i < 5; i++) b.frame();
    CHECK_EQ(b.drawn, 1);  // nothing is touched as long as nothing changes
    b.company(true, false);
    CHECK(b.words().starts_with("Your game is open") && b.buttons() == "Go in anyway, Back");
    b.company(true, true);
    CHECK(b.words().starts_with("You are not alone"));
    b.company(false, false);
    CHECK(b.buttons() == "Go in without it, Go in anyway, Back");
    b.now.off = true;  // and he switches it off: it counts now, so the sheet goes, and the lever works
    b.frame();
    CHECK(!b.sheet && b.did.empty() && b.pull(kRange));
    // Five ways to close it, and nothing has happened after any.
    for (const char* way : {"back", "walks away", "the page goes", "the scene goes", "a guest"}) {
        Bench c("closes");
        CHECK(!c.pull(kRange) && c.sheet);
        const std::string how = way;
        if (how == "back") c.press(What::GoBack);
        else if (how == "walks away") c.near_it = false;
        else if (how == "the page goes") c.hide();
        else if (how == "the scene goes") c.scene(false);
        else c.guest = true;
        c.frame();
        CHECK_MSG(!c.sheet && c.did.empty(), "%s", way);
        c.near_it = true, c.guest = false;
        c.frame();
        CHECK_MSG(!c.pull(kRange) && c.sheet, "%s", way);
    }
    // The lever of another terminal: that one asks now.
    CHECK(b.press(What::GoBack) == false);
    b.now.off = false;
    b.frame();
    CHECK(!b.pull(kRange) && !b.pull(kDaily) && b.words().find("your run of today") != std::string::npos);
}

/// The day has begun anew, or the page still loads: the game would have no run for him.
TEST(Sheet_TheTerminalIsNotReadyAnyMore) {
    Bench b("not-ready");
    CHECK(!b.pull(kDaily));
    b.ready = false;
    CHECK(b.press(What::GoAnyway) && !b.sheet && b.take(b.did) == Texts{"again"});
    b.ready = true;
    CHECK(!b.pull(kDaily) && b.sheet);  // and he is asked again
    // It was his second run of today, and the last friend has gone while he read: it still says what is so, offers him no way by himself, and the lever is in.
    Bench c("not-ready-again", true);
    c.company(true, true);
    CHECK(!c.pull(kDayAgain) && c.sheet);
    c.company(false, false);
    c.ready = false;
    CHECK(c.words() == "You have played today's level: not sent, and no experience." && c.buttons() == "Go in anyway, Back");
    CHECK(c.press(What::GoAnyway) && !c.sheet && c.take(c.did) == Texts{"again"} && !c.book.has_day(kToday));
}

TEST(Sheet_ABookThatCannotBeRead) {
    Bench b("book", true);
    write_all(b.folder / "coop-install.cfg", "days=4000,what\n");
    b.book.open(b.folder / "coop-install.cfg");
    CHECK(!b.pull(kDaily) && b.words() == "The co-op mod cannot read its list of the days that you have played, so this is not sent." && b.buttons() == "Go in anyway, Back");
    check_fits(*b.sheet);
    CHECK(b.press(What::GoAnyway));
    b.scene(true);
    CHECK(!b.gate.may_send("facility_dailyrun_4741", 5));
    CHECK_EQ(in_one_line(b.core.note_for_results()), std::string("Not sent to the leaderboard. The co-op mod cannot read its list of the days that you have played."));
}

TEST(Words_AfterAChallenge) {
    struct Case {
        bool session, others;
        const char* why;
    };
    for (const Case& c : {Case{false, false, "The co-op mod was on."}, Case{true, false, "Your game was open to others."}, Case{true, true, "It was not played alone."}}) {
        Bench b("after");
        b.scene(true);
        if (c.session) b.company(true, c.others), b.company(false, false);
        CHECK(!b.gate.may_send("challenge_1", 5));
        b.gate.gains(0, 5);
        CHECK(!b.gate.may_send("totalxp", 105));  // nobody can see that board
        b.frame();
        CHECK_EQ(b.take(b.said), Texts{std::string("Not sent to the leaderboard: ") + c.why});
        b.gate.may_send("challenge_1", 7);
        b.frame();
        CHECK(b.said.empty());  // once in a visit
        b.scene(true);
        b.gate.may_send("challenge_1", 7);
        b.frame();
        CHECK_EQ(b.said.size(), size_t(1));
        CHECK(b.core.note_for_results().empty());
    }
}

TEST(Words_ForWhoIsTakenAlong) {
    Bench b("guest");
    b.company(true, true);
    b.guest = true;
    b.scene(false);
    CHECK(b.said.empty());
    b.black = true;  // he sees nothing yet
    b.scene(true);
    b.frame();
    CHECK(b.said.empty());
    b.black = false;
    b.frame(), b.frame();
    CHECK_EQ(b.take(b.said), Texts{"No leaderboard: What is played together is not sent."});
    b.scene(true);
    b.frame();
    CHECK_EQ(b.take(b.said).size(), size_t(1));  // the next one
    CHECK(b.pull(kHere) && !b.sheet);            // whatever is off on his headset: he is not asked, and not held up
    b.guest = false;                             // the host reads the sheet
    b.scene(true);
    b.frame();
    CHECK(b.said.empty());
}

TEST(Words_NothingIsAskedInEveryFrame) {
    Bench b("frames");
    for (const bool guest : {false, true}) {
        b.guest = guest;
        for (const bool note : {true, false}) {
            b.has_note = note;
            b.scene(true);
            b.gate.may_send("challenge_1", 5);
            b.frame();
            b.asked = 0;
            for (int i = 0; i < 100; i++) b.frame();
            CHECK_EQ(b.asked, 0);
        }
    }
}

TEST(Words_AtTheResultsAndInTheHub) {
    Bench b("results", true);
    b.scene(true);
    CHECK(b.gate.may_send("facility_dailyrun_4741", 5) && b.core.note_for_results().empty());
    b.now.off = false;
    b.frame();
    b.scene(true);
    CHECK(!b.gate.may_send("facility_dailyrun_4742", 5));
    CHECK_EQ(b.core.note_for_results(), std::string("Not sent to the leaderboard.\nThe co-op mod was on."));
    b.now.off = true;
    b.scene(true);
    CHECK(!b.gate.may_send("facility_dailyrun_4742", 5));  // the same day once more
    CHECK_EQ(b.core.note_for_results(), std::string("Not sent to the leaderboard.\nYou had played this level already."));
    b.frame();
    CHECK(b.said.empty());  // at the results the list says it

    using Is = DayIs;
    for (const Is is : {Is::Finished, Is::Unfinished, Is::Unplayed, Is::Missed}) CHECK(!b.core.words_for_day(4741, is) && !b.core.words_for_day(4000, is));
    CHECK(!b.core.words_for_day(4742, Is::Finished));  // it was sent before he played it with others
    for (const Is is : {Is::Unfinished, Is::Unplayed, Is::Missed}) CHECK(b.core.words_for_day(4742, is) && b.core.words_for_day(4742, is)->title == std::string("Played, not sent"));
    CHECK_EQ(b.core.words_for_day(4742, Is::Unplayed)->text, std::string("You can play it once more, but it is not sent."));
    b.book.end_day(4742), b.book.end_day(4000);
    CHECK_EQ(b.core.words_for_day(4742, Is::Unplayed)->text, std::string("You can play it once more, but it is not sent and brings no experience."));
    CHECK(!b.core.words_for_day(4000, Is::Unfinished));  // played elsewhere: what the game says is right
    // A book that nobody can read says no to every day, but nobody knows that he has played them.
    write_all(b.folder / "coop-install.cfg", "days=what\n");
    b.book.open(b.folder / "coop-install.cfg");
    CHECK(b.book.day_used(4000) && !b.core.words_for_day(4000, Is::Missed));
}

/// Whatever happens, in whatever order: who was let in without a word, or without the mod, and has done nothing to it since, gets his score sent;
/// and what he was told will not count is never sent.
TEST(Sheet_AndTheGateNeverSayTwoThings) {
    int counted = 0, told = 0;
    for (u32 seed = 1; seed <= 400; seed++) {
        std::mt19937 dice(seed);
        const auto chance = [&](double p) { return std::uniform_real_distribution<>(0, 1)(dice) < p; };
        Bench b("walk", chance(0.5));
        b.has_note = chance(0.8);
        i32 today = kToday;
        enum class Said { Nothing, Counts, DoesNot } said = Said::Nothing;  // of the scene that comes, or stands
        bool in_range = false, in_daily = false;
        for (int step = 0; step < 200; step++) {
            if (chance(0.05)) b.company(true, chance(0.5));
            else if (chance(0.1)) b.company(false, false);
            if (chance(0.05)) b.now.off = !b.now.off;
            if (chance(0.02)) today++;
            const Why before = b.rest.next_why();
            b.frame();
            if (said == Said::Counts && (b.now.session || (!b.rest.asleep() && before != Why::Nothing))) said = Said::Nothing;
            if (!b.on_his_way && chance(0.3)) {
                Way way = in_range ? (chance(0.5) ? kHere : kOther) : chance(0.5) ? kDaily : kRange;
                way.day = today;
                const bool here = !way.loads;
                bool in = b.pull(way);
                bool without = false;
                if (!in && b.sheet) {
                    check_fits(*b.sheet);
                    told++;
                    without = b.press(chance(0.5) ? What::GoWithout : What::GoAnyway) && b.rest.for_this_time();
                    in = b.on_his_way.has_value() || here;
                    if (b.sheet) b.press(What::GoBack), in = false;
                    if (in) said = without ? Said::Counts : Said::DoesNot;
                } else if (in && !here) {
                    said = b.rest.next_is_clean() && !(way.door == Door::Daily && b.book.day_used(today)) ? Said::Counts : Said::DoesNot;
                }
                in_daily = in && way.door == Door::Daily;
            }
            if (b.on_his_way && chance(0.5)) {
                const bool daily = b.on_his_way->door == Door::Daily;
                const i32 day = b.on_his_way->day;  // the next one can have begun meanwhile
                // A friend can come, or the switch be pressed, while the grinder has him: then the mod is awake in the next scene.
                const bool still = b.rest.next_is_clean();
                b.scene(true);
                in_range = !daily, in_daily = daily;
                if (said == Said::Counts && !still) said = Said::Nothing;
                const bool sent = b.gate.may_send(daily ? "facility_dailyrun_" + std::to_string(day) : "challenge_1", 5);
                counted += said == Said::Counts && sent;
                if (said == Said::Counts) CHECK_MSG(sent || (daily && b.book.has_day(day)), "seed %u, step %d", seed, step);
                if (said == Said::DoesNot) CHECK_MSG(!sent, "seed %u, step %d", seed, step);
                if (!sent) said = Said::DoesNot;
            } else if (in_range || in_daily) {
                if (chance(0.1)) b.scene(false), in_range = in_daily = false, said = Said::Nothing;
            }
        }
    }
    CHECK_MSG(counted > 200 && told > 1000, "%d sent, %d sheets", counted, told);
}
