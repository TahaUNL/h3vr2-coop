#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.Definitions/ItemPCGPropDef.hpp"
#include "gen/Footlong.Content.Definitions/SpawnedFromReference.hpp"
#include "gen/Footlong/BreakableProp.hpp"
#include "gen/Footlong/CHIP.hpp"
#include "gen/Footlong/CHIPSocket.hpp"
#include "gen/Footlong/Cell.hpp"
#include "gen/Footlong/DetachablePlug.hpp"
#include "gen/Footlong/DetachablePlugCollider.hpp"
#include "gen/Footlong/DetachablePlugSocket.hpp"
#include "gen/Footlong/Door.hpp"
#include "gen/Footlong/DoorFrameLaserGridEmitter.hpp"
#include "gen/Footlong/DoorOneWayLocked.hpp"
#include "gen/Footlong/Facility.hpp"
#include "gen/Footlong/GeneratedLevel.hpp"
#include "gen/Footlong/Grid.hpp"
#include "gen/Footlong/GridLevelGenerator.hpp"
#include "gen/Footlong/GridValue.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/InteractionAphysical.hpp"
#include "gen/Footlong/ItemDestroyerGate.hpp"
#include "gen/Footlong/Items.hpp"
#include "gen/Footlong/KnockOutBar.hpp"
#include "gen/Footlong/LevelLayout.hpp"
#include "gen/Footlong/LevelLayout_Layer.hpp"
#include "gen/Footlong/LeverAphysical.hpp"
#include "gen/Footlong/LootPoint.hpp"
#include "gen/Footlong/LootPoint_LayoutItem.hpp"
#include "gen/Footlong/NaniteCube.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/PneumaticStation.hpp"
#include "gen/Footlong/Port_SynthCoil.hpp"
#include "gen/Footlong/RoomInstance.hpp"
#include "gen/Footlong/RoomPlan.hpp"
#include "gen/Footlong/RoomProfile.hpp"
#include "gen/Footlong/SecCardSlot.hpp"
#include "gen/Footlong/SecurityNode.hpp"
#include "gen/Footlong/SecuritySoundSensor.hpp"
#include "gen/Footlong/SerializableObjectRoot.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigLink.hpp"
#include "gen/Footlong/SpawnedItem.hpp"
#include "gen/Footlong/TippyTerminal.hpp"
#include "gen/Footlong/TrappedNPC.hpp"
#include "gen/Footlong/TurretFloorCeiling.hpp"
#include "gen/Footlong/Vendo.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"

#include "game/world/glue/survey.hpp"

#include <string>
#include <unordered_map>
#include <unordered_set>

#include "game/items/items.hpp"

namespace coop::world::glue {

namespace g = ::game;

namespace {

/// "Door(Clone)" → "Door": the game's own copies and those of the mod have the same names.
std::string plain_name(const g::UnityObject* o) {
    std::string name = il2::name_of(o);
    if (const size_t at = name.find("(Clone)"); at != std::string::npos) name.erase(at);
    return name;
}

/// Where a transform belongs, found by going up. Everything below the same parent shares the way. Remembered by the
/// engine's own object: the C# side of a transform comes and goes with the collector.
class Places {
public:
    static constexpr u32 kNotOurs = 0xFFFFFFFF;  // part of an item, an enemy, a player
    struct Place {
        u32 root = kNotOurs;
        u32 path = 0;
    };

    Places(Survey& survey, bool scene_is_root, bool hub) : survey_(survey), scene_is_root_(scene_is_root), hub_(hub) {}

    u32 add_root(const Root& root, g::Transform* at) {
        survey_.roots.push_back(root);
        const u32 number = u32(survey_.roots.size() - 1);
        if (at) known_[il2::native(at)] = {number, 0};
        return number;
    }

