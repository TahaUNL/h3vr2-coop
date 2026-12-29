// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong/TimeManager.hpp"
#include "il2/il2.hpp"

#include "game/time.hpp"

namespace coop::timing {

float speed() {
    if (::game::TimeManager::Paused()) return 0;
    const float speed = ::game::TimeManager::GameTimeScale_backing();
    return speed > 0 ? speed : 1;  // before its first frame
}

bool slowed() {
    const float speed = ::game::TimeManager::GameTimeScale_backing();
    return speed > 0 && speed < 0.99f;
}

}  // namespace coop::timing
