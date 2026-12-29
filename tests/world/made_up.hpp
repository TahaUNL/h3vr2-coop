// A made-up level that behaves like the game's: things change when a player or the clock does something to
// them, some changes bring others, doors close by themselves, cubes take their neighbours along, objects are
// destroyed at the end of the frame. Every machine builds its own from the same number.
#pragma once

#include <algorithm>
#include <chrono>
#include <functional>
#include <map>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "game/applying.hpp"
#include "game/world/port.hpp"
#include "game/world/vending.hpp"
#include "testing.hpp"

namespace world_test {

/// Built without optimisation or with the sanitizer: nothing is said about time, and long tests are shorter.
#if defined(_DEBUG) || defined(__SANITIZE_ADDRESS__)
inline constexpr bool kSlowBuild = true;
#else
inline constexpr bool kSlowBuild = false;
#endif

using namespace coop;
using namespace coop::world;

/// The screen of a vending machine: pages, each with its app, and the ways between them.
struct Screen {
    static constexpr int kHome = 0, kShop = 1, kRecycler = 5, kChipR = 6, kUpgradR = 7, kApps = 8;
    struct Page {
        int app = kHome;
        int what = 0;  // is open in it
    };
    bool on = false;       // my player stands before it
    bool started = false;  // he has done so before
    std::vector<Page> pages;  // every one that there was
    int now = -1;             // which of them; -1: none yet
    std::vector<int> back, forward;
    int by_mod = -1;     // the one that the mod has put there
    double busy = 0;     // until then an upgrade is being paid
    int changed = 0;     // times that something else was open for him, by somebody else's doing

    int last() const { return back.empty() ? -1 : pages[size_t(back.back())].app; }
    const Page& page() const { return pages[size_t(now)]; }
    int make(int app, int what) {
        pages.push_back({app, what});
        return int(pages.size()) - 1;
    }
    void go(int app, int what) {
        forward.clear();
        back.push_back(now);
        now = make(app, what);
        by_mod = -1;
    }
};

/// Lid and tray, as the game moves them.
struct Flap {
    bool open = false;
    float at = 0;        // 0 to 1
    double wanted = 0;   // until then
    int moves = 0;
    std::set<u64> in_it;  // what lies in it or is held in it

    void run(double dt, double now, bool sensed) {
        const bool want = now < wanted;
        if (at != (open ? 1.0f : 0.0f)) {
            at = clamp01(at + float(open ? dt : -dt) / 0.5f);
            return;
        }
        if (want != open && (want || !sensed)) {
            open = want;
            moves++;
        }
    }
};

struct Thing {
    Found found;
    Values v{};
    bool there = true;
    bool dying = false;  // destroyed at the end of this frame
    bool still = false;
    // doors
    double close_after = 0, timer = 0;
    // card slot: what it opens
    int door = -1, laser = -1;
    // chip sockets of one vending machine
    int machine = -1;
    // sockets: the object of what belongs into it is gone, and is made anew at this time
    bool lost = false;
    double away = 0;
    // cubes: number of their group; their neighbours follow a little later
    int cluster = -1;
    double pops_in = 0;
    // levers and lids
    float where = 0;
    float pull = -1;  // where a hand of my player wants it; below 0: no hand
    bool springs = false;
    bool driven = false;
    int fought = 0;
    u8 latches = 0, all_latches = 0;
    bool loot_out = false;
    // airlock
    int front = -1, back = -1;
    double cleaning = -1;  // seconds since it began; below 0: not
    bool show = false, stripped = false;
    double no_check_until = 0;
    // ammunition terminal
    int metal = 0;
    // vending machine
    Screen screen;
    Flap lid, tray;
    int cubes = 0;           // still to come out
    double next_cube = 0;
    std::vector<double> loading, falling;  // what was bought: when it appears, when it lands
    bool figure = false;     // the body of a friend stands in the boxes of its sensors
    std::set<u16> on_chips;  // what is on its CHIPs
    // what the mod has done to it
    std::array<int, size_t(kMostValues)> made{};
    int pulled = 0;  // lever: the game's action was run
};

class MadeUp final : public Port {
public:
    // ---- building

