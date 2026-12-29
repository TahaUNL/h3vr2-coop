// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/Challenge.hpp"
#include "gen/Footlong/ChallengeDefinition.hpp"
#include "gen/Footlong/ChallengeSO_TargetGroup.hpp"
#include "gen/Footlong/ChallengeScene.hpp"
#include "gen/Footlong/ChallengeScoreCard.hpp"
#include "gen/Footlong/Challenge_Manager.hpp"
#include "gen/Footlong/ConfigurableRespawningBullseye.hpp"
#include "gen/Footlong/ConfigurableRespawningBullseye_TargetState.hpp"
#include "gen/Footlong/HitSummary.hpp"
#include "gen/Footlong/PracticalShootingChallenge.hpp"
#include "gen/Footlong/StringExtension.hpp"
#include "gen/Unity.TextMeshPro/TextMeshProUGUI.hpp"
#include "gen/UnityEngine.CoreModule/Allocator.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.UIModule/CanvasGroup.hpp"
#include "il2/il2.hpp"

#include "game/ranges/glue/challenge.hpp"

#include <algorithm>
#include <cstdio>
#include <utility>

namespace coop::ranges::glue {

using ::game::Challenge;
using ::game::Challenge_Manager;
using ::game::ChallengeDefinition;
using ::game::ConfigurableRespawningBullseye;
using State = ::game::ConfigurableRespawningBullseye_TargetState;

namespace {

std::string id_of(ChallengeDefinition* d) { return il2::to_utf8(d->id().mTerm); }

il2::List<ConfigurableRespawningBullseye*>* targets_of(Challenge* runner) { return runner ? runner->BullseyeGroups().get() : nullptr; }

/// Its object is active from the start of the scene, invisible.
bool shows_card(::game::ChallengeScoreCard* card) {
    return il2::alive(card) && !card->dismissedCard() && il2::fast::active_self(card->get_gameObject()) && il2::alive(card->canvasGroup().get()) &&
           card->canvasGroup()->get_alpha() > 0;
}

}  // namespace

// ---- the scene

void ChallengeGame::scene_ready() {
    forget();
    for (Challenge_Manager* m : *il2::find_objects<Challenge_Manager>()) {
        if (!il2::alive(m) || !il2::alive(m->challengeRunner().get())) continue;
        manager_ = m;
        runner_ = m->challengeRunner();
        break;
    }
}

void ChallengeGame::forget() {
    manager_.reset();
    runner_.reset();
    first_.reset();
    standing_ = giving_out_ = false;
    scales_.clear();
}

// ---- what is

Running ChallengeGame::running() {
    Running now;
    Challenge* runner = runner_.live();
    if (!runner) return now;
    il2::List<ConfigurableRespawningBullseye*>* targets = targets_of(runner);
    now.targets = targets ? targets->size() : 0;
    ConfigurableRespawningBullseye* first = now.targets > 0 ? (*targets)[0].get() : nullptr;
    if (first != first_.get()) {
        first_ = first;
        made_++;
    }
    now.on = runner->IsRunning();
    now.made = made_;
    now.elapsed = runner->totalTime();
    for (int i = 0; i < std::min(now.targets, kMostTargets); i++)
        if (ConfigurableRespawningBullseye* t = (*targets)[i]; !t || t->targetCompleted()) now.done |= u64(1) << i;
    return now;
}

std::string ChallengeGame::id() {
    Challenge* runner = runner_.live();
    ChallengeDefinition* d = runner ? runner->challengeDefinition().get() : nullptr;
    return il2::alive(d) ? id_of(d) : std::string();
}

Chosen ChallengeGame::chosen(Challenge_Manager* m) {
    Chosen c;
    ChallengeDefinition* d = m->CurrentChallengeDefinition();
    c.any = il2::alive(d);
    if (!c.any) return c;
    c.course = d->isIpsec();
    // The game's handlers need what is asked for here.
    if (c.course) {
        ::game::ChallengeScene* runner = m->challengeSceneRunner();
        c.running = il2::alive(runner) && runner->IsRunning() && il2::alive(runner->challengeDefinition().get());
    } else {
        Challenge* runner = m->challengeRunner();
        c.running = il2::alive(runner) && runner->IsRunning() && il2::alive(runner->challengeDefinition().get());
    }
    c.card = shows_card(m->scoreCard());
    return c;
}

/// The same thresholds as in Challenge_Manager.CompleteChallenge, which keeps the medal to itself.
Result ChallengeGame::completed(Challenge_Manager* m, float time, float total) {
    Result r;
    r.completed = true;
    if (of_a_course(m)) {
        // The total is the hit factor. The points are in the course.
        r.elapsed = time;
        for (::game::PracticalShootingChallenge* c : *il2::find_objects<::game::PracticalShootingChallenge>())
            if (il2::alive(c) && c->challengeDefinition().get() == m->CurrentChallengeDefinition().get()) r.points = c->score();
    } else {
        r.points = i32(clamp(total, -1e9f, 1e9f));
        if (Challenge* runner = m->challengeRunner(); il2::alive(runner)) r.elapsed = runner->totalTime();
    }
    if (ChallengeDefinition* d = m->CurrentChallengeDefinition(); il2::alive(d))
        r.medal = float(d->goldScore()) <= total ? 3 : float(d->silverScore()) <= total ? 2 : float(d->bronzeScore()) <= total ? 1 : 0;
    return r;
}

bool ChallengeGame::of_a_course(Challenge_Manager* m) {
    ChallengeDefinition* d = m->CurrentChallengeDefinition();
    return il2::alive(d) && d->isIpsec();
}

int ChallengeGame::number_of(ConfigurableRespawningBullseye* which) {
    il2::List<ConfigurableRespawningBullseye*>* targets = targets_of(runner_.live());
    for (int i = 0; targets && i < targets->size(); i++)
        if ((*targets)[i].get() == which) return i;
    return -1;
}

ConfigurableRespawningBullseye* ChallengeGame::target(int i) {
    il2::List<ConfigurableRespawningBullseye*>* targets = targets_of(runner_.live());
    ConfigurableRespawningBullseye* t = targets && i >= 0 && i < targets->size() ? (*targets)[i].get() : nullptr;
    return il2::alive(t) ? t : nullptr;
}

// ---- host

void ChallengeGame::strike(int number, Vec3 at) {
    ConfigurableRespawningBullseye* t = target(number);
    if (!t || t->targetCompleted()) return;
    // One bullet. OnHit reads where it has hit and, for kinds of targets that no challenge uses yet, how hard.
    ::game::ProjectileEvent bullet{};
    bullet.Mass = 0.01f;
    bullet.Velocity = {0, 0, 100};
    bullet.Hit.m_Point = il2::fast::position(t->get_transform()) + at;
    ::game::HitSummary hit{};
    hit.Hits = {&bullet, 1, ::game::Allocator::None};
    hit.AveragePoint = bullet.Hit.m_Point;
    hit.AverageVelocity = bullet.Velocity;
    hit.TotalMass = bullet.Mass;
    try {
        t->OnHit(hit);
    } catch (const il2::Error&) {
        // The last hit ends the challenge from inside OnHit: the game destroys all targets, comes back and wants the name
        // of this one for its log. By then everything is done. It is the same when the host fires himself.
        if (il2::alive(t)) throw;
    }
}

// ---- guest

int ChallengeGame::set_up(std::string_view wanted) {
    Challenge_Manager* m = manager_.live();
    Challenge* runner = runner_.live();
    if (!m || !runner || !m->Challenges().get()) return -1;
    int index = -1;
    for (int i = 0; i < m->Challenges()->size() && index < 0; i++)
        if (ChallengeDefinition* d = (*m->Challenges())[i]; il2::alive(d) && !d->isIpsec() && id_of(d) == wanted) index = i;
    if (index < 0) return -1;

    // The order matters: the bay is looked up for the manager's definition, tidying up needs that of the runner.
    m->LoadChallenge(index);
    runner->challengeDefinition() = m->CurrentChallengeDefinition();
    standing_ = true;
    runner->Reset();
    struct GivingOut {
        bool& flag;
        explicit GivingOut(bool& f) : flag(f) { flag = true; }
        ~GivingOut() { flag = false; }
    } giving_out(giving_out_);
    runner->StartGroup(0);  // IsRunning stays false: no clock, no points, no end

    scales_.clear();
    il2::List<ConfigurableRespawningBullseye*>* targets = targets_of(runner);
    for (ConfigurableRespawningBullseye* t : *targets) scales_.push_back(il2::fast::local_scale(t->get_transform()));
    return targets->size();
}

void ChallengeGame::mark(int number, bool down, bool hit) {
    ConfigurableRespawningBullseye* t = target(number);
    if (!t) return;
    ::game::GameObject* o = t->get_gameObject();
    if (down && hit) {
        ::game::HitSummary there{};
        there.AveragePoint = il2::fast::position(t->get_transform());
        t->OnHit(there);  // sound and going down; the runner does not run, so nobody counts it
        t->targetCompleted() = true;
        t->TState() = State::DeSpawning;
    } else if (down) {
        t->targetCompleted() = true;
        t->TState() = State::DeSpawned;
        t->SpawnLerp() = 0;
        il2::fast::set_active(o, false);
    } else {
        t->targetCompleted() = false;
        t->TState() = State::Spawned;
        t->SpawnLerp() = 1;
        if (size_t(number) < scales_.size()) il2::fast::set_local_scale(t->get_transform(), scales_[size_t(number)]);
        il2::fast::set_active(o, true);
    }
}

bool ChallengeGame::take_down() {
    Challenge* runner = runner_.live();
    Challenge_Manager* m = manager_.live();
    if (!runner || !m || !il2::alive(runner->challengeDefinition().get()) || !il2::alive(m->CurrentChallengeDefinition().get())) return false;
    if (runner->IsRunning()) {
        standing_ = false;
        runner->AbandonChallenge();
        return true;
    }
    if (!std::exchange(standing_, false)) return false;
    runner->Reset();
    // The definition stays chosen, as after a challenge of one's own. Without one "return to menu" would leave him in the dark.
    return false;
}

Pose ChallengeGame::bay() {
    Challenge_Manager* m = manager_.live();
    if (!m) il2::fail("no challenge here");
    return il2::fast::pose(m->GetBayPlayerSPawn(m->CurrentChallengeDefinition()->bay()));
}

void ChallengeGame::show_clock(float elapsed) {
    Challenge_Manager* m = manager_.live();
    ChallengeDefinition* d = m ? m->CurrentChallengeDefinition().get() : nullptr;
    if (!d || !il2::alive(m->timerText().get())) return;
    char text[24];
    std::snprintf(text, sizeof text, "%.2f", double(std::max(float(d->targetTime()) - elapsed, 0.0f)));
    m->timerText()->set_text(text);
}

std::string ChallengeGame::title(std::string_view id) {
    std::string title = il2::to_utf8(::game::StringExtension::Title(id));
    // Without a translation the game gives the key back.
    return title.empty() || title == id ? std::string(id.substr(id.rfind('/') + 1)) : title;
}

void ChallengeGame::put_card_away() {
    Challenge_Manager* m = manager_.live();
    if (m && shows_card(m->scoreCard())) m->scoreCard()->DismissCard();
}

}  // namespace coop::ranges::glue
