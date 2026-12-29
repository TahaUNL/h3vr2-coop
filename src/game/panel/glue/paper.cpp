#if defined(__ANDROID__)

#include "game/panel/glue/paper.hpp"

#include <algorithm>
#include <utility>

#include "base/log.hpp"
#include "game/letters/letters.hpp"
#include "gen/Footlong/Pause.hpp"
#include "gen/Footlong/ReactiveButton.hpp"
#include "gen/Footlong/WristMenuButton.hpp"
#include "gen/Footlong/WristMenuScenePage.hpp"
#include "gen/Footlong/WristMenuStateButton.hpp"
#include "gen/Unity.TextMeshPro/TMP_Text.hpp"
#include "gen/Unity.TextMeshPro/TextAlignmentOptions.hpp"
#include "gen/Unity.TextMeshPro/TextOverflowModes.hpp"
#include "gen/Unity.TextMeshPro/TextWrappingModes.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/RectTransform.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.CoreModule/UnityEvent.hpp"
#include "gen/UnityEngine.UI/Button.hpp"
#include "gen/UnityEngine.UI/Button_ButtonClickedEvent.hpp"
#include "gen/UnityEngine.UI/Image.hpp"
#include "il2/hook.hpp"
#include "il2/unity.hpp"

namespace coop::panel {

using ::game::GameObject;
using ::game::ReactiveButton;
using ::game::RectTransform;
using ::game::TMP_Text;
using ::game::Transform;
using ::game::WristMenuButton;

namespace {

/// How far the parts stand in front of the paper, in units of the menu: like the game's own.
constexpr float kDepth[Piece::kKinds] = {0, -0.5f, -1.5f, -2, -2};
constexpr const char* kNames[Piece::kKinds] = {"Coop Ground", "Coop Line", "Coop Text", "Coop Button", "Coop Small Button"};

/// The place of a box is counted from the upper left corner of whatever it stands in.
void count_from_the_corner(RectTransform* rect) {
    rect->set_anchorMin({0, 1});
    rect->set_anchorMax({0, 1});
    rect->set_pivot({0.5f, 0.5f});
}

void set_up_text(TMP_Text* text, float font, ::game::TextAlignmentOptions alignment) {
    text->set_raycastTarget(false);
    text->set_enableAutoSizing(false);
    text->set_fontSize(font);
    text->set_alignment(alignment);
    text->set_textWrappingMode(::game::TextWrappingModes::NoWrap);  // the lines are broken already
    text->set_overflowMode(::game::TextOverflowModes::Overflow);
    text->set_text("");
}

/// All keys that there are, for the hook on the game's click. And a click on its way through the game.
struct Clicks {
    std::vector<Key*> keys;
    Key* clicked = nullptr;
    bool heard = false, told = false;
};
Clicks& clicks() {
    static Clicks all;
    return all;
}

}  // namespace

bool is_whole_button(const il2::Object* from) {
    Transform* at = il2::get_component<Transform>(from);
    return at && at->Find("Border") && at->Find("Highlight") && il2::get_component<ReactiveButton>(from) && il2::get_component_in_children<TMP_Text>(from, true);
}

Originals Originals::of(GameObject* inside) {
    // The big button of the page with the sandbox tools; else any other one of that page; else a tab.
    Originals found;
    if (auto* page = il2::get_component_in_children<::game::WristMenuScenePage>(inside, true)) {
        Transform* usual = page->get_transform()->Find("Canvas/Layout/Sandbox Stuff/Sandbox Cleanup Buttons/Sandbox Button Clear Empty Mags");
        if (usual && is_whole_button(usual)) found.button = usual->get_gameObject();
        if (!found.button)
            for (ReactiveButton* b : *il2::get_components<ReactiveButton>(page, il2::kChildren | il2::kInactiveToo))
                if (!found.button && is_whole_button(b)) found.button = b->get_gameObject();
    }
    if (auto* tab = found.button ? nullptr : il2::get_component_in_children<::game::WristMenuStateButton>(inside, true); tab && is_whole_button(tab)) found.button = tab->get_gameObject();
    if (!found.button) return found;
    Transform* const line = inside->get_transform()->Find("WristMenuCanvas/TopMenuBar/Background/Divider");
    if (line && il2::get_component<::game::Image>(line)) found.plate = line->get_gameObject();
    else COOP_WARN("panel: this wrist menu has no line to copy: lists have no dark ground");
    return found;
}

GameObject* make_nursery(Transform* beside) {
    GameObject* nursery = GameObject::New("Coop Nursery");
    nursery->SetActive(false);
    nursery->get_transform()->SetParent(beside, false);
    return nursery;
}

/// Under a parent that is not active none of its scripts runs, so they can be taken off.
GameObject* sleeping_copy(GameObject* original, GameObject* nursery, const char* name) {
    GameObject* clone = il2::instantiate(original, nursery->get_transform());
    clone->set_name(name);
    return clone;
}

void to_layer(GameObject* object, i32 layer) {
    for (Transform* t : *il2::get_components<Transform>(object, il2::kChildren | il2::kInactiveToo)) t->get_gameObject()->set_layer(layer);
}

// ---- a button

Key::Key(Feature& feature, GameObject* clone, std::function<void()> pressed)
    : object(clone), text(il2::get_component_in_children<TMP_Text>(clone, true)), pressed_(std::move(pressed)) {
    if (auto* tab = il2::get_component<::game::WristMenuStateButton>(clone)) il2::destroy_now(tab);
    auto* button = il2::get_component<ReactiveButton>(clone);
    button->OnClick() = ::game::UnityEvent::New();  // the old one calls a function of the game
    if (auto* base = il2::get_component<::game::Button>(clone)) {
        if (base->get_onClick()->GetPersistentEventCount() > 0) il2::fail("the original of a button does something by itself");
        base->set_interactable(true);
    }
    Transform* at = clone->get_transform();
    auto* light = il2::add_component<WristMenuButton>(clone);
    light->Outline() = at->Find("Border")->get_gameObject();
    light->Fill() = at->Find("Highlight")->get_gameObject();
    light->ResetHighlight();  // in the scene both are on
    button_ = button;
    light_ = light;
    listener_ = il2::listen(feature, "press", button->OnClick().get(), &::game::UnityEvent::AddListener, &::game::UnityEvent::RemoveListener, [this] { press(); });
    clicks().keys.push_back(this);
}

Key::~Key() {
    std::erase(clicks().keys, this);
    if (clicks().clicked == this) clicks().clicked = nullptr;
    listener_.stop();
}

void Key::press() {
    clicks().heard = true;
    pressed_();
}

void Key::light(bool on) {
    if (!on) return light_->ResetHighlight();
    light_->Fill()->SetActive(true);
    light_->Outline()->SetActive(true);
}

void Key::install_second_way(Feature& feature) {
    using Click = il2::Hook<ReactiveButton::M::OnPointerClick>;
    Click::before(feature, [](ReactiveButton* self, ::game::PointerEventData*) {
        Clicks& c = clicks();
        c.heard = false;
        const auto key = std::find_if(c.keys.begin(), c.keys.end(), [&](const Key* k) { return self && k->button_.get() == self; });
        c.clicked = key == c.keys.end() ? nullptr : *key;
        // Then the game does not count the click either.
        if (c.clicked && (self->get_Disabled() || ::game::Pause::get_IsPaused())) c.clicked = nullptr;
    }, il2::Order::First);
    Click::after(feature, [](ReactiveButton*, ::game::PointerEventData*, bool ran) {
        Clicks& c = clicks();
        Key* key = std::exchange(c.clicked, nullptr);
        if (!key || !ran || c.heard) return;
        if (!std::exchange(c.told, true)) COOP_WARN("panel: the buttons do not hear their own clicks, the hook does it for them");
        key->press();
    });
}

// ---- a paper

void Paper::begin(const Originals& originals, GameObject* nursery, Transform* inside, Vec2 edge, i32 layer) {
    end();
    button_ = originals.button.get();
    plate_ = originals.plate.get();
    nursery_ = nursery;
    layer_ = layer;
    for (il2::Handle<Transform>* part : {&grounds_, &texts_, &buttons_}) {
        auto* rect = il2::add_component<RectTransform>(GameObject::New("Coop Layer"));  // takes the place of its Transform
        rect->SetParent(inside, false);
        rect->set_anchorMin({0, 0});
        rect->set_anchorMax({1, 1});
        rect->set_pivot({0.5f, 0.5f});
        rect->set_anchoredPosition({0, 0});
        rect->set_sizeDelta({-edge.x, -edge.y});
        if (layer >= 0) rect->get_gameObject()->set_layer(layer);
        *part = rect;
    }
}

void Paper::end() {
    for (auto& pool : slots_) pool.clear();
    button_.reset();
    plate_.reset();
    nursery_.reset();
    grounds_.reset();
    texts_.reset();
    buttons_.reset();
    copies_ = 0;
}

/// Null: there is nothing to make it from.
Paper::Slot* Paper::make(Piece::Kind kind) {
    auto slot = std::make_unique<Slot>();
    const auto copy = [&](GameObject* original) {
        copies_++;
        return sleeping_copy(original, nursery_, kNames[int(kind)]);
    };
    Transform* layer = nullptr;
    if (kind == Piece::Kind::Shade || kind == Piece::Kind::Line) {
        if (!il2::alive(plate_.get())) return nullptr;
        layer = grounds_;
        slot->object = copy(plate_);
        auto* image = il2::get_component<::game::Image>(slot->object);
        image->set_raycastTarget(false);
        if (kind == Piece::Kind::Shade) {  // like the bar behind the tabs
            image->set_color({0, 0, 0, 0.5f});
            image->set_pixelsPerUnitMultiplier(25);
        }
    } else if (kind == Piece::Kind::Text) {
        layer = texts_;
        slot->object = copy(il2::get_component_in_children<TMP_Text>(button_, true)->get_gameObject());
        slot->text = il2::get_component<TMP_Text>(slot->object);
        set_up_text(slot->text, kSmallFont, ::game::TextAlignmentOptions::Left);
    } else {
        layer = buttons_;
        slot->object = copy(button_);
        slot->key = std::make_unique<Key>(feature_, slot->object, [this, at = slot.get()] {
            if (at->active) pressed_(at->shown.command);
        });
        slot->text = slot->key->text.get();
        set_up_text(slot->text, kButtonFont, ::game::TextAlignmentOptions::Center);
    }
    if (layer_ >= 0) to_layer(slot->object, layer_);
    slot->rect = il2::get_component<RectTransform>(slot->object);
    slot->object->SetActive(false);
    slot->rect->SetParent(layer, false);
    count_from_the_corner(slot->rect);
    slot->shown.kind = kind;
    slot->shown.font = kind == Piece::Kind::Text ? kSmallFont : kButtonFont;
    auto& pool = slots_[int(kind)];
    pool.push_back(std::move(slot));
    return pool.back().get();
}

bool Paper::prepare(const int (&wanted)[Piece::kKinds]) {
    if (!grounds_.live()) return false;
    for (int kind = 0; kind < Piece::kKinds; kind++)
        if (int(slots_[kind].size()) < wanted[kind] && make(Piece::Kind(kind))) return true;
    return false;
}

bool Paper::show(Slot& s, const Piece& p, bool others_wait) {
    if (s.text && s.shown.text != p.text && !letters::get_ready(p.text, others_wait)) {
        hide(s);
        return false;
    }
    if (!(s.shown.box == p.box)) {
        s.rect->set_sizeDelta({p.box.width, p.box.height});
        s.rect->set_anchoredPosition3D({p.box.x + p.box.width / 2, -(p.box.y + p.box.height / 2), kDepth[int(p.kind)]});
    }
    if (s.text && s.shown.font != p.font) s.text->set_fontSize(p.font);
    if (s.text && s.shown.text != p.text) letters::write(s.text, p.text);
    s.shown = p;
    if (s.active) return true;
    if (s.key) s.key->light(false);  // it was hidden while a ray was on it, perhaps
    s.object->SetActive(true);
    s.active = true;
    return true;
}

void Paper::hide(Slot& s) {
    if (!s.active) return;
    s.object->SetActive(false);
    s.active = false;
}

void Paper::reset_lights() {
    for (auto& pool : slots_)
        for (auto& slot : pool)
            if (slot->active && slot->key) slot->key->light(false);
}

bool Paper::draw(const Layout& layout) {
    bool all = true;
    size_t used[Piece::kKinds] = {};
    for (const Piece& piece : layout.pieces) {
        auto& pool = slots_[int(piece.kind)];
        size_t& n = used[int(piece.kind)];
        Slot* slot = n < pool.size() ? pool[n].get() : make(piece.kind);
        if (!slot) continue;
        all &= show(*slot, piece, !all);
        n++;
    }
    for (int kind = 0; kind < Piece::kKinds; kind++)
        for (size_t i = used[kind]; i < slots_[kind].size(); i++) hide(*slots_[kind][i]);
    return all;
}

}  // namespace coop::panel

#endif
