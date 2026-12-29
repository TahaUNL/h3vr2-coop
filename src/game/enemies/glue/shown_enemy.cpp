// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.Definitions/ItemSosigWearableDef.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigBody_StatusSymbolRenderer.hpp"
#include "gen/Footlong/SosigWearable.hpp"
#include "gen/Footlong/SosigWearable_HardAttach.hpp"
#include "gen/UnityEngine.CoreModule/Behaviour.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"

#include "game/enemies/glue/shown_enemy.hpp"

#include <algorithm>

#include "game/content.hpp"
#include "game/enemies/glue/common.hpp"

namespace coop::enemies::glue {

namespace {

/// Where a rigid piece (hat, bag) is on the body. Null: it is skinned to it, and the game lets nobody grip that.
::game::Transform* grip_of(::game::GameObject* piece) {
    auto* w = il2::alive(piece) ? il2::get_component_in_children<::game::SosigWearable>(piece, true) : nullptr;
    if (!w || !w->hardAttaches() || w->hardAttaches()->size() == 0) return nullptr;
    ::game::SosigWearable_HardAttach* rigid = (*w->hardAttaches())[0];
    return rigid && il2::alive(rigid->attachObject().get()) ? rigid->attachObject()->get_transform() : nullptr;
}

/// On which part of the body it sits.
int link_of(::game::GameObject* piece) { return int((*il2::get_component_in_children<::game::SosigWearable>(piece, true)->hardAttaches())[0]->link()); }

bool can_be_taken(u16 item) {
    auto* wearable = property_of<::game::ItemSosigWearableDef>(content::item(item));
    return wearable && wearable->canPlayerSteal();
}

}  // namespace

ShownEnemy::ShownEnemy(Feature& feature, Feature& singles, std::unique_ptr<puppet::Puppet> puppet, const EnemyInfo& info, u32 worn)
    : ShownBody(std::move(puppet)), feature_(feature), singles_(singles), clothes_(info.clothes), worn_(worn) {
    dress();
    job_ = mod::work::add(feature_, "picture of an enemy", 0, [this] { return build(); });
}

ShownEnemy::~ShownEnemy() { mod::work::cancel(job_); }

void ShownEnemy::dress() {
    std::vector<u16> on;
    for (size_t i = 0; i < clothes_.size(); i++)
        if ((worn_ >> i & 1) && clothes_[i] != content::kNone) on.push_back(clothes_[i]);
    puppet_->dress(on);
}

/// One piece of the work. An error is his alone: complete() tells it, and the core begins anew later.
bool ShownEnemy::build() {
    bool done = false;
    if (!guard(singles_, "build an enemy", [&] {
            done = puppet_->step();
            if (done && !ready_) finish();
        }))
        broken_ = done = true;
    if (done) job_ = 0;
    return done;
}

void ShownEnemy::finish() {
    int at = 0;  // in the list that was given to the puppet
    for (size_t i = 0; i < clothes_.size(); i++) {
        if (!(worn_ >> i & 1) || clothes_[i] == content::kNone) continue;
        ::game::GameObject* piece = puppet_->piece(size_t(at++));
        if (!can_be_taken(clothes_[i])) continue;
        if (::game::Transform* grip = grip_of(piece)) {
            loose_.push_back({int(i), link_of(piece), items::Handle(clothes_[i], grip)});
            loose_.back().handle.grip_at(piece);
        }
    }
    // The symbols move by scripts of their own, and on a puppet all scripts are off.
    ::game::SosigBody* body = puppet_->body();
    ::game::SosigBody_StatusSymbolRenderer* symbols = il2::alive(body) ? body->statusSymbols().get() : nullptr;
    if (symbols && il2::alive(symbols->root().get()))
        for (::game::Behaviour* b : *il2::get_components<::game::Behaviour>(symbols->root(), il2::kChildren | il2::kInactiveToo)) b->set_enabled(true);
    puppet_->let_hands_grip(!COOP_MUT("pictures_slip_through_the_hand"));
    ready_ = true;
}

bool ShownEnemy::complete() {
    if (broken_) il2::fail("the picture of an enemy does not work");
    if (ready_ && puppet_->gone()) il2::fail("the picture of an enemy has been destroyed");
    return ready_;
}

void ShownEnemy::show() {
    puppet_->show(true);
    visible_ = true;
}

void ShownEnemy::pose(const puppet::Links& links, bool jumped) {
    puppet_->set_links(links);
    if (jumped) steps_.stop();
    legs_ = links[puppet::kLowerLegs].p;
}

void ShownEnemy::take_off(int piece) {
    worn_ &= ~(1u << piece);
    // What else he has on the same part of his body the game lets nobody take after that (listeners.hpp).
    const auto one = std::ranges::find_if(loose_, [piece](const Loose& l) { return l.piece == piece; });
    if (one != loose_.end()) std::erase_if(loose_, [link = one->link, piece](const Loose& l) { return l.piece == piece || (l.link == link && !COOP_MUT("a_guest_pulls_in_vain")); });
    dress();
    for (int n = 0; n < 8; n++)
        if (puppet_->step()) return;
    if (!job_) job_ = mod::work::add(feature_, "clothes of an enemy", 1, [this] { return build(); });
}

void ShownEnemy::body(Body now, bool) {
    on_his_feet_ = now == Body::InControl;
    if (!on_his_feet_) steps_.stop();
    using puppet::State;
    puppet_->set_state(now == Body::Dead ? State::Dead : now == Body::KnockedDown ? State::Down : State::InControl);
}

void ShownEnemy::step(float dt) {
    if (visible_ && on_his_feet_ && legs_) steps_.walk(*legs_, dt);
}

int ShownEnemy::held_by(items::Hand hand) const {
    const auto it = std::ranges::find_if(loose_, [hand](const Loose& l) { return l.handle.held_by() == hand; });
    return it == loose_.end() ? -1 : it->piece;
}

void ShownEnemy::open_hand(items::Hand hand) {
    for (Loose& l : loose_)
        if (l.handle.held_by() == hand) l.handle.open_hand();
}

}  // namespace coop::enemies::glue
