// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/Facility.hpp"
#include "gen/Footlong/FacilityScore.hpp"
#include "gen/Footlong/FacilityScoreDef.hpp"
#include "gen/Footlong/FacilityScoreTracker.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Unity.TextMeshPro/TMP_FontAsset.hpp"
#include "gen/Unity.TextMeshPro/TMP_Text.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/RectTransform.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.UI/Image.hpp"
#include "il2/il2.hpp"

#include "game/scene/glue/words.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "base/letters.hpp"
#include "base/mutation.hpp"
#include "game/bodies/bodies.hpp"
#include "game/letters/letters.hpp"
#include "game/scene/glue/watch.hpp"
#include "mod/module.hpp"
#include "mod/session.hpp"

namespace coop::scene::glue {

namespace {

/// Ready to stand in a line.
std::string name_of(rep::PeerId peer) {
    const net::Peer* p = mod::session::player(peer);
    return p ? letters::alone(p->called()) : "Somebody";
}

std::vector<std::string> who_is_up() {
    std::vector<std::string> names;
    for (const bodies::RemotePlayer& other : bodies::others()) {
        if (other.silent || (other.life != bodies::Life::Alive && other.life != bodies::Life::Arriving)) continue;
        names.push_back(name_of(other.peer));
    }
    return names;
}

/// What the game's own score takes for one. 0: this is no level.
i32 price_of_a_death() {
    ::game::Facility* level = facility();
    ::game::FacilityScoreTracker* tracker = level ? level->scoreTracker().get() : nullptr;
    ::game::FacilityScore* score = il2::alive(tracker) ? tracker->Score_backing().get() : nullptr;
    ::game::FacilityScoreDef* def = score ? score->get_ScoreDefAsset() : nullptr;
    return il2::alive(def) ? def->DiedValue() : 0;
}

constexpr int kCalls[] = {30, 15, 10, 5};  // seconds before the end

}  // namespace

// ---- death

void DeathScreen::show(const run::Death& death, rep::PeerId watched, double now) {
    Sign sign{.death = death, .price = 0, .up = {}, .watched = {}, .host = mod::app::is_host()};
    if (watched != rep::kNoPeer) sign.watched = name_of(watched);
    // Who is out reads it when it happens, and for a moment whenever he stands beside somebody else.
    if (!death.out) read_until_ = -1;
    else if (read_until_ < 0) read_until_ = now + kReads;
    else if (sign.watched != shown_.watched) read_until_ = std::max(read_until_, now + kReadsAgain);
    const bool there = sign.there() && (!death.out || now < read_until_);
    if (there == there_ && (!there || sign == shown_)) return;
    there_ = there;
    shown_ = sign;
    if (!there) {
        if (::game::GameObject* screen = screen_.live()) il2::fast::set_active(screen, false);
        return;
    }
    sign.up = who_is_up();
    if (death.number > 0) sign.price = death.number * price_of_a_death();
    write(sign);
}

void DeathScreen::write(const Sign& sign) {
    if (!screen_.live()) {
        ::game::Player* player = rig();
        ::game::GameObject* original = player ? player->_objDeathScreen().get() : nullptr;
        if (!il2::alive(original)) return;
        ::game::GameObject* screen = il2::instantiate(original, original->get_transform()->get_parent());
        il2::fast::set_active(screen, false);
        screen_ = screen;
        text_ = il2::get_component_in_children<::game::TMP_Text>(screen, true);
        if (!text_) return;
        text_->set_enableAutoSizing(false);
        text_->set_fontSize(Sign::kHeading);
        auto* board = il2::get_component_in_children<::game::Image>(screen, true);
        board_ = board ? board->get_rectTransform() : nullptr;
        if (board_) board_size_ = board_->get_sizeDelta();
    }
    if (!text_.live()) return;
    letters::write(text_, sign.text());
    il2::fast::set_active(screen_, true);
    // The game has made it for one line. It is as wide as ours are, and higher for more than three, or for names whose letters are higher than those of Europe.
    const float height = il2::alive(text_->get_font()) ? std::max(sign.height(), text_->get_preferredHeight()) : sign.height();
    if (board_.live() && !COOP_MUT("the_board_is_too_low")) board_->set_sizeDelta({board_size_.x, board_size_.y + std::max(height - Sign::kBoardHigh + 4, 0.0f)});
}

// ---- the end of a level

void ExitCall::update(const run::Run& run, bool gate) {
    const run::Countdown& c = run.countdown;
    if (!c.running) {
        if (std::exchange(running_, false) && run.phase == run::Phase::Playing) mod::app::toast("The level goes on", "Nobody waits at the exit any more.");
        return;
    }
    if (!std::exchange(running_, true)) next_ = 0;
    if (next_ == int(std::size(kCalls)) || c.left > kCalls[next_]) return;
    // Who comes in the middle of it hears the time that is left, once.
    while (next_ + 1 < int(std::size(kCalls)) && c.left <= kCalls[next_ + 1]) next_++;
    const std::string exit = c.exit.to_hub ? "Exit to the hub" : "Exit to level " + std::to_string(c.exit.stage.stage + 1);
    const bool first = next_ == 0, me = c.who == mod::app::self();
    // The next call is far away from the first one: half of the time can be gone.
    const std::string left = std::to_string(first && !COOP_MUT("late_comers_have_all_the_time") ? int(std::ceil(c.left)) : kCalls[next_]) + " seconds";
    next_++;
    std::string text = "The level ends in " + left + ".";
    if (me) {
        text = "The others have " + left + " to come here.";
    } else if (first) {
        // Who it is stands last: a message is cut where it is too long for its place, and names are as long as people like.
        const std::string who = name_of(c.who) + " is there.";
        text = "In " + left + (gate && c.exit.to_hub ? " it takes you, but not what you carry. Use your tube." : " it takes you along. Put your loot into your tube.");
        text = COOP_MUT("names_come_first") ? who + " " + text : text + " " + who;
    }
    mod::app::toast(exit.c_str(), text.c_str());
}

}  // namespace coop::scene::glue
