// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigBody_StatusSymbolRenderer.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"

#include "game/enemies/glue/shown_body.hpp"

namespace coop::enemies::glue {

/// What SosigBody.StatusSymbolRenderer.Update ends with, without its fifth of a second of growing.
void ShownBody::show_symbol(Mood now) {
    ::game::SosigBody* body = puppet_->body();
    ::game::SosigBody_StatusSymbolRenderer* symbols = il2::alive(body) ? body->statusSymbols().get() : nullptr;
    if (!symbols || !il2::alive(symbols->root().get())) return;
    const std::pair<Mood, ::game::GameObject*> all[] = {
        {Mood::InCombat, symbols->go_inCombat()},       {Mood::Investigating, symbols->go_investigating()},
        {Mood::Suppressed, symbols->go_suppressed()},   {Mood::Blinded, symbols->go_blinded()},
        {Mood::Concussed, symbols->go_concussed()},     {Mood::Unconscious, symbols->go_unconscious()},
        {Mood::Fleeing, symbols->go_fleeing()}};
    il2::fast::set_local_scale(symbols->root()->get_transform(), {1, 1, 1});
    for (const auto& [which, symbol] : all)
        if (il2::alive(symbol)) il2::fast::set_active(symbol, which == now);
}

}  // namespace coop::enemies::glue
