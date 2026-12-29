// The module behind content.hpp and ghost.hpp: prefabs come and go, ghosts are built and looked after.
#include "il2/il2.hpp"

#include "game/content.hpp"

#include "base/log.hpp"
#include "base/mutation.hpp"

#include "game/content/loader.hpp"
#include "game/content/loading.hpp"
#include "game/ghost/glue/small_assets.hpp"
#include "game/ghost/glue/yard.hpp"
#include "mod/module.hpp"

namespace coop::content {

namespace {

class ContentModule final : public mod::Module {
public:
    ContentModule() : Module("content") { ghost::glue::begin_yard(feature); }

    void install() override {
        keep_bundles(feature);
        ghost::glue::hook_ejection(feature);
        prefabs().keep_unused(false);
    }
    void session_started() override { prefabs().keep_unused(true); }
    void session_ended() override { prefabs().keep_unused(false); }
    /// For a guest somebody is there from the beginning.
    void world_opened() override {
        if (mod::app::is_client()) tell_of_the_pack();
    }
    void peer_joined(rep::PeerId) override { tell_of_the_pack(); }
    void scene_leaving() override { ghost::glue::clear_yard(); }

    void update(const mod::Frame& frame) override {
        if (!scene_is_loading()) clock_ += frame.dt;
        prefabs().update(clock_);
        ghost::glue::small_assets().update(clock_);
        ghost::glue::look_after_yard();
    }
    void late(const mod::Frame& frame) override { ghost::glue::end_frame_of_yard(frame.now, frame.dt); }

    /// What the others have had in their hands stays in memory for a while, and frames that do not come any more would let it go. The yard has
    /// looked around in this scene also when nobody was told yet that it is there.
    bool rest() override {
        ghost::glue::clear_yard();
        if (COOP_MUT("the_prefabs_stay")) return true;
        if (!scene_is_loading()) clock_ += mod::app::frame().dt;
        prefabs().keep_unused(false);
        prefabs().update(clock_);
        if (!ghost::glue::small_assets().let_go() || !prefabs().tidy()) return false;
        prefabs().each([](Index item, Role role, int users) { COOP_WARN("content: asleep, and somebody still uses %s (%d, by %d)", std::string(ref_id(item)).c_str(), int(role), users); });
        return true;
    }

    void numbers(std::string& line) override {
        line += "prefabs " + std::to_string(prefabs().count()) + ", ";
        ghost::glue::describe_yard(line);
    }

private:
    /// He shows them the gun that he has got for ordering early, and they look at his empty hand: neither of them would know why. Once after each start of the game.
    void tell_of_the_pack() {
        if (told_ || !more_than_the_game() || COOP_MUT("nobody_tells_him_that_it_is_not_seen")) return;
        told_ = true;
        mod::app::toast("Your extra pack", "The other players do not see what you have out of your extra pack of the game. You can use all of it as always.");
    }

    bool told_ = false;
    double clock_ = 0;  // stands still while the scene changes: whatever is loading then takes as long as that
};

}  // namespace

std::unique_ptr<mod::Module> make_module() { return std::make_unique<ContentModule>(); }

}  // namespace coop::content
