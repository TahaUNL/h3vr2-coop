// Numbers out of a font file, with the highest byte first. What is not there is zero, and from then on the file is broken. It is read in pieces: a headset
// has some two hundred font files, and all of them are looked at in one frame.
#pragma once

#include <algorithm>
#include <array>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "base/types.hpp"

namespace coop::letters {

class FontReader {
public:
    explicit FontReader(const std::string& path) : file_(std::fopen(path.c_str(), "rb"), [](std::FILE* f) { f ? std::fclose(f) : 0; }) {}
    /// It is there, and whole as far as somebody has read in it.
    explicit operator bool() const { return file_ && !broken_; }

    /// From here on so many bytes will be asked for: in one piece.
    void ahead(u64 at, size_t size) {
        piece_.resize(size);
        begin_ = at;
        const bool there = file_ && !std::fseek(file_.get(), long(at), SEEK_SET);
        piece_.resize(there ? std::fread(piece_.data(), 1, size, file_.get()) : 0);
    }

    template <size_t N>
    std::array<u8, N> bytes(u64 at) {
        std::array<u8, N> b{};
        if (at < begin_ || at + N > begin_ + piece_.size()) ahead(at, std::max<size_t>(N, 512));
        if (at + N > begin_ + piece_.size()) broken_ = true;
        else std::copy_n(piece_.begin() + ptrdiff_t(at - begin_), N, b.begin());
        return b;
    }
    u16 half(u64 at) {
        const auto b = bytes<2>(at);
        return u16(b[0] << 8 | b[1]);
    }
    u32 word(u64 at) {
        const auto b = bytes<4>(at);
        return u32(b[0]) << 24 | u32(b[1]) << 16 | u32(b[2]) << 8 | b[3];
    }

private:
    std::unique_ptr<std::FILE, void (*)(std::FILE*)> file_;
    std::vector<u8> piece_;
    u64 begin_ = 0;
    bool broken_ = false;
};

/// Four letters as fonts have them for the names of their parts.
constexpr u32 tag(const char (&t)[5]) { return u32(u8(t[0])) << 24 | u32(u8(t[1])) << 16 | u32(u8(t[2])) << 8 | u8(t[3]); }

}  // namespace coop::letters
