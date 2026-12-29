#include "game/puppet/crowd.hpp"

#include <algorithm>

#include "base/mutation.hpp"

namespace coop::puppet {

u32 Crowd::join(Puppet& puppet) {
    puppets_.emplace_back(++last_, &puppet);
    return last_;
}

void Crowd::leave(u32 number) {
    std::erase_if(puppets_, [number](const auto& p) { return p.first == number; });
    if (!COOP_MUT("the_dead_are_known")) forget(number);
}

void Crowd::forget(u32 number) {
    std::erase_if(parts_, [number](const auto& p) { return p.second.number == number; });
}

void Crowd::know(const void* object, u32 number, int link) {
    if (Puppet* puppet = object ? find_number(number) : nullptr) parts_[object] = {puppet, number, link};
}

Puppet* Crowd::find_number(u32 number) const {
    const auto it = std::ranges::find_if(puppets_, [number](const auto& p) { return p.first == number; });
    return it == puppets_.end() ? nullptr : it->second;
}

Puppet* Crowd::struck(u32 last) const {
    Puppet* next = nullptr;
    bool passed = last == 0;
    hits.each([&](u32 number, std::span<const Hit>) {
        if (next) return;
        if (passed) next = find_number(number);
        else passed = number == last;
    });
    return next;
}

}  // namespace coop::puppet
