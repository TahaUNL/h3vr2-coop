#include "model.hpp"

#include <bit>
#include <cstdarg>
#include <cstdio>

namespace enemies_test {

std::vector<rep::KindRules> kinds() {
    return {kEnemyRules, kDroneRules, {.kind = kItem, .name = "item", .anyone_creates = true, .claimable = true}};
}

namespace {

template <class... Args>
std::string text(const char* format, Args... args) { return testing::format(format, args...); }

/// Two wounds within a hand's breadth of each other can be taken for one another; that is all that is allowed.
bool same_paint(const Mark& a, const Mark& b) { return a.link == b.link && a.line == b.line && distance(a.at, b.at) < 0.022f && (a.radius > 0.25f) == (b.radius > 0.25f); }

// ---- ports over the made-up game

struct RealSosig final : RealEnemy {
    Sosig& s;
    explicit RealSosig(Sosig& sosig) : s(sosig) {}
    bool exists() override { return !s.destroyed; }
    Who who() override { return s.person ? Who::Person : s.nobody ? Who::Nobody : Who::Enemy; }
    bool comes_back() override { return s.comes_back; }
    EnemyInfo info() override {
        CHECK_MSG(!s.nobody, "somebody has asked what one is made of whom nobody can show");
        return s.info;
    }
    void read(Reading& r) override {
        REQUIRE(!s.destroyed);
        if (s.fail_reads > 0) {
            s.fail_reads--;
            throw std::runtime_error("the game has thrown");
        }
        r.team = s.team;
        for (size_t i = 0; i < s.clothes.size(); i++)
            if (s.clothes[i].worn) r.worn |= 1u << i;
        r.growths = s.growths;
        r.body = s.body;
        r.dazed = s.dazed, r.ground = s.ground;
        r.burst = s.burst, r.cut = s.cut;
        r.mood = s.mood;
        r.bleeding = s.bleed_rate;
    }
    void pose(puppet::Links& links) override {
        for (int i = 0; i < kLinks; i++)
            if (!(s.burst >> i & 1)) links[size_t(i)] = s.links[size_t(i)];
    }
    void belongings(std::vector<Belonging>& out) override {
        CHECK_MSG(!s.person, "what a person has in his hand is a player's");
        for (int h = 0; h < 2; h++)
            if (s.hand[h]) out.push_back({s.hand[h], h});
        for (const Sosig::Stored& stored : s.stored) out.push_back({stored.object, -1, stored.link, stored.at});
    }
    Thing piece(int i) override {
        Object* o = s.clothes[size_t(i)].object;
        return o->destroyed ? nullptr : o;
    }
    Thing take_off(int i, PeerId) override {
        Piece& p = s.clothes[size_t(i)];
        if (!p.worn || !p.may_steal) return nullptr;
        p.worn = false;
        return p.object;
    }
    bool hand_over(Thing item, PeerId) override {
        for (Object*& h : s.hand)
            if (h == item) {
                h = nullptr;
                return true;
            }
        return std::erase_if(s.stored, [&](const Sosig::Stored& stored) { return stored.object == item; }) > 0;
    }
    void break_growth(int point) override { s.growths &= ~(u64(1) << point); }
    bool gripped(int link, bool strong) override {
        if (s.burst >> link & 1) return false;
        if (strong && s.body == Body::InControl) s.body = Body::KnockedDown;
        s.gripped |= u8(1 << link), s.grips++;
        return true;
    }
    void pull(int link, const puppet::Hold& how, bool) override {
        CHECK_MSG(s.gripped >> link & 1, "nobody holds link %d", link);
        CHECK(coop::finite(how.hand) && coop::finite(how.at) && coop::finite(how.turn));
        s.pulls++;
        s.hands.push_back(how.hand);
        Pose& is = s.links[size_t(link)];
        if (!s.stuck && s.body != Body::InControl) is.q = how.turn, is.p = is.p + how.way(is);
    }
    void let_go(int link, float arm) override {
        CHECK(arm >= 0 && arm <= 4);
        s.thrown = arm;
        CHECK_MSG(s.gripped >> link & 1, "link %d was let go of twice", link);
        s.gripped &= u8(~(1 << link));
    }
    bool tear(int low, int high, PeerId) override {
        CHECK(low < high && (s.gripped >> low & 1) && (s.gripped >> high & 1));
        if (s.strain < 150 || (s.cut >> high & 1)) return false;
        s.cut |= u8(1 << high);
        return true;
    }
};

struct RealBot final : RealDrone {
    Bot& b;
    explicit RealBot(Bot& bot) : b(bot) {}
    bool exists() override { return !b.destroyed; }
    DroneInfo info() override { return b.info; }
    void read(DroneLife& l) override { l = b.life; }
    Pose pose() override { return b.pose; }
};

}  // namespace

void HostSide::list_enemies(std::vector<Thing>& out) {
    for (const auto& s : scene_.sosigs)
        if (!s->destroyed) out.push_back(s.get());
}
void HostSide::missing(std::vector<EnemyInfo>& out) {
    for (const Place& p : scene_.places)
        if (p.he && p.he->destroyed && !p.comes_back && !p.he->ground) out.push_back({p.like.profile, p.like.seed, {}, true});
}
void HostSide::list_drones(std::vector<Thing>& out) {
    for (const auto& b : scene_.bots)
        if (!b->destroyed) out.push_back(b.get());
}
std::unique_ptr<RealEnemy> HostSide::enemy(Thing t) {
    if (random_.chance(0.02)) return nullptr;
    return std::make_unique<RealSosig>(*const_cast<Sosig*>(static_cast<const Sosig*>(t)));
}
std::unique_ptr<RealDrone> HostSide::drone(Thing t) { return std::make_unique<RealBot>(*const_cast<Bot*>(static_cast<const Bot*>(t))); }

Thing HostSide::carry_out(const Order& order, Thing about) {
    orders++;
    if (order.what == Order::What::MakeEnemy) {
        Sosig& s = scene_.spawn_sosig();
        s.from_gun = true;
        s.nobody = false;
        return &s;
    }
    for (auto& s : scene_.sosigs)
        if (s.get() == about) scene_.destroy(*s);
    return nullptr;
}

bool HostSide::attempt(const char*, void (*step)(void*), void* context) {
    try {
        step(context);
        return true;
    } catch (const testing::Stop&) {
        throw;
    } catch (const std::exception&) {
        failures++;
        return false;
    }
}

// The items feature: every open thing has one entity.
void HostSide::need_entity(Object& o) {
    if (o.entity != kNoEntity || o.destroyed) return;
    const u8 info[2] = {u8(o.serial), u8(o.serial >> 8)};
    o.entity = registry->spawn(kItem, info);
}
void HostSide::held(Thing item, EntityId by, int hand) {
    Object& o = object(item);
    if (o.where != Object::OnEnemy) faults.push_back(text("item %d is held by an enemy after it had left him", o.serial));
    has_[&o] = {by, hand};
    need_entity(o);
}
void HostSide::carried(Thing item, EntityId by, int link, const Pose&) {
    Object& o = object(item);
    if (o.where != Object::OnEnemy) faults.push_back(text("item %d hangs on an enemy after it had left him", o.serial));
    has_[&o] = {by, 10 + link};
    need_entity(o);
}
void HostSide::let_go(Thing item) {
    if (fail_let_go) throw std::runtime_error("the items feature has thrown");
    Object& o = object(item);
    if (o.where == Object::WithPlayer) faults.push_back(text("item %d was let go although a player has it", o.serial));
    has_.erase(&o);
    o.where = Object::Free;
    coming_.push_back(&o);
}
void HostSide::give(Thing item, PeerId to, int hand) {
    Object& o = object(item);
    if (o.where != Object::OnEnemy) faults.push_back(text("item %d was given away twice", o.serial));
    has_.erase(&o);
    o.where = Object::WithPlayer;
    o.player = to;
    need_entity(o);
    const EntityId ids[] = {o.entity};
    const u8 args[] = {u8(hand)};
    registry->give(ids, to, args);
}
EntityId HostSide::entity_of(Thing item) { return object(item).entity; }

void HostSide::frame() {
    for (Object* o : coming_) need_entity(*o);
    coming_.clear();
    for (Object& o : scene_.objects)
        if (o.destroyed && o.entity != kNoEntity) {
            registry->despawn(o.entity);
            o.entity = kNoEntity;
            has_.erase(&o);
        }
}
void HostSide::compare(const std::string& story) {
    std::map<const Object*, Has> real;
    for (const auto& s : scene_.sosigs) {
        if (s->entity == kNoEntity) continue;
        if (!s->destroyed && !s->person) {
            for (int h = 0; h < 2; h++)
                if (s->hand[h]) real[s->hand[h]] = {s->entity, h};
            for (const Sosig::Stored& stored : s->stored) real[stored.object] = {s->entity, 10 + stored.link};
        }
        for (const Piece& p : s->clothes)
            if (p.worn) CHECK_MSG(p.object->entity == kNoEntity, "a piece that is worn is an item (%s)", story.c_str());
            else if (!p.object->destroyed)
                CHECK_MSG(p.object->entity != kNoEntity && p.object->where != Object::OnEnemy, "a piece that has come off is nobody's (%s)", story.c_str());
    }
    for (const auto& [object, has] : real) {
        const auto it = has_.find(const_cast<Object*>(object));
        CHECK_MSG(it != has_.end() && it->second.by == has.by && it->second.place == has.place, "item %d is not where it was said to be (%s)", object->serial,
                  story.c_str());
        CHECK_MSG(object->entity != kNoEntity, "item %d has no entity (%s)", object->serial, story.c_str());
    }
    CHECK_MSG(real.size() == has_.size(), "%zu things with enemies, %zu were said (%s)", real.size(), has_.size(), story.c_str());
}
void HostSide::new_world() {
    has_.clear();
    coming_.clear();
}

// ---- pictures

Shown::~Shown() {
    if (const auto it = machine->shown.find(id); it != machine->shown.end() && it->second == this) machine->shown.erase(it);
}
bool Shown::complete() {
    if (taken) throw std::runtime_error("the picture of an enemy has been destroyed");
    return machine->model->now >= ready_at;
}
void Shown::show() {
    machine->maybe_throw();
    CHECK_MSG(!visible && posed, "shown twice or before anybody knows where he is (%s)", machine->model->story().c_str());
    visible = true;
}
void Shown::pose(const puppet::Links& l, bool jumped) {
    machine->maybe_throw();
    jumps += jumped;
    CHECK(complete());
    for (const Pose& p : l) CHECK(finite(p));
    links = l;
    posed = true;
}
void Shown::take_off(int piece) {
    machine->maybe_throw();
    CHECK_MSG(worn >> piece & 1, "piece %d taken off twice (%s)", piece, machine->model->story().c_str());
    // It is on him, or lies there, or is in somebody's hand: never nowhere.
    const auto it = machine->model->by_entity.find(id);
    if (visible && it != machine->model->by_entity.end() && !it->second->destroyed) {
        const Object& o = *it->second->clothes[size_t(piece)].object;
        CHECK_MSG(o.entity == kNoEntity || !machine->registry->find(o.entity) || machine->item_shown(o.entity), "piece %d blinks (%s)", piece,
                  machine->model->story().c_str());
    }
    worn &= ~(1u << piece);
}
EnemyPicture::Shows Shown::shows() { return {worn, growing, burst_links, cut_joints, state}; }
void Shown::lose_growth(int point, bool) {
    CHECK(growing >> point & 1);
    growing &= ~(u64(1) << point);
}
void Shown::wipe() {
    paint_on.clear();
    wipes++;
}
void Shown::paint(const Mark& m, bool) {
    machine->maybe_throw();
    CHECK(posed);
    paint_on.push_back(m);
}
void Shown::bleed(const Wound& w) {
    wound = w;
    wound_at = machine->model->now;
    bleeds++;
}
void Shown::burst(int link, float, bool loud) {
    machine->maybe_throw();
    CHECK_MSG(++bursts[link] == 1, "link %d burst %d times (%s)", link, bursts[link], machine->model->story().c_str());
    // Its own wound must be there already: it is one of the marks.
    bool stump = false;
    for (const Mark& m : paint_on) stump |= m.link == link && m.radius > 0.25f;
    CHECK_MSG(stump || paint_on.size() > 100, "link %d burst before its wound was painted (%s)", link, machine->model->story().c_str());
    burst_links |= u8(1u << link);
    if (loud) loud_bursts++, machine->model->bursts_seen++;
}
void Shown::cut(int link, bool) {
    machine->maybe_throw();
    CHECK_MSG(link > 0 && !(cut_joints >> link & 1), "joint %d cut twice (%s)", link, machine->model->story().c_str());
    cut_joints |= u8(1u << link);
}
void Shown::body(Body b, bool loud) {
    machine->maybe_throw();
    CHECK_MSG(state != Body::Dead, "somebody dead has changed (%s)", machine->model->story().c_str());
    state = b;
    dead_loud |= b == Body::Dead && loud;
}
void Shown::mood(Mood m) { symbol = m; }

ShownBot::~ShownBot() {
    if (const auto it = machine->bots.find(id); it != machine->bots.end() && it->second == this) machine->bots.erase(it);
}
bool ShownBot::complete() { return machine->model->now >= ready_at; }
void ShownBot::destruct(const Pose& where) {
    const auto it = machine->model->bot_by_entity.find(id);
    REQUIRE(it != machine->model->bot_by_entity.end());
    machine->model->destructions++;
    CHECK_MSG(distance(where.p, it->second->pose.p) < 0.01f, "drone explodes %g m away", double(distance(where.p, it->second->pose.p)));
}

// ---- one client

void Machine::maybe_throw() {
    if (fail_next > 0) {
        fail_next--;
        throw std::runtime_error("the game has thrown");
    }
}
bool Machine::attempt(const char*, void (*step)(void*), void* context) {
    try {
        step(context);
        return true;
    } catch (const testing::Stop&) {
        throw;
    } catch (const std::exception&) {
        failures++;
        return false;
    }
}
void Machine::switch_puppets(bool on) {
    puppets = on;
    if (on) return;
    for (auto& [e, picture] : shown) {
        picture->taken = true;
        if (picture->info.person) static_cast<ShownCopy*>(picture)->ends(true);
    }
}
void Machine::session_over() {
    client.reset();
    people.session_over();
}
std::unique_ptr<EnemyPicture> Machine::picture(EntityId e, const EnemyInfo& info, u32 worn) {
    if (!puppets) return nullptr;
    if (info.person) return people.picture(e, info, worn);
    auto p = std::make_unique<Shown>();
    p->machine = this;
    p->id = e;
    p->info = info;
    p->worn = worn;
    // Its growths come from the seed, the same on every machine: here simply those of the real one at birth.
    const auto it = model->by_entity.find(e);
    if (it != model->by_entity.end()) p->growing = it->second->growths | (it->second->info.profile.ends_with("Heavy") ? u64(1) << 63 : 0);
    p->ready_at = can_build ? model->now + model->random.d(0, 0.15) : 1e9;
    shown[e] = p.get();
    return p;
}
std::unique_ptr<DronePicture> Machine::picture(EntityId e, const DroneInfo&) {
    auto p = std::make_unique<ShownBot>();
    p->machine = this;
    p->id = e;
    p->ready_at = can_build ? model->now + model->random.d(0, 0.1) : 1e9;
    bots[e] = p.get();
    return p;
}
void Machine::died(EntityId e, const EnemyInfo& info, PeerId killer, EnemyPicture* picture) {
    CHECK_MSG(++deaths[e] == 1, "machine %d hears of the death of %u %d times (%s)", id, e, deaths[e], model->story().c_str());
    without_body += picture == nullptr;
    const auto it = model->by_entity.find(e);
    REQUIRE(it != model->by_entity.end());
    CHECK_MSG(info == it->second->info, "machine %d does not know what %u was (%s)", id, e, model->story().c_str());
    CHECK(!picture || static_cast<Shown*>(picture)->id == e);
    if (killer != id) return;
    it->second->counted[id]++;
    CHECK_MSG(it->second->killer_serial == serial, "a kill of player %u was counted by player %u, who has his number now (%s)",
              it->second->killer_serial, serial, model->story().c_str());
}
void Machine::died(EntityId e, const DroneInfo& info, PeerId killer, DronePicture* picture) {
    CHECK_MSG(++deaths[e] == 1, "machine %d hears of the end of drone %u %d times", id, e, deaths[e]);
    without_body += picture == nullptr;
    const auto it = model->bot_by_entity.find(e);
    REQUIRE(it != model->bot_by_entity.end());
    CHECK_MSG(info == it->second->info, "machine %d does not know what drone %u was", id, e);
    if (killer != id) return;
    it->second->counted[id]++;
}
bool Machine::item_shown(EntityId e) {
    const auto it = items_since.find(e);
    return it == items_since.end() || model->now - it->second > 0.05;
}
bool Machine::in_hand(int h, EntityId& enemy, int& piece) {
    if (hand[h].enemy == kNoEntity) return false;
    enemy = hand[h].enemy, piece = hand[h].piece;
    return true;
}
void Machine::open_hand(int h) {
    hand[h] = {};
    body[h] = {};
    opened++;
}
bool Machine::body_in_hand(int h, EntityId& enemy, BodyPull& how) {
    // What is gone, or a link that has burst, is in nobody's hand any more.
    const auto it = shown.find(body[h].enemy);
    if (it == shown.end() || (it->second->burst_links >> body[h].link & 1)) body[h] = {};
    if (body[h].enemy == kNoEntity) return false;
    enemy = body[h].enemy;
    how.link = u8(body[h].link), how.strong = body[h].strong, how.arm = 0.5f, how.how = {{}, body[h].to.p, body[h].to.q};
    return true;
}
void Machine::world_opened() {
    client->world_opened();
    items_since.clear();
    world_known = model->now;
    scene_gone = false;
    scene_stands_at = model->now + model->random.d(0.2, 1.5);
    hand[0] = hand[1] = {};
    body[0] = body[1] = {};
}
void Machine::spawned(rep::Entity& e) {
    if (e.kind == kItem) {
        items_since[e.id] = model->now;
        return;
    }
    client->spawned(e);
}
void Machine::owner_changed(rep::Entity& e, PeerId, Bytes args) {
    if (e.kind != kItem || e.owner != id || args.size() != 1) return;
    // It takes the place of the handle in the hand that has asked.
    hand[args[0]] = {};
    got.push_back(e.id);
}
void Machine::frame() {
    if (silent) {
        for (Hand& h : hand) h.since += double(kDt);  // time stands still for him
        return;
    }
    registry->receive(model->now);
    if (world_known >= 0 && !scene_gone && model->now > (world_known + scene_stands_at) / 2) {
        people.scene_goes();
        client->scene_leaving();
        CHECK_MSG(shown.empty() && bots.empty(), "%zu pictures outlive their scene", shown.size());
        scene_gone = true;
    }
    if (world_known >= 0 && model->now > scene_stands_at) {
        registry->world_ready(registry->world());
        world_known = -1;
        people.scene_stands();
    }
    client->update(model->now);
    people.step(kDt);
    for (auto& [e, picture] : shown)
        if (picture->info.person) static_cast<ShownCopy*>(picture)->look();
    if (registry->network_tick() && registry->in_world()) client->tell_hands(model->now);
    for (const Hand& h : hand)
        CHECK_MSG(h.enemy == kNoEntity || model->now - h.since < 1.2, "a hand of machine %d waits %g s for an answer (%s)", id, model->now - h.since,
                  model->story().c_str());
    registry->flush(model->now);
}

// ---- all of them

Model::Model(const Plan& p) : plan(p), random(p.seed), air(p.seed * 7 + 1), scene(random), host_side(scene, random) {
    air.quality = plan.quality;
    air.clock = now;
    listener_.model = this;
    host_link = air.connect(rep::kHost);
    static const std::vector<rep::KindRules> table = kinds();
    host_registry = rep::Replicator::create(*host_link, listener_, table);
    host = std::make_unique<Host>(*host_registry, host_side);
    host_side.registry = host_registry.get();
    scene.hooks = host.get();
    scene.serial_of = [this](PeerId p) {
        const Machine* m = machine(p);
        return m ? m->serial : 0;
    };
    open_world();
    for (int i = 0; i < plan.clients; i++) join();
}
Model::~Model() {
    scene.hooks = nullptr;
    host.reset();
}

void Model::fault(const char* format, ...) {
    char buffer[512];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof buffer, format, args);
    va_end(args);
    CHECK_MSG(false, "%s (%s)", buffer, story().c_str());
}

