// The port of the stores' core with the game behind it: the stores of the scene, what stands on their shelves, and the save of my player.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "base/math.hpp"
#include "game/ghost/glue/small_assets.hpp"
#include "game/stores/port.hpp"
#include "il2/guard.hpp"
#include "il2/runtime.hpp"

namespace game {
struct GameObject;
struct Store;
struct StoreBox;
struct StoreCheckOut;
}  // namespace game

namespace coop::stores {

/// Guards single calls. What fails in one store does not stop the others.
struct Patient : Feature {
    Patient() : Feature{"stores"} { trip_seconds = 0; }
};

class Shops final : public Port {
public:
    /// Looks for the stores of the scene when it does not know them, or when they are gone.
    int number(::game::Store*);
    ::game::Store* store(int);
    bool inside(int store, Vec3);
    int price(int store, int without_discount);
    /// The flag that says whether its merchant has been found. Empty: the middle of his body is not so near to this place, or there is none.
    std::string merchant_near(int store, Vec3 at, float within);
    /// The scene goes.
    void forget();
    /// The game's own Start() runs for this one because the core has said so.
    bool starts() const { return starts_; }

    // ---- the port
    int count() override;
    bool stands_open(int) override;
    bool untouched(int) override;
    bool found(int) override;
    void start(int) override;
    void call_merchant(int) override;
    Death death(int) override;
    void mourn(int) override;
    bool sells_to_nobody(int) override;
    void stop_scanners(int) override;
    void forget_goods(int) override;
    bool has_saved_goods(int) override;
    void save_has_changed() override;
    Filled fill(int, int step, bool at_once) override;
    void list(int, std::span<const u32>) override;
    void list_what_is_there(int) override;
    void save(int) override;
    u64 goods_version() override;
    void goods(std::vector<Good>&) override;

    /// f(StoreCheckOut*) for both scanners of a store.
    void each_scanner(int store, const std::function<void(::game::StoreCheckOut*)>& f);

private:
    void look();
    template <class R, class F>
    R ask(const char* what, R otherwise, F&& f) {
        R answer = otherwise;
        return guard(singles_, what, [&] { answer = f(); }) ? answer : otherwise;
    }

    Patient singles_;
    std::vector<il2::Handle<::game::Store>> stores_;  // by number, the first one is 1
    std::vector<il2::Handle<::game::StoreCheckOut>> scanners_;
    bool looked_ = false;
    bool starts_ = false;
    std::vector<il2::Handle<::game::StoreBox>> boxes_;  // of the last goods(): `thing` is the place in here, from 1
    ghost::glue::SmallAssets::Ref picture_;             // of what comes next
    int picture_of_ = -1;
};

}  // namespace coop::stores
