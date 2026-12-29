#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.Definitions/ItemWearableDef.hpp"
#include "gen/Footlong.Content.System/InternalReference_1.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "il2/il2.hpp"

#include "game/content/loader.hpp"

#include <string>

#include "base/log.hpp"
#include "game/ghost/glue/model.hpp"

namespace coop::content {

namespace {

::game::InternalReference* reference(Index item, Role role) {
    ::game::ItemDef* definition = content::item(item);
    if (definition == nullptr || role == Role::Main) return definition ? definition->_prefab().get() : nullptr;
    ::game::ItemDefProperty* found = nullptr;
    if (!definition->TryGetProperty(il2::type_object<::game::ItemWearableDef>(), found)) return nullptr;
    auto* worn = il2::cast<::game::ItemWearableDef>(found);
    if (worn == nullptr) return nullptr;
    switch (role) {
        case Role::Main: break;
        case Role::Worn: return worn->wornPrefab();
        case Role::SosigWorn: return worn->sosigWornPrefab();
        case Role::GloveWorn: return worn->gloveWornPrefab();
    }
    return nullptr;
}

}  // namespace

Loader::Loader() = default;
Loader::~Loader() = default;

ghost::PrefabSource::Ticket Loader::begin(Index item, Role role) {
    Loading asset(reference(item, role));
    if (asset.state() == Loading::State::None) return 0;
    if (++last_ == 0) ++last_;
    Load& load = loads_[last_];
    load.item = item;
    load.role = role;
    load.asset = std::move(asset);
    return last_;
}

ghost::PrefabSource::Progress Loader::poll(Ticket ticket, bool insist) {
    const auto at = loads_.find(ticket);
    if (at == loads_.end()) return Progress::Failed;
    Loading& asset = at->second.asset;
    if (insist && asset.busy()) COOP_WARN("content: %s takes too long, it is finished now", std::string(ref_id(at->second.item)).c_str());
    asset.step(insist);
    if (asset.busy()) return Progress::Loading;
    if (asset.state() == Loading::State::Ready && il2::is<::game::GameObject>(asset.get())) return Progress::Ready;
    loads_.erase(at);
    return Progress::Failed;
}

std::unique_ptr<ghost::Template> Loader::describe(Ticket ticket) {
    const auto at = loads_.find(ticket);
    ::game::GameObject* object = prefab(ticket);
    if (object == nullptr) return nullptr;
    Load& load = at->second;
    std::unique_ptr<ghost::Template> description;
    load.model = std::make_unique<ghost::glue::Model>(object, load.item, description);
    load.described = description.get();
    return description;
}

void Loader::release(Ticket ticket) { loads_.erase(ticket); }

const Loader::Load* Loader::find(Ticket ticket) const {
    const auto at = loads_.find(ticket);
    return at == loads_.end() ? nullptr : &at->second;
}

::game::GameObject* Loader::prefab(Ticket ticket) const {
    const Load* load = find(ticket);
    return load ? il2::try_cast<::game::GameObject>(load->asset.get()) : nullptr;
}

const ghost::glue::Model* Loader::model(const ghost::Template* description) const {
    if (description == nullptr) return nullptr;
    for (const auto& [ticket, load] : loads_)
        if (load.described == description) return load.model.get();
    return nullptr;
}

Loader& loader() {
    static Loader& l = *new Loader;
    return l;
}
ghost::PrefabStore& prefabs() {
    static ghost::PrefabStore& s = *new ghost::PrefabStore(loader());
    return s;
}

// ---- Prefab

struct Prefab::Shared {
    ghost::PrefabRef ref;
};

Prefab::Prefab(Index item, Role role) : shared_(new Shared{prefabs().get(item, role)}) {}
Prefab::~Prefab() { delete shared_; }
Prefab::Prefab(Prefab&& other) noexcept : shared_(std::exchange(other.shared_, nullptr)) {}
Prefab& Prefab::operator=(Prefab&& other) noexcept {
    if (this != &other) {
        delete shared_;
        shared_ = std::exchange(other.shared_, nullptr);
    }
    return *this;
}

bool Prefab::ready() const { return shared_ && shared_->ref.ready(); }
bool Prefab::failed() const { return !shared_ || shared_->ref.failed(); }
::game::GameObject* Prefab::get() const { return shared_ ? loader().prefab(shared_->ref.ticket()) : nullptr; }

}  // namespace coop::content