void Model::HostListener::world_opened() { model->host->world_opened(); }
void Model::HostListener::event(rep::Entity* about, rep::EventKind kind, Bytes bytes, PeerId from, double time) {
    if (kind == kTestHit && about) {
        // What the combat feature does: the leaves are repeated on the real one, for this player.
        Reader r(bytes);
        Hit h;
        h.link = r.u8();
        h.integrity = r.f32(), h.mustard = r.f32(), h.bleeding = r.f32(), h.sever = r.f32();
        for (size_t n = r.count(64); n > 0; n--) h.marks.push_back(puppet::read_mark(r));
        REQUIRE(r.ok());
        if (const auto it = model->by_entity.find(about->id); it != model->by_entity.end()) model->scene.hit(*it->second, h, from);
        else if (const auto bot = model->bot_by_entity.find(about->id); bot != model->bot_by_entity.end()) model->scene.hit(*bot->second, h.mustard, from);
        return;
    }
    if (kind == kTestTake && about) {
        // What the items feature does: whoever has it lets go, then it is given.
        for (Object& o : model->scene.objects)
            if (o.entity == about->id && !o.destroyed && model->host->let_player_take(&o, from)) {
                model->host_side.give(&o, from, 0);
                model->pulled++;
            }
        return;
    }
    model->host->event(about, kind, bytes, from, time);
}
void Model::HostListener::peer_left(PeerId p) {
    model->host->peer_left(p);
    model->scene.forget_player(p);
    model->killer_has_left(p);
}
float Model::HostListener::priority(const rep::Entity& e, PeerId receiver) { return model->host->priority(e, receiver); }

