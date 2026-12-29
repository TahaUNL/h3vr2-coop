// The sheet as objects of the game: over the whole screen of a terminal a dark ground that takes the rays, and before it a paper made of
// the parts of the wrist menu (panel/glue/paper.hpp). It is the last child of the page that is shown, whose canvas and raycasters are used: so
// it lies before everything on that page, and goes with it. Made when it is needed, destroyed when it is closed.
#pragma once

#include <functional>

#include "game/panel/glue/paper.hpp"

namespace coop::scores::glue {

class ScreenSheet {
public:
    /// `pressed`: from inside the game's own click.
    ScreenSheet(Feature& feature, std::function<void(const panel::Command&)> pressed) : paper_(feature, std::move(pressed)) {}

    /// `page`: a component of the screen that is shown. False: there is nothing to make it of.
    bool show(const il2::Object* page, const panel::View& view);
    void hide();
    /// It can be read: its page is there and switched on, and the player's head is near.
    bool stands() const;

private:
    bool make(const il2::Object* page);

    panel::Paper paper_;
    il2::Handle<::game::GameObject> cover_, nursery_;
    il2::Handle<::game::RectTransform> sheet_;
};

}  // namespace coop::scores::glue
