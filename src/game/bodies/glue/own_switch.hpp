// "Show my body" among the settings of the game, in the configurator of every Vendo (map 11, 4.3): one more switch at the
// end of the page "misc". The game does not know it. It is no setting of the game and stands in none of its lists, so
// nothing of it gets into the player's save, and nothing breaks when it is gone.
#pragma once

#include <functional>
#include <string_view>
#include <vector>

#include "il2/guard.hpp"
#include "il2/runtime.hpp"

namespace game {
struct ConfiguR;
struct VendOSToggle;
}  // namespace game

namespace coop::bodies::glue {

class OwnSwitch {
public:
    /// `turned`: my player has pressed it.
    OwnSwitch(Feature& feature, std::function<void(bool)> turned) : feature_(feature), turned_(std::move(turned)) {}
    void install();
    /// How it stands. It can be turned in the co-op panel too.
    void show(bool on);
    void scene_leaving();

private:
    struct One {
        il2::Handle<::game::ConfiguR> app;
        il2::Handle<::game::VendOSToggle> toggle;
    };
    void page_opened(::game::ConfiguR*, std::string_view page);
    ::game::VendOSToggle* add_to(::game::ConfiguR*);

    Feature& feature_;
    std::function<void(bool)> turned_;
    std::vector<One> all_;  // of those whose page has been open
    bool on_ = true;
};

}  // namespace coop::bodies::glue
