#include "game/sound/table.hpp"

#include <algorithm>
#include <cstdio>

namespace coop::sound {

int Table::find(const Event& event) const {
    const auto at = std::lower_bound(rows_.begin(), rows_.end(), event, [](const Row& r, const Event& e) { return r.event.id < e.id; });
    return at != rows_.end() && at->event == event ? int(at - rows_.begin()) : -1;
}

int Table::find(std::string_view name) const {
    const auto at = std::find_if(rows_.begin(), rows_.end(), [&](const Row& r) { return name == r.name; });
    return at != rows_.end() ? int(at - rows_.begin()) : -1;
}

std::string Table::short_name(const Event& event) const {
    if (const int row = find(event); row >= 0) {
        const std::string_view name = rows_[size_t(row)].name;
        return std::string(name.substr(name.rfind('/') + 1));
    }
    char id[48];
    std::snprintf(id, sizeof id, "event %08x-%08x-%08x-%08x", event.id[0], event.id[1], event.id[2], event.id[3]);
    return id;
}

}  // namespace coop::sound
