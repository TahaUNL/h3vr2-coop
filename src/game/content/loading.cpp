#include "gen/Footlong.Content.System/ContentLoadManager.hpp"
#include "gen/Footlong.Content.System/ContentLoadManager_AssetLoadData.hpp"
#include "gen/Footlong.Content.System/ContentLoadManager_BundleLoadData.hpp"
#include "gen/Footlong.Content.System/IContentLoadRequest.hpp"
#include "gen/Footlong.Content.System/IContentLoadRequest_1.hpp"
#include "gen/Footlong.Content.System/InternalReference.hpp"
#include "gen/Footlong.Content.System/ObjectHandle.hpp"
#include "gen/Footlong.Content.Definitions/SceneDef.hpp"
#include "gen/Footlong/FLSceneManager.hpp"
#include "gen/UnityEngine.AssetBundleModule/AssetBundle.hpp"
#include "il2/il2.hpp"

#include "game/content/loading.hpp"

#include <algorithm>
#include <utility>
#include <vector>

#include "base/log.hpp"

namespace coop::content {

using ::game::ContentLoadManager;

bool scene_is_loading() { return il2::alive(::game::FLSceneManager::_loadingScene().get()); }

Loading::Loading(::game::InternalReference* what) {
    if (what == nullptr || !what->_assetGuid() || what->_assetGuid()->size() == 0) return;
    what_ = what;
    start(false);
}

Loading& Loading::operator=(Loading&& other) noexcept {
    if (this == &other) return *this;
    release();
    state_ = std::exchange(other.state_, State::None);
    what_ = std::move(other.what_);
    request_ = std::move(other.request_);
    handle_ = std::move(other.handle_);
    return *this;
}

void Loading::start(bool insist) {
    state_ = State::Failed;  // stays so when the game throws
    auto* assets = ContentLoadManager::AssetsByGuid().get();
    ::game::ContentLoadManager_AssetLoadData* data = assets ? assets->find(what_->_assetGuid().get()) : nullptr;
    if (data == nullptr) return;
    if (insist || il2::alive(data->LoadedObject().get())) {
        handle_ = what_->GetHandle("coop");
        finish();
    } else if (scene_is_loading() || data->CompletionSource() || (data->Bundle() && data->Bundle()->CompletionSource())) {
        state_ = State::Waiting;
    } else {
        request_ = what_->GetHandleAsync("coop");
        state_ = State::Loading;
    }
}

Loading::State Loading::step(bool insist) {
    insist = insist && !scene_is_loading();
    if (state_ == State::Waiting) start(insist);
    if (state_ != State::Loading) return state_;
    auto* request = reinterpret_cast<::game::IContentLoadRequest*>(request_.get());
    if (!request->get_Completed()) {
        if (!insist) return state_;
        state_ = State::Failed;
        request->WaitForCompletionSynchronously();
    }
    state_ = State::Failed;
    handle_ = request_->get_Handle();
    request_.reset();
    finish();
    return state_;
}

void Loading::finish() {
    if (handle_ && il2::alive(handle_->Object_backing().get())) {
        state_ = State::Ready;
        return;
    }
    // Nothing was counted for it. The game reports a handle that nobody gives back.
    if (handle_) handle_->_released() = true;
    handle_.reset();
}

::game::UnityObject* Loading::get() const { return state_ == State::Ready ? handle_->Object_backing().get() : nullptr; }

void Loading::release() noexcept {
    const bool counted = std::exchange(state_, State::None) == State::Ready;
    try {
        if (counted && il2::ready()) handle_->Release();
    } catch (const std::exception& e) {
        COOP_WARN("content: could not give an asset back: %s", e.what());
    }
    handle_.reset();
    request_.reset();
    what_.reset();
}

// ---- bundles

namespace {
using Bundle = ::game::ContentLoadManager_BundleLoadData;
using Complete = il2::Hook<Bundle::M::CompleteAsyncOperation>;

/// A bundle that is there already while the request for it is completed.
struct Doubled {
    Bundle* data;
    il2::Handle<::game::AssetBundle> bundle;
};
}  // namespace

void keep_bundles(Feature& feature) {
    // The calls can be nested: whoever has waited for a bundle goes on from inside.
    static std::vector<Doubled>& doubled = *new std::vector<Doubled>;
    Complete::before(feature, [](Bundle* self) {
        if (::game::AssetBundle* bundle = self->LoadedBundle(); il2::alive(bundle)) doubled.push_back({self, bundle});
    });
    Complete::after(feature, [](Bundle* self) {
        const auto at = std::find_if(doubled.begin(), doubled.end(), [&](const Doubled& d) { return d.data == self; });
        if (at == doubled.end()) return;
        const Doubled before = std::move(*at);
        doubled.erase(at);
        if (il2::alive(self->LoadedBundle().get()) || !before.bundle.live()) return;
        self->LoadedBundle() = before.bundle.get();
        COOP_INFO("content: the game had loaded a bundle twice, it keeps the first one");
    });
}

}  // namespace coop::content
