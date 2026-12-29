#include "rep/record.hpp"

#include <algorithm>
#include <utility>

namespace coop::rep {

// ---- Fields

const Fields::Field* Fields::find(FieldId id) const {
    for (const Field& f : all())
        if (f.id == id) return &f;
    return nullptr;
}

Fields::Field& Fields::put(FieldId id, Bytes value) {
    Field* f = find(id);
    if (!f) {
        if (used_ == fields_.size()) fields_.emplace_back();
        f = &fields_[used_++];
        f->id = id;
        f->waiting = 0;
    }
    f->value.assign(value.begin(), value.end());
    return *f;
}

void Fields::drop(Field& field) { std::swap(field, fields_[--used_]); }

// ---- StreamSet

int StreamSet::find(FieldId field) const {
    const int n = count();
    for (int k = 0, i = next_ < n ? next_ : 0; k < n; k++, i = i + 1 < n ? i + 1 : 0)
        if (slot(i).field == field) {
            next_ = i + 1;
            return i;
        }
    return -1;
}

int StreamSet::find_or_add(FieldId field) {
    if (const int i = find(field); i >= 0) return i;
    if (slots_.size() == kMaxStreamFields) return -1;
    slots_.push_back({});
    slots_.back().field = field;
    return next_ = count() - 1;
}

bool StreamSet::store(int i, Bytes value, double time, u32 frame) {
    Slot& s = slots_[size_t(i)];
    s.frame = frame;
    if (s.time == time && std::ranges::equal(value, this->value(i))) return false;
    u8 copy[kMaxStreamValue];  // the value can be one of this set, and the set moves when it grows
    std::ranges::copy(value, copy);
    if (value.size() > s.room) {
        s.room = u8(std::min(std::max(value.size() + 8, 2 * size_t(s.room)), kMaxStreamValue));
        s.at = u32(bytes_.size());
        bytes_.resize(bytes_.size() + s.room);
    }
    used_ += value.size() - s.size;
    s.time = time;
    s.size = u8(value.size());
    std::copy_n(copy, value.size(), bytes_.begin() + s.at);
    return true;
}

Mask StreamSet::take(std::span<const StreamValue> values) {
    Mask there, changed;
    for (const StreamValue& v : values) {
        const int i = find_or_add(v.field);
        if (i < 0) continue;
        there.set(i);
        if (!written.test(i) && store(i, v.value, v.time, 0)) changed.set(i);
    }
    for (int i = 0; i < count(); i++)
        if (!there.test(i) && !written.test(i) && slot(i).size > 0 && store(i, {}, 0, 0)) changed.set(i);
    return changed;
}

void StreamSet::renew(u32 new_life) {
    life = new_life;
    for (Mask& m : dirty) m = {};
    written = {};
}

void StreamSet::other_sender() {
    for (Slot& s : slots_) s.frame = 0;
}

void StreamSet::copy(const StreamSet& from, u32 new_life) {
    const Mask own = from.written;
    *this = from;
    renew(new_life);
    written = own;
}

void StreamSet::clear() {
    renew(0);
    slots_.clear();
    bytes_.clear();
    used_ = 0;
    next_ = 0;
}

size_t StreamSet::bytes_waiting(PeerId to) const {
    size_t bytes = 0;
    dirty[to].each(0, [&](int i) {
        bytes += size_t(slot(i).size) + 5;
        return true;
    });
    return bytes;
}

Mask StreamSet::set() const {
    Mask m;
    for (int i = 0; i < count(); i++)
        if (slot(i).size > 0) m.set(i);
    return m;
}

// ---- Entity

namespace {
const Record& record(const Entity* e) { return *static_cast<const Record*>(e); }
}  // namespace

Bytes Entity::info() const { return record(this).info_bytes; }

Bytes Entity::state(FieldId field) const {
    const Record& r = record(this);
    if (r.local)
        if (const Fields::Field* f = r.local->fields.find(field)) return f->value;
    const Fields::Field* f = r.fields.find(field);
    return f ? Bytes(f->value) : Bytes();
}

PeerId Entity::told_owner() const { return record(this).confirmed_owner; }

Bytes Entity::told_state(FieldId field) const {
    const Fields::Field* f = record(this).fields.find(field);
    return f ? Bytes(f->value) : Bytes();
}

Bytes Entity::stream(FieldId field) const {
    const StreamSet& s = record(this).shown();
    const int i = s.find(field);
    return i >= 0 ? s.value(i) : Bytes();
}

double Entity::stream_time(FieldId field) const {
    const StreamSet& s = record(this).shown();
    const int i = s.find(field);
    return i >= 0 ? s.slot(i).time : 0;
}

// The confirmed fields, seen through the local ones, and then those that are local only.
size_t Entity::state_fields() const {
    const Record& r = record(this);
    return r.fields.all().size() + (r.local ? r.local->fields.all().size() : 0);
}

FieldValue Entity::state_field(size_t i) const {
    const Record& r = record(this);
    const auto told = r.fields.all();
    if (i < told.size()) return {told[i].id, state(told[i].id)};
    const Fields::Field& f = r.local->fields.all()[i - told.size()];
    return {f.id, r.fields.find(f.id) ? Bytes() : Bytes(f.value)};
}

size_t Entity::stream_fields() const { return size_t(record(this).shown().count()); }

FieldValue Entity::stream_field(size_t i) const {
    const StreamSet& s = record(this).shown();
    return {s.slot(int(i)).field, s.value(int(i))};
}

void Record::refresh(PeerId self) {
    owner = local && local->owner_requests > 0 ? local->owner : confirmed_owner;
    claiming = local && local->claims > 0 && owner == self;
}

// ---- Registry

Record& Registry::add(EntityId id, Kind kind) {
    if (free_.empty()) {
        all_.push_back(std::make_unique<Record>());
        free_.push_back(all_.back().get());
    }
    Record& r = *free_.back();
    free_.pop_back();
    r.id = id;
    r.kind = kind;
    auto& table = tables_[creator_of(id)];
    if (counter_of(id) >= table.size()) table.resize(size_t(counter_of(id)) + 1);
    table[counter_of(id)] = &r;
    kinds_[kind].push_back(&r);
    size_++;
    return r;
}

void Registry::remove(Record& r) {
    r.ended = true;
    tables_[creator_of(r.id)][counter_of(r.id)] = nullptr;
    auto& list = kinds_[r.kind];
    const auto at = std::ranges::find(list, &r);
    if (visiting_ > 0) {
        *at = nullptr;
        holes_ = true;
    } else {
        *at = list.back();
        list.pop_back();
    }
    size_--;
    removed_.push_back(&r);
}

void Registry::clear() {
    each([&](Record& r) { remove(r); });
}

void Registry::close_holes() {
    for (auto& list : kinds_) std::erase(list, nullptr);
    holes_ = false;
}

void Registry::recycle() {
    for (Record* r : removed_) {
        r->owner = r->confirmed_owner = kNoPeer;
        r->epoch = 0;
        r->confirmed = r->claiming = false;
        r->user = nullptr;
        r->info_bytes.clear();
        r->fields.clear();
        r->base.clear();
        drop_local(*r);
        r->ended = false;
        std::ranges::fill(r->surprise, 0);
        r->by_request = 0;
        std::ranges::fill(r->sent_at, 0);
        std::ranges::fill(r->resume, u8(0));
        free_.push_back(r);
    }
    removed_.clear();
}

Local& Registry::local(Record& r) {
    if (!r.local) {
        if (free_locals_.empty()) free_locals_.push_back(std::make_unique<Local>());
        r.local = std::move(free_locals_.back());
        free_locals_.pop_back();
    }
    return *r.local;
}

void Registry::drop_local(Record& r) {
    if (!r.local) return;
    Local& l = *r.local;
    l.fields.clear();
    l.owner = kNoPeer;
    l.owner_requests = l.claims = 0;
    l.hidden = false;
    l.ahead.clear();
    free_locals_.push_back(std::move(r.local));
}

}  // namespace coop::rep
