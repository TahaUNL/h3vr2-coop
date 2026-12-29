// Writing and reading binary messages. A Reader makes the same calls as the Writer did, in the same
// order.
//
// Failure is sticky: after the first write that does not fit, or the first read of something that is
// not there, ok() is false, writes do nothing and reads return zero. One check at the end of the
// message is enough. A Reader never touches memory outside its bytes.
//
// Numbers are little-endian. bit(), bits(), bools(), quantized(), vec3_mm(), quat32() and quat48()
// share bytes with their neighbours, lowest bit first; everything else starts at a whole byte.
#pragma once

#include <bit>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "base/math.hpp"
#include "base/types.hpp"

namespace coop {

// What the packed formats do to a value, usable without a message (to see whether it changed).
// Not-a-number and infinity never come out of them: they count as `lo`, the origin, no rotation.

/// The number 0 … 2^bits - 1 (1 to 24 bits) nearest to `v` in [lo, hi]. Values outside are moved to
/// the nearer end. Off by at most half a step, (hi - lo) / (2^bits - 1) / 2.
u32 quantize(float v, float lo, float hi, int bits);
float dequantize(u32 q, float lo, float hi, int bits);

/// Unit quaternion as its three smaller components: 32 bits, off by at most 0.3 degrees, or 48
/// bits, off by at most 0.01 degrees. No rotation and half turns about the axes stay exact.
u32 pack_quat32(Quat q);
Quat unpack_quat32(u32 packed);
u64 pack_quat48(Quat q);
Quat unpack_quat48(u64 packed);

/// Half precision: 11 significant bits, up to 65504, steps of 6e-8 near zero.
u16 to_half(float v);
float from_half(u16 h);

class Writer {
public:
    /// Writes into `memory`.
    explicit Writer(std::span<std::uint8_t> memory) : data_(memory.data()), limit_(memory.size()) {}
    /// Appends to `buffer`, at most `limit` bytes. A buffer that is used again keeps its memory.
    explicit Writer(std::vector<std::uint8_t>& buffer, size_t limit = size_t(-1))
        : grow_(&buffer), start_(buffer.size()), limit_(limit) {}

    bool ok() const { return ok_; }
    size_t size() const { return size_; }
    size_t room() const { return limit_ - size_; }
    /// What was written. Growing buffer: valid until the next write.
    Bytes bytes() const { return {data_, size_}; }

    struct Mark {
        size_t size;
        int bit;
        bool ok;
    };
    Mark mark() const { return {size_, bit_, ok_}; }
    /// Forgets everything written since `mark`, a failure included.
    void rewind(Mark mark);

    void u8(std::uint8_t v) { fixed(v); }
    void u16(std::uint16_t v) { fixed(v); }
    void u32(std::uint32_t v) { fixed(v); }
    void u64(std::uint64_t v) { fixed(v); }
    void i8(std::int8_t v) { fixed(std::uint8_t(v)); }
    void i16(std::int16_t v) { fixed(std::uint16_t(v)); }
    void i32(std::int32_t v) { fixed(std::uint32_t(v)); }
    void i64(std::int64_t v) { fixed(std::uint64_t(v)); }
    void f16(float v) { fixed(to_half(v)); }
    void f32(float v) { fixed(std::bit_cast<std::uint32_t>(v)); }
    void f64(double v) { fixed(std::bit_cast<std::uint64_t>(v)); }
    /// 1 byte below 128, 2 below 16384, … 10 at most.
    void varint(std::uint64_t v);
    /// Signed varint, short for small numbers of either sign.
    void zigzag(std::int64_t v) { varint((std::uint64_t(v) << 1) ^ std::uint64_t(v >> 63)); }

    void bit(bool v) { bits(v, 1); }
    /// The lowest `count` bits of `v`, 0 to 64.
    void bits(std::uint64_t v, int count);
    template <class... B>
    void bools(B... v) {
        (bit(v), ...);
    }
    void quantized(float v, float lo, float hi, int count) { bits(quantize(v, lo, hi, count), count); }
    /// Millimetres from `origin`, which the reader must know exactly. Off by at most half a millimetre
    /// per axis (plus what a float can hold there), up to 500 km. 5 bits plus three times as many as the
    /// largest axis needs: 38 bits within 1 m, 47 within 8 m, 56 within 65 m.
    void vec3_mm(Vec3 v, Vec3 origin);
    void quat32(Quat q) { bits(pack_quat32(q), 32); }
    void quat48(Quat q) { bits(pack_quat48(q), 48); }

