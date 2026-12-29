// Random players on two to four machines who grab, throw, join, load, store, steal, die, leave and come, over a bad
// network, in worlds that are not kind either. party.cpp says what must hold.
//
//   --filter Model_RandomPlayers        only these, not those in which the host goes on all the time or that end in the middle of it
//   --seeds 500 [--bad 50]              more games, and it does not stop before so many of them have gone wrong
//   --first 17 --seeds 1 [--watch 35]   one game, told in detail if it goes wrong, with all that is known of thing 35
//   --live 1                            tell everything at once
#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "party.hpp"
#include "testing.hpp"

namespace coop::items {

namespace {

/// What a game is made of, all from its seed.
struct Plan {
    Rules rules;
    double chaos = 12;         // seconds of play before each quiet moment
    int rounds = 2;
    double busy = 0.25;        // seconds between two actions of a player, on average
    double comings = 0;        // chance per second that somebody comes or goes
    double scenes = 0;         // … that the host changes the scene
    double outages = 0;
    double longest_outage = 3;
    double offs = 0;           // … that somebody switches the feature off
    double packs = 0;          // … for each of them that he gets something that only he has
    double shuts = 0;          // … that a store shuts for somebody, or opens again, or the host takes his goods back
    bool strangers = false;    // the last guest has not found one of the merchants
    enum class End : u8 {
        AfterQuiet,  // after two quiet moments, and only the host plays on
        HeCloses,    // the host closes his game while they play, and all go on alone
        OneIsLost,   // the connection of one of them is gone for good while they play
    } end = End::AfterQuiet;
};

Plan plan_of(u64 seed) {
    Random dice(mix64(seed * 1000003));
    Plan p;
    p.rules.seed = seed;
    p.rules.patience = 4;
    p.rules.players = 2 + dice.below(3);
    p.rules.hub = dice.chance(0.3);
    p.rules.loose = 3 + dice.below(12);
    p.rules.keyed = dice.below(4);
    p.rules.enemies = dice.below(3);
    p.rules.way.latency = dice.chance(0.3) ? 0.005 : dice.between(0.01, 0.15);
    p.rules.way.jitter = dice.chance(0.5) ? dice.between(0, 0.06) : 0;
    p.rules.way.loss = dice.chance(0.5) ? dice.between(0, 0.15) : 0;
    p.rules.way.repeat = dice.chance(0.3) ? 0.05 : 0;
    p.rules.way.late = dice.chance(0.3) ? 0.02 : 0;
    p.rules.frame = dice.chance(0.8) ? 1.0 / 72 : dice.between(0.01, 0.05);
    Mischief& m = p.rules.mischief;
    m.slowest_build = dice.chance(0.5) ? 1 : 2 + dice.below(20);
    m.build_fails = dice.chance(0.3) ? dice.between(0, 0.3) : 0;
    m.slowest_ghost = dice.chance(0.5) ? 0 : dice.below(30);
    m.ghost_fails = dice.chance(0.15) ? 0.1 : 0;
    m.restless = dice.chance(0.3) ? 0.1 : 0;
    m.pit = dice.chance(0.4) ? 0.01 : 0;
    m.refuses_to_split = dice.chance(0.2) ? 0.3 : 0;
    m.silent_births = dice.chance(0.3) ? 0.5 : 0;
    m.lets_loose = dice.chance(0.3) ? 0.2 : 0;
    m.spills = dice.chance(0.3) ? 0.1 : 0;
    p.busy = dice.chance(0.3) ? 0.05 : dice.between(0.1, 0.5);
    p.comings = dice.chance(0.4) ? 0.15 : 0;
    p.scenes = dice.chance(0.4) ? 0.1 : 0;
    p.outages = dice.chance(0.2) ? 0.1 : 0;
    p.offs = dice.chance(0.2) ? 0.1 : 0;
    p.rules.cards = dice.chance(0.4) ? 0.4 : 0;
    p.rules.locks = dice.chance(0.5) ? 0.12 : 0;
    return p;
}

/// The same, but the host goes on every few seconds, and meanwhile everybody takes, gives and locks things: what counts is who has what in that moment.
Plan restless_plan_of(u64 seed) {
    Plan p = plan_of(seed);
    Random dice(mix64(seed * 7 + 3));
    p.scenes = dice.between(0.2, 0.6);
    p.rules.locks = dice.between(0.05, 0.3);
    p.busy = dice.between(0.05, 0.2);
    p.offs = dice.chance(0.1) ? 0.05 : 0;
    p.comings = dice.chance(0.2) ? 0.1 : 0;
    p.outages = dice.chance(0.1) ? 0.1 : 0;
    return p;
}

/// The same, and now and then one of the guests hears nothing for up to nine seconds. He goes on all the while, and then all of it comes at once.
Plan silent_plan_of(u64 seed) {
    Plan p = restless_plan_of(seed);
    p.outages = 0.25;
    p.longest_outage = 9;
    p.offs = 0;
    p.rules.pouches = seed % 3 == 0;
    return p;
}

/// Every second or third thing that somebody does has to do with the locks of his holsters.
Plan locked_plan_of(u64 seed) {
    Plan p = plan_of(seed);
    Random dice(mix64(seed * 11 + 5));
    p.rules.players = 3 + dice.below(2);
    p.rules.locks = dice.between(0.3, 0.6);
    p.rules.pouches = dice.chance(0.5);
    p.busy = dice.between(0.05, 0.15);
    p.scenes = dice.chance(0.5) ? dice.between(0.1, 0.4) : 0;
    p.offs = dice.chance(0.3) ? 0.1 : 0;
    p.comings = dice.chance(0.6) ? 0.2 : 0;
    p.outages = dice.chance(0.3) ? 0.15 : 0;
    p.longest_outage = 6;
    return p;
}

/// One or two hold a bag open, and everybody has his hands in it: all at once, back and forth, and now and then the bag itself goes to somebody else.
Plan bag_plan_of(u64 seed) {
    Plan p = plan_of(seed);
    Random dice(mix64(seed * 13 + 7));
    p.rules.players = 3 + dice.below(2);
    p.rules.hub = false;
    p.rules.loose = 4 + dice.below(6);
    p.rules.keyed = p.rules.enemies = 0;
    p.rules.bags = dice.between(0.4, 0.8);
    p.rules.cards = 0;
    p.rules.locks = dice.chance(0.3) ? 0.05 : 0;
    p.rules.pouches = dice.chance(0.3);
    p.rules.way.latency = dice.chance(0.2) ? 0.005 : dice.between(0.02, 0.12);
    p.rules.mischief.slowest_build = dice.chance(0.7) ? 1 : 2 + dice.below(8);
    p.rules.mischief.stacks = seed % 2 ? 0.7 : 0;
    p.busy = dice.between(0.04, 0.15);
    p.scenes = dice.chance(0.2) ? 0.1 : 0;
    p.offs = p.comings = 0;
    p.outages = dice.chance(0.15) ? 0.1 : 0;
    return p;
}

/// Each of them has a pack that nobody else has, and gets something out of it now and then: with bags, with holsters and locks, or with scenes that end.
Plan pack_plan_of(u64 seed) {
    Plan p = seed % 3 == 0 ? bag_plan_of(seed) : seed % 3 == 1 ? locked_plan_of(seed) : restless_plan_of(seed);
    p.packs = 0.4;
    return p;
}

/// The same with knives that stick in bags and in other things.
Plan skewer_plan_of(u64 seed) {
    Plan p = bag_plan_of(seed);
    p.rules.skewers = 0.35;
    p.rules.hub = seed % 4 == 1;
    return p;
}

/// In the hub, among the shelves of two stores that sell to everybody: they take, hand over, throw, carry out and pay, for one of them a merchant is a stranger, and now and then
/// the host has his goods for himself again.
Plan shop_plan_of(u64 seed) {
    Plan p = plan_of(seed);
    Random dice(mix64(seed * 17 + 9));
    p.rules.hub = true;
    p.rules.enemies = 0;
    p.rules.loose = dice.below(4);
    p.rules.goods = 2 + dice.below(9);
    p.rules.shopping = dice.between(0.4, 0.9);
    p.strangers = dice.chance(0.4);
    p.shuts = dice.chance(0.3) ? 0.1 : 0;
    p.busy = dice.between(0.05, 0.25);
    p.scenes = dice.chance(0.5) ? dice.between(0.05, 0.3) : 0;
    p.comings = dice.chance(0.5) ? 0.2 : 0;
    p.offs = dice.chance(0.3) ? 0.1 : 0;
    p.outages = dice.chance(0.3) ? 0.15 : 0;
    const int end = dice.below(4);
    if (end < 2) p.end = end ? Plan::End::OneIsLost : Plan::End::HeCloses, p.scenes = p.offs = p.comings = p.outages = p.shuts = 0;
    return p;
}

/// Everybody does something several times a second, until it is over in some moment.
Plan ending_plan_of(u64 seed, Plan::End end) {
    Plan p = restless_plan_of(seed);
    p.end = end;
    p.scenes = p.offs = p.comings = p.outages = 0;
    p.rules.pouches = seed % 3 == 0;
    return p;
}
Plan closing_plan_of(u64 seed) { return ending_plan_of(seed, Plan::End::HeCloses); }
/// In a level everything stays with the host.
Plan lost_plan_of(u64 seed) {
    Plan p = ending_plan_of(seed, Plan::End::OneIsLost);
    p.rules.hub = true;
    p.rules.enemies = 0;
    return p;
}

/// The same with many cards, and somebody is out every few seconds: whatever he has locked, his cards lie there for the others.
Plan out_plan_of(u64 seed) {
    Plan p = locked_plan_of(seed);
    Random dice(mix64(seed * 13 + 9));
    p.rules.pouches = true;
    p.rules.cards = dice.between(0.3, 0.7);
    p.rules.deaths = dice.between(0.01, 0.05);
    p.rules.hub = false;
    return p;
}

/// Packs in every other kind of game: with knives and silence, among the shelves, with somebody who is out, and until it ends in some moment.
Plan anywhere_with_packs(u64 seed) {
    using Of = Plan (*)(u64);
    constexpr Of kinds[] = {plan_of, shop_plan_of, closing_plan_of, lost_plan_of, silent_plan_of, skewer_plan_of, out_plan_of};
    Plan p = kinds[seed % std::size(kinds)](seed);
    p.packs = 0.4;
    return p;
}

class Player {
public:
    Player(Party& party, int machine) : party_(party), me_(machine), dice_(mix64(party.rules.seed * 97 + u64(machine))), open_(party.rules.seed % 2 == 0 || party.rules.bags > 0) {}

