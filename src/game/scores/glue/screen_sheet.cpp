// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/WristMenuManager.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/RectTransform.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.UI/Image.hpp"
#include "gen/UnityEngine.UI/LayoutElement.hpp"
#include "il2/fast.hpp"
#include "il2/il2.hpp"

#include "game/scores/glue/screen_sheet.hpp"

#include "base/log.hpp"
#include "base/mutation.hpp"
#include "game/scores/sheet.hpp"

namespace coop::scores::glue {

using ::game::GameObject;
using ::game::RectTransform;
using ::game::Transform;

namespace {

constexpr float kNear = 4;       // metres
constexpr float kShare = 0.97f;  // of the height of the page
constexpr Color kCover{0, 0, 0, 0.8f}, kGround{0.19f, 0.21f, 0.23f, 1};  // its buttons are nearly black
/// Units before the page, and less than its texts (panel/glue/paper.cpp). The page of a course shows the kit in a grid of solid lines, which stand
/// some millimetres before it and would be seen through a ground that lies on the page.
constexpr float kGroundBefore = 1.1f;

/// As large as what it stands in, and no layout group moves it.
RectTransform* stretched(GameObject* object, Transform* in, i32 layer) {
    auto* rect = il2::get_component<RectTransform>(object);
    if (rect == nullptr) rect = il2::add_component<RectTransform>(object);  // takes the place of its Transform
    rect->SetParent(in, false);
    rect->set_anchorMin({0, 0});
    rect->set_anchorMax({1, 1});
    rect->set_pivot({0.5f, 0.5f});
    rect->set_sizeDelta({0, 0});
    rect->set_anchoredPosition3D({0, 0, 0});
    rect->set_localScale({1, 1, 1});
    object->set_layer(layer);
    return rect;
}

void plate(const panel::Originals& from, GameObject* nursery, Transform* in, i32 layer, const char* name, Color color, float corners, float before = 0) {
    GameObject* object = panel::sleeping_copy(from.plate, nursery, name);
    auto* image = il2::get_component<::game::Image>(object);
    image->set_color(color);
    image->set_pixelsPerUnitMultiplier(corners);
    image->set_raycastTarget(true);  // nothing behind it is pressed
    stretched(object, in, layer)->set_anchoredPosition3D({0, 0, -before});
    object->SetActive(true);
}

}  // namespace

bool ScreenSheet::make(const il2::Object* page) {
    auto* const under = il2::get_component<RectTransform>(page);
    ::game::Player* const player = ::game::Player::_instance();
    if (under == nullptr || !il2::alive(player)) return false;
    // Copies of what has never been awake would be halves.
    auto* const menu = il2::get_component_in_children<::game::WristMenuManager>(player, true);
    if (menu == nullptr || !il2::fast::active_in_hierarchy(menu->get_gameObject()) || !il2::alive(menu->wristMenuOpen().get())) return false;
    const panel::Originals originals = panel::Originals::of(menu->wristMenuOpen());
    if (!originals.button || !originals.plate) return false;

    const i32 layer = under->get_gameObject()->get_layer();
    const ::game::Rect size = under->get_rect();
    // The parts stand some units before each other, and the game has pages that are hundreds of times as deep as they are wide.
    const Vec3 world = il2::fast::lossy_scale(under);
    const float scale = kShare * size.m_Height / kSheetHeight, depth = COOP_MUT("the_sheet_hangs_before_his_nose") ? 1.0f : world.x / world.z;
    if (!(scale > 0) || !(depth > 0) || !std::isfinite(scale * depth)) return false;

    GameObject* const cover = GameObject::New("Coop Cover");
    cover_ = cover;
    il2::add_component<RectTransform>(cover);
    il2::add_component<::game::LayoutElement>(cover)->set_ignoreLayout(true);
    stretched(cover, under, layer);
    nursery_ = panel::make_nursery(cover->get_transform());
    if (!COOP_MUT("presses_go_through_the_sheet")) plate(originals, nursery_, cover->get_transform(), layer, "Coop Shade", kCover, 1);

    GameObject* const sheet = GameObject::New("Coop Sheet");
    sheet_ = stretched(sheet, cover->get_transform(), layer);
    sheet_->set_anchorMin({0.5f, 0.5f});
    sheet_->set_anchorMax({0.5f, 0.5f});
    sheet_->set_localScale({scale, scale, scale * depth});
    plate(originals, nursery_, sheet->get_transform(), layer, "Coop Sheet Ground", kGround, 25, COOP_MUT("the_kit_shows_through") ? 0 : kGroundBefore);
    paper_.begin(originals, nursery_, sheet->get_transform(), {}, layer);
    return true;
}

bool ScreenSheet::show(const il2::Object* page, const panel::View& view) {
    if (!cover_.live()) {
        hide();
        bool made = false;
        try {
            made = il2::alive(page) && make(page);
        } catch (...) {
            hide();  // nothing of it stays behind
            throw;
        }
        if (!made) return false;
    }
    const panel::Layout layout = panel::lay_out(view);
    sheet_->set_sizeDelta({panel::kPanelWidth, layout.height});
    paper_.draw(layout);
    return true;
}

void ScreenSheet::hide() {
    paper_.end();
    il2::destroy(cover_.get());
    cover_.reset();
    sheet_.reset();
    nursery_.reset();
}

bool ScreenSheet::stands() const {
    GameObject* const cover = cover_.live();
    ::game::Player* const player = ::game::Player::_instance();
    if (cover == nullptr || !il2::fast::active_in_hierarchy(cover) || !il2::alive(player) || !il2::alive(player->_transHead().get())) return false;
    return distance(il2::fast::position(player->_transHead()), il2::fast::position(cover->get_transform())) <= kNear;
}

}  // namespace coop::scores::glue
