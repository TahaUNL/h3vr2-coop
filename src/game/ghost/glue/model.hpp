// The prefab of an item as the glue needs it: which scripts of the game are on it, and what the copies are made from.
// Everything here points into the prefab and goes with it.
#pragma once

#include <memory>
#include <span>
#include <vector>

#include "game/content.hpp"
#include "game/ghost/glue/bright.hpp"
#include "game/ghost/template.hpp"
#include "il2/runtime.hpp"

namespace game {
struct GameObject;
struct Material;
struct Mesh;
struct Renderer;
struct Transform;
}  // namespace game

namespace coop::ghost::glue {

/// The game gives each copy of the item a material of its own here. What is written into it depends on:
enum class Own : u8 {
    No,
    Reflex,  // the reticle
    Scope,   // whether somebody looks through it. Nobody does at a ghost
    Flag,
    Decal,   // the picture on a box
    Strip,   // with which a box is torn open: the longer it gets, the more often its picture is on it
    Chance,  // so that not all of them flicker at the same moment. A ghost has the material of the prefab
};

/// What a part is made from.
struct Source {
    il2::Handle<::game::Renderer> renderer;  // of the prefab. Null: there is nothing to draw
    il2::Handle<::game::GameObject> object;
    il2::Handle<::game::Mesh> mesh;          // of a Mesh or Skinned part
    bool copied = false;     // the object is copied as it is, because it cannot be put together: texts, lines, lights
    int material_index = 0;  // of the material that changes
    Own own = Own::No;
    float radius = 0;        // of what is drawn, metres
};

/// Scripts whose state is part of how the item looks.
struct Scripts {
    bool firearm = false, revolver = false, lifter = false, clip = false, loader = false;  // rounds that are shown for themselves
    bool laser = false, sight = false, flag = false, box = false, tech = false, toggle = false;
};

class Model {
public:
    /// Reads the prefab, and describes it for the core.
    Model(::game::GameObject* prefab, content::Index item, std::unique_ptr<Template>& description);

    ::game::GameObject* prefab() const { return prefab_; }
    content::Index item() const { return item_; }
    const Scripts& scripts() const { return scripts_; }

    /// By part.
    const Source& source(int part) const { return sources_[size_t(part)]; }
    /// Null: there is no such candidate.
    ::game::Mesh* mesh(u16 candidate) const { return candidate < meshes_.size() ? meshes_[candidate].get() : nullptr; }
    ::game::Material* material(u16 candidate) const { return candidate < materials_.size() ? materials_[candidate].get() : nullptr; }

    /// Of a round: the parts of the unfired or of the fired one. All of them sit in its middle.
    std::span<const int> look_of_round(bool fired) const { return fired ? fired_ : unfired_; }
    /// How fast a case leaves the round of this place, relative to the item. Zero: it just falls.
    Vec3 ejection(int place) const { return size_t(place) < ejections_.size() ? ejections_[size_t(place)] : Vec3{}; }

    /// These nodes are switched on whatever the owner's game says: it goes by his eyes.
    std::span<const i16> always_on() const { return always_on_; }

    /// What glows at a bag while this part is to be seen. -1: it is none.
    const Bright& bright() const { return bright_; }
    int open_part() const { return open_part_; }

private:
    il2::Handle<::game::GameObject> prefab_;
    content::Index item_;
    Scripts scripts_;
    std::vector<Source> sources_;
    std::vector<il2::Handle<::game::Mesh>> meshes_;
    std::vector<il2::Handle<::game::Material>> materials_;
    std::vector<int> unfired_, fired_;
    std::vector<Vec3> ejections_;
    std::vector<i16> always_on_;
    Bright bright_;
    int open_part_ = -1;
};

/// The transforms of an item that can leave it, as its scripts name them now: as many for every copy, in the same order.
/// 0: there is none, or it is destroyed.
std::vector<Handle> movers_of(::game::GameObject* item);

/// Meshes and materials for the core.
Asset asset(const il2::UnityBase* object);

}  // namespace coop::ghost::glue
