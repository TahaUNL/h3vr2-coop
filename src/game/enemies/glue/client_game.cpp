// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.Definitions/ItemWeenieDef.hpp"
#include "gen/Footlong/CarryWeightsSO_WeightClass.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/Interactable.hpp"
#include "gen/Footlong/InteractionHand.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigProfile.hpp"
#include "gen/Footlong/Weenie.hpp"
#include "gen/UnityEngine.CoreModule/GameObject.hpp"

#include "game/enemies/glue/client_game.hpp"

#include <algorithm>
#include <cmath>

#include "game/applying.hpp"
#include "game/combat/combat.hpp"
#include "game/enemies/glue/common.hpp"
#include "game/enemies/glue/shown_drone.hpp"
#include "game/enemies/glue/shown_enemy.hpp"
#include "game/enemies/glue/shown_person.hpp"
#include "game/ghost/ghost.hpp"
#include "game/items/items.hpp"
#include "game/local_player.hpp"

namespace coop::enemies::glue {

/// A picture that is in the list of all of them for as long as it lives.
template <class Picture, class Base>
class GameClient::Listed final : public Picture {
public:
    template <class... A>
    Listed(std::unordered_map<rep::EntityId, Base*>& list, rep::EntityId id, A&&... a) : Picture(std::forward<A>(a)...), list_(list), id_(id) {
        list_[id_] = this;
    }
    ~Listed() override {
        if (const auto it = list_.find(id_); it != list_.end() && it->second == this) list_.erase(it);
    }

private:
    std::unordered_map<rep::EntityId, Base*>& list_;
    rep::EntityId id_;
};

std::unique_ptr<EnemyPicture> GameClient::picture(rep::EntityId id, const EnemyInfo& info, u32 worn) {
    if (!content::ready()) return nullptr;
    if (info.person) return person(id, info);
    auto puppet = puppet::Puppet::make({.role = puppet::Role::Enemy, .entity = id, .profile = info.profile, .seed = info.seed});
    if (!puppet) return nullptr;
    return std::make_unique<Listed<ShownEnemy, ShownBody>>(enemies_, id, feature_, singles_, std::move(puppet), info, worn);
}

/// Asked in every frame as long as he does not stand here: his store has not opened yet, or never will.
std::unique_ptr<EnemyPicture> GameClient::person(rep::EntityId id, const EnemyInfo& info) {
    const auto one = people_.find(info.seed);
    ::game::Sosig* he = one ? OwnPeople::stands_there(*one) : nullptr;
    if (!he || puppet::Puppet::of(he)) return nullptr;
    auto shown = std::make_unique<Listed<ShownPerson, ShownBody>>(enemies_, id, people_, one, he, id, info);
    if (!shown->has_him()) return nullptr;
    return shown;
}

std::unique_ptr<DronePicture> GameClient::picture(rep::EntityId id, const DroneInfo& info) {
    if (!content::ready()) return nullptr;
    const auto torso = [this](rep::EntityId enemy, Vec3& at) {
        Pose p;
        if (!core_ || !core_->pose_of(enemy, puppet::kTorso, p)) return false;
        at = p.p;
        return true;
    };
    return std::make_unique<Listed<ShownDrone, ShownDrone>>(drones_, id, feature_, singles_, info, torso, splinters_);
}

// ---- deaths

void GameClient::died(rep::EntityId id, const EnemyInfo& info, rep::PeerId killer, EnemyPicture* picture) {
    auto* profile = content::asset<::game::SosigProfile>(info.profile);
    if (!il2::alive(profile)) return;
    ::game::SosigBody* body = picture ? static_cast<ShownBody*>(picture)->puppet().body() : nullptr;
    combat::credit_kill(id, killer, il2::alive(body) ? body : nullptr, profile);
}

/// The game counts drones that have a definition for it: not haulers and mines.
void GameClient::died(rep::EntityId id, const DroneInfo& info, rep::PeerId killer, DronePicture* picture) {
    auto* definition = property_of<::game::ItemWeenieDef>(content::item(info.item));
    if (!definition) return;
    combat::credit_kill(id, killer, picture ? static_cast<ShownDrone*>(picture)->weenie() : nullptr, definition);
}

// ---- clothes

bool GameClient::item_shown(rep::EntityId id) {
    if (items::object_of(id).as != items::Standing::As::Nothing) return true;
    const ghost::Ghost* g = items::ghost_of(id);
    return g && (g->shown() || g->failed());
}

bool GameClient::in_hand(int which, rep::EntityId& enemy, int& piece) {
    const auto hand = items::Hand(which);
    ::game::InteractionHand* mine = local::hand(hand);
    // A handle is something that a hand holds, like everything else: empty hands are not asked any further.
    if (!il2::alive(mine) || !il2::alive(mine->HoldingInteractable_backing().get())) return false;
    for (const auto& [id, picture] : enemies_)
        if (const int p = picture->held_by(hand); p >= 0) {
            enemy = id;
            piece = p;
            return true;
        }
    return false;
}

// ---- bodies

bool GameClient::waits_for_a_piece(int which) const {
    return std::ranges::any_of(enemies_, [which](const auto& one) { return one.second->held_by(items::Hand(which)) >= 0 && one.second->puppet().lent(); });
}

bool GameClient::body_in_hand(int which, rep::EntityId& enemy, BodyPull& how) {
    ::game::InteractionHand* mine = local::hand(local::Hand(which));
    if (!il2::alive(mine) || !il2::alive(mine->HoldingInteractable_backing().get())) return false;
    for (const auto& [id, picture] : enemies_) {
        // Whoever has him by his hat wants the hat, and does not pull him along.
        if (picture->held_by(items::Hand(which)) >= 0) continue;
        const int link = picture->puppet().link_in_hand(mine, how.how);
        if (link < 0) continue;
        enemy = id;
        how.link = u8(link);
        // It asks for my own player, whosever body this is.
        ::game::SosigBody* body = picture->puppet().body();
        how.strong = il2::alive(body) && body->get_PlayerHasMuscleMeat();
        if (::game::Player* me = standing<::game::Player>()) how.arm = me->_currentWeightClass().ThrowStrengthScale * (how.strong ? std::sqrt(kMuscleMeat) : 1);
        return true;
    }
    return false;
}

void GameClient::open_hand(int which) {
    for (const auto& [id, picture] : enemies_) picture->open_hand(items::Hand(which));
    rep::EntityId enemy;
    BodyPull how;
    if (body_in_hand(which, enemy, how)) local::hand(local::Hand(which))->ForceDrop();
}

// ---- frame

Vec3 GameClient::my_eyes() { return local::player().eyes.p; }

bool GameClient::attempt(const char* what, void (*step)(void*), void* context) {
    return guard(singles_, what, [&] {
        const game::Applying from_the_host;
        step(context);
    });
}

void GameClient::step(float dt) {
    // Who fails is made anew.
    for (const auto& [id, picture] : enemies_)
        if (!guard(singles_, "steps of an enemy", [&] { picture->step(dt); })) picture->give_up();
    for (const auto& [id, picture] : drones_)
        if (!guard(singles_, "beams of a drone", [&] { picture->step(); })) picture->give_up();
}

void GameClient::people(int& shown, int& led) const {
    for (const auto& [id, picture] : enemies_) {
        const puppet::Puppet& he = picture->puppet();
        if (!he.lent() || he.gone()) continue;
        shown++;
        led += he.led();
    }
}

rep::EntityId GameClient::drone_with_part(i32 instance) const {
    for (const auto& [id, picture] : drones_)
        if (picture->has_part(instance)) return id;
    return rep::kNoEntity;
}

}  // namespace coop::enemies::glue
