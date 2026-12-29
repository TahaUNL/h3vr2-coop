#include "base/pack.hpp"

#include <algorithm>
#include <cstring>

#include "base/bytes.hpp"
#include "base/hash.hpp"
#include "base/mutation.hpp"

// Format: length of the data (varint), 16 bits of its hash, then sequences until the length is
// reached. A sequence is one byte with two 4-bit lengths (new bytes, repeated bytes - 4; 15 means that
// more length bytes follow, each up to 255, the last one below 255), the new bytes, and how far back the
// repeated ones start (2 bytes, reaching into the dictionary). The last sequence has no repetition.

namespace coop {
namespace {

constexpr size_t kShortest = 4;       // bytes worth repeating
constexpr size_t kFarthest = 65535;
constexpr size_t kDictionary = 32768;
constexpr int kTries = 48;            // candidates looked at per position

u32 read32(const u8* p) {
    u32 v;
    std::memcpy(&v, p, 4);
    return v;
}

Bytes tail(Bytes b, size_t n) { return b.size() > n ? b.last(n) : b; }

void write_length(std::vector<u8>& out, size_t rest) {
    for (; rest >= 255; rest -= 255) out.push_back(255);
    out.push_back(u8(rest));
}

void write_sequence(std::vector<u8>& out, Bytes fresh, size_t distance, size_t repeated) {
    const size_t more = repeated ? repeated - kShortest : 0;
    out.push_back(u8(std::min<size_t>(fresh.size(), 15) << 4 | std::min<size_t>(more, 15)));
    if (fresh.size() >= 15) write_length(out, fresh.size() - 15);
    out.insert(out.end(), fresh.begin(), fresh.end());
    if (!repeated) return;
    out.push_back(u8(distance));
    out.push_back(u8(distance >> 8));
    if (more >= 15) write_length(out, more - 15);
}

bool read_length(Reader& in, size_t& length) {
    for (;;) {
        const u8 b = in.u8();
        if (!in.ok()) return false;
        length += b;
        if (b < 255) return true;
    }
}

}  // namespace

Packer::Packer(Bytes dictionary) : dictionary_(tail(dictionary, kDictionary)) {}

void Packer::insert(size_t at) {
    i32& head = head_[(read32(&text_[at]) * 2654435761u) >> (32 - kHashBits)];
    prev_[at] = head;
    head = i32(at);
}

void Packer::pack(Bytes data, std::vector<u8>& out) {
    text_.assign(dictionary_.begin(), dictionary_.end());
    text_.insert(text_.end(), data.begin(), data.end());
    head_.assign(size_t(1) << kHashBits, -1);
    prev_.resize(text_.size());

    Writer w(out);
    w.varint(data.size());
    w.u16(u16(hash64(data)));

    const size_t end = text_.size();
    size_t at = dictionary_.size(), fresh = at;
    for (size_t i = 0; i + kShortest <= at; i++) insert(i);

    while (at + kShortest <= end) {
        size_t best = 0, distance = 0;
        const u32 here = read32(&text_[at]);
        i32 candidate = head_[(here * 2654435761u) >> (32 - kHashBits)];
        for (int tries = kTries; candidate >= 0 && tries > 0 && at - size_t(candidate) <= kFarthest; tries--, candidate = prev_[size_t(candidate)]) {
            const u8* a = &text_[size_t(candidate)];
            const u8* b = &text_[at];
            if (read32(a) != here || (best && a[best] != b[best])) continue;
            size_t n = kShortest;
            while (at + n < end && a[n] == b[n]) n++;
            if (n > best) best = n, distance = at - size_t(candidate);
            if (at + best == end) break;
        }
        if (!best) {
            insert(at++);
            continue;
        }
        write_sequence(out, Bytes(text_).subspan(fresh, at - fresh), distance, best);
        for (const size_t next = at + best; at < next; at++)
            if (at + kShortest <= end) insert(at);
        fresh = at;
    }
    if (fresh < end || data.empty()) write_sequence(out, Bytes(text_).subspan(fresh, end - fresh), 0, 0);
}

bool unpack(Bytes packed, Bytes dictionary, size_t max_size, std::vector<u8>& out) {
    dictionary = tail(dictionary, kDictionary);
    const size_t start = out.size();
    auto damaged = [&] {
        out.resize(start);
        return false;
    };

    Reader in(packed);
    const size_t size = in.count(max_size);
    const u16 check = in.u16();
    if (!in.ok()) return false;
    // A sequence of 3 bytes and n length bytes makes at most 19 + 255 n bytes: a short message cannot
    // ask for a large piece of memory.
    if (size > (packed.size() + 1) * 255) return false;
    out.reserve(start + size);

    for (size_t made = 0;; made = out.size() - start) {
        const u8 token = in.u8();
        size_t fresh = token >> 4;
        if (fresh == 15 && !read_length(in, fresh)) return damaged();
        if (fresh > size - made) return damaged();
        const Bytes bytes = in.raw(fresh);
        if (!in.ok()) return damaged();
        out.insert(out.end(), bytes.begin(), bytes.end());
        made += fresh;
        if (made == size) {
            if (token & 15) return damaged();
            break;
        }

        const size_t distance = in.u16();
        size_t repeated = (token & 15) + kShortest;
        if ((token & 15) == 15 && !read_length(in, repeated)) return damaged();
        if (!in.ok() || distance == 0 || distance > made + dictionary.size() || repeated > size - made) return damaged();
        for (size_t i = 0; i < repeated; i++) {
            const size_t have = out.size() - start;
            out.push_back(distance > have ? dictionary[dictionary.size() - (distance - have)] : out[out.size() - distance]);
        }
        if (made + repeated == size) break;
    }
    if (!in.done()) return damaged();
    if (!COOP_MUT("pack_unchecked") && u16(hash64(Bytes(out).subspan(start))) != check) return damaged();
    return true;
}

}  // namespace coop