    Place of(g::Transform* t) {
        const void* one = il2::native(t);
        if (const auto it = known_.find(one); it != known_.end()) return it->second;
        const Place p = find(t);
        known_[one] = p;
        return p;
    }

private:
    Place find(g::Transform* t) {
        g::GameObject* o = t->get_gameObject();
        // Items, players, and enemies, on whose parts cubes can grow.
        if (il2::get_component<g::SerializableObjectRoot>(o) || il2::get_component<g::Sosig>(o) || il2::get_component<g::SosigLink>(o) || il2::get_component<g::Player>(o)) return {};
        if (il2::get_component<g::RoomInstance>(o)) return own_root(t, o);  // not in the layout, as far as is known there is none
        // Made by the game's item functions: a level prop hangs below its point in the hall, a vending machine in its room.
        // Its own place names it better than that.
        if (il2::get_component<g::SpawnedFromReference>(o)) return furniture(o) ? own_root(t, o) : Place{};
        g::Transform* above = il2::fast::parent(t);
        if (!above) {
            if (!scene_is_root_) return own_root(t, o);
            return {0, name_hash(plain_name(o).c_str())};
        }
        const Place p = of(above);
        if (p.root == kNotOurs) return p;
        const std::string name = plain_name(o);
        // The hub: what the quests of each player bring along.
        if (hub_ && name == "Quests" && !il2::fast::parent(above) && plain_name(above->get_gameObject()) == "Logic") return {};
        return {p.root, name_hash(name.c_str(), p.path)};
    }
    Place own_root(g::Transform* t, g::GameObject* o) {
        survey_.roots.push_back({Root::Kind::Loose, 0, 0, name_hash(plain_name(o).c_str()), il2::fast::position(t)});
        return {u32(survey_.roots.size() - 1), 0};
    }

    Survey& survey_;
    bool scene_is_root_, hub_;
    std::unordered_map<const void*, Place> known_;
};

/// Rooms with their doors, and the halls. In a scene that is not generated: the scene itself.
void find_roots(Places& places) {
    auto* facility = standing<g::Facility>();
    g::GridLevelGenerator* generator = facility ? facility->levelGen().get() : nullptr;
    g::GeneratedLevel* level = il2::alive(generator) ? generator->level().get() : nullptr;
    g::LevelLayout* layout = level ? level->layout().get() : nullptr;
    if (!layout) il2::fail("the generated level has no layout");

    std::unordered_set<g::Door*> doors;
    int number = 0;
    for (g::RoomPlan* room : *layout->rooms()) {
        if (room) {
            Root root{Root::Kind::Room, u16(number)};
            g::RoomInstance* instance = room->instance();
            const int entrances = room->entranceDoors() ? int(room->entranceDoors()->size()) : 0;
            root.name = name_hash((std::to_string(room->rotation()) + "/" + std::to_string(entrances)).c_str(), name_hash(plain_name(room->profile()).c_str()));
            if (il2::alive(instance)) root.at = il2::fast::position(instance->get_transform());
            else root.at = {float(room->position().m_X), float(room->verticalPosition()), float(room->position().m_Y)};
            places.add_root(root, il2::alive(instance) ? instance->get_transform() : nullptr);
        }
        number++;
    }
    // A door between two rooms is in both lists. The first one names it.
    number = 0;
    for (g::RoomPlan* room : *layout->rooms()) {
        if (room && room->entranceDoors())
            for (int e = 0; e < int(room->entranceDoors()->size()); e++) {
                g::Door* door = (*room->entranceDoors())[e];
                if (!il2::alive(door) || !doors.insert(door).second) continue;
                // The script may sit below the root of the prefab.
                auto* made = il2::get_component_in_parent<g::SpawnedFromReference>(door, true);
                g::Transform* at = made ? made->get_transform() : door->get_transform();
                places.add_root({Root::Kind::Door, u16(number), u16(e), name_hash(plain_name(at->get_gameObject()).c_str()), il2::fast::position(at)}, at);
            }
        number++;
    }
    int storey = 0;
    for (g::LevelLayout_Layer* layer : *layout->layers()) {
        if (layer && layer->grid() && layer->grid()->data()) {
            u32 cells = 2166136261u;
            auto& data = *layer->grid()->data();
            for (int x = 0; x < int(data.size(0)); x++)
                for (int y = 0; y < int(data.size(1)); y++) cells = (cells ^ u32(data.at(x, y).value)) * 16777619u;
            places.add_root({Root::Kind::Halls, u16(storey), 0, cells, {0, float(layer->verticalPosition()), 0}}, nullptr);
        }
        storey++;
    }
}

class Collector {
public:
    Collector(Things& things, Survey& survey, Places& places) : things_(things), survey_(survey), places_(places) {}