    /// `rooms` rooms with doors, things in corridors, vending machines, an airlock in the last room.
    void build(u32 seed, int rooms, bool host) {
        clear();
        host_ = host;
        std::mt19937 r(seed);
        const auto pick = [&](int n) { return int(r() % u32(n)); };
        for (int i = 0; i < rooms; i++) {
            const Vec3 at{float(i % 6) * 12.0f, float(pick(2)) * 4.0f, float(i / 6) * 12.0f};
            const int prefab = i == rooms - 1 ? 0 : 1 + pick(5);
            room(prefab, u16(i), at);
            if (i > 0) door_between(u16(i - 1), u16(pick(3)), at + Vec3{-6, 0, 0}, pick(3) == 0);
        }
        root(Root::Kind::Halls, 0, 0, ("cells" + std::to_string(r())).c_str(), {});
        for (int i = 0; i < rooms; i++) lamp({float(i) * 7.13f, 2.375f, -9.0f});
        for (int i = 0; i < 1 + rooms / 8; i++) vending_machine({float(i) * 20.0f + 3.0f, 0, -4.0f});
        for (int i = 0; i < 1 + rooms / 6; i++) add(Class::AmmoTerminal, root(Root::Kind::Loose, 0, 0, "terminal", {float(i) * 11.0f, 0, -14}), "", {float(i) * 11.0f, 0, -14}).metal = kMostMetal;
        level_++;
        asked_ = false;
        if (host)
            for (int i = 0; i < rooms; i++) {
                Thing& c = add(Class::Crate, root(Root::Kind::Loose, 0, 0, "crate", {float(i) * 5.0f, 1, 30}), "crate", {float(i) * 5.0f, 1, 30});
                c.all_latches = i % 3 == 0 ? 3 : 0;
            }
        standing_ = true;
        alarm_there = true;
    }

    void clear() {
        things.clear();
        roots_.clear();
        numbers_.clear();
        crates_.clear();
        parts.clear();
        part_numbers_.clear();
        standing_ = false;
        siren = {};
        stands_at = also_at = -1;
        alarm_shown = 0;
        reinforcements = blamed = 0;
        had_alarm = false;
        alarms_noted = 0;
        inside_of = -1;
    }

    Survey survey() {
        Survey s;
        s.roots = roots_;
        numbers_.clear();
        for (size_t i = 0; i < things.size(); i++) {
            if (!things[i].there) continue;
            Found f = things[i].found;
            f.values = things[i].v;
            s.things.push_back(f);
            numbers_.push_back(int(i));
        }
        return s;
    }

    void item_built(u64 item, const std::vector<Found>& found, const std::vector<int>& numbers) {
        item_gone(item);
        std::vector<Thing>& list = parts[item];
        for (size_t i = 0; i < found.size(); i++) {
            Thing t;
            t.found = found[i];
            t.v = found[i].values;
            list.push_back(t);
            if (numbers[i] >= 0) part_numbers_[numbers[i]] = {item, int(i)};
        }
    }
    void item_gone(u64 item) {
        std::erase_if(part_numbers_, [&](const auto& p) { return p.second.first == item; });
        parts.erase(item);
    }

    /// The scene goes: all objects are dead at once.
    void vanish() {
        for (Thing& t : things) t.there = false;
        standing_ = false;
    }

    int number_of(int index) const {
        for (size_t n = 0; n < numbers_.size(); n++)
            if (numbers_[n] == index) return int(n);
        for (const auto& [number, i] : crates_)
            if (i == index) return number;
        return -1;
    }
    Thing& numbered(int number) {
        if (const auto it = part_numbers_.find(number); it != part_numbers_.end()) return parts[it->second.first][size_t(it->second.second)];
        if (const auto it = crates_.find(number); it != crates_.end()) return things[size_t(it->second)];
        return things[size_t(numbers_[size_t(number)])];
    }

    // ---- what a player can do. All of it is the game's own code: no word to the mod.

