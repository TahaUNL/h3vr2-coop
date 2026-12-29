// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/PlayerHealthDisplay.hpp"
#include "gen/Footlong/WristMenuManager.hpp"
#include "gen/Unity.TextMeshPro/TMP_Text.hpp"
#include "gen/Unity.TextMeshPro/TextAlignmentOptions.hpp"
#include "gen/Unity.TextMeshPro/TextOverflowModes.hpp"
#include "gen/Unity.TextMeshPro/TextWrappingModes.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/RectTransform.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.UI/BaseRaycaster.hpp"
#include "gen/UnityEngine.UI/Image.hpp"
#include "il2/il2.hpp"

#include "game/bodies/glue/name_tag.hpp"

#include <cmath>

#include "base/letters.hpp"
#include "base/mutation.hpp"
#include "game/bodies/port.hpp"
#include "game/letters/letters.hpp"

namespace coop::bodies::glue {

namespace fast = il2::fast;
using ::game::GameObject;
using ::game::RectTransform;
using ::game::TMP_Text;
using ::game::Transform;

namespace {

// In units of the menu, of which one is that many metres.
constexpr float kUnit = 0.005f, kWidth = kTagWidth / kUnit, kHeight = kTagHeight / kUnit, kNameFont = 6;

/// A part of my wrist menu, open or not.
GameObject* part(Transform* menu, const char* path) {
    Transform* found = menu->Find(path);
    if (!found) il2::fail("the wrist menu has no %s", path);
    return found->get_gameObject();
}

/// Its middle, from the middle of the lower edge.
void put(GameObject* object, float height, Vec2 size) {
    auto* rect = il2::cast<RectTransform>(object->get_transform());
    rect->set_anchorMin({0.5f, 0});
    rect->set_anchorMax({0.5f, 0});
    rect->set_pivot({0.5f, 0.5f});
    rect->set_sizeDelta(size);
    rect->set_anchoredPosition({0, height});
}

/// What the menu writes on its headings becomes a line of ours.
TMP_Text* line(GameObject* original, Transform* on, float font, float height) {
    GameObject* object = il2::instantiate(original, on);
    for (int i = fast::child_count(object->get_transform()); i-- > 0;) il2::destroy_now(fast::child(object->get_transform(), i)->get_gameObject());
    // The lines of Thai are half as high again as those of Latin, and a text that has not all of its height here would not be seen at all.
    put(object, height, {kWidth, font * letters::kHighestLine});
    auto* text = il2::get_component<TMP_Text>(object);
    if (!text) il2::fail("the heading of the wrist menu is no text");
    text->set_raycastTarget(false);
    text->set_enableAutoSizing(false);
    text->set_fontSize(font);
    text->set_alignment(::game::TextAlignmentOptions::Center);
    text->set_textWrappingMode(::game::TextWrappingModes::NoWrap);
    text->set_overflowMode(::game::TextOverflowModes::Ellipsis);
    // He calls himself what he likes, and that is no command to the text.
    text->set_richText(false);
    text->set_parseCtrlCharacters(false);
    text->set_text("");
    return text;
}

}  // namespace

NameTag::NameTag(Workshop& workshop) {
    ::game::Player* me = local::rig();
    auto* manager = me ? il2::get_component_in_children<::game::WristMenuManager>(me, true) : nullptr;
    GameObject* open = manager ? manager->wristMenuOpen().get() : nullptr;
    if (!il2::alive(open)) il2::fail("my player has no wrist menu");
    Transform* menu = open->get_transform();

    root_ = workshop.copy(part(menu, "WristMenuCanvas/TopMenuBar"));
    root_->set_name("coop name tag");
    auto* root = il2::cast<RectTransform>(root_->get_transform());
    for (int i = fast::child_count(root); i-- > 0;) il2::destroy_now(fast::child(root, i)->get_gameObject());
    // A finger or a laser that points at a menu goes through it.
    for (::game::BaseRaycaster* caster : *il2::get_components<::game::BaseRaycaster>(root_))
        if (!COOP_MUT("a_name_catches_fingers")) il2::destroy_now(caster);

    GameObject* heading = part(menu, "WristMenuCanvas/SceneMenu/Canvas/Layout/Sandbox Stuff/Sandbox Cleanup Header");
    name_ = line(heading, root, kNameFont, 19);
    menu_ink_ = shown_ink_ = name_->get_color();
    state_ = line(heading, root, 4, 13);

    GameObject* health = il2::instantiate(part(menu, "WristMenuCanvas/BottomBar/health bar"), static_cast<Transform*>(root));
    auto* display = il2::get_component<::game::PlayerHealthDisplay>(health);
    ::game::Image* bar = display ? display->bar().get() : nullptr;
    if (!bar) il2::fail("the health bar of the wrist menu has no bar");
    bar_ = bar;
    empty_ = display->fillMinMax().x;
    full_ = display->fillMinMax().y;
    if (!COOP_MUT("a_name_shows_my_health")) il2::destroy_now(display);  // it shows how I am
    put(health, 6, il2::cast<RectTransform>(health->get_transform())->get_sizeDelta());
    fast::set_local_scale(health->get_transform(), {0.5f, 0.5f, 1});

    root->set_anchorMin({0.5f, 0.5f});
    root->set_anchorMax({0.5f, 0.5f});
    root->set_pivot({0.5f, 0.5f});
    root->set_sizeDelta({kWidth, kHeight});
    Workshop::let_out(root_);
    fast::set_local_scale(root, {kUnit, kUnit, kUnit});
    fast::set_active(root_, false);
    place_ = root;
}

void NameTag::show(std::string_view name, letters::Shapes shapes, const std::optional<Color>& ink, const Tag* tag) {
    if (tag) {
        fast::set_pose(place_, tag->at);
        if (!on_) fast::set_active(root_, on_ = true);  // before anything is written: a text that sleeps does not know how wide it is
        const bool is_new = name != shown_name_ || shapes != shown_shapes_;
        if (!name.empty() && is_new && (shown_name_.empty() || !COOP_MUT("the_first_name_stays")) && letters::get_ready(letters::alone(name, shapes))) {
            letters::write_into(name_, letters::alone(name, shapes), kWidth);
            shown_name_ = name;
            shown_shapes_ = shapes;
        }
        if (const Color colour = ink.value_or(menu_ink_); colour != shown_ink_) {
            name_->set_color(colour);
            shown_ink_ = colour;
        }
        const std::string_view state = tag->away ? "away" : tag->in_menu ? "in a menu" : "";
        if (state != shown_state_) {
            state_->set_text(state);
            shown_state_ = state;
        }
        const float fill = bar_fill(tag->health, empty_, full_);
        if (std::fabs(fill - shown_fill_) > 0.002f) {
            bar_->set_fillAmount(fill);
            shown_fill_ = fill;
        }
    }
    if (!tag && on_) fast::set_active(root_, on_ = false);
}

}  // namespace coop::bodies::glue
