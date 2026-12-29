#include "game/enemies/players.hpp"

#include <algorithm>

#include "base/mutation.hpp"

namespace coop::enemies {

using rep::kMaxPeers;
using rep::PeerId;

namespace {
constexpr double kTellEvery = 0.045;  // the game writes its own player down 20 times a second
/// Whoever shoots at him reads his head in every frame without asking whether he still exists
/// (SosigBehavior.CombatContext), until at one of his next thoughts he turns to something else. That takes less than a
/// second; this is ten seconds at 72 frames, and still four at 180.
constexpr int kFramesUntilGone = 720;
}  // namespace

void Retired::add(std::unique_ptr<AiBody> body) {
    if (!body) return;
    body->retire();
    bodies_.push_back({std::move(body), 0});
}

void Retired::update() {
    std::erase_if(bodies_, [](One& one) { return ++one.frames >= (COOP_MUT("ai_body_goes_at_once") ? 1 : kFramesUntilGone); });
}

void Players::retire(One& one) {
    retired_.add(std::move(one.body));
    one = {};
}

void Players::update(PeerId self, std::span<const PlayerNow, kMaxPeers> now, Rules rules, double time) {
    self_ = self;
    retired_.update();

    for (PeerId p = 0; p < kMaxPeers; p++) {
        const PlayerNow& player = now[p];
        const bool present = player.here && player.alive && !player.silent;
        eyes_[p] = player.eyes.p;
        counts_[p] = present;

        if (p == self) {
            // The game knows no dead player who comes back while the others go on: his killers would go on shooting.
            const bool neutral = rules.host && rules.shared && player.here && !present;
            if (neutral != own_neutral_ && !COOP_MUT("own_player_stays_target")) world_.set_own_neutral(own_neutral_ = neutral);
            // This number was somebody else's: without a session everybody is number 0.
            if (ones_[p].body && !COOP_MUT("host_stays_after_the_session")) retire(ones_[p]);
            continue;
        }
        One& one = ones_[p];
        if (!player.here) {
            retire(one);
            continue;
        }
        if (!one.body) {
            if (time < one.retry_at) continue;
            one.retry_at = time + one.pause;
            one.pause = std::min(one.pause * 2, 16.0);
            one.body = world_.make(p, player.eyes);
            if (!one.body) continue;
            // Until something else is said nobody sees him.
            one.visible = false;
            one.neutral = false;
            one.body->set_visible(false);
            one.armed = {};
            one.told_at = time;
        }
        if (finite(player.eyes)) {
            const bool tell = time - one.told_at >= kTellEvery;
            if (tell || !COOP_MUT("head_moves_in_steps")) one.body->move(player.eyes, tell);
            if (tell) one.told_at = time;
        }
        // On a client nobody thinks but the people of the hub, and those are not his business.
        const bool seen = rules.host && rules.shared && present && !player.ghost;
        const bool neutral = rules.host && !present;
        if (seen != one.visible) one.body->set_visible(one.visible = seen);
        if (neutral != one.neutral) one.body->set_neutral(one.neutral = neutral);
        if (rules.host && player.armed != one.armed) one.body->arm(one.armed = player.armed);
    }
}

bool Players::busy() const {
    return !retired_.empty() || own_neutral_ || std::ranges::any_of(ones_, [](const One& one) { return one.body != nullptr; });
}

void Players::scene_leaving() {
    for (One& one : ones_) retire(one);
    retired_.clear();
    own_neutral_ = false;  // the entity goes with its player
    counts_ = {};
}

AiBody* Players::body(PeerId p) const { return p < kMaxPeers ? ones_[p].body.get() : nullptr; }

int Players::seen() const {
    return int(std::ranges::count_if(ones_, [](const One& one) { return one.body && one.visible; }));
}

bool Players::anybody_near(Vec3 at, float range, bool others_only) const {
    for (PeerId p = 0; p < kMaxPeers; p++)
        if (counts_[p] && !(others_only && p == self_) && distance(eyes_[p], at) <= range) return true;
    return false;
}

}  // namespace coop::enemies
