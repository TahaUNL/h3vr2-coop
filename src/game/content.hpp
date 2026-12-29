// What the game calls an item, as a number that every machine understands; every other definition of the game by
// its reference id; and the prefabs of items, kept in memory for as long as somebody needs them.
#pragma once

#include <memory>
#include <string_view>

#include "base/types.hpp"

namespace il2 {
struct Object;
template <class T>
T* try_cast(Object* o);  // il2/runtime.hpp, for those who call asset<T>()
}  // namespace il2

namespace game {
struct GameObject;
struct ItemDef;
}  // namespace game

namespace coop::mod {
class Module;
}

namespace coop::content {

/// Place in the table of all item definitions that come with the game, sorted by reference id. The same number is the same item on every
/// machine with the same table_hash(). Rounds, magazines and clothes are items too. What somebody has out of another pack has no number: only his machine knows it.
using Index = u16;
inline constexpr Index kNone = 0xFFFF;

/// The game has loaded its definitions. Before that the table is empty.
bool ready();
/// Over all reference ids of the table; 0 before ready(). Players with different ones cannot play together.
u64 table_hash();
int count();

/// This game has items that are not in the table. False for nearly everybody, and then nobody need ask only_here().
bool more_than_the_game();
/// Such an item: the others need not have it, and could neither show nor build it. False for null.
bool only_here(const ::game::ItemDef* definition);
/// What the others are told of a round out of a pack, and of what an enemy carries: that of the game which is most like it (the same calibre; a gun that fires the same, a club that hurts as much). So they
/// see the gun with the rounds in it, and what the enemy has in his hand, and are hurt by it. For what has a number it is that; kNone for all else, for null, and when there is nothing like it.
Index stand_in(::game::ItemDef* definition);
/// A number for what only this game has, too: behind those of the table. item(), ref_id() and Prefab know it. It means nothing on any other machine and is never sent: for what my player alone sees.
Index number_here(const ::game::ItemDef* definition);
/// kNone for null and for what is not in the table.
Index index_of(const ::game::ItemDef* definition);
Index index_of(std::string_view ref_id);
/// Null for kNone and for numbers that nothing has.
::game::ItemDef* item(Index);
/// "extref://footlong.base/..."; empty for kNone and for numbers that nothing has.
std::string_view ref_id(Index);

/// Any definition of the game by its reference id (sosig profile, scene, reticle, sound ...). Null when this build
/// does not have it. Asking again costs a look into a table.
il2::Object* find_asset(std::string_view ref_id);
/// The same, and null too when it is something else than a T.
template <class T>
T* asset(std::string_view ref_id) {
    return il2::try_cast<T>(find_asset(ref_id));
}

/// Which prefab of an item.
enum class Role : u8 {
    Main,       // the item itself
    Worn,       // what the local player sees of it while he wears it
    SosigWorn,  // on the body of a sosig, skinned
    GloveWorn,  // the two hands of a pair of gloves
};

/// Keeps a prefab in memory. It is loaded in the background; all who want the same one share it, and it is given back
/// once, when nobody needs it any more. Meshes and materials of the prefab vanish with it: destroy everything that
/// shows them at the latest in the frame in which the last Prefab goes.
///
/// Whoever makes a real item holds one first and waits until it is ready: Items.SpawnItem and everything that restores
/// saved objects stand still until a prefab is loaded that is not there. Nothing begins to load while the game changes
/// the scene.
class Prefab {
public:
    Prefab() = default;
    explicit Prefab(Index, Role = Role::Main);
    ~Prefab();
    Prefab(Prefab&&) noexcept;
    Prefab& operator=(Prefab&&) noexcept;

    /// It can be used now.
    bool ready() const;
    /// The item has no such prefab, or it cannot be loaded.
    bool failed() const;
    /// Null until ready(). An asset: read it or instantiate it, never change it.
    ::game::GameObject* get() const;

private:
    struct Shared;
    Shared* shared_ = nullptr;
};

/// The module behind this header and behind ghost/ghost.hpp. It comes first in the list of the mod.
std::unique_ptr<mod::Module> make_module();

}  // namespace coop::content
