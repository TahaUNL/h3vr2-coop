// A calm game for a scenario: everybody is in, with empty hands, and after each step everything must be in order for everybody.
#pragma once

#include <chrono>
#include <source_location>

#include "game/schema.hpp"
#include "party.hpp"
#include "testing.hpp"

namespace coop::items {

/// A slow build does not play every variation: a scenario that has taken so long there begins no further game and has passed, if nothing
/// was wrong until then. The ordinary build plays all of them.
inline void enough_of(const std::source_location& test) {
    using Clock = std::chrono::steady_clock;
    static std::string name;
    static Clock::time_point since;
    if (name != test.function_name()) name = test.function_name(), since = Clock::now();
    else if (kSlowBuild && Clock::now() - since > std::chrono::seconds(5)) throw testing::Stop{};
}

struct Game : Party {
    explicit Game(int players = 2, Rules r = {}, const std::source_location& test = std::source_location::current()) : Party(with(r, players)) {
        enough_of(test);
        REQUIRE_MSG(until(20, [&] { return everybody_in(); }), "not everybody has come into the world");
        order("in the beginning");
        for (int p = 0; p < players; p++) world(p).release(0);
        order("with empty hands");
    }
    static Rules with(Rules r, int players) {
        r.players = players;
        if (r.way.latency == rep::Way{}.latency) r.way = {.latency = 0.04};
        return r;
    }
    void step(double seconds) { run(seconds); }
    void one() { tick(); }
    void order(const char* when) {
        run(3.5);
        check_quiet();
        REQUIRE_MSG(ok(), "%s:%s", when, report().c_str());
        // Where nothing goes wrong something that is there is also seen, apart from the time that it takes to make it.
        bool kind = true;
        for (auto& m : machines) kind &= !m || (m->world->mischief.slowest_build == 1 && m->world->mischief.ghost_fails == 0);
        if (kind) CHECK_MSG(worst_gap < may_be_invisible, "%s: invisible for %.2f s", when, worst_gap);
        else worst_gap = -1e9;
    }
    double may_be_invisible = 0.35;
    World& world(int i) { return *at(i).world; }

    /// A thing that lies around and belongs to this machine.
    Soul lying(int machine, u16 def) {
        const Thing t = make(machine, def);
        const Soul s = world(machine).find(t)->soul;
        order("something new lies there");
        return s;
    }
    /// The same for a gun with so many rounds in it.
    Soul revolver(int machine, int rounds) {
        Object& o = *world(machine).find(make(machine, kGun));
        while (int(o.rounds.size()) < rounds) o.rounds.push_back(ledger.create("round in a revolver"));
        const Soul s = o.soul;
        order("a revolver lies there");
        return s;
    }
    EntityId id(Soul s) { return entity(s); }
    PeerId owner(Soul s) { return host().registry->find(entity(s))->owner; }
    Place place(Soul s) {
        Place p;
        const rep::Entity* e = host().registry->find(entity(s));
        if (e) read(e->state(game::item_state::kPlace), p);
        return p;
    }
    /// The hands that this one has around it: 1 the left, 2 the right, 3 both.
    int hands(int machine, Soul s) {
        int n = 0;
        for (int h = 0; h < 2; h++)
            for (Thing t : world(machine).in_hand(h))
                if (world(machine).find(t)->soul == s) n |= 1 << h;
        return n;
    }
    bool holds(int machine, Soul s) { return hands(machine, s) != 0; }
    bool grab(int machine, Soul s, int hand = 0) { return world(machine).grab(hand, thing(machine, s)); }
    bool reach(int machine, Soul s, int hand = 0) { return world(machine).grab_handle(hand, entity(s)); }
    size_t rounds(int machine, Soul s) { return world(machine).find_soul(s)->rounds.size(); }
};

}  // namespace coop::items
