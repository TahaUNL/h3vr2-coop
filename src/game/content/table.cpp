// Which items there are, and the definitions of the game by their reference ids.
#include "gen/Footlong.Content.Definitions/ItemDb.hpp"
#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.System/ContentLoadManager.hpp"
#include "gen/Footlong.Content.System/ExternalReference.hpp"
#include "gen/Footlong.Content.System/ReferencableAsset.hpp"
#include "il2/il2.hpp"

#include "game/content.hpp"

#include <string>
#include <unordered_map>
#include <vector>

#include "base/log.hpp"
#include "game/ghost/ref_table.hpp"

namespace coop::content {

namespace {

struct TextHash {
    using is_transparent = void;
    size_t operator()(std::string_view s) const { return std::hash<std::string_view>{}(s); }
};

struct Known {
    RefTable ids;
    std::vector<il2::Handle<::game::ItemDef>> items;  // by index
    std::unordered_map<const ::game::ItemDef*, Index> numbers;
    std::vector<std::pair<std::string, il2::Handle<::game::ItemDef>>> more;  // definitions out of other packs: number_here(), without those of the table
    std::unordered_map<std::string, il2::Handle<il2::Object>, TextHash, std::equal_to<>> assets;  // null: not in this build
};
/// Never destroyed: when the process ends the game has gone before us.
Known& known() {
    static Known& k = *new Known;
    return k;
}

il2::Object* look_up(std::string_view id) {
    auto* all = ::game::ContentLoadManager::ReferencableAssetsByExtRef().get();
    ::game::ReferencableAsset* asset = all ? all->find(id) : nullptr;
    return il2::alive(asset) ? asset : nullptr;
}

std::string id_of(::game::ItemDef* definition) { return il2::to_utf8(definition->RefId()._refId); }

}  // namespace

bool ready() {
    Known& k = known();
    if (!k.items.empty()) return true;
    if (!il2::ready() || !::game::ContentLoadManager::get_IsInitialized()) return false;
    // The game fills it when all its files have been read, in the order in which they came.
    il2::List<::game::ItemDef*>* all = ::game::ItemDb::AllItems();
    if (all == nullptr || all->size() == 0) return false;

    std::vector<std::string> ids;
    for (::game::ItemDef* definition : *all)
        if (il2::alive(definition)) ids.push_back(id_of(definition));
    RefTable table(std::move(ids));
    std::vector<il2::Handle<::game::ItemDef>> items(size_t(table.size()));
    std::unordered_map<const ::game::ItemDef*, Index> numbers;
    std::vector<std::pair<std::string, il2::Handle<::game::ItemDef>>> more;
    for (::game::ItemDef* definition : *all) {
        if (!il2::alive(definition)) continue;
        const Index i = table.find(id_of(definition));
        numbers.emplace(definition, i);
        if (i == kNone) more.emplace_back(id_of(definition), definition);
        else if (!items[i]) items[i] = definition;
    }
    k.ids = std::move(table);
    k.numbers = std::move(numbers);
    k.items = std::move(items);
    k.more = std::move(more);
    COOP_INFO("content: %d items, table %016llx", k.ids.size(), static_cast<unsigned long long>(k.ids.hash()));
    if (!k.more.empty()) COOP_INFO("content: %d more items out of other packs, which the others need not have", int(k.more.size()));
    return !k.items.empty();
}

u64 table_hash() { return ready() ? known().ids.hash() : 0; }
int count() { return ready() ? known().ids.size() : 0; }

bool more_than_the_game() { return ready() && !known().more.empty(); }
bool only_here(const ::game::ItemDef* definition) { return definition != nullptr && more_than_the_game() && index_of(definition) == kNone; }

Index index_of(const ::game::ItemDef* definition) {
    if (definition == nullptr || !ready()) return kNone;
    const auto at = known().numbers.find(definition);
    return at != known().numbers.end() ? at->second : index_of(id_of(const_cast<::game::ItemDef*>(definition)));
}
Index index_of(std::string_view id) { return ready() ? known().ids.find(id) : kNone; }
Index number_here(const ::game::ItemDef* definition) {
    const Index own = index_of(definition);
    if (own != kNone || !only_here(definition)) return own;
    const auto& more = known().more;
    const std::string id = id_of(const_cast<::game::ItemDef*>(definition));
    for (size_t i = 0; i < more.size(); i++)
        if (more[i].first == id) return Index(known().ids.size() + int(i));
    return kNone;
}

::game::ItemDef* item(Index i) {
    Known& k = known();
    if (!ready() || i >= k.items.size()) {
        const size_t n = size_t(i) - k.items.size();
        if (i == kNone || k.items.empty() || n >= k.more.size()) return nullptr;
        auto& [id, definition] = k.more[n];
        if (!definition.live()) definition = il2::try_cast<::game::ItemDef>(look_up(id));
        return definition.live();
    }
    if (::game::ItemDef* definition = k.items[i].live()) return definition;
    // The game has let it go and loaded it again.
    auto* again = il2::try_cast<::game::ItemDef>(look_up(k.ids.at(i)));
    if (again == nullptr) return nullptr;
    k.numbers.erase(k.items[i].get());
    k.numbers[again] = i;
    k.items[i] = again;
    return again;
}

std::string_view ref_id(Index i) {
    if (!ready()) return {};
    const Known& k = known();
    const size_t n = size_t(i) - k.items.size();
    return i != kNone && i >= k.items.size() && n < k.more.size() ? std::string_view(k.more[n].first) : k.ids.at(i);
}

il2::Object* find_asset(std::string_view id) {
    if (id.empty() || !ready()) return nullptr;
    auto& assets = known().assets;
    auto at = assets.find(id);
    if (at != assets.end() && (at->second.get() == nullptr || at->second.live())) return at->second;
    if (at == assets.end()) at = assets.try_emplace(std::string(id)).first;
    at->second = look_up(id);
    return at->second;
}

}  // namespace coop::content
