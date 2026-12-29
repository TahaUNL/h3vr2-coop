#include "game/led/lead.hpp"

#include <algorithm>

#include "base/mutation.hpp"

namespace coop::led {

// ---- what he says

void Lead::hears(double time, const Wish& w, double now) {
    if (time < newest_ && now - heard_ < 1) return;  // else his clock has begun anew
    // He begins once more: nothing between where it was then and where he has it now was ever wanted.
    const bool anew = !w.over && (last_word_ < 1e300 || now - heard_ > kSilent) && !COOP_MUT("he_goes_on_from_long_ago");
    if (time < newest_ || anew) track_.clear();
    newest_ = time, heard_ = now;
    last_word_ = w.over ? std::min(last_word_, time) : 1e300;
    if (w.over) return;  // it says when, and nothing else
    if (w.powers) powers_ = *w.powers;
    track_.push(time, w, w.leaps);
}

void Lead::changes_hands(double now) {
    track_.clear();
    powers_ = {};
    newest_ = -1e300, last_word_ = 1e300, shown_ = -1e300;
    heard_ = now;
    pulls_ = over_ = false;
    thinks_since_ = -1;
    if (leads_) law.begins(), began_ = -1e300, began_here_ = now;
}

void Lead::stood_still(double until) { missed_ = {shown_, until}; }

void Lead::frame(const rep::Playback& his, double now) {
    shown_ = his.time;
    // (It can be all that is heard of him: the host's headset was off while he has drawn it out of somebody and gone away.)
    over_ = his.time >= last_word_ && (!track_.empty() || !COOP_MUT("a_last_word_alone_says_nothing"));
    pulls_ = !track_.empty() && his.time > 0 && !over_ && (now - heard_ <= kSilent || COOP_MUT("the_absent_pull_on")) && (his.time >= missed_.to || COOP_MUT("her_absence_is_played_back"));
    if (pulls_) wish_ = track_.at(his);
}

// ---- the copy

void Lead::begins(double now) {
    leads_ = true;
    began_ = shown_, began_here_ = now;
    law.begins();
    touched_.clear(), spared_.clear();
    in_ = rep::kNoEntity;
    last_touch_ = last_in_ = -1e9;
}

void Lead::ends(double now) {
    if (!leads_) return;
    leads_ = false;
    ended_ = shown_, ended_here_ = now;
    in_ = rep::kNoEntity;
}

void Lead::touches(rep::EntityId who, double now) {
    if (who == rep::kNoEntity) return;
    last_touch_ = now;
    if (std::ranges::find(touched_, who) == touched_.end()) touched_.push_back(who);
}

bool Lead::touched(rep::EntityId who) { return std::erase(touched_, who) > 0; }

void Lead::is_in(rep::EntityId who, double now) {
    in_ = who;
    if (who != rep::kNoEntity) last_in_ = last_touch_ = now;
    const bool thinks = pulls_ && wish_.in;
    if (!thinks) thinks_since_ = -1;
    else if (thinks_since_ < 0) thinks_since_ = now;
}

bool Lead::is_out(double now) {
    if (!leads_ || in_ != rep::kNoEntity || thinks_since_ < 0 || now - std::max({thinks_since_, last_in_, began_here_, told_}) < kOut) return false;
    told_ = now;
    return true;
}

bool Lead::passes(rep::EntityId who, double now) const {
    return std::ranges::any_of(spared_, [&](const Spared& s) { return s.who == who && now < s.until; });
}

void Lead::spare(rep::EntityId who, double now) {
    std::erase_if(spared_, [&](const Spared& s) { return s.who == who || now >= s.until; });
    spared_.push_back({who, now + kSpared});
}

/// What he tells comes at once, and what his hand wants a little later, for that is played back evenly. So a stroke waits for its moment.
Stroke Lead::stroke(rep::EntityId whom, double said, double waited, double now) {
    if (said > missed_.from && said < missed_.to && !COOP_MUT("nobody_has_done_it")) return Stroke::Counts;
    if (passes(whom, now)) return spare(whom, now), Stroke::Counts;
    if (shown_ < said && waited < kPatience && !COOP_MUT("strokes_come_too_early")) return Stroke::Later;
    const bool led = leads_ ? said >= began_ : said >= began_ && said - ended_ <= kStays;
    if (!led || COOP_MUT("the_stroke_counts_twice")) return Stroke::Counts;
    if (!leads_ || law.has_met(whom) || law.another_way(whom) <= kAnotherWay || COOP_MUT("who_is_passed_feels_nothing")) return Stroke::Nothing;
    if (waited < kWaits) return Stroke::Later;
    if (!COOP_MUT("who_is_struck_twice")) spare(whom, now);
    return Stroke::Counts;
}

}  // namespace coop::led
