// What the core of the stores needs from the game and from the items. The glue answers with the game's classes, the tests with a made-up hub. Nothing here
// decides anything, and nothing throws. A store is named by its number (stores.hpp).
#pragma once

#include <span>
#include <vector>

#include "base/types.hpp"
#include "rep/types.hpp"

namespace coop::stores {

/// Of a box that a store has for sale (items::Core::each_for_sale).
struct Good {
    int store = 0;
    u32 thing = 0;                         // the object of it that stands here. 0: there is none
    rep::EntityId entity = rep::kNoEntity;  // kNoEntity: nobody else has heard of it
};

class Port {
public:
    virtual ~Port() = default;

    // ---- the stores of this scene

    /// 0: it has none.
    virtual int count() = 0;
    /// Its object is switched on. The game switches it off when its merchant has not been found.
    virtual bool stands_open(int store) = 0;
    /// Nobody has opened it yet: its merchant has never come.
    virtual bool untouched(int store) = 0;
    /// My player's own save says that he has found its merchant.
    virtual bool found(int store) = 0;
    /// The game's own Start(), which has been held back: merchant, goods, everything.
    virtual void start(int store) = 0;
    virtual void call_merchant(int store) = 0;
    /// How it is with its merchant. Dead: `Common` when it is the death of the one whom all have in common: that is the host's business.
    enum class Death : u8 { None, Own, Common };
    virtual Death death(int store) = 0;
    /// What the game does when a merchant dies. It has not been told of this one.
    virtual void mourn(int store) = 0;
    /// Its merchant is gone or dead: nobody can pay there.
    virtual bool sells_to_nobody(int store) = 0;

    // ---- its goods

    /// Both scanners forget what they were about to do.
    virtual void stop_scanners(int store) = 0;
    /// The game knows of no box in there any more, and every place on the shelves can be given away again. The boxes themselves are not touched.
    virtual void forget_goods(int store) = 0;
    /// Something is written down in my player's save.
    virtual bool has_saved_goods(int store) = 0;
    /// The save of the stores has changed and does not know it.
    virtual void save_has_changed() = 0;
    enum class Filled : u8 { More, Working, Done, Failed };
    /// Puts my player's own goods on the shelves, those that are written down or, when there are none, new ones: a step at a time, `step` from 0. More: this one is done. Working:
    /// not yet, ask again. `at_once`: there is no later frame.
    virtual Filled fill(int store, int step, bool at_once) = 0;
    /// This is what the store has for sale.
    virtual void list(int store, std::span<const u32> things) = 0;
    /// The same, by what stands in the scene. Without the items nobody else can say it.
    virtual void list_what_is_there(int store) = 0;
    /// Writes down what it has for sale.
    virtual void save(int store) = 0;

    // ---- the items

    /// Another number when something about the next one has changed.
    virtual u64 goods_version() = 0;
    virtual void goods(std::vector<Good>& out) = 0;
};

}  // namespace coop::stores