    bool press(int i) {
        Thing& t = things[size_t(i)];
        if (t.v[door::kLocked]) return false;
        if (t.close_after > 0) return open_door(i);
        t.v[door::kOpen] ^= 1;
        return true;
    }
    void card(int i) {
        Thing& t = things[size_t(i)];
        if (t.v[0]) return;
        accept(t);
    }
    void damage(int i) {
        Thing& t = things[size_t(i)];
        if (!t.there || t.v[0]) return;
        shatter(i);
    }
    void toggle(int i) { things[size_t(i)].v[0] ^= 1; }
    void set(int i, int which, u64 value) { things[size_t(i)].v[size_t(which)] = value; }
    bool take_chip(int i) {
        Thing& t = things[size_t(i)];
        if (!t.v[chip_socket::kChip] || t.v[chip_socket::kLocked]) return false;
        remove_chip(t);
        return true;
    }
    bool put_chip(int i, u64 item) {
        Thing& t = things[size_t(i)];
        if (t.v[chip_socket::kChip] || t.v[chip_socket::kLocked]) return false;
        t.v[chip_socket::kChip] = item;
        items.insert(item);
        return true;
    }
    /// The items feature has destroyed the object that sits there, which is somebody else's, and makes a new one in so many seconds.
    void lose(int i, double seconds) {
        Thing& t = things[size_t(i)];
        t.v[0] = kNoItem;
        t.lost = true;
        t.away = clock_ + seconds;
    }
    /// What he throws away becomes meat, metal and mustard, up to what the machines hold.
    void recycle(const Units& u) {
        look_at_stock();
        till = {std::min(till.meat + u.meat, kMostUnits), std::min(till.metal + u.metal, kMostUnits), std::min(till.mustard + u.mustard, kMostUnits)};
    }
    /// When it is not enough the game takes nothing, and he has it all the same: his screen should have known better.
    void buy(const Units& price) {
        look_at_stock();
        bought++;
        if (till.meat < price.meat || till.metal < price.metal || till.mustard < price.mustard) return;
        till = {till.meat - price.meat, till.metal - price.metal, till.mustard - price.mustard};
    }
    /// Another round out of an ammunition terminal. It works for who stands before it, and for nobody else.
    bool load_round(int i) {
        Thing& t = things[size_t(i)];
        head_at = t.found.at;
        if (t.metal < 1) return false;
        t.metal--;
        return true;
    }
    /// The game has given up the object of this level, and somebody looks at a screen.
    void forget_the_level() {
        level_++;
        look_at_stock();
    }
    /// One number for the whole game. In another level it is emptied, and not before somebody looks at it there.
    void look_at_stock() {
        if (std::exchange(of_level_, level_) != level_) till = {};
    }
    // ---- vending machines
    void stand_before(int machine) { stands_at = machine; }
    void press_app(int i, int app, int what = 0) {
        Thing& t = things[size_t(i)];
        t.screen.go(app, what);
        t.v[0] = u64(app);
    }
    void press_home(int i) {
        Thing& t = things[size_t(i)];
        if (t.screen.page().app == Screen::kHome) return;
        t.screen.back.clear();
        t.screen.forward.clear();
        t.screen.now = t.screen.make(Screen::kHome, 0);
        t.screen.by_mod = -1;
        t.v[0] = 0;
    }
    void press_way(int i, bool forward) {
        Thing& t = things[size_t(i)];
        std::vector<int>&from = forward ? t.screen.forward : t.screen.back, &to = forward ? t.screen.back : t.screen.forward;
        if (from.empty()) return;
        to.push_back(t.screen.now);
        t.screen.now = from.back();
        from.pop_back();
        t.screen.by_mod = -1;
        t.v[0] = u64(t.screen.page().app);
    }
    void purchase(int i, double loads = 0.1) {
        things[size_t(i)].loading.push_back(game_clock_ + loads);
        if (bought_hook) bought_hook(i);
    }
    std::vector<u16> new_on_chips(const Thing& t) const {
        std::vector<u16> r;
        for (u16 item : t.on_chips)
            if (!save.contains(item)) r.push_back(item);
        return r;
    }
    /// The button of ChipR.
    void upload(int i) {
        Thing& t = things[size_t(i)];
        const std::vector<u16> mine = new_on_chips(t);
        if (mine.empty()) return;
        save.insert(mine.begin(), mine.end());
        saves++;
        if (upload_hook) upload_hook(std::vector<u16>(t.on_chips.begin(), t.on_chips.end()), mine);
    }

    void walk_into(int airlock) { inside_of = airlock; }
    void walk_out() { inside_of = -1; }
    /// The button of an airlock's front door, as the game does it; the hook comes before.
    bool press_airlock(int i) {
        Thing& t = things[size_t(i)];
        if (t.cleaning >= 0 || inside_of == i) return false;
        things[size_t(t.front)].v[door::kOpen] = 1;
        things[size_t(t.back)].v[door::kOpen] = 0;
        return true;
    }
    /// The game's function, as everybody calls it: the hook is asked first.
    void trip_alarm(bool has_position, Vec3 position) {
        if (alarm_hook && !alarm_hook(has_position, position)) return;
        native_alert(has_position, position);
    }

    // ---- the game's frame

    void play(double dt) {
        clock_ += dt;
        game_clock_ += dt * speed;
        for (size_t i = 0; i < things.size(); i++) {
            Thing& t = things[i];
            if (!t.there) continue;
            if (t.found.cls == Class::Door && t.close_after > 0 && t.timer > 0 && !t.still) {
                t.timer -= dt;
                if (t.timer <= 0) t.v[door::kOpen] = 0;
            }
            if (t.found.cls == Class::NaniteCube && t.pops_in > 0) {
                t.pops_in -= dt;
                if (t.pops_in <= 0 && !t.v[0]) shatter(int(i));
            }
            if (t.found.cls == Class::Lever || t.found.cls == Class::Crate) move(t, dt);
            if (t.found.cls == Class::Airlock) run_airlock(int(i), dt);
            if (t.found.cls == Class::VendingMachine) run_machine(int(i), dt * speed);
        }
        if (siren.active) {
            siren.left -= float(dt * speed);
            if (siren.left <= 0) native_end();
        }
        for (auto& [item, at] : arriving)
            if (clock_ >= at) items.insert(item);
    }

