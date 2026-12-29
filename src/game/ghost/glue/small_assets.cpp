#include "gen/Footlong.Content.System/InternalReference.hpp"
#include "gen/UnityEngine.CoreModule/Texture.hpp"
#include "il2/il2.hpp"

#include "game/ghost/glue/small_assets.hpp"

namespace coop::ghost::glue {

namespace {
constexpr double kKept = 120;  // seconds without a user
}

::game::Texture* SmallAssets::Ref::texture() const {
    auto* t = entry_ ? il2::try_cast<::game::Texture>(entry_->asset.get()) : nullptr;
    return il2::alive(t) ? t : nullptr;
}

SmallAssets::Ref SmallAssets::get(::game::InternalReference* what) {
    const std::string name = what ? il2::to_utf8(what->_assetGuid()) : std::string();
    if (name.empty()) return {};
    // One asset can have several pictures in it.
    const std::string key = name + "/" + il2::to_utf8(what->_subAssetName());
    std::shared_ptr<Entry>& entry = entries_[key];
    if (!entry) entry = std::make_shared<Entry>();
    if (entry->asset.state() == content::Loading::State::None) entry->asset = content::Loading(what);
    return Ref(entry);
}

void SmallAssets::update(double now) {
    for (auto at = entries_.begin(); at != entries_.end();) {
        Entry& e = *at->second;
        if (e.asset.busy()) e.asset.step();
        if (e.users > 0) e.unused_since = -1;
        else if (e.unused_since < 0) e.unused_since = now;
        // One on its way is waited for: there is no way to stop it.
        const bool goes = e.users == 0 && !e.asset.busy() && now - e.unused_since > kKept;
        at = goes ? entries_.erase(at) : std::next(at);
    }
}

bool SmallAssets::let_go() {
    bool busy = false;
    for (auto at = entries_.begin(); at != entries_.end();) {
        Entry& e = *at->second;
        if (e.asset.busy()) e.asset.step();
        busy |= e.asset.busy();
        at = e.users == 0 && !e.asset.busy() ? entries_.erase(at) : std::next(at);
    }
    return !busy;
}

SmallAssets& small_assets() {
    static SmallAssets& s = *new SmallAssets;
    return s;
}

}  // namespace coop::ghost::glue
