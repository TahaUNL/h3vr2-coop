// What a figure wears and what it should wear.
#pragma once

#include <span>
#include <vector>

#include "base/types.hpp"

namespace coop::puppet {

/// For each piece of `wanted` the place of the same item in `worn`, or -1 when it has to be put on. Every worn piece is
/// used once: two of a kind are two pieces.
inline std::vector<int> match_clothes(std::span<const u16> worn, std::span<const u16> wanted) {
    std::vector<bool> used(worn.size());
    std::vector<int> from;
    for (const u16 item : wanted) {
        int found = -1;
        for (size_t i = 0; i < worn.size() && found < 0; i++)
            if (!used[i] && worn[i] == item) found = int(i), used[i] = true;
        from.push_back(found);
    }
    return from;
}

}  // namespace coop::puppet
