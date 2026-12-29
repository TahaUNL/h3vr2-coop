// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/ChallengeDefinition.hpp"
#include "gen/Footlong/ChallengeScene.hpp"
#include "gen/Footlong/ChallengeScoreCard.hpp"
#include "gen/Footlong/Challenge_Manager.hpp"
#include "gen/Footlong/ChallengesHelper.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/ItemConfigSpawner.hpp"
#include "gen/Footlong/PauseMenu.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/PracticalChallengeHandPanel.hpp"
#include "gen/Footlong/PracticalShootingChallenge.hpp"
#include "gen/Footlong/PracticalShootingChallenge_ChallengeItem.hpp"
#include "gen/Footlong/BreakableProp.hpp"
#include "gen/Footlong/PopTarget.hpp"
#include "gen/Footlong/SavedPlayerState.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.CoreModule/UnityEvent.hpp"
#include "gen/UnityEngine.CoreModule/Bounds.hpp"
#include "gen/UnityEngine.PhysicsModule/BoxCollider.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Physics.hpp"
#include "gen/UnityEngine.PhysicsModule/QueryTriggerInteraction.hpp"
#include "gen/UnityEngine.PhysicsModule/RaycastHit.hpp"
#include "il2/delegate.hpp"
#include "il2/il2.hpp"

#include "game/ranges/glue/course.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

#include "base/mutation.hpp"
#include "game/items/items.hpp"

