// The panel in the wrist menu of the scene that stands: the button beside the chat button, and the paper (paper.hpp) in the place of the
// game's own messages.
#pragma once

#include <functional>
#include <memory>

#include "game/panel/glue/paper.hpp"

namespace game {
struct WristMenuManager;
struct WristMenuNotificationButton;
struct WristMenuNotificationPanel;
}  // namespace game

namespace coop::panel {

class WristView {
public:
    /// Both are called from inside the game's own click: they may change the model, but not draw.
    /// `toggled`: the button beside the chat button.
    WristView(Feature& feature, std::function<void(const Command&)> pressed, std::function<void()> toggled);

    /// Puts the button and the closed panel into this menu. False when the menu lacks what they are made of; then
    /// nothing was added, and the log says what is missing.
    bool build(::game::WristMenuManager* menu);
    /// Takes everything out of the menu again. What has gone with its scene is only forgotten.
    void remove();
    bool built() const { return toggle_ != nullptr; }

    /// Makes one of the parts that the pages will need, so that no page has to wait for them. False: all are there.
    /// `letters`: also the many keys for a name. Without them that page makes its own when it is drawn.
    bool prepare(bool letters);

    /// The wrist menu is open.
    bool visible() const;
    /// The game's own messages are open in the place of the panel.
    bool chat_is_open() const;
    void close_chat();

    /// The view as a whole, whatever was there before.
    /// False: not everything is there yet, draw it again in the next frame.
    bool draw(const View& view);
    /// Every frame while the menu is there.
    void update();

    /// Copies made in this menu.
    int copies() const { return copies_ + paper_.copies(); }

private:
    bool make_panel(::game::WristMenuNotificationPanel* chat, ::game::Transform* place);

    Feature& feature_;
    std::function<void()> toggled_;

    // What the menu has.
    il2::Handle<::game::WristMenuManager> menu_;
    il2::Handle<::game::GameObject> menu_open_;
    il2::Handle<::game::WristMenuNotificationButton> chat_button_;
    il2::Handle<::game::WristMenuNotificationPanel> chat_;

    // What was added.
    il2::Handle<::game::GameObject> nursery_;
    std::unique_ptr<Key> toggle_;
    il2::Handle<::game::GameObject> panel_;
    il2::Handle<::game::RectTransform> panel_rect_;
    il2::Handle<::game::GameObject> finger_place_;
    Paper paper_;
    int copies_ = 0;  // besides those on the paper

    bool open_ = false;
    bool was_visible_ = false;
    bool pinned_ = false;
};

}  // namespace coop::panel