    void end_of_frame() {
        for (Thing& t : things)
            if (t.dying) {
                t.there = t.dying = false;
            }
    }

    // ---- ThingPort

    bool standing() override { return standing_; }
    Vec3 head() override { return head_at; }
    bool read(int number, Values& out) override {
        reads++;
        if (count_looks) looked[number]++;
        if (!standing_) problem("read after the level has gone");
        Thing& t = numbered(number);
        if (!t.there) return false;
        out = t.v;
        if (std::exchange(t.lost, false)) out[0] = kLostItem;
        return true;
    }
    Applied apply(int number, int which, u64 value, const How& how) override {
        Thing& t = numbered(number);
        applies++;
        if (!coop::game::Applying::active()) problem("a change by the mod outside of Applying");
        if (!coop::game::Applying::foreign()) credited.push_back(number);
        if (!t.there) problem("a change of something that is gone");
        if (t.v[size_t(which)] == value) problem("a change to what it is already");
        if (t.found.cls == Class::VendingMachine) return follow_friend(t, which, int(value));
        if (how.instantly) instant++;
        if (how.by != rep::kNoPeer) {
            if (!host_) problem("a guest does something for somebody");
            for_others[how.by]++;
        }
        if (fails && fails(number)) return Applied::Failed;
        const bool part = part_numbers_.contains(number);
        const int i = part ? -1 : index(t);
        const auto done = [&] {
            t.made[size_t(which)]++;
            return Applied::Done;
        };
        switch (t.found.cls) {
            case Class::Door:
                if (which == door::kLocked) t.v[door::kLocked] = value;
                else if (value) open_door(i);
                else t.v[door::kOpen] = 0;
                return done();
            case Class::CardSlot:
                if (!value) return Applied::Never;
                accept(t);
                return done();
            case Class::FuseBox:
            case Class::Breakable:
            case Class::NaniteCube:
            case Class::Bar:
            case Class::SoundSensor:
                if (!value) return Applied::Never;
                if (part) t.v[0] = 1;
                else shatter(i);
                return done();
            case Class::CoilPort:
                t.v[0] ^= 1;  // the game has only a toggle
                return done();
            case Class::PlugSocket:
            case Class::ChipSocket:
                if (which == chip_socket::kChip) {
                    if ((value > kFirstItem && !items.contains(value)) || (value != kNoItem && clock_ < t.away)) return Applied::Later;
                    if (t.v[0] && !value) {
                        if (t.found.cls == Class::ChipSocket) remove_chip(t);
                        else t.v[0] = 0;
                    } else {
                        t.v[0] = value;
                    }
                } else {
                    t.v[1] = value;
                }
                return done();
            default:
                t.v[size_t(which)] = value;
                return done();
        }
    }
    void hold_still(int number, bool still) override {
        if (!numbered(number).there) return;  // it has gone since the core has looked at it
        if (numbered(number).still == still) problem("held still twice, or let go twice");
        numbered(number).still = still;
    }

    // ---- HandPort

    bool held(int number) override { return numbered(number).pull >= 0; }
    float where(int number) override { return numbered(number).where; }
    void drive(int number, float at) override {
        Thing& t = numbered(number);
        if (!coop::game::Applying::active()) problem("a lever driven outside of Applying");
        t.where = at;
        t.driven = true;
    }
    void release(int number) override {
        if (!numbered(number).driven) problem("a lever released that was not driven");
        numbered(number).driven = false;
    }
    void open_hand(int number) override {
        numbered(number).pull = -1;
        hands_opened++;
    }
    u8 latches(int number) override { return numbered(number).latches; }
    void open_latches(int number, u8 l, bool) override { numbered(number).latches |= l; }

    // ---- CratePort

    CrateInfo crate(int number) override { return {u16(100 + number), {numbered(number).found.at, {}}}; }
    void build(int number, const CrateInfo& info) override {
        if (host_) problem("a crate built at the host");
        building_[number] = {info, clock_ + 0.05};
    }
    bool built(int number) override {
        const auto it = building_.find(number);
        if (it == building_.end()) return crates_.contains(number);
        if (clock_ < it->second.second) return false;
        Thing t;
        t.found.cls = Class::Crate;
        t.found.at = it->second.first.at.p;
        things.push_back(t);
        crates_[number] = int(things.size()) - 1;
        building_.erase(it);
        return true;
    }
    void remove(int number) override {
        if (const auto it = crates_.find(number); it != crates_.end()) things[size_t(it->second)].there = false;
        crates_.erase(number);
        building_.erase(number);
    }
    void put_out_loot(int number) override {
        if (!host_) problem("loot made at a guest");
        numbered(number).loot_out = true;
    }

    // ---- AlarmPort