    void play(double busy) {
        Machine& m = party_.at(me_);
        if (!m.free_to_act()) return;
        party_.speaks = m.name.c_str();
        World& w = *m.world;
        w.bags_open_off_the_back = open_;
        if (is_out(m, w)) return;
        // A magazine is pushed against a gun until it goes in, or the player gives up.
        if (pushing_ && party_.now < push_until_) {
            const bool done = push_is_load_ ? w.load(push_hand_, pushing_) : w.join(push_hand_, pushing_, dice_.chance(0.4), dice_.chance(0.5));
            if (done) tell(push_is_load_ ? "loads into" : "joins to", pushing_);
            if (done || !w.holds(push_hand_)) pushing_ = 0;
        } else {
            pushing_ = 0;
        }
        // A scanner beeps until it is his, or gives up.
        if (scans_ && party_.now < scan_until_) {
            if (!w.find(scans_) || !w.for_sale(*w.find(scans_))) scans_ = 0;
            else if (party_.pay(me_, scans_)) scans_ = 0, paid_at_ = party_.now;
        } else {
            scans_ = 0;
        }
        if (party_.now < next_) return;
        next_ = party_.now + dice_.between(0, 2 * busy);
        if (party_.rules.skewers > 0 && blade_dice_.chance(party_.rules.skewers)) return skewers(m, w);
        if (party_.rules.shopping > 0 && dice_.chance(party_.rules.shopping)) return shops(m, w);
        if (party_.rules.locks > 0 && dice_.chance(party_.rules.locks)) return holsters(w);
        if (party_.rules.deaths > 0 && dice_.chance(party_.rules.deaths)) return dies(m);
        const int h = dice_.below(2);
        if (w.handle(h)) {
            if (dice_.chance(0.1)) w.release(h);
            return;
        }
        if (party_.rules.bags > 0 && dice_.chance(party_.rules.bags)) return open_bags(w, h);
        if (!w.holds(h)) empty_hand(m, w, h);
        else full_hand(m, w, h);
    }

private:
    /// In every second game: this knife goes into somebody whom only his machine has. No dice are thrown for that.
    bool of_his_own(const Object& o) const { return party_.rules.blades && o.soul % 3 == 0; }
    void tell(const char* what, Thing t = 0) {
        party_.note("%s %s %s", party_.at(me_).name.c_str(), what, t ? party_.at(me_).world->describe(t).c_str() : "");
    }
    template <class T>
    T any(const std::vector<T>& list) {
        return list.empty() ? T() : list[size_t(dice_.below(int(list.size())))];
    }
    /// Now and then he is out with that: his cards fall, and for some seconds he does nothing.
    void dies(Machine& m) {
        party_.note("%s dies", m.name.c_str());
        m.core->drop_everything();
        if (party_.rules.deaths <= 0 || !m.playing() || m.off() || dice_.chance(0.3)) return;
        party_.note("%s is out", m.name.c_str());
        m.core->leave_cards();
        cards_again_ = party_.now + 1;
        cards_with_him_.clear();
        out_until_ = party_.now + dice_.between(1, 5);
        out_in_ = party_.scene;
        pushing_ = 0;
    }

