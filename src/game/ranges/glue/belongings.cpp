// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/Attachment.hpp"
#include "gen/Footlong/CompoundBodyUtility.hpp"
#include "gen/Footlong/FirearmBase.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/InteractionHand.hpp"
#include "gen/Footlong/Magazine.hpp"
#include "gen/Footlong/PracticalShootingChallenge.hpp"
#include "gen/Footlong/SL_Lesson.hpp"
#include "gen/Footlong/SL_Manager.hpp"
#include "gen/Footlong/Storable.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "il2/il2.hpp"

#include "game/ranges/glue/belongings.hpp"

#include <algorithm>

#include "base/mutation.hpp"
#include "game/items/items.hpp"
#include "game/local_player.hpp"
#include "mod/module.hpp"

namespace coop::ranges::glue {

namespace {

bool on_me(::game::GameObject* o) {
    return mod::app::works("items") ? items::carried_by_me(o) : ::game::CompoundBodyUtility::IsPlayerWearingOrHoldingObject(o);
}

template <class T, class F>
void each_on_me(F&& f) {
    for (T* part : *il2::find_objects<T>(true)) {
        if (!il2::alive(part)) continue;
        ::game::GameObject* o = part->get_gameObject();
        if (on_me(o)) f(o);
    }
}

}  // namespace

// ---- the kit

ThingId Belongings::name(::game::GameObject* o) {
    for (const auto& [id, thing] : things_)
        if (thing.get() == o) return id;
    things_.emplace(++last_, o);
    return last_;
}

void Belongings::carried(std::vector<ThingId>& out) {
    const auto add = [&](::game::GameObject* o) {
        const ThingId id = name(o);
        if (std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
    };
    each_on_me<::game::Magazine>(add);
    each_on_me<::game::FirearmBase>(add);
    each_on_me<::game::Attachment>(add);
    if (COOP_MUT("the_knife_is_there_twice")) return;
    for (const local::Hand side : {local::kLeft, local::kRight}) {
        ::game::InteractionHand* hand = local::hand(side);
        ::game::Interactable* held = il2::alive(hand) ? hand->HoldingInteractable_backing().get() : nullptr;
        ::game::Interactable* root = il2::alive(held) ? held->get_Root() : nullptr;
        // Not the panel of the course, nor an enemy.
        if (il2::alive(root) && items::is_item(root->get_gameObject())) add(root->get_gameObject());
    }
}

void Belongings::lying_about(std::vector<ThingId>& out, const std::function<bool(Vec3)>& here) {
    const auto look = [&]<class T>(T*) {
        for (T* part : *il2::find_objects<T>(true)) {
            if (!il2::alive(part)) continue;
            ::game::GameObject* o = part->get_gameObject();
            if (!here(il2::fast::position(part->get_transform())) || on_me(o) || !items::mine(o)) continue;
            const ThingId id = name(o);
            if (std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
        }
    };
    look(static_cast<::game::Magazine*>(nullptr));
    look(static_cast<::game::FirearmBase*>(nullptr));
    look(static_cast<::game::Attachment*>(nullptr));
}

bool Belongings::armed() {
    bool any = false;
    each_on_me<::game::FirearmBase>([&](::game::GameObject*) { any = true; });
    return any;
}

std::vector<ThingId> Belongings::after_kit(::game::PracticalShootingChallenge* course) {
    std::vector<ThingId> given;
    if (il2::List<::game::Storable*>* kit = course->currentKitItems())
        for (::game::Storable* s : *kit) {
            if (!il2::alive(s)) continue;
            ::game::GameObject* o = s->get_gameObject();
            // The game spares the belt: what the player gets back at the end takes its place.
            if (il2::name_of(o).find("Belt") == std::string::npos) given.push_back(name(o));
        }
    carried(given);
    return given;
}

void Belongings::destroy(ThingId id) {
    const auto thing = things_.find(id);
    if (thing == things_.end()) return;
    if (::game::GameObject* o = thing->second.live(); o && items::mine(o)) il2::destroy(o);
    things_.erase(thing);
}

// ---- lessons

void Lessons::scene_ready() {
    forget();
    for (::game::SL_Manager* m : *il2::find_objects<::game::SL_Manager>())
        if (il2::alive(m)) manager_ = m;
}

bool Lessons::begun(::game::SL_Lesson* lesson) { return il2::alive(lesson) && il2::fast::active_self(lesson->get_gameObject()); }

/// The scene has always one chosen, begun or not. While one runs its controls are to be seen; when it comes to its end by
/// itself they go, and by then it has given everything back.
bool Lessons::runs() {
    ::game::SL_Manager* m = manager_.live();
    if (!m || !begun(m->currentLesson())) return false;
    il2::Array<::game::GameObject*>* controls = m->lessonRunningGOs();
    if (!controls || controls->size() == 0) return false;
    ::game::GameObject* shown = (*controls)[0];
    return il2::alive(shown) && il2::fast::active_self(shown);
}

void Lessons::end() {
    if (runs()) manager_->currentLesson()->ExitLesson();
}

}  // namespace coop::ranges::glue
