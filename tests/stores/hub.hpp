// A made-up hub for each of up to four machines: stores with shelves, merchants, scanners and a save, whose game does what the real one does. The boxes are things of the made-up world of the
// items, and both cores are the real ones.
#pragma once

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "game/stores/core.hpp"
#include "items/party.hpp"

namespace coop::stores {

using items::Machine;
using items::Object;
using items::Party;
using items::Soul;
using items::Thing;
using items::World;

/// What is written down of a box. The soul says which one it is: his own goods have to be the same ones afterwards.
struct Saved {
    Soul soul = 0;
    int price = 0;
    friend bool operator==(const Saved&, const Saved&) = default;
};

/// What stays when the scene goes.
struct Save {
    int flag[kMost + 1] = {};                       // 1: heard of, 2: found
    std::map<int, std::vector<Saved>> stock;        // in memory
    std::map<int, std::vector<Saved>> file;         // what would be there after a crash: SetDirty() writes it with the next save of the game
    int writes = 0;                                 // so often SaveStore has gone through
    int money = 1000;
    int bought = 0;                                 // PurchaseFromStore
};

struct Counter {
    std::set<Thing> near;   // boxes whose code is in the beam
    struct Scan {
        Thing box = 0;
        double due = 0;     // the beam runs so long
        double since = -1;  // it was due, and has waited since
    };
    std::optional<Scan> scan;
    int errors = 0, sold = 0;
};

/// One machine's hub.
class Shelves final : public Port {
public:
    Shelves(Party& party, int machine, Save& save) : party(party), id(machine), save_(save) {}

    Party& party;
    const int id;
    Save& save_;
    Core core{*this};
    Tills tills;
    int goods_of_each = 3;
    int stores = 3;                  // of the scene
    bool people_are_common = true;   // the feature of the people is on
    int breaks_at = -1;              // this step of a filling cannot be done
    int no_place_for = -1;           // … and for the box of this one there is no place on the shelves: the game leaves it out
    int loads_for = 0;               // frames, until a picture is there
    double fails_until = 0;

    struct Store {
        bool there = false, open = false, started = false, called = false;
        bool dead = false;
        bool hears = false;          // MerchantDied() listens
        std::vector<Thing> list;     // boxesForSale
        int places = 0;              // given away on its shelves
        int mourned = 0;
        Counter counter;
    } at[kMost + 1];

    World& world() { return *machine().world; }
    Machine& machine() { return *party.machines[id]; }
    /// The scripts of the new scene run.
    void scene_starts();
    /// The game's own Start().
    void game_starts(int store);
    /// The game's own way to write a stock down, past nobody.
    void write_down(int store);
    /// StoreManager.SaveStore: our hook stands before it.
    void save_store(int store);
    void come_home_alive() { save_.stock.clear(); }
    void he_dies(int store);
    void scripts(double now);
    void look_after_the_boxes(double now);
    void scan(int store, Thing box, double now);
    std::vector<Soul> listed(int store);

    // ---- the port
    int count() override { return at[1].there ? stores : 0; }
    bool stands_open(int n) override { return at[n].open; }
    bool untouched(int n) override { return !at[n].started && !at[n].called; }
    bool found(int n) override { return save_.flag[n] >= 2; }
    void start(int n) override { game_starts(n); }
    void call_merchant(int n) override { at[n].called = true; }
    Death death(int n) override;
    void mourn(int n) override;
    bool sells_to_nobody(int n) override { return at[n].dead; }
    void stop_scanners(int n) override { at[n].counter.scan.reset(), at[n].counter.near.clear(); }
    void forget_goods(int n) override { at[n].list.clear(), at[n].places = 0; }
    bool has_saved_goods(int n) override { return save_.stock.count(n) > 0; }
    void save_has_changed() override { save_.file = save_.stock; }
    Filled fill(int n, int step, bool at_once) override;
    void list(int n, std::span<const u32> things) override { at[n].list.assign(things.begin(), things.end()); }
    void list_what_is_there(int n) override;
    void save(int n) override { save_store(n); }
    u64 goods_version() override { return machine().core->for_sale_version(); }
    void goods(std::vector<Good>& out) override {
        machine().core->each_for_sale([&](u8 store, Thing t, rep::EntityId e) { out.push_back({store, t, e}); });
    }

private:
    Thing put_out(int store, Saved box);
    int loading_ = 0;
};

/// The stores of everybody, beside the items.
class Stores final : public items::Beside {
public:
    Party* party = nullptr;
    std::unique_ptr<Shelves> of[4];
    Save saves[4];
    bool off[4] = {};
    bool coming_back[4] = {};
    int goods_of_each = 3;

    void session_started(Machine&) override;
    void session_ended(Machine&, bool goes_on) override;
    void world_opened(Machine&) override;
    void scene_leaving(Machine&) override;
    void scene_starts(Machine&) override;
    void state_changed(Machine&, const rep::Entity&) override;
    void update(Machine&, rep::WorldId here) override;
    void switch_off(int who);
    void switch_on(int who);
    Shelves& get(Machine&);
};

}  // namespace coop::stores