Machine* Model::machine(PeerId p) {
    for (auto& m : machines)
        if (m->id == p) return m.get();
    return nullptr;
}

void Model::open_world() {
    // The registry of the old world is closed: a kill that is not in it by now (the game had thrown when it was looked
    // at) is lost.
    for (auto& s : scene.sosigs) {
        Life life;
        const rep::Entity* e = s->entity == kNoEntity ? nullptr : host_registry->find(s->entity);
        if (s->killed && e && unpack(e->state(enemy_state::kLife), life) && !life.dead()) s->killer_left = true;
    }
    for (auto& s : scene.sosigs) old_sosigs.push_back(std::move(s));
    for (auto& b : scene.bots) old_bots.push_back(std::move(b));
    scene.sosigs.clear();
    scene.bots.clear();
    for (Object& o : scene.objects) o.destroyed = true, o.entity = kNoEntity;
    host_side.new_world();
    host_side.hub = plan.hub;
    const u8 where[] = {1};
    const rep::WorldId world = host_registry->open_world(where);
    for (int i = 0; i < plan.sosigs; i++) scene.spawn_sosig();
    for (int i = 0; i < plan.bots; i++) scene.spawn_bot();
    otherwise_.clear();
    scene.open_shops(plan.people, plan.come_back, plan.merchants);
    host_registry->world_ready(world);
    worlds++;
}

