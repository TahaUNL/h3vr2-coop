#include "base/hash.hpp"

#include <bit>

namespace coop {

namespace {

constexpr u64 kPrime1 = 0x9E3779B185EBCA87ull;
constexpr u64 kPrime2 = 0xC2B2AE3D27D4EB4Full;
constexpr u64 kPrime3 = 0x165667B19E3779F9ull;
constexpr u64 kPrime4 = 0x85EBCA77C2B2AE63ull;
constexpr u64 kPrime5 = 0x27D4EB2F165667C5ull;

u64 load32(const u8* p) { return u64(p[0]) | u64(p[1]) << 8 | u64(p[2]) << 16 | u64(p[3]) << 24; }
u64 load64(const u8* p) { return load32(p) | load32(p + 4) << 32; }

u64 stir(u64 lane, u64 input) { return std::rotl(lane + input * kPrime2, 31) * kPrime1; }
u64 merge(u64 hash, u64 lane) { return (hash ^ stir(0, lane)) * kPrime1 + kPrime4; }

}  // namespace

u64 hash64(Bytes data, u64 seed) {
    const u8* p = data.data();
    size_t left = data.size();
    u64 h = seed + kPrime5;
    if (left >= 32) {
        u64 a = seed + kPrime1 + kPrime2, b = seed + kPrime2, c = seed, d = seed - kPrime1;
        for (; left >= 32; p += 32, left -= 32) {
            a = stir(a, load64(p));
            b = stir(b, load64(p + 8));
            c = stir(c, load64(p + 16));
            d = stir(d, load64(p + 24));
        }
        h = std::rotl(a, 1) + std::rotl(b, 7) + std::rotl(c, 12) + std::rotl(d, 18);
        h = merge(merge(merge(merge(h, a), b), c), d);
    }
    h += u64(data.size());
    for (; left >= 8; p += 8, left -= 8) h = std::rotl(h ^ stir(0, load64(p)), 27) * kPrime1 + kPrime4;
    if (left >= 4) {
        h = std::rotl(h ^ (load32(p) * kPrime1), 23) * kPrime2 + kPrime3;
        p += 4;
        left -= 4;
    }
    for (; left > 0; p++, left--) h = std::rotl(h ^ (*p * kPrime5), 11) * kPrime1;
    h = (h ^ (h >> 33)) * kPrime2;
    h = (h ^ (h >> 29)) * kPrime3;
    return h ^ (h >> 32);
}

}  // namespace coop
