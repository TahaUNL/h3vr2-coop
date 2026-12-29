// What the core of the leaderboards' words needs from the mod and from the game.
#pragma once

#include "game/scores/core.hpp"
#include "game/scores/glue/screen_sheet.hpp"

namespace game {
struct ChallengeSelectionPanel;
struct ChallengesHelper;
struct FacilityPanel;
struct SandboxPanel;
}  // namespace game

namespace coop::mod {
class Mod;
}

namespace coop::scores::glue {

class GamePort final : public Port {
public:
    GamePort(mod::Mod& mod, Feature& feature, std::function<void(const panel::Command&)> pressed) : mod_(mod), feature_(feature), sheet_(feature, std::move(pressed)) {}

    // ---- the mod
    void at_a_door() override;
    void without_it() override;
    void goes_in() override;
    bool note() const override;
    bool set_note(bool on) override;
    void say(std::string_view title, std::string_view text) override;

    // ---- the game
    bool show(const Way& way, const panel::View& view) override;
    void hide() override { sheet_.hide(); }
    void enter(const Way& way) override;
    void load(const Way& way) override;

    bool sheet_stands() const { return sheet_.stands(); }
    /// Once per frame, also while the mod sleeps: whoever has loaded a range for a course stands in its start room when it is there.
    void walk();
    void scene_leaving();

    // The terminal at which he stands last.
    il2::Handle<::game::FacilityPanel> bunkers;
    il2::Handle<::game::SandboxPanel> ranges;
    il2::Handle<::game::ChallengeSelectionPanel> challenges;

private:
    mod::Mod& mod_;
    Feature& feature_;
    ScreenSheet sheet_;
    il2::Handle<::game::ChallengesHelper> walks_;  // load() was for a course: this one knows whether it stands already
};

}  // namespace coop::scores::glue