void Model::join() {
    for (PeerId p = 1; p < rep::kMaxPeers; p++) {
        if (machine(p)) continue;
        std::erase_if(otherwise_, [p](const auto& one) { return one.first.first == p; });  // of somebody else with this number
        auto m = std::make_unique<Machine>();
        m->id = p;
        m->serial = ++players;
        m->model = this;
        m->link = air.connect(p);
        static const std::vector<rep::KindRules> table = kinds();
        m->registry = rep::Replicator::create(*m->link, *m, table);
        m->client = std::make_unique<Client>(*m->registry, *m);
        m->people.hub = plan.hub;
        m->eyes.p = {random.f(-30, 30), 1.6f, random.f(-30, 30)};
        machines.push_back(std::move(m));
        joins++;
        return;
    }
}
void Model::leave(Machine& m) {
    air.disconnect(m.id);
    killer_has_left(m.id);
    std::erase_if(machines, [&](const auto& x) { return x.get() == &m; });
}

void Model::killer_has_left(PeerId p) {
    // The kills that he had not heard of are lost with him.
    for (const auto* list : {&scene.sosigs, &old_sosigs})
        for (auto& s : *list)
            if (s->killer == p) s->killer_left = true;
    for (const auto* list : {&scene.bots, &old_bots})
        for (auto& b : *list)
            if (b->killer == p) b->killer_left = true;
}

