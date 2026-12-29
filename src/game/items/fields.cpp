#include "game/items/fields.hpp"

#include "base/bytes.hpp"
#include "base/mutation.hpp"

namespace coop::items {

namespace {

constexpr float kFine = 4;  // positions of moving things are sent in quarters of a millimetre
constexpr u8 kTied = 0x80;    // beside the kind of a place: whose holster it is locked to stands behind it …
constexpr u8 kOpen = 0x10, kFixed = 0x20;  // beside the player and his hands
constexpr u8 kUnpaid = 0x40;  // … and the number of the store to which it still belongs

/// An id that names something.
EntityId real_id(Reader& r) {
    const u64 id = r.varint();
    if (id > 0xFFFFFFFFull || rep::counter_of(EntityId(id)) == 0) r.fail();
    return r.ok() ? EntityId(id) : rep::kNoEntity;
}

/// What cannot be read must not be written: the whole place would be lost with it.
bool sane(Vec3 p) { return length(p) < 1000; }
Pose sane(const Pose& p) { return finite(p) && sane(p.p) ? p : Pose{}; }
bool sane_scale(float s) { return s >= 0.001f && s < 100; }

bool near(const Pose& a, const Pose& b) {
    return distance_sq(a.p, b.p) < 1e-6f && std::fabs(dot(a.q, b.q)) > 0.99999f;
}

}  // namespace

// ---- info

void write(std::vector<u8>& out, const Info& v) {
    Writer w(out);
    w.u16(v.def);
    if (v.key == 0) return;
    w.u64(v.key);
    w.u64(v.original);
}

bool read(Bytes bytes, Info& v) {
    Reader r(bytes);
    v = {};
    v.def = r.u16();
    if (r.ok() && r.remaining() > 0) {
        v.key = r.u64();
        v.original = r.u64();
        if (v.key == 0) r.fail();
    }
    return r.done();
}

// ---- place

bool Place::same_as(const Place& o) const {
    if (kind != o.kind || who != o.who || hands != o.hands || of != o.of || at != o.at || pocket != o.pocket || copies != o.copies || tied != o.tied || unpaid != o.unpaid || open != o.open || fixed != o.fixed) return false;
    if (kind != Kind::Slot && kind != Kind::EnemyBody) return true;
    return near(pose, o.pose) && std::fabs(scale - o.scale) < 0.004f;
}

void write(std::vector<u8>& out, const Place& v) {
    Writer w(out);
    const bool tied = v.tied && v.can_be_tied(), unpaid = v.unpaid && v.can_be_unpaid();
    w.u8(u8(u8(v.kind) | (tied ? kTied : 0) | (unpaid ? kUnpaid : 0)));
    switch (v.kind) {
        case Place::Kind::Nowhere:
        case Place::Kind::Free: break;
        case Place::Kind::Hand: w.u8(u8(v.who << 2 | (v.hands & 3) | (v.open ? kOpen : 0) | (v.open && v.fixed ? kFixed : 0))); break;
        case Place::Kind::Slot:
            w.u8(u8(v.who << 1 | u8(v.copies)));
            w.u8(v.at);
            w.u8(v.pocket);
            w.vec3_mm(sane(v.pose).p, {});
            w.quat48(sane(v.pose).q);
            w.f16(sane_scale(v.scale) ? v.scale : 1);
            break;
        case Place::Kind::EnemyHand:
            w.varint(v.of);
            w.u8(v.at);
            break;
        case Place::Kind::EnemyBody:
            w.varint(v.of);
            w.u8(v.at);
            w.vec3_mm(sane(v.pose).p, {});
            w.quat48(sane(v.pose).q);
            break;
        case Place::Kind::Part: w.varint(v.of); break;
        case Place::Kind::Kept: w.u8(v.who); break;
    }
    if (tied) {
        w.u8(v.tied.who);
        w.u8(v.tied.at);
        w.u8(v.tied.pocket);
    }
    if (unpaid) w.u8(v.unpaid);
}

bool read(Bytes bytes, Place& v) {
    Reader r(bytes);
    v = {};
    const u8 head = r.u8();
    const u8 kind = head & u8(~(kTied | kUnpaid));
    if (kind > u8(Place::Kind::Kept)) r.fail();
    else v.kind = Place::Kind(kind);
    switch (v.kind) {
        case Place::Kind::Nowhere: r.fail(); break;
        case Place::Kind::Free: break;
        case Place::Kind::Hand: {
            const u8 b = r.u8();
            v.who = (b & ~(kOpen | kFixed)) >> 2;
            v.hands = b & 3;
            v.open = b & kOpen;
            v.fixed = b & kFixed;
            if (v.fixed && !v.open) r.fail();
            break;
        }
        case Place::Kind::Slot: {
            const u8 b = r.u8();
            v.who = b >> 1;
            v.copies = b & 1;
            v.at = r.u8();
            v.pocket = r.u8();
            v.pose.p = r.vec3_mm({});
            v.pose.q = r.quat48();
            v.scale = r.f16();
            if (!sane_scale(v.scale)) r.fail();
            break;
        }
        case Place::Kind::EnemyHand:
            v.of = real_id(r);
            v.at = r.u8();
            break;
        case Place::Kind::EnemyBody:
            v.of = real_id(r);
            v.at = r.u8();
            v.pose.p = r.vec3_mm({});
            v.pose.q = r.quat48();
            break;
        case Place::Kind::Part: v.of = real_id(r); break;
        case Place::Kind::Kept: v.who = r.u8(); break;
    }
    if (head & kTied) {
        v.tied = {r.u8(), r.u8(), r.u8()};
        if (v.tied.who >= rep::kMaxPeers || !v.can_be_tied()) r.fail();
    }
    if (head & kUnpaid) {
        v.unpaid = r.u8();
        if (v.unpaid == 0 || v.unpaid > stores::kMost || !v.can_be_unpaid()) r.fail();
    }
    if (v.kind == Place::Kind::Hand || v.kind == Place::Kind::Slot || v.kind == Place::Kind::Kept)
        if (v.who >= rep::kMaxPeers) r.fail();
    if (!sane(v.pose.p)) r.fail();
    if (!r.done()) {
        v = {};
        return false;
    }
    return true;
}

// ---- content

void write(std::vector<u8>& out, const Content& v) {
    Writer w(out);
    w.u64(v.identity);
    w.varint(v.members.size());
    for (EntityId id : v.members) w.varint(id);
    w.raw(v.payload);
}

bool read(Bytes bytes, EntityId self, Content& v) {
    Reader r(bytes);
    v.identity = r.u64();
    v.members.clear();
    v.payload = {};
    const size_t n = r.count(kMostMembers);
    bool has_self = false;
    for (size_t i = 0; i < n && r.ok(); i++) {
        const u64 raw = r.varint();
        if (raw == 0 || raw > 0xFFFFFFFFull) r.fail();
        EntityId id = EntityId(raw);
        if (id == Content::kSelf || id == self) {
            if (has_self) r.fail();
            has_self = true;
            id = self;
        } else if (id != Content::kUnknown) {
            if (rep::counter_of(id) == 0) r.fail();
            for (EntityId other : v.members)
                if (other == id) r.fail();
        }
        v.members.push_back(id);
    }
    if (v.identity == 0 || !has_self) r.fail();
    v.payload = r.rest();
    if (!r.done()) {
        v.identity = 0;
        v.members.clear();
        v.payload = {};
        return false;
    }
    return true;
}

// ---- motion

namespace {
void write_pose(Writer& w, const Pose& pose) {
    w.vec3_mm(pose.p * kFine, {});
    w.quat48(pose.q);
}
Pose read_pose(Reader& r) {
    Pose pose;
    pose.p = r.vec3_mm({}) / kFine;
    pose.q = r.quat48();
    return pose;
}
}  // namespace

bool write(std::vector<u8>& out, const Motion& v) {
    if (v.space != Motion::Space::None && !(finite(v.pose) && finite(v.at)) && !COOP_MUT("sends_not_finite")) return false;
    Writer w(out);
    w.u8(u8(u8(v.space) | (v.cut % kCuts) << 2));
    const bool person = v.space == Motion::Space::Person, alone = person && v.of == rep::kNoEntity;
    if (person || v.space == Motion::Space::Thing) w.varint(v.of);
    if ((person && !alone) || v.space == Motion::Space::Thing) w.u8(v.part);
    if (person) write_pose(w, v.at);
    if (v.space != Motion::Space::None && !alone) write_pose(w, v.pose);
    return true;
}

bool read(Bytes bytes, Motion& v) {
    Reader r(bytes);
    v = {};
    const u8 head = r.u8();
    v.space = Motion::Space(head & 3);
    v.cut = head >> 2;
    const bool person = v.space == Motion::Space::Person;
    // (An id of nobody is one byte.)
    const bool alone = person && r.remaining() > 0 && bytes[1] == 0;
    if (alone) r.u8();
    else if (person || v.space == Motion::Space::Thing) v.of = real_id(r), v.part = r.u8();
    if (person) v.at = read_pose(r);
    if (v.space != Motion::Space::None && !alone) v.pose = read_pose(r);
    if (!r.done()) {
        v = {};
        return false;
    }
    return true;
}

// ---- the cut

void write(std::vector<u8>& out, const Stuck& v) {
    if (!v) return;
    Writer w(out);
    w.varint(v.body);
    w.varint(v.with);
    w.u8(v.link);
    w.u8(u8(v.blade << 1 | u8(v.slash)));
}

bool read(Bytes bytes, Stuck& v) {
    v = {};
    if (bytes.empty()) return true;
    Reader r(bytes);
    v.body = real_id(r);
    v.with = real_id(r);
    v.link = r.u8();
    const u8 how = r.u8();
    v.blade = how >> 1, v.slash = how & 1;
    if (r.done()) return true;
    v = {};
    return false;
}

// ---- arguments

namespace {
void write_byte(std::vector<u8>& out, u8 v) { out.push_back(v); }
bool read_byte(Bytes bytes, u8 last, u8& v) {
    if (bytes.size() != 1 || bytes[0] > last) return false;
    v = bytes[0];
    return true;
}
}  // namespace

void write(std::vector<u8>& out, const ClaimArgs& v) { write_byte(out, u8(v.why)); }
bool read(Bytes bytes, ClaimArgs& v) {
    u8 b = 0;
    if (!read_byte(bytes, u8(Why::UseUp), b)) return false;
    v.why = Why(b);
    return true;
}

void write(std::vector<u8>& out, const HandArgs& v) {
    Writer w(out);
    w.u8(u8(v.hand | (v.hand == HandArgs::kInto ? u8(v.into.sure) : v.number) << 2));
    if (v.hand != HandArgs::kInto) return;
    w.varint(v.into.bag);
    for (u8 b : {v.into.pocket, v.into.x, v.into.y, v.into.across, v.into.up}) w.u8(b);
    w.quat48(finite(v.into.turned) ? normalized(v.into.turned) : Quat{});
}
bool read(Bytes bytes, HandArgs& v) {
    Reader r(bytes);
    v = {};
    const u8 b = r.u8();
    v.hand = b & 3;
    v.number = b >> 2;
    if (v.hand == HandArgs::kInto) {
        v.into.bag = real_id(r);
        for (u8* to : {&v.into.pocket, &v.into.x, &v.into.y, &v.into.across, &v.into.up}) *to = r.u8();
        v.into.turned = r.quat48();
        v.into.sure = v.number == 1;
        if (v.number > 1 || v.into.across == 0 || v.into.up == 0) r.fail();
        v.number = 0;
    }
    return r.done();
}

void write(std::vector<u8>& out, const OutArgs& v) {
    Writer w(out);
    w.u8(u8(v.number | (v.what.one ? 0x40 : 0)));
    w.u8(v.hand);
    w.u8(v.what.pocket);
    w.u8(v.what.x);
    w.u8(v.what.y);
    w.u16(v.what.def);
    w.u8(v.what.many);
}
bool read(Bytes bytes, OutArgs& v) {
    Reader r(bytes);
    const u8 b = r.u8();
    v.number = b & 0x3F;
    v.what.one = b & 0x40;
    v.hand = r.u8();
    v.what.pocket = r.u8();
    v.what.x = r.u8();
    v.what.y = r.u8();
    v.what.def = r.u16();
    v.what.many = r.u8();
    return r.done() && b < 0x80 && v.number != 0 && v.hand < HandArgs::kNone && v.what.many != 0 && (!v.what.one || v.what.many == 1);
}

void write(std::vector<u8>& out, const NoArgs& v) { write_byte(out, v.number); }
bool read(Bytes bytes, NoArgs& v) { return read_byte(bytes, kMostWishes, v.number) && v.number != 0; }

void write(std::vector<u8>& out, const ClearArgs& v) { write_byte(out, u8(v.what)); }
bool read(Bytes bytes, ClearArgs& v) {
    u8 b = 0;
    if (!read_byte(bytes, u8(Clear::Everything), b)) return false;
    v.what = Clear(b);
    return true;
}

}  // namespace coop::items
