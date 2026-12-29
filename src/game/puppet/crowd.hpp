// All puppets that there are, and whose part an object of the game is. Asked for every bullet that hits anybody and for
// every blow, so an answer costs one look into a table, and nothing at all while there is no puppet.
//
// Objects are only compared, never touched: whoever makes them known keeps them alive for as long.
#pragma once

#include <unordered_map>
#include <vector>

#include "game/puppet/recorder.hpp"

namespace coop::puppet {

class Puppet;

class Crowd {
public:
    struct Part {
        Puppet* puppet = nullptr;  // null: the object belongs to no puppet
        u32 number = 0;            // of the puppet, never 0 for one
        int link = -1;             // -1: of the whole body
        explicit operator bool() const { return puppet != nullptr; }
    };

    /// Gives it a number that no other puppet has had.
    u32 join(Puppet&);
    /// It and everything that was known of it.
    void leave(u32 number);

    void know(const void* object, u32 number, int link);
    /// Its objects belong to nobody from now on.
    void forget(u32 number);
    Part find(const void* object) const {
        if (parts_.empty()) return {};
        const auto it = parts_.find(object);
        return it == parts_.end() ? Part{} : it->second;
    }

    size_t size() const { return puppets_.size(); }
    /// f(Puppet&). Not to be used for making or destroying puppets.
    template <class F>
    void each(F&& f) const {
        for (const auto& [number, puppet] : puppets_) f(*puppet);
    }

    /// What my player does to them.
    Recorder hits;
    /// The first one that was hit, or the next one after `last`, in the order in which they were hit. Those that have gone
    /// since are left out.
    Puppet* struck(u32 last = 0) const;

private:
    Puppet* find_number(u32 number) const;

    std::unordered_map<const void*, Part> parts_;
    std::vector<std::pair<u32, Puppet*>> puppets_;
    u32 last_ = 0;
};

}  // namespace coop::puppet
