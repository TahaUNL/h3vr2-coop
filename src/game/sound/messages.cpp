#include "game/sound/messages.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

#include "base/bytes.hpp"
#include "base/mutation.hpp"

namespace coop::sound {

// ---- dials

namespace {

struct Scale {
    const char* name;
    float least, per_step;
    int bits;
};
constexpr Scale kScales[] = {
    {"Intensity", 0, 1.0f / 128, 8}, {"Pitch", -2, 1.0f / 64, 8}, {"DoorState", 0, 1, 3},          {"OutIn", 0, 1, 3},
    {"ValidInvalid", 0, 1, 3},       {"OnOff", 0, 1, 3},          {"Stop_Allow_Fadeout", 0, 1, 3},
};
static_assert(std::size(kScales) == size_t(kDials));

const Scale& scale_of(int d) { return kScales[size_t(d)]; }

}  // namespace

const char* name_of(Dial d) { return scale_of(int(d)).name; }

int dial_named(std::string_view name) {
    for (int d = 0; d < kDials; d++)
        if (name == scale_of(d).name) return d;
    return -1;
}

float Dials::operator[](Dial d) const {
    const Scale& s = scale_of(int(d));
    return s.least + float(steps_[size_t(d)]) * s.per_step;
}

void Dials::set(Dial d, float value) {
    const Scale& s = scale_of(int(d));
    const float most = float((1 << s.bits) - 1);
    const float step = std::floor((value - s.least) / s.per_step + 0.5f);
    set_ |= u8(1 << int(d));
    // Written so that a number that is none becomes the least.
    steps_[size_t(d)] = u8(step > 0 ? std::min(step, most) : 0.0f);
}

void Dials::add(const Dials& newer) {
    for (int d = 0; d < kDials; d++)
        if (newer.has(Dial(d))) steps_[size_t(d)] = newer.steps_[size_t(d)];
    set_ |= newer.set_;
}

struct DialsOnTheWire {
    static void write(Writer& w, const Dials& dials) {
        w.bit(dials.any());
        if (!dials.any()) return;
        w.bits(dials.set_, kDials);
        for (int d = 0; d < kDials; d++)
            if (dials.has(Dial(d))) w.bits(dials.steps_[size_t(d)], scale_of(d).bits);
    }
    static void read(Reader& r, Dials& dials) {
        dials.clear();
        if (!r.bit()) return;
        dials.set_ = u8(r.bits(kDials));
        for (int d = 0; d < kDials; d++)
            if (dials.has(Dial(d))) dials.steps_[size_t(d)] = u8(r.bits(scale_of(d).bits));
    }
};

// ---- pieces

namespace {

constexpr int kIndexBits = 10;
constexpr u64 kOther = (1 << kIndexBits) - 1;  // the identifier follows
constexpr int kPartBits = 6;
static_assert(kMostParts == 1 << kPartBits);
constexpr int kStoreBits = 4;
static_assert(kMostStores == (1 << kStoreBits) - 1);

/// Whole centimetres.
struct Place {
    i64 x = 0, y = 0, z = 0;
};

i64 centimetres(float metres) {
    constexpr float kFarthest = 100000;
    return std::isfinite(metres) ? i64(std::llround(double(clamp(metres, -kFarthest, kFarthest)) * 100)) : 0;
}
Place place_of(Vec3 at) { return {centimetres(at.x), centimetres(at.y), centimetres(at.z)}; }
Vec3 metres(const Place& p) { return {float(double(p.x) / 100), float(double(p.y) / 100), float(double(p.z) / 100)}; }

/// Small numbers short: five bits say how many follow.
void number(Writer& w, u64 v) {
    const int bits = 64 - std::countl_zero(v);
    w.bits(u64(bits), 5);
    w.bits(v, bits);
}
u32 number(Reader& r) { return u32(r.bits(int(r.bits(5)))); }

u64 zigzag(i64 v) { return u64(v) << 1 ^ u64(v >> 63); }
i64 unzigzag(u64 v) { return i64(v >> 1) ^ -i64(v & 1); }

/// The sounds of one frame mostly come from one place and one thing: each is told as the difference to the last.
struct Before {
    Place place;
    rep::EntityId from = rep::kNoEntity;
    int part = 0;
};

void write(Writer& w, const Place& p, const Place& before) {
    const u64 x = zigzag(p.x - before.x), y = zigzag(p.y - before.y), z = zigzag(p.z - before.z);
    const int bits = 64 - std::countl_zero(x | y | z);
    w.bits(u64(bits), 5);
    w.bits(x, bits);
    w.bits(y, bits);
    w.bits(z, bits);
}

Place place(Reader& r, const Place& before) {
    const int bits = int(r.bits(5));
    Place p;
    p.x = before.x + unzigzag(r.bits(bits));
    p.y = before.y + unzigzag(r.bits(bits));
    p.z = before.z + unzigzag(r.bits(bits));
    constexpr i64 kFarthest = 10'000'000;
    for (i64 v : {p.x, p.y, p.z})
        if (v < -kFarthest || v > kFarthest) r.fail();
    return p;
}

void write(Writer& w, const Table& table, const Sound& s, Before& before) {
    const int index = table.find(s.event);
    w.bits(index >= 0 ? u64(index) : kOther, kIndexBits);
    if (index < 0)
        for (u32 word : s.event.id) w.bits(word, 32);

    const int part = std::clamp(s.part, 0, kMostParts - 1);
    const bool same = s.from == before.from && part == before.part;
    w.bit(same);
    if (!same) {
        number(w, s.from);
        w.bits(u64(part), kPartBits);
    }
    const Place at = place_of(s.at);
    write(w, at, before.place);
    before = {at, s.from, part};

    w.bools(s.muffled, s.clash, !s.line.empty(), s.store != 0);
    if (s.store != 0) w.bits(s.store, kStoreBits);
    DialsOnTheWire::write(w, s.dials);
    if (s.clash) {
        w.quantized(s.impact.intensity, 0, 1, 8);
        w.bits(s.impact.strength, 2);
        w.bits(u64(s.impact.surface + 1), 4);
        number(w, s.impact.with);
    }
    if (!s.line.empty()) {
        w.bit(s.urgent);
        w.str(s.line, kLongestLine);
    }
}

void read(Reader& r, const Table& table, Sound& s, Before& before) {
    const u64 index = r.bits(kIndexBits);
    if (index == kOther)
        for (u32& word : s.event.id) word = u32(r.bits(32));
    else
        s.event = index < u64(table.size()) ? table[int(index)].event : Event{};

    if (r.bit()) {
        s.from = before.from;
        s.part = before.part;
    } else {
        s.from = number(r);
        s.part = int(r.bits(kPartBits));
    }
    const Place at = place(r, before.place);
    s.at = metres(at);
    before = {at, s.from, s.part};

    bool line = false, store = false;
    r.bools(s.muffled, s.clash, line, store);
    s.store = store ? u8(r.bits(kStoreBits)) : u8(0);
    DialsOnTheWire::read(r, s.dials);
    s.impact = {};
    if (s.clash) {
        s.impact.intensity = r.quantized(0, 1, 8);
        s.impact.strength = u8(r.bits(2));
        s.impact.surface = i8(int(r.bits(4)) - 1);
        s.impact.with = number(r);
    }
    s.urgent = line && r.bit();
    s.line = line ? r.str(kLongestLine) : std::string_view{};
}

template <class T, class F>
void write_list(std::span<const T> list, std::vector<u8>& out, F&& one) {
    Writer w(out);
    const size_t n = std::min(list.size(), kMostSounds);
    w.varint(n);
    for (size_t i = 0; i < n; i++) one(w, list[i]);
}

template <class T, class F>
bool read_list(Bytes bytes, std::vector<T>& list, F&& one) {
    Reader r(bytes);
    list.resize(r.count(kMostSounds));
    for (T& t : list) one(r, t);
    return r.done();
}

}  // namespace

Vec3 rounded(Vec3 at) { return metres(place_of(at)); }

void encode(const Table& table, std::span<const Sound> sounds, std::vector<u8>& out) {
    Before before;
    write_list(sounds, out, [&](Writer& w, const Sound& s) { write(w, table, s, before); });
}

bool decode(const Table& table, Bytes bytes, std::vector<Sound>& out) {
    Before before;
    return read_list(bytes, out, [&](Reader& r, Sound& s) { read(r, table, s, before); });
}

void encode(const Table& table, std::span<const News> news, std::vector<u8>& out) {
    Before before;
    write_list(news, out, [&](Writer& w, const News& n) {
        number(w, n.number);
        w.bits(u64(n.what), 2);
        if (n.what == News::What::Goes) write(w, table, n.sound, before);
        if (n.what == News::What::Turned) DialsOnTheWire::write(w, n.sound.dials);
    });
}

bool decode(const Table& table, Bytes bytes, std::vector<News>& out) {
    Before before;
    return read_list(bytes, out, [&](Reader& r, News& n) {
        n = {};
        n.number = number(r);
        n.what = News::What(r.bits(2));
        if (n.what == News::What::Goes) read(r, table, n.sound, before);
        if (n.what == News::What::Turned) DialsOnTheWire::read(r, n.sound.dials);
    });
}

}  // namespace coop::sound
