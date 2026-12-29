#include "base/bytes.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "base/mutation.hpp"

namespace coop {

// ---- packed values

u32 quantize(float v, float lo, float hi, int bits) {
    const double steps = double((1u << bits) - 1);
    double t = (double(v) - lo) / (double(hi) - lo);
    if (!(t > 0)) return 0;  // also not-a-number
    return u32(std::min(t, 1.0) * steps + 0.5);
}

float dequantize(u32 q, float lo, float hi, int bits) {
    const u32 steps = (1u << bits) - 1;
    if (q >= steps) return hi;
    return float(lo + (double(hi) - lo) * q / steps);
}

namespace {

constexpr double kSqrtHalf = 0.70710678118654752;

// An even number of steps from -sqrt(1/2) to sqrt(1/2), so that zero is one of the values.
constexpr u32 quat_steps(int bits) { return (1u << bits) - 2; }

u64 pack_quat(Quat q, int bits) {
    q = normalized(q);
    if (!finite(q) || std::fabs(dot(q, q) - 1.0f) > 1e-3f) q = {};
    const float c[4] = {q.x, q.y, q.z, q.w};
    int largest = 0;
    for (int i = 1; i < 4; i++)
        if (std::fabs(c[i]) > std::fabs(c[largest])) largest = i;
    // q and -q are the same rotation; the one with a positive largest component is sent.
    const double sign = c[largest] < 0 && !COOP_MUT("quat_loses_sign") ? -1 : 1;
    u64 packed = u64(largest);
    int at = 2;
    for (int i = 0; i < 4; i++) {
        if (i == largest) continue;
        double t = clamp01(float(sign * c[i] / kSqrtHalf * 0.5 + 0.5));
        packed |= u64(t * quat_steps(bits) + 0.5) << at;
        at += bits;
    }
    return packed;
}

Quat unpack_quat(u64 packed, int bits) {
    const u32 steps = quat_steps(bits);
    const int largest = int(packed & 3);
    double c[4] = {}, left = 1;
    int at = 2;
    for (int i = 0; i < 4; i++) {
        if (i == largest) continue;
        u32 v = std::min(u32(packed >> at) & ((1u << bits) - 1), steps);
        c[i] = (2.0 * v / steps - 1) * kSqrtHalf;
        left -= c[i] * c[i];
        at += bits;
    }
    c[largest] = std::sqrt(std::max(left, 0.0));
    return normalized(Quat{float(c[0]), float(c[1]), float(c[2]), float(c[3])});
}

}  // namespace

u32 pack_quat32(Quat q) { return u32(pack_quat(q, 10)); }
Quat unpack_quat32(u32 packed) { return unpack_quat(packed, 10); }
u64 pack_quat48(Quat q) { return pack_quat(q, 15); }
Quat unpack_quat48(u64 packed) { return unpack_quat(packed, 15); }

u16 to_half(float v) {
    const u32 f = std::bit_cast<u32>(v);
    const u32 sign = (f >> 16) & 0x8000;
    const u32 size = f & 0x7FFFFFFF;
    if (size > 0x7F800000) return u16(sign | 0x7E00);   // not a number
    if (size >= 0x477FF000) return u16(sign | 0x7C00);  // 65520 and more: infinity
    if (size < 0x33000000) return u16(sign);            // less than half of the smallest step
    u32 whole, rest, half;
    if (size < 0x38800000) {  // below 2^-14: a multiple of 2^-24
        const u32 shift = 126 - (size >> 23);
        const u32 mantissa = (size & 0x7FFFFF) | 0x800000;
        whole = mantissa >> shift;
        half = 1u << (shift - 1);
        rest = mantissa & ((1u << shift) - 1);
    } else {
        whole = (size - 0x38000000) >> 13;
        half = 0x1000;
        rest = size & 0x1FFF;
    }
    if (COOP_MUT("half_rounds_down")) rest = 0;
    if (rest > half || (rest == half && (whole & 1))) whole++;
    return u16(sign | whole);
}

float from_half(u16 h) {
    const u32 sign = u32(h & 0x8000) << 16;
    const u32 exponent = (h >> 10) & 31, mantissa = h & 0x3FF;
    if (exponent == 0) {
        float v = float(mantissa) * 0x1p-24f;
        return sign ? -v : v;
    }
    const u32 wide = exponent == 31 ? 255 : exponent + 112;
    return std::bit_cast<float>(sign | wide << 23 | mantissa << 13);
}

size_t utf8_prefix(std::string_view text, size_t max) {
    if (text.size() <= max) return text.size();
    size_t n = max;
    while (n > 0 && max - n < 3 && (u8(text[n]) & 0xC0) == 0x80) n--;
    return n;
}

// ---- Writer

std::uint8_t* Writer::take(size_t n) {
    bit_ = 0;
    if (!ok_ || n > limit_ - size_) {
        ok_ = false;
        return nullptr;
    }
    if (grow_) {
        grow_->resize(start_ + size_ + n);
        data_ = grow_->data() + start_;
    }
    std::uint8_t* p = data_ + size_;
    size_ += n;
    return p;
}

void Writer::rewind(Mark mark) {
    if (mark.size > size_) return;
    size_ = mark.size;
    bit_ = mark.bit;
    ok_ = mark.ok;
    if (grow_) grow_->resize(start_ + size_);
    if (bit_ != 0 && !COOP_MUT("rewind_keeps_bits")) data_[size_ - 1] &= std::uint8_t((1u << bit_) - 1);
}

void Writer::varint(std::uint64_t v) {
    std::uint8_t buffer[10];
    size_t n = 0;
    for (; v >= 0x80; v >>= 7) buffer[n++] = std::uint8_t(v | 0x80);
    buffer[n++] = std::uint8_t(v);
    raw({buffer, n});
}

void Writer::bits(std::uint64_t v, int count) {
    while (count > 0 && ok_) {
        if (bit_ == 0) {
            std::uint8_t* p = take(1);
            if (!p) return;
            *p = 0;
        }
        const int n = std::min(8 - bit_, count);
        data_[size_ - 1] |= std::uint8_t((v & ((1u << n) - 1)) << bit_);
        bit_ = (bit_ + n) & 7;
        v >>= n;
        count -= n;
    }
}

void Writer::vec3_mm(Vec3 v, Vec3 origin) {
    const float to[3] = {v.x, v.y, v.z}, from[3] = {origin.x, origin.y, origin.z};
    std::uint64_t mm[3];
    std::uint64_t all = 0;
    for (int i = 0; i < 3; i++) {
        double d = (double(to[i]) - from[i]) * 1000.0;
        if (!std::isfinite(d)) d = 0;
        d = std::clamp(d, -536870911.0, 536870911.0);
        std::int64_t n = COOP_MUT("vec3_cuts_off") ? std::int64_t(d) : std::llround(d);
        mm[i] = (std::uint64_t(n) << 1) ^ std::uint64_t(n >> 63);
        all |= mm[i];
    }
    const int width = std::bit_width(all);
    bits(std::uint64_t(width), 5);
    for (std::uint64_t n : mm) bits(n, width);
}

void Writer::raw(Bytes v) {
    if (std::uint8_t* p = take(v.size()); p && !v.empty()) std::memcpy(p, v.data(), v.size());
}

void Writer::blob(Bytes v, size_t max) {
    if (v.size() > max) {
        ok_ = false;
        return;
    }
    varint(v.size());
    raw(v);
}

void Writer::str(std::string_view v, size_t max) {
    const size_t n = utf8_prefix(v, max);
    blob({reinterpret_cast<const std::uint8_t*>(v.data()), n}, max);
}

void Writer::patch_u16(Mark at, std::uint16_t v) {
    if (!ok_ || at.size + 2 > size_) {
        ok_ = false;
        return;
    }
    data_[at.size] = std::uint8_t(v);
    data_[at.size + 1] = std::uint8_t(v >> 8);
}

// ---- Reader

const std::uint8_t* Reader::take(size_t n) {
    bit_ = 0;
    if (COOP_MUT("reader_forgets_failure")) ok_ = true;
    if (!ok_ || n > data_.size() - at_) {
        ok_ = false;
        return nullptr;
    }
    const std::uint8_t* p = data_.data() + at_;
    at_ += n;
    return p;
}

std::uint64_t Reader::varint() {
    std::uint64_t v = 0;
    for (int shift = 0; shift < 70; shift += 7) {
        const std::uint8_t b = u8();
        if (!ok_) return 0;
        const std::uint64_t part = b & 0x7F;
        if (shift == 63 && part > 1) break;                                 // more than 64 bits
        if (b == 0 && shift > 0 && !COOP_MUT("varint_takes_padding")) break;  // a longer form of a smaller number
        v |= part << shift;
        if (b < 0x80) return v;
    }
    fail();
    return 0;
}

size_t Reader::count(size_t max) {
    const std::uint64_t n = varint();
    if (n > max && !COOP_MUT("reader_ignores_limits")) fail();
    return ok_ ? size_t(n) : 0;
}

std::uint64_t Reader::bits(int count) {
    std::uint64_t v = 0;
    for (int got = 0; got < count;) {
        if (bit_ == 0) take(1);
        if (!ok_) return 0;
        const int n = std::min(8 - bit_, count - got);
        v |= std::uint64_t((data_[at_ - 1] >> bit_) & ((1u << n) - 1)) << got;
        bit_ = (bit_ + n) & 7;
        got += n;
    }
    return v;
}

Vec3 Reader::vec3_mm(Vec3 origin) {
    const int width = int(bits(5));
    if (width > 30) fail();
    const float from[3] = {origin.x, origin.y, origin.z};
    float to[3];
    for (int i = 0; i < 3; i++) {
        const std::uint64_t n = bits(width);
        const std::int64_t mm = std::int64_t(n >> 1) ^ -std::int64_t(n & 1);
        to[i] = float(from[i] + double(mm) * 0.001);
    }
    return ok_ ? Vec3{to[0], to[1], to[2]} : Vec3{};
}

Bytes Reader::raw(size_t n) {
    const std::uint8_t* p = take(n);
    return p ? Bytes(p, n) : Bytes();
}

}  // namespace coop
