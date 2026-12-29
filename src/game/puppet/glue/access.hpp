// The inside of a puppet, for this folder.
#pragma once

#include <functional>
#include <memory>

#include "game/puppet/glue/blood.hpp"
#include "game/puppet/glue/clone.hpp"
#include "game/puppet/glue/clothes.hpp"
#include "game/puppet/glue/lent.hpp"

namespace coop::puppet {

struct Puppet::Impl {
    explicit Impl(const Spec& spec) : clone(spec), clothes(clone) {}
    /// Somebody whom the game has made. The clone stays empty.
    Impl(const Spec& spec, ::game::Sosig* he, std::function<void()> on_end) : clone(spec), clothes(clone), lent(std::make_unique<glue::Lent>(he)), ended(std::move(on_end)) {}
    /// The body with all it wears goes before the prefabs of the clothes: what is drawn of them belongs to those.
    ~Impl() { vanish(); }

    u32 number = 0;  // in the crowd
    glue::Clone clone;
    glue::Clothes clothes;
    std::unique_ptr<glue::Lent> lent;
    std::function<void()> ended;
    bool struck = false;
    glue::Blood blood;
    int bleeds_on = -1;  // the link of it
    /// By point of the body: the cube that grows there. Null: none, or none any more.
    std::vector<il2::Handle<::game::GameObject>> growths;
    bool known = false, grown = false, complete = false, visible = false;
    bool taken_away = false;  // by the module

    static Impl& of(Puppet& p) { return *p.impl_; }

    /// He moves by himself, and his own game answers for how.
    bool own_feet() const { return lent && !lent->led(); }
    Motion motion_of(int link) const { return lent ? lent->motion_of(link) : clone.motion_of(link); }

    ::game::SosigDamageRenderer* paint() const { return lent ? lent->paint() : clone.paint(); }
    /// All of it is there.
    bool stands() const { return lent || clone.built(); }

    /// The game's objects of it can be found from now on.
    void introduce();
    /// Something has come off somebody lent: some of them are others now.
    void know_anew();
    /// What the infected carry on them.
    void grow();
    /// Out of the scene, whatever its owner thinks: gone() from now on. Somebody lent stays there, and his own game has him again.
    void vanish();
};

namespace glue {

/// Once, with the first puppet or with the module. The guards ask nobody for a session: whoever is a puppet is one.
void install_guards(Feature&);

/// Whose guards they are: the module's, or the stand-in's when the mod has no such module.
Feature& puppets();

}  // namespace glue
}  // namespace coop::puppet
