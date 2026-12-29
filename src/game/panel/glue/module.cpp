#if defined(__ANDROID__)

#include <utility>

#include "base/log.hpp"
#include "game/letters/letters.hpp"
#include "game/panel/glue/messages.hpp"
#include "game/panel/glue/view.hpp"
#include "game/panel/mod_link.hpp"
#include "game/panel/panel.hpp"
#include "game/panel/toasts.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/WristMenuManager.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "il2/fast.hpp"
#include "il2/unity.hpp"
#include "mod/app.hpp"
#include "mod/clock.hpp"
#include "mod/mod.hpp"
#include "mod/work.hpp"

namespace coop::panel {

namespace {

class PanelModule final : public mod::Module {
public:
    explicit PanelModule(mod::Mod& mod)
        : Module("panel"), mod_(mod), link_(mod), model_(link_), view_(feature, [this](const Command& c) { model_.press(c); }, [this] { toggle(); }) {
        feature = always_awake("panel");  // from here he hosts, joins and switches the mod on again
        only_ = this;
        mod::g_app.toast = [](const char* title, const char* text) {
            only_->toasts_.push(title, text, mod::seconds());
        };
        mod::g_app.has_read = [](const char* title, const char* text, bool briefly) {
            return !only_->feature.on() || only_->toasts_.has_read(title, text, only_->model_.open() && only_->view_.visible(), mod::app::frame().now, briefly);
        };
    }

    void install() override {
        // Without it the buttons still hear their own clicks.
        guard(feature, "clicks", [&] { Key::install_second_way(feature); });
    }

    void scene_ready() override {
        auto* menu = il2::get_component_in_children<::game::WristMenuManager>(::game::Player::_instance().get(), true);
        if (menu) menu_ = menu->get_gameObject();
        build_when_awake();
        if (!view_.built()) COOP_INFO("panel: %s", menu ? "the wrist menu of this scene sleeps" : "there is no wrist menu in this scene");
    }

    void scene_leaving() override {
        mod::work::cancel(preparing_);
        mod::work::cancel(preparing_letters_);
        letters_ = false;
        menu_.reset();
        model_.close();
        view_.remove();
        toasts_.scene_goes(mod::seconds());
    }

    void update(const mod::Frame& frame) override {
        if (menu_) build_when_awake();
        view_.update();
        if (model_.open() && view_.chat_is_open()) model_.close();
        if (!model_.waits(view_.visible(), frame.now)) {
            changed_ |= model_.update(model_.open() ? link_.facts(frame.now) : link_.state_only(), frame.now);
            changed_ = changed_ && view_.built() && !view_.draw(model_.view());
        }
        // From here one step leads to the keys for a name.
        if (model_.page() == Model::Page::Options && view_.built() && !std::exchange(letters_, true))
            preparing_letters_ = mod::work::add(feature, "keys for a name", 0, [this] { return !view_.prepare(true); }, mod::work::Lives::World);
        if (toasts_.waiting() > 0 && !frame.black && messages_are_free() && letters::get_ready(toasts_.first(frame.now).text))
            if (const auto toast = toasts_.next(frame.now)) give_message(*toast);
        mod_.sees(toasts_.waiting() > 0, model_.open() && view_.visible());
    }

private:
    /// The button was pressed: one side panel at a time.
    void toggle() {
        if (!model_.open()) view_.close_chat();
        model_.toggle();
    }

    /// Where the player has no hands yet his wrist menu sleeps. Copies of what has never been awake would be
    /// halves, so that one is left alone until the game wakes it.
    void build_when_awake() {
        ::game::GameObject* const menu = menu_.live();
        if (menu && !il2::fast::active_in_hierarchy(menu)) return;
        menu_.reset();  // one try: what is missing in it now will not come
        if (menu && view_.build(il2::get_component<::game::WristMenuManager>(menu)))
            preparing_ = mod::work::add(feature, "parts of the panel", -30, [this] { return !view_.prepare(false); }, mod::work::Lives::World);
    }

    mod::Mod& mod_;
    ModLink link_;
    Model model_;
    WristView view_;
    Toasts toasts_;
    static inline PanelModule* only_ = nullptr;  // it lives as long as the mod

    il2::Handle<::game::GameObject> menu_;  // nothing was built into it yet
    bool changed_ = false;
    mod::JobId preparing_ = 0, preparing_letters_ = 0;
    bool letters_ = false;  // their keys are being made, or there
};

}  // namespace

std::unique_ptr<mod::Module> make_module(mod::Mod& mod) { return std::make_unique<PanelModule>(mod); }

}  // namespace coop::panel

#endif
