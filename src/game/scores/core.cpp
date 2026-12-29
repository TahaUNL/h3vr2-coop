#include "game/scores/core.hpp"

#include <algorithm>
#include <utility>

#include "base/log.hpp"
#include "base/mutation.hpp"

namespace coop::scores {

using Why = mod::Rest::Why;
using What = panel::Command::What;

namespace {
constexpr const char* kNotSent = "Not sent to the leaderboard";
constexpr const char* kDoors[] = {"daily run", "range", "challenge"};
bool for_the_day(Reason reason) { return reason == Reason::DayPlayed || reason == Reason::DayBegun || reason == Reason::DayUnknown; }
}  // namespace

Reason Core::reason_for(const Way& way) const {
    const mod::Rest& rest = known_.rest;
    if (way.again && !COOP_MUT("it_is_his_first_run_of_today")) return Reason::DayPlayed;
    if (way.door == Door::Daily && (known_.book.day_used(way.day) || known_.book.day_ended(way.day)))
        return !known_.book.readable() ? Reason::DayUnknown : known_.book.pays(way.day, false) && !COOP_MUT("begun_is_as_good_as_had") ? Reason::DayBegun : Reason::DayPlayed;
    if (!way.loads && rest.clean()) return Reason::None;
    const Why next = rest.next_why();
    if (next == Why::Others) return Reason::Others;
    if (next == Why::Lost) return Reason::Lost;
    if (next == Why::Open) return Reason::Open;
    if (way.loads || COOP_MUT("the_other_range_is_this_one")) return next == Why::Nothing ? Reason::None : Reason::Mod;
    switch (rest.why()) {
        case Why::Others: return Reason::WasOthers;
        case Why::Lost: return Reason::WasLost;
        case Why::Open: return Reason::WasOpen;
        default: return Reason::WasMod;
    }
}

panel::View Core::view_for(const Way& way, Reason reason) const {
    const bool day = for_the_day(reason);
    return draw({.door = way.door,
                 .reason = reason,
                 .counts_without = known_.rest.clean_without_it() && (!day || COOP_MUT("without_it_on_a_day_that_was_played")),
                 .with_others = known_.rest.next_why() == Why::Others,
                 .ticked = !port_.note()});
}

/// What he was told holds, also when the last friend goes while the grinder has him. Said when there was nothing to say as well: then the
/// last door, from which he has not got away, does not count any more.
void Core::let_in(const Way& way, Reason reason) {
    if (!way.loads) return;
    port_.goes_in();
    COOP_INFO("scores: he goes in, %s: %s", kDoors[int(way.door)], reason == Reason::None ? "and it counts" : "and it does not count");
}

bool Core::at_door(const Way& way) {
    // The page can have another day by now than the one of which he has read that he has had it, or that he has not. Then he has said yes to something else.
    const bool another = passes_ && way.day != passes_->day && for_the_day(reason_for(way)) != for_the_day(reason_for(*passes_)) && !COOP_MUT("a_yes_for_any_day");
    if (passes_ && !another) {
        let_in(way, reason_for(way));
        return true;
    }
    if (asks_ && asks_->door == way.door) return false;  // a second pull while he reads
    if (asks_) close();
    port_.at_a_door();
    told_next_ &= COOP_MUT("told_at_another_door");
    const Reason reason = reason_for(way);
    const bool knows = !way.loads && told_ && !COOP_MUT("he_reads_it_at_every_start");
    if (another && reason == Reason::None) return false;  // it counts now. He pulls once more, if he still wants to
    // A guest is here only when the feature is off that leaves this to the host. The host has read the sheet.
    if ((reason == Reason::None && !COOP_MUT("the_sheet_comes_always")) || !port_.note() || knows || guest_) {
        let_in(way, reason);
        return true;
    }
    if (!COOP_MUT("a_press_waits_for_the_next_sheet")) pressed_ = What::None;
    if (!port_.show(way, view_for(way, reason))) {
        port_.say("Leaderboard", "This will not count for the leaderboard.");
        COOP_WARN("scores: the sheet cannot be shown here");
        if (!COOP_MUT("held_up_without_a_sheet")) let_in(way, reason);
        return !COOP_MUT("held_up_without_a_sheet");
    }
    asks_ = way;
    COOP_INFO("scores: he reads that it will not count (%s, reason %d)", kDoors[int(way.door)], int(reason));
    return false;
}

void Core::press(const panel::Command& c) {
    if (!asks_) return;
    if (c.what != What::Tick) {
        pressed_ = c.what;
    } else if (!port_.set_note(!port_.note()) && !std::exchange(read_not_kept_, true) && !COOP_MUT("the_box_comes_back_without_a_word")) {
        port_.say("Leaderboard", "This cannot be saved. It counts until the game ends.");
    }
}

void Core::close() {
    asks_.reset();
    port_.hide();
}

void Core::pass(const Way& way) {
    struct Open {
        std::optional<Way>& it;
        ~Open() {
            if (!COOP_MUT("the_door_stays_open")) it.reset();
        }
    } open{passes_ = way};
    port_.enter(way);
}

void Core::obey(What what) {
    const Way way = *asks_;
    const panel::View now = view_for(way, reason_for(way));
    const bool offered = std::any_of(now.buttons.begin(), now.buttons.end(), [&](const panel::Button& b) { return b.command.what == what; });
    if (!offered) return;  // a friend has come in this moment
    close();
    if (what == What::GoWithout) {
        port_.without_it();
        if (way.door != Door::Challenge) return pass(way);
        if (!COOP_MUT("an_old_no_holds_for_ever")) port_.goes_in();
        port_.load(way);
    } else if (what == What::GoAnyway) {
        (way.loads ? told_next_ : told_) = true;
        pass(way);
    }
}

void Core::update(const Now& now) {
    guest_ = now.guest;
    if (asks_) {
        const What pressed = std::exchange(pressed_, What::None);
        if (!now.sheet_stands || now.guest) {
            close();
        } else if (pressed != What::None) {
            obey(pressed);
        } else if (const Reason reason = reason_for(*asks_); reason == Reason::None) {
            close();  // the last friend has gone, for example: now it counts, and the lever works
        } else if (!COOP_MUT("the_sheet_stays_as_it_was") && !port_.show(*asks_, view_for(*asks_, reason))) {
            close();
        }
    }
    tell(now);
}

void Core::tell(const Now& now) {
    const mod::ScoreGate::Answer& last = known_.gate.last();
    const bool new_one = last.number != answers_;
    answers_ = last.number;
    // Asked only when there is something to say: this runs in every frame of everybody.
    const auto say = [&](const char* title, const char* text) {
        if (port_.note() || COOP_MUT("the_box_is_for_the_sheet_alone")) port_.say(title, text);
    };
    if (new_one && last.board == mod::ScoreGate::Board::Challenge && !last.sent && !std::exchange(read_not_sent_, true)) say(kNotSent, why_not_sent(last, known_.book.readable()));
    if (now.guest && now.in_a_range && !std::exchange(read_together_, true)) say("No leaderboard", "What is played together is not sent.");
}

void Core::scene_leaving() {
    asks_.reset();
    port_.hide();
    pressed_ = What::None;
    told_ = std::exchange(told_next_, false);
    read_together_ = read_not_sent_ = false;
}

std::string Core::note_for_results() const {
    const mod::ScoreGate::Answer& last = known_.gate.last();
    if (last.board != mod::ScoreGate::Board::Daily || last.sent) return {};
    return std::string(kNotSent) + ".\n" + why_not_sent(last, known_.book.readable());
}

}  // namespace coop::scores