    /// What comes into a dead hand all the same falls out of it again, and none of his cards is with him or on its way there. What a friend has put into his bag in the moment in which he
    /// died comes later: he is looked through once a second (scene::Core::leave_cards).
    bool is_out(Machine& m, World& w) {
        if (party_.scene != out_in_ || !m.playing() || m.off()) out_until_ = 0;  // he goes on alone, or to the next level
        if (party_.now >= out_until_) return false;
        if (w.holds(0) || w.holds(1)) m.core->drop_everything(), m.core->leave_cards();
        if (party_.now >= cards_again_) m.core->leave_cards(), cards_again_ = party_.now + 1;
        std::map<Soul, double> with_him;
        for (auto& [t, o] : w.objects()) {
            if (o->def != kCard || o->doomed || o->stand != Object::Stand::Live) continue;
            for (const Object* on = o.get(); on; on = on->inside ? w.find(on->inside) : nullptr)
                if (on->worn || on->slot >= 0 || on->tied >= 0) {
                    const auto since = with_him.try_emplace(o->soul, cards_with_him_.contains(o->soul) ? cards_with_him_[o->soul] : party_.now).first->second;
                    if (party_.now - since > 1.1) party_.fail("a card is with " + m.name + ", who is out: " + w.describe(t));
                }
        }
        cards_with_him_ = std::move(with_him);
        return true;
    }

    /// A knife in his hand goes into a bag or into something else that is his by then, or what it is in comes off it.
    void skewers(Machine& m, World& w) {
        const int h = blade_dice_.below(2);
        if (!w.holds(h)) return;
        const Thing mine = w.in_hand(h).front();
        if (w.find(mine)->on_it) {
            if (blade_dice_.chance(0.1)) tell("pulls off the blade", mine), w.find(mine)->on_it = 0;
            return;
        }
        if (w.find(mine)->def != kJunk || w.find(mine)->group || w.find(mine)->enemy) return;
        std::vector<Thing> all = w.in_reach();
        std::erase_if(all, [&](Thing t) { return t == mine || w.find(t)->group || w.find(t)->on_it || (w.find(t)->def != kBag && (w.find(t)->def != kJunk || blade_dice_.chance(0.5))); });
        if (all.empty()) return;
        const Thing into = all[size_t(blade_dice_.below(int(all.size())))];
        if (w.find(into)->stand != Object::Stand::Live && !m.core->wake(into)) return;
        if (w.find(into)->stand != Object::Stand::Live) return;
        w.goes_into(mine, into);
        tell("drives a knife into", into);
    }

