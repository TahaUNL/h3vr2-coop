#include "mod/score_book.hpp"

#include <algorithm>
#include <charconv>

#include "base/log.hpp"
#include "base/mutation.hpp"

namespace coop::mod {

namespace {

constexpr const char *kDaysKey = "days", *kSentKey = "sent", *kBegunKey = "begun", *kEndedKey = "ended";
constexpr const char* kTotalKeys[ScoreBook::kProfiles] = {"xp0", "xp1", "xp2"};

template <class T>
bool whole_number(const std::string& text, T& out) {
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), out);
    return error == std::errc() && end == text.data() + text.size();
}

bool known(int profile) { return profile >= 0 && profile < ScoreBook::kProfiles; }
bool stands_in(const std::vector<i32>& days, i32 day) { return std::find(days.begin(), days.end(), day) != days.end(); }

}  // namespace

void ScoreBook::open(const std::string& path) {
    *this = {};
    file_.load(path);
    for (auto [key, days] : {std::pair{kDaysKey, &days_}, {kSentKey, &sent_}, {kBegunKey, &begun_}, {kEndedKey, &ended_}})
        for (const std::string& entry : file_.list(key)) {
            i32 day = 0;
            if (whole_number(entry, day)) days->push_back(day);
            else damaged_ = true;
        }
    for (int i = 0; i < kProfiles; i++) {
        const std::string text = file_.text(kTotalKeys[i]);
        i64 total = 0;
        if (text.empty()) continue;
        if (whole_number(text, total) && total >= 0) totals_[i] = total;
        else damaged_ = true;
    }
    readable_ = (file_.readable() && !damaged_) || COOP_MUT("a_damaged_book_is_empty");
    if (!readable_) COOP_WARN("scores: the book cannot be read: until the next start no daily run and no total is sent");
}

void ScoreBook::write() {
    const auto text = [](const std::vector<i32>& days) {
        std::string all;
        for (const i32 day : days) all += (all.empty() ? "" : ",") + std::to_string(day);
        return all;
    };
    bool kept = true;
    // Each of them writes the whole file, and he has just come out of his tube: only what has changed.
    const auto put = [&](const char* key, const std::string& value) {
        if (value != file_.text(key)) kept = file_.set(key, value) && kept;
    };
    put(kDaysKey, text(days_));
    put(kSentKey, text(sent_));
    put(kBegunKey, text(begun_));
    put(kEndedKey, text(ended_));
    for (int i = 0; i < kProfiles; i++) put(kTotalKeys[i], totals_[i] ? std::to_string(*totals_[i]) : std::string());
    if (!kept) COOP_WARN("scores: the book cannot be written: what is new in it counts until the game ends");
    damaged_ = false;
}

void ScoreBook::note(std::vector<i32>& days, i32 day) {
    if (stands_in(days, day)) return;
    days.push_back(day);
    if (days.size() > kDays) days.erase(days.begin());
    write();
}

void ScoreBook::use_day(i32 day) {
    if (has_day(day) || COOP_MUT("the_day_is_forgotten")) return;
    note(days_, day);
    COOP_INFO("scores: day %d is played, and not for the leaderboard", day);
}

void ScoreBook::day_sent(i32 day) { note(sent_, day); }
void ScoreBook::begins_day(i32 day) { note(begun_, day); }

void ScoreBook::end_day(i32 day) {
    if (day_ended(day)) return;
    note(ended_, day);
    COOP_INFO("scores: no further run of day %d brings experience", day);
}

bool ScoreBook::pays(i32 day, bool of_another) const {
    if (day_ended(day) || (has_day(day) && COOP_MUT("broken_off_is_had"))) return false;
    return !(has_begun(day) || has_sent(day)) || (!of_another && !COOP_MUT("the_book_knows_better_than_the_server"));
}

bool ScoreBook::has_day(i32 day) const { return stands_in(days_, day); }
bool ScoreBook::has_sent(i32 day) const { return stands_in(sent_, day); }
bool ScoreBook::has_begun(i32 day) const { return stands_in(begun_, day); }
bool ScoreBook::day_ended(i32 day) const { return stands_in(ended_, day); }

std::optional<i64> ScoreBook::total(int profile) const { return readable_ && known(profile) ? totals_[profile] : std::nullopt; }

void ScoreBook::set_total(int profile, std::optional<i64> total) {
    if (!known(profile) || (totals_[profile] == total && !damaged_)) return;
    totals_[profile] = total;
    write();
}

}  // namespace coop::mod
