// Everything that is written is read back within its stated error, and every cut message fails.
#include "base/bytes.hpp"

#include <cmath>
#include <memory>
#include <string>

#include "base/hash.hpp"
#include "net/random.hpp"
#include "testing.hpp"

using namespace coop;
using coop::net::Random;

namespace {

double angle_degrees(Quat a, Quat b) {
    const double sign = double(a.x) * b.x + double(a.y) * b.y + double(a.z) * b.z + double(a.w) * b.w < 0 ? -1 : 1;
    const double d[4] = {a.x - sign * b.x, a.y - sign * b.y, a.z - sign * b.z, a.w - sign * b.w};
    const double chord = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2] + d[3] * d[3]);
    return 4 * std::asin(std::min(chord / 2, 1.0)) * 180 / 3.14159265358979;
}

Quat random_rotation(Random& random) {
    Quat q;
    do {
        q = {float(random.between(-1, 1)), float(random.between(-1, 1)), float(random.between(-1, 1)),
             float(random.between(-1, 1))};
    } while (dot(q, q) < 0.01f || dot(q, q) > 1);
    return normalized(q);
}

float random_float(Random& random) {
    const float size = std::ldexp(float(random.between(1, 2)), random.below(60) - 30);
    return random.chance(0.5) ? size : -size;
}

/// One item of a random message: how it is written, and how it must come back.
struct Item {
    enum Kind {
        U8, U16, U32, U64, I8, I16, I32, I64, F16, F32, F64, Varint, Zigzag, Bit, Bits, Bools, Quantized, Vec, Quat32,
        Quat48, Raw, Blob, Str, Count
    };
    Kind kind;
    u64 number = 0;
    int count = 0;
    float real = 0, lo = 0, hi = 0;
    Vec3 vec, origin;
    Quat quat;
    std::string text;

    Bytes bytes() const { return {reinterpret_cast<const u8*>(text.data()), text.size()}; }
};

Item random_item(Random& random) {
    Item i;
    i.kind = Item::Kind(random.below(Item::Count));
    i.number = random.next() >> random.below(64);
    i.count = random.below(65);
    i.real = random_float(random);
    i.lo = float(random.between(-100, 100));
    i.hi = i.lo + float(random.between(0.01, 1000));
    i.origin = {float(random.between(-900, 900)), float(random.between(-900, 900)), float(random.between(-900, 900))};
    const double reach = std::pow(10.0, random.between(-4, 4));
    i.vec = i.origin + Vec3{float(random.between(-reach, reach)), float(random.between(-reach, reach)), float(random.between(-reach, reach))};
    i.quat = random_rotation(random);
    i.text.resize(size_t(random.below(40)));
    for (char& c : i.text) c = char(random.below(256));
    if (i.kind == Item::Str)
        for (char& c : i.text) c &= 0x7F;
    return i;
}

constexpr size_t kMaxText = 40;

void write(Writer& w, const Item& i) {
    switch (i.kind) {
        case Item::U8: w.u8(u8(i.number)); break;
        case Item::U16: w.u16(u16(i.number)); break;
        case Item::U32: w.u32(u32(i.number)); break;
        case Item::U64: w.u64(i.number); break;
        case Item::I8: w.i8(i8(i.number)); break;
        case Item::I16: w.i16(i16(i.number)); break;
        case Item::I32: w.i32(i32(i.number)); break;
        case Item::I64: w.i64(i64(i.number)); break;
        case Item::F16: w.f16(i.real); break;
        case Item::F32: w.f32(i.real); break;
        case Item::F64: w.f64(double(i.real) / 3); break;
        case Item::Varint: w.varint(i.number); break;
        case Item::Zigzag: w.zigzag(i64(i.number) - 1000); break;
        case Item::Bit: w.bit(i.number & 1); break;
        case Item::Bits: w.bits(i.number, i.count); break;
        case Item::Bools: w.bools((i.number & 1) != 0, (i.number & 2) != 0, (i.number & 4) != 0); break;
        case Item::Quantized: w.quantized(i.real, i.lo, i.hi, 1 + i.count % 24); break;
        case Item::Vec: w.vec3_mm(i.vec, i.origin); break;
        case Item::Quat32: w.quat32(i.quat); break;
        case Item::Quat48: w.quat48(i.quat); break;
        case Item::Raw: w.raw(i.bytes()); break;
        case Item::Blob: w.blob(i.bytes(), kMaxText); break;
        case Item::Str: w.str(i.text, kMaxText); break;
        case Item::Count: break;
    }
}

