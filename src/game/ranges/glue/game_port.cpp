// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/InteractionHand.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/ViewFade.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/il2.hpp"

#include "game/ranges/glue/game_port.hpp"

#include "game/bodies/bodies.hpp"
#include "game/items/items.hpp"
#include "game/local_player.hpp"
#include "game/scene/scene.hpp"
#include "mod/module.hpp"

namespace coop::ranges::glue {

namespace {

constexpr double kLedAway = 1.5;  // seconds: Challenge_Manager.delayedTeleport takes 0.9

/// Player.I would look for him, and remember that there is none.
::game::Player* player() {
    ::game::Player* p = ::game::Player::_instance();
    return il2::alive(p) ? p : nullptr;
}

/// The item in a hand of my player, its root. Not a panel, a lever or an enemy.
::game::GameObject* in_hand(::game::InteractionHand* h) {
    ::game::Interactable* held = il2::alive(h) ? h->HoldingInteractable_backing().get() : nullptr;
    ::game::Interactable* root = il2::alive(held) ? held->get_Root() : nullptr;
    ::game::GameObject* o = il2::alive(root) ? root->get_gameObject() : nullptr;
    return o && items::is_item(o) ? o : nullptr;
}
::game::GameObject* in_hand(local::Hand hand) { return in_hand(local::hand(hand)); }

}  // namespace

bool GamePort::of_this_world() { return !mod::app::works("scene") || scene::world_here() != 0; }

void GamePort::scene_ready() {
    run(parts_.challenge, "scene ready", [&] { challenges.scene_ready(); });
    run(parts_.course, "scene ready", [&] { courses.scene_ready(); });
    run(parts_.lessons, "scene ready", [&] { lessons.scene_ready(); });
}

void GamePort::forget() {
    targets.forget();
    challenges.forget();
    courses.forget();
    belongings.forget();
    lessons.forget();
    led_away_until_ = 0;
}

// ---- targets

bool GamePort::read(int target, Look& out) {
    bool there = false;
    return run(parts_.targets, "read a target", [&] { there = targets.read(target, out); }) && there;
}

void GamePort::show(int target, const Look& look, bool hit) {
    run(parts_.targets, "show a target", [&] { targets.show(target, look, hit); });
}

// ---- the timed challenge

Running GamePort::running() {
    Running now;
    return run(parts_.challenge, "watch the challenge", [&] { now = challenges.running(); }) ? now : Running{};
}

std::string GamePort::challenge() {
    std::string id;
    run(parts_.challenge, "name the challenge", [&] { id = challenges.id(); });
    return id;
}

void GamePort::strike(int target, Vec3 at) {
    run(parts_.challenge, "a friend has hit", [&] { challenges.strike(target, at); });
}

int GamePort::set_up(std::string_view challenge) {
    int count = -1;
    if (run(parts_.challenge, "put up a challenge", [&] { count = challenges.set_up(challenge); })) return count;
    run(parts_.challenge, "clear away half a challenge", [&] { challenges.take_down(); });
    return -1;
}

void GamePort::mark(int target, bool down, bool hit) {
    run(parts_.challenge, "mark a target", [&] { challenges.mark(target, down, hit); });
}

void GamePort::take_down() {
    run(parts_.challenge, "clear away a challenge", [&] {
        if (challenges.take_down()) led_away_until_ = mod::app::frame().now + kLedAway;
    });
}

bool GamePort::bay(Pose& out) {
    return run(parts_.challenge, "find the firing line", [&] { out = challenges.bay(); });
}

void GamePort::show_clock(float elapsed) {
    run(parts_.challenge, "show the time", [&] { challenges.show_clock(elapsed); });
}

std::string GamePort::title(std::string_view challenge) {
    std::string title;
    run(parts_.challenge, "translate a title", [&] { title = ChallengeGame::title(challenge); });
    return title.empty() ? "Challenge" : title;
}

void GamePort::say(const std::string& title, const std::string& text) { mod::app::toast(title.c_str(), text.c_str()); }

void GamePort::put_card_away() {
    run(parts_.deaths, "put the result away", [&] { challenges.put_card_away(); });
}

// ---- the courses

bool GamePort::OnCourse::read(int target, Look& out) {
    bool there = false;
    return run(port.parts_.course, "read a target of the course", [&] { there = port.courses.targets.read(target, out); }) && there;
}

void GamePort::OnCourse::show(int target, const Look& look, bool hit) {
    run(port.parts_.course, "show a target of the course", [&] { port.courses.targets.show(target, look, hit); });
}

Standing GamePort::standing() {
    Standing now;
    return run(parts_.course, "watch the course", [&] { now = courses.standing(); }) ? now : Standing{};
}

std::string GamePort::course() {
    std::string id;
    run(parts_.course, "name the course", [&] { id = courses.id(); });
    return id;
}

std::vector<Found> GamePort::course_targets() {
    std::vector<Found> found;
    run(parts_.course, "look for the targets of the course", [&] { found = courses.survey(); });
    return found;
}

bool GamePort::start_room(std::string_view course, Pose& out) {
    bool found = false;
    return run(parts_.course, "find the start room", [&] { found = courses.start_room(course, out); }) && found;
}

bool GamePort::hand_on(int post) {
    bool on = false;
    run(parts_.course, "look at a post", [&] { on = courses.hand_on(post); });
    return on;
}

void GamePort::shutter(int post, bool open) {
    run(parts_.course, "move a shutter", [&] { courses.shutter(post, open); });
}

void GamePort::forget_last_shot() {
    run(parts_.course, "forget the last shot", [&] { courses.forget_last_shot(); });
}

void GamePort::lay_out(int nth) {
    run(parts_.course, "lay guns out for a friend", [&] { courses.lay_out(nth); });
}

void GamePort::count_shots(const ShotCount& shots, float last_shot) {
    run(parts_.course, "count a friend's shots", [&] { courses.count_shots(shots, last_shot); });
}

void GamePort::put_clock(float elapsed) {
    run(parts_.course, "put the clock on", [&] { courses.put_clock(elapsed); });
}

void GamePort::end_course() {
    run(parts_.course, "a friend ends the course", [&] { courses.end(); });
}

bool GamePort::hands_are_mine() {
    bool mine = true;
    run(parts_.player, "what my player holds", [&] {
        for (const auto hand : {local::kLeft, local::kRight})
            if (::game::GameObject* held = in_hand(hand)) mine &= items::secure(held);
    });
    return mine;
}

void GamePort::open_hands_of_others() {
    run(parts_.player, "open his hands", [&] {
        for (const auto hand : {local::kLeft, local::kRight})
            if (::game::GameObject* held = in_hand(hand); held && !items::mine(held) && !items::open_hand(hand)) local::hand(hand)->ForceDrop();
    });
}

bool GamePort::save_me() {
    bool armed = false;
    run(parts_.course, "write down what my player has", [&] {
        courses.save_me();
        armed = belongings.armed();
    });
    return armed;
}

void GamePort::give_me_back() {
    // What has failed in the middle is not tried again: half of it would be there twice.
    if (!run(parts_.course, "give my player his things back", [&] { courses.give_me_back(); })) courses.forget_me();
}

void GamePort::forget_me() {
    run(parts_.course, "forget what my player had", [&] { courses.forget_me(); });
}

int GamePort::set_up_course(std::string_view course, u8 mode) {
    int count = -1;
    if (run(parts_.course, "set up a course", [&] { count = courses.set_up(course, mode); })) return count;
    run(parts_.course, "clear away half a course", [&] { courses.put_down(); });
    return -1;
}

void GamePort::put_down_course() {
    run(parts_.course, "clear away a course", [&] { courses.put_down(); });
}

void GamePort::call_off_own_course() {
    run(parts_.course, "call off a course of his own", [&] { courses.call_off_own(); });
}

void GamePort::open_barrier() {
    run(parts_.course, "open the barrier", [&] { courses.open_barrier(); });
}

void GamePort::let_run(bool on) {
    run(parts_.course, "let the course run", [&] { courses.let_run(on); });
}

ShotCount GamePort::shots() {
    ShotCount shots;
    run(parts_.course, "count my shots", [&] { shots = courses.shots(); });
    return shots;
}

void GamePort::judge() {
    run(parts_.course, "show the points", [&] { courses.judge(); });
}

Pose GamePort::way_back() {
    Pose back;
    run(parts_.player, "find his way back", [&] {
        if (::game::Player* p = player()) back = {p->_resetPose().position, p->_resetPose().rotation};
    });
    return back;
}

void GamePort::pause_menu(bool on) {
    run(parts_.course, "the pause menu in a course", [&] { courses.pause_menu(on, parts_.course.feature); });
}

// ---- my player

Body GamePort::body() {
    Body state = Body::Busy;
    run(parts_.player, "look at my player", [&] {
        ::game::Player* p = player();
        if (!p) return;
        if (p->_isDead()) {
            state = Body::Dead;
            return;
        }
        const bool busy = p->get_IsResetting() || scene::loading() || scene::black() || mod::app::frame().now < led_away_until_ ||
                          (mod::app::works("bodies") && bodies::my_life() != bodies::Life::Alive);
        if (!busy) state = Body::Free;
    });
    return state;
}

Vec3 GamePort::feet() {
    Vec3 at;
    run(parts_.player, "look at my player", [&] {
        if (::game::Player* p = player()) at = il2::fast::position(p->get_transform());
    });
    return at;
}

void GamePort::darken(bool dark) {
    run(parts_.sight, "darken the view", [&] { ::game::ViewFade::FadeToColor({0, 0, 0, dark ? 1.0f : 0.0f}, float(Ride::kFade), true); });
}

void GamePort::move_to(const Pose& to) {
    run(parts_.player, "take my player to his place", [&] {
        if (::game::Player* p = player()) p->Teleport(to.p, to.q * Vec3{0, 0, 1}, false);
    });
}

// ---- the kit, lessons

void GamePort::carried(std::vector<ThingId>& out) {
    run(parts_.kit, "what my player carries", [&] { belongings.carried(out); });
}

void GamePort::he_has_brought_this() {
    run(parts_.kit, "what my player has brought along", [&] {
        // While a scene is being built local::hand() knows nobody yet.
        ::game::Player* p = player();
        if (!p) return;
        for (::game::InteractionHand* hand : {p->_interactionHandLeft().get(), p->_interactionHandRight().get()})
            if (::game::GameObject* held = in_hand(hand)) items::release(held);
    });
}

void GamePort::lying_about(std::vector<ThingId>& out) {
    run(parts_.kit, "what my player has left in the hall", [&] {
        belongings.lying_about(out, [&](Vec3 at) { return courses.in_the_hall(at); });
    });
}

void GamePort::destroy(ThingId id) {
    run(parts_.kit, "take something of a course away", [&] { belongings.destroy(id); });
}

bool GamePort::lesson_runs() {
    bool runs = false;
    run(parts_.lessons, "look at the lesson", [&] { runs = lessons.runs(); });
    return runs;
}

void GamePort::end_lesson() {
    run(parts_.lessons, "end the lesson", [&] { lessons.end(); });
}

}  // namespace coop::ranges::glue