    struct Siren {
        bool active = false;
        u32 count = 0;
        bool has_position = false;
        Vec3 position;
        float left = 0;
        double last = -100;
    } siren;

    AlarmPort::Alarm alarm() override { return {alarm_there, siren.active, siren.count, siren.has_position, siren.position, siren.left}; }
    void alert(bool has_position, Vec3 position) override { trip_alarm(has_position, position); }
    void show_alarm(bool has_position, Vec3 position) override {
        if (host_) problem("the host is shown an alarm");
        alarm_shown++;
        siren.last = -100;
        trip_alarm(has_position, position);
    }
    void set_alarm_left(float seconds) override { siren.left = seconds; }
    void end_alarm() override {
        if (!siren.active) problem("an alarm ended that does not run");
        native_end();
    }
    bool note_alarm() override {
        if (score_comes_at > clock_) return false;
        alarms_noted++;
        return had_alarm = true;
    }

    // ---- AirlockPort

    Doors doors(int number) override {
        const Thing& t = numbered(number);
        return {number_of(t.front), number_of(t.back)};
    }
    bool inside(int number) override { return inside_of == index(numbered(number)); }
    bool cleaning(int number) override { return numbered(number).cleaning >= 0 && !numbered(number).show; }
    void clean(int number) override { begin_cleaning(numbered(number), false); }
    void show_cleaning(int number) override {
        begin_cleaning(numbered(number), true);
        shows++;
    }
    void wait(int number, float seconds) override { numbered(number).no_check_until = clock_ + seconds; }

    // ---- StockPort

    bool stock(int machine, Stock& out) override {
        stocks_asked++;
        if (!standing_) problem("a stock read after the level has gone");
        if (machine != kVending) {
            const Thing& t = numbered(machine);
            out = {{0, t.metal, 0}, {0, kMostMetal, 0}, 1};
            return t.there;
        }
        if (!machines) return false;
        if (!std::exchange(asked_, true)) look_at_stock();
        out = {till, {kMostUnits, kMostUnits, kMostUnits}, u32(of_level_)};
        return true;
    }
    void set_stock(int machine, const Units& u) override {
        if (!coop::game::Applying::active()) problem("a stock changed by the mod outside of Applying");
        stocks_set++;
        if (machine != kVending) {
            Thing& t = numbered(machine);
            if (u.meat || u.mustard || t.metal == u.metal) problem("a change of a terminal to what it is already, or to something else than metal");
            t.metal = u.metal;
            return;
        }
        look_at_stock();
        if (till == u) problem("a change of the stock to what it is already");
        till = u;
    }

    void scanned(std::string_view ref_id) override { scans.emplace_back(ref_id); }

    // ---- VendingPort

    Apps apps(int) override { return {Screen::kRecycler, Screen::kShop}; }
    bool machine(int number, Machine& out) override {
        const Thing& t = numbered(number);
        out = {.on = t.screen.on,
               .lid_open = t.lid.open,
               .tray_out = t.tray.open,
               .in_the_chute = !t.lid.in_it.empty(),
               .on_the_tray = !t.tray.in_it.empty(),
               .cubes = t.cubes > 0};
        return t.there;
    }
    double game_time() override { return game_clock_; }

    // ---- UploadPort

    bool not_uploaded(std::span<const u16> some, std::vector<u16>& out) override {
        if (!has_save) return false;
        for (u16 item : some)
            if (!save.contains(item)) out.push_back(item);
        return true;
    }
    bool offered(std::vector<u16>& out) override {
        for (const Thing& t : things)
            if (t.found.cls == Class::VendingMachine && t.screen.on && t.screen.now >= 0 && t.screen.page().app == Screen::kChipR) out = new_on_chips(t);
        return !out.empty();
    }
    bool press_upload() override {
        if (!coop::game::Applying::active()) problem("an upload by the mod outside of Applying");
        std::vector<u16> some;
        offered(some);
        save.insert(some.begin(), some.end());
        saves++;
        uploads_shown++;
        return true;
    }
    bool write_down(std::span<const u16> some) override {
        if (!coop::game::Applying::active()) problem("a save written by the mod outside of Applying");
        if (some.empty()) problem("a save written although nothing is new");
        save.insert(some.begin(), some.end());
        saves++;
        return true;
    }
    void tell_upload(int how_many, rep::PeerId by) override { read_uploads.push_back({how_many, by}); }

    // ---- for the tests

