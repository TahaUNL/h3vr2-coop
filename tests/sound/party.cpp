#include "party.hpp"

#include <algorithm>
#include <cmath>

namespace coop::sound {

namespace {


struct Told {  // the events of the other features
    int deed;
    Vec3 at;
    rep::EntityId thing;
};

}  // namespace

/// "--log all" prints what the registry says.
void watch_the_log() {
    log::set_sink([](log::Level level, const char* line) {
        if (testing::option("log")) std::printf("        %s\n", line);
        CHECK_MSG(level < log::Level::Error, "%s", line);
    });
}
const bool log_is_watched = (watch_the_log(), true);

Machine::Machine(Party& party, rep::PeerId id)
    : id(id), link(id == rep::kHost ? party.net.host() : party.net.join(id)), registry(rep::Replicator::create(*link, *this, kKinds)),
      core(made_up_table(), *this), party_(party), random_(party.seed * 31 + id * 7919 + u64(party.net.now * 1000)) {
    link->clock_offset = 1000.0 * id;
    core.session_started();
    heading_ = float(id) * 1.7f;
}

double Machine::session_time() const { return party_.net.now; }

// ---- the world

void Party::open_world() {
    machines[0]->registry->open_world({});
    machines[0]->loading = 0.1;
}

void Machine::switch_off() {
    core.session_ended(true);
    core.scene_leaving();
    asleep_ = true;
}

void Machine::switch_on() {
    asleep_ = false;
    core.session_started();
    core.world_opened();
}

void Machine::running(const Table&, std::vector<std::pair<Made, Voice>>& out) {
    for (auto& [v, r] : voices_)
        if (r.native && r.goes_on && !r.told_kind && life(v) != Life::Over) {
            r.told_kind = true;  // until the core forgets it
            out.emplace_back(r.made, v);
        }
}

void Machine::world_opened() {
    if (!asleep_) {
        core.world_opened();
        core.scene_leaving();
    }
    entered_ = false;
    entered_at = kForEver;
    ready_at_ = session_time() + loading;
    live_.clear();
    tracks_.clear();
    settling_.clear();
    changed_.clear();
    later_.clear();
    in_hand = body = rep::kNoEntity;
    horn = 0;
    // The sounds of the old scene are gone with it.
    for (auto& [v, r] : voices_) r.stopped = true;
}

void Machine::enter() {
    entered_ = true;
    entered_at = session_time();
    const Vec3 at{float(id) * 1.5f, 0, 0};
    const rep::FieldValue place{kPlace, bytes_of(at)};
    body = registry->spawn(game::kPlayer, {}, {}, {&place, 1});
    live_[body] = at;
    if (id != rep::kHost) return;
    const auto put = [&](rep::Kind kind, Vec3 where) {
        const rep::FieldValue p{kPlace, bytes_of(where)};
        const rep::EntityId e = registry->spawn(kind, {}, {}, {&p, 1});
        live_[e] = where;
        return e;
    };
    for (int i = 0; i < party_.rules.items; i++) put(game::kItem, {float(i % 5) * 2 - 4, 0.1f, float(i / 5) * 2 - 3});
    for (int i = 0; i < party_.rules.enemies; i++) put(game::kEnemy, {float(i) * 3 - 5, 1, 6});
    const u32 none = 0;
    const rep::FieldValue turns{kTurns, bytes_of(none)};
    registry->spawn(game::kProp, {}, {&turns, 1});
}

void Machine::spawned(rep::Entity& e) {
    // The items feature builds it here: its parts find their places.
    if (e.kind != game::kItem || e.owner == id) return;
    settling_[e.id] = session_time() + 0.3;
    for (double after : {0.0, 0.1, 0.25})
        look_forward_to(after, [this, e = e.id] {
            if (find(e) && find(e)->owner != id) make(kBolt, {object(kThing, e), where_is(*this, e)}, deed("a part finds its place", {}, For::Nobody));
        });
}

void Machine::owner_changed(rep::Entity& e, rep::PeerId, Bytes) {
    changed_[e.id] = session_time();
    if (e.id != in_hand || e.owner == id) return;
    // Somebody else was first: my hand opens, and the object is parked. Nothing ends what it was doing.
    in_hand = rep::kNoEntity;
    horn = 0;
    live_.erase(e.id);
}

void Machine::refused(std::span<rep::Entity* const> all, Bytes) {
    for (rep::Entity* e : all) owner_changed(*e, id, {});
}

bool Machine::approve(rep::PeerId, std::span<rep::Entity* const> all, Bytes) {
    for (rep::Entity* e : all)
        if (read_as<u8>(e->state(kHeldBy)) != 0) return false;
    return true;
}

void Machine::state_changed(rep::Entity& e, rep::FieldId) {
    if (e.kind != game::kProp) return;
    // A door: whoever has not moved it himself moves it now, and it makes its sound here.
    const Told t = read_as<Told>(e.state(kTurns));
    if (t.thing == rep::EntityId(id)) return;
    look_forward_to(0, [this, t] {
        const game::Applying others;
        make(kLever, {object(kWall), t.at}, t.deed);
    });
}

void Machine::event(rep::Entity*, rep::EventKind kind, Bytes b, rep::PeerId from, double time) {
    switch (kind) {
        case game::kPropose: {  // to the host: a door
            rep::EntityId door = rep::kNoEntity;
            registry->each(game::kProp, [&](rep::Entity& e) { door = e.id; });
            const Told t = read_as<Told>(b);
            registry->set_state(door, kTurns, b);
            look_forward_to(0, [this, t] {
                const game::Applying others;
                make(kLever, {object(kWall), t.at}, t.deed);
            });
            return;
        }
        case game::kShot:
        case game::kBlast: {
            const Told t = read_as<Told>(b);
            look_forward_to(0, [this, t, kind] {
                const game::Applying others;
                make(kind == game::kShot ? kGunshot : kBoom, {object(kPiece), t.at}, t.deed);
            });
            return;
        }
        case game::kEnemyHit: {  // to the host: he cries out
            const Told t = read_as<Told>(b);
            look_forward_to(0, [this, t] {
                if (!find(t.thing)) return;
                const game::Applying others;
                const Vec3 at = live_at(t.thing);
                if (rested(kReload, t.thing)) make(kReload, {object(kFoe, t.thing), at}, deed("an enemy feels a hit of a guest", at));
            });
            return;
        }
        default:
            if (!asleep_) core.event(kind, b, from, time);
            return;
    }
}

// ---- places

std::vector<rep::EntityId> Machine::all(rep::Kind kind) const {
    std::vector<rep::EntityId> v;
    registry->each(kind, [&](rep::Entity& e) { v.push_back(e.id); });
    std::ranges::sort(v);
    return v;
}

std::vector<rep::EntityId> Machine::free_items() const {
    std::vector<rep::EntityId> v = all(game::kItem);
    std::erase_if(v, [&](rep::EntityId e) { return e == in_hand || read_as<u8>(find(e)->state(kHeldBy)) != 0; });
    return v;
}

bool Machine::where(rep::EntityId e, int, Pose& out) {
    const rep::Entity* x = find(e);
    if (!x) return false;
    if (x->owner == id) {
        const auto l = live_.find(e);
        if (l == live_.end()) return false;
        out.p = l->second;
        return true;
    }
    const auto t = tracks_.find(e);
    if (t == tracks_.end() || t->second.empty()) return false;
    out.p = t->second.at(registry->playback(x->owner));
    return true;
}

Vec3 where_is(Machine& m, rep::EntityId e) {
    Vec3 at;
    m.where(e, 0, at);
    return at;
}

void Machine::move(double dt) {
    if (body == rep::kNoEntity) return;
    // Everybody walks in circles of his own, now and then he runs.
    heading_ += float(dt) * 0.7f;
    const float speed = 1.5f + 2.0f * std::sin(float(session_time()) * 0.5f + float(id));
    live_[body] += Vec3{std::sin(heading_), 0, std::cos(heading_)} * float(speed * dt);
    if (in_hand != rep::kNoEntity) live_[in_hand] = hand();
    if (id == rep::kHost)
        for (rep::EntityId e : all(game::kEnemy)) live_[e] += Vec3{std::sin(float(session_time()) + float(e)), 0, 0} * float(dt);
}

void Machine::write_places() {
    if (!registry->network_tick()) return;
    for (const auto& [e, at] : live_)
        if (find(e) && find(e)->owner == id) registry->set_stream(e, kPlace, bytes_of(at), registry->host_time());
}

// ---- what the game asks and is asked

Source Machine::what_is(Object o) {
    const auto kind = Kind_(o >> 32);
    const rep::EntityId e = rep::EntityId(o & 0xFFFFFFFF);
    Source s;
    switch (kind) {
        case kMyRig:
            s.is = Source::Is::Me;
            s.entity = body;
            s.part = 16;
            break;
        case kThing: {
            s.is = Source::Is::Item;
            const rep::Entity* x = find(e);
            s.entity = x ? e : rep::kNoEntity;
            s.mine = !x || x->owner == id;
            s.carried = e == in_hand;
            const auto until = settling_.find(e);
            s.settling = until != settling_.end() && session_time() < until->second;
            break;
        }
        case kFoe:
            s.is = Source::Is::Enemy;
            s.entity = e;
            s.part = 3;
            s.mine = id == rep::kHost;
            break;
        case kBody:
            s.is = Source::Is::Player;
            s.entity = e;
            break;
        case kDesk: s.is = Source::Is::Machine; break;
        case kWall: s.is = Source::Is::Level; break;
        case kPiece: s.is = Source::Is::Unknown; break;
        default: CHECK_MSG(false, "strange object"); break;
    }
    return s;
}

Nearby Machine::around(Vec3 at, float reach) {
    Nearby n;
    for (rep::EntityId e : all(game::kItem)) {
        Vec3 there;
        if (!where(e, 0, there) || distance(there, at) > reach) continue;
        (find(e)->owner == id || e == in_hand ? n.mine : n.others) = true;
    }
    n.to_hand = distance(hand(), at);
    return n;
}

Voice Machine::make(int event, const How& how, int deed) {
    Sound s;
    s.event = made_up(event);
    s.at = how.at;
    s.clash = how.clash;
    s.line = std::to_string(deed);  // so that it can be recognised wherever it is heard
    const Made made{how.object, s};
    const Answer a = asleep_ ? Answer{} : core.asks(made);
    if (!a.play) return 0;
    Deed& d = party_.account.deeds[size_t(deed)];
    d.heard[id]++;
    Ringing& r = voices_[++last_];
    r = {deed, true, d.goes_on, a.follow != 0, session_time() + how.lasts, false, false, -1, made};
    if (a.follow != 0) core.follows(a.follow, last_);
    return last_;
}

Voice Machine::clash(int event, rep::EntityId thing, Object other, Vec3 at, int deed) {
    if (!asleep_ && !core.clashes(object(kThing, thing), other, at)) return 0;
    How how;
    how.at = at;
    how.clash = true;
    return make(event, how, deed);
}

void Machine::end(Voice v) {
    voices_.at(v).stopped = true;
    if (!asleep_) core.stopped(v);
}

Voice Machine::play(const Sound& s, int speaker, const Pose& where) {
    const Vec3 at = where.p;
    const int deed = std::atoi(s.line.c_str());
    Deed& d = party_.account.deeds[size_t(deed)];
    d.heard[id]++;
    if (speaker >= 0) speakers_[size_t(speaker)] = at;
    if (!d.goes_on) {
        const double off = double(distance(at, d.at));
        party_.account.worst_delay = std::max(party_.account.worst_delay, session_time() - d.time);
        // Somebody else can have taken the thing in the meantime: then it is seen on its way to him.
        if (!d.on_its_way && off > party_.rules.off) party_.account.elsewhere++;
        CHECK_MSG(off < kAstray + 0.1, "%s (machine %d, at %.3f) was heard %.2f m from where it was, on machine %d at %.3f", d.what.c_str(), d.maker, d.time, off,
                  int(id), session_time());
    }
    voices_[++last_] = {deed, false, d.goes_on, true, session_time() + d.lasts, false, false, speaker};
    begun_now_++;
    return last_;
}

Life Machine::life(Voice v) {
    const Ringing& r = voices_.at(v);
    if (r.stopped || session_time() >= r.ends) return Life::Over;
    return r.stranded ? Life::Stranded : Life::Sounds;
}

int Machine::deed(const char* what, Vec3 at, For who, double lasts, bool goes_on) {
    return party_.account.open({what, registry->host_time(), at, id, who, goes_on, lasts});
}

std::multiset<int> Machine::followed() const {
    std::multiset<int> s;
    for (const auto& [v, r] : voices_)
        if (!r.native && r.goes_on && !r.stopped && session_time() < r.ends) s.insert(r.deed);
    return s;
}

std::multiset<int> Machine::going_on() const {
    std::multiset<int> s;
    for (const auto& [v, r] : voices_)
        if (r.native && r.goes_on && r.told_kind && !r.stopped && session_time() < r.ends) s.insert(r.deed);
    return s;
}

// ---- deeds

void Machine::take(rep::EntityId e) {
    if (e == rep::kNoEntity || !registry->claim({&e, 1})) return;
    const u8 yes = 1;
    registry->set_state(e, kHeldBy, bytes_of(yes));
    const Vec3 at = hand();
    make(kGrip, {object(kMyRig), at}, deed("a hand takes something", live_at(body)));
    in_hand = e;
    taken_at = session_time();
    live_[e] = at;
    if (random_.chance(0.5)) return;
    // Here it was only a picture. The mod builds it into the hand, and its bolt snaps into place.
    settling_[e] = session_time() + 0.3;
    look_forward_to(0.1, [this, e] {
        if (e == in_hand) make(kBolt, {object(kThing, e), hand()}, deed("a part finds its place in his hand", {}, For::Nobody));
    });
}

void Machine::let_go() {
    if (horn != 0) end(horn);  // the finger is off the button
    horn = 0;
    const u8 no = 0;
    registry->set_state(in_hand, kHeldBy, bytes_of(no));
    in_hand = rep::kNoEntity;
}

void Machine::consume() {
    if (horn != 0) voices_.at(horn).stranded = true;
    horn = 0;
    registry->despawn(in_hand);
    live_.erase(in_hand);
    in_hand = rep::kNoEntity;
    if (party_.rules.items > int(all(game::kItem).size())) {  // something else comes instead of it
        const Vec3 at = live_at(body) + Vec3{1, 0, 1};
        const rep::FieldValue p{kPlace, bytes_of(at)};
        live_[registry->spawn(game::kItem, {}, {}, {&p, 1})] = at;
    }
}

void Machine::act() {
    const double much = party_.rules.busy * kFrame;
    const auto happens = [&](double per_second) { return random_.chance(per_second * much); };
    const auto tell = [&](rep::EventKind kind, const Told& t, rep::Delivery how, rep::Audience to = rep::Audience::others()) {
        registry->send_event(rep::kNoEntity, kind, bytes_of(t), to, how);
    };
    const Vec3 me = live_at(body), at_hand = hand();
    const Object my_hand = object(kMyRig);

    if (in_hand == rep::kNoEntity) {
        if (happens(2) && rested(kGrip, my_hand)) take(some(free_items()));
    } else {
        const Object thing = object(kThing, in_hand);
        const auto with_it = [&](const char* what) {
            const int d = deed(what, at_hand);
            party_.account.deeds[size_t(d)].on_its_way = session_time() - taken_at < 0.5;
            return d;
        };
        if (settling_.count(in_hand) && session_time() < settling_[in_hand]) return;  // nobody is that quick
        if (happens(8) && rested(kBolt, thing)) make(kBolt, {thing, at_hand}, with_it("a bolt moves in his hand"));
        if (happens(4)) {
            const int d = deed("he shoots", at_hand);
            make(kGunshot, {thing, at_hand}, d);
            tell(game::kShot, {d, at_hand, 0}, rep::Delivery::Loose);
        }
        // The pin of a grenade: the game gives a place only.
        if (happens(1) && rested(kBolt, 0)) make(kBolt, {0, at_hand + Vec3{0.1f, 0, 0}}, deed("a pin comes out", at_hand));
        if (happens(0.3) && rested(kBolt, thing)) {
            // A box, a capsule, a grenade: its last sound and its end in one frame, in the order in which the game does it.
            make(kBolt, {thing, at_hand}, with_it("the last sound of a thing"));
            consume();
        } else if (happens(0.7) && rested(kGrip, my_hand)) {
            // It falls and meets the ground, or somebody else's thing.
            const rep::EntityId e = in_hand;
            make(kGrip, {my_hand, at_hand}, deed("a hand opens", me));
            let_go();
            const Vec3 ground{at_hand.x, 0, at_hand.z};
            const rep::EntityId target = random_.chance(0.4) ? some(free_items()) : rep::kNoEntity;
            look_forward_to(0.4, [this, e, ground, target] { fall(e, ground, target); });
        }
    }

    if (happens(1)) {
        const rep::EntityId foe = some(all(game::kEnemy));
        if (Vec3 at; foe != rep::kNoEntity && where(foe, 0, at) && rested(kStab, foe)) {
            make(kStab, {object(kFoe, foe), at}, deed("a blade meets an enemy", at));
            if (id != rep::kHost) tell(game::kEnemyHit, {0, at, foe}, rep::Delivery::Ordered, rep::Audience::host());
        }
    }
    if (happens(0.5)) {
        const rep::EntityId other = some(all(game::kPlayer));
        if (Vec3 at; other != body && other != rep::kNoEntity && where(other, 0, at) && rested(kStab, other)) {
            const int d = deed("a blade meets a friend", at);
            party_.account.deeds[size_t(d)].on_its_way = true;
            make(kStab, {object(kBody, other), at}, d);
        }
    }
    if (happens(0.5)) {
        const Vec3 at = me + Vec3{2, 0, 2};
        const int d = deed("an explosion", at);
        make(kBoom, {object(kPiece), at}, d);
        tell(game::kBlast, {d, at, 0}, rep::Delivery::Ordered);
    }
    if (happens(0.7) && rested(kButton, 0)) {
        const Vec3 at = me + Vec3{0.5f, 1 + float(id), 0.5f};  // each has his own: two at once on one button are heard as one
        make(kButton, {object(kWall), at}, deed("he presses a button", at));
        const Told t{deed("a door moves", at), at, rep::EntityId(id)};
        make(kLever, {object(kWall), at}, t.deed);
        if (id == rep::kHost) registry->each(game::kProp, [&](rep::Entity& e) { registry->set_state(e.id, kTurns, bytes_of(t)); });
        else tell(game::kPropose, t, rep::Delivery::Ordered, rep::Audience::host());
    }
    const Vec3 desk = me + Vec3{0.4f, 1 + float(id), 0};
    if (happens(0.5) && rested(kCoin, 0)) make(kCoin, {0, desk}, deed("a coin goes into the machine", desk));
    if (happens(0.5) && rested(kTick, 0)) make(kTick, {object(kDesk), desk}, deed("he works a screen", desk));
    if (happens(1)) make(kTick, {0, at_hand}, deed("he looks through his menu", at_hand, For::TheMaker));
    if (happens(0.5)) make(kMenu, {my_hand, at_hand}, deed("a toast", at_hand, For::TheMaker));
    if (happens(0.4) && rested(kPain, my_hand)) make(kPain, {my_hand, me}, deed("what he feels himself", me, For::TheMaker));
    if (happens(0.6) && !asleep_ && session_time() - cried_ > 1) {
        cried_ = session_time();
        cries_ = deed("he cries", me, For::TheOthers);
        core.cry(body, 3, me, random_.chance(0.2));
    }
    if (happens(0.4) && rested(kHighFive, 0)) make(kHighFive, {0, at_hand}, deed("he claps his hand on the wall", at_hand));
    if (id == rep::kHost && happens(2)) {
        const rep::EntityId foe = some(all(game::kEnemy));
        if (rested(kReload, foe)) make(kReload, {object(kFoe, foe), live_at(foe)}, deed("an enemy reloads", live_at(foe)));
    }
    if (id == rep::kHost && happens(1)) {
        // A toy that lies there talks. Its script runs on every machine, and each does it at about the same time.
        const rep::EntityId toy = some(free_items());
        const auto fresh = [&](Machine& m) { return m.changed_.count(toy) && session_time() - m.changed_[toy] < 1; };
        bool quiet = toy != rep::kNoEntity && find(toy)->confirmed;
        party_.each([&](Machine& m) {
            quiet = quiet && !fresh(m) && m.find(toy) && m.find(toy)->owner == find(toy)->owner && !m.find(toy)->claiming && m.rested(kBolt, object(kThing, toy));
        });
        if (quiet) {
            const int d = deed("a toy talks", where_is(party_[find(toy)->owner], toy));
            party_.account.deeds[size_t(d)].on_its_way = true;
            party_.each([&](Machine& m) {
                if (m.playing()) m.make(kBolt, {object(kThing, toy), where_is(m, toy)}, d);
            });
        }
    }
}

/// Everybody keeps his finger on the trigger of an automatic gun: 14 shots a second.
void Machine::act_guns() {
    if (in_hand == rep::kNoEntity) {
        if (rested(kGrip, object(kMyRig))) take(some(free_items()));
        return;
    }
    if (session_time() - taken_at < 1) return;
    const Object gun = object(kThing, in_hand);
    const Vec3 at = hand();
    const auto part = [&](int event, const char* what) { make(event, {gun, at}, deed(what, at)); };
    switch ((frames_ + id) % 5) {
        case 0: {
            part(kHammer, "the hammer falls");
            const int d = deed("he shoots", at);
            make(kGunshot, {gun, at}, d);
            const Told t{d, at, 0};
            registry->send_event(rep::kNoEntity, game::kShot, bytes_of(t), rep::Audience::others(), rep::Delivery::Loose);
            break;
        }
        case 1:
            part(kBack, "the bolt goes back");
            part(kBolt, "the case comes out");
            break;
        case 3: part(kForward, "the bolt goes home"); break;
        default: break;
    }
    // Every machine lets the case fall by itself.
    if (frames_ % 5 == 0) {
        const Vec3 ground{at.x, 0, at.z};
        const int d = deed("a case falls", ground, For::TheMaker);
        if (core.clashes(object(kPiece), object(kWall), ground)) make(kClack, {0, ground, true}, d);
    }
}

void Machine::fall(rep::EntityId e, Vec3 ground, rep::EntityId target) {
    if (!find(e) || find(e)->owner != id || e == in_hand) return;
    live_[e] = ground;
    const rep::Entity* other = target != e && target != rep::kNoEntity ? find(target) : nullptr;
    const int d = deed(other ? "his thing meets another one" : "a thing falls to the ground", ground);
    party_.account.deeds[size_t(d)].on_its_way = true;  // in this world things do not fall, they are there
    clash(kClack, e, other ? object(kThing, target) : object(kWall), ground, d);
    if (!other) return;
    // The same is seen on the other machines a moment later: there one or both of the two are on rails.
    party_.each([&](Machine& m) {
        if (&m == this || !m.playing()) return;
        m.look_forward_to(0.12 + random_.between(0, 0.05), [&m, e, target, ground, d] {
            if (!m.find(e) || !m.find(target)) return;
            // Both scripts report it. Of what is queued for one pair of colliders the game plays one.
            if (m.clash(kClonk, target, object(kThing, e), ground, d) == 0) m.clash(kClack, e, object(kThing, target), ground, d);
        });
    });
}

void Machine::act_long() {
    const double much = party_.rules.busy * kFrame;
    const auto happens = [&](double per_second) { return random_.chance(per_second * much); };
    const auto some_time = [&] { return random_.chance(0.5) ? kForEver : random_.between(0.1, 2); };

    if (in_hand == rep::kNoEntity) {
        if (happens(1.5)) take(some(free_items()));
    } else if (horn != 0 && life(horn) == Life::Over) {
        horn = 0;
    } else if (horn == 0) {
        const double lasts = some_time();
        if (happens(1)) horn = make(kHorn, {object(kThing, in_hand), hand(), false, lasts}, deed("a horn", hand(), For::Everybody, lasts, true));
    } else if (happens(0.7)) {
        end(horn);
        horn = 0;
    }
    if (in_hand != rep::kNoEntity && happens(0.2)) let_go();
    else if (in_hand != rep::kNoEntity && happens(0.1)) consume();
    else if (in_hand != rep::kNoEntity && happens(0.1) && find(in_hand)->confirmed && !find(in_hand)->claiming) {
        // A friend takes it out of his hand.
        std::vector<int> others;
        party_.each([&](Machine& m) {
            if (&m != this && m.playing()) others.push_back(m.id);
        });
        if (!others.empty()) {
            const rep::EntityId e = in_hand;
            let_go_without_the_game();
            const u8 no = 0;
            registry->set_state(e, kHeldBy, bytes_of(no));
            registry->give({&e, 1}, rep::PeerId(others[size_t(random_.below(int(others.size())))]));
        }
    }
    if (id == rep::kHost && happens(0.6)) {
        const rep::EntityId foe = some(all(game::kEnemy));
        const double lasts = random_.between(0.3, 2);
        const Voice v = make(kVoice, {object(kFoe, foe), live_at(foe), false, lasts}, deed("an enemy speaks", live_at(foe), For::Everybody, lasts, true));
        if (random_.chance(0.3)) look_forward_to(random_.between(0, 1), [this, v] {
            if (voices_.count(v) && life(v) != Life::Over) end(v);
        });
    }
    if (happens(0.3)) {
        const Vec3 at = live_at(body);
        make(kSliding, {object(kDesk), at, false, 1}, deed("a shelf comes out", at, For::Everybody, 1, true));
    }
}

void Machine::let_go_without_the_game() {
    // The object is parked with everything that it was doing.
    horn = 0;
    live_.erase(in_hand);
    in_hand = rep::kNoEntity;
}

void Machine::frame(bool act_now) {
    const double now = party_.net.now + link->clock_offset;
    registry->receive(now);
    if (!entered_ && session_time() >= ready_at_) {
        ready_at_ = kForEver;
        registry->world_ready(registry->world());
    }
    if (!entered_ && registry->in_world() && ready_at_ == kForEver) enter();
    begun_now_ = 0;
    if (!asleep_) core.update(now);
    most_begun = std::max(most_begun, begun_now_);
    if (frames_ % 8 == 0) most_at_once = std::max(most_at_once, int(std::ranges::count_if(voices_, [&](const auto& v) { return !v.second.native && !v.second.stopped && session_time() < v.second.ends; })));

    for (size_t i = 0; i < later_.size();) {
        if (later_[i].at > session_time()) {
            i++;
            continue;
        }
        const auto what = std::move(later_[i].what);
        later_.erase(later_.begin() + std::ptrdiff_t(i));
        if (playing()) what();
    }
    if (playing()) {
        move(kFrame);
        if (act_now) {
            switch (party_.rules.play) {
                case Rules::Play::Everything: act(); break;
                case Rules::Play::LongOnes: act_long(); break;
                case Rules::Play::Guns: act_guns(); break;
            }
        }
        write_places();
    }
    if (!asleep_) core.late(now, registry->network_tick());
    registry->flush(now);
    if (++frames_ % 72 == 0) std::erase_if(voices_, [&](const auto& v) { return session_time() - v.second.ends > 40 || (v.second.stopped && frames_ % 7200 == 0); });
}

// ---- the account

Party::Result Party::settle(double from, double to) {
    Result r;
    std::map<std::string, std::array<int, 3>> kinds;  // deeds, missing, twice
    int shown = 0;
    for (const Deed& d : account.deeds) {
        if (d.goes_on || d.time < from || d.time > to) continue;
        r.deeds++;
        kinds[d.what][0]++;
        for (int m = 0; m < rep::kMaxPeers; m++) {
            if (!machines[size_t(m)] || machines[size_t(m)]->entered_at + 1 > d.time) continue;
            const int right = d.heard_by == For::Everybody ? 1 : d.heard_by == For::TheMaker ? m == d.maker : d.heard_by == For::TheOthers ? m != d.maker : 0;
            const int heard = d.heard[size_t(m)];
            r.heard += heard;
            if (heard < right) {
                r.missing++;
                kinds[d.what][1]++;
                if (testing::option("kinds")) std::printf("      %s (machine %d, at %.2f) was not heard on machine %d\n", d.what.c_str(), d.maker, d.time, m);
            }
            if (heard > right) {
                r.twice++;
                kinds[d.what][2]++;
                if (shown++ < 5) CHECK_MSG(false, "%s (machine %d, at %.2f) was heard %d times on machine %d", d.what.c_str(), d.maker, d.time, heard, m);
            }
        }
    }
    each([&](Machine& m) {
        const Counts& c = m.core.counts();
        if (std::string line; testing::option("kinds")) m.core.numbers(line), std::printf("      machine %d: %s\n", int(m.id), line.c_str());
        r.late += int(c.late);
        r.limited += int(c.too_many);
        r.repeated += int(c.twice);
        r.kilobytes += double(m.sent_bytes) / 1000;
        CHECK_EQ(c.unreadable, 0u);
        CHECK_EQ(c.unknown, 0u);
        CHECK_EQ(c.far, 0u);
        CHECK_EQ(m.registry->stats().resyncs, u64(0));
    });
    if (testing::option("kinds"))
        for (const auto& [what, n] : kinds) std::printf("      %-34s %5d deeds, %d missing, %d too often\n", what.c_str(), n[0], n[1], n[2]);
    return r;
}

void Party::compare_long_ones(const char* when) {
    each([&](Machine& listener) {
        if (!listener.playing()) return;
        std::multiset<int> right;
        each([&](Machine& maker) {
            if (&maker != &listener && maker.playing()) right.merge(maker.going_on());
        });
        const auto heard = listener.followed();
        const auto text = [&](const std::multiset<int>& s) {
            std::string all;
            for (int d : s) all += " " + std::to_string(d) + " (" + account.deeds[size_t(d)].what + " of " + std::to_string(account.deeds[size_t(d)].maker) + ")";
            return all.empty() ? std::string(" nothing") : all;
        };
        CHECK_MSG(heard == right, "%s, at %.1f: machine %d hears%s; it should be%s", when, net.now, int(listener.id), text(heard).c_str(), text(right).c_str());
    });
}

}  // namespace coop::sound