namespace coop::ranges::glue {

using ::game::ChallengesHelper;
using ::game::PracticalChallengeHandPanel;
using ::game::PracticalShootingChallenge;

namespace {

using ChallengeItem = ::game::PracticalShootingChallenge_ChallengeItem;
using Laid = il2::List<ChallengeItem*>;

std::string id_of(PracticalShootingChallenge* c) {
    ::game::ChallengeDefinition* d = c->challengeDefinition();
    return il2::alive(d) ? il2::to_utf8(d->id().mTerm) : std::string();
}

constexpr Vec3 kNowhere{0, -1000, 0};
constexpr float kMoved = 0.3f;  // metres: what lies so far from its place is no longer there

/// The first of the things that are switched on with it.
::game::GameObject* walls_of(PracticalShootingChallenge* c) {
    il2::Array<::game::GameObject*>* all = c->gosToEnable();
    ::game::GameObject* first = all && all->size() > 0 ? (*all)[0].get() : nullptr;
    return il2::alive(first) ? first : nullptr;
}

/// Another list in a field of the game for as long as this lives, also when the game throws.
class Instead {
public:
    Instead(il2::Ref<Laid>& at, Laid* now) : at_(at), old_(at.get()) { at_ = now; }
    ~Instead() {
        if (!COOP_MUT("the_list_of_guns_stays_empty")) at_ = old_.get();
    }
    Instead(const Instead&) = delete;
    Instead& operator=(const Instead&) = delete;

private:
    il2::Ref<Laid>& at_;
    il2::Handle<Laid> old_;
};

/// What a thing that is put out here will lie on: something flat, large enough to be a table. Plates and forks lie on one.
std::optional<TableTop> table_below(Vec3 at) {
    constexpr float kDeep = 1.5f, kLeast = 0.2f;
    using Cast = ::game::Physics::M::Raycast_Vector3_Vector3_RaycastHit_ref_Single_Int32_QueryTriggerInteraction;
    float left = kDeep;
    for (int tries = 0; tries < 8 && left > 0; tries++) {
        ::game::RaycastHit hit{};
        if (!il2::direct<Cast>(at, Vec3{0, -1, 0}, hit, left, 1, ::game::QueryTriggerInteraction::Ignore)) break;
        auto* box = il2::try_cast<::game::BoxCollider>(hit.get_collider());
        if (il2::alive(box)) {
            const Vec3 size = box->get_size(), scale = il2::fast::lossy_scale(box->get_transform());
            const Vec3 half{std::fabs(size.x * scale.x) / 2, std::fabs(size.y * scale.y) / 2, std::fabs(size.z * scale.z) / 2};
            const Pose it = il2::fast::pose(box->get_transform());
            const Vec3 middle = it.point(Vec3{box->get_center().x * scale.x, box->get_center().y * scale.y, box->get_center().z * scale.z});
            if (const auto top = top_of_box({middle, it.q}, half); top && top->half_x > kLeast && top->half_z > kLeast) return top;
        }
        left -= at.y - hit.m_Point.y + 0.01f;
        at.y = hit.m_Point.y - 0.01f;
    }
    return std::nullopt;
}

}  // namespace

// ---- the scene

void CourseGame::scene_ready() {
    forget();
    for (PracticalShootingChallenge* c : *il2::find_objects<PracticalShootingChallenge>()) {
        if (!il2::alive(c)) continue;
        Course one;
        one.it = c;
        one.id = id_of(c);
        courses_.push_back(std::move(one));
    }
    if (courses_.empty()) return;
    for (::game::Challenge_Manager* m : *il2::find_objects<::game::Challenge_Manager>())
        if (il2::alive(m)) manager_ = m;
    for (::game::ChallengeScene* s : *il2::find_objects<::game::ChallengeScene>())
        if (il2::alive(s)) judge_ = s;
    // He could have begun one while nobody looked on: the mod was asleep, or this feature off.
    ::game::ChallengeDefinition* chosen = manager_.live() ? manager_->CurrentChallengeDefinition().get() : nullptr;
    if (!il2::alive(chosen)) return;
    for (Course& c : courses_) {
        ::game::GameObject* walls = walls_of(c.it);
        if (c.it->challengeDefinition().get() != chosen || !walls || !il2::fast::active_self(walls) || !c.it->complexTargets().get()) continue;
        c.in_use = true;
        made_++;
        look_at(c.it);
    }
}

void CourseGame::forget() {
    courses_.clear();
    manager_.reset();
    judge_.reset();
    it_.reset();
    walls_.reset();
    barrier_.reset();
    posts_.clear();
    targets.forget();
    laid_.clear();
    first_goes_ = no_time_ = judging_ = hall_known_ = own_guns_lent_ = false;
    saved_.reset();
}

CourseGame::Course* CourseGame::of(PracticalShootingChallenge* which) {
    for (Course& c : courses_)
        if (c.it.get() == which) return &c;
    return nullptr;
}

CourseGame::Course* CourseGame::of(std::string_view id) {
    for (Course& c : courses_)
        if (c.id == id && c.it.live()) return &c;
    return nullptr;
}

PracticalShootingChallenge* CourseGame::live() {
    PracticalShootingChallenge* c = it_.live();
    if (!c) il2::fail("no course stands here");
    return c;
}

/// Its parts, sleeping ones too: which of the panels is that of the start says only what it wants, both hands or one.
void CourseGame::look_at(PracticalShootingChallenge* course) {
    if (it_.get() != course) {
        it_ = course;
        walls_ = walls_of(course);
        barrier_.reset();
        posts_.clear();
        for (PracticalChallengeHandPanel* p : *il2::get_components<PracticalChallengeHandPanel>(course, il2::kChildren | il2::kInactiveToo)) {
            if (p->requiresBothHands()) barrier_ = p->get_gameObject();
            else posts_.emplace_back(p);
        }
    }
    laid_.clear();
    if (Laid* all = course->ItemSpawns())
        for (ChallengeItem* one : *all)
            laid_.push_back({one && il2::alive(one->spawnPoint().get()) ? il2::fast::position(one->spawnPoint()) : kNowhere});
    // This feature was off for a while: what it had put out for the others lies there behind that of the game.
    if (il2::List<::game::GameObject*>* things = course->SpawnedItems())
        for (int i = int(laid_.size()); i < things->size(); i++) laid_.push_back({il2::alive((*things)[i].get()) ? il2::fast::position((*things)[i]->get_transform()) : kNowhere});
    measured_ = false;
}

// ---- what the hooks have seen

void CourseGame::leave_what_others_have(PracticalShootingChallenge* course) {
    if (!course->SpawnedItems().get()) return;
    for (il2::Ref<::game::GameObject>& thing : *course->SpawnedItems())
        if (il2::alive(thing.get()) && !items::mine(thing.get())) thing = nullptr;
}

void CourseGame::sets_up(PracticalShootingChallenge* course, bool with_others) {
    // Who goes up and chooses another one leaves the last one standing. The game's sweep of all guns would take what that has laid out.
    if (with_others && !COOP_MUT("the_last_one_stays"))
        for (Course& c : courses_)
            if (PracticalShootingChallenge* old = c.in_use ? c.it.live() : nullptr; old && old != course) {
                old->StopAllCoroutines();
                old->DisableChallenge();
            }
    leave_what_others_have(course);
    // "Retry" sets it up twice in one frame, and the game gives the kit twice: what he held is in his hand then, and once more on the floor.
    if (with_others && !COOP_MUT("a_retry_gives_the_kit_twice")) course->StopAllCoroutines();
    first_goes_ = true;
    if (Course* c = of(course)) c->in_use = true;
}

void CourseGame::was_set_up(PracticalShootingChallenge* course) {
    made_++;
    no_time_ = false;
    look_at(course);
}

bool CourseGame::goes(PracticalShootingChallenge* course) {
    leave_what_others_have(course);
    return std::exchange(first_goes_, false);
}

void CourseGame::has_gone(PracticalShootingChallenge* course) {
    if (Course* c = of(course)) c->in_use = false;
}

bool CourseGame::in_use(PracticalShootingChallenge* course) {
    const Course* c = of(course);
    hall_known_ = c && c->in_use && start_room(c->id, hall_);
    return hall_known_;
}

void CourseGame::drop_own_guns() {
    if (!std::exchange(own_guns_lent_, false)) return;
    // Left there it would come back to him with "Return To Menu".
    if (ChallengesHelper* helper = ChallengesHelper::I(); il2::alive(helper)) helper->openCarryPlayerState() = nullptr;
}

void CourseGame::kit_given() { drop_own_guns(); }

void CourseGame::needs_a_time(PracticalShootingChallenge* course) {
    if (!no_time_ || course->timeOfLastShot() > 0) return;
    const float now = judge_.live() ? judge_->totalTime() : 0;
    course->timeOfLastShot() = std::max(now, 0.01f);
}

// ---- both

Standing CourseGame::standing() {
    Standing s;
    if (courses_.empty()) return s;
    PracticalShootingChallenge* course = it_.live();
    ::game::GameObject* walls = walls_.live();
    if (!course || !walls || !il2::fast::active_self(walls)) return s;
    s.there = true;
    s.made = made_;
    s.mode = u8(std::clamp(course->_ipsecMode(), 0, 2));
    const auto count = [](auto* list) { return list ? list->size() : 0; };
    s.targets = count(course->complexTargets().get()) + count(course->popTargets().get()) + count(course->breakableProps().get());
    s.posts = int(posts_.size());
    s.barrier = barrier_.live() && il2::fast::active_in_hierarchy(barrier_);
    s.running = course->running();
    if (::game::ChallengeScene* judge = judge_.live()) {
        s.judged = judge->IsRunning();
        s.elapsed = judge->totalTime();
    }
    s.last_shot = course->timeOfLastShot();
    s.laid_out = count(course->SpawnedItems().get()) > count(course->ItemSpawns().get());
    return s;
}

std::string CourseGame::id() {
    const Course* c = of(live());
    return c ? c->id : std::string();
}

bool CourseGame::start_room(std::string_view id, Pose& out) {
    const Course* c = of(id);
    ::game::Challenge_Manager* m = manager_.live();
    if (!c || !m) return false;
    ::game::Transform* place = m->GetBayPlayerSPawn(c->it->challengeDefinition()->bay());
    if (!il2::alive(place)) return false;
    out = il2::fast::pose(place);
    return true;
}

bool CourseGame::hand_on(int post) {
    PracticalChallengeHandPanel* p = post >= 0 && post < int(posts_.size()) ? posts_[size_t(post)].live() : nullptr;
    ::game::Interactable* grip = p ? p->interactable().get() : nullptr;
    return il2::alive(grip) && grip->get_IsBeingHeld();
}

void CourseGame::shutter(int post, bool open) {
    PracticalChallengeHandPanel* p = post >= 0 && post < int(posts_.size()) ? posts_[size_t(post)].live() : nullptr;
    if (::game::UnityEvent* event = !p ? nullptr : open ? p->OnSuccessfulHold().get() : p->OnSuccessfulDrop().get()) event->Invoke();
}

/// From wall to wall, and as deep as the longest one; every hall is alike.
bool CourseGame::in_the_hall(Vec3 at) const {
    if (!hall_known_) return false;
    if (COOP_MUT("the_lobby_is_swept")) return true;
    const Vec3 on = inverse(hall_).point(at);
    return std::fabs(on.x) < 18 && on.z > -4 && on.z < 44 && std::fabs(on.y) < 12;
}

// ---- host

void CourseGame::forget_last_shot() {
    live()->timeOfLastShot() = 0;
    no_time_ = true;
}

/// Is the thing still there that lies at this place of laid_?
::game::GameObject* CourseGame::still_there(PracticalShootingChallenge* course, size_t n) {
    auto* things = course->SpawnedItems().get();
    ::game::GameObject* thing = things && int(n) < things->size() ? (*things)[int(n)].get() : nullptr;
    return il2::alive(thing) && distance(il2::fast::position(thing->get_transform()), laid_[n].at) < kMoved ? thing : nullptr;
}

/// How much room they take. Who has taken one away already is not waited for.
void CourseGame::measure(PracticalShootingChallenge* course) {
    if (std::exchange(measured_, true)) return;
    constexpr float kMost = 1.5f;
    ::game::Physics::SyncTransforms();
    for (size_t i = 0; i < laid_.size(); i++) {
        ::game::GameObject* thing = still_there(course, i);
        if (!thing) continue;
        const Vec3 at = il2::fast::position(thing->get_transform());
        Lying room{laid_[i].at, kMost, -kMost, kMost, -kMost};
        for (::game::Collider* part : *il2::get_components<::game::Collider>(thing->get_transform(), il2::kChildren)) {
            if (part->get_isTrigger()) continue;
            const ::game::Bounds box = part->get_bounds();
            const Vec3 middle = box.m_Center - at, half = box.m_Extents;
            room.left = std::min(room.left, middle.x - half.x), room.right = std::max(room.right, middle.x + half.x);
            room.back = std::min(room.back, middle.z - half.z), room.front = std::max(room.front, middle.z + half.z);
        }
        if (room.left < room.right && room.back < room.front && room.left > -kMost && room.right < kMost && room.back > -kMost && room.front < kMost) laid_[i] = room;
    }
}

/// What stands on a table or around it: walls, nets and frames, nothing that lies flat.
bool nothing_stands_there(const Lying& thing, Vec3 at) {
    constexpr float kLow = 0.04f, kHigh = 0.2f;
    constexpr int kSolid = 1 | 1 << 3;
    const Vec3 middle{at.x + (thing.left + thing.right) / 2, at.y + (kLow + kHigh) / 2, at.z + (thing.back + thing.front) / 2};
    return !::game::Physics::CheckBox(middle, {(thing.right - thing.left) / 2, (kHigh - kLow) / 2, (thing.front - thing.back) / 2}, {}, kSolid, ::game::QueryTriggerInteraction::Ignore);
}

void CourseGame::lay_out(int) {
    PracticalShootingChallenge* course = live();
    Laid* all = course->ItemSpawns();
    if (!all || !course->SpawnedItems().get()) return;
    measure(course);
    // Where somebody has taken his away there is room again.
    std::vector<Lying> taken;
    for (size_t i = 0; i < laid_.size(); i++)
        if (still_there(course, i)) taken.push_back(laid_[i]);
    for (int i = 0; i < all->size() && i < int(laid_.size()); i++) {
        ChallengeItem* one = (*all)[i];
        if (!one || !il2::alive(one->spawnPoint().get()) || !one->itemConfig().get()) continue;
        const Pose stock = il2::fast::pose(one->spawnPoint());
        const std::optional<TableTop> table = table_below(stock.p);
        Lying its = laid_[size_t(i)];
        const Vec3 at = its.at = beside(its, table ? &*table : nullptr, taken, [its](Vec3 p) { return nothing_stands_there(its, p); });
        ::game::GameObject* thing = ::game::ItemConfigSpawner::Spawn(one->itemConfig(), at, stock.q);
        if (!il2::alive(thing)) continue;
        il2::fast::set_pose(thing->get_transform(), {at, stock.q});  // as the game does it with its own
        course->SpawnedItems()->Add(thing);
        laid_.push_back(its);
        taken.push_back(its);
    }
}

void CourseGame::count_shots(const ShotCount& shots, float last_shot) {
    PracticalShootingChallenge* course = live();
    course->shotsFired() += shots.fired;
    course->shotsOOB() += shots.outside;
    course->timeOfLastShot() = last_shot;
    if (shots.struck == 0) return;
    // The game adds up what all of them have counted, and nothing else reads it.
    auto* steel = course->popTargets().get();
    auto* plates = course->breakableProps().get();
    if (steel && steel->size() > 0) (*steel)[0]->hits() += shots.struck;
    else if (plates && plates->size() > 0) (*plates)[0]->hits() += shots.struck;
}

void CourseGame::put_clock(float elapsed) {
    if (::game::ChallengeScene* judge = judge_.live()) judge->totalTime() = elapsed;
}

void CourseGame::end() { live()->EndChallenge(); }

// ---- guest

void CourseGame::save_me() { saved_ = ::game::Player::I()->SaveState(false); }

void CourseGame::give_me_back() {
    drop_own_guns();
    if (!saved_) return;
    ::game::SavedPlayerState* before = saved_;
    ::game::Player::I()->RestoreState(before);
    saved_.reset();
}

void CourseGame::forget_me() {
    drop_own_guns();
    saved_.reset();
}

int CourseGame::set_up(std::string_view id, int mode) {
    const Course* c = of(id);
    if (!c) return -1;
    PracticalShootingChallenge* course = c->it;
    if (mode == 0) {
        ChallengesHelper::I()->openCarryPlayerState() = saved_.get();
        own_guns_lent_ = true;
    }
    {
        // What it lays out comes from the host, for everybody.
        const Instead nothing(course->ItemSpawns(), Laid::New());
        course->Setup(mode);
    }
    // The hook has seen it. Without it this one would not be the one that stands.
    if (it_.get() != course) look_at(course), made_++;
    return standing().targets;
}

void CourseGame::put_down() {
    drop_own_guns();
    PracticalShootingChallenge* course = it_.live();
    if (!course) return;
    // The kit comes five frames after the course: not any more.
    if (!COOP_MUT("the_kit_comes_after_the_end")) course->StopAllCoroutines();
    course->DisableChallenge();
}

void CourseGame::call_off_own() {
    put_down();
    if (::game::ChallengeScene* judge = judge_.live()) judge->Reset();
    // Its result can still hang in front of him, and the game waits for him to put it away: then it would take down whatever stands here.
    if (::game::Challenge_Manager* m = manager_.live()) {
        m->StopAllCoroutines();
        if (il2::alive(m->scoreCard().get())) il2::fast::set_active(m->scoreCard()->get_gameObject(), false);
    }
    ChallengesHelper* helper = ChallengesHelper::I();
    if (!helper->savedPlayerState().get()) return;
    ::game::Player::I()->RestoreState(helper->savedPlayerState());
    helper->savedPlayerState() = nullptr;
}

void CourseGame::open_barrier() {
    if (::game::GameObject* panel = barrier_.live()) il2::fast::set_active(panel, false);
}

void CourseGame::let_run(bool on) {
    if (PracticalShootingChallenge* course = it_.live()) course->running() = on;
}

ShotCount CourseGame::shots() {
    PracticalShootingChallenge* course = it_.live();
    if (!course) return {};
    ShotCount shots{course->shotsFired(), course->shotsOOB()};
    if (course->popTargets().get())
        for (::game::PopTarget* one : *course->popTargets()) shots.struck += one->hits();
    if (course->breakableProps().get())
        for (::game::BreakableProp* one : *course->breakableProps()) shots.struck += one->hits();
    return shots;
}

/// As TeleportPlayerToChallengeStart has it, which takes only the host to his place. The first says to a guest that the host does it.
void CourseGame::pause_menu(bool on, Feature& feature) {
    ::game::Player* me = ::game::Player::_instance();
    ::game::PauseMenu* menu = il2::alive(me) ? me->PauseMenu().get() : nullptr;
    if (!il2::alive(menu)) return;
    if (!on) {
        for (const int button : {0, 1}) menu->DisableButton(button);
        return;
    }
    menu->SetButton(0, "Restart Challenge", il2::make_delegate<il2::Action<>>(feature, "restart from the pause menu", [this] {
        if (::game::Challenge_Manager* m = manager_.live()) m->RestartCurrentChallenge();
    }));
    menu->SetButton(1, "Return To Menu", il2::make_delegate<il2::Action<>>(feature, "return to menu from the pause menu", [this] {
        if (::game::Challenge_Manager* m = manager_.live()) m->TeleportPlayerToChallengeStart_b47_1();
    }));
}

void CourseGame::judge() {
    struct Judging {
        bool& flag;
        explicit Judging(bool& f) : flag(f) { flag = true; }
        ~Judging() { flag = false; }
    } judging(judging_);
    live()->ScoreEval();
}

}  // namespace coop::ranges::glue
