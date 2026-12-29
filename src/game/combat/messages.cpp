#include "game/combat/messages.hpp"

#include <cmath>
#include <cstring>

#include "base/mutation.hpp"

namespace coop::combat {

// ---- numbers of a contact, computed like the game does (ProjectileEvent)

float energy(const Contact& c) { return c.mass * 0.5f * length_sq(c.velocity); }
float energy_given(const Contact& c) { return energy(c) - c.mass_after * 0.5f * length_sq(c.after); }
float momentum_given(const Contact& c) { return c.mass_after_shell * length(c.after_shell) - c.mass_after * length(c.after); }
Vec3 push_given(const Contact& c) {
    if (!(c.mass > 0)) return {};
    const Vec3 push = (c.velocity - c.after) * c.mass * (length_sq(c.after) > 0.01f ? 0.25f : 1.0f);
    return std::isfinite(length_sq(push)) ? push : Vec3{};
}

bool PlayerHit::empty() const {
    for (const Strain& s : strain)
        if (s.integrity != 0 || s.severed != 0) return false;
    return bullets.empty() && blows.empty() && marks.empty();
}

void PlayerHit::clear() { *this = {}; }

namespace {

// ---- pieces

/// Not only equal: the same bits, so that a zero keeps its sign.
template <class T>
bool same(const T& a, const T& b) {
    return std::memcmp(&a, &b, sizeof(T)) == 0;
}

void write(Writer& w, Vec3 v) {
    for (float c : {v.x, v.y, v.z}) w.f32(COOP_MUT("damage_is_rounded") ? from_half(to_half(c)) : c);
}

float number(Reader& r) {
    const float v = r.f32();
    if (!std::isfinite(v) && !COOP_MUT("takes_any_number")) r.fail();
    return r.ok() ? v : 0;
}

Vec3 vector(Reader& r) {
    const float x = number(r), y = number(r), z = number(r);
    return {x, y, z};
}

/// A push is no damage: a two thousandth of it more or less is nothing.
void write_rough(Writer& w, Vec3 v) {
    for (float c : {v.x, v.y, v.z}) w.f16(c);
}
Vec3 rough_vector(Reader& r) {
    Vec3 v;
    for (float* c : {&v.x, &v.y, &v.z})
        if (!std::isfinite(*c = r.f16())) r.fail(), *c = 0;
    return v;
}

void write(Writer& w, const Pose& p) {
    write(w, p.p);
    w.quat48(p.q);
}

Pose pose(Reader& r) {
    const Vec3 p = vector(r);
    return {p, r.quat48()};
}

/// Mostly a projectile loses nothing to a shell and stays inside, or loses no mass: then these are not sent.
void write(Writer& w, const Contact& c) {
    const bool no_shell = same(c.after_shell, c.velocity), stopped = same(c.after, Vec3{});
    const bool shell_took_nothing = same(c.mass_after_shell, c.mass), took_nothing = same(c.mass_after, c.mass_after_shell);
    w.bits(u64(c.type), 3);
    w.bools(no_shell, stopped, shell_took_nothing, took_nothing);
    w.u8(c.depth);
    write(w, c.velocity);
    if (!no_shell) write(w, c.after_shell);
    if (!stopped) write(w, c.after);
    w.f32(c.mass);
    if (!shell_took_nothing) w.f32(c.mass_after_shell);
    if (!took_nothing) w.f32(c.mass_after);
    write(w, c.at);
    write(w, c.normal);
}

Contact contact(Reader& r) {
    Contact c;
    const u64 type = r.bits(3);
    if (type > u64(Contact::Type::Exit)) r.fail();
    c.type = Contact::Type(type);
    bool no_shell = false, stopped = false, shell_took_nothing = false, took_nothing = false;
    r.bools(no_shell, stopped, shell_took_nothing, took_nothing);
    c.depth = r.u8();
    c.velocity = vector(r);
    c.after_shell = no_shell ? c.velocity : vector(r);
    c.after = stopped ? Vec3{} : vector(r);
    c.mass = number(r);
    c.mass_after_shell = shell_took_nothing ? c.mass : number(r);
    c.mass_after = took_nothing ? c.mass_after_shell : number(r);
    c.at = vector(r);
    c.normal = vector(r);
    return c;
}

void write(Writer& w, const std::vector<Contact>& contacts, size_t most) {
    const size_t n = std::min(contacts.size(), most);
    w.varint(n);
    for (size_t i = 0; i < n; i++) write(w, contacts[i]);
}

void read(Reader& r, std::vector<Contact>& contacts) {
    const size_t n = r.count(kMostContacts);
    contacts.clear();
    for (size_t i = 0; i < n && r.ok(); i++) contacts.push_back(contact(r));
}

void write(Writer& w, const std::vector<puppet::Mark>& marks) {
    const size_t n = std::min(marks.size(), kMostMarks);
    w.varint(n);
    for (size_t i = 0; i < n; i++) puppet::write_mark(w, marks[i]);
}

void read(Reader& r, std::vector<puppet::Mark>& marks) {
    const size_t n = r.count(kMostMarks);
    marks.clear();
    for (size_t i = 0; i < n && r.ok(); i++) marks.push_back(puppet::read_mark(r));
}

/// The calls of one stroke have the same place: it goes over once.
void write(Writer& w, const puppet::Hit& h, const puppet::Hit* before) {
    const bool same_stroke = before && before->stroke == h.stroke;
    const bool same_place = before && same(before->at, h.at) && same(before->normal, h.normal) && same(before->direction, h.direction);
    w.bits(u64(h.blow), 3);
    w.bits(u64(h.leaf), 3);
    w.bits(u64(h.link), 2);
    w.bools(same_stroke, same_place);
    if (h.leaf == puppet::Leaf::TookDamage) w.bools(h.penetrated, h.exit_wound);
    w.f32(h.amount);
    if (!same_place) {
        write(w, h.at);
        write(w, h.normal);
        write(w, h.direction);
    }
    if (h.leaf == puppet::Leaf::TookDamage)
        for (float v : {h.integrity, h.stagger, h.mustard, h.bleeding, h.trauma, h.impact}) w.f32(v);
}

puppet::Hit call(Reader& r, const puppet::Hit* before) {
    puppet::Hit h;
    const u64 blow = r.bits(3), leaf = r.bits(3);
    if (blow > u64(puppet::Blow::BladeOut) || leaf >= u64(puppet::Leaf::Paint)) r.fail();
    h.blow = puppet::Blow(blow);
    h.leaf = puppet::Leaf(leaf);
    h.link = int(r.bits(2));
    bool same_stroke = false, same_place = false;
    r.bools(same_stroke, same_place);
    if (!before && (same_stroke || same_place)) r.fail();
    if (before) h.stroke = before->stroke + (same_stroke ? 0 : 1);
    if (h.leaf == puppet::Leaf::TookDamage) r.bools(h.penetrated, h.exit_wound);
    h.amount = number(r);
    if (same_place && before) {
        h.at = before->at;
        h.normal = before->normal;
        h.direction = before->direction;
    } else {
        h.at = vector(r);
        h.normal = vector(r);
        h.direction = vector(r);
    }
    if (h.leaf == puppet::Leaf::TookDamage)
        for (float* v : {&h.integrity, &h.stagger, &h.mustard, &h.bleeding, &h.trauma, &h.impact}) *v = number(r);
    return h;
}

// ---- messages

void read(Reader& r, Shot& s) {
    s.number = r.u32();
    r.bools(s.loud, s.subsonic, s.suppressed, s.launched);
    s.enemy = rep::EntityId(r.varint());
    s.gun = r.u16();
    s.ammo = r.u16();
    s.device = r.u16();
    s.barrel = r.u8();
    s.smoke = r.f16();
    s.flash = r.f16();
    if (!std::isfinite(s.smoke) || !std::isfinite(s.flash)) r.fail();
    s.muzzle = vector(r);
    if (s.launched) {
        s.launch = r.u32();
        s.grips = r.u8();
        r.bools(s.flight.held);
        s.flight.pose = pose(r);
        s.flight.velocity = vector(r);
        s.flight.spin = vector(r);
        return;
    }
    if (s.enemy != rep::kNoEntity && (s.target = r.u8()) != rep::kNoPeer) {
        if (s.target >= rep::kMaxPeers) r.fail();
        s.aimed = vector(r);
    }
    s.count = int(r.count(0xFFFF));
    const int sent = s.cone() ? 1 : s.count;
    for (int i = 0; i < sent && r.ok(); i++) s.velocity[size_t(i)] = vector(r);
    if (s.cone()) {
        s.spread = number(r);
        s.seed = r.u32();
    }
}

void read(Reader& r, PlayerHit& h) {
    h.number = r.u32();
    h.attacker = r.u8();
    h.victim = r.u8();
    size_t room = kMostContacts;
    const size_t groups = r.count(size_t(kParts));
    for (size_t i = 0; i < groups && r.ok(); i++) {
        PlayerHit::Bullets& b = h.bullets.emplace_back();
        b.part = r.enumeration(Part::RightHand);
        b.ammo = r.u16();
        b.gun = r.u16();
        b.speed = number(r);
        read(r, b.contacts);
        if (b.contacts.empty() || b.contacts.size() > room) r.fail();
        else room -= b.contacts.size();
    }
    const size_t blows = r.count(16);
    for (size_t i = 0; i < blows && r.ok(); i++) {
        PlayerHit::Blow& b = h.blows.emplace_back();
        b.part = r.enumeration(Part::RightHand);
        b.weapon = r.u16();
        b.amount = number(r);
        b.at = vector(r);
        b.direction = vector(r);
    }
    read(r, h.marks);
    const u8 strained = r.u8();
    if (strained >> puppet::kLinks) r.fail();
    for (int i = 0; i < puppet::kLinks; i++)
        if (strained >> i & 1) {
            h.strain[size_t(i)].integrity = number(r);
            h.strain[size_t(i)].severed = number(r);
        }
}

void read(Reader& r, EnemyHit& h) {
    h.number = r.u32();
    h.thing = rep::EntityId(r.varint());
    const size_t n = r.count(kMostCalls);
    for (size_t i = 0; i < n && r.ok(); i++) h.calls.push_back(call(r, i > 0 ? &h.calls.back() : nullptr));
    read(r, h.marks);
    bool left = false, right = false, by_left = false, by_right = false;
    r.bools(left, right, by_left, by_right);
    if ((by_left || by_right) && (h.thing != rep::kNoEntity || by_left == by_right)) r.fail();
    h.fist = u8(by_left ? 1 : by_right ? 2 : 0);
    if (left) h.on_weapon[0] = number(r);
    if (right) h.on_weapon[1] = number(r);
    const u8 pushed = r.u8();
    if (pushed >> EnemyHit::kPushed) r.fail();
    for (size_t i = 0; i < h.pushes.size(); i++)
        if (pushed >> i & 1) h.pushes[i].push = rough_vector(r), h.pushes[i].turn = rough_vector(r);
}

void read(Reader& r, DroneHit& h) {
    h.number = r.u32();
    h.piece = r.u8();
    h.gun = r.u16();
    read(r, h.contacts);
    if (h.contacts.empty()) {
        h.strength = number(r);
        h.sound = r.u8();
        h.at = vector(r);
        h.normal = vector(r);
    } else {
        h.ammo = r.u16();
        h.speed = number(r);
    }
}

void read(Reader& r, HitResult& h) {
    h.number = r.u32();
    h.claim = r.u32();
    h.refusal = r.u8();
    r.bools(h.dead, h.bare);
    h.health = number(r);
    const size_t n = r.count(kMostCalls);
    for (size_t i = 0; i < n && r.ok(); i++) h.damage.push_back(number(r));
}

void read(Reader& r, Blast& b) {
    b.number = r.u32();
    b.item = r.u16();
    b.entity = rep::EntityId(r.varint());
    b.enemy = rep::EntityId(r.varint());
    b.by = r.u8();
    if (b.by >= rep::kMaxPeers && b.by != rep::kNoPeer) r.fail();
    b.launch = r.u32();
    b.pose = pose(r);
}

void read(Reader& r, Swing& s) {
    s.number = r.u32();
    s.weapon = rep::EntityId(r.varint());
    s.item = r.u16();
    s.from = number(r);
    s.to = number(r);
    s.amount = number(r);
}

void read(Reader& r, Capsule& c) {
    c.number = r.u32();
    c.item = r.u16();
    c.entity = rep::EntityId(r.varint());
    c.hand = r.u8();
    if (c.hand > 1) r.fail();
    c.pose = pose(r);
}

template <class M>
bool whole(Bytes bytes, M& out) {
    out = {};
    Reader r{bytes};
    read(r, out);
    return r.done();
}

}  // namespace

void encode(const Shot& s, std::vector<u8>& out) {
    Writer w{out};
    w.u32(s.number);
    w.bools(s.loud, s.subsonic, s.suppressed, s.launched);
    w.varint(s.enemy);
    w.u16(s.gun);
    w.u16(s.ammo);
    w.u16(s.device);
    w.u8(s.barrel);
    w.f16(s.smoke);
    w.f16(s.flash);
    write(w, s.muzzle);
    if (s.launched) {
        w.u32(s.launch);
        w.u8(s.grips);
        w.bools(s.flight.held);
        write(w, s.flight.pose);
        write(w, s.flight.velocity);
        write(w, s.flight.spin);
        return;
    }
    if (s.enemy != rep::kNoEntity) {
        w.u8(s.target);
        if (s.target != rep::kNoPeer) write(w, s.aimed);
    }
    w.varint(u64(std::max(s.count, 0)));
    const int sent = s.cone() ? 1 : s.count;
    for (int i = 0; i < sent; i++) write(w, s.velocity[size_t(i)]);
    if (s.cone()) {
        w.f32(s.spread);
        w.u32(s.seed);
    }
}

void encode(const PlayerHit& h, std::vector<u8>& out) {
    Writer w{out};
    w.u32(h.number);
    w.u8(h.attacker);
    w.u8(h.victim);
    size_t room = kMostContacts, groups = 0;
    for (const PlayerHit::Bullets& b : h.bullets)
        if (groups < size_t(kParts) && room > 0 && !b.contacts.empty()) {
            groups++;
            room -= std::min(room, b.contacts.size());
        }
    w.varint(groups);
    room = kMostContacts;
    for (const PlayerHit::Bullets& b : h.bullets) {
        if (groups == 0) break;
        if (b.contacts.empty()) continue;
        groups--;
        w.u8(u8(b.part));
        w.u16(b.ammo);
        w.u16(b.gun);
        w.f32(b.speed);
        write(w, b.contacts, room);
        room -= std::min(room, b.contacts.size());
    }
    const size_t blows = std::min<size_t>(h.blows.size(), 16);
    w.varint(blows);
    for (size_t i = 0; i < blows; i++) {
        const PlayerHit::Blow& b = h.blows[i];
        w.u8(u8(b.part));
        w.u16(b.weapon);
        w.f32(b.amount);
        write(w, b.at);
        write(w, b.direction);
    }
    write(w, h.marks);
    u8 strained = 0;
    for (int i = 0; i < puppet::kLinks; i++)
        if (h.strain[size_t(i)].integrity != 0 || h.strain[size_t(i)].severed != 0) strained |= u8(1 << i);
    w.u8(strained);
    for (int i = 0; i < puppet::kLinks; i++)
        if (strained >> i & 1) {
            w.f32(h.strain[size_t(i)].integrity);
            w.f32(h.strain[size_t(i)].severed);
        }
}

void encode(const EnemyHit& h, std::vector<u8>& out) {
    Writer w{out};
    w.u32(h.number);
    w.varint(h.thing);
    const size_t n = std::min(h.calls.size(), kMostCalls);
    w.varint(n);
    for (size_t i = 0; i < n; i++) write(w, h.calls[i], i > 0 ? &h.calls[i - 1] : nullptr);
    write(w, h.marks);
    const bool left = h.on_weapon[0] != 0, right = h.on_weapon[1] != 0;
    const bool by_left = h.fist == 1, by_right = h.fist == 2;
    w.bools(left, right, by_left, by_right);
    if (left) w.f32(h.on_weapon[0]);
    if (right) w.f32(h.on_weapon[1]);
    u8 pushed = 0;
    for (size_t i = 0; i < h.pushes.size(); i++)
        if (h.pushes[i] != EnemyHit::Push{}) pushed |= u8(1 << i);
    w.u8(pushed);
    for (size_t i = 0; i < h.pushes.size(); i++)
        if (pushed >> i & 1) write_rough(w, h.pushes[i].push), write_rough(w, h.pushes[i].turn);
}

void encode(const DroneHit& h, std::vector<u8>& out) {
    Writer w{out};
    w.u32(h.number);
    w.u8(h.piece);
    w.u16(h.gun);
    write(w, h.contacts, kMostContacts);
    if (h.contacts.empty()) {
        w.f32(h.strength);
        w.u8(h.sound);
        write(w, h.at);
        write(w, h.normal);
    } else {
        w.u16(h.ammo);
        w.f32(h.speed);
    }
}

void encode(const HitResult& h, std::vector<u8>& out) {
    Writer w{out};
    w.u32(h.number);
    w.u32(h.claim);
    w.u8(h.refusal);
    w.bools(h.dead, h.bare);
    w.f32(h.health);
    const size_t n = std::min(h.damage.size(), kMostCalls);
    w.varint(n);
    for (size_t i = 0; i < n; i++) w.f32(h.damage[i]);
}

void encode(const Blast& b, std::vector<u8>& out) {
    Writer w{out};
    w.u32(b.number);
    w.u16(b.item);
    w.varint(b.entity);
    w.varint(b.enemy);
    w.u8(b.by);
    w.u32(b.launch);
    write(w, b.pose);
}

void encode(const Swing& s, std::vector<u8>& out) {
    Writer w{out};
    w.u32(s.number);
    w.varint(s.weapon);
    w.u16(s.item);
    w.f32(s.from);
    w.f32(s.to);
    w.f32(s.amount);
}

void encode(const Capsule& c, std::vector<u8>& out) {
    Writer w{out};
    w.u32(c.number);
    w.u16(c.item);
    w.varint(c.entity);
    w.u8(c.hand);
    write(w, c.pose);
}

bool decode(Bytes b, Shot& out) { return whole(b, out); }
bool decode(Bytes b, PlayerHit& out) { return whole(b, out); }
bool decode(Bytes b, EnemyHit& out) { return whole(b, out); }
bool decode(Bytes b, DroneHit& out) { return whole(b, out); }
bool decode(Bytes b, HitResult& out) { return whole(b, out); }
bool decode(Bytes b, Blast& out) { return whole(b, out); }
bool decode(Bytes b, Swing& out) { return whole(b, out); }
bool decode(Bytes b, Capsule& out) { return whole(b, out); }

}  // namespace coop::combat
