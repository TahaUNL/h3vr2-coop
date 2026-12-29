#include "game/world/messages.hpp"

#include <algorithm>
#include <cmath>

#include "base/mutation.hpp"

namespace coop::world {

namespace {

constexpr size_t kMostUnits = 1000000;  // of one kind; the machines of the game hold some thousand

void write_exact(Writer& w, Vec3 v) {
    w.f32(v.x);
    w.f32(v.y);
    w.f32(v.z);
}

Vec3 read_exact(Reader& r) {
    Vec3 v;
    v.x = r.f32();
    v.y = r.f32();
    v.z = r.f32();
    if (!finite(v)) r.fail();
    return v;
}

}  // namespace

void write(Writer& w, const PropInfo& v) {
    w.u64(v.key);
    w.u8(u8(v.cls));
}

bool read(Bytes bytes, PropInfo& v) {
    Reader r(bytes);
    v.key = r.u64();
    v.cls = r.enumeration(Class::Crate);
    return r.done();
}

void write(Writer& w, const CrateInfo& v) {
    w.u16(v.item);
    write_exact(w, v.at.p);
    w.f32(v.at.q.x);
    w.f32(v.at.q.y);
    w.f32(v.at.q.z);
    w.f32(v.at.q.w);
}

bool read(Bytes bytes, CrateInfo& v) {
    Reader r(bytes);
    v.item = r.u16();
    v.at.p = read_exact(r);
    v.at.q.x = r.f32();
    v.at.q.y = r.f32();
    v.at.q.z = r.f32();
    v.at.q.w = r.f32();
    return r.done() && finite(v.at.q);
}

void write(Writer& w, const Wish& v) {
    w.u64(v.key);
    w.u8(v.which);
    w.varint(v.value);
}

Wish read_wish(Reader& r) {
    Wish v;
    v.key = r.u64();
    v.which = r.u8();
    v.value = r.varint();
    return v;
}

void write(Writer& w, const Hand& v) {
    w.bools(v.held, v.opened);
    w.bits(v.latches, 6);
    w.u16(v.where);
}

bool read(Bytes bytes, Hand& v) {
    Reader r(bytes);
    r.bools(v.held, v.opened);
    v.latches = u8(r.bits(6));
    v.where = r.u16();
    return r.done();
}

void write(Writer& w, const AlarmState& v) {
    w.bools(v.active, v.has_position);
    w.bits(v.by, 2);
    w.varint(v.number);
    w.f64(v.ends);
    if (v.has_position) write_exact(w, v.position);
}

bool read(Bytes bytes, AlarmState& v) {
    Reader r(bytes);
    r.bools(v.active, v.has_position);
    v.by = rep::PeerId(r.bits(2));
    v.number = u32(r.varint());
    v.ends = r.f64();
    v.position = v.has_position ? read_exact(r) : Vec3{};
    return r.done() && std::isfinite(v.ends);
}

void write(Writer& w, const StockState& v) {
    for (const i32 n : {v.units.meat, v.units.metal, v.units.mustard}) w.varint(u64(std::max(n, 0)));
    // The host's own acts are in it from the start.
    for (size_t p = 1; p < v.counted.size(); p++) w.varint(v.counted[p]);
}

bool read(Bytes bytes, StockState& v) {
    Reader r(bytes);
    for (i32* n : {&v.units.meat, &v.units.metal, &v.units.mustard}) *n = i32(r.count(kMostUnits));
    v.counted[0] = 0;
    for (size_t p = 1; p < v.counted.size(); p++) v.counted[p] = u32(r.count(0xFFFFFFFF));
    return r.done();
}

void write(Writer& w, const StockUse& v) {
    w.varint(v.key);
    w.varint(v.number);
    for (const i32 n : {v.by.meat, v.by.metal, v.by.mustard}) w.zigzag(n);
}

bool read(Bytes bytes, StockUse& v) {
    Reader r(bytes);
    v.key = r.varint();
    v.number = u32(r.count(0xFFFFFFFF));
    for (i32* n : {&v.by.meat, &v.by.metal, &v.by.mustard}) {
        const i64 by = r.zigzag();
        if (by > i64(kMostUnits) || by < -i64(kMostUnits)) r.fail();
        *n = i32(by);
    }
    return r.done();
}

void write_uploads(std::span<const UploadGroup> groups, std::vector<u8>& out) {
    Writer w(out);
    for (const UploadGroup& g : groups) {
        w.u8(g.by);
        w.varint(g.items.size());
        for (const u16 item : g.items) {
            w.u16(item);
            if (COOP_MUT("the_list_is_too_long")) w.u16(0);
        }
    }
}

bool read_uploads(Bytes bytes, std::vector<UploadGroup>& groups) {
    groups.clear();
    Reader r(bytes);
    while (r.ok() && r.remaining() > 0) {
        UploadGroup g;
        g.by = r.u8();
        if (g.by >= rep::kMaxPeers && g.by != rep::kNoPeer) return false;
        const size_t n = r.count(r.remaining() / 2);
        for (size_t i = 0; i < n && r.ok(); i++) g.items.push_back(r.u16());
        groups.push_back(std::move(g));
    }
    return r.done();
}

void write_uploaded(std::span<const u16> items, std::vector<u8>& out) {
    Writer w(out);
    for (const u16 item : items) w.u16(item);
}

bool read_uploaded(Bytes bytes, std::vector<u16>& items) {
    items.clear();
    Reader r(bytes);
    while (r.ok() && r.remaining() > 0) items.push_back(r.u16());
    return r.done();
}

void write(Writer& w, const AlarmAsk& v) {
    w.bools(v.has_position);
    if (v.has_position) write_exact(w, v.position);
}

bool read(Bytes bytes, AlarmAsk& v) {
    Reader r(bytes);
    r.bools(v.has_position);
    v.position = v.has_position ? read_exact(r) : Vec3{};
    return r.done();
}

}  // namespace coop::world