/// Reads the item back; false if the value is not what was written (or not close enough).
bool read(Reader& r, const Item& i) {
    auto same = [](Bytes a, Bytes b) { return std::equal(a.begin(), a.end(), b.begin(), b.end()); };
    switch (i.kind) {
        case Item::U8: return r.u8() == u8(i.number);
        case Item::U16: return r.u16() == u16(i.number);
        case Item::U32: return r.u32() == u32(i.number);
        case Item::U64: return r.u64() == i.number;
        case Item::I8: return r.i8() == i8(i.number);
        case Item::I16: return r.i16() == i16(i.number);
        case Item::I32: return r.i32() == i32(i.number);
        case Item::I64: return r.i64() == i64(i.number);
        case Item::F16: {
            const float back = r.f16();
            const float size = std::fabs(i.real);
            if (size >= 65520.0f) return std::isinf(back) && (back > 0) == (i.real > 0);
            return std::fabs(back - i.real) <= std::max(size * 0x1p-11f, 0x1p-25f);
        }
        case Item::F32: return r.f32() == i.real;
        case Item::F64: return r.f64() == double(i.real) / 3;
        case Item::Varint: return r.varint() == i.number;
        case Item::Zigzag: return r.zigzag() == i64(i.number) - 1000;
        case Item::Bit: return r.bit() == ((i.number & 1) != 0);
        case Item::Bits: return r.bits(i.count) == (i.count == 64 ? i.number : i.number & ((1ull << i.count) - 1));
        case Item::Bools: {
            bool a, b, c;
            r.bools(a, b, c);
            return a == ((i.number & 1) != 0) && b == ((i.number & 2) != 0) && c == ((i.number & 4) != 0);
        }
        case Item::Quantized: {
            const int bits = 1 + i.count % 24;
            const float back = r.quantized(i.lo, i.hi, bits);
            const double wanted = std::min(std::max(i.real, i.lo), i.hi);
            const double error = (double(i.hi) - i.lo) / double((1u << bits) - 1) / 2;
            return std::fabs(back - wanted) <= error * 1.0001 + (std::fabs(i.lo) + std::fabs(i.hi)) * 1.2e-7;
        }
        case Item::Vec: {
            const Vec3 back = r.vec3_mm(i.origin);
            auto close = [](float a, float b) { return std::fabs(double(a) - b) <= 0.0005 + std::fabs(double(b)) * 1.2e-7 + 1e-9; };
            return close(back.x, i.vec.x) && close(back.y, i.vec.y) && close(back.z, i.vec.z);
        }
        case Item::Quat32: return angle_degrees(r.quat32(), i.quat) <= 0.3;
        case Item::Quat48: return angle_degrees(r.quat48(), i.quat) <= 0.01;
        case Item::Raw: return same(r.raw(i.text.size()), i.bytes());
        case Item::Blob: return same(r.blob(kMaxText), i.bytes());
        case Item::Str: return r.str(kMaxText) == i.text;
        case Item::Count: break;
    }
    return false;
}

TEST(Bytes_EverythingComesBack_AndEveryCutFails) {
    Random random(1);
    int items = 0, cuts = 0;
    for (int round = 0; round < 3000; round++) {
        std::vector<Item> message(size_t(1 + random.below(12)));
        for (Item& i : message) i = random_item(random);
        std::vector<u8> grown;
        Writer w(grown);
        for (const Item& i : message) write(w, i);
        REQUIRE(w.ok());
        REQUIRE(w.size() == grown.size());

        Reader r{Bytes(grown)};
        for (const Item& i : message) {
            CHECK_MSG(read(r, i) && r.ok(), "round %d, item kind %d", round, int(i.kind));
            items++;
        }
        CHECK(r.done());

        // The same message in memory of exactly the right size, and in one byte less.
        std::vector<u8> fixed(grown.size());
        Writer exact{std::span<u8>(fixed)};
        for (const Item& i : message) write(exact, i);
        CHECK(exact.ok() && fixed == grown);
        if (!fixed.empty()) {
            Writer tight{std::span<u8>(fixed.data(), fixed.size() - 1)};
            for (const Item& i : message) write(tight, i);
            CHECK(!tight.ok());
        }

        for (size_t n = 0; n < grown.size(); n++) {
            // A block of exactly n bytes, so that the address sanitizer sees a read past the end.
            std::unique_ptr<u8[]> cut(new u8[n]);
            std::copy(grown.begin(), grown.begin() + std::ptrdiff_t(n), cut.get());
            Reader c{Bytes(cut.get(), n)};
            for (const Item& i : message) read(c, i);
            CHECK_MSG(!c.ok(), "round %d: cut to %d of %d bytes and still ok", round, int(n), int(grown.size()));
            cuts++;
        }
    }
    CHECK(items > 15000 && cuts > 50000);
}

