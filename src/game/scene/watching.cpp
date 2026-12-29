#include "game/scene/watching.hpp"

#include <algorithm>
#include <cmath>

#include "base/log.hpp"
#include "base/mutation.hpp"

namespace coop::scene {

void Watching::choose(const Clock& clock, const Port::Haunt& me, std::span<const Friend> all) {
    const auto find = [&](rep::PeerId peer) -> const Friend* {
        for (const Friend& f : all)
            if (f.peer == peer) return &f;
        return nullptr;
    };
    if (me.next) {
        // The next one by his number, and with only one of them that one.
        const Friend* next = nullptr;
        for (int step = 1; step <= rep::kMaxPeers && !next; step++) {
            const Friend* f = find(rep::PeerId((int(whom_ == rep::kNoPeer ? 0 : whom_) + step) % rep::kMaxPeers));
            if (f && lives(*f)) next = f;
        }
        if (next) {
            whom_ = next->peer;
            alone_since_ = -1;
            chosen_ = pressed_ = true;
        }
        return;
    }
    const Friend* now = find(whom_);
    if (now && (lives(*now) || COOP_MUT("follows_the_dead"))) return void(alone_since_ = -1);
    if (alone_since_ < 0) alone_since_ = clock.awake;
    if (whom_ != rep::kNoPeer && clock.awake - alone_since_ < kLooksOut) return;
    const Friend* nearest = nullptr;
    for (const Friend& f : all)
        if (lives(f) && (!nearest || distance(f.feet, me.feet) < distance(nearest->feet, me.feet))) nearest = &f;
    if (!nearest) return;
    whom_ = nearest->peer;
    alone_since_ = -1;
    chosen_ = true;
}

/// He has to be brought along.
bool Watching::wants(const Clock& clock, const Port::Haunt& me, const Friend& he, Port& port) {
    if (clock.awake - looked_at_ >= kLook) {
        looked_at_ = clock.awake;
        sees_ = port.sees(me.eyes, he.eyes);
    }
    const float apart = distance(he.feet, me.feet), up = std::fabs(he.feet.y - me.feet.y);
    other_floor_ = up > kFloor ? other_floor_ + clock.step : 0;
    no_sight_ = !sees_ && apart > kNear ? no_sight_ + clock.step : 0;
    if (chosen_ && !pressed_ && sees_ && apart <= kFar && up <= kFloor && !COOP_MUT("dark_without_a_reason")) chosen_ = false, settled_ = true;
    return chosen_ || apart > kFar || other_floor_ >= kStays || no_sight_ >= kStays;
}

/// First the place, then the dark: without a place nothing happens, and nobody sees it go dark for nothing.
void Watching::bring(const Clock& clock, const Port::Haunt& me, const Friend* he, bool falls, Port& port) {
    if (clock.awake < try_at_) return;
    try_at_ = clock.awake + kAgain;
    std::optional<Pose> place = he && he->can_be_joined ? port.room_beside(he->feet, he->eyes, he->yaw) : std::nullopt;
    if (falls && !place && has_stood_) place = stood_;
    if (place && !falls && distance(place->p, me.feet) < kNoMove) {
        chosen_ = pressed_ = false;  // he stands there already
        settled_ = true;
        if (!COOP_MUT("dark_without_a_place")) return;
    }
    if (!place) {
        if (COOP_MUT("dark_without_a_place")) port.carry({me.feet, {}});
        return;
    }
    port.carry(*place);
    brought_at_ = clock.awake;
    chosen_ = pressed_ = false;
    settled_ = true;
    other_floor_ = no_sight_ = in_the_air_ = 0;
    looked_at_ = clock.awake;
    sees_ = true;
}

void Watching::update(const Clock& clock, const Situation& s, Port& port) {
    const std::optional<Port::Haunt> me = s.haunts ? port.haunt() : std::nullopt;
    if (!me) return stop();
    if (!haunts_) COOP_INFO("scene: my player watches");
    haunts_ = true;

    std::array<Friend, size_t(rep::kMaxPeers)> all;
    size_t count = 0;
    for (rep::PeerId p = 0; p < rep::kMaxPeers; p++)
        if (const auto f = port.friend_of(p)) {
            silent_[p] = f->silent ? silent_[p] + clock.step : 0;
            all[count++] = *f;
        }
    choose(clock, *me, {all.data(), count});
    if (me->is_carried) return void(in_the_air_ = 0);

    if (me->on_his_feet) {
        in_the_air_ = 0;
        if (!s.unseen) stood_ = {me->feet, axis_angle({0, 1, 0}, me->yaw)}, has_stood_ = true;
    } else if (!me->teleports) {
        in_the_air_ += clock.step * s.speed;
    }
    const auto he = std::find_if(all.begin(), all.begin() + std::ptrdiff_t(count), [&](const Friend& f) { return f.peer == whom_ && (lives(f) || COOP_MUT("follows_the_dead")); });
    const Friend* friend_there = he != all.begin() + std::ptrdiff_t(count) ? &*he : nullptr;
    if (in_the_air_ >= kFalls && !COOP_MUT("falls_for_ever")) return bring(clock, *me, friend_there, true, port);
    if (!friend_there || !friend_there->can_be_joined) return;
    if (!wants(clock, *me, *friend_there, port)) return;
    if (me->teleports || me->in_menu) return;
    if (clock.awake - brought_at_ < kPause && !COOP_MUT("carried_round_and_round")) return;
    bring(clock, *me, friend_there, false, port);
}

}  // namespace coop::scene