    /// What lies there, and the bag on his own back.
    std::vector<Thing> bags(World& w) {
        std::vector<Thing> all = w.in_reach();
        for (auto& [t, o] : w.objects())
            if (o->worn && !o->doomed && o->def == kBag) all.insert(dice_.chance(0.5) ? all.begin() : all.end(), t);
        return all;
    }

    void shops(Machine& m, World& w) {
        const int h = dice_.below(2), what = dice_.below(100);
        std::vector<Thing> goods = w.in_reach();
        std::erase_if(goods, [&](Thing t) { return !w.for_sale(*w.find(t)); });
        if (w.holds(h)) {
            const Thing t = w.in_hand(h).front();
            if (what < 30 && w.for_sale(*w.find(t))) {
                tell("carries out", t);
                w.carry_out(t);
            } else if (what < 60) {
                tell("lets go of", t);
                w.release(h, dice_.chance(0.4));
            } else if (w.for_sale(*w.find(t))) {
                tell("scans", t);
                scans_ = t, scan_until_ = party_.now + 1.5;
            } else if (what < 80 && w.store(h, dice_.below(3))) {
                tell("stores", t);
            }
        } else if (w.handle(h)) {
            if (dice_.chance(0.1)) w.release(h);
        } else if (what < 25) {
            if (const EntityId e = any(w.handles_in_reach()); e && w.grab_handle(h, e)) party_.note("%s reaches for entity %u", m.name.c_str(), e);
        } else if (const Thing t = any(goods); t && what < 75) {
            if (w.grab(h, t)) tell("grabs", t);
        } else if (t && what < 85) {
            if (m.core->wake(t)) tell("pushes", t), w.push(t, {float(dice_.between(-1, 1)), 0, float(dice_.between(-1, 1))});
        } else if (t && !scans_) {
            tell("scans on its shelf", t);
            scans_ = t, scan_until_ = party_.now + 1.5;
        }
    }

    /// Locks what is in one of them, or opens the lock, or takes off what the holster is on.
    void holsters(World& w) {
        const int slot = dice_.below(3);
        if (dice_.chance(0.15)) {
            if (w.other_belt(slot)) party_.note("%s has another belt with holster %d", party_.at(me_).name.c_str(), slot);
        } else if (w.lock(slot)) {
            tell(w.find(w.in_slot(slot))->tied >= 0 ? "locks" : "opens the lock of", w.in_slot(slot));
        }
    }

    void open_bags(World& w, int h) {
        const int what = dice_.below(100);
        std::vector<Thing> all = w.in_reach();
        std::erase_if(all, [&](Thing t) { return w.find(t)->def != kBag; });
        std::stable_partition(all.begin(), all.end(), [&](Thing t) { return w.find(t)->open; });
        const Thing bag = all.empty() ? 0 : dice_.chance(0.8) ? all.front() : any(all);
        if (!w.holds(h)) {
            if (!bag || what < 4) return;
            if (what < 14 || w.find(bag)->stored.empty()) {
                if (w.grab(h, bag)) tell("grabs", bag);
            } else if (const size_t which = size_t(dice_.below(8)); dice_.chance(0.15) ? w.take_one_from_bag(h, bag, which) : w.take_from_bag(h, bag, which)) {
                tell("takes out of a bag", w.in_hand(h).front());
            }
            return;
        }
        const Thing mine = w.in_hand(h).front();
        if (w.find(mine)->def != kBag) {
            if (what < 70) {
                if (bag && w.put_in_bag(h, bag)) tell("puts into a bag", mine);
            } else if (what < 80) {
                tell("opens (if it is a box)", mine);
                w.open_box(h);
            } else {
                tell("lets go of", mine);
                w.release(h);
            }
        } else if (!w.find(mine)->open ? what < 70 : what < 8) {
            if (w.open_bag(h)) tell(w.find(mine)->open ? "opens" : "shuts", mine);
        } else if (what >= 90) {
            tell("lets go of", mine);
            w.release(h, dice_.chance(0.3));
        }
    }