TEST(Bytes_RandomInputNeverBreaksTheReader) {
    Random random(2);
    for (int round = 0; round < 20000; round++) {
        const size_t size = size_t(random.below(40));
        std::unique_ptr<u8[]> junk(new u8[size]);
        for (size_t i = 0; i < size; i++) junk[i] = u8(random.next());
        Reader r{Bytes(junk.get(), size)};
        for (int i = 0; i < 20; i++) {
            const Item item = random_item(random);
            read(r, item);
            CHECK(finite(r.quat32()) && finite(r.quat48()));
            const float q = r.quantized(-1, 1, 7);
            CHECK(q >= -1 && q <= 1);
            CHECK(finite(r.vec3_mm({1, 2, 3})));
        }
    }
}

TEST(Bytes_FailureIsSticky) {
    const u8 three[] = {1, 2, 3};
    Reader r{Bytes(three)};
    CHECK_EQ(r.u16(), 0x0201);
    CHECK_EQ(r.u32(), 0u);
    CHECK(!r.ok());
    CHECK_EQ(int(r.u8()), 0);  // there is a byte, but the message is already bad
    CHECK(!r.ok());
    CHECK_EQ(r.remaining(), 0u);

    u8 memory[3];
    Writer w{std::span<u8>(memory)};
    w.u16(1);
    w.u32(2);
    w.u8(3);
    CHECK(!w.ok());
    CHECK_EQ(w.size(), 2u);
}

TEST(Bytes_Layout) {
    std::vector<u8> out;
    Writer w(out);
    w.u16(0x1234);
    w.u32(0x89ABCDEF);
    w.varint(300);
    w.zigzag(-1);
    w.bits(0b101, 3);
    w.bools(true, false, true);
    w.u8(0xAA);  // starts at the next whole byte
    w.str("hi", 10);
    CHECK((out == std::vector<u8>{0x34, 0x12, 0xEF, 0xCD, 0xAB, 0x89, 0xAC, 0x02, 0x01, 0b101101, 0xAA, 2, 'h', 'i'}));
}

TEST(Bytes_GrowingWriterAppendsAndObeysItsLimit) {
    std::vector<u8> out{9, 9};
    Writer w(out, 4);
    w.u8(1);
    CHECK_EQ(w.room(), 3u);
    w.u16(2);
    w.u16(3);
    CHECK(!w.ok());
    CHECK((out == std::vector<u8>{9, 9, 1, 2, 0}));
    CHECK_EQ(w.bytes().size(), 3u);
}

TEST(Bytes_RewindForgetsWhatDidNotFit) {
    u8 memory[4];
    Writer w{std::span<u8>(memory)};
    w.bits(0b011, 3);
    const Writer::Mark mark = w.mark();
    w.bits(0b11111, 5);
    w.u32(7);
    CHECK(!w.ok());
    w.rewind(mark);
    CHECK(w.ok());
    w.bits(0b00100, 5);
    w.u16(0xBEEF);
    CHECK(w.ok());
    Reader r(w.bytes());
    CHECK_EQ(r.bits(3), 0b011u);
    CHECK_EQ(r.bits(5), 0b00100u);
    CHECK_EQ(r.u16(), 0xBEEF);
    CHECK(r.done());
}

