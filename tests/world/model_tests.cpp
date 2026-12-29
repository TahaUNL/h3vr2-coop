// Everything at once: players who do whatever they like on two to four machines, a host whose level changes by
// itself, a bad network, joins, leaves, outages, and the host going to the next level in the middle of it.
#include <chrono>
#include <cstdlib>

#include "party.hpp"

using namespace world_test;

namespace {

struct Totals {
    int actions = 0, refused = 0, joins = 0, leaves = 0, outages = 0, levels = 0, quiet = 0, alarms = 0, pulled = 0, gates = 0, off = 0;
    u32 wishes = 0, wishes_refused = 0;
    double seconds = 0;
};

class Model : Warnings {
public:
    Model(u32 seed, Totals& totals) : random_(seed), totals_(totals), party_(seed, quality()) {}

    void run() {
        const int guests = 1 + pick(3);
        party_.host().go_to(random_(), rooms());
        for (int i = 1; i <= guests; i++) {
            if (chance(0.5)) party_.run(real(0, 3));
            join(i);
        }
        for (int period = 0; period < 5; period++) {
            exact_ = true;
            remember_counters();
            choose_hot_ones();
            for (int n = int(real(3, 12) / Party::kFrame); n > 0; n--) frame(true);
            settle_down();
            if (!check("after a busy time", period)) return;
            alone(period);
        }
        party_.each([&](Machine& m) {
            totals_.wishes += m.world.props().counters().wishes;
            totals_.wishes_refused += m.world.props().counters().wishes_refused;
        });
        totals_.seconds += party_.net.now;
    }

private:
    // ---- chance

    int pick(int n) { return int(random_() % u32(n)); }
    double real(double lo, double hi) { return lo + (hi - lo) * std::uniform_real_distribution<double>(0, 1)(random_); }
    bool chance(double p) { return real(0, 1) < p; }
    int rooms() { return 4 + pick(14); }
    Quality quality() {
        Quality q{.latency = real(0.003, 0.12), .jitter = real(0, 0.04), .loss = chance(0.4) ? 0 : real(0, 0.12)};
        return q;
    }

    // ---- the party

    void join(int i) {
        Machine& m = party_.join(i);
        m.travel_time = real(0.05, 1.5);
        totals_.joins++;
    }

    void frame(bool busy) {
        party_.each([&](Machine& m) {
            m.on_late = busy && m.playing() ? std::function<void()>([this, &m] { play(m); }) : std::function<void()>();
            for (u64 item : items_)
                if (!m.level.items.contains(item) && !m.level.arriving.contains(item)) m.level.arriving[item] = m.level.clock() + real(0, 1.5);
            if (chance(0.002)) m.black = !m.black;
            // Who has it off while he comes in finds no more than what is still there: World_SwitchedOnForTheFirstTime…
            if (m.asleep && !m.playing()) m.switch_on();
        });
        party_.frame();
        party_.each([&](Machine& m) {
            CHECK_MSG(!m.over, "machine %d has lost the session", int(m.id));
            if (m.level.standing()) gates(m);
        });
        if (!busy) return;
        if (chance(0.0015)) {
            const int i = 1 + pick(3);
            if (party_.has(i)) {
                party_.net.outage(PeerId(i), chance(0.8) ? real(0.1, 1.5) : real(3.5, 7));
                totals_.outages++;
            }
        }
        if (chance(0.0008)) {
            const int i = 1 + pick(3);
            exact_ = false;
            if (!party_.has(i)) join(i);
            else {
                party_.leave(i);
                totals_.leaves++;
            }
        }
        if (chance(0.0008)) {
            // This feature alone is switched off, for some seconds. The host's as well.
            exact_ = false;
            if (const int i = pick(4); party_.has(i)) {
                Machine& m = party_.at(i);
                if (m.asleep) m.switch_on();
                else if (m.playing()) m.switch_off(), totals_.off++;
            }
        }
        if (chance(0.00025)) {
            exact_ = false;
            items_.clear();
            party_.host().go_to(random_(), rooms());
            totals_.levels++;
        }
    }