void Model::bind_entities() {
    for (auto& s : scene.sosigs) {
        const EntityId e = host->entity_of(s.get());
        if (e == kNoEntity || s->entity != kNoEntity) continue;
        by_entity[s->entity = e] = s.get();
        // What was painted before the mod knew him is not known to it, except for the stumps.
        std::erase_if(s->painted, [&](const Mark& m) { return m.radius < 0.25f || length(m.at) > 0; });
    }
    for (auto& b : scene.bots) {
        const EntityId e = host->entity_of(b.get());
        if (e != kNoEntity && b->entity == kNoEntity) bot_by_entity[b->entity = e] = b.get();
    }
}

void Model::frame() {
    now += double(kDt);
    air.clock = scene.now = now;
    host_registry->receive(now);
    scene.step(kDt);
    for (PeerId p = 1; p < rep::kMaxPeers; p++) {
        Machine* m = machine(p);
        host_side.eyes_of[p] = m && host_registry->phase(p) == rep::PeerPhase::InWorld ? &m->eyes : nullptr;
    }
    if (host_registry->in_world()) host->physics_step();
    host->late(now);
    host_side.frame();
    bind_entities();
    host_registry->flush(now);
    for (auto& m : machines) m->frame();
    watch_people();
    if (!host_side.faults.empty()) {
        fault("%s", host_side.faults.front().c_str());
        host_side.faults.clear();
    }
}

void Model::hit_from(PeerId p) {
    Hit h;
    h.link = int(random.below(kLinks));
    h.integrity = random.chance(0.3) ? random.f(30, 120) : random.f(0, 25);
    h.mustard = random.f(0, 30);
    h.bleeding = random.chance(0.4) ? random.f(1, 20) : 0;
    h.sever = random.chance(0.15) ? random.f(0.3f, 1.2f) : 0;
    for (u32 n = random.chance(0.1) ? 12 : 1 + random.below(2); n > 0; n--) h.marks.push_back(random_mark(random, h.link));

    if (p == rep::kHost || p == kNoPeer) {
        if (!scene.sosigs.empty()) scene.hit(*scene.sosigs[random.below(u32(scene.sosigs.size()))], h, p);
        if (!scene.bots.empty() && random.chance(0.3)) scene.hit(*scene.bots[random.below(u32(scene.bots.size()))], random.f(5, 60), p);
        return;
    }
    // A client hits what he sees: the paint is on it at once, the rest is the host's business.
    Machine* m = machine(p);
    if (!m || m->silent || !m->registry->in_world()) return;
    std::vector<EntityId> targets;
    for (auto& [id, picture] : m->shown)
        if (picture->visible) targets.push_back(id);
    const bool bot = !m->bots.empty() && random.chance(0.2);
    if (bot) {
        targets.clear();
        for (auto& [id, picture] : m->bots) targets.push_back(id);
    }
    if (targets.empty()) return;
    const EntityId target = targets[random.below(u32(targets.size()))];
    if (!bot) {
        Shown& s = *m->shown[target];
        if (s.burst_links >> h.link & 1) return;  // nothing there to hit
        for (const Mark& mark : h.marks) s.paint_on.push_back(as_sent(mark));
        m->client->painted_here(target, h.marks, now);
    }
    std::vector<u8> buffer;
    Writer w(buffer);
    w.u8(u8(h.link));
    w.f32(h.integrity), w.f32(h.mustard), w.f32(h.bleeding), w.f32(h.sever);
    w.varint(h.marks.size());
    for (const Mark& mark : h.marks) puppet::write_mark(w, mark);
    m->registry->send_event(target, kTestHit, w.bytes(), rep::Audience::host(), rep::Delivery::Ordered);
}

