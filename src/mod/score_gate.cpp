#include "mod/score_gate.hpp"

#include <charconv>
#include <exception>

#include "base/log.hpp"
#include "base/mutation.hpp"

namespace coop::mod {

namespace {

constexpr std::string_view kDaily = "facility_dailyrun_", kChallenge = "challenge_", kTotal = "totalxp";

const char* name(Rest::Why why) {
    switch (why) {
        case Rest::Why::Nothing: return "alone and asleep";
        case Rest::Why::Mod: return "the mod was awake";
        case Rest::Why::Open: return "the game was open to others";
        case Rest::Why::Lost: return "a lost host was looked for";
        case Rest::Why::Others: return "not alone";
    }
    return "?";
}

}  // namespace

/// The game sends the whole sum, and has no number for what of it was earned how. So it goes only as long as everything
/// before it was clean too: the book knows the last total of which that is true. In every other case the number goes out of
/// the book, and no later one can fit by chance.
bool ScoreGate::total(i64 score) {
    if (!gain_) return false;
    const auto [profile, before] = *gain_;
    gain_.reset();
    const bool known = book_.readable() && (before == 0 || book_.total(profile) == before || COOP_MUT("an_old_total_is_clean"));
    const bool goes = rest_.clean() && known;
    book_.set_total(profile, goes ? std::optional(score) : std::nullopt);
    return goes;
}

bool ScoreGate::lets_out(const std::function<std::string()>& board, i64 score, bool played) noexcept {
    try {
        return may_send(board(), score, played);
    } catch (const std::exception& e) {
        COOP_ERROR("scores: not sent, because nobody can say what it is: %s", e.what());
    } catch (...) {
        COOP_ERROR("scores: not sent, because nobody can say what it is");
    }
    return COOP_MUT("the_gate_opens_when_it_fails");
}

bool ScoreGate::may_send(std::string_view board, i64 score, bool played) {
    if (board == kTotal) {
        const bool goes = total(score);
        COOP_INFO("scores: the total of the experience %s", goes ? "goes out" : "is not sent");
        return goes;
    }
    last_ = {.number = last_.number + 1, .board = Board::Other, .sent = rest_.clean(), .why = rest_.why()};
    if (board.starts_with(kChallenge)) last_.board = Board::Challenge;
    if (board.starts_with(kDaily)) {
        last_.board = Board::Daily;
        const std::string_view number = board.substr(kDaily.size());
        i32 day = 0;
        const auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), day);
        const bool read = error == std::errc() && end == number.data() + number.size();
        last_.day_used = last_.sent && (!read || book_.day_used(day));
        last_.sent &= !last_.day_used;
        if (last_.sent) book_.day_sent(day);
        else if (read && (played || COOP_MUT("its_results_use_it_up"))) book_.use_day(day);
    }
    COOP_INFO("scores: %.*s %s: %s", int(board.size()), board.data(), last_.sent ? "goes out" : "is not sent",
              last_.day_used ? "this day was played already" : name(last_.why));
    return last_.sent;
}

}  // namespace coop::mod
