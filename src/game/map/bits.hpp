// A set of the places of a level, as bits. It has room for more than any level has, and no memory of its own.
#pragma once

#include <array>
#include <bit>

#include "base/types.hpp"

namespace coop::map {

class Bits {
public:
    static constexpr int kMost = 1024;

    bool has(int i) const { return words_[size_t(i) / 64] >> (i % 64) & 1; }
    void add(int i) { words_[size_t(i) / 64] |= u64(1) << (i % 64); }

    bool any() const {
        for (const u64 w : words_)
            if (w) return true;
        return false;
    }
    int count() const {
        int n = 0;
        for (const u64 w : words_) n += std::popcount(w);
        return n;
    }
    /// Eight of them, from number 8 * i on.
    u8 byte(int i) const { return u8(words_[size_t(i) / 8] >> (i % 8 * 8)); }
    void add_byte(int i, u8 eight) { words_[size_t(i) / 8] |= u64(eight) << (i % 8 * 8); }

    Bits& operator|=(const Bits& b) {
        for (size_t i = 0; i < words_.size(); i++) words_[i] |= b.words_[i];
        return *this;
    }
    friend Bits operator|(Bits a, const Bits& b) { return a |= b; }
    /// What is in `a` and not in `b`.
    friend Bits operator-(Bits a, const Bits& b) {
        for (size_t i = 0; i < a.words_.size(); i++) a.words_[i] &= ~b.words_[i];
        return a;
    }
    friend bool operator==(const Bits&, const Bits&) = default;

private:
    std::array<u64, size_t(kMost / 64)> words_{};
};

}  // namespace coop::map
