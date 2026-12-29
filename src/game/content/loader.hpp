// The prefabs of the items for everybody in the mod who needs one: ghosts, and whoever holds a content::Prefab.
#pragma once

#include <memory>
#include <unordered_map>

#include "game/content/loading.hpp"
#include "game/ghost/prefab_store.hpp"

namespace game {
struct GameObject;
}

namespace coop::ghost::glue {
class Model;
}

namespace coop::content {

class Loader final : public ghost::PrefabSource {
public:
    Loader();
    ~Loader();

    Ticket begin(Index item, Role role) override;
    Progress poll(Ticket, bool insist) override;
    std::unique_ptr<ghost::Template> describe(Ticket) override;
    void release(Ticket) override;

    /// Null for a ticket that is not Ready.
    ::game::GameObject* prefab(Ticket) const;
    /// What belongs to a template that describe() has made. Null when its prefab is gone.
    const ghost::glue::Model* model(const ghost::Template*) const;

private:
    struct Load {
        Index item = kNone;
        Role role = Role::Main;
        Loading asset;
        const ghost::Template* described = nullptr;
        std::unique_ptr<ghost::glue::Model> model;
    };
    const Load* find(Ticket) const;

    std::unordered_map<Ticket, Load> loads_;
    Ticket last_ = 0;
};

Loader& loader();
ghost::PrefabStore& prefabs();

}  // namespace coop::content
