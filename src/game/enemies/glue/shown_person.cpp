// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.System/ExternalReference_1.hpp"
#include "gen/Footlong/GrabPoint.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/InteractionHand.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigBody_EBodyState.hpp"
#include "gen/Footlong/SosigBody_StatusSymbol.hpp"
#include "gen/Footlong/SosigBody_StatusSymbolRenderer.hpp"
#include "gen/Footlong/SosigBrain.hpp"
#include "gen/Footlong/SosigHands.hpp"
#include "gen/Footlong/SosigWearable.hpp"
#include "gen/Footlong/SosigWearable_HardAttach.hpp"
#include "gen/Footlong/VirtualRigidbody.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"
#include "gen/UnityEngine.CoreModule/Transform.hpp"

#include "game/enemies/glue/shown_person.hpp"

#include <algorithm>

#include "base/mutation.hpp"
#include "game/content.hpp"
#include "game/enemies/glue/common.hpp"
#include "game/enemies/glue/listeners.hpp"
#include "game/local_player.hpp"
#include "mod/module.hpp"

namespace coop::enemies::glue {

namespace {

using State = ::game::SosigBody_EBodyState;

constexpr double kTakesOver = 0.25;  // seconds from where he is here to where the host's is
constexpr float kFar = 2;            // metres. That far he is moved at once: there can be walls between
constexpr float kFlinch = 2;         // SosigBody.PainShudder: from a hit of somebody else, of which only the wound is known

}  // namespace

ShownPerson::ShownPerson(OwnPeople& people, std::shared_ptr<OwnPeople::One> one, ::game::Sosig* he, rep::EntityId id, const EnemyInfo& info)
    : ShownBody(nullptr), people_(people), one_(std::move(one)), he_(he), clothes_(info.clothes.size()) {
    puppet_ = puppet::Puppet::lend({.role = puppet::Role::Enemy, .entity = id, .profile = info.profile, .seed = info.seed}, he, [this] { ends(true); });
    // By what they are and not by their place in the list: one of the two can have lost something already.
    auto* wearing = he->body()->wearing().get();
    for (i32 k = 0; wearing && k < wearing->size(); k++) {
        ::game::SosigWearable* piece = (*wearing)[k];
        if (!il2::alive(piece)) continue;
        const u16 what = content::index_of(il2::to_utf8(piece->itemDef()._refId));
        size_t i = 0;
        while (i < clothes_.size() && (clothes_[i].get() || info.clothes[i] != what)) i++;
        if (i < clothes_.size()) clothes_[i] = piece;
        else besides_.emplace_back(piece);
    }
}

ShownPerson::~ShownPerson() {
    try_to("give a person back", [this] { ends(false); });
}

// ---- how he is here

::game::SosigWearable* ShownPerson::worn(size_t i) const {
    ::game::SosigWearable* piece = i < clothes_.size() ? clothes_[i].live() : nullptr;
    return piece && piece->WornBy_backing() == puppet_->body() ? piece : nullptr;
}

EnemyPicture::Shows ShownPerson::shows() {
    Shows is;
    for (size_t i = 0; i < clothes_.size() && i < size_t(kMostClothes); i++)
        if (worn(i)) is.worn |= 1u << i;
    for (int i = 0; i < puppet::kLinks; i++) {
        if (puppet_->exploded(i)) is.burst |= u8(1u << i);
        else if (puppet_->severed(i)) is.cut |= u8(1u << i);
    }
    const State state = puppet_->body()->BodyState_backing();
    is.body = state == State::Dead ? Body::Dead : state == State::Ballistic ? Body::KnockedDown : Body::InControl;
    return is;
}

bool ShownPerson::complete() {
    if (broken_) il2::fail("the picture of a person does not work");
    return true;
}

bool ShownPerson::lost() { return !gone_ && !ended_ && (lost_ || !he_.live()); }

void ShownPerson::note() {
    touched_ = true;
    // The next one can stand in his place already.
    if (one_->he.get() == he_.get()) one_->touched = true;
}

bool ShownPerson::touch() {
    if (gone_ || ended_ || !he_.live()) return false;
    note();
    return true;
}

// ---- where he is

void ShownPerson::pose(const puppet::Links& links, bool jumped) {
    if (gone_ || ended_) return;
    ::game::Sosig* he = he_.live();
    if (!he || he->inGrinder()) {
        lost_ = true;
        return;
    }
    note();
    to_ = links;
    if (!puppet_->led()) {
        from_ = puppet_->links();
        taken_at_ = mod::app::frame().now;
        on_the_way_ = distance(from_[puppet::kTorso].p, links[puppet::kTorso].p) < kFar || COOP_MUT("he_flies_through_the_wall");
        puppet_->take_over();
        // He may have got up again by himself, because the word was long on the way.
        if (told_ == Body::KnockedDown && he->body()->BodyState_backing() == State::InControl) puppet_->set_state(puppet::State::Down);
        show_symbol(mood_);
    } else if (jumped) {
        on_the_way_ = false;
    }
    place();
}

void ShownPerson::place() {
    puppet::Links at = to_;
    if (on_the_way_) {
        const float u = clamp01(float((mod::app::frame().now - taken_at_) / kTakesOver)), eased = u * u * (3 - 2 * u);
        on_the_way_ = u < 1;
        for (size_t i = 0; i < at.size(); i++) at[i] = {lerp(from_[i].p, to_[i].p, eased), slerp(from_[i].q, to_[i].q, eased)};
    }
    puppet_->set_links(at);
    placed_ = true;
}

void ShownPerson::step(float dt) {
    if (gone_ || ended_) return;
    // His own legs do nothing while he is led, and they are what makes the sound.
    if (puppet_->led() && told_ == Body::InControl) steps_.walk(to_[puppet::kLowerLegs].p, dt);
    else steps_.stop();
    if (puppet_->struck() && !touched_) note();
    // The host's lies still, and this one is not there yet.
    if (!std::exchange(placed_, false) && on_the_way_ && puppet_->led()) {
        place();
        placed_ = false;
    }
}

void ShownPerson::own_feet() {
    if (gone_ || ended_ || !puppet_->led()) return;
    // At the host's nobody holds him, or he would not get up.
    if (!COOP_MUT("he_stands_up_in_his_hand")) open_hands();
    on_the_way_ = false;
    if (!COOP_MUT("stars_stay_above_him")) {
        show_symbol(Mood::None);
        if (auto* symbols = puppet_->body()->statusSymbols().get()) {
            symbols->currentStatus() = ::game::SosigBody_StatusSymbol::None;
            symbols->appearLerp() = 0;
        }
    }
    puppet_->let_go();
}

/// The talks ask for that (SosigNPCConversationRuntime.get_npcAvailable): whoever staggers about can be greeted.
void ShownPerson::stands() {
    if (!gone_ && !ended_ && puppet_->led()) puppet_->set_state(puppet::State::InControl);
}

bool ShownPerson::link(int i, Pose& out) {
    ::game::Transform* t = gone_ || ended_ || puppet_->exploded(i) ? nullptr : puppet_->link_transform(i);
    if (!t) return false;
    out = il2::fast::pose(t);
    return true;
}

// ---- what is done to him

void ShownPerson::show() {
    if (gone_ || ended_ || COOP_MUT("he_wears_what_he_had_lost_before")) return;
    for (const auto& piece : besides_)
        if (piece.live() && touch()) puppet_->undress(piece.live());
    besides_.clear();
}

void ShownPerson::take_off(int i) {
    ::game::SosigWearable* piece = gone_ || ended_ ? nullptr : worn(size_t(i));
    if (!piece || !touch()) return;  // it went with the link on which it was
    for (const items::Hand hand : {items::kLeft, items::kRight})
        if (held_by(hand) == i) open_hand(hand);
    puppet_->undress(piece);
}

void ShownPerson::wipe() {
    if (touch()) puppet_->wipe();
}

void ShownPerson::paint(const puppet::Mark& mark, bool fresh) {
    if (!touch()) return;
    puppet_->paint(mark);
    const u64 frame = mod::app::frame().number;
    if (fresh && std::exchange(flinched_in_, frame) != frame) puppet_->flinch(kFlinch, mark.link);
}

void ShownPerson::bleed(const Wound& w) {
    if (touch()) puppet_->bleed(w.link, w.at, w.direction, w.rate);
}

void ShownPerson::cut(int i, bool loud) {
    if (touch()) puppet_->sever(i, !loud);
}

void ShownPerson::burst(int i, float force, bool loud) {
    if (!touch()) return;
    puppet_->explode_link(i, force, !loud);
    for (int k = 0; k < puppet::kLinks; k++)
        if (!puppet_->exploded(k)) return;
    // Nothing is left of him. His place stays empty, or another one comes out of the tube.
    gone_ = true;
    puppet_->give_back();
    if (::game::Sosig* he = he_.live()) he->DestroySosig(true, true);
}

void ShownPerson::body(Body now, bool) {
    if (!touch()) return;
    told_ = now;
    if (now == Body::InControl) return;
    // As the game does it when it knocks him down. In the hand of a quest giver can be something of my player's.
    ::game::Sosig* he = he_;
    if (::game::SosigBrain* brain = he->brain(); il2::alive(brain)) brain->StopSpeaking();
    if (::game::SosigHands* hands = he->hands(); il2::alive(hands)) hands->DropAll();
    puppet_->set_state(now == Body::Dead ? puppet::State::Dead : puppet::State::Down);
}

/// On his own feet his own game shows it.
void ShownPerson::mood(Mood now) {
    mood_ = now;
    if (!gone_ && !ended_ && puppet_->led()) show_symbol(now);
}

// ---- in my player's hands

/// What the hand has is his head with all that is on it. SosigWearable.GrabbedWhileWorn sees by the place of the grip that the hat is meant.
int ShownPerson::held_by(items::Hand which) const {
    ::game::InteractionHand* hand = gone_ || ended_ ? nullptr : local::hand(which);
    ::game::Interactable* held = il2::alive(hand) ? hand->HoldingInteractable_backing().get() : nullptr;
    ::game::GrabPoint* point = il2::alive(held) ? hand->grabInfo().grabPoint.get() : nullptr;
    if (!il2::alive(point)) return -1;
    for (size_t i = 0; i < clothes_.size(); i++) {
        ::game::SosigWearable* piece = worn(i);
        if (!piece || !comes_off(piece) || !piece->hardAttaches()) continue;
        for (::game::SosigWearable_HardAttach* rigid : *piece->hardAttaches()) {
            ::game::VirtualRigidbody* body = rigid ? rigid->get_VirtualRigidbody() : nullptr;
            ::game::Interactable* own = il2::alive(body) ? body->get_interactable() : nullptr;
            if (!il2::alive(own) || own->get_Root() != held || !own->grabPoints()) continue;
            for (::game::GrabPoint* one : *own->grabPoints())
                if (one == point) return int(i);
        }
    }
    return -1;
}

void ShownPerson::open_hand(items::Hand which) {
    if (held_by(which) >= 0) local::hand(which)->ForceDrop();
}

void ShownPerson::open_hands() {
    for (const items::Hand which : {items::kLeft, items::kRight}) {
        puppet::Hold how;
        ::game::InteractionHand* hand = local::hand(which);
        if (il2::alive(hand) && puppet_->link_in_hand(hand, how) >= 0) hand->ForceDrop();
    }
}

// ---- the end

void ShownPerson::ends(bool over) {
    if (std::exchange(ended_, true) || !puppet_) return;
    ::game::Sosig* he = he_.live();
    if (!he && !gone_) return puppet_->give_back();  // his scene has gone
    if (puppet_->struck()) note();
    const bool dead = he && he->body()->BodyState_backing() == State::Dead;
    const Afterwards then = afterwards(in_the_hub(), over, {.touched = touched_, .led = !gone_ && puppet_->led(), .dead = dead, .gone = gone_});
    if (then != Afterwards::AsHeIs && !gone_) {
        ended_ = false;  // for own_feet()
        if (then == Afterwards::GoesOn) try_to("let a person go on", [this] { own_feet(); });
        else try_to("let go of a person", [this] { open_hands(); });
        ended_ = true;
    }
    if (then == Afterwards::Another && he)
        if (::game::SosigHands* hands = he->hands(); il2::alive(hands)) try_to("what a person has in his hands", [&] { hands->DropAll(); });
    puppet_->give_back();
    if (then == Afterwards::Another) people_.exchange(*one_, he_.get());
}

/// Whoever has hurt him alone, before the host's was told of, has hurt somebody else.
bool ShownPerson::renew() {
    if (!in_the_hub()) return false;
    open_hands();
    ended_ = true;
    puppet_->give_back();
    if (!people_.exchange(*one_, he_.get())) il2::fail("nobody has come in the place of a person");
    return true;
}

}  // namespace coop::enemies::glue