    std::vector<int> all(Class c) const {
        std::vector<int> found;
        for (size_t i = 0; i < things.size(); i++)
            if (things[i].found.cls == c) found.push_back(int(i));
        return found;
    }
    /// Nothing here is about to change by itself.
    bool at_rest() const {
        return std::none_of(things.begin(), things.end(), [](const Thing& t) {
            return t.there && ((t.found.cls == Class::Door && t.v[door::kOpen] && t.timer > 0 && !t.still) || (t.pops_in > 0 && !t.v[0]) || t.cleaning >= 0 || t.dying || t.cubes > 0 ||
                                 !t.loading.empty() || !t.falling.empty() || t.tray.at != float(t.tray.open) || t.lid.at != float(t.lid.open));
        });
    }
    int index(const Thing& t) const { return int(&t - things.data()); }
    double clock() const { return clock_; }

    static constexpr i32 kMostUnits = 5000, kMostMetal = 30;
    Units till;            // of all vending machines
    bool machines = true;  // there is one
    int bought = 0;
    int stocks_asked = 0, stocks_set = 0;  // by the mod

    int stands_at = -1;   // the vending machine that my player stands before
    int also_at = -1;     // a second one close by, whose screen is on for him too
    std::function<bool(int, Vending::Doors&)> doors_hook;
    std::function<void(int)> bought_hook, came_hook;
    std::function<void(const std::vector<u16>&, const std::vector<u16>&)> upload_hook;
    int fell = 0, landed = 0;  // what was bought and comes out: on the floor, on the tray
    std::set<u16> save;        // what my player has uploaded. Stays from level to level
    bool has_save = true;
    int saves = 0, uploads_shown = 0;
    struct Read {
        int how_many;
        rep::PeerId by;
        friend bool operator==(const Read&, const Read&) = default;
    };
    std::vector<Read> read_uploads;

    std::vector<Thing> things;
    std::map<u64, std::vector<Thing>> parts;  // of items
    Vec3 head_at;
    int inside_of = -1;
    int cleaned = 0;  // times that my player has lost his things
    double speed = 1;
    bool alarm_there = false;
    int alarm_shown = 0, reinforcements = 0, shows = 0;
    int blamed = 0;  // alerts that count as my player's deed
    int alarms_noted = 0;
    bool had_alarm = false;    // the level has had one: there are no points for none
    double score_comes_at = 0;  // the game makes it in the first moment of a scene, and by then the others can speak already
    std::function<bool(bool, Vec3)> alarm_hook;
    std::function<bool(int)> fails;
    std::set<u64> items;               // item entities whose object is here
    std::map<u64, double> arriving;    // and those that will be
    std::vector<std::string> scans;
    std::map<int, int> looked;  // number → how often
    bool count_looks = false;
    std::map<rep::PeerId, int> for_others;  // host: whose wishes
    std::vector<int> credited;              // changes by the mod that count for my player like his own
    int reads = 0, applies = 0, instant = 0, hands_opened = 0;
    int touched = 0;  // screens that were on, by the mod
    std::vector<std::string> problems;

private:
    void problem(const char* text) {
        if (problems.size() < 20) problems.emplace_back(text);
    }

    u32 root(Root::Kind kind, u16 room, u16 entrance, const char* name, Vec3 at) {
        roots_.push_back({kind, room, entrance, name_hash(name), at});
        return u32(roots_.size() - 1);
    }
    Thing& add(Class c, u32 root, const std::string& path, Vec3 at) {
        Thing t;
        t.found = {c, root, name_hash(path.c_str()), at, {}};
        things.push_back(t);
        return things.back();
    }

    void room(int prefab, u16 number, Vec3 at) {
        const u32 r = root(Root::Kind::Room, number, 0, ("room" + std::to_string(prefab)).c_str(), at);
        const auto n = [](const char* name, int i) { return std::string(name) + " (" + std::to_string(i) + ")"; };
        if (prefab == 0) {
            const int front = int(things.size());
            add(Class::Door, r, "gate/front", at + Vec3{0, 1, 2});
            add(Class::Door, r, "gate/back", at + Vec3{0, 1, 4});
            Thing& gate = add(Class::Airlock, r, "gate", at + Vec3{0, 1, 3});
            gate.front = front;
            gate.back = front + 1;
            for (int i = 0; i < 3; i++) add(Class::Lever, r, n("exit/lever", i), at + Vec3{float(i), 1, 5}).springs = true;
        }
        if (prefab == 1 || prefab == 4) {  // a checkpoint: a laser frame with two card slots, a fuse box, a sensor
            const int laser = int(things.size());
            add(Class::LaserFrame, r, "frame", at + Vec3{1, 1, 0}).v[0] = u64(1 + prefab % 4);
            for (int i = 0; i < 2; i++) add(Class::CardSlot, r, n("frame/slot", i), at + Vec3{1, 1, float(i)}).laser = laser;
            add(Class::FuseBox, r, "power/box", at + Vec3{-3, 1, 0});
            add(Class::SoundSensor, r, "power/ear", at + Vec3{-3, 3, 0});
        }
        if (prefab == 2)  // infected: cubes that all have the same name
            for (int i = 0; i < 8; i++) add(Class::NaniteCube, r, "growth/cube", at + Vec3{float(i % 4) * 0.4f, 1 + float(i / 4) * 0.5f, 2}).cluster = number;
        if (prefab == 3)
            for (int i = 0; i < 4; i++) add(Class::Bar, r, n("grate/bar", i), at + Vec3{float(i) * 0.1f, 1, -2});
        for (int i = 0; i < prefab; i++) add(Class::Breakable, r, n("lamps/lamp", i), at + Vec3{float(i), 3, 1});
        if (prefab == 5) add(Class::PopTarget, r, "target", at + Vec3{4, 1, 4});
        if (prefab == 3) add(Class::Merchant, r, "merchant", at + Vec3{2, 0, 2});
    }