    void empty_hand(Machine& m, World& w, int h) {
        const int what = dice_.below(100);
        if (what < 6) {
            if (const Thing t = any(w.in_reach()); t && w.pull(h, t)) tell("pulls a round out of", t);
        } else if (what < 45) {
            // Not everybody pulls hard enough at what an enemy has.
            if (const Thing t = any(w.in_reach()); t && w.grab(h, t, !w.find(t)->enemy || dice_.chance(0.5))) tell("grabs", t);
        } else if (what < 62) {
            if (const EntityId e = any(w.handles_in_reach()); e && w.grab_handle(h, e)) party_.note("%s reaches for entity %u", m.name.c_str(), e);
        } else if (what < 72) {
            const int slot = dice_.below(3);
            if (dice_.chance(0.4) ? w.draw_one(h, slot) : w.draw(h, slot)) tell("draws", w.in_hand(h).front());
        } else if (what < 84) {
            for (Thing t : bags(w))
                if (const size_t which = size_t(dice_.below(8)); dice_.chance(0.3) ? w.take_one_from_bag(h, t, which) : w.take_from_bag(h, t, which)) {
                    tell("takes out of a bag", w.in_hand(h).front());
                    break;
                }
        } else if (what < 88) {
            if (w.take_from_stash(h, size_t(dice_.below(8)))) tell("takes out of the stash", w.in_hand(h).front());
        } else if (what < 91) {
            if (w.take_off(h, dice_.chance(0.5) ? kBelt : kBag)) tell("takes off", w.in_hand(h).front());
        } else if (what < 95) {
            // Something flies against something else, or a foot kicks it.
            if (const Thing t = any(w.in_reach()); t && m.core->wake(t)) {
                w.push(t, {float(dice_.between(-1, 1)), 0, float(dice_.between(-1, 1))});
                tell("pushes", t);
            }
        } else if (what < 97) {
            if (const Thing t = any(w.in_reach()); t && w.toggle_laser(t)) tell("switches the laser of", t);
        } else if (what < 98) {
            if (dice_.chance(0.5)) machine_eats(m, w);
            else if (!party_.enemies.empty() && party_.host().playing()) {
                party_.note("%s pulls at the clothes of an enemy", m.name.c_str());
                party_.strip(me_, h);
            }
        } else if (what < 99 && dice_.chance(0.3)) {
            dies(m);
        } else if (dice_.chance(0.05)) {
            party_.note("%s presses a clear button", m.name.c_str());
            m.core->clear(Clear(dice_.below(3)));
        }
    }

    void machine_eats(Machine& m, World& w) {
        std::vector<Thing> food;
        for (int i = 1 + dice_.below(3); i > 0; i--)
            if (const Thing t = any(w.in_reach()); t && !w.for_sale(*w.find(t)) && std::find(food.begin(), food.end(), t) == food.end()) food.push_back(t);
        if (food.empty()) return;
        for (Thing t : food) tell("wants to recycle", t);
        const int scene = party_.scene;
        m.core->take_first(food, [this, &m, food, scene](bool ours) {
            party_.note("%s %s", m.name.c_str(), ours ? "may recycle them" : "may not recycle them");
            if (!ours || scene != party_.scene) return;
            for (Thing t : food)
                if (const std::vector<Thing> stack = m.world->group_of(t); !stack.empty() && !m.world->find(stack.front())->inside) m.world->use_up(t, "recycled");  // else it lies in the chute no more
        });
    }

    void full_hand(Machine& m, World& w, int h) {
        const Thing mine = w.in_hand(h).front();
        const int what = dice_.below(100);
        if (w.for_sale(*w.find(mine)) && what >= 96) return;  // nothing of a player's makes it vanish
        const auto push = [&](Thing at, bool load) {
            if (!at) return;
            pushing_ = at;
            push_hand_ = h;
            push_is_load_ = load;
            push_until_ = party_.now + 0.6;
        };
        if (w.find(mine)->enemy) {
            // As long as an enemy has his hand on it as well there is nothing else that he can do with it.
            if (dice_.chance(0.5)) tell("lets an enemy have", mine), w.release(h);
            else if (w.tear(h)) tell("tears out of an enemy's hand", mine);
        } else if (const u16 def = w.find(mine)->def; (def == kBag || def == kBelt) && dice_.chance(0.3)) {
            if (w.wear(h)) tell("wears", mine);
        } else if (def == kBag && open_ && dice_.chance(w.find(mine)->open ? 0.03 : 0.5) && w.open_bag(h)) {
            tell(w.find(mine)->open ? "opens" : "shuts", mine);
        } else if (def == kBag && open_ && w.find(mine)->open && dice_.chance(0.85)) {
            // He rummages in it, or waits for somebody else to.
        } else if (def == kBag && dice_.chance(0.1) && w.hang_up(h)) {
            tell("hangs up, or not any more,", mine);
            w.release(h);
        } else if (const std::vector<Thing> all = bags(w); w.find(mine)->def == kCard && dice_.chance(0.3) && std::any_of(all.begin(), all.end(), [&](Thing t) { return w.find(t)->worn && w.put_in_bag(h, t); })) {
            tell("puts into the bag on his back", mine);
        } else if (const EntityId enemy = any(party_.enemies); w.find(mine)->def == kJunk && dice_.chance(0.1) && w.stab(h, enemy && of_his_own(*w.find(mine)) ? World::kMyOwn : enemy)) {
            tell("leaves in an enemy", mine);
        } else if (def == kJunk && dice_.chance(0.1) && w.plug_in(h)) {
            tell("plugs in", mine);
        } else if (what < 22) {
            tell("lets go of", mine);
            w.release(h, dice_.chance(0.4));
        } else if (what < 32) {
            if (w.store(h, dice_.below(3))) tell("stores", mine);
        } else if (what < 42) {
            for (Thing t : bags(w))
                if (w.put_in_bag(h, t)) {
                    tell("puts into a bag", mine);
                    break;
                }
        } else if (what < 45) {
            if (w.put_in_stash(h)) tell("puts into the stash", mine);
        } else if (what < 60) {
            push(any(w.in_reach()), w.find(mine)->def == kRound);
        } else if (what < 68) {
            if (w.split(h)) tell("takes apart", mine);
        } else if (what < 75) {
            if (w.eject(h)) tell("ejects a round from", mine);
        } else if (what < 83) {
            if (w.fire(h)) tell("fires", mine);
        } else if (what < 87) {
            tell("opens (if it is a box)", mine);
            w.open_box(h);
        } else if (what < 94) {
            if (const Thing t = any(w.in_reach()); t && w.scoop(h, t)) tell("takes one more", t);
        } else if (what < 96) {
            const int slot = dice_.below(3);
            if (!w.in_slot(slot) || dice_.chance(0.5)) w.copies[slot] = false;
            else if (slot == 2 && w.find(w.in_slot(slot))->def == kMagazine) w.copies[slot] = true;
        } else if (what < 97) {
            tell("crushes", mine);
            w.use_up(mine, "crushed");
        } else if (what < 98) {
            if (party_.now == paid_at_) return;  // no hand is so quick, and nobody could know yet that it is paid for: it would lie in its store again
            tell("blows up", mine);
            m.explode(mine);
        }
    }

