// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Damage/DamageSummary.hpp"
#include "gen/Footlong/Challenge.hpp"
#include "gen/Footlong/ChallengeDefinition.hpp"
#include "gen/Footlong/ChallengeScene.hpp"
#include "gen/Footlong/ChallengeScene_delayedChallengeStart_d11.hpp"
#include "gen/Footlong/ChallengeSelectionPanel.hpp"
#include "gen/Footlong/ChallengeSelectionPanel_delayedFill_d32.hpp"
#include "gen/Footlong/Challenge_Manager.hpp"
#include "gen/Footlong/Challenge_Manager_delayedTeleport_d74.hpp"
#include "gen/Footlong/ChallengesHelper.hpp"
#include "gen/Footlong/ConfigurableRespawningBullseye.hpp"
#include "gen/Footlong/HitSummary.hpp"
#include "gen/Footlong/Items.hpp"
#include "gen/Footlong/ObjectSerialization.hpp"
#include "gen/Footlong/ObjectSerialization_RestoreScene_d7.hpp"
#include "gen/Footlong/PracticalChallengeHandPanel.hpp"
#include "gen/Footlong/PracticalShootingChallenge.hpp"
#include "gen/Footlong/SL_Lesson.hpp"
#include "gen/Footlong/SavedSceneState.hpp"
#include "gen/Footlong/SceneSettings.hpp"
#include "gen/Footlong/SimpleGunSpawner_Hub.hpp"
#include "gen/Footlong/SimpleItemSpawner.hpp"
#include "gen/Footlong/Storable.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/il2.hpp"

#include "game/ranges/glue/hooks.hpp"

#include <type_traits>
#include <utility>

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/applying.hpp"
#include "mod/module.hpp"

