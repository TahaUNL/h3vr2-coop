#include "rep/wire.hpp"

#include <algorithm>
#include <cmath>

namespace coop::rep::wire {

const char* name(No reason) {
    static const char* const names[] = {"too late", "not the owner", "not allowed", "not approved", "receiver is gone", "too many"};
    return names[size_t(reason)];
}

u32 Clock::stamp(double time) const {
    const double steps = std::round((time - base) / kStep);
    return steps > 0 ? u32(std::min(steps, double(~u32(0)))) : 0;  // also not-a-number
}

EntityId new_id(Reader& r) {
    const EntityId id = number<EntityId>(r);
    if (counter_of(id) == 0 || counter_of(id) > kMaxEntityCounter) r.fail();
    return id;
}

void write(Writer& w, std::span<const FieldValue> fields) {
    w.varint(fields.size());
    for (const FieldValue& f : fields) {
        w.varint(f.field);
        w.blob(f.value, kMaxStateValue);
    }
}

std::span<FieldValue> read(Reader& r, std::span<FieldValue> room) {
    const size_t n = r.count(room.size());
    for (FieldValue& f : room.first(n)) {
        f.field = number<FieldId>(r);
        f.value = r.blob(kMaxStateValue);
    }
    return room.first(n);
}

void write(Writer& w, std::span<const EntityId> ids) {
    w.varint(ids.size());
    for (EntityId id : ids) w.varint(id);
}

std::span<EntityId> read(Reader& r, std::span<EntityId> room) {
    const size_t n = r.count(room.size());
    for (EntityId& id : room.first(n)) id = number<EntityId>(r);
    return room.first(n);
}

void write(Writer& w, const Clock& clock, std::span<const StreamValue> values) {
    w.varint(values.size());
    for (const StreamValue& v : values) {
        w.varint(v.field);
        w.u32(clock.stamp(v.time));
        w.blob(v.value, kMaxStreamValue);
    }
}

std::span<StreamValue> read(Reader& r, const Clock& clock, std::span<StreamValue> room) {
    const size_t n = r.count(room.size());
    for (StreamValue& v : room.first(n)) {
        v.field = number<FieldId>(r);
        v.time = clock.time(r.u32());
        v.value = r.blob(kMaxStreamValue);
    }
    return room.first(n);
}

void write(Writer& w, const Clock& clock, const Event& e) {
    w.u8(e.from);
    w.u8(u8(e.audience.to) | u8(e.audience.peer << 2));
    w.varint(e.about);
    w.varint(e.kind);
    w.u32(clock.stamp(e.time));
    w.blob(e.bytes, kMaxEventBytes);
}

Event read_event(Reader& r, const Clock& clock) {
    Event e;
    e.from = r.u8();
    const u8 audience = r.u8();
    if ((audience & 3) > u8(Audience::To::Peer)) r.fail();
    e.audience = {Audience::To(audience & 3), PeerId(audience >> 2)};
    e.about = number<EntityId>(r);
    e.kind = number<EventKind>(r);
    e.time = clock.time(r.u32());
    e.bytes = r.blob(kMaxEventBytes);
    return e;
}

}  // namespace coop::rep::wire
