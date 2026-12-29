// Reference ids in an order that is the same on every machine, so that a number can stand for one of them.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "base/types.hpp"

namespace coop::content {

/// It comes with the game itself, which is the same for everybody with this build. False: it is out of a pack that some have beside it, those who have ordered the game early for example, or
/// it is no reference at all. What stands before the path is the name of the pack.
bool of_the_game(std::string_view id);

class RefTable {
public:
    RefTable() = default;
    /// The most there can be: fields have 14 bits for one. The game has 845.
    static constexpr size_t kMost = 0x3FFF;
    /// `ids` in any order. One that is there twice counts once. Only those of_the_game() have a number: so it is the same on every machine, whatever else one of them has.
    explicit RefTable(std::vector<std::string> ids);

    int size() const { return int(ids_.size()); }
    /// The same for the same ids; 0 for none.
    u64 hash() const { return hash_; }
    /// 0xFFFF: not in the table.
    u16 find(std::string_view id) const;
    /// Empty for a number that is not in the table.
    std::string_view at(u16 number) const { return number < ids_.size() ? std::string_view(ids_[number]) : std::string_view(); }

private:
    std::vector<std::string> ids_;
    u64 hash_ = 0;
};

}  // namespace coop::content
