// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/SceneDef.hpp"
#include "gen/Footlong/DailyRun_Results.hpp"
#include "gen/Footlong/FLSceneManager.hpp"
#include "gen/Footlong/FacilityDailyRunScreen.hpp"
#include "gen/Footlong/FacilityDailyRunStatus.hpp"
#include "gen/Footlong/FacilityScoreDisplay.hpp"
#include "gen/Footlong/FacilityScoreList.hpp"
#include "gen/Footlong/FacilityScoreboard.hpp"
#include "gen/Footlong/LeaderboardDisplay.hpp"
#include "gen/Footlong/LeaderboardDisplay_Scores.hpp"
#include "gen/Footlong/LeaderboardEntry.hpp"
#include "gen/Footlong/PlayerXPDisplay.hpp"
#include "gen/Unity.TextMeshPro/TMP_Text.hpp"
#include "gen/Unity.TextMeshPro/TextAlignmentOptions.hpp"
#include "gen/Unity.TextMeshPro/TextWrappingModes.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/RectTransform.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/fast.hpp"
#include "il2/il2.hpp"

#include "game/scores/glue/words.hpp"

#include "game/scene/scene.hpp"
#include "mod/module.hpp"

namespace coop::scores::glue {

namespace {

constexpr float kFont = 36;  // the names in that list are about as large

/// Asked of the game itself: "scene" can be off.
bool at_the_results() {
    ::game::SceneDef* scene = ::game::FLSceneManager::_currentScene();
    return il2::alive(scene) && scene::kind_of(il2::to_utf8(scene->RefId()._refId)) == scene::Kind::Scoreboard;
}

/// A text of ours that looks like this one. Where it lies and how large it is says whoever has asked for it.
::game::TMP_Text* like(::game::TMP_Text* one, ::game::Transform* in, const char* name) {
    ::game::GameObject* const copy = il2::instantiate(one->get_gameObject(), in);
    copy->set_name(name);
    auto* const text = il2::get_component<::game::TMP_Text>(copy);
    text->set_raycastTarget(false);
    text->set_enableAutoSizing(false);
    text->set_alignment(::game::TextAlignmentOptions::Center);
    text->set_textWrappingMode(::game::TextWrappingModes::Normal);
    return text;
}

}  // namespace

void Words::list_shown(::game::LeaderboardDisplay* list) {
    ::game::TMP_Text* note = list_.get() == list ? note_.live() : nullptr;
    std::string text;
    const bool empty = !list->myScores() || list->myScores()->size() == 0;
    if (at_the_results() && list->viewingScores() == ::game::LeaderboardDisplay_Scores::Mine && empty) text = core_.note_for_results();
    if (!note && text.empty()) return;
    if (!note) {
        // Of the title, and in the window through which the list is seen.
        ::game::Transform* const window = list->scoreList()->_highScoreItemContainer()->get_parent();
        note = like(list->titleText(), window, "Coop Not Sent");
        auto* rect = il2::get_component<::game::RectTransform>(note);
        rect->set_anchorMin({0, 0});
        rect->set_anchorMax({1, 1});
        rect->set_pivot({0.5f, 0.5f});
        rect->set_sizeDelta({0, 0});
        rect->set_anchoredPosition3D({0, 0, 0});
        note->set_fontSize(kFont);
        list_ = list;
        note_ = note;
    }
    if (!text.empty()) note->set_text(text);
    il2::fast::set_active(note->get_gameObject(), !text.empty());
}

void Words::no_experience(::game::FacilityScoreboard* results) {
    auto* const bar = il2::get_component<::game::RectTransform>(results->xpBar().get());
    ::game::TMP_Text* const text = like(results->scoreDisplay()->totalScore(), bar->get_parent(), "Coop No Experience");
    auto* const rect = il2::get_component<::game::RectTransform>(text);
    rect->set_anchorMin(bar->get_anchorMin());
    rect->set_anchorMax(bar->get_anchorMax());
    rect->set_pivot(bar->get_pivot());
    rect->set_sizeDelta(bar->get_sizeDelta());
    rect->set_anchoredPosition3D(bar->get_anchoredPosition3D());
    rect->set_localScale(bar->get_localScale());
    text->set_fontSize(kFont);  // the bar is smaller than what stands over it: so this is as large as the lines of the score
    text->set_text(kNoExperience);
    il2::fast::set_active(text->get_gameObject(), true);
}

void Words::day_shown(::game::FacilityDailyRunStatus* page, DayIs is) {
    ::game::FacilityDailyRunScreen* const screen = page->_screen();
    ::game::DailyRun_Results* const day = il2::alive(screen) ? screen->_viewingDayResults().get() : nullptr;
    // Today's page has the word of the makers' server that he has had his run, on another headset for example, or before he had this mod. Nobody else can tell us that, and
    // a guest is told by our book what the run of today brings him.
    if (day && screen->_viewingDayOffset() == 0 && (is == DayIs::Finished || is == DayIs::Unfinished)) mod::app::end_day(day->dayIndex());
    const DayWords* const words = day ? core_.words_for_day(day->dayIndex(), is) : nullptr;
    const bool changed = page_.get() == page;
    if (!words && !changed) return;
    ::game::TMP_Text* const texts[kTexts] = {page->unfinishedTitleText(), page->unfinishedDescText(), page->unplayedTitleText(), page->_unplayedDescText(), page->_missedTitleText()};
    if (!changed) {
        for (size_t i = 0; i < kTexts; i++) before_[i] = il2::to_utf8(texts[i]->get_text());
        page_ = page;
    }
    const auto write = [&](size_t i, bool ours, const char* text) { texts[i]->set_text(ours ? std::string(text) : before_[i]); };
    const DayWords none{"", ""};
    const DayWords& w = words ? *words : none;
    write(0, words && is == DayIs::Unfinished, w.title);
    write(1, words && is == DayIs::Unfinished, w.text);
    write(2, words && is == DayIs::Unplayed, w.title);
    write(3, words && is == DayIs::Unplayed, w.text);
    write(4, words && is == DayIs::Missed, w.title);
}

void Words::scene_leaving() {
    list_.reset();
    note_.reset();
    page_.reset();
}

}  // namespace coop::scores::glue