    /// Nobody is in a gate or has something in his hand, and nothing is on its way.
    void settle_down() {
        party_.each([](Machine& m) {
            m.black = false;
            if (m.asleep) m.switch_on();
        });
        for (int n = 0; n < 72 * 60; n++) {
            bool done = true;
            party_.each([&](Machine& m) {
                if (!m.level.standing()) return;
                for (Thing& t : m.level.things)
                    if (t.pull >= 0) t.pull = -1;
                if (m.level.inside_of >= 0) done = false;
            });
            leaving_ = true;
            frame(false);
            if (done && n > 72) break;
        }
        leaving_ = false;
    }

    /// A few things that everybody is after, so that they get in each other's way.
    void choose_hot_ones() {
        hot_.clear();
        const std::vector<Thing>& things = party_.host().level.things;
        for (int n = 0; n < 400 && hot_.size() < 6 && !things.empty(); n++) {
            const int i = pick(int(things.size()));
            const Class c = things[size_t(i)].found.cls;
            if (hot_.size() < 2 && (c != Class::Door || part_of_gate(party_.host().level, i))) continue;  // the host locks them
            if (c == Class::Door || c == Class::Lever || c == Class::CoilPort || c == Class::PopTarget || c == Class::Airlock || c == Class::ChipSocket ||
                c == Class::VendingMachine)
                hot_.push_back(i);
        }
    }

    // ---- what a player does in one frame

    void play(Machine& m) {
        MadeUp& level = m.level;
        const double busy = 0.06;
        for (Thing& t : level.things)
            if (t.pull >= 0 && chance(0.02)) t.pull = chance(0.3) ? float(real(0, 1)) : -1;
        if (!chance(busy)) return;
        int i = pick(int(level.things.size()));
        if (!hot_.empty() && chance(0.6)) i = hot_[size_t(pick(int(hot_.size())))];
        if (size_t(i) >= level.things.size() || !level.things[size_t(i)].there) return;
        Thing& t = level.things[size_t(i)];
        if (chance(0.8)) level.head_at = t.found.at;
        totals_.actions++;
        switch (t.found.cls) {
            case Class::Door:
                if (part_of_gate(level, i)) break;
                if (m.host() && chance(0.4)) level.set(i, door::kLocked, u64(pick(2)));
                else if (!level.press(i)) totals_.refused++;
                break;
            case Class::CardSlot:
                if (chance(0.3)) level.card(i);
                break;
            case Class::LaserFrame:
                if (m.host()) level.set(i, 0, u64(pick(5)));
                break;
            case Class::FuseBox:
            case Class::Breakable:
            case Class::NaniteCube:
            case Class::Bar:
            case Class::SoundSensor:
                if (chance(0.3)) level.damage(i);
                break;
            case Class::CoilPort:
            case Class::PopTarget:
                level.toggle(i);
                break;
            case Class::Merchant:
                if (chance(0.2)) level.set(i, 0, 1);
                break;
            case Class::PlugSocket:
            case Class::ChipSocket:
                if (t.v[0] && chance(0.2)) {
                    level.lose(i, real(0, 4));
                } else if (t.v[0]) {
                    if (t.found.cls == Class::ChipSocket) level.take_chip(i);
                    else level.set(i, 0, 0);
                } else {
                    const u64 item = rep::make_entity_id(m.id, u32(1000 + next_item_++));
                    items_.insert(item);
                    level.items.insert(item);
                    if (t.found.cls == Class::ChipSocket) level.put_chip(i, item);
                    else level.set(i, 0, item);
                }
                break;
            case Class::Lever:
            case Class::Crate:
                if (t.found.cls == Class::Crate && t.latches != 3 && chance(0.5)) t.latches |= u8(1 << pick(2));
                if (t.found.cls == Class::Crate && t.pull < 0 && chance(0.3)) {
                    t.where = float(real(0, 1));  // hit by something
                    break;
                }
                t.pull = float(real(0, 1.2));
                totals_.pulled++;
                break;
            case Class::VendingMachine:
                if (level.stands_at != i || !t.screen.on || !t.screen.started) level.stand_before(i);
                else if (chance(0.2)) level.stand_before(-1);
                else if (chance(0.1)) t.screen.busy = level.clock() + real(0, 2);
                else if (chance(0.1)) t.cubes += pick(20);
                else if (chance(0.1)) level.press_home(i);
                else if (chance(0.2)) level.press_way(i, chance(0.3));
                else if (chance(0.2) && t.screen.page().app == Screen::kShop && t.tray.at == 1) level.purchase(i, real(0, 1));
                else level.press_app(i, pick(Screen::kApps));
                break;
            case Class::Airlock: {
                Machine& who = m;
                if (who.world.may_open_airlock(who.number(i))) level.press_airlock(i);
                break;
            }
            default:
                break;
        }
        if (chance(0.02)) {
            level.trip_alarm(chance(0.5), {float(real(-9, 9)), 0, 0});
            totals_.alarms++;
        }
    }

