// What the machines of a level work with, in the game: one number for all vending machines, and the metal of each ammunition
// terminal.
#pragma once

#include <array>
#include <vector>

#include "game/world/glue/things.hpp"

namespace game {
struct SpawnModal;
struct UpgradeModal;
struct VendOS;
}  // namespace game

namespace coop::world::glue {

class Supplies {
public:
    Supplies(Parts& parts, Things& things) : parts_(parts), things_(things) {}

    /// See StockPort. The vending machines are looked for with the first question in a scene.
    bool read(int machine, StockPort::Stock& out);
    void set(int machine, const Units&);
    void clear();

private:
    void find_machines();
    void find_windows();
    ::game::VendOS* a_machine() const;
    void set_vending(const Units&);

    Parts& parts_;
    Things& things_;
    bool looked_ = false;
    std::vector<il2::Handle<::game::VendOS>> machines_;
    std::vector<il2::Handle<::game::SpawnModal>> purchases_;   // "Buy this?"
    std::vector<il2::Handle<::game::UpgradeModal>> upgrades_;  // "Upgrading this will cost"
    Units most_;
    /// Scene, mode and level to which the game says that the stock belongs. Only compared, never followed.
    std::array<const void*, 3> belongs_to_{};
    u32 begun_ = 0;
};

}  // namespace coop::world::glue
