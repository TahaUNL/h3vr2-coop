// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/ConfiguR.hpp"
#include "gen/Footlong/VendOSToggle.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.CoreModule/UnityEvent_1.hpp"
#include "il2/il2.hpp"

#include "game/bodies/glue/own_switch.hpp"

#include <algorithm>

#include "base/mutation.hpp"
#include "game/bodies/glue/safe.hpp"

namespace coop::bodies::glue {

using ::game::ConfiguR;
using ::game::VendOSToggle;

namespace {
constexpr std::string_view kPage = "misc";  // the key of the category, not what stands on its button
}

void OwnSwitch::install() {
    // Everything that opens a page goes through here, after all of the game's own switches have been made.
    il2::Hook<ConfiguR::M::LoadTab>::after(feature_, [this](ConfiguR* app, il2::String*& page) { page_opened(app, page ? il2::to_utf8(page) : std::string()); });
}

void OwnSwitch::page_opened(ConfiguR* app, std::string_view page) {
    std::erase_if(all_, [](const One& one) { return !one.app.live() || !one.toggle.live() || COOP_MUT("a_new_switch_at_every_visit"); });
    const auto known = std::find_if(all_.begin(), all_.end(), [&](const One& one) { return one.app.get() == app; });
    VendOSToggle* toggle = known != all_.end() ? known->toggle.live() : page == kPage ? add_to(app) : nullptr;
    if (toggle) il2::fast::set_active(toggle->get_gameObject(), page == kPage);
}

VendOSToggle* OwnSwitch::add_to(ConfiguR* app) {
    VendOSToggle* toggle = il2::instantiate(app->_vendOSToggle().get(), app->_inputContainer().get());
    if (!il2::alive(toggle)) il2::fail("the configurator has no switch to copy");
    all_.push_back({il2::Handle<ConfiguR>(app), il2::Handle<VendOSToggle>(toggle)});
    toggle->SetValues("Show my body", "Off", "On", nullptr);
    toggle->set_IsOn(on_);
    toggle->OnChange()->AddListener(il2::make_delegate<il2::UnityAction<bool>>(feature_, "show my body", [this](bool on) {
        turned_(on);
        show(on);
    }));
    return toggle;
}

void OwnSwitch::show(bool on) {
    on_ = on;
    for (const One& one : all_)
        if (VendOSToggle* toggle = one.toggle.live(); toggle && toggle->get_IsOn() != on) toggle->set_IsOn(on);
}

void OwnSwitch::scene_leaving() {
    // The Vendo stays when only the feature is switched off.
    for (const One& one : all_)
        try_to("take a switch out of the shop", [&] {
            if (VendOSToggle* toggle = one.toggle.live()) il2::destroy(toggle->get_gameObject());
        });
    all_.clear();
}

}  // namespace coop::bodies::glue
