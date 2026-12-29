#include "game/world/vending.hpp"

#include <algorithm>

#include "base/mutation.hpp"

namespace coop::world {

namespace {

constexpr double kQuiet = 0.5;   // seconds that something is still needed after it was last. Slower than what changes all the time (props.cpp)
constexpr double kLoads = 10;    // the longest loading. One that fails makes no sound, and nothing falls
constexpr double kFalls = 0.6;   // half a metre, and until it is found on the tray
constexpr double kGoes = 0.25;   // of the game: so long its pages keep lid and tray when the screen has gone off

}  // namespace

Turn turn_to(int wanted, int open, bool mine, int last) {
    if (wanted == open) return Turn::Stay;
    if ((mine && !COOP_MUT("friends_use_up_my_way_back")) || last < 0) return Turn::Open;
    if (wanted == last) return Turn::Return;
    return COOP_MUT("foreign_screens_pile_up") ? Turn::Open : Turn::Instead;
}

void Vending::set_level() {
    machines_.clear();
    for (int i = 0; i < props_.size(); i++) {
        if (props_.thing(i).cls != Class::VendingMachine) continue;
        Machine m;
        m.thing = i;
        m.apps = port_.apps(i);
        machines_.push_back(m);
    }
}

void Vending::begin(rep::PeerId self) {
    self_ = self;
    for (Machine& m : machines_) {
        m.lid = m.tray = m.here = {};
        m.told = 0;
        m.seen_in_the_lid = m.seen_on_the_tray = false;
    }
}

Vending::Machine* Vending::find(int thing) {
    for (Machine& m : machines_)
        if (m.thing == thing) return &m;
    return nullptr;
}

void Vending::Need::look(bool now_needed, double now) {
    if (now_needed) last = now;
    is = now_needed || (is && now - last < kQuiet);
}

void Vending::look(double now) {
    for (Machine& m : machines_) {
        VendingPort::Machine is;
        if (!port_.machine(m.thing, is)) {
            m.here.is = m.lid.is = m.tray.is = m.seen_in_the_lid = m.seen_on_the_tray = false;
            continue;
        }
        m.seen_in_the_lid = is.in_the_chute, m.seen_on_the_tray = is.on_the_tray;
        const double game_now = port_.game_time();
        if (game_now >= m.loads_until) m.loading = 0;
        if (is.on) m.goes_until = game_now + (COOP_MUT("who_goes_has_half_a_second") ? 0 : kGoes);
        const bool on_its_way = (m.loading > 0 || game_now < m.falls_until) && !COOP_MUT("purchases_are_no_need");
        // Only what is open can be needed: else two machines hold each other open for ever.
        const bool in_the_chute = is.in_the_chute && (is.lid_open || COOP_MUT("needs_hold_each_other"));
        const bool on_the_tray = is.on_the_tray && (is.tray_out || COOP_MUT("needs_hold_each_other"));
        m.lid.look(in_the_chute, now);
        m.tray.look(on_the_tray || is.cubes || on_its_way, now);
        m.here.look(is.on || game_now < m.goes_until, now);
        if (COOP_MUT("who_goes_is_gone_at_once")) m.here.is = is.on;
        if (const u64 mine = part(m); mine != m.told) {
            m.told = mine;
            if (shared(m.thing) && !COOP_MUT("who_is_far_away_is_heard_late")) props_.part_changed(m.thing);
        }
    }
}

void Vending::bought(int thing) {
    Machine* m = find(thing);
    if (!m) return;
    m->loading++;
    m->loads_until = port_.game_time() + kLoads;
    m->tray.is = true;
}

void Vending::came(int thing) {
    Machine* m = find(thing);
    if (!m) return;
    m->loading = std::max(m->loading - 1, 0);
    m->falls_until = port_.game_time() + kFalls;
    m->tray.is = true;
}

u64 Vending::part(const Machine& m) { return (m.lid.is ? vending_machine::kLid : 0) | (m.tray.is ? vending_machine::kTray : 0) | (m.here.is ? vending_machine::kHere : 0); }

u64 Vending::my_part(int thing) const {
    const Machine* m = find(thing);
    return m ? part(*m) : 0;
}

bool Vending::shared(int thing) const { return find(thing) && props_.thing(thing).key && props_.thing(thing).there; }

bool Vending::doors(int thing, Doors& out) const {
    if (!shared(thing)) return false;
    const Machine* m = find(thing);
    // My own part at once, that of the others as the registry has it.
    const u64 others = props_.thing(thing).values[vending_machine::kNeeds].truth & ~part_of(self_, vending_machine::kBits);
    u64 anybody = my_part(thing);
    for (rep::PeerId p = 0; p < rep::kMaxPeers && !COOP_MUT("needs_are_private"); p++) anybody |= others >> (vending_machine::kBits * p) & part_of(0, vending_machine::kBits);
    const int app = int(COOP_MUT("doors_go_by_my_page") ? props_.thing(thing).values[vending_machine::kApp].seen : props_.believed(thing, vending_machine::kApp));
    const bool here = (anybody & vending_machine::kHere) || COOP_MUT("trays_stay_out_for_nobody");
    out.lid = (here && app == m->apps.recycler) || (anybody & vending_machine::kLid);
    out.tray = (here && app == m->apps.shop) || (anybody & vending_machine::kTray);
    return true;
}

std::string Vending::why(int thing) const {
    const Machine* m = find(thing);
    if (!m) return "no machine of this level";
    const auto& values = props_.thing(thing).values;
    const auto state = [](const Props::Value& v) {
        std::string text;
        for (const auto& [is, name] : {std::pair{v.asked != 0, " asked"}, {v.asleep, " asleep"}, {v.hot, " held back"}, {v.unsent, " unsent"}, {v.never, " never"}})
            if (is) text += name;
        return text;
    };
    const auto who = [&](u64 bit) {
        std::string text;
        for (rep::PeerId p = 0; p < rep::kMaxPeers; p++)
            if ((p == self_ ? my_part(thing) : values[vending_machine::kNeeds].truth >> (vending_machine::kBits * p)) & bit) text += " " + std::to_string(int(p));
        return text.empty() ? " nobody" : text;
    };
    const Props::Value& app = values[vending_machine::kApp];
    return "app " + std::to_string(props_.believed(thing, vending_machine::kApp)) + " (here " + std::to_string(app.seen) + state(app) + "), there:" + who(vending_machine::kHere) +
           ", lid needed by:" + who(vending_machine::kLid) + ", tray needed by:" + who(vending_machine::kTray) + state(values[vending_machine::kNeeds]) + ", seen here: " +
           std::to_string(int(m->seen_in_the_lid)) + " in the lid, " + std::to_string(int(m->seen_on_the_tray)) + " on the tray";
}

}  // namespace coop::world