void Model::act() {
    const double per_frame = plan.hits_per_second / kSecond;
    if (random.chance(per_frame)) {
        const PeerId by[] = {rep::kHost, 1, 2, 3, kNoPeer};
        hit_from(by[random.below(5)]);
        if (random.chance(0.2)) hit_from(by[random.below(5)]);  // two in the same frame
    }
    if (random.chance(0.01) && int(scene.sosigs.size()) < plan.sosigs * 3) scene.spawn_sosig();
    if (random.chance(0.005) && int(scene.bots.size()) < plan.bots * 3) scene.spawn_bot();
    if (random.chance(0.004) && !scene.sosigs.empty()) {  // grinder, pit
        Sosig& s = *scene.sosigs[random.below(u32(scene.sosigs.size()))];
        if (!s.destroyed) s.ground = s.person && !plan.hub && random.chance(0.5), scene.destroy(s);
    }
    if (random.chance(0.01) && !scene.places.empty()) {
        Sosig& s = *scene.places[random.below(u32(scene.places.size()))].he;
        if (!s.destroyed && s.body == Body::InControl) s.dazed = true, s.clear_at = now + random.d(0.1, 2);
    }
    if (random.chance(0.02) && !scene.sosigs.empty()) {
        Sosig& s = *scene.sosigs[random.below(u32(scene.sosigs.size()))];
        if (!s.destroyed && s.growths) s.growths &= s.growths - 1;
    }
    for (auto& s : scene.sosigs) {  // hands: drop, swap, take out of a pocket
        if (s->destroyed || s->body == Body::Dead || !random.chance(0.002)) continue;
        if (random.chance(0.3)) scene.drop(*s, int(random.below(2)));
        else if (random.chance(0.5)) std::swap(s->hand[0], s->hand[1]);
        else if (!s->stored.empty() && !s->hand[1]) s->hand[1] = s->stored.back().object, s->stored.pop_back();
    }
    for (auto& m : machines) {
        if (m->silent || !m->registry->in_world()) continue;
        if (random.chance(0.01)) m->eyes.p = m->eyes.p + Vec3{random.f(-3, 3), 0, random.f(-3, 3)};
        const int h = int(random.below(2));
        if (random.chance(0.02) && m->hand[h].enemy == kNoEntity && !m->shown.empty()) {
            auto it = m->shown.begin();
            std::advance(it, random.below(u32(m->shown.size())));
            Shown& s = *it->second;
            if (s.visible && s.worn) {
                int piece = int(random.below(32));
                while (!(s.worn >> piece & 1)) piece = (piece + 1) % 32;
                m->eyes.p = middle({s.links}) + Vec3{0.5f, 0.3f, 0};
                m->hand[h] = {s.id, piece, now};
                thefts++;
                // Often a friend wants the same thing in the same moment.
                if (random.chance(0.5))
                    for (auto& other : machines) {
                        const auto same = other->shown.find(s.id);
                        if (other == m || other->silent || same == other->shown.end() || !same->second->visible) continue;
                        if (other->hand[h].enemy == kNoEntity && (same->second->worn >> piece & 1)) {
                            other->eyes.p = m->eyes.p;
                            other->hand[h] = {s.id, piece, now};
                        }
                    }
            }
        }
        if (random.chance(0.02)) {  // he takes somebody by the body, drags him about, lets go
            Machine::OnBody& mine = m->body[h];
            if (mine.enemy != kNoEntity) mine = {};
            else if (!m->shown.empty()) {
                auto it = m->shown.begin();
                std::advance(it, random.below(u32(m->shown.size())));
                const int link = int(random.below(kLinks));
                if (it->second->visible && !(it->second->burst_links >> link & 1)) {
                    mine = {it->first, link, it->second->links[size_t(link)], random.chance(0.3)};
                    m->eyes.p = mine.to.p + Vec3{0.5f, 0.3f, 0};
                    bodies++;
                }
            }
        }
        for (Machine::OnBody& mine : m->body)
            if (mine.enemy != kNoEntity) mine.to.p = mine.to.p + Vec3{random.f(-0.02f, 0.02f), random.f(-0.02f, 0.02f), random.f(-0.02f, 0.02f)};
        if (random.chance(0.01) && !m->items_since.empty()) {
            auto it = m->items_since.begin();
            std::advance(it, random.below(u32(m->items_since.size())));
            if (m->registry->find(it->first))
                m->registry->send_event(it->first, kTestTake, {}, rep::Audience::host(), rep::Delivery::Ordered);
        }
        if (random.chance(0.02) && !m->shown.empty()) {  // my bullet hits what grows on somebody
            auto it = m->shown.begin();
            std::advance(it, random.below(u32(m->shown.size())));
            Shown& s = *it->second;
            if (s.visible && s.growing) {
                const int point = std::countr_zero(s.growing);
                s.growing &= s.growing - 1;
                m->client->growth_broken(s.id, point);
            }
        }
        if (random.chance(0.002)) {
            Order order;
            order.what = Order::What(random.below(2));
            order.profile = "extref://footlong.base/SosigProfile/SProfile_SoSecGuard_T1";
            std::vector<u8> buffer;
            const EntityId about = order.what == Order::What::Remove && !m->shown.empty() ? m->shown.begin()->first : kNoEntity;
            if (order.what != Order::What::Remove || about != kNoEntity)
                m->registry->send_event(about, kOrder, pack(buffer, order), rep::Audience::host(), rep::Delivery::Ordered);
        }
        if (random.chance(0.001)) m->client->resynced();  // looking again at everything changes nothing
        if (plan.break_things && random.chance(0.005)) m->fail_next = 1 + int(random.below(2));
    }
    if (plan.break_things && random.chance(0.01) && !scene.sosigs.empty()) scene.sosigs[random.below(u32(scene.sosigs.size()))]->fail_reads = 1;
    if (plan.come_and_go) {
        if (random.chance(0.0015)) join();
        if (random.chance(0.001) && machines.size() > 1) leave(*machines[random.below(u32(machines.size()))]);
        for (auto& m : machines)
            if (m->silent ? random.chance(0.01) : random.chance(0.0005)) {
                m->silent = !m->silent;
                air.silence(m->id, m->silent);
            }
    }
    if (plan.worlds && random.chance(0.0006)) open_world();
}