TEST(Bytes_PatchedCount) {
    std::vector<u8> out;
    Writer w(out);
    w.u8(5);
    const Writer::Mark at = w.mark();
    w.u16(0);
    for (int i = 0; i < 3; i++) w.u8(u8(i));
    w.patch_u16(at, 3);
    Reader r{Bytes(out)};
    CHECK_EQ(int(r.u8()), 5);
    CHECK_EQ(int(r.u16()), 3);
    w.patch_u16(w.mark(), 1);  // nothing was written there
    CHECK(!w.ok());
}

TEST(Bytes_LimitsHoldOnBothSides) {
    std::vector<u8> out;
    Writer w(out);
    w.str("12345678", 8);
    CHECK_EQ(Reader{Bytes(out)}.str(8).size(), 8u);
    Reader strict{Bytes(out)};
    CHECK(strict.str(7).empty());
    CHECK(!strict.ok());
    Reader many{Bytes(out)};
    CHECK_EQ(many.count(7), 0u);
    CHECK(!many.ok());
    const u8 nine[9] = {};
    w.blob(Bytes(nine), 8);
    CHECK(!w.ok());

    enum class Colour : u8 { Red, Green, Blue };
    const u8 values[] = {2, 3};
    Reader e{Bytes(values)};
    CHECK(e.enumeration(Colour::Blue) == Colour::Blue);
    e.enumeration(Colour::Blue);
    CHECK(!e.ok());
}

TEST(Bytes_TextIsCutBetweenCharacters) {
    const std::string text = "ab\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80";  // a b é € and an emoji
    const size_t expected[] = {0, 1, 2, 2, 4, 4, 4, 7, 7, 7, 7, 11, 11};
    for (size_t max = 0; max < std::size(expected); max++) {
        std::vector<u8> out;
        Writer w(out);
        w.str(text, max);
        CHECK(w.ok());
        CHECK_EQ(Reader{Bytes(out)}.str(max).size(), expected[max]);
    }
    CHECK_EQ(utf8_prefix("\x80\x80\x80\x80\x80\x80", 4), 1u);  // not UTF-8 at all: never cut back far
}

TEST(Bytes_VarintHasOneForm) {
    const std::vector<u8> padded{0x80, 0x00}, too_long(11, 0x80), too_big{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x02};
    for (const auto& bad : {padded, too_long, too_big}) {
        Reader r{Bytes(bad)};
        r.varint();
        CHECK(!r.ok());
    }
    std::vector<u8> out;
    Writer w(out);
    w.varint(~0ull);
    CHECK_EQ(out.size(), 10u);
    CHECK_EQ(Reader{Bytes(out)}.varint(), ~0ull);
}

TEST(Bytes_HalfFloat) {
    for (u32 h = 0; h < 0x10000; h++) {
        const float v = from_half(u16(h));
        if (std::isnan(v)) CHECK(std::isnan(from_half(to_half(v))));
        else CHECK_EQ(int(to_half(v)), int(h));
    }
    CHECK_EQ(from_half(to_half(1.0f)), 1.0f);
    CHECK_EQ(from_half(to_half(65504.0f)), 65504.0f);
    CHECK_EQ(from_half(to_half(65519.0f)), 65504.0f);
    CHECK(std::isinf(from_half(to_half(65520.0f))));
    CHECK_EQ(from_half(to_half(0x1p-24f)), 0x1p-24f);
    CHECK_EQ(from_half(to_half(0x1p-25f)), 0.0f);
    CHECK_EQ(from_half(to_half(1.0f + 0x1p-11f)), 1.0f);  // half way: to the even neighbour
    CHECK_EQ(from_half(to_half(1.0f + 0x1.8p-10f)), 1.0f + 0x1p-9f);
}

