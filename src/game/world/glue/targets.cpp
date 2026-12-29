#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong/BreakableProp.hpp"
#include "gen/Footlong/Items.hpp"
#include "gen/Footlong/PopTarget.hpp"
#include "gen/Footlong/PracticalShootingChallenge.hpp"
#include "gen/Footlong/SerializableObjectRoot.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"

#include "game/world/glue/targets.hpp"

#include "game/items/items.hpp"
#include "mod/module.hpp"

namespace coop::world::glue {

namespace g = ::game;

namespace {

constexpr int kEvery = 6;         // frames
constexpr size_t kMostFresh = 500;
constexpr int kMostAsked = 720;   // a minute: nobody shares this one

u32 path_below(g::Transform* root, g::Transform* t) {
    if (t == root || !t) return 0;
    return name_hash(il2::name_of(t).c_str(), path_below(root, il2::fast::parent(t)));
}

/// Those of a course belong to `ranges`, which sets it up at everybody's.
bool of_a_course(const g::Component* part) { return il2::get_component_in_parent<g::PracticalShootingChallenge>(part, true) != nullptr; }

}  // namespace

void Targets::install() {
    run(parts_.things, "hook Items.SetupSpawnedItem", [&] {
        // Every item comes through here, also when the mod or a saved scene makes it.
        il2::Hook<g::Items::M::SetupSpawnedItem>::after(parts_.things.feature, [this](g::GameObject*& made, auto*&, g::ItemDef*& kind, g::GameObject*&, bool) {
            if (!il2::alive(made) || !kind || COOP_MUT("new_items_have_no_parts")) return;
            const auto [it, unknown] = with_parts_.try_emplace(kind, false);
            if (unknown) it->second = il2::get_component_in_children<g::BreakableProp>(made, true) || il2::get_component_in_children<g::PopTarget>(made, true);
            if (it->second && fresh_.size() < kMostFresh) fresh_.push_back({made});
        });
    });
}

void Targets::look_around() {
    run(parts_.things, "look for items with parts", [&] {
        const auto found = [&](g::Component* part) {
            auto* item = il2::get_component_in_parent<g::SerializableObjectRoot>(part, true);
            if (item && !of_a_course(item) && fresh_.size() < kMostFresh) fresh_.push_back({item->get_gameObject()});
        };
        for (g::BreakableProp* p : *il2::find_objects<g::BreakableProp>(true)) found(p);
        for (g::PopTarget* p : *il2::find_objects<g::PopTarget>(true)) found(p);
    });
}

void Targets::update() {
    if (++frame_ % kEvery != 0 || !core_.visit()) return;
    run(parts_.things, "parts of items", [&] {
        // Which item is it? One that has just been made is not in the registry for some frames.
        std::erase_if(fresh_, [&](Fresh& one) {
            g::GameObject* object = one.object.get();
            if (!il2::alive(object)) return true;
            const rep::EntityId id = items::entity_of(object);
            if (id == rep::kNoEntity && !mod::app::works("items")) return false;  // when it is back it knows them again
            if (id == rep::kNoEntity) return ++one.asked > kMostAsked || !items::is_item(object);  // a lamp of the level
            if (!of_a_course(object->get_transform())) take_in(id, object);
            return true;
        });

        for (auto it = items_.begin(); it != items_.end();) {
            Item& item = it->second;
            g::GameObject* now = items::object_of(it->first).object;
            if (il2::alive(item.object.get()) && now == item.object.get() && item.visit == core_.visit()) {
                ++it;
                continue;
            }
            give_up(item, it->first);
            const rep::EntityId id = it->first;
            // My own things outlive a time in which the items feature is off, and are told anew then: under another number.
            if (!now && il2::alive(item.object.get()) && !COOP_MUT("plates_are_forgotten")) fresh_.push_back({item.object.get()});
            it = items_.erase(it);
            if (il2::alive(now)) take_in(id, now);  // a new object, or the registry speaks of another level now
        }
    });
}

void Targets::take_in(rep::EntityId id, g::GameObject* object) {
    if (const auto it = items_.find(id); it != items_.end()) {
        if (it->second.object.get() == object && it->second.visit == core_.visit()) return;
        give_up(it->second, id);
    }
    Item& item = items_[id];
    item.object = object;
    item.visit = core_.visit();
    g::Transform* root = object->get_transform();
    std::vector<Found> found;
    std::vector<Thing> made;
    const auto add = [&](Class cls, g::Component* one) {
        g::Transform* t = one->get_transform();
        Found f{cls, 0, path_below(root, t), il2::fast::position(t)};
        Thing thing;
        thing.cls = cls;
        thing.it = one;
        thing.at = f.at;
        made.push_back(std::move(thing));
        f.values[0] = cls == Class::PopTarget ? static_cast<g::PopTarget*>(one)->scored() : static_cast<g::BreakableProp*>(one)->Broken_backing();
        made.back().last = f.values;
        found.push_back(f);
    };
    const auto everywhere = il2::SearchFlags(il2::kChildren | il2::kInactiveToo);
    for (g::BreakableProp* p : *il2::get_components<g::BreakableProp>(object, everywhere)) add(Class::Breakable, p);
    for (g::PopTarget* p : *il2::get_components<g::PopTarget>(object, everywhere)) add(Class::PopTarget, p);
    core_.add_parts(id, found, item.numbers);
    for (size_t i = 0; i < item.numbers.size(); i++) {
        const int n = item.numbers[i];
        if (n < 0) continue;
        if (things_.all().size() <= size_t(n)) things_.all().resize(size_t(n) + 1);
        things_.all()[size_t(n)] = std::move(made[i]);
    }
}

void Targets::give_up(Item& item, rep::EntityId id) {
    if (item.visit != core_.visit()) return;  // the numbers belong to other things by now
    core_.remove_parts(id);
    for (int n : item.numbers)
        if (Thing* t = things_.get(n)) *t = {};
}

void Targets::forget() {
    fresh_.clear();
    items_.clear();
}

}  // namespace coop::world::glue
