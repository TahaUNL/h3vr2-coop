#include "gen/Footlong/Audio.hpp"
#include "gen/Footlong/BoolTimer.hpp"
#include "gen/Footlong/Door.hpp"
#include "gen/Footlong/Facility.hpp"
#include "gen/Footlong/FacilityScore.hpp"
#include "gen/Footlong/FacilityScoreTracker.hpp"
#include "gen/FMODUnity/EventReference.hpp"
#include "gen/Footlong/IPlayingSound.hpp"
#include "gen/Footlong/ItemDestroyerGate.hpp"
#include "gen/Footlong/LocomotionController.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/SecuritySystem.hpp"
#include "gen/Footlong/Volume.hpp"
#include "gen/UnityEngine.CoreModule/Bounds.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/LayerMask.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/Collider.hpp"
#include "gen/UnityEngine.PhysicsModule/Physics.hpp"
#include "gen/UnityEngine.PhysicsModule/QueryTriggerInteraction.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"

#include "game/world/glue/security.hpp"

#include <bit>

#include "game/items/items.hpp"
#include "game/local_player.hpp"

namespace coop::world::glue {

namespace g = ::game;

// ---- alarm

namespace {

il2::Nullable<Vec3> place_of(bool has_position, Vec3 position) {
    return has_position ? il2::Nullable<Vec3>(position) : il2::Nullable<Vec3>();
}

}  // namespace

AlarmPort::Alarm Siren::alarm() {
    AlarmPort::Alarm a;
    run(parts_.alarm, "read", [&] {
        auto* s = standing<g::SecuritySystem>();
        if (!s) return;
        a.there = true;
        a.active = s->alertActive();
        a.started = std::bit_cast<u32>(s->lastAlertStartTime());  // changes only when an alert was accepted
        if (const il2::Nullable<Vec3>& at = s->alertPosition()) {
            a.has_position = true;
            a.position = at.value;
        }
        a.left = s->AlertTimer_backing();
    });
    return a;
}

void Siren::alert(bool has_position, Vec3 position) {
    run(parts_.alarm, "alert for somebody else", [&] {
        if (auto* s = standing<g::SecuritySystem>()) s->Alert(place_of(has_position, position));
    });
}

void Siren::show(bool has_position, Vec3 position) {
    run(parts_.alarm, "show", [&] {
        auto* s = standing<g::SecuritySystem>();
        if (!s) return;
        if (!COOP_MUT("a_shown_alarm_waits")) s->lastAlertStartTime() = -100;  // it takes no alert within five seconds of the last one. The host has decided that
        s->Alert(place_of(has_position, position));
    });
}

void Siren::set_left(float seconds) {
    run(parts_.alarm, "time left", [&] {
        if (auto* s = standing<g::SecuritySystem>()) s->AlertTimer_backing() = seconds;
    });
}

void Siren::end() {
    run(parts_.alarm, "end", [&] {
        if (auto* s = standing<g::SecuritySystem>()) s->CancelAlert();
    });
}

/// What FacilityScoreTracker does when it hears of one. Nobody else is to hear of it: statistics and work orders are of the one who has tripped it.
bool Siren::note() {
    bool done = false;
    run(parts_.alarm, "of the level", [&] {
        auto* level = standing<g::Facility>();
        g::FacilityScoreTracker* score = level ? level->scoreTracker().get() : nullptr;
        if (!il2::alive(score) || !score->Score_backing() || COOP_MUT("the_score_hears_of_no_alarm")) return;
        score->Score_backing()->securityAlert() = true;
        done = true;
    });
    return done;
}

void Siren::guest(bool is) {
    if (is == borrowed_ || COOP_MUT("guests_send_enemies")) return;
    run(parts_.alarm, is ? "without enemies" : "with enemies again", [&] {
        auto* s = standing<g::SecuritySystem>();
        if (!s) return;
        if (is) sends_enemies_ = std::exchange(s->dispatchSosigsOnAlert(), false);
        else s->dispatchSosigsOnAlert() = sends_enemies_;
        borrowed_ = is;
    });
}

// ---- gate

void Gates::scene_stands() {
    gates_.clear();
    for (size_t i = 0; i < things_.all().size(); i++)
        if (things_.all()[i].cls == Class::Airlock) gates_.push_back(int(i));
}

g::ItemDestroyerGate* Gates::gate(int number) {
    Thing* t = things_.get(number);
    return t && t->cls == Class::Airlock && il2::alive(t->it.get()) ? static_cast<g::ItemDestroyerGate*>(t->it.get()) : nullptr;
}

int Gates::number_of(g::ItemDestroyerGate* one) {
    for (int number : gates_)
        if (gate(number) == one) return number;
    return -1;
}

AirlockPort::Doors Gates::doors(int number) {
    AirlockPort::Doors d;
    run(parts_.gate, "doors", [&] {
        g::ItemDestroyerGate* one = gate(number);
        if (!one) return;
        const g::Component *front = one->frontDoor().get(), *back = one->backDoor().get();
        for (size_t i = 0; i < things_.all().size(); i++) {
            const g::Component* it = things_.all()[i].it.get();
            if (things_.all()[i].cls != Class::Door) continue;
            if (it == front) d.front = int(i);
            if (it == back) d.back = int(i);
        }
    });
    return d;
}

bool Gates::inside(int number) {
    bool is = false;
    run(parts_.gate, "inside", [&] {
        g::ItemDestroyerGate* one = gate(number);
        const local::Player& me = local::player();
        if (!one || !me.there || !me.alive || distance_sq(me.eyes.p, things_.get(number)->at) > 400) return;
        g::Volume* room = one->interiorVolume();
        is = il2::alive(room) && room->ContainsPoint(me.eyes.p);
    });
    return is;
}

bool Gates::cleaning(int number) {
    g::ItemDestroyerGate* one = gate(number);
    return one && one->destroying() && !shown_.contains(number);
}

/// What its Update does when it finds my player behind the front door.
void Gates::begin(g::ItemDestroyerGate* one, bool only_shown) {
    const bool running = one->destroying();
    one->destroyAnim() = 0;
    one->destroying() = true;
    one->hasDestroyed() = only_shown;  // then it takes nothing away
    if (running) return;
    if (il2::alive(one->destroyerGlow().get())) one->destroyerGlow()->SetActive(true);
    if (auto* audio = standing<g::Audio>()) one->destroyerSoundPlaying() = audio->PlaySound(one->destroyerSound(), one->destroyer());
}

void Gates::clean(int number) {
    run(parts_.gate, "clean my player", [&] {
        g::ItemDestroyerGate* one = gate(number);
        g::Player* player = local::rig();
        if (!one || !player) return;
        shown_.erase(number);
        begin(one, false);
        if (g::LocomotionController* legs = player->_locomotionController(); il2::alive(legs)) legs->disableTeleporting().Set(0.5f);
    });
}

void Gates::show_cleaning(int number) {
    run(parts_.gate, "show that somebody is cleaned", [&] {
        g::ItemDestroyerGate* one = gate(number);
        if (!one || one->destroying()) return;
        begin(one, true);
        shown_.insert(number);
    });
}

void Gates::wait(int number, float seconds) {
    run(parts_.gate, "wait", [&] {
        if (g::ItemDestroyerGate* one = gate(number)) one->insideCheckCooldown().Set(seconds);
    });
}

bool Gates::may_update(g::ItemDestroyerGate* one) {
    if (shown_.empty() || COOP_MUT("a_shown_gate_opens_the_way_out")) return true;
    const int number = number_of(one);
    if (!shown_.contains(number)) return true;
    if (one->destroying() && one->destroyAnim() + il2::fast::delta_time() / one->destroyDuration() < 1) return true;
    // The last step of the game opens the back door: that is up to the machine of the one who is in it.
    shown_.erase(number);
    one->destroying() = false;
    if (il2::alive(one->destroyerGlow().get())) one->destroyerGlow()->SetActive(false);
    if (g::IPlayingSound* sound = one->destroyerSoundPlaying()) sound->Stop();
    if (il2::alive(one->destroyer().get())) il2::fast::set_local_position(one->destroyer(), {});
    return false;
}

void Gates::update() {
    for (int number : gates_) {
        if (!cleaning(number) || gate(number)->hasDestroyed() || COOP_MUT("what_lies_in_the_gate_is_not_asked_for")) continue;
        run(parts_.gate, "take what lies in it", [&] {
            g::ItemDestroyerGate* one = gate(number);
            g::Volume* room = one->destroyItemsVolume();
            if (!il2::alive(room)) return;
            // The same box as in DestroyItems, which comes a quarter of the way through.
            g::Transform* at = room->get_transform();
            const g::Bounds box = room->boxBounds();
            for (g::Collider* c : *g::Physics::OverlapBox(at->TransformPoint(box.m_Center), scale(box.m_Extents, il2::fast::lossy_scale(at)), il2::fast::rotation(at), g::LayerMask::op_Implicit(one->destroyItemsMask()),
                                                          g::QueryTriggerInteraction::Ignore)) {
                g::Rigidbody* body = c->get_attachedRigidbody();
                if (il2::alive(body) && !items::mine(body)) items::secure(body->get_gameObject());
            }
        });
    }
}

}  // namespace coop::world::glue
