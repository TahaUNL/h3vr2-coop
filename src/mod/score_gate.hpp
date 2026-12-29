// The one question that every score is asked on its way out of the game. The answer is no until somebody has proved the
// contrary: only what was done alone and asleep, from the first moment of the scene on, may go.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "mod/rest.hpp"
#include "mod/score_book.hpp"

namespace coop::mod {

class ScoreGate {
public:
    ScoreGate(const Rest& rest, ScoreBook& book) : rest_(rest), book_(book) {}

    /// The profile is about to gain experience. The total is sent from inside that.
    void gains(int profile, i64 total_before) { gain_ = {profile, total_before}; }
    /// `board`: as the game calls it: "challenge_7", "facility_dailyrun_4741", "totalxp". `played`: false when he has only been taken along to the results of a
    /// level in which he has not been. His run of that day is not used up by it.
    bool may_send(std::string_view board, i64 score, bool played = true);
    /// The same for a hook, where a callback that throws has said nothing and the score would go out: whatever goes wrong here,
    /// and while `board` reads the name, is a no.
    bool lets_out(const std::function<std::string()>& board, i64 score, bool played = true) noexcept;

    enum class Board : u8 { None, Challenge, Daily, Other };
    /// How it went with the last one that somebody can see: not that with the total.
    struct Answer {
        u32 number = 0;                       // counts since the game was started. 0: none yet
        Board board = Board::None;
        bool sent = false;
        bool day_used = false;                // all else is right, but this day was played before
        Rest::Why why = Rest::Why::Nothing;
    };
    const Answer& last() const { return last_; }

private:
    bool total(i64 score);

    const Rest& rest_;
    ScoreBook& book_;
    struct Gain {
        int profile;
        i64 before;
    };
    std::optional<Gain> gain_;
    Answer last_;
};

}  // namespace coop::mod