    template <class T>
    Thing* add(Class cls, T* it) {
        g::Transform* t = it->get_transform();
        const Places::Place p = places_.of(t);
        if (p.root == Places::kNotOurs) return nullptr;
        survey_.things.push_back({cls, p.root, p.path, il2::fast::position(t)});
        Thing& thing = things_.all().emplace_back();
        thing.cls = cls;
        thing.it = static_cast<g::Component*>(it);
        thing.at = survey_.things.back().at;
        return &thing;
    }
    template <class T>
    void add_all(Class cls) {
        for (T* it : *il2::find_objects<T>(true))
            if (il2::alive(it)) add(cls, it);
    }
    /// Value `which` is this machine's own business.
    void keep_private(int which) { survey_.things.back().private_values |= u8(1 << which); }

private:
    Things& things_;
    Survey& survey_;
    Places& places_;
};

}  // namespace

/// A fuse, a coil or a chip. Null: there is none, or nothing can sit there.
static g::Component* sits_in(const Thing& t) {
    if (!il2::alive(t.it.get())) return nullptr;
    g::Component* item = nullptr;
    if (t.cls == Class::FuseBox) item = static_cast<g::Interactable*>(t.more.get());
    if (t.cls == Class::ChipSocket) item = static_cast<g::CHIPSocket*>(t.it.get())->_currentChip();
    if (t.cls == Class::PlugSocket)
        if (g::DetachablePlugCollider* in = static_cast<g::DetachablePlugSocket*>(t.it.get())->plugCollider(); il2::alive(in)) item = in->plug();
    return il2::alive(item) ? item : nullptr;
}

g::ItemDef* definition_of(g::GameObject* root) {
    auto* items = standing<g::Items>();
    if (!items || !items->_spawnedObjects()) return nullptr;
    auto& all = *items->_spawnedObjects();
    for (int i = int(all.size()) - 1; i >= 0; i--)  // what is asked for has just been made, mostly
        if (all[i].Instance_backing.get() == root) return all[i].ItemDef_backing.get();
    return nullptr;
}

bool furniture(g::GameObject* root) {
    if (!il2::alive(root) || il2::get_component<g::SerializableObjectRoot>(root)) return false;
    if (il2::get_component_in_children<g::Door>(root, true) || il2::get_component_in_children<g::Vendo>(root, true) || il2::get_component_in_children<g::LootPoint>(root, true)) return true;
    g::ItemDef* definition = definition_of(root);
    return il2::alive(definition) && definition->GetProperty<g::ItemPCGPropDef*>() != nullptr;
}

bool everything_has_come() {
    for (g::SecurityNode* n : *il2::find_objects<g::SecurityNode>())
        if (!n->fuseCreated()) return false;
    for (g::Port_SynthCoil* p : *il2::find_objects<g::Port_SynthCoil>())
        if (p->HasCoilOnStart() && il2::alive(p->socket().get()) && !p->socket()->hasPlug()) return false;
    return true;
}

Survey look_around(Things& things, bool generated, bool hub) {
    Survey survey;
    things.clear();
    Places places(survey, !generated, hub);
    if (generated) find_roots(places);
    else places.add_root({Root::Kind::Scene}, nullptr);
    Collector found(things, survey, places);

    std::unordered_set<g::Door*> one_way;
    for (g::DoorOneWayLocked* d : *il2::find_objects<g::DoorOneWayLocked>(true)) one_way.insert(d->door());
    for (g::Door* d : *il2::find_objects<g::Door>(true))
        // Its lock is written by each machine, from the side on which its own player stands.
        if (found.add(Class::Door, d) && one_way.contains(d)) found.keep_private(door::kLocked);

    found.add_all<g::SecCardSlot>(Class::CardSlot);
    found.add_all<g::DoorFrameLaserGridEmitter>(Class::LaserFrame);
    for (g::SecurityNode* n : *il2::find_objects<g::SecurityNode>(true))
        if (Thing* t = found.add(Class::FuseBox, n)) {
            // The fuse hangs below the box, which has other things below it.
            auto* fuse = il2::get_component_in_children<g::SerializableObjectRoot>(n, true);
            if (fuse) t->more = static_cast<g::UnityObject*>(il2::get_component<g::Interactable>(fuse));
        }
    found.add_all<g::BreakableProp>(Class::Breakable);
    found.add_all<g::NaniteCube>(Class::NaniteCube);
    found.add_all<g::KnockOutBar>(Class::Bar);
    found.add_all<g::SecuritySoundSensor>(Class::SoundSensor);
    found.add_all<g::Port_SynthCoil>(Class::CoilPort);
    found.add_all<g::DetachablePlugSocket>(Class::PlugSocket);
    found.add_all<g::CHIPSocket>(Class::ChipSocket);
    found.add_all<g::TrappedNPC>(Class::Merchant);
    for (g::LeverAphysical* l : *il2::find_objects<g::LeverAphysical>(true))
        // Everybody has his own tube, and the levers of an ammunition terminal for himself.
        if (il2::alive(l->lever().get()) && !il2::get_component_in_parent<g::PneumaticStation>(l, true) && !il2::get_component_in_parent<g::TippyTerminal>(l, true))
            found.add(Class::Lever, l);
    found.add_all<g::ItemDestroyerGate>(Class::Airlock);
    found.add_all<g::TurretFloorCeiling>(Class::Turret);
    found.add_all<g::TippyTerminal>(Class::AmmoTerminal);
    found.add_all<g::Vendo>(Class::VendingMachine);
    // A loot point plans what it puts out. What has a definition but no loot of its own is a container, and it stands
    // there already.
    for (g::LootPoint* p : *il2::find_objects<g::LootPoint>(true)) {
        if (!p->_currentLayout()) continue;
        for (g::LootPoint_LayoutItem* one : *p->_currentLayout())
            if (one && !one->LootItem_backing() && il2::alive(one->Transform().get())) found.add(Class::Crate, one->Transform().get());
    }

    for (size_t i = 0; i < survey.things.size(); i++) {
        Found& f = survey.things[i];
        things.read(int(i), f.values);
        // Whose name it is comes later: the names of items hang on those of their places.
        if (f.cls == Class::ChipSocket) f.values[chip_socket::kChip] = il2::alive(static_cast<g::CHIPSocket*>(things.all()[i].it.get())->_currentChip().get()) ? kFirstItem : kNoItem;
        if (f.cls == Class::PlugSocket) f.values[plug_socket::kPlug] = static_cast<g::DetachablePlugSocket*>(things.all()[i].it.get())->hasPlug() ? kFirstItem : kNoItem;
        things.all()[i].last = f.values;
        things.all()[i].item = sits_in(things.all()[i]);
    }
    return survey;
}

int name_items(Things& things, const std::vector<Key>& keys) {
    std::vector<std::pair<il2::Handle<g::GameObject>, Key>> named;
    for (size_t i = 0; i < things.all().size() && i < keys.size(); i++) {
        Thing& t = things.all()[i];
        if (!keys[i] || (t.cls != Class::FuseBox && t.cls != Class::ChipSocket && t.cls != Class::PlugSocket)) continue;
        const Key key = part_key(keys[i], 0);
        if (key == t.key || COOP_MUT("fuses_have_no_names")) continue;
        if (t.key) {
            // What this place was built with, wherever it is now.
            named.emplace_back(items::find_keyed(t.key), key);
        } else if (il2::alive(t.item.get()) && !items::find_keyed(key)) {
            // Not what sits there now: that can be something that somebody has put in.
            g::GameObject* object = t.item->get_gameObject();
            if (items::entity_of(object) == rep::kNoEntity) named.emplace_back(object, key);
        }
        t.key = key;
        t.seen = nullptr;
    }
    // After all of them were looked up by their old names: two can have changed them with each other.
    int now = 0;
    for (const auto& [object, key] : named) {
        if (!il2::alive(object.get())) continue;
        items::keyed(object, key);
        now++;
    }
    return now;
}

}  // namespace coop::world::glue
