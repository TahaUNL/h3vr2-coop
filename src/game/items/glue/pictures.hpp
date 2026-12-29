// How the core sees ghosts, and the writers of looks: ghost/ghost.hpp behind the interfaces of port.hpp.
#pragma once

#include "game/ghost/ghost.hpp"
#include "game/items/glue/things.hpp"
#include "game/items/port.hpp"
#include "il2/guard.hpp"

namespace coop::items {

/// What GamePort::picture() makes is one of these.
class GamePicture : public Picture {
public:
    virtual ghost::Ghost* ghost() { return nullptr; }
};

/// A ghost, for as long as its item is with somebody else. What goes wrong in it is booked, and the item goes on.
class GhostPicture final : public GamePicture {
public:
    GhostPicture(Feature& errors, Things& things, EntityId item, u16 def) : errors_(errors), things_(things), item_(item), ghost_(def) {
        ghost_.reword([this](std::string& text) { price_for_me(text); });
    }

    void fill_from(Thing) override;
    void read() override;
    void streamed(rep::FieldId) override;
    void state_changed(rep::FieldId) override;
    bool complete() const override { return ghost_.complete(); }
    bool failed() const override { return ghost_.failed(); }
    void update(PeerId owner) override;
    void place(const Pose&, float scale) override;
    void show(bool) override;

    ghost::Ghost* ghost() override { return &ghost_; }

private:
    Feature& errors_;
    Things& things_;
    void look_inside();
    void price_for_me(std::string& text);

    EntityId item_;
    ghost::Ghost ghost_;
    bool inside_old_ = true;  // what is written about it says something else than the picture of an open bag
};

class GhostLook final : public Look {
public:
    GhostLook(Feature& errors, Things& things, EntityId item, u16 def) : errors_(errors), things_(things), writer_(item, def) {}

    void write(Thing) override;
    void stop() override;
    void restart() override;

private:
    Feature& errors_;
    Things& things_;
    ghost::LookWriter writer_;
};

}  // namespace coop::items