    static bool part_of_gate(const MadeUp& level, int d) {
        for (const Thing& t : level.things)
            if (t.found.cls == Class::Airlock && (t.front == d || t.back == d)) return true;
        return false;
    }

    /// Players walk through the gate when its doors let them.
    void gates(Machine& m) {
        for (int g : m.level.all(Class::Airlock)) {
            const Thing& t = m.level.things[size_t(g)];
            const bool front = m.level.things[size_t(t.front)].v[0] != 0, back = m.level.things[size_t(t.back)].v[0] != 0;
            const bool inside = m.level.inside_of == g;
            if (!leaving_ && !inside && front && m.playing() && chance(0.05)) {
                m.level.head_at = t.found.at;
                m.level.walk_into(g);
                totals_.gates++;
            } else if (inside && (front || back) && chance(leaving_ ? 0.2 : 0.02)) {
                m.level.walk_out();
            }
        }
    }

    // ---- what must hold

    void remember_counters() {
        sent_ = 0;
        party_.each([&](Machine& m) { sent_ -= i64(m.world.props().counters().wishes); });
        handled_ = i64(party_.host().world.props().counters().handled);
    }

    bool check(const char* when, int period) {
        const int before = testing::failures();
        const bool calm = party_.calm(60);
        CHECK_MSG(calm, "%s %d: something is under way for ever", when, period);
        if (!calm)
            party_.each([&](Machine& m) {
                std::printf("      machine %d: playing %d, things %d, hands %d, requests %d, level %d\n", int(m.id), m.playing(), m.world.props().at_rest(),
                            m.world.moved().at_rest(), int(m.registry->stats().requests_waiting), int(m.world.level()));
                for (const Moved::Handle& h : m.world.moved().handles())
                    if (h.said.held || h.driven) {
                        const rep::Entity* e = m.registry->find(h.entity);
                        std::printf("        entity %u of %d: held %d, driven %d, at %.3f, said %.3f, track %s\n", h.entity, e ? int(e->owner) : -1, h.said.held, h.driven,
                                    double(m.level.where(h.number)), double(where(h.said.where)), h.track.empty() ? "empty" : "has samples");
                        party_.each([&](Machine& all) {
                            const rep::Entity* o = all.registry->find(h.entity);
                            if (!o) return;
                            const rep::FieldId field = h.crate ? rep::FieldId(coop::game::crate_stream::kLid) : rep::FieldId(coop::game::prop_stream::kMoving);
                            Reader r(o->stream(field));
                            const u64 at = r.varint();
                            const rep::Playback p = all.registry->playback(o->owner);
                            std::printf("          in the registry of %d: stream %.3f%s from %.3f, playback %.3f, newest %.3f, now %.3f\n", int(all.id), double(where(u16(at))),
                                        r.done() ? "" : " (nothing)", o->stream_time(field), p.time, p.newest, all.registry->host_time());
                        });
                    }
            });
        party_.compare(when);
        party_.each([&](Machine& m) {
            sent_ += i64(m.world.props().counters().wishes);
            CHECK_EQ(m.world.props().counters().impatient, 0u);
            CHECK_EQ(int(m.world.level()), int(Level::Same));
            CHECK(m.level.siren.active == party_.host().level.siren.active);
        });
        handled_ = i64(party_.host().world.props().counters().handled) - handled_;
        if (exact_) CHECK_MSG(sent_ == handled_, "%d wishes were made and %d handled", int(sent_), int(handled_));
        for (const char* never : {"no answer", "vanished", "impossible", "cannot be read", "not here"}) CHECK_MSG(Warnings::with(never) == 0, "a warning: %s", never);
        totals_.quiet++;
        return testing::failures() == before;
    }