void Model::run(double seconds, bool acting) {
    for (int i = 0; i < int(seconds * kSecond); i++) {
        if (acting) act();
        frame();
    }
}

void Model::settle_and_compare() {
    for (auto& m : machines) {
        if (m->silent) air.silence(m->id, m->silent = false);
        m->hand[0] = m->hand[1] = {};
        m->body[0] = m->body[1] = {};
        m->fail_next = 0;
    }
    for (auto& s : scene.sosigs) {
        if (s->body != Body::Dead) s->mustard += 1000;  // nobody dies now
        s->fail_reads = 0;
    }
    scene.frozen = true;
    run(plan.break_things ? 20 : 6, false);
    for (auto& m : machines) compare(*m);
    for (auto& s : scene.sosigs) CHECK_MSG(s->destroyed || s->gripped == 0, "nobody holds him any more, but he hangs in the air (%s)", story().c_str());
    host_side.compare(story());
    check_counts();
    for (auto& s : scene.sosigs)
        if (s->mustard > 900) s->mustard -= 1000;
    scene.frozen = false;
}

void Model::compare(Machine& m) {
    REQUIRE_MSG(m.registry->in_world(), "machine %d has not come into the world (%s)", m.id, story().c_str());
    CHECK_EQ(m.registry->stats().resyncs, u64(0));
    size_t living = 0;
    for (auto& p : scene.sosigs) {
        const Sosig& s = *p;
        if (s.destroyed || s.nobody || (plan.hub && !s.person)) continue;
        // The place has a new one already: whoever has come later has nobody of his own for the dead one, and sees him like an enemy.
        const bool older = s.person && std::ranges::any_of(scene.places, [&](const Place& x) { return x.like.seed == s.info.seed && x.he != &s; });
        if (s.person && !m.people.place_of(s)) {
            CHECK_MSG(!m.shown.contains(s.entity), "machine %d shows somebody whom he has not found (%s)", m.id, story().c_str());
            continue;
        }
        living++;
        const auto it = m.shown.find(s.entity);
        if (it == m.shown.end() || !it->second->visible) {
            fault("machine %d does not show sosig %d", m.id, s.serial);
            continue;
        }
        const Shown& picture = *it->second;
        const bool own = picture.info.person;
        CHECK(picture.info.profile == s.info.profile && picture.info.seed == s.info.seed && picture.info.clothes == s.info.clothes);
        CHECK_MSG(own == s.person || (older && s.body == Body::Dead), "machine %d: person %d is shown like an enemy (%s)", m.id, s.serial, story().c_str());
        if (own && static_cast<const ShownCopy&>(picture).over) {
            CHECK_MSG(s.burst == kAllLinks, "machine %d: nothing is left of person %d, but at the host's there is (%s)", m.id, s.serial, story().c_str());
            living--;
            continue;
        }
        if (own) compare_person(m, s, picture);
        for (int k = 0; k < kLinks; k++) {
            if ((s.burst >> k & 1) || (s.person && s.body == Body::InControl && !s.dazed)) continue;
            const float off = distance(picture.links[size_t(k)].p, s.links[size_t(k)].p) * 1000;
            const float turned = angle_between(picture.links[size_t(k)].q, s.links[size_t(k)].q) * kRadToDeg;
            if (off > 5 || turned > 1) fault("machine %d: link %d of sosig %d is %.1f mm and %.2f degrees away", m.id, k, s.serial, double(off), double(turned));
        }
        u32 worn = 0;
        for (size_t i = 0; i < s.clothes.size(); i++)
            if (s.clothes[i].worn) worn |= 1u << i;
        if (picture.worn != worn) fault("machine %d: sosig %d wears %x, not %x", m.id, s.serial, picture.worn, worn);
        if (picture.growing != s.growths) fault("machine %d: growths of sosig %d", m.id, s.serial);
        if (picture.burst_links != s.burst) fault("machine %d: burst links of sosig %d: %x, not %x", m.id, s.serial, picture.burst_links, s.burst);
        if ((picture.cut_joints | picture.burst_links) != (s.cut | s.burst)) fault("machine %d: joints of sosig %d: %x, not %x", m.id, s.serial, picture.cut_joints, s.cut);
        if (picture.state != s.body) fault("machine %d: body of sosig %d: %d, not %d", m.id, s.serial, int(picture.state), int(s.body));
        if (picture.symbol != s.mood) fault("machine %d: mood of sosig %d", m.id, s.serial);
        const float theirs = picture.wound_at < 0 ? 0 : bled(picture.wound.rate, now - picture.wound_at), ours = s.bleed_rate > 0.1f ? s.bleed_rate : 0;
        if (std::fabs(theirs - ours) > std::max(1.5f, ours * 0.35f)) fault("machine %d: sosig %d bleeds %g, not %g", m.id, s.serial, double(theirs), double(ours));
        if (s.painted.size() < 100) {
            std::vector<Mark> left;
            for (const Mark& mark : s.painted) left.push_back(as_sent(mark));
            size_t strange = 0;
            for (const Mark& mark : picture.paint_on) {
                const auto same = std::ranges::find_if(left, [&](const Mark& x) { return same_paint(x, mark); });
                if (same == left.end()) strange++;
                else left.erase(same);
            }
            if (strange || !left.empty())
                fault("machine %d: sosig %d has %zu wounds too many and %zu too few of %zu", m.id, s.serial, strange, left.size(), s.painted.size());
        }
    }
    for (const auto& [e, picture] : m.shown) living += picture->info.person && static_cast<ShownCopy*>(picture)->over;
    if (m.shown.size() != living) fault("machine %d shows %zu sosigs, there are %zu", m.id, m.shown.size(), living);
    size_t flying = 0;
    if (plan.hub) {
        CHECK_MSG(m.bots.empty(), "%zu drones of the hub are told (%s)", m.bots.size(), story().c_str());
        return;
    }
    for (auto& p : scene.bots) {
        const Bot& b = *p;
        if (b.destroyed) continue;
        flying++;
        const auto it = m.bots.find(b.entity);
        if (it == m.bots.end() || !it->second->visible) {
            fault("machine %d does not show drone %d", m.id, b.serial);
            continue;
        }
        const float off = distance(it->second->at.p, b.pose.p) * 1000;
        if (off > 5 || angle_between(it->second->at.q, b.pose.q) > 0.018f) fault("machine %d: drone %d is %.1f mm away", m.id, b.serial, double(off));
        if (it->second->life != b.life) fault("machine %d: state of drone %d", m.id, b.serial);
    }
    if (m.bots.size() != flying) fault("machine %d shows %zu drones, there are %zu", m.id, m.bots.size(), flying);
}

