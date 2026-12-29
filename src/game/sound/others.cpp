#include "game/sound/others.hpp"

#include <string_view>

#include "base/mutation.hpp"

namespace coop::sound {

StandIn for_others(const Table& table, const Event& event) {
    const int row = table.find(event);
    if (row < 0 || table[row].others == kItself || COOP_MUT("friends_fire_in_my_hand")) return {event};
    const Row& r = table[row];
    return {r.others >= 0 && r.others < table.size() ? table[r.others].event : Event{}, r.intensity};
}

Event shot_for_others(const Table& table, Gun gun, bool suppressed) {
    static constexpr const char* kShots[2][3] = {
        {"event:/Sfx/Wpn/Bot/Shots/Pistol/bwpn_Pistol_Shot_A", "event:/Sfx/Wpn/Bot/Shots/Rifle/bwpn_RifleIntermediate_Shot_A", "event:/Sfx/Wpn/Bot/Shots/Shotgun/bwpn_Shotgun_Shot_A"},
        {"event:/Sfx/Wpn/Bot/Shots/Suppressed/bwpn_Suppressed_Pistol_Shot", "event:/Sfx/Wpn/Bot/Shots/Suppressed/bwpn_Suppressed_IntermediateRifle_Shot",
         "event:/Sfx/Wpn/Bot/Shots/Suppressed/bwpn_Suppressed_Shotgun_Shot"},
    };
    const int row = table.find(std::string_view(kShots[suppressed][size_t(gun)]));
    return row >= 0 ? table[row].event : Event{};
}

}  // namespace coop::sound