    void door_between(u16 room, u16 entrance, Vec3 at, bool locked) {
        const u32 r = root(Root::Kind::Door, room, entrance, "door metal", at);
        const int d = int(things.size());
        Thing& door = add(Class::Door, r, "", at);
        door.close_after = 1.5;
        door.v[door::kLocked] = locked;
        const int laser = int(things.size());
        add(Class::LaserFrame, r, "emitter", at).v[0] = locked ? 3 : 0;
        for (int i = 0; i < 2; i++) {
            Thing& slot = add(Class::CardSlot, r, i ? "outside/slot" : "inside/slot", at + Vec3{0.5f, 1, i ? 0.2f : -0.2f});
            slot.door = d;
            slot.laser = laser;
        }
    }

    void lamp(Vec3 at) { add(Class::Breakable, root(Root::Kind::Loose, 0, 0, "alert light", at), "glass", at); }

    void vending_machine(Vec3 at) {
        const u32 r = root(Root::Kind::Loose, 0, 0, "vendo", at);
        const int first = int(things.size());
        for (int i = 0; i < 4; i++) {
            Thing& s = add(Class::ChipSocket, r, "chips/socket (" + std::to_string(i) + ")", at + Vec3{float(i) * 0.1f, 1, 0});
            s.machine = first;
            s.v[chip_socket::kChip] = i < 3 ? kFirstItem : kNoItem;
        }
        add(Class::CoilPort, r, "coil", at + Vec3{0, 0.5f, 0});
        add(Class::PlugSocket, r, "coil/socket", at + Vec3{0, 0.5f, 0.1f}).v[0] = kFirstItem;
        add(Class::VendingMachine, r, "", at);
    }

    /// Its screen is on for who stands there, and begins with the home page one frame later, the first time.
    void run_machine(int i, double dt) {
        Thing& t = things[size_t(i)];
        Screen& s = t.screen;
        if (s.on && !std::exchange(s.started, true)) s.now = s.make(Screen::kHome, 0);
        s.on = stands_at == i || also_at == i;
        const double now = game_clock_;
        if (s.on && s.started && s.page().app == Screen::kShop) t.tray.wanted = std::max(t.tray.wanted, now + 0.25);
        if (s.on && s.started && s.page().app == Screen::kRecycler) t.lid.wanted = std::max(t.lid.wanted, now + 0.25);
        if (t.cubes > 0 && t.tray.at < 1) t.tray.wanted = std::max(t.tray.wanted, now + 1);
        // The hook comes before the game moves them.
        bool tray_sensed = !t.tray.in_it.empty() || t.figure, lid_sensed = !t.lid.in_it.empty() || t.figure;
        if (Vending::Doors where; doors_hook && doors_hook(i, where)) {
            t.tray.wanted = where.tray ? std::max(t.tray.wanted, now + 0.1) : 0;
            t.lid.wanted = where.lid ? std::max(t.lid.wanted, now + 0.1) : 0;
            tray_sensed = lid_sensed = false;
        }
        t.tray.run(dt, now, tray_sensed);
        t.lid.run(dt, now, lid_sensed);
        const auto comes_down = [&] { (t.tray.open && t.tray.at > 0.8f ? landed : fell)++; };
        if (t.cubes > 0 && t.tray.at >= 1 && now >= t.next_cube) {
            t.cubes--;
            t.next_cube = now + 0.05;
            comes_down();
        }
        std::erase_if(t.loading, [&](double at) {
            if (now < at) return false;
            t.falling.push_back(now + 0.32);
            if (came_hook) came_hook(i);
            return true;
        });
        std::erase_if(t.falling, [&](double at) {
            if (now >= at) comes_down();
            return now >= at;
        });
    }

