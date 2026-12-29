#include "gen/Footlong/NaniteCube.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigBrain.hpp"
#include "gen/Footlong/SosigDamageRenderer.hpp"
#include "gen/Footlong/SosigHands.hpp"
#include "gen/Footlong/SosigLink.hpp"
#include "gen/Footlong/SosigNaniteGrowths.hpp"
#include "gen/Footlong/SosigWearable.hpp"
#include "gen/Footlong/VirtualRigidbody.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Random.hpp"
#include "gen/UnityEngine.CoreModule/Random_State.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"
#include "gen/UnityEngine.PhysicsModule/CapsuleCollider.hpp"
#include "gen/UnityEngine.PhysicsModule/Rigidbody.hpp"

#include "game/puppet/glue/common.hpp"

#include "game/puppet/glue/access.hpp"
#include "game/puppet/glue/passive.hpp"

#include <utility>

#include "base/mutation.hpp"
#include "game/applying.hpp"

namespace coop::puppet {

namespace glue {
Feature g_effects{"puppets"}, g_clothes{"puppets"};
Crowd g_crowd;
}  // namespace glue

using glue::g_crowd;
using glue::g_effects;

// ---- life

std::unique_ptr<Puppet> Puppet::make(const Spec& spec) {
    if (!glue::puppets().on()) return nullptr;
    glue::install_guards(glue::puppets());
    return std::unique_ptr<Puppet>(new Puppet(std::make_unique<Impl>(spec)));
}

std::unique_ptr<Puppet> Puppet::lend(const Spec& spec, ::game::Sosig* he, std::function<void()> ended) {
    if (!glue::puppets().on() || !il2::alive(he) || !il2::alive(he->body().get())) return nullptr;
    glue::install_guards(glue::puppets());
    std::unique_ptr<Puppet> lent(new Puppet(std::make_unique<Impl>(spec, he, std::move(ended))));
    lent->impl_->known = lent->impl_->complete = lent->impl_->visible = true;
    lent->impl_->lent->introduce(lent->impl_->number);
    return lent;
}

Puppet::Puppet(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) { impl_->number = g_crowd.join(*this); }

Puppet::~Puppet() { g_crowd.leave(impl_->number); }

bool Puppet::step() {
    Impl& me = *impl_;
    if (gone() || me.lent) return true;
    if (!glue::puppets().on()) il2::fail("there are no puppets any more");
    if (!me.clone.built()) {
        me.clone.step();
        if (!me.known && me.clone.body()) me.introduce();
        return false;
    }
    if (!me.grown) {
        me.grow();
        return false;
    }
    if (!me.clothes.step()) return false;
    if (!std::exchange(me.complete, true) && me.visible) {
        me.clone.show(true);
        me.clothes.show(true);
    }
    return true;
}

void Puppet::Impl::introduce() {
    known = true;
    const auto know = [this](const void* object, int link) { g_crowd.know(object, number, link); };
    ::game::SosigBody* body = clone.body();
    ::game::Sosig* sosig = body->sosig();
    know(body, -1);
    know(body->damageRenderer().get(), -1);
    know(clone.root()->get_transform(), -1);
    if (sosig) {
        know(sosig, -1);
        know(sosig->brain().get(), -1);
        know(sosig->hands().get(), -1);
    }
    for (int i = 0; i < kLinks; i++) {
        ::game::SosigLink* link = clone.link(i);
        know(link, i);
        know(clone.transform(i), i);
        know(link->collider().get(), i);
        know(link->virtualRigidbody().get(), i);
        know(il2::get_component<::game::Rigidbody>(link), i);
    }
}

void Puppet::Impl::vanish() {
    if (lent) {
        lent->let_go();
        taken_away = true;
        if (!COOP_MUT("nobody_is_forgotten")) g_crowd.forget(number);
        return;
    }
    blood.stop(clone.body());
    clone.remove();
    // Nobody keeps them alive from now on, and the next object of the game may get the same address.
    if (!COOP_MUT("nobody_is_forgotten")) g_crowd.forget(number);
}

bool Puppet::complete() const { return impl_->complete && !gone(); }
bool Puppet::gone() const { return impl_->taken_away || (impl_->lent ? !impl_->lent->alive() : impl_->clone.gone()); }
bool Puppet::taken_away() const { return impl_->taken_away; }
const Spec& Puppet::spec() const { return impl_->clone.spec(); }

// ---- somebody lent

bool Puppet::lent() const { return impl_->lent != nullptr; }
void Puppet::take_over() {
    if (impl_->lent && !gone()) impl_->lent->take_over();
}
void Puppet::let_go() {
    if (impl_->lent && !gone()) impl_->lent->let_go();
}
bool Puppet::led() const { return !impl_->own_feet(); }
bool Puppet::struck() const { return impl_->struck; }
void Puppet::undress(::game::SosigWearable* piece) {
    if (!impl_->lent || gone()) return;
    impl_->lent->undress(piece);
    impl_->know_anew();
}
void Puppet::flinch(float amount, int link) {
    if (impl_->lent && !gone()) impl_->lent->flinch(amount, link);
}
void Puppet::give_back() {
    if (impl_->lent && !gone()) impl_->vanish();
}
void Puppet::Impl::know_anew() {
    g_crowd.forget(number);
    lent->introduce(number);
}

// ---- look

void Puppet::show(bool on) {
    impl_->visible = on;
    if (!complete() || lent()) return;
    impl_->clone.show(on);
    impl_->clothes.show(on);
}

void Puppet::dress(std::span<const u16> items) { impl_->clothes.want(items); }

::game::GameObject* Puppet::piece(size_t index) { return gone() ? nullptr : impl_->clothes.object(index); }

void Puppet::set_state(State state) {
    if (gone()) return;
    if (impl_->lent) impl_->lent->set_state(state);
    else impl_->clone.set_state(state);
}

void Puppet::paint(const Mark& mark) {
    const int link = mark.link;
    ::game::SosigDamageRenderer* skin = gone() ? nullptr : impl_->paint();
    if (!skin || !impl_->stands() || link >= kLinks || exploded(link)) return;
    guard(g_effects, "paint", [&] {
        const glue::Allowed ours;
        const Pose here = il2::fast::pose(link_transform(link));
        if (mark.line) skin->AddDamageLine(here.point(mark.at), mark.radius, here.point(mark.to), mark.to_radius, mark.damage, mark.deform, 0);
        else skin->AddDamage(here.point(mark.at), mark.radius, mark.damage, mark.deform, 0);
    });
}

void Puppet::wipe() {
    ::game::SosigDamageRenderer* skin = gone() ? nullptr : impl_->paint();
    if (skin) guard(g_effects, "wipe", [&] { skin->ResetDamage(); });
}

void Puppet::bleed(int link, Vec3 at, Vec3 direction, float rate) {
    if (impl_->lent && !gone()) guard(g_effects, "blood of somebody", [&] { impl_->lent->bleed(link, at, direction, rate); });
    if (gone() || !impl_->clone.built() || (spec().role == Role::Picture && !spec().own)) return;
    if (link < 0 || link >= kLinks || exploded(link) || !finite(at) || !finite(direction)) return;
    impl_->bleeds_on = link;
    // I do not hear myself drip for half a minute: the game has no such sound for its player.
    impl_->blood.flow(impl_->clone.body(), impl_->clone.transform(link), at, direction, rate, !spec().own);
}

void Puppet::explode_link(int link, float force, bool silent) {
    if (impl_->lent) {
        if (gone() || link < 0 || link >= kLinks) return;
        const glue::Allowed ours;
        impl_->lent->burst(link, force, silent);
        return impl_->know_anew();
    }
    if (link == impl_->bleeds_on && !gone()) impl_->blood.stop(impl_->clone.body());
    impl_->clone.burst(link, force, silent);
}
void Puppet::sever(int link, bool silent) {
    if (!impl_->lent) return impl_->clone.cut(link, silent);
    const glue::Allowed ours;
    if (!gone() && link < kLinks) impl_->lent->cut(link, silent);
}
bool Puppet::exploded(int link) const { return link >= 0 && link < kLinks && (impl_->lent ? impl_->lent->has_burst(link) : impl_->clone.has_burst(link)); }
bool Puppet::severed(int link) const { return link >= 0 && link < kLinks && (impl_->lent ? impl_->lent->is_cut(link) : impl_->clone.is_cut(link)); }

// ---- growths

void Puppet::Impl::grow() {
    grown = true;
    ::game::SosigNaniteGrowths* cubes = clone.growths();
    if (!cubes || !cubes->points()) return;
    // The game draws them from its common dice. The host has thrown them with this number too.
    const ::game::Random_State dice = ::game::Random::get_state();
    if (!COOP_MUT("everybody_grows_as_he_likes")) ::game::Random::InitState(clone.spec().seed);
    const bool done = guard(g_effects, "growths", [&] { cubes->Start(); });
    ::game::Random::set_state(dice);
    if (!done) return;
    for (::game::Transform* point : *cubes->points()) {
        ::game::GameObject* cube = nullptr;
        if (il2::alive(point) && il2::fast::child_count(point) > 0) cube = il2::fast::child(point, 0)->get_gameObject();
        if (cube) {
            clone.add(cube);
            glue::set_layer(cube, clone.layer());
        }
        growths.emplace_back(cube);
    }
}

u64 Puppet::growths() const {
    u64 there = 0;
    for (size_t i = 0; i < impl_->growths.size() && i < 64; i++)
        if (impl_->growths[i].live()) there |= u64(1) << i;
    return there;
}

void Puppet::lose_growth(int point, bool silent) {
    if (gone() || point < 0 || size_t(point) >= impl_->growths.size()) return;
    il2::Handle<::game::GameObject> cube = std::move(impl_->growths[size_t(point)]);
    if (!cube.live()) return;
    guard(g_effects, "a growth breaks", [&] {
        const game::Applying told;
        const glue::Allowed ours;
        auto* self = il2::get_component<::game::NaniteCube>(cube);
        if (self && !silent) return self->Shatter();
        // The place where it was sore stays.
        if (::game::SosigNaniteGrowths* cubes = impl_->clone.growths()) cubes->GrowthPop(cube);
        il2::destroy(cube.get());
    });
}

int Puppet::growth_at(const ::game::Component* cube) const {
    if (!cube || impl_->growths.empty()) return -1;
    const ::game::GameObject* object = const_cast<::game::Component*>(cube)->get_gameObject();
    for (size_t i = 0; i < impl_->growths.size(); i++)
        if (impl_->growths[i].get() == object) return int(i);
    return -1;
}

// ---- pose

void Puppet::set_links(const Links& links, bool late) {
    if (impl_->lent) impl_->lent->place(links);
    else impl_->clone.place(links, late);
}
void Puppet::limp(const Motions& motions, const Joints& open) {
    if (!lent()) impl_->clone.fall(motions, open);
}
Links Puppet::links() const { return impl_->lent ? impl_->lent->links() : impl_->clone.links(); }

// ---- objects

::game::GameObject* Puppet::object() const { return impl_->lent ? impl_->lent->root() : impl_->clone.root(); }
::game::SosigBody* Puppet::body() const { return impl_->lent ? impl_->lent->body() : impl_->clone.body(); }
::game::SosigLink* Puppet::link(int i) const { return i < 0 || i >= kLinks ? nullptr : impl_->lent ? impl_->lent->link(i) : impl_->clone.link(i); }
::game::Transform* Puppet::link_transform(int i) const { return i < 0 || i >= kLinks ? nullptr : impl_->lent ? impl_->lent->transform(i) : impl_->clone.transform(i); }

void Puppet::let_touch(bool on) { impl_->clone.let_touch(on); }
void Puppet::let_hands_grip(bool on) { impl_->clone.let_hands_grip(on); }
int Puppet::link_in_hand(::game::InteractionHand* hand, Hold& how) {
    if (!impl_->lent) return impl_->clone.link_in_hand(hand, how);
    return gone() ? -1 : impl_->lent->link_in_hand(hand, how);
}

Puppet* Puppet::of(::game::Component* component, int* link) {
    if (link) *link = -1;
    if (g_crowd.size() == 0 || !il2::alive(component)) return nullptr;
    Crowd::Part part = g_crowd.find(component);
    // Something that hangs on it.
    for (::game::Transform* t = part ? nullptr : component->get_transform(); t && !part; t = il2::fast::parent(t)) part = g_crowd.find(t);
    if (link) *link = part.link;
    return part.puppet;
}

Puppet* Puppet::with(rep::EntityId entity) {
    Puppet* found = nullptr;
    if (entity != rep::kNoEntity) g_crowd.each([&](Puppet& p) { found = p.spec().entity == entity && !p.gone() ? &p : found; });
    return found;
}

// ---- hits

std::span<const Hit> Hits::on(const Puppet& p) { return g_crowd.hits.on(p.impl_->number); }
Puppet* Hits::first() { return g_crowd.struck(); }
Puppet* Hits::after(const Puppet& p) { return g_crowd.struck(p.impl_->number); }

}  // namespace coop::puppet
