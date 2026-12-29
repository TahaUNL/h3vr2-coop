// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.System/ExternalReference_1.hpp"
#include "gen/Footlong/AIManager.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigBody_EBodyState.hpp"
#include "gen/Footlong/SosigExtruder.hpp"
#include "gen/Footlong/SosigExtruder_SosigExtrudeState.hpp"
#include "gen/Footlong/SosigHands.hpp"
#include "gen/Footlong/SosigLink.hpp"
#include "gen/Footlong/SosigNPCSpawner.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/fast.hpp"

#include "game/enemies/glue/own_people.hpp"

#include <algorithm>

#include "base/mutation.hpp"
#include "game/applying.hpp"
#include "game/enemies/enemies.hpp"
#include "game/enemies/glue/common.hpp"
#include "game/enemies/glue/listeners.hpp"
#include "game/scene/scene.hpp"

namespace coop::enemies::glue {

namespace {

using Place = ::game::SosigNPCSpawner;

/// f(place) for every one that is still there. One whose object was switched off is in the list as well.
template <class F>
void each_place(F&& f) {
    auto* all = Place::All().get();
    for (i32 i = 0; all && i < all->size(); i++)
        if (Place* place = (*all)[i]; il2::alive(place)) f(place);
}

bool switched_on(Place* place) { return place->get_isActiveAndEnabled(); }

bool comes_out_of_a_tube(const ::game::Sosig* he) {
    auto* all = ::game::SosigExtruder::All().get();
    for (i32 i = 0; all && i < all->size(); i++)
        if (::game::SosigExtruder* tube = (*all)[i]; il2::alive(tube) && tube->sosigState().active && tube->sosigState().sosig.get() == he) return true;
    return false;
}

}  // namespace

bool in_the_hub() { return scene::current().kind == scene::Kind::Hub; }

i32 OwnPeople::seed_of(Place* place) { return seed_of_person(il2::to_utf8(place->identity()._refId)); }

Place* OwnPeople::place_of(const ::game::Sosig* he) {
    Place* found = nullptr;
    each_place([&](Place* place) {
        if (place->Sosig_backing().get() == he) found = place;
    });
    return found;
}

void OwnPeople::look() {
    std::erase_if(all_, [](const auto& one) { return !one->place.live(); });
    each_place([this](Place* place) {
        if (std::ranges::any_of(all_, [place](const auto& one) { return one->place.get() == place; })) return;
        all_.push_back(std::make_shared<One>());
        all_.back()->place = place;
        all_.back()->seed = seed_of(place);
    });
}

std::shared_ptr<OwnPeople::One> OwnPeople::find(i32 seed) {
    const auto known = [&] {
        const auto it = std::ranges::find_if(all_, [seed](const auto& one) { return one->seed == seed && one->place.live() && switched_on(one->place); });
        return it == all_.end() ? nullptr : *it;
    };
    std::shared_ptr<One> one = known();
    if (!one) look(), one = known();
    if (!one) return nullptr;
    if (::game::Sosig* now = one->place->Sosig_backing(); one->he.get() != now) {
        one->he = now;
        one->touched = false;
    }
    return one;
}

::game::Sosig* OwnPeople::stands_there(One& one) {
    ::game::Sosig* he = one.he.live();
    auto* manager = standing<::game::AIManager>();
    if (!he || !manager || !manager->sosigs() || he->inGrinder() || comes_out_of_a_tube(he)) return nullptr;
    // His Start puts him into this list, and before that nothing of him may be touched.
    return manager->sosigs()->Contains(he) ? he : nullptr;
}

bool OwnPeople::alone_near(Vec3 at, float within) {
    bool near_ = false;
    each_place([&](Place* place) {
        ::game::Sosig* he = near_ ? nullptr : place->Sosig_backing().get();
        ::game::SosigBody* body = il2::alive(he) && !common_person(he) ? he->body().get() : nullptr;
        ::game::SosigLink* middle = il2::alive(body) ? body->get_CoreLink() : nullptr;
        near_ |= il2::alive(middle) && distance(il2::fast::position(middle->get_transform()), at) < within;
    });
    return near_;
}

void OwnPeople::missing(std::vector<EnemyInfo>& out) {
    each_place([&](Place* place) {
        ::game::Sosig* he = place->Sosig_backing();
        // Nobody: he was never made, because he has not been found. That is not for others to hear, or theirs would go.
        if ((!he && !COOP_MUT("whom_the_host_has_not_found_is_gone")) || il2::alive(he) || place->respawnOnDeath() || !switched_on(place)) return;
        // What is left of him still says whether a grinder had him: then he was freed and has left.
        if (he && he->inGrinder() && !COOP_MUT("who_has_left_is_dead")) return;
        EnemyInfo info;
        info.profile = il2::to_utf8(place->profile()._refId);
        info.seed = seed_of(place);
        info.person = true;
        out.push_back(std::move(info));
    });
}

bool OwnPeople::exchange(One& one, ::game::Sosig* old) {
    Place* place = one.place.live();
    if (!place || !switched_on(place)) return false;
    const game::Applying ours;
    // The next one stands there already, or is on his way through a tube.
    const bool next = place->Sosig_backing().get() != old || place->respawning();
    if (!next) {
        place->Sosig_backing() = nullptr;
        try_to("somebody else for a person", [&] { place->Spawn(); });
        if (!il2::alive(place->Sosig_backing().get())) {
            place->Sosig_backing() = old;
            return false;
        }
        exchanged_++;
        if (old && old->body() && !COOP_MUT("his_store_does_not_know_the_next_one"))
            try_to("the store of a merchant", [&] { same_store_for(place->Sosig_backing()->body(), old->body()); });
    }
    if (il2::alive(old)) old->DestroySosig(true, true);
    return true;
}

void OwnPeople::session_over() {
    if (!in_the_hub()) return;
    for (const auto& one : all_) {
        if (!one->place.live()) continue;
        ::game::Sosig* he = one->he.get();
        const bool here = il2::alive(he);
        const bool dead = here && il2::alive(he->body().get()) && he->body()->BodyState_backing() == ::game::SosigBody_EBodyState::Dead;
        const Borrowed is{.touched = one->touched, .led = false, .dead = one->touched && dead, .gone = one->touched && !here};
        if (he && he == one->place->Sosig_backing().get() && afterwards(true, true, is) == Afterwards::Another) exchange(*one, he);
        one->touched = false;
    }
}

}  // namespace coop::enemies::glue
