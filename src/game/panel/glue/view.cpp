#if defined(__ANDROID__)

#include "game/panel/glue/view.hpp"

#include <iterator>
#include <utility>

#include "base/log.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/UiInteractorsManager.hpp"
#include "gen/Footlong/WristMenuManager.hpp"
#include "gen/Footlong/WristMenuNotificationButton.hpp"
#include "gen/Footlong/WristMenuNotificationCountBubble.hpp"
#include "gen/Footlong/WristMenuNotificationOverlay.hpp"
#include "gen/Footlong/WristMenuNotificationPanel.hpp"
#include "gen/Unity.TextMeshPro/TMP_Text.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/RectTransform.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.UI/ScrollRect.hpp"
#include "gen/UnityEngine.UI/Scrollbar.hpp"
#include "gen/UnityEngine.UIModule/CanvasGroup.hpp"
#include "il2/fast.hpp"
#include "il2/unity.hpp"

namespace coop::panel {

using ::game::GameObject;
using ::game::RectTransform;
using ::game::Transform;

namespace {

constexpr const char* kIcon = "\uF0C0";  // a group of people, in the font of the chat button's icon
constexpr float kBesideChat = 22;        // the chat button is 20 wide
/// Enough for every page but the one for a name …
constexpr int kWanted[Piece::kKinds] = {2, kMostRows - 1, kMostRows + 4, int(std::size(kKeys)) + kMostFoot, kMostRows};
/// … which few people ever open.
constexpr int kWantedForAName[Piece::kKinds] = {2, kMostRows - 1, kMostRows + 4, kKeysOfAName + kMostFoot, kMostRows};

}  // namespace

WristView::WristView(Feature& feature, std::function<void(const Command&)> pressed, std::function<void()> toggled)
    : feature_(feature), toggled_(std::move(toggled)), paper_(feature, std::move(pressed)) {}

// ---- building

bool WristView::build(::game::WristMenuManager* menu) {
    remove();
    GameObject* const open = menu->wristMenuOpen();
    if (!il2::alive(open)) {
        COOP_WARN("panel: this wrist menu has no inside");
        return false;
    }
    auto* const chat_button = il2::get_component_in_children<::game::WristMenuNotificationButton>(open, true);
    if (!chat_button || !is_whole_button(chat_button)) {
        COOP_WARN("panel: this wrist menu has no chat button, so there is no place for the co-op button");
        return false;
    }

    // If anything below throws, nothing stays behind.
    struct Undo {
        WristView* view;
        ~Undo() {
            if (view) guard(view->feature_, "taking the panel out again", [&] { view->remove(); });
        }
    } undo{this};

    menu_ = menu;
    menu_open_ = open;
    chat_button_ = chat_button;
    if (auto* chat = chat_button->_wristMenuNotificationPanel().get(); il2::alive(chat)) chat_ = chat;
    Transform* const place = chat_button->get_transform()->get_parent();

    nursery_ = make_nursery(place);

    GameObject* const toggle = sleeping_copy(chat_button->get_gameObject(), nursery_, "Coop Toggle");
    copies_++;
    il2::destroy_now(il2::get_component<::game::WristMenuNotificationButton>(toggle));  // it turns grey without messages
    if (auto* counter = il2::get_component_in_children<::game::WristMenuNotificationCountBubble>(toggle, true)) il2::destroy_now(counter->get_gameObject());
    toggle_ = std::make_unique<Key>(feature_, toggle, [this] { toggled_(); });
    toggle_->text->set_text(kIcon);
    toggle->get_transform()->SetParent(place, false);
    const Vec2 beside = il2::get_component<RectTransform>(chat_button)->get_anchoredPosition();
    il2::get_component<RectTransform>(toggle)->set_anchoredPosition({beside.x + kBesideChat, beside.y});
    toggle->SetActive(true);  // the chat button hides itself in a scene without messages

    const bool panel = make_panel(chat_, place);
    undo.view = nullptr;
    COOP_INFO("panel: %s", panel ? "is in the wrist menu" : "the button is there, but it opens nothing");
    return true;
}

bool WristView::make_panel(::game::WristMenuNotificationPanel* chat, Transform* place) {
    const Originals originals = Originals::of(menu_open_);
    if (!chat || !originals.button) {
        COOP_WARN("panel: this wrist menu has no %s to copy", chat ? "button" : "side panel");
        return false;
    }

    GameObject* const panel = sleeping_copy(chat->get_gameObject(), nursery_, "Coop Panel");
    copies_++;
    il2::destroy_now(il2::get_component<::game::WristMenuNotificationPanel>(panel));
    if (auto* overlay = il2::get_component_in_children<::game::WristMenuNotificationOverlay>(panel, true)) il2::destroy_now(overlay->get_gameObject());
    // A page always fits. A scroll view would only take a press with a moving hand for scrolling.
    GameObject* inside = panel;
    if (auto* scroll = il2::get_component_in_children<::game::ScrollRect>(panel, true)) {
        inside = scroll->get_gameObject();
        const il2::UnityBase* const parts[] = {scroll->get_viewport(), scroll->get_horizontalScrollbar(), scroll->get_verticalScrollbar()};
        il2::destroy_now(scroll);
        for (const il2::UnityBase* part : parts)
            if (il2::alive(part)) il2::destroy_now(il2::get_component<Transform>(part)->get_gameObject());
    }
    if (auto* group = il2::get_component_in_children<::game::CanvasGroup>(panel, true)) {
        group->set_alpha(1);
        group->set_interactable(true);
        group->set_blocksRaycasts(true);
    }
    // As large as the panel itself, whatever they stand in.
    const Vec2 edge = inside == panel ? Vec2{} : il2::get_component<RectTransform>(inside)->get_sizeDelta();
    paper_.begin(originals, nursery_, inside->get_transform(), edge);
    finger_place_ = GameObject::New("Coop Finger Place");
    finger_place_->SetActive(false);
    finger_place_->get_transform()->SetParent(panel->get_transform(), false);

    panel->SetActive(false);
    panel->get_transform()->SetParent(place, false);
    panel_rect_ = il2::get_component<RectTransform>(panel);
    const Vec3 at = chat->_showPosition();
    panel_rect_->set_anchoredPosition({at.x, at.y});
    panel_ = panel;

    if (auto* player = ::game::Player::_instance().get(); il2::alive(player) && il2::alive(player->_uiInteractorsManager().get()))
        player->_uiInteractorsManager()->AddUIHolderNear(finger_place_);
    return true;
}

void WristView::remove() {
    open_ = was_visible_ = pinned_ = false;
    copies_ = 0;
    if (toggle_) il2::destroy(toggle_->object.get());
    toggle_.reset();
    paper_.end();
    il2::destroy(panel_.get());
    il2::destroy(nursery_.get());
    panel_.reset();
    panel_rect_.reset();
    nursery_.reset();
    finger_place_.reset();
    menu_.reset();
    menu_open_.reset();
    chat_button_.reset();
    chat_.reset();
}

bool WristView::prepare(bool letters) { return panel_.live() && paper_.prepare(letters ? kWantedForAName : kWanted); }

// ---- drawing

bool WristView::visible() const {
    GameObject* open = menu_open_.live();
    return open && il2::fast::active_in_hierarchy(open);
}

bool WristView::chat_is_open() const { return il2::alive(chat_.get()) && chat_->Visible(); }

/// As the game does it when its own button is pressed.
void WristView::close_chat() {
    if (!chat_is_open()) return;
    chat_->Hide();
    chat_button_->ResetHighlight();
}

bool WristView::draw(const View& view) {
    if (!toggle_ || !toggle_->object.live()) return true;
    bool all = true;
    if (view.open && !open_) paper_.reset_lights();
    if (panel_.live() && view.open) {
        const Layout layout = lay_out(view);
        all = paper_.draw(layout);
        panel_rect_->set_sizeDelta({kPanelWidth, layout.height});
        il2::fast::set_local_position(finger_place_->get_transform(), {kPanelWidth / 2, -layout.height / 2, 0});
    }
    if (panel_.live()) panel_->SetActive(view.open);
    toggle_->light(view.open);  // while the panel is open, as the chat button is for its own
    open_ = view.open;
    return all;
}

void WristView::update() {
    const bool now = visible();
    if (now && !was_visible_) {
        paper_.reset_lights();
        if (toggle_) toggle_->light(open_);
    }
    was_visible_ = now;
    // In the game fingers press only what does not hang on a hand. A menu that the player has pinned to the
    // world is such a thing.
    if (!finger_place_.live() || !il2::alive(menu_.get())) return;
    if (const bool pinned = now && open_ && menu_->worldLocked(); pinned != pinned_) {
        finger_place_->SetActive(pinned);
        pinned_ = pinned;
    }
}

}  // namespace coop::panel

#endif