    /// One thing for each, and nobody else touches it: what he has done is what counts for everybody.
    void alone(int period) {
        std::vector<int> free;
        MadeUp& host = party_.host().level;
        for (size_t i = 0; i < host.things.size(); i++) {
            const Class c = host.things[i].found.cls;
            const bool heavy = c == Class::Door && host.things[i].close_after == 0 && !host.things[i].v[door::kLocked] && !part_of_gate(host, int(i));
            if (heavy || c == Class::CoilPort || c == Class::PopTarget) free.push_back(int(i));
        }
        struct Deed {
            PeerId who;
            int thing;
            u64 value;
        };
        std::vector<Deed> deeds;
        party_.each([&](Machine& m) {
            if (free.empty()) return;
            const size_t n = size_t(pick(int(free.size())));
            const int thing = free[n];
            free.erase(free.begin() + std::ptrdiff_t(n));
            m.level.toggle(thing);
            for (Thing& t : m.level.things) t.made = {};
            deeds.push_back({m.id, thing, m.level.things[size_t(thing)].v[0]});
        });
        CHECK(party_.calm(40));
        for (const Deed& d : deeds) {
            CHECK_MSG(party_.host().says(d.thing) == d.value, "period %d: what player %d has done alone is lost", period, int(d.who));
            CHECK_MSG(party_.at(d.who).level.things[size_t(d.thing)].made[0] == 0, "period %d: for player %d it jumped back", period, int(d.who));
            if (d.who != 0) CHECK_EQ(party_.host().level.things[size_t(d.thing)].made[0], 1);
        }
        party_.compare("after one deed for each");
    }

    std::mt19937 random_;
    Totals& totals_;
    Party party_;
    std::set<u64> items_;
    std::vector<int> hot_;
    int next_item_ = 0;
    bool exact_ = true, leaving_ = false;
    i64 sent_ = 0, handled_ = 0;
};

}  // namespace

TEST(World_Model_EverythingAtOnce) {
    const int seeds = std::atoi(testing::option("seeds", kSlowBuild ? "12" : "60")), first = std::atoi(testing::option("first", "1"));
    Totals t;
    const auto start = std::chrono::steady_clock::now();
    // Two at one lid in the same moment, which is rare: in one of them after an outage.
    std::vector<int> all{1503, 160};
    for (int s = first; s < first + seeds; s++) all.push_back(s);
    for (int s : all) {
        const int before = testing::failures();
        Model(u32(s), t).run();
        if (testing::failures() != before) {
            std::printf("    seed %d\n", s);
            break;
        }
    }
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("    %d seeds, %.0f minutes of play in %.1f s: %d actions, %d wishes (%d refused), %d levers and lids, %d ways through the gate, %d alarms,\n", seeds, t.seconds / 60, took,
                t.actions, int(t.wishes), int(t.wishes_refused), t.pulled, t.gates, t.alarms);
    std::printf("    %d joins, %d leaves, %d outages, %d changes of level, %d times switched off, %d quiet moments with everything equal\n", t.joins, t.leaves, t.outages, t.levels, t.off,
                t.quiet);
    if (seeds >= 60) CHECK(t.leaves > 20 && t.outages > 50 && t.levels > 10 && t.wishes_refused > 10 && t.gates > 50 && t.off > 30);
}
