#pragma once

#include <array>
#include <cstddef>

namespace coop::run {

/// A short list without memory of its own.
template <class T, size_t kMost>
struct Few {
    std::array<T, kMost> items{};
    size_t count = 0;

    bool add(const T& item) {
        if (count == kMost) return false;
        items[count++] = item;
        return true;
    }
    void remove(size_t at) {
        for (; at + 1 < count; at++) items[at] = items[at + 1];
        items[--count] = T{};
    }
    T* begin() { return items.data(); }
    T* end() { return items.data() + count; }
    const T* begin() const { return items.data(); }
    const T* end() const { return items.data() + count; }
    friend bool operator==(const Few&, const Few&) = default;
};

}  // namespace coop::run
