#include "game/scores/sheet.hpp"

#include "base/mutation.hpp"
#include "game/panel/text.hpp"

namespace coop::scores {

using panel::Button;
using What = panel::Command::What;

namespace {

const char* words(Reason reason) {
    switch (reason) {
        case Reason::None: break;
        case Reason::DayPlayed: return "You have played today's level: not sent, and no experience.";
        case Reason::DayBegun: return "You have been in today's level already, so this is not sent.";
        case Reason::DayUnknown: return "The co-op mod cannot read its list of the days that you have played, so this is not sent.";
        case Reason::Others: return "You are not alone. Only what you do alone and without the co-op mod is sent.";
        case Reason::Lost: return "The co-op mod is looking for your host. Only what you do alone and without it is sent.";
        case Reason::Open: return "Your game is open to others. Only what you do alone and without the co-op mod is sent.";
        case Reason::Mod: return "The co-op mod is on. Only what you do alone and without it is sent.";
        // What he has on him he keeps.
        case Reason::WasOthers: return "You have not been alone in this range. Load it again without the co-op mod and it counts, but what lies here is gone.";
        case Reason::WasLost: return "The co-op mod has looked for your host here. Load the range again without it and it counts, but what lies here is gone.";
        case Reason::WasOpen: return "Your game was open in this range. Load it again without the co-op mod and it counts, but what lies here is gone.";
        case Reason::WasMod: return "The co-op mod was on in this range. Load it again without it and it counts, but what lies here is gone.";
    }
    return "";
}

/// Everybody who goes along has an attempt of his own, which is used up by it: also when the host has had his. Who of them has had it nobody here knows, so nothing is
/// said about them as if it were known.
const char* whose_run(const Sheet& s) {
    const bool had = s.reason == Reason::DayPlayed || s.reason == Reason::DayBegun;
    if (s.door != Door::Daily || (had && COOP_MUT("nobody_else_has_an_attempt"))) return "";
    if (had) return s.with_others ? "It is today's run for whoever has not played it." : "";
    return s.reason == Reason::DayUnknown ? "" : "It is still your run of today.";
}

}  // namespace

panel::View draw(const Sheet& s) {
    const std::string whose = panel::wrap(whose_run(s), panel::kRoom, panel::kSmallFont, 2);
    panel::View v;
    v.open = true;
    v.title = panel::wrap("This will not count for the leaderboard", panel::kRoom, panel::kTitleFont, 2);
    v.info = panel::wrap(words(s.reason), panel::kRoom, panel::kSmallFont, panel::kMostInfoLines - panel::lines_of(whose));
    if (!whose.empty()) v.info += "\n" + whose;
    const bool moves = COOP_MUT("the_buttons_close_up");
    v.info_lines = moves ? 0 : panel::kMostInfoLines;
    const bool in_the_range = s.door == Door::Challenge;
    if (s.counts_without) v.buttons.push_back({in_the_range ? "Load without it" : "Go in without it", {What::GoWithout, 0, {}}});
    else if (!moves) v.buttons.push_back({});
    v.buttons.push_back({in_the_range ? "Start anyway" : "Go in anyway", {What::GoAnyway, 0, {}}});
    v.buttons.push_back({"Back", {What::GoBack, 0, {}}});
    v.tick = {"Do not show this again", s.ticked, {What::Tick, 0, {}}};
    return v;
}

const char* why_not_sent(const mod::ScoreGate::Answer& a, bool book_readable) {
    using Why = mod::Rest::Why;
    switch (a.why) {
        case Why::Mod: return "The co-op mod was on.";
        case Why::Open: return "Your game was open to others.";
        case Why::Lost: return "The co-op mod was looking for your host.";
        case Why::Others: return "It was not played alone.";
        case Why::Nothing: break;
    }
    return a.day_used && !book_readable ? "The co-op mod cannot read its list of the days that you have played." : "You had played this level already.";
}

const DayWords* words_for(DayIs is, bool in_our_book, bool pays) {
    static constexpr DayWords played{"Played, not sent", "You have played this day's level together or with the co-op mod."};
    static constexpr DayWords again{"Played, not sent", "You can play it once more, but it is not sent and brings no experience."};
    static constexpr DayWords begun{"Played, not sent", "You can play it once more, but it is not sent."};
    if (!in_our_book || is == DayIs::Finished || COOP_MUT("the_page_of_the_day_knows_nothing")) return nullptr;
    return is != DayIs::Unplayed ? &played : pays ? &begun : &again;
}

}  // namespace coop::scores
