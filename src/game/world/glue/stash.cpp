#include "gen/Footlong/InVentO.hpp"
#include "gen/Footlong/Volume.hpp"
#include "gen/UnityEngine.AnimationModule/Animator.hpp"

#include "game/world/glue/stash.hpp"

#include "base/mutation.hpp"
#include "game/bodies/bodies.hpp"
#include "mod/module.hpp"

namespace coop::world::glue {

namespace g = ::game;
namespace app = mod::app;

namespace {

constexpr float kShuts = 1;  // of InVentO.Update: metres outside of the space in which it opens

/// The game tells its animator only when it opens or shuts for my player.
void put(g::InVentO* stash, bool open) {
    static const i32 name = g::Animator::StringToHash("Open");
    if (g::Animator* animator = stash->animator(); il2::alive(animator)) animator->SetBool(name, open);
}

}  // namespace

void Shutters::look(g::InVentO* stash) {
    if (app::role() == app::Role::None || COOP_MUT("shutters_are_private")) return;
    const std::span<const bodies::RemotePlayer> others = bodies::others();
    if (others.empty() && held_.empty()) return;
    g::Volume* room = stash->openVolume();
    if (!il2::alive(room)) return;
    const auto known = std::ranges::find_if(held_, [&](const Shutter& s) { return s.stash.get() == stash; });
    const u32 before = known == held_.end() ? 0 : known->there;
    u32 there = 0;
    for (const bodies::RemotePlayer& he : others) {
        // Not whether his body is seen: in his own game his head stays where he has died until he is up again, and his shelf stays out with what lies on it.
        if (!he.here) continue;
        const u32 bit = 1u << he.peer;
        if (before & bit ? room->DistanceToPoint(he.eyes.p) < kShuts || COOP_MUT("shutters_never_shut") : room->ContainsPoint(he.eyes.p)) there |= bit;
    }
    if (!there && !before) return;
    // Also while nothing changes: when my player goes the game has just shut it.
    put(stash, there || stash->open());
    if (known == held_.end()) held_.push_back({stash, there});
    else if (there) known->there = there;
    else held_.erase(known);
}

void Shutters::give_back() {
    for (const Shutter& s : held_)
        if (g::InVentO* stash = s.stash.live(); stash && !COOP_MUT("shutters_stay_open")) put(stash, stash->open());
    held_.clear();
}

}  // namespace coop::world::glue