namespace coop::ranges::glue {

using il2::Flow;
using il2::Hook;
using items::Origin;
using ::game::Challenge;
using ::game::Challenge_Manager;
using ::game::ChallengeDefinition;
using ::game::ConfigurableRespawningBullseye;
using ::game::PracticalShootingChallenge;

namespace {

bool with_others() { return mod::app::role() != mod::app::Role::None; }

/// Takes the same arguments as `f`, no others: by them the hook sees what is wanted.
template <class F>
auto in(Part& part, F f) {
    return [&part, f = std::move(f)](auto&... args)
               requires std::is_invocable_v<const F&, decltype(args)...>
    { run(part, part.title, [&] { f(args...); }); };
}

}  // namespace

template <class M, class F>
void Hooks::before(Part& part, F f) {
    Hook<M>::before(whole_, in(part, std::move(f)));
}

template <class M, class F>
void Hooks::after(Part& part, F f) {
    Hook<M>::after(whole_, in(part, std::move(f)));
}

void Hooks::install() {
    // One after the other: what this game does not have must not keep the rest away.
    install_deaths();
    install_kit();
    install_scenery();
    install_starts();
    install_lessons();
    install_challenge();
    install_course();
}

void Hooks::frame() {
    making_.close();
    if (setting_up_) core_.course_sets_up(setting_up_ = false);
}

/// What such a one has put out then belongs to nobody (its mark says so in the hub). The host's is for everybody, and a guest's is
/// one too many. It can be more than one: the next comes as soon as the last has rolled away.
void Hooks::look_at_dispensers() {
    // Without the items nothing has an entity. When they come back they do the same by themselves (Hooks::look_around there).
    if (!mod::app::works("items") && !COOP_MUT("dispensers_without_the_items")) return;
    run(parts_.scenery, "what the dispensers have put out meanwhile", [&] {
        for (::game::SimpleItemSpawner* s : *il2::find_objects<::game::SimpleItemSpawner>()) {
            if (!s->respawn() || !s->spawnedItems().get()) continue;
            for (::game::GameObject* thing : *s->spawnedItems()) {
                if (!il2::alive(thing) || items::entity_of(thing) != rep::kNoEntity) continue;
                if (COOP_MUT("only_the_last_one_is_looked_at") && thing != s->lastSpawnedItem().get()) continue;
                if (mod::app::is_host()) {
                    items::release(thing);
                    continue;
                }
                // One that he has taken is his, in his hand as well as in a bag that lies somewhere.
                auto* storable = il2::get_component<::game::Storable>(thing);
                const bool his = items::carried_by_me(thing) || (storable && storable->inStorage());
                if (!his || COOP_MUT("dispensers_take_it_out_of_his_hand")) il2::destroy(thing);
            }
        }
    });
}

// ---- death. Both handlers throw when nothing is chosen: Player.Died and Player.CoroutineReset end there, and the player
// stays dead, or in the dark. What they do for a challenge that runs is right.

void Hooks::install_deaths() {
    Part& deaths = parts_.deaths;
    run(deaths, "hook Challenge_Manager.OnPlayerDie", [&] {
        before<Challenge_Manager::M::OnPlayerDie>(deaths, [this](Challenge_Manager* m, const ::game::DamageSummary&, Flow<void>& flow) {
            if (!core_.player_died(port_.challenges.chosen(m))) flow.skip();
        });
    });
    run(deaths, "hook Challenge_Manager.ResetPlayer", [&] {
        before<Challenge_Manager::M::ResetPlayer>(deaths, [this](Challenge_Manager* m, Flow<void>& flow) {
            if (!core_.player_reset(port_.challenges.chosen(m))) flow.skip();
        });
    });
}

// ---- the kit of a course

void Hooks::install_kit() {
    Part& kit = parts_.kit;
    // Without the sweep in hand the others are not needed.
    run(kit, "hook PracticalShootingChallenge.ResetPlayerKit", [&] {
        before<PracticalShootingChallenge::M::ResetPlayerKit>(kit, [this](PracticalShootingChallenge* course, Flow<void>& flow) {
            if (core_.kit_reset(port_.courses.in_use(course))) return;
            course->currentKitItems() = nullptr;
            flow.skip();
        });
        before<PracticalShootingChallenge::M::Setup>(kit, [this](PracticalShootingChallenge* course, i32&) {
            port_.courses.sets_up(course, core_.who() != Who::Alone);
            core_.course_sets_up(setting_up_ = true);
        });
        after<PracticalShootingChallenge::M::Setup>(kit, [this](PracticalShootingChallenge* course, i32&) {
            core_.course_sets_up(setting_up_ = false);
            port_.courses.was_set_up(course);
        });
        after<PracticalShootingChallenge::M::GiveKit>(kit, [this](PracticalShootingChallenge* course) {
            port_.courses.kit_given();
            core_.kit_given(port_.belongings.after_kit(course));
        });
        // After a course all fifteen are told to go, one after the other, and the first one opens his hands already.
        before<PracticalShootingChallenge::M::DisableChallenge>(kit, [this](PracticalShootingChallenge* course) {
            // The same when this scene begins: what he has come with falls down before his feet, also alone. At a guest's it would be taken
            // for a thing of the scene, of which the host has one as well, and go.
            if (core_.who() == Who::Guest && port_.courses.being_built() && !COOP_MUT("what_he_brings_is_the_scenes")) port_.he_has_brought_this();
            if (port_.courses.goes(course)) core_.course_goes();
        });
        after<PracticalShootingChallenge::M::DisableChallenge>(kit, [this](PracticalShootingChallenge* course) { port_.courses.has_gone(course); });
    });
}

// ---- a course of several. What stands at a guest for the host's sake is neither begun nor judged there, also for the moment after the
// session in which it still stands.

void Hooks::install_course() {
    Part& course = parts_.course;
    // All or nothing: without one of them the host shoots for himself.
    course.fits = parts_.kit.feature.on() && run(course, "hook the courses", [&] {
        before<::game::PracticalChallengeHandPanel::M::Update>(course, [this](::game::PracticalChallengeHandPanel* panel, Flow<void>& flow) {
            if (panel->requiresBothHands() && core_.who() == Who::Guest && !COOP_MUT("a_guest_lets_the_barrier_down")) flow.skip();
        });
        before<PracticalShootingChallenge::M::ScoreEval>(course, [this](PracticalShootingChallenge* it, Flow<void>& flow) {
            if (core_.course_borrowed()) {
                if (!port_.courses.judging() && !COOP_MUT("ends_at_the_guest")) flow.skip();
            } else if (!core_.course_may_end()) {
                // EndChallenge adds it to what its scene has before it says that it is over.
                if (!COOP_MUT("the_last_result_is_added")) it->hitFactor() = 0;
                flow.skip();
            } else {
                port_.courses.needs_a_time(it);
            }
        });
        // EndChallenge itself cannot be hooked. What it does besides writes texts on a card that nobody sees.
        before<::game::ChallengeScene::M::CompleteChallenge>(course, [this](::game::ChallengeScene*, float&, float&, Flow<void>& flow) {
            if (COOP_MUT("ends_at_the_guest")) return;
            if (core_.course_borrowed()) core_.course_ends_here();
            else if (core_.course_may_end()) return;
            flow.skip();
        });
    });
    if (!course.fits) course.feature.set_on(false);
    // One that was chosen in the other range is set up when this scene stands. The game makes the walk of its player to it and forgets to start
    // it: he would stay in the lobby, and the others would stand in the start room without him until it is called off.
    run(course, "hook the way to a course", [&] {
        using Begins = ::game::ChallengeScene_delayedChallengeStart_d11;
        before<Begins::M::MoveNext>(course, [this](Begins* it) {
            const auto chosen = ::game::ChallengesHelper::I()->challengeToRun().get();
            comes_along_ = it->_1_state() == 1 && core_.who() == Who::Host && il2::alive(chosen) && chosen->isIpsec();
        });
        after<Begins::M::MoveNext>(course, [this](Begins* it, bool&) {
            if (!std::exchange(comes_along_, false) || COOP_MUT("stays_in_the_lobby")) return;
            ::game::Challenge_Manager* m = it->_4_this()->ChallengeManager();
            m->StartCoroutine(m->TeleportPlayerToChallengeStart());
        });
    });
    // "Return To Menu" of the wrist menu and of the pause menu: black, up, and what he had before the course is on him again. The game does not
    // know what a guest had, but it is just as dark for him.
    run(course, "hook the way up", [&] {
        using GoesUp = ::game::Challenge_Manager_delayedTeleport_d74;
        before<GoesUp::M::MoveNext>(course, [this](GoesUp* it) { up_there_ = it->_1_state() == 2; });
        after<GoesUp::M::MoveNext>(course, [this](GoesUp*, bool&) {
            if (std::exchange(up_there_, false)) core_.gone_up();
        });
    });
}

// ---- what a scene puts out

void Hooks::install_scenery() {
    Part& scenery = parts_.scenery;
    run(scenery, "hook SceneSettings.LoadDefaultScenario", [&] {
        before<::game::SceneSettings::M::LoadDefaultScenario>(scenery, [this](::game::SceneSettings*, Flow<void>& flow) {
            if (!core_.may(Wish::Scenario)) flow.skip();
        });
    });
    run(scenery, "hook ObjectSerialization.RestoreScene", [&] {
        using Things = il2::Array<::game::GameObject*>;
        before<::game::ObjectSerialization::M::RestoreScene>(scenery, [this](::game::SavedSceneState*& scene, Flow<::game::Awaitable_1<Things*>*>& flow) {
            if (core_.may(Wish::SavedScene)) return;
            // The callers wait for the answer, so there has to be one. A saved scene that belongs nowhere is refused by the
            // game itself, before it touches anything. Only a scene without settings would take it.
            if (il2::alive(::game::SceneSettings::_current().get())) scene = ::game::SavedSceneState::New();
            else flow.skip(nullptr);
        });
        // The things come a frame later, from the second step of the coroutine.
        using Step = ::game::ObjectSerialization_RestoreScene_d7;
        before<Step::M::MoveNext>(scenery, [this](Step*) { making_.begin(Origin::World); });
        after<Step::M::MoveNext>(scenery, [this](Step*) { making_.end(); });
    });
    run(scenery, "hook SimpleGunSpawner_Hub.SpawnGun", [&] {
        using Dispenser = ::game::SimpleGunSpawner_Hub;
        before<Dispenser::M::SpawnGun>(scenery, [this](Dispenser*, Flow<void>& flow) {
            making_.begin(Origin::World);
            if (!core_.may(Wish::Dispense)) flow.skip();
        });
        after<Dispenser::M::SpawnGun>(scenery, [this](Dispenser*) { making_.end(); });
    });
    run(scenery, "hook SimpleItemSpawner.SpawnItem", [&] {
        // Those that do not fill themselves up answer a button or a quest: the player's own.
        using Dispenser = ::game::SimpleItemSpawner;
        before<Dispenser::M::SpawnItem>(scenery, [this](Dispenser* s, Flow<void>& flow) {
            if (!s->respawn()) return;
            making_.begin(Origin::World);
            if (!core_.may(Wish::Dispense)) flow.skip();
        });
        after<Dispenser::M::SpawnItem>(scenery, [this](Dispenser* s) {
            if (s->respawn()) making_.end();
        });
    });
    run(scenery, "hook SimpleItemSpawner.Update", [&] {
        // It puts out the next one when the last one is far enough away, and what stands here for one in the hand of a guest stays where he took it up.
        using Dispenser = ::game::SimpleItemSpawner;
        before<Dispenser::M::Update>(scenery, [](Dispenser* s, Flow<void>&) {
            if (!s->respawn() || COOP_MUT("a_guest_has_the_last_one_for_good")) return;
            ::game::GameObject* last = s->lastSpawnedItem();
            ::game::Transform* place = s->spawnPoint();
            const auto hand = il2::alive(last) && il2::alive(place) ? items::in_a_friends_hand(last) : std::nullopt;
            if (hand && distance(hand->p, il2::fast::position(place)) > s->distanceFromSpawnToRespawn()) s->lastSpawnedItem() = nullptr;
        });
    });
    run(scenery, "hook ChallengeSelectionPanel.delayedFill", [&] {
        // The kit of a course, to be looked at on its panel: real things.
        using Fill = ::game::ChallengeSelectionPanel_delayedFill_d32;
        before<Fill::M::MoveNext>(scenery, [this](Fill*) { making_.begin(Origin::OnShow); });
        after<Fill::M::MoveNext>(scenery, [this](Fill*) { making_.end(); });
    });
}

// ---- who may start a challenge. Stopped where he presses: later the game has changed something already.

void Hooks::install_starts() {
    Part& scenery = parts_.scenery;
    const auto may_start = [this](ChallengeDefinition* d) { return core_.may(il2::alive(d) && d->isIpsec() ? Wish::Course : Wish::Timed); };
    run(scenery, "hook ChallengeSelectionPanel.StartChallenge", [&] {
        before<::game::ChallengeSelectionPanel::M::StartChallenge>(scenery, [may_start](::game::ChallengeSelectionPanel* p, Flow<void>& flow) {
            if (!may_start(p->_challenge())) flow.skip();
        });
    });
    run(scenery, "hook Challenge_Manager.StartChallenge", [&] {
        before<Challenge_Manager::M::StartChallenge_void>(scenery, [may_start](Challenge_Manager* m, Flow<void>& flow) {
            ChallengeDefinition* d = m->CurrentChallengeDefinition();
            if (!may_start(d)) return flow.skip();
            // After each result the game waits for the card to be put away, and "Retry" does not end that. With two of them waiting the first
            // gives him his things back, and the second opens his hands in the same moment. "Retry" comes through here too.
            if (with_others() && il2::alive(d) && d->isIpsec() && !COOP_MUT("two_wait_for_the_card")) m->StopAllCoroutines();
        });
    });
    run(scenery, "hook Challenge_Manager.RestartCurrentChallenge", [&] {
        // "Retry", the pause menu and the wrist menu. It starts anew before it comes to StartChallenge.
        before<Challenge_Manager::M::RestartCurrentChallenge>(scenery, [may_start](Challenge_Manager* m, Flow<void>& flow) {
            if (!may_start(m->CurrentChallengeDefinition())) flow.skip();
        });
    });
}

// ---- lessons

void Hooks::install_lessons() {
    run(parts_.lessons, "hook SL_Lesson.ExitLesson", [&] {
        // At every death SL_Manager ends the lesson that is chosen, also when it has never begun. It would "give back" settings
        // that it has not taken down, and the one about teleporting writes them to the disk.
        before<::game::SL_Lesson::M::ExitLesson>(parts_.lessons, [](::game::SL_Lesson* lesson, Flow<void>& flow) {
            if (with_others() && !Lessons::begun(lesson)) flow.skip();
        });
    });
}

// ---- the timed challenge

void Hooks::install_challenge() {
    Part& challenge = parts_.challenge;
    // All or nothing: without one of them the host plays for himself.
    challenge.fits = run(challenge, "hook the timed challenge", [&] {
        before<ConfigurableRespawningBullseye::M::OnHit>(challenge, [this](ConfigurableRespawningBullseye* target, const ::game::HitSummary& hit) {
            if (mod::app::role() != mod::app::Role::Client || game::Applying::active() || target->targetCompleted()) return;
            const int number = port_.challenges.number_of(target);
            if (number < 0) return;  // of a lesson
            // All that is sent is one point: the shipped challenges judge a load of shot by its middle too.
            const Vec3 at = hit.AveragePoint - il2::fast::position(target->get_transform());
            if (finite(at)) core_.challenge_target_struck(number, at);
        });
        before<Challenge_Manager::M::CompleteChallenge>(challenge, [this](Challenge_Manager* m, il2::String*&, float&, float& time, float& total, float&, float&, Flow<void>& flow) {
            // The net behind the other two: no save, no medal, no experience for what is the host's.
            if (core_.course_borrowed() && !COOP_MUT("ends_at_the_guest")) return flow.skip();
            core_.challenge_ended(port_.challenges.completed(m, time, total), port_.challenges.of_a_course(m));
        });
        before<Challenge_Manager::M::FailChallenge>(challenge, [this](Challenge_Manager* m, il2::String*&) { core_.challenge_ended({}, port_.challenges.of_a_course(m)); });
        before<Challenge::M::ClearSpawnedItems>(challenge, [](Challenge* runner, bool&) {
            // What somebody else has by now stays with him.
            if (!with_others() || !runner->SpawnedItems().get()) return;
            for (il2::Ref<::game::GameObject>& thing : *runner->SpawnedItems())
                if (il2::alive(thing.get()) && !items::mine(thing.get())) thing = nullptr;
        });
        before<::game::Items::M::SpawnItem_ItemDef_Vector3_Quaternion>(challenge, [this](::game::ItemDef*&, Vec3& at, Quat&) {
            if (!port_.challenges.giving_out()) return;
            at = core_.give_out_at(port_.challenges.bay(), at);
        });
    });
    if (!challenge.fits) challenge.feature.set_on(false);
}

}  // namespace coop::ranges::glue
