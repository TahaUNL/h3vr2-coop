// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Ballistics/BallisticsEventManager.hpp"
#include "il2/il2.hpp"

#include "game/combat/glue/targets.hpp"

#include "game/bodies/bodies.hpp"
#include "mod/module.hpp"

namespace coop::combat::glue {

namespace {

/// The same layers with the bodies, for whoever looks for the boxes of players.
i32 with_bodies(i32 layers) {
    layers |= 1 << bodies::kLayerOfShapes;
    // As long as my own body does not stand there his boxes are what there is of my player.
    if (bodies::body_can_be_hit()) layers &= ~(1 << bodies::kLayerOfBoxes);
    return layers;
}

}  // namespace

void Targets::update() {
    ::game::BallisticsEventManager* scene = ::game::BallisticsEventManager::Instance();
    if (scene_ && scene_.live() != scene) scene_ = {};  // it has gone, and its number with it
    const bool company = mod::app::role() != mod::app::Role::None && !bodies::others().empty();
    if (!il2::alive(scene) || !company) return give_back();
    i32& number = scene->LayerMask().m_Mask;
    if (!scene_ || number != ours_) its_own_ = number;
    scene_ = il2::Handle<::game::BallisticsEventManager>(scene);
    number = ours_ = with_bodies(its_own_);
}

void Targets::give_back() {
    ::game::BallisticsEventManager* scene = scene_.live();
    if (scene && scene->LayerMask().m_Mask == ours_) scene->LayerMask().m_Mask = its_own_;
    scene_ = {};
}

i32 Targets::aimed_at(i32 layers) const { return scene_ && layers & 1 << bodies::kLayerOfBoxes ? with_bodies(layers) : layers; }

}  // namespace coop::combat::glue
