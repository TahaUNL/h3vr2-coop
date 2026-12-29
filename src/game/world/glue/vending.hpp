// The vending machines of the scene: the app that is open, what their sensors find, lid and tray; and what the game leaves
// behind when somebody else closes an app in the middle of something, which nobody can do when one is alone.
#pragma once

#include <functional>
#include <span>
#include <vector>

#include "game/world/glue/things.hpp"

namespace game {
struct App;
struct ChipR;
struct ConfiguR;
struct ItemSpawner;
struct Rigidbody;
struct UpgradeModal;
struct Vendo;
struct VendoObjectSensor;
struct VendOS;
struct VendOS_AppState;
struct VendOS_VendOsSaveData;
}  // namespace game

namespace coop::world {
class World;
}

namespace coop::world::glue {

class VendingMachines {
public:
    VendingMachines(Parts& parts, Things& things) : parts_(parts), things_(things) {}

    /// The things of the scene are known.
    void scene_stands();
    /// Everything is as without the others.
    void session_ended();
    void forget();

    /// Before the core looks at them. `shared`: others are there. `woken`: the screen of this one can follow now.
    void update(double now, bool shared, const std::function<void(int)>& woken);

    // ---- the ports
    /// Number of the app that is open on it; 0 before anybody has stood there.
    static int open_app(::game::Vendo* machine);
    Applied open(int number, int app);
    VendingPort::Apps apps(int number);
    bool look(int number, VendingPort::Machine& out);
    bool not_uploaded(std::span<const u16> items, std::vector<u16>& out);
    bool offered(std::vector<u16>& out);
    bool press_upload();
    bool write_down(std::span<const u16> items);
    void tell_upload(int how_many, rep::PeerId by);

    // ---- for the hooks
    int number_of(const ::game::Vendo* machine) const;
    int number_of(::game::ItemSpawner* shop) const;
    /// Runs the game's own function, which moves lid and tray, to where they belong.
    static void move(::game::Vendo* machine, bool lid, bool tray);
    /// After that: what lies on a tray that goes in falls.
    void let_fall(int number);
    /// They are told to go somewhere else than before: once for each change, and once when the level begins with one of them out.
    bool turns(int number, bool lid, bool tray);
    /// For the log, while others are here: when a machine begins to go by what all have said, when it stops, and each move of one that does not.
    /// Such a move is seen here alone, and nothing else in the log is about it. Looks four times a second.
    void tell_whose_they_are(const World& core);
    /// Where this point is, seen from the machine: x beside its middle, y above its floor, z before it.
    bool seen_from(int number, Vec3 point, Vec3& out);
    static void items_of(::game::ChipR* page, std::vector<u16>& on_chips, std::vector<u16>& new_for_me);
    /// Before the game works with what this one has found.
    static void forget_what_is_gone(::game::VendoObjectSensor* sensor);

private:
    struct Sensed {
        const void* list = nullptr;  // the game makes another one when something else is in there
        bool something = false;
    };
    struct Machine {
        int number = -1;
        il2::Handle<::game::Vendo> it;
        il2::Handle<::game::VendOS> screen;
        il2::Handle<::game::GameObject> panel;  // it is switched off while my player does not stand there
        VendingPort::Apps apps;
        il2::Handle<::game::ItemSpawner> shop;
        il2::Handle<::game::ConfiguR> settings;
        il2::Handle<::game::ChipR> chips;
        il2::Handle<::game::UpgradeModal> upgrade;
        il2::Handle<::game::VendOS_AppState> put;  // the page to which somebody else has brought this screen
        Sensed in_the_chute, on_the_tray;
        bool on = false;           // at the last look
        bool lid = false, tray = false;  // where they were told to be
        bool goes_in = false;            // the tray, at the last look
        std::vector<il2::Handle<::game::Rigidbody>> on_it;  // then: what lies above it and is moved by this machine
        bool common = false, own_lid = false, own_tray = false;  // for the log: told by all, and where it was while it was not
        u64 inside = 0;            // CHIPs and coil when the screen went off
        bool old = false;          // its page shows what is not true any more
        double paying_since = -1;  // an upgrade
        double shut_until = 0;     // it takes no press; 0: it does
    };

    Machine* get(int number);
    const Machine* find(const ::game::Vendo* machine) const;
    void tend(Machine& m, double now, const std::function<void(int)>& woken);
    void mend_upgrade(Machine& m, double now);
    void mend_settings(Machine& m);
    void mend_chips(Machine& m);
    void mend_vault(Machine& m);
    void renew(Machine& m);
    void shut(Machine& m);
    void let_press(Machine& m);
    static void go_back(Machine& m);
    static bool on(const Machine& m);
    static u64 what_is_inside(::game::Vendo* v);
    static bool look_into(::game::Component* sensor, Sensed& last);
    static bool shows_an_upload(const Machine& m);
    ::game::VendOS_VendOsSaveData* save();
    Machine* before_chipr();

    Parts& parts_;
    Things& things_;
    std::vector<Machine> machines_;
    double now_ = 0;
    double tells_ = 0;  // when it looks next at whose word they go by
    double after_ = 0;  // the session has ended: what others have left here goes in the next moments
};

}  // namespace coop::world::glue
