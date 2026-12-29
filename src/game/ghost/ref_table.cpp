#include "game/ghost/ref_table.hpp"

#include <algorithm>

#include "base/hash.hpp"
#include "base/mutation.hpp"

namespace coop::content {

bool of_the_game(std::string_view id) { return id.starts_with("extref://footlong.base/"); }

RefTable::RefTable(std::vector<std::string> ids) : ids_(std::move(ids)) {
    if (!COOP_MUT("every_pack_is_in_the_table")) std::erase_if(ids_, [](const std::string& id) { return !of_the_game(id); });
    // By bytes: not by language, and not by the order in which the game has loaded them.
    std::sort(ids_.begin(), ids_.end());
    ids_.erase(std::unique(ids_.begin(), ids_.end()), ids_.end());
    if (ids_.size() > kMost) ids_.resize(kMost);
    if (ids_.empty()) return;
    Digest digest;
    digest.add(ids_.size());
    for (const std::string& id : ids_) digest.add(Bytes(reinterpret_cast<const u8*>(id.data()), id.size()));
    hash_ = digest.value() ? digest.value() : 1;
}

u16 RefTable::find(std::string_view id) const {
    const auto at = std::lower_bound(ids_.begin(), ids_.end(), id, [](const std::string& a, std::string_view b) { return std::string_view(a) < b; });
    return at != ids_.end() && *at == id ? u16(at - ids_.begin()) : u16(0xFFFF);
}

}  // namespace coop::content
