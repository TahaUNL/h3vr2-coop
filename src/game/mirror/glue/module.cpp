// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "il2/il2.hpp"

#include "game/bodies/bodies.hpp"
#include "game/items/items.hpp"
#include "game/local_player.hpp"
#include "game/mirror/glue/glass.hpp"
#include "game/mirror/mirror.hpp"
#include "mod/module.hpp"

namespace coop::mirror {

namespace {

namespace app = mod::app;

class MirrorModule final : public mod::Module {
public:
    MirrorModule() : Module("mirror") {}

    void scene_leaving() override {
        twins_.forget();
        glass_.clear();
    }

    void late(const mod::Frame& frame) override {
        const Pose* glass = bodies::glass();
        if (!glass) {
            if (!twins_.empty() && twins_.put_away(frame.now)) glass_.clear();
            return;
        }
        if (!glass_.stand(*glass)) twins_.forget();
        twins_.begin(*glass, local::player().eyes.p, frame.now);
        items::each_seen_on(app::self(), see_);
        for (const bodies::RemotePlayer& he : bodies::others())
            if (he.in_mirror) items::each_seen_on(he.peer, see_);
        twins_.end();
    }

    void numbers(std::string& line) override {
        if (!twins_.empty()) line += "things " + std::to_string(twins_.things()) + ", pictures " + std::to_string(twins_.twins());
    }

private:
    /// Of single pictures; it never switches the feature off.
    Feature pictures_{.name = "mirror", .trip_seconds = -1};
    Glass glass_{pictures_};
    Twins twins_{glass_};
    std::function<void(const items::Seen&)> see_ = [this](const items::Seen& s) {
        if (il2::alive(s.object)) glass_.paint(twins_.seen(key_of(s.object), s.at, s.scale, s.moves, s.made_of), s.paint);
    };
};

}  // namespace

std::unique_ptr<mod::Module> make_module() { return std::make_unique<MirrorModule>(); }

}  // namespace coop::mirror
