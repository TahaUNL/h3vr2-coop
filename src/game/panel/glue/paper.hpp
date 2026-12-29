// A view (view_model.hpp) as objects of the game, wherever it is to stand: the panel in the wrist menu, a sheet at a terminal. All parts are
// copies of parts that the wrist menu has already, so they look like the rest of the game, and rays and highlights work by themselves.
// The originals are only read.
//
// Nothing is decided here: what stands where comes from lay_out(), what a press means from the piece that was drawn. Only what has
// changed since the last draw() is touched.
#pragma once

#include <functional>
#include <memory>
#include <vector>

#include "game/panel/layout.hpp"
#include "il2/delegate.hpp"
#include "il2/runtime.hpp"

namespace game {
struct GameObject;
struct ReactiveButton;
struct RectTransform;
struct TMP_Text;
struct Transform;
struct WristMenuButton;
}  // namespace game

namespace coop::panel {

/// A button of the game with everything that ours are made of.
bool is_whole_button(const il2::Object* from);

/// Parts of the wrist menu.
struct Originals {
    il2::Handle<::game::GameObject> button;  // null: this menu has none that could be copied
    il2::Handle<::game::GameObject> plate;   // null: lists have no dark ground
    /// `inside`: what is to be seen of an open wrist menu. The log says what is missing.
    static Originals of(::game::GameObject* inside);
};

/// Something under which nothing wakes up. `beside`: where the copies are to stand later.
::game::GameObject* make_nursery(::game::Transform* beside);
::game::GameObject* sleeping_copy(::game::GameObject* original, ::game::GameObject* nursery, const char* name);
/// For whatever hangs below it too.
void to_layer(::game::GameObject* object, i32 layer);

/// Turns the copy of a button of the game into one of ours: what it did is gone, how it lights up stays.
class Key {
public:
    /// `pressed` is called from inside the game's own click: nothing may be made, drawn or destroyed then.
    Key(Feature& feature, ::game::GameObject* clone, std::function<void()> pressed);
    ~Key();
    Key(const Key&) = delete;
    Key& operator=(const Key&) = delete;

    /// As if a ray lay on it, or not.
    void light(bool on);

    const il2::Handle<::game::GameObject> object;
    const il2::Handle<::game::TMP_Text> text;

    /// Once. The listener in the button's own event is enough, and so is the hook that this puts in, which has worked on the headset. A press
    /// that the listener has passed on is not passed on again.
    static void install_second_way(Feature& feature);

private:
    void press();

    il2::Handle<::game::ReactiveButton> button_;
    il2::Handle<::game::WristMenuButton> light_;
    std::function<void()> pressed_;
    il2::Subscription listener_;
};

class Paper {
public:
    Paper(Feature& feature, std::function<void(const Command&)> pressed) : feature_(feature), pressed_(std::move(pressed)) {}

    /// Its parts will hang below `inside`, and are counted from the upper left corner of that. `edge`: by how much `inside` is smaller than the
    /// paper. `layer`: for what is made; negative: that of the originals.
    void begin(const Originals& originals, ::game::GameObject* nursery, ::game::Transform* inside, Vec2 edge = {}, i32 layer = -1);
    /// Forgets everything. The objects go with what they hang below.
    void end();

    /// Makes one of so many parts of each kind, so that no page has to wait for them. False: all are there.
    bool prepare(const int (&wanted)[Piece::kKinds]);
    /// False: a name has letters that are still being drawn (letters::get_ready), and what it stands in is not seen yet. Then it is to be drawn again a frame
    /// later.
    bool draw(const Layout& layout);
    /// Whatever was under a ray when it was hidden has never heard that the ray is gone.
    void reset_lights();
    /// Copies made.
    int copies() const { return copies_; }

private:
    struct Slot {
        Piece shown;
        bool active = false;
        il2::Handle<::game::GameObject> object;
        il2::Handle<::game::RectTransform> rect;
        il2::Handle<::game::TMP_Text> text;  // null: there is none
        std::unique_ptr<Key> key;            // null: it is no button
    };
    Slot* make(Piece::Kind kind);
    bool show(Slot& slot, const Piece& piece, bool others_wait);
    void hide(Slot& slot);

    Feature& feature_;
    std::function<void(const Command&)> pressed_;
    il2::Handle<::game::GameObject> button_, plate_, nursery_;
    il2::Handle<::game::Transform> grounds_, texts_, buttons_;  // one in front of the other
    i32 layer_ = -1;
    std::vector<std::unique_ptr<Slot>> slots_[Piece::kKinds];
    int copies_ = 0;
};

}  // namespace coop::panel