    /// Bytes without a length.
    void raw(Bytes v);
    /// Length and bytes. More than `max` is a failure.
    void blob(Bytes v, size_t max);
    /// Length and text. Text longer than `max` bytes is cut at a character boundary.
    void str(std::string_view v, size_t max);

    /// Overwrites a u16 that was written at `at`, for a count that is known only afterwards.
    void patch_u16(Mark at, std::uint16_t v);

private:
    std::uint8_t* take(size_t n);
    template <class T>
    void fixed(T v) {
        if (std::uint8_t* p = take(sizeof v))
            for (size_t i = 0; i < sizeof v; i++) p[i] = std::uint8_t(v >> (8 * i));
    }

    std::uint8_t* data_ = nullptr;
    std::vector<std::uint8_t>* grow_ = nullptr;
    size_t start_ = 0;
    size_t limit_;
    size_t size_ = 0;
    int bit_ = 0;  // bits used in the last byte, 0 when it is full
    bool ok_ = true;
};

class Reader {
public:
    Reader() = default;
    explicit Reader(Bytes data) : data_(data) {}

    bool ok() const { return ok_; }
    /// The whole message was read, and nothing is left over.
    bool done() const { return ok_ && at_ == data_.size(); }
    size_t remaining() const { return ok_ ? data_.size() - at_ : 0; }
    /// For values the caller finds impossible.
    void fail() { ok_ = false; }

    std::uint8_t u8() { return fixed<std::uint8_t>(); }
    std::uint16_t u16() { return fixed<std::uint16_t>(); }
    std::uint32_t u32() { return fixed<std::uint32_t>(); }
    std::uint64_t u64() { return fixed<std::uint64_t>(); }
    std::int8_t i8() { return std::int8_t(u8()); }
    std::int16_t i16() { return std::int16_t(u16()); }
    std::int32_t i32() { return std::int32_t(u32()); }
    std::int64_t i64() { return std::int64_t(u64()); }
    float f16() { return from_half(u16()); }
    float f32() { return std::bit_cast<float>(u32()); }
    double f64() { return std::bit_cast<double>(u64()); }
    /// Fails on anything but the shortest form.
    std::uint64_t varint();
    std::int64_t zigzag() {
        std::uint64_t v = varint();
        return std::int64_t(v >> 1) ^ -std::int64_t(v & 1);
    }
    /// A varint that must not be larger than `max`: for counts, before a loop or an allocation.
    size_t count(size_t max);
    /// A u8 that must not be larger than `last`.
    template <class E>
    E enumeration(E last) {
        std::uint8_t v = u8();
        if (v > std::uint8_t(last)) fail();
        return ok_ ? E(v) : E{};
    }

    bool bit() { return bits(1) != 0; }
    std::uint64_t bits(int count);
    template <class... B>
    void bools(B&... v) {
        ((v = bit()), ...);
    }
    float quantized(float lo, float hi, int count) {
        std::uint32_t q = std::uint32_t(bits(count));
        return ok_ ? dequantize(q, lo, hi, count) : 0.0f;
    }
    Vec3 vec3_mm(Vec3 origin);
    Quat quat32() {
        std::uint32_t packed = std::uint32_t(bits(32));
        return ok_ ? unpack_quat32(packed) : Quat{};
    }
    Quat quat48() {
        std::uint64_t packed = bits(48);
        return ok_ ? unpack_quat48(packed) : Quat{};
    }

    // These return a view into the message, not a copy.
    Bytes raw(size_t n);
    Bytes rest() { return raw(remaining()); }
    Bytes blob(size_t max) { return raw(count(max)); }
    /// The bytes as they came: not checked to be valid UTF-8.
    std::string_view str(size_t max) {
        Bytes b = blob(max);
        return {reinterpret_cast<const char*>(b.data()), b.size()};
    }

private:
    const std::uint8_t* take(size_t n);
    template <class T>
    T fixed() {
        const std::uint8_t* p = take(sizeof(T));
        std::uint64_t v = 0;
        for (size_t i = 0; p && i < sizeof(T); i++) v |= std::uint64_t(p[i]) << (8 * i);
        return T(v);
    }

    Bytes data_;
    size_t at_ = 0;
    int bit_ = 0;  // bits read from the byte before at_, 0 when it is used up
    bool ok_ = true;
};

/// Length of the longest start of `text` that has at most `max` bytes and does not cut a UTF-8
/// character in two.
size_t utf8_prefix(std::string_view text, size_t max);

}  // namespace coop