    Party& party_;
    int me_;
    Random dice_;
    Random blade_dice_{mix64(party_.rules.seed * 53 + u64(me_))};
    bool open_;  // he holds bags open in his hand
    double next_ = 0;
    double out_until_ = 0;
    int out_in_ = -1;  // in this scene
    Thing pushing_ = 0;
    int push_hand_ = 0;
    bool push_is_load_ = false;
    double push_until_ = 0;
    Thing scans_ = 0;
    double scan_until_ = 0, paid_at_ = -1;
    double cards_again_ = 0;
    std::map<Soul, double> cards_with_him_;  // while he is out: since when
};

struct Outcome {
    std::string problem;
    double worst_gap = 0;
    u32 mixed = 0, given_up = 0, unwritten = 0;
    int builds = 0, saves = 0, guessed_wrong = 0, gone_with_a_card = 0, stuck = 0;
};

/// What stands at the host for a guest's thing that is in an enemy is led, and game/led ends that as soon as it is in nobody any more, here or by the word of whoever has it. Nobody pulls at it before. By that
/// word it can be in the next one already: a real hand has drawn it out of the first here too, on its way.
struct NobodyPulls final : Beside {
    void update(Machine& m, rep::WorldId) override {
        if (m.id != rep::kHost || !m.playing() || m.off()) return;
        std::vector<EntityId> over;
        m.core->each_led([&](EntityId id, Thing thing, bool) {
            const Object* o = m.world->find(thing);
            if (!o || !o->sticks_in || m.core->said_in(id) != o->sticks_in) over.push_back(id);
        });
        for (const EntityId id : over) m.core->lead_no_more(id, true);
    }
};

/// Now and then each of them gets something that only he has. Every third round is of a calibre that the others do not know.
void give_of_the_packs(const Plan& plan, Party& party, Random& pack, int leaving) {
    for (int i = 0; plan.packs > 0 && i < 4; i++) {
        if (!party.machines[i] || !party.at(i).playing() || party.at(i).off() || i == leaving || party.at(i).world->only_mine.size() >= 5 || !pack.chance(plan.packs * plan.rules.frame)) continue;
        constexpr u16 kinds[] = {kGun, kMagazine, kSight, kRound, kBag, kBox, kJunk, kJunk};
        World& w = *party.at(i).world;
        const Object* o = w.find(party.make(i, kinds[pack.below(int(std::size(kinds)))]));
        w.only_mine.insert(o->soul);
        if (o->def == kRound && o->soul % 3 == 0) w.nothing_like_it.insert(o->soul);
        party.note("%s has #%u out of a pack of his own", party.at(i).name.c_str(), o->soul);
    }
}
/// Which of his own each of them has now.
std::map<int, std::vector<Soul>> of_the_packs(Party& party) {
    std::map<int, std::vector<Soul>> all;
    for (int i = 0; i < 4; i++) {
        if (!party.machines[i]) continue;
        const World& w = *party.at(i).world;
        std::map<Soul, int> count;
        w.souls(count);
        for (Soul s : w.only_mine)
            if (count.count(s) && !w.told_as_another.count(s)) all[i].push_back(s);
    }
    return all;
}
void still_there(Party& party, const std::map<int, std::vector<Soul>>& before, const char* when) {
    for (const auto& [i, souls] : before) {
        if (!party.machines[i]) continue;
        std::map<Soul, int> count;
        party.at(i).world->souls(count);
        for (Soul s : souls)
            if (count[s] != 1 && party.ledger.fate[s] == Ledger::Fate::There) party.fail(testing::format("%s: #%u (%s) out of the pack of %s is there %d times", when, s, party.ledger.story[s].c_str(), party.at(i).name.c_str(), count[s]));
    }
}

/// What stays when it ends in the middle of the play.
void play_to_the_end(const Plan& plan, Party& party, std::vector<std::unique_ptr<Player>>& players, Random& dice, Random& pack) {
    if (!party.until(20, [&] { return party.everybody_in(); })) party.fail("not everybody has come into the world");
    const double end = party.now + dice.between(2, plan.chaos);
    do {
        party.tick();
        for (int i = 0; i < 4; i++)
            if (party.machines[i]) players[size_t(i)]->play(plan.busy);
        party.enemies_act(0.5 * plan.rules.frame);
        give_of_the_packs(plan, party, pack, 0);
    } while (party.ok() && (party.now < end || !party.everybody_in() || !party.host().playing()));
    if (!party.ok()) return;
    const auto before = of_the_packs(party);
    if (plan.end == Plan::End::OneIsLost) {
        party.lose_one_and_look(1 + dice.below(plan.rules.players - 1));
        return still_there(party, before, "one of them is lost");
    }
    party.close_the_game();
    if (before.count(0)) still_there(party, {{0, before.at(0)}}, "she has closed her game");
    // The others play on until they hear of it.
    auto latest = of_the_packs(party);
    const auto somebody_is_there = [&] {
        for (int i = 1; i < 4; i++)
            if (party.machines[i] && party.at(i).there()) return true;
        return false;
    };
    for (const double until = party.now + 20; party.ok() && somebody_is_there() && party.now < until;) {
        party.tick();
        latest = of_the_packs(party);
        for (int i = 1; i < 4; i++)
            if (party.machines[i] && party.at(i).there()) players[size_t(i)]->play(plan.busy);
    }
    still_there(party, latest, "all have heard that it is over");
    if (somebody_is_there()) party.fail("somebody never hears that it is over");
    party.check_what_is_left();
}

/// Whatever sticks in something is his who has that, and everybody has heard of it. Then it comes off: what hangs on a thing in a hand never lies quite still.
void knives_stick_as_told(Party& party) {
    for (auto& m : party.machines) {
        if (!m || !m->playing() || m->off()) continue;
        for (auto& [t, o] : m->world->objects()) {
            const Object* in = o->on_it && !o->doomed ? m->world->find(o->on_it) : nullptr;
            if (!in) continue;
            const EntityId knife = m->core->entity_of(t), into = m->core->entity_of(in->id);
            if (o->stand != Object::Stand::Live || in->stand != Object::Stand::Live) party.fail("a blade in something, and one of them is not his: " + m->world->describe(t) + " in " + m->world->describe(in->id));
            else if (knife && into && party.host().core->stuck(knife).body != into) party.fail("nobody has heard that " + m->world->describe(t) + " sticks in " + m->world->describe(in->id));
            party.stuck++;
            o->on_it = 0;
        }
    }
}

Outcome play(const Plan& plan) {
    std::vector<std::unique_ptr<Player>> players;  // what one of them waits for he is told until the last machine is gone
    Party party(plan.rules);
    Random dice(mix64(plan.rules.seed * 31337)), pack(mix64(plan.rules.seed * 31 + 11));
    for (int i = 0; i < 4; i++) players.push_back(std::make_unique<Player>(party, i));
    if (plan.strangers) party.at(plan.rules.players - 1).shut = 1;
    Outcome out;
    const auto wrong = [&](const char* when) {
        if (party.ok()) return false;
        out.problem = std::string(when) + party.report();
        return true;
    };
    if (plan.end != Plan::End::AfterQuiet) {
        play_to_the_end(plan, party, players, dice, pack);
        if (!wrong(plan.end == Plan::End::HeCloses ? "the host closes his game:" : "one of them is lost:"))
            for (auto& m : party.machines)
                if (m) out.builds += m->world->builds, out.saves += m->world->saves;
        return out;
    }
    int leaving = 0;
    double on_again[4] = {};
    const auto all_on = [&] {
        for (int i = 0; i < 4; i++)
            if (party.machines[i]) party.at(i).switch_on();
    };
    for (int round = 0; round < plan.rounds; round++) {
        if (!party.until(20, [&] { return party.everybody_in(); })) party.fail("not everybody has come into the world");
        for (const double end = party.now + plan.chaos; party.now < end && party.ok();) {
            party.tick();
            for (int i = 0; i < 4; i++)
                if (party.machines[i] && i != leaving) players[size_t(i)]->play(plan.busy);
            const double dt = plan.rules.frame;
            give_of_the_packs(plan, party, pack, leaving);
            party.enemies_act(0.5 * dt);
            if (dice.chance(plan.scenes * dt)) party.change_scene();
            if (plan.shuts > 0 && dice.chance(plan.shuts * dt)) {
                const int who = dice.below(4);
                if (!who) party.note("the host has his goods for himself"), party.doubt_payments(), party.common = 0;
                else if (party.machines[who]) party.at(who).shut ^= u8(1 + dice.below(2)), party.note("the stores that are shut for %s: %d", party.at(who).name.c_str(), party.at(who).shut);
            }
            if (const int who = 1 + dice.below(3); dice.chance(plan.outages * dt) && party.machines[who] && party.at(who).there()) {
                party.note("%s hears nothing for a while", party.at(who).name.c_str());
                party.outage(who, dice.between(0.2, plan.longest_outage));
            }
            for (int i = 0; i < 4; i++) {
                if (!party.machines[i] || i == leaving) continue;
                Machine& m = party.at(i);
                if (m.off() ? party.now >= on_again[i] : !dice.chance(plan.offs * dt / 4)) {
                    if (m.off()) party.note("%s has the feature on again", m.name.c_str()), m.switch_on();
                } else if (!m.off() && m.playing()) {
                    party.note("%s switches the feature off", m.name.c_str());
                    on_again[i] = party.now + dice.between(0.05, 4);
                    m.switch_off();
                }
            }
            if (leaving && party.at(leaving).say_goodbye()) {
                party.note("%s has left", party.at(leaving).name.c_str());
                party.at(leaving).leave();
                leaving = 0;
            }
            if (!leaving && dice.chance(plan.comings * dt)) {
                const int who = 1 + dice.below(3);
                if (party.disconnecting(who)) {
                    // The host still has him.
                } else if (!party.machines[who] || !party.at(who).there()) {
                    if (party.machines[who] && dice.chance(0.5)) {
                        party.note("%s comes back", party.at(who).name.c_str());
                        party.at(who).come_back();
                    } else {
                        party.note("guest %d comes", who);
                        party.join(who);
                        players[size_t(who)] = std::make_unique<Player>(party, who);
                    }
                } else if (dice.chance(0.5)) {
                    party.note("%s vanishes", party.at(who).name.c_str());
                    party.at(who).vanish();
                } else if (party.at(who).playing() && !party.at(who).off()) {
                    party.note("%s is about to leave", party.at(who).name.c_str());
                    leaving = who;
                }
            }
        }
        all_on();
        if (wrong("while they played:")) return out;
        while (leaving && !party.at(leaving).say_goodbye()) party.tick();
        if (leaving) party.at(leaving).leave();
        leaving = 0;
        party.settle(std::max(party.net.restored() - party.now, 0.0) + 1);
        if (!party.until(20, [&] { return party.everybody_in(); })) party.fail("not everybody has come into the world");
        if (plan.rules.skewers > 0) {
            party.settle(3);
            knives_stick_as_told(party);
        }
        party.settle(9);
        party.check_quiet();
        if (wrong("after a quiet moment:")) return out;
        for (auto& m : party.machines)
            if (m) m->world->mischief = plan.rules.mischief;
        for (int p = 1; p < 4; p++) party.net.way[p] = plan.rules.way;
    }
    for (const double end = party.now + dice.between(1, 4); party.now < end && party.ok();) {
        party.tick();
        for (int i = 0; i < 4; i++)
            if (party.machines[i]) players[size_t(i)]->play(plan.busy);
    }
    party.note("the host ends the session");
    party.check_the_end();
    if (wrong("at the end:")) return out;
    out.worst_gap = party.worst_gap;
    out.guessed_wrong = party.guessed_wrong;
    out.gone_with_a_card = party.gone_with_a_card;
    out.stuck = party.stuck;
    for (auto& m : party.machines) {
        if (!m) continue;
        const Troubles& t = m->core->troubles();
        out.mixed += t.mixed_groups;
        out.given_up += t.given_up;
        out.unwritten += t.unwritten;
        out.builds += m->world->builds;
        out.saves += m->world->saves;
    }
    return out;
}

void games(Plan (*plan_of)(u64 seed), int usual) {
    const u64 first = std::strtoull(testing::option("first", "1"), nullptr, 10);
    const int count = std::atoi(testing::option("seeds", std::to_string(kSlowBuild ? usual / 5 : usual).c_str())), most = std::atoi(testing::option("bad", "5"));
    Outcome sum;
    int bad = 0;
    for (u64 seed = first; seed < first + u64(count) && bad < most; seed++) {
        Plan plan = plan_of(seed);
        NobodyPulls blows;
        if ((plan.rules.blades = seed % 2 == 0)) plan.rules.beside = &blows;  // no dice are thrown for that, so all games are what they were
        plan.rules.trace = plan.rules.live = testing::option("live") != nullptr;
        Outcome o = play(plan);
        if (!o.problem.empty()) {
            bad++;
            // The same game once more, with everything that happens.
            if (count == 1) {
                plan.rules.trace = true;
                plan.rules.watch = Soul(std::atoi(testing::option("watch", "0")));
                o = play(plan);
            }
            CHECK_MSG(false, "seed %llu (%d players): %s", static_cast<unsigned long long>(seed), plan.rules.players, "");
            std::printf("%s\n", o.problem.c_str());
            continue;
        }
        sum.worst_gap = std::max(sum.worst_gap, o.worst_gap);
        sum.mixed += o.mixed, sum.given_up += o.given_up, sum.unwritten += o.unwritten;
        sum.builds += o.builds, sum.saves += o.saves, sum.guessed_wrong += o.guessed_wrong;
        sum.gone_with_a_card += o.gone_with_a_card;
        sum.stuck += o.stuck;
    }
    if (sum.stuck) std::printf("    %d times a blade is in something in a quiet moment\n", sum.stuck);
    std::printf("    %d games: %d objects built, %d written down, %u mixed groups, %u given up, %u not written, %d taken for something else, %d times somebody has gone with a card in his bag, longest invisible %.2f s\n",
                count, sum.builds, sum.saves, sum.mixed, sum.given_up, sum.unwritten, sum.guessed_wrong, sum.gone_with_a_card, sum.worst_gap);
}

}  // namespace

TEST(Model_RandomPlayers) { games(plan_of, 60); }
TEST(Model_TheHostGoesOnAllTheTime) { games(restless_plan_of, 40); }
TEST(Model_LocksAllTheTime) { games(locked_plan_of, 40); }
TEST(Model_NothingGetsThroughForAWhile) { games(silent_plan_of, 40); }
TEST(Model_HandsInOpenBags) { games(bag_plan_of, 80); }
TEST(Model_EachHasAPackOfHisOwn) { games(pack_plan_of, 90); }
TEST(Model_PacksInEveryKindOfGame) { games(anywhere_with_packs, 105); }
TEST(Model_KnivesInOpenBags) { games(skewer_plan_of, 60); }
TEST(Model_AmongTheShelves) { games(shop_plan_of, 100); }
TEST(Model_TheHostClosesHisGame) { games(closing_plan_of, 100); }
TEST(Model_OneOfThemIsLost) { games(lost_plan_of, 100); }
TEST(Model_SomebodyIsOutAllTheTime) { games(out_plan_of, 40); }

}  // namespace coop::items
