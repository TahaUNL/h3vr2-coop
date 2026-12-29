#include "made_up_game.hpp"

#include "net/random.hpp"

namespace coop::combat {

World::World(int count, std::unique_ptr<Carrier> carrier, Numbers n) : numbers(n), net(std::move(carrier)), generation(size_t(n.enemies)) {
    for (int i = 0; i < n.loose; i++) loose_owner.push_back(rep::PeerId(i % count));
    for (int i = 0; i < count; i++) machines.push_back(std::make_unique<Machine>(*this, i));
    net->on_event = [this](rep::PeerId me, rep::EntityId about, rep::EventKind kind, Bytes b, rep::PeerId from, double time) {
        machines[me]->core.event(about, kind, b, from, time);
    };
    net->on_world = [this](rep::PeerId me) {
        Machine& m = *machines[me];
        m.core.world_opened();
        m.copies.clear();
        m.empties_his_hand();  // what he had in it is gone with the scene
        m.visit++;
    };
    net->on_left = [this](rep::PeerId me, rep::PeerId who) { machines[me]->core.peer_left(who); };
}

World::~World() = default;

void World::add_things() {
    for (int i = 0; i < numbers.enemies; i++) net->add(enemy(i), game::kEnemy);
    for (int i = 0; i < numbers.drones; i++) net->add(kDrones + u32(i), game::kDrone);
}

/// He lies there for two seconds. What is on its way to him does not count, and he must not feel it.
void World::kill_player(int player) {
    if (!alive(player)) return;
    died[size_t(player)] = now();
    back[size_t(player)] = now() + 2;
    account.excuse([&](const std::string&, const Due& d) { return d.on_body && d.machine == player; });
}

/// The host turns the switch. The others hear of it, each at his time. What is on its way then does not count, on whatever machine it arrives.
void World::turn_friendly_fire() {
    const bool on = !friendly[0];
    turned++;
    friendly_known_at = now() + 0.25;
    for (size_t i = 0; i < machines.size(); i++)
        later.push_back({now() + (i == 0 ? 0 : 0.03 + double(dice(serial, i) % 100) / 500), [this, i, on] {
            friendly[i] = on;
            account.excuse([](const std::string&, const Due& d) { return d.friendly; });
        }});
}

/// Another one takes his place. Every machine looks at his state several times and asks whose kill it was.
void World::kill_enemy(int index, int killer) {
    const rep::EntityId dead = enemy(index);
    kills[dead].killer = killer;
    const std::string thing = testing::format(" on thing %d.%d.", int(Thing::Enemy), index);
    account.excuse([&](const std::string& key, const Due& d) { return d.enemy == dead || key.find(thing) != std::string::npos; });
    net->remove(dead);
    generation[size_t(index)]++;
    net->add(enemy(index), game::kEnemy);
    for (const auto& m : machines)
        for (int i = 0; i < 3; i++)
            later.push_back({now() + 0.1 * i, [this, dead, killer, &m = *m, visit = m->visit] {
                if (m.visit != visit || !m.in_session) return;
                Kill& k = kills[dead];
                k.counted += m.core.credits_kill(dead, killer < 0 ? rep::kNoPeer : rep::PeerId(killer));
                k.seen |= m.id() == killer;
            }});
}

void World::frame(double dt, const Script* act) {
    net->begin_frame(dt);
    for (auto& m : machines) m->update();
    for (size_t i = 0; i < later.size();) {
        if (later[i].at > now()) {
            i++;
            continue;
        }
        const auto what = std::move(later[i].what);
        later.erase(later.begin() + std::ptrdiff_t(i));
        what();
    }
    if (act)
        for (auto& machine : machines) {
            Machine& m = *machine;
            if (!m.in_session) continue;
            net::Random r(dice(serial, u64(m.id()), u64(now() * 1e6)));
            const int others = int(machines.size()) - 1;
            const auto happens = [&](double per_second) { return r.chance(per_second * dt); };
            const auto any_enemy = [&] { return enemy(r.below(numbers.enemies)); };
            if (happens(act->players_die)) kill_player(m.id());
            if (alive(m.id())) {
                if (happens(act->shots)) m.fire_gun(1);
                if (happens(act->loads)) m.fire_gun(9);
                if (happens(act->birdshot)) m.fire_gun(60);
                if (happens(act->blows)) m.strike((m.id() + 1 + r.below(others)) % (others + 1), r.below(4), 5 + float(r.below(20)));
                if (happens(act->grenades)) m.grenade(rep::PeerId(r.chance(0.3) ? r.below(others + 1) : m.id()));
                if (happens(act->capsules)) m.crush();
                if (happens(act->grips)) m.grip_or_let_go();
            }
            if (m.id() != 0) continue;
            if (happens(act->enemy_shots)) m.fire_gun(1, any_enemy());
            if (happens(act->enemy_loads)) m.fire_gun(9, any_enemy());
            if (happens(act->enemy_blows)) m.swing_of_enemy(any_enemy());
            if (happens(act->enemy_grenades)) m.enemy_grenade(any_enemy());
            if (happens(act->enemies_die)) kill_enemy(r.below(numbers.enemies), r.below(others + 2) - 1);
            // Not again before everybody has heard of it: the registry keeps the order, and this does not.
            if (act->switches > 0 && friendly_known() && happens(act->switches)) turn_friendly_fire();
        }
    std::set<i32> held;
    for (auto& m : machines)
        if (const i32 thing = m->in_session ? m->holds_for(1.5) : 0) CHECK_MSG(held.insert(thing).second, "two players have the same grenade in their hands");
    for (auto& m : machines) m->physics();
    for (auto& m : machines) m->late(net->network_tick(m->self()));
    net->end_frame();
}

}  // namespace coop::combat
