// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/FacilityScore.hpp"
#include "gen/Footlong/FacilityScoreDef.hpp"
#include "gen/Footlong/FacilityScoreDisplay.hpp"
#include "gen/Unity.TextMeshPro/TMP_Text.hpp"
#include "gen/UnityEngine.CoreModule/RectTransform.hpp"
#include "gen/UnityEngine.UI/LayoutRebuilder.hpp"
#include "il2/il2.hpp"

#include "game/run/glue/score.hpp"

#include <algorithm>
#include <utility>

#include "base/mutation.hpp"
#include "game/run/deaths.hpp"

namespace coop::run::glue {

using ::game::FacilityScore;

void Score::finished(FacilityScore* score, const Bill& bill) {
    if (score == nullptr || bill.deaths <= 0) return;
    forget(score);
    if (levels_.size() == kMost) levels_.erase(levels_.begin());
    levels_.push_back({score, bill});
}

void Score::forget(FacilityScore* score) {
    std::erase_if(levels_, [&](const Level& l) { return l.score.get() == score; });
}

Bill Score::bill(FacilityScore* score) const {
    for (const Level& level : levels_)
        if (level.score.get() == score) return COOP_MUT("old_deaths_are_on_the_board") ? Bill{0, level.bill.deaths} : level.bill;
    return {};
}

int Score::more(FacilityScore* score) const {
    const Bill all = bill(score);
    if (all.deaths == 0) return 0;  // the game's own price, if it has taken one
    return all.price() - (score->died() && !COOP_MUT("the_last_one_is_paid_twice") ? 1 : 0);
}

i32 Score::price(FacilityScore* score) {
    ::game::FacilityScoreDef* def = score->get_ScoreDefAsset();
    return il2::alive(def) ? def->DiedValue() : 0;  // below zero
}

void Score::correct(FacilityScore* score, i32& total) const {
    const int times = more(score);
    ::game::FacilityScoreDef* def = times != 0 ? score->get_ScoreDefAsset() : nullptr;
    if (!il2::alive(def) || def->DiedValue() == 0) return;
    if (times > 0 || COOP_MUT("gives_back_more_than_it_took")) {
        total = std::max(total + times * def->DiedValue(), 0);
        return;
    }
    // The game stops at zero, so its price cannot simply be added again: he can have had less than that. It adds up once more, and takes none. (That comes through here too, and goes out above.)
    struct Free {
        i32& value;
        const i32 was = std::exchange(value, 0);
        ~Free() { value = was; }
    } free{def->DiedValue()};
    total = score->GetTotalScore();
}

void Score::write(::game::FacilityScoreDisplay* display, FacilityScore* score) const {
    if (more(score) == 0) return;
    ::game::TMP_Text *names = display->nameColumn(), *values = display->valueColumn(), *points = display->scoreColumn();
    // Of a lost run the game's last line is its own price for one death. Ours takes the place of that: how often he has died, and what all of it has cost.
    const auto before = [&](::game::TMP_Text* column) {
        std::string text = il2::to_utf8(column->get_text());
        if (score->died() && !COOP_MUT("the_board_knows_two_prices")) text.erase(std::min(text.rfind('\n'), text.size()));
        return il2::new_string(text);
    };
    il2::String *name = before(names), *value = before(values), *point = before(points);
    // One line for all of them: the board has room for one more than the game writes, and not for four.
    const Bill all = bill(score);
    if (all.often() > 0) display->AddScoreItemInt(all.often() == 1 ? "Death" : "Deaths", all.often(), {}, all.price() * price(score), true, name, value, point);
    names->set_text(name);
    values->set_text(value);
    points->set_text(point);
    // The columns lie in each other, so the game does it twice as well.
    for (int i = 0; i < 2; i++) ::game::LayoutRebuilder::ForceRebuildLayoutImmediate(display->layoutRoot());
}

}  // namespace coop::run::glue
