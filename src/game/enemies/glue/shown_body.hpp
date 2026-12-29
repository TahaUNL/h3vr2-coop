// What a client shows of somebody, whether the mod has built his body or this machine's own game: as far as the hands of my player and the other features have to do with it.
#pragma once

#include "il2/il2.hpp"

#include <memory>

#include "game/enemies/client.hpp"
#include "game/items/items.hpp"
#include "game/puppet/puppet.hpp"

namespace coop::enemies::glue {

class ShownBody : public EnemyPicture {
public:
    explicit ShownBody(std::unique_ptr<puppet::Puppet> puppet) : puppet_(std::move(puppet)) {}

    puppet::Puppet& puppet() { return *puppet_; }
    /// The piece of his clothes that this hand of my player is closed around; -1: none.
    virtual int held_by(items::Hand) const = 0;
    /// He does not get it.
    virtual void open_hand(items::Hand) = 0;
    /// Once per frame.
    virtual void step(float dt) = 0;
    /// Something is wrong with it: complete() says so, and the core makes another one later.
    virtual void give_up() = 0;

protected:
    /// Above his head, at once.
    void show_symbol(Mood);

    std::unique_ptr<puppet::Puppet> puppet_;
};

}  // namespace coop::enemies::glue
