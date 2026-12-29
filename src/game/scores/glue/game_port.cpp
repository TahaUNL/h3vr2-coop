// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/SceneDef.hpp"
#include "gen/Footlong/ChallengeDefinition.hpp"
#include "gen/Footlong/ChallengeHoloPanel.hpp"
#include "gen/Footlong/ChallengeSelectionPanel.hpp"
#include "gen/Footlong/Challenge_Manager.hpp"
#include "gen/Footlong/ChallengesHelper.hpp"
#include "gen/Footlong/FLSceneManager.hpp"
#include "gen/Footlong/FacilityPanel.hpp"
#include "gen/Footlong/FacilityPanelScreen.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/SandboxPanel.hpp"
#include "gen/Footlong/SandboxPanelSceneDefPage.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/fast.hpp"
#include "il2/il2.hpp"

#include "game/scores/glue/game_port.hpp"

#include "base/log.hpp"
#include "mod/mod.hpp"

namespace coop::scores::glue {

void GamePort::at_a_door() { mod_.at_a_door(); }
void GamePort::without_it() { mod_.without_it(); }
void GamePort::goes_in() { mod_.goes_in(); }
bool GamePort::note() const { return mod_.score_note(); }
bool GamePort::set_note(bool on) { return mod_.set_score_note(on); }
void GamePort::say(std::string_view title, std::string_view text) { mod::app::toast(std::string(title).c_str(), std::string(text).c_str()); }

bool GamePort::show(const Way& way, const panel::View& view) {
    const il2::Object* page = nullptr;
    if (way.door == Door::Daily && bunkers.live()) page = bunkers->_currentScreen();
    if (way.door == Door::Range && ranges.live()) page = ranges->_sandboxPanelSceneDefPage();
    if (way.door == Door::Challenge && challenges.live()) page = challenges;
    // What is thrown here would only end the hook, and he would go in without a word.
    bool lies_there = false;
    guard(feature_, "the sheet", [&] { lies_there = page && sheet_.show(page, view); });
    return lies_there;
}

/// The same function as his hand has called. A page that is not ready has no run for him, and the game would go on with none.
void GamePort::enter(const Way& way) {
    if (way.door == Door::Daily && bunkers.live() && il2::alive(bunkers->_currentScreen().get()) && bunkers->_currentScreen()->ReadyToGrind()) bunkers->GoToFacility();
    if (way.door == Door::Range && ranges.live()) ranges->GoToDestination();
    if (way.door == Door::Challenge && challenges.live()) challenges->StartChallenge();
}

/// What Challenge_Manager.StartChallenge does before it loads another range: what he has on him is kept for afterwards, for a course with
/// guns of his own also for its beginning, and the new scene is told what begins in it.
void GamePort::load(const Way&) {
    constexpr float kAtTheLobby = 20;
    ::game::ChallengeSelectionPanel* const panel = challenges.live();
    ::game::ChallengeDefinition* const challenge = panel ? panel->_challenge().get() : nullptr;
    ::game::ChallengesHelper* const helper = ::game::ChallengesHelper::I();
    ::game::Player* const player = ::game::Player::_instance();
    if (!il2::alive(challenge) || !il2::alive(helper) || !il2::alive(player)) return;
    const bool own_guns = challenge->isIpsec() && panel->ipsecMode() == 0;
    ::game::Challenge_Manager* const manager = panel->Panel()->Manager_backing();
    const Vec3 lobby = il2::fast::position(manager->playerStartPoint()), head = il2::fast::position(player->_transHead());
    if (distance(lobby, head) < kAtTheLobby) {
        if (!helper->savedPlayerState()) helper->savedPlayerState() = player->SaveState(false);
        if (own_guns && !COOP_MUT("his_guns_stay_behind")) helper->openCarryPlayerState() = player->SaveState(false);
    }
    helper->challengeToRun() = challenge;
    helper->ipsecMode() = challenge->isIpsec() ? panel->ipsecMode() : -1;
    walks_.reset();
    if (challenge->isIpsec()) walks_ = helper;
    ::game::FLSceneManager::SceneTransitionAsync(challenge->sceneDef(), true, false);
}

/// ChallengeScene.delayedChallengeStart makes the walk of its player and forgets to start it: he would stay in the lobby, 140 m from his course. Alone and
/// without the mod he meets that only when he has chosen it in the other range. One of the range in which he stands takes him to its start room at once,
/// and here it was the sheet that has loaded this range anew.
void GamePort::walk() {
    ::game::ChallengesHelper* const helper = walks_.live();
    if (!helper || helper->challengeToRun().get()) return;  // the game takes it away in the moment in which the course is set up
    walks_.reset();
    if (COOP_MUT("he_stays_in_the_lobby")) return;
    for (::game::Challenge_Manager* m : *il2::find_objects<::game::Challenge_Manager>())
        if (il2::alive(m)) m->StartCoroutine(m->TeleportPlayerToChallengeStart());
}

void GamePort::scene_leaving() {
    sheet_.hide();
    bunkers.reset();
    ranges.reset();
    challenges.reset();
}

}  // namespace coop::scores::glue