TEST(Bytes_SpecialValuesAreHarmless) {
    const float nan = std::nanf(""), inf = INFINITY;
    CHECK_EQ(dequantize(quantize(nan, -2, 5, 8), -2, 5, 8), -2.0f);
    CHECK_EQ(dequantize(quantize(inf, -2, 5, 8), -2, 5, 8), 5.0f);
    CHECK_EQ(dequantize(quantize(-inf, -2, 5, 8), -2, 5, 8), -2.0f);
    CHECK_EQ(quantize(5, -2, 5, 8), 255u);
    for (Quat bad : {Quat{nan, 0, 0, 1}, Quat{0, 0, 0, 0}, Quat{inf, 0, 0, 0}, Quat{1e30f, 0, 0, 1e30f}}) {
        CHECK(unpack_quat32(pack_quat32(bad)) == Quat{});
        CHECK(unpack_quat48(pack_quat48(bad)) == Quat{});
    }
    std::vector<u8> out;
    Writer w(out);
    w.vec3_mm({nan, inf, 2}, {1, 1, 1});
    w.vec3_mm({1e12f, 0, 0}, {});
    Reader r{Bytes(out)};
    CHECK((r.vec3_mm({1, 1, 1}) == Vec3{1, 1, 2}));
    const Vec3 far_away = r.vec3_mm({});
    CHECK_IN_RANGE(far_away.x, 536000, 537000);  // moved to the edge
    CHECK(r.done());
}

TEST(Bytes_ExactRotations) {
    const float h = std::sqrt(0.5f);
    const Quat exact[] = {{0, 0, 0, 1}, {1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
    for (Quat q : exact) {
        CHECK(unpack_quat32(pack_quat32(q)) == q);
        CHECK(unpack_quat48(pack_quat48(q)) == q);
        const Quat other_sign{-q.x, -q.y, -q.z, -q.w};
        CHECK(unpack_quat32(pack_quat32(other_sign)) == q);
    }
    CHECK(angle_degrees(unpack_quat32(pack_quat32({0, h, 0, h})), {0, h, 0, h}) < 0.02);
}

TEST(Bytes_WorstRotationErrors) {
    Random random(3);
    double worst32 = 0, worst48 = 0;
    for (int i = 0; i < 300000; i++) {
        const Quat q = random_rotation(random);
        worst32 = std::max(worst32, angle_degrees(unpack_quat32(pack_quat32(q)), q));
        worst48 = std::max(worst48, angle_degrees(unpack_quat48(pack_quat48(q)), q));
    }
    CHECK_IN_RANGE(worst32, 0.1, 0.3);
    CHECK_IN_RANGE(worst48, 0.003, 0.01);
}

TEST(Bytes_PositionSizes) {
    const struct {
        float reach;
        size_t bits;
    } cases[] = {{1.0f, 38}, {8.19f, 47}, {65.5f, 56}};
    for (auto c : cases) {
        std::vector<u8> out;
        Writer w(out);
        w.vec3_mm({c.reach, -c.reach, 0}, {});
        CHECK_EQ(out.size(), (c.bits + 7) / 8);
    }
}

TEST(Hash_KnownValues) {
    auto of = [](std::string_view s, u64 seed = 0) { return hash64({reinterpret_cast<const u8*>(s.data()), s.size()}, seed); };
    CHECK_EQ(of(""), 0xEF46DB3751D8E999ull);
    CHECK_EQ(of("a"), 0xD24EC4F1A98C6E5Bull);
    CHECK_EQ(of("abc"), 0x44BC2CF5AD770999ull);
    CHECK_EQ(of("Nobody inspects the spammish repetition"), 0xFBCEA83C8A378BF1ull);
    CHECK_EQ(of("xxhash", 20141025), 0xB559B98D844E0635ull);
}

TEST(Hash_EveryBitCounts) {
    std::vector<u8> data(100);
    Random random(4);
    for (u8& b : data) b = u8(random.next());
    for (size_t size : {1u, 3u, 7u, 8u, 31u, 32u, 33u, 100u}) {
        const Bytes whole(data.data(), size);
        const u64 before = hash64(whole);
        for (size_t bit = 0; bit < size * 8; bit++) {
            data[bit / 8] ^= u8(1u << (bit % 8));
            const int changed = std::popcount(before ^ hash64(whole));
            CHECK_MSG(changed > 8 && changed < 56, "size %d bit %d: %d bits changed", int(size), int(bit), changed);
            data[bit / 8] ^= u8(1u << (bit % 8));
        }
    }
}

TEST(Hash_DigestKeepsOrderAndZeros) {
    CHECK(Digest().add(u64(1)).add(u64(2)).value() != Digest().add(u64(2)).add(u64(1)).value());
    CHECK(Digest().add(u64(0)).value() != Digest().value());
    CHECK(Digest().add(u64(0)).add(u64(0)).value() != Digest().add(u64(0)).value());
    static_assert(Digest().add(7).value() != 0);
}

}  // namespace
