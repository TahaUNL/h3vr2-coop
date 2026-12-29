// Steel targets and the plates of spinners: things that break or fall, but on items that are set up in a sandbox. They
// are shared for as long as the real object of the item is here (World::add_parts).
#pragma once

#include "game/world/glue/things.hpp"

#include <map>
#include <unordered_map>
#include <vector>

#include "game/world/core.hpp"

namespace game {
struct GameObject;
struct ItemDef;
}  // namespace game

namespace coop::world::glue {

class Targets {
public:
    Targets(World& core, Parts& parts, Things& things) : core_(core), parts_(parts), things_(things) {}

    /// Once: its hook.
    void install();
    /// When a level is shared from now on: what stands in the scene did not come through the hook, or it did in an
    /// earlier session.
    void look_around();
    void update();
    void forget();

private:
    struct Item {
        il2::Handle<::game::GameObject> object;
        std::vector<int> numbers;
        u32 visit = 0;
    };
    struct Fresh {
        il2::Handle<::game::GameObject> object;
        int asked = 0;  // so many times whether the registry knows it
    };
    void take_in(rep::EntityId id, ::game::GameObject* object);
    void give_up(Item& item, rep::EntityId id);

    World& core_;
    Parts& parts_;
    Things& things_;
    std::vector<Fresh> fresh_;                            // new, and not in the registry yet
    std::unordered_map<const void*, bool> with_parts_;    // definition → has things that break or fall
    std::map<rep::EntityId, Item> items_;
    int frame_ = 0;
};

}  // namespace coop::world::glue
