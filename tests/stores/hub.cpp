#include "hub.hpp"

#include <algorithm>

#include "base/hash.hpp"
#include "testing.hpp"

namespace coop::stores {

namespace {
constexpr double kBeam = 0.2;  // seconds from the code to the money
constexpr int kPlaces = 7;     // on the shelves of one store
}  // namespace

// ---- the game of one machine

void Shelves::scene_starts() {
    for (Store& s : at) s = {};
    for (int n = 1; n <= stores; n++) {
        at[n].there = at[n].open = true;
        if (!core.hold_back(n, machine().id != rep::kHost)) game_starts(n);
    }
}

void Shelves::game_starts(int n) {
    Store& s = at[n];
    s.started = true;
    if (!found(n)) {
        s.open = false;
        return;
    }
    s.called = s.hears = true;
    s.list.clear();
    if (const auto it = save_.stock.find(n); it != save_.stock.end()) {
        for (const Saved& box : std::vector<Saved>(it->second)) put_out(n, box);
        return;
    }
    for (int i = 0; i < goods_of_each; i++) put_out(n, {party.ledger.create("goods of a store"), 40 + 10 * i});
    save_store(n);
}

Thing Shelves::put_out(int n, Saved box) {
    Store& s = at[n];
    if (s.places >= kPlaces) {
        party.fail(testing::format("%s: a box fits on no shelf of store %d", machine().name.c_str(), n));
        return 0;
    }
    const int place = s.places++;
    const Vec3 on{0.3f * float(place) - 0.9f, 0.9f, 0.4f * float(n) - 0.8f};
    const Thing t = world().put_on_sale(u8(n), on, box.price, box.soul).id;
    s.list.push_back(t);
    return t;
}

/// It goes by its list: what exists still, also when it is being destroyed in this frame, and is not paid for.
void Shelves::write_down(int n) {
    std::vector<Saved> all;
    for (Thing t : at[n].list) {
        const auto it = world().objects().find(t);
        if (it != world().objects().end() && !it->second->paid) all.push_back({it->second->soul, it->second->price});
    }
    save_.stock[n] = all;
    save_.file = save_.stock;
    save_.writes++;
}

void Shelves::save_store(int n) {
    if (core.may_save(n)) write_down(n);
}

Port::Death Shelves::death(int n) {
    const bool common = people_are_common && machine().registry && machine().id != rep::kHost && core.common(n);
    return !at[n].dead ? Death::None : common ? Death::Common : Death::Own;
}

void Shelves::mourn(int n) {
    at[n].mourned++;
    save_.flag[n] = 1;
    save_.stock.erase(n);
}

void Shelves::he_dies(int n) {
    at[n].dead = true;
    if (at[n].hears) mourn(n);
}

Port::Filled Shelves::fill(int n, int step, bool at_once) {
    if (step == breaks_at) return Filled::Failed;
    if (!at_once && loads_for > 0 && ++loading_ < loads_for) return Filled::Working;
    loading_ = 0;
    if (const auto it = save_.stock.find(n); it != save_.stock.end()) {
        if (step < int(it->second.size()) && step != no_place_for) put_out(n, it->second[size_t(step)]);
        return step + 1 < int(it->second.size()) ? Filled::More : Filled::Done;
    }
    // New ones, and the game writes down what is there after each of its inventories.
    put_out(n, {party.ledger.create("new goods of his own store"), 40 + 10 * step});
    save_store(n);
    return step + 1 < goods_of_each ? Filled::More : Filled::Done;
}

void Shelves::list_what_is_there(int n) {
    at[n].list.clear();
    for (auto& [t, o] : world().objects())
        if (!o->doomed && o->store == n && !o->paid) at[n].list.push_back(t);
}

std::vector<Soul> Shelves::listed(int n) {
    std::vector<Soul> all;
    for (Thing t : at[n].list)
        if (const Object* o = world().find(t)) all.push_back(o->soul);
    std::sort(all.begin(), all.end());
    return all;
}

void Shelves::scan(int n, Thing box, double now) {
    if (!at[n].counter.scan) at[n].counter.scan = {{.box = box, .due = now + kBeam}};
}

/// The scripts of the stores, once a frame, with our hooks where the glue has them.
void Shelves::scripts(double now) {
    World& w = world();
    const bool others = machine().registry && !machine().off();
    for (int n = 1; n <= stores && at[n].open; n++) {
        Store& s = at[n];
        // The discount can change in any frame, and then every one of the list is touched.
        for (Thing t : s.list)
            if (const auto it = w.objects().find(t); it == w.objects().end()) party.fail(testing::format("%s: the list of store %d has a box that is gone: the game throws", machine().name.c_str(), n));
        std::erase_if(s.counter.near, [&](Thing t) { return w.objects().find(t) == w.objects().end(); });
        const auto box = [&](Thing t) {
            const Object* o = w.find(t);
            return Tills::Box{t, o && o->stand != Object::Stand::Parked, !others || machine().core->mine(t)};
        };
        for (Thing t : std::vector<Thing>(s.counter.near.begin(), s.counter.near.end())) {
            const Object* o = w.find(t);
            if (s.counter.scan || (o && o->paid)) continue;
            look_after_the_boxes(now);
            if (tills.counter_reads(box(t)) == Tills::Answer::No) continue;
            scan(n, t, now);
            s.counter.near.erase(t);
        }
        if (!s.counter.scan) continue;
        Counter::Scan& scan = *s.counter.scan;
        const Object* o = w.find(scan.box);
        if (now < scan.due) {
            if (others && o) machine().core->secure(scan.box);
            continue;
        }
        if (scan.since < 0) scan.since = now;
        const auto end = Tills::end_of_scan(o && o->stand != Object::Stand::Parked, o && o->paid, now - scan.since, [&] { return !others || machine().core->secure(scan.box); });
        if (end == Tills::End::Waits) continue;
        const Thing t = scan.box;
        s.counter.scan.reset();
        if (end == Tills::End::Fails || s.dead || save_.money <= o->price) {
            s.counter.errors++;
            continue;
        }
        save_.money -= o->price;
        w.find(t)->paid = true;
        party.buyers[o->soul].push_back(id);
        // The host has gone on, and she has not heard of that yet: in his next hub it stands on its shelf again.
        Machine& h = party.host();
        if (others && (!h.playing() || h.registry->world() != machine().registry->world())) party.ledger.torn.insert(o->soul);
        s.counter.sold++;
        save_.bought++;
        std::erase(s.list, t);
        save_store(n);
    }
    look_after_the_boxes(now);
}

void Shelves::look_after_the_boxes(double now) {
    World& w = world();
    tills.update(now, [&](u32 t) {
        const Object* o = w.find(t);
        Tills::Look look;
        look.gone = !o || o->paid;
        for (int h = 0; h < 2 && o; h++)
            for (Thing held : w.in_hand(h)) look.held |= held == t;
        look.lies = o && w.asleep(t);
        for (const Store& s : at) look.in_the_beam |= s.counter.near.count(t) > 0;
        return look;
    });
}

// ---- everybody's

Shelves& Stores::get(Machine& m) {
    std::unique_ptr<Shelves>& s = of[m.id];
    if (!s) {
        s = std::make_unique<Shelves>(*(party ? party : party = &m.party), m.id, saves[m.id]);
        s->goods_of_each = goods_of_each;
    }
    return *s;
}

void Stores::session_started(Machine& m) {
    Shelves& s = get(m);
    m.world->sells_here = [this, &s, &m](u8 store) { return m.registry && !m.off() && !off[m.id] && s.core.common(store); };
    m.world->came = [&s](Thing t, bool by_itself) { s.tills.comes(t, by_itself, s.party.now); };
    if (!off[m.id]) s.core.session_started(*m.registry, m.id == rep::kHost);
}
void Stores::session_ended(Machine& m, bool goes_on) {
    if (!off[m.id]) get(m).core.session_ended(goes_on);
}
void Stores::world_opened(Machine& m) {
    if (!off[m.id]) get(m).core.world_opened();
}
void Stores::scene_leaving(Machine& m) {
    get(m).core.scene_leaving(false);
    get(m).tills.clear();
    for (Shelves::Store& s : get(m).at) s = {};
}
void Stores::scene_starts(Machine& m) {
    if (!off[m.id]) return get(m).scene_starts();
    Shelves& s = get(m);
    for (int n = 1; n <= s.stores; n++) s.at[n] = {}, s.at[n].there = s.at[n].open = true, s.game_starts(n);
}
void Stores::state_changed(Machine& m, const rep::Entity& e) {
    if (!off[m.id]) get(m).core.state_changed(e);
}
void Stores::update(Machine& m, rep::WorldId here) {
    Shelves& s = get(m);
    Moment now;
    now.now = m.party.now;
    now.built = s.at[1].there;
    now.here = here;
    now.in_world = m.registry && m.playing();
    now.items = !m.off();
    now.coming_back = coming_back[m.id];
    if (!off[m.id]) s.core.update(now);
    if (!off[m.id] && s.core.fills()) s.core.work();
    s.scripts(m.party.now);
}

void Stores::switch_off(int who) {
    Machine& m = party->at(who);
    get(m).core.session_ended(true);
    get(m).core.scene_leaving(true);
    off[who] = true;
}
void Stores::switch_on(int who) {
    Machine& m = party->at(who);
    off[who] = false;
    if (!m.registry) return;
    get(m).core.session_started(*m.registry, who == 0);
    get(m).core.world_opened();
    get(m).core.resynced();
}

}  // namespace coop::stores