    /// Somebody else has opened this app: what the glue does with the functions of the game.
    Applied follow_friend(Thing& t, int which, int app) {
        Screen& s = t.screen;
        if (which != vending_machine::kApp) {
            problem("somebody has written into the needs of the players");
            return Applied::Failed;
        }
        if (!s.on) return Applied::Asleep;
        touched++;
        if (!s.started || clock_ < s.busy) return Applied::Later;
        if (app >= Screen::kApps) return Applied::Never;
        const auto leave = [&] {
            s.now = s.back.back();
            s.back.pop_back();
        };
        switch (turn_to(app, s.page().app, s.now != s.by_mod, s.last())) {
            case Turn::Stay: problem("the app is open already"); break;
            case Turn::Open:
                s.go(app, 0);
                s.by_mod = s.now;
                break;
            case Turn::Return:
                leave();
                s.by_mod = -1;
                break;
            case Turn::Instead:
                leave();
                s.go(app, 0);
                s.by_mod = s.now;
                break;
        }
        s.changed++;
        t.v[0] = u64(app);
        t.made[0]++;
        return Applied::Done;
    }

    bool open_door(int i) {
        Thing& t = things[size_t(i)];
        if (t.v[door::kOpen]) return false;
        t.v[door::kOpen] = 1;
        if (t.close_after > 0 && !t.still) t.timer = t.close_after;
        return true;
    }
    void accept(Thing& t) {
        t.v[0] = 1;
        if (t.door >= 0) things[size_t(t.door)].v[door::kLocked] = 0;
        if (t.laser >= 0) things[size_t(t.laser)].v[0] = 0;
    }
    void shatter(int i) {
        Thing& t = things[size_t(i)];
        t.v[0] = 1;
        if (rules_of(t.found.cls).values[0].gone) t.dying = true;
        if (t.found.cls != Class::NaniteCube || t.still) return;
        for (Thing& o : things)
            if (o.cluster == t.cluster && o.there && !o.v[0] && o.pops_in <= 0 && distance(o.found.at, t.found.at) < 0.6f) o.pops_in = 0.1;
    }
    void remove_chip(Thing& t) {
        t.v[chip_socket::kChip] = kNoItem;
        for (Thing& o : things)
            if (o.found.cls == Class::ChipSocket && o.machine == t.machine) o.v[chip_socket::kLocked] = 1;
        trip_alarm(true, t.found.at);
    }

    void move(Thing& t, double dt) {
        const float before = t.where;
        // For a frame or two that happens: he does not know yet that somebody else has it.
        t.fought = t.driven && t.pull >= 0 ? t.fought + 1 : 0;
        if (t.fought > 2) problem("a lever in my hand is driven by somebody else");
        if (t.driven) return;
        if (t.pull >= 0) {
            head_at = t.found.at;  // hands are not far from heads
            if (t.latches != t.all_latches) return;
            t.where = clamp01(t.where + clamp(t.pull - t.where, float(-3 * dt), float(3 * dt)));
        } else if (t.springs) {
            t.where = std::max(0.0f, t.where - float(4 * dt));
        }
        if (t.springs && before <= 0.99f && t.where > 0.99f) t.pulled++;
        if (t.found.cls == Class::Crate && host_ && t.where > 0.05f) t.loot_out = true;
    }

    void begin_cleaning(Thing& t, bool show) {
        t.cleaning = 0;
        t.show = show;
        t.stripped = show;
    }
    void run_airlock(int i, double dt) {
        Thing& t = things[size_t(i)];
        Thing &front = things[size_t(t.front)], &back = things[size_t(t.back)];
        if (front.v[door::kOpen] && t.cleaning < 0 && inside_of == i && clock_ >= t.no_check_until) {
            t.no_check_until = clock_ + 0.25;
            front.v[door::kOpen] = 0;
            begin_cleaning(t, false);
        }
        if (t.cleaning < 0) return;
        t.cleaning += dt;
        if (t.cleaning > 0.5 && !t.stripped) {
            t.stripped = true;
            cleaned++;
        }
        if (t.cleaning < 2) return;
        t.cleaning = -1;
        if (!t.show) back.v[door::kOpen] = 1;
        t.show = false;
    }

    void native_alert(bool has_position, Vec3 position) {
        if (clock_ < siren.last + 5) return;
        siren.last = clock_;
        siren.count++;
        if (!coop::game::Applying::foreign()) blamed++;
        siren.left = 20;
        siren.has_position = has_position;
        siren.position = position;
        if (!siren.active && host_) reinforcements++;
        siren.active = true;
    }
    void native_end() { siren.active = false; }

    bool host_ = false;
    bool standing_ = false;
    bool asked_ = false;  // for the stock, in this level
    int level_ = 0, of_level_ = 0;
    double clock_ = 0, game_clock_ = 0;
    std::vector<Root> roots_;
    std::vector<int> numbers_;        // of the survey → index
    std::map<int, std::pair<u64, int>> part_numbers_;  // number → item and which part
    std::map<int, int> crates_;       // built: number → index
    std::map<int, std::pair<CrateInfo, double>> building_;
};

}  // namespace world_test
