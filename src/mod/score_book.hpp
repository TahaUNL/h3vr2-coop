// What the leaderboards need to know beyond the scene that stands, and beyond the end of the game: the days whose level
// was played together or with the mod awake, those whose score has gone out, those that bring him no experience any more, and for each profile the total of
// its experience as long as all of it is known to be clean. It stands in coop-install.cfg, in the folder of the app itself.
//
// Nobody else knows the days: for a guest nothing is told to the server of the game's makers. A book that cannot be read
// as a whole says no to everything.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "mod/settings.hpp"

namespace coop::mod {

class ScoreBook {
public:
    static constexpr int kProfiles = 3;
    static constexpr size_t kDays = 30;  // the newest

    void open(const std::string& path);
    bool readable() const { return readable_; }

    /// This day's level is played now, and not for the leaderboard.
    void use_day(i32 day);
    /// Also when nobody can say.
    bool day_used(i32 day) const { return !readable_ || has_day(day); }
    /// It stands in the book.
    bool has_day(i32 day) const;
    /// The score of this day's level goes out.
    void day_sent(i32 day);
    bool has_sent(i32 day) const;

    /// He has begun a run of this day himself, alone or as the host, and stands in its level. The makers' server takes that for his run of the day, however it ends.
    void begins_day(i32 day);
    /// He has had the experience of this day, or their server says that he has had his run of it: no further one brings him any.
    void end_day(i32 day);
    bool day_ended(i32 day) const;
    /// Does a run of this day bring him its experience? Whoever begins it himself has the word of the server for that. In the run of somebody else it is his first one
    /// only when he has begun none himself.
    bool pays(i32 day, bool of_another) const;
    /// Nothing of this day has been his yet.
    bool untouched(i32 day) const { return !has_day(day) && pays(day, true); }

    /// Nothing: not all of it is clean, or nobody knows.
    std::optional<i64> total(int profile) const;
    void set_total(int profile, std::optional<i64> total);

private:
    bool has_begun(i32 day) const;
    void note(std::vector<i32>& days, i32 day);
    void write();

    Settings file_;
    bool readable_ = false;
    bool damaged_ = false;  // it can be read, and something in it is no number: the next change writes it anew
    std::vector<i32> days_, sent_, begun_, ended_;  // the oldest first
    std::optional<i64> totals_[kProfiles];
};

}  // namespace coop::mod