void Model::compare_person(Machine& m, const Sosig& s, const Shown& picture) {
    const Copy* copy = static_cast<const ShownCopy&>(picture).copy;
    REQUIRE(copy != nullptr);
    const bool led = s.body != Body::InControl || s.dazed;
    if (copy->rails != led) fault("machine %d: person %d is %s, and the host's %s", m.id, s.serial, copy->rails ? "led" : "on his own feet", led ? "lies" : "stands");
    const Vec3 at = s.links[puppet::kTorso].p;
    if (!led && distance(at, standing_at(s.home)[puppet::kTorso].p) < 0.01f && distance(at, picture.links[puppet::kTorso].p) > 0.01f)
        fault("machine %d: person %d is not at home", m.id, s.serial);
}

void Model::watch_people() {
    const auto after_all = [&] {
        for (auto& s : scene.sosigs) s->led_before = s->body != Body::InControl || s->dazed;
    };
    for (auto& m : machines) {
        for (auto& [e, picture] : m->shown) {
            if (!picture->info.person) continue;
            const auto& he = static_cast<const ShownCopy&>(*picture);
            const auto real = by_entity.find(e);
            double& since = otherwise_.try_emplace({m->id, e}, now).first->second;
            const bool hidden = m->silent || !m->registry->in_world() || he.over || real == by_entity.end() || real->second->destroyed || !he.copy || plan.break_things;
            const bool led = !hidden && (real->second->body != Body::InControl || real->second->dazed);
            if (hidden || he.copy->rails == led || real->second->led_before != led) since = now;
            // A word can be lost several times.
            if (now - since > 0.5 + 2 * (plan.quality.delay + plan.quality.jitter) + (plan.quality.loss > 0.03 ? 2 : 0))
                fault("machine %d: person %d is %s for half a second, and the host's is not", m->id, real->second->serial, led ? "on his own feet" : "led"), since = now;
        }
        for (const auto& p : m->people.places)
            if (p->he && p->he->exists && p->he->body == Body::Dead && !p->he->lent && p->he->touched && plan.hub)
                fault("machine %d: a dead one stands in his store, and is nobody's picture", m->id), p->he->touched = false;
    }
    after_all();
}

void Model::check_counts() {
    const auto check = [&](const auto& x, const char* what) {
        if (!x.killed || x.entity == kNoEntity) return;
        int all = 0;
        for (int n : x.counted) all += n;
        kills++;
        if (x.killer >= rep::kMaxPeers) {
            if (all) fault("%s %d was killed by nobody and counted %d times", what, x.serial, all);
            return;
        }
        player_kills++;
        if (x.killer_left ? all > 1 : all != 1 || x.counted[x.killer] != 1)
            fault("%s %d was killed by %d and counted %d times", what, x.serial, x.killer, all);
    };
    for (const auto& s : scene.sosigs) check(*s, "sosig");
    for (const auto& s : old_sosigs) check(*s, "sosig");
    for (const auto& b : scene.bots) check(*b, "drone");
    for (const auto& b : old_bots) check(*b, "drone");
    old_sosigs.clear();
    old_bots.clear();
}

}  // namespace enemies_test
