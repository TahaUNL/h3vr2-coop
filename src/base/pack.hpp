// Makes repetitive bytes small: item states are text full of the same field names. A plain LZ77
// coder, quick enough to run in a frame, with an optional dictionary of text that both sides know.
#pragma once

#include <vector>

#include "base/types.hpp"

namespace coop {

/// Keeps its work memory, so that packing does not allocate once it is warm.
class Packer {
public:
    /// `dictionary` must stay valid and must be the same for unpack(). Only its last 32 KB count.
    explicit Packer(Bytes dictionary = {});

    /// Appends the packed form of `data` to `out`: at most data.size() + data.size() / 255 + 16 bytes.
    void pack(Bytes data, std::vector<u8>& out);

private:
    static constexpr int kHashBits = 13;
    void insert(size_t at);

    Bytes dictionary_;
    std::vector<u8> text_;     // dictionary and data in one piece
    std::vector<i32> head_;    // newest position with this hash, -1: none
    std::vector<i32> prev_;    // the one before it
};

/// Appends what was packed to `out`. False when the bytes are damaged, the dictionary is another one
/// or the result would be longer than `max_size`; `out` is then as before.
bool unpack(Bytes packed, Bytes dictionary, size_t max_size, std::vector<u8>& out);

}  // namespace coop
