// The game's classes and the layer come before all others: they do not get along with the namespace coop::game.
#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong/SosigProfile.hpp"
#include "gen/Footlong/DamageSourceUtility.hpp"
#include "gen/Footlong/Player.hpp"
#include "gen/Footlong/SerializableObjectRoot.hpp"
#include "gen/Footlong/Sosig.hpp"
#include "gen/Footlong/SosigBody.hpp"
#include "gen/Footlong/SosigLink.hpp"
#include "gen/Footlong/SosigWearable.hpp"
#include "gen/UnityEngine.PhysicsModule/CapsuleCollider.hpp"
#include "il2/il2.hpp"

#include "game/combat/glue/sources.hpp"

#include <algorithm>
#include <charconv>
#include <cstring>
#include <unordered_map>

#include "base/mutation.hpp"
#include "game/combat/combat.hpp"
#include "game/combat/glue/gear.hpp"
#include "game/content.hpp"
#include "game/enemies/enemies.hpp"
#include "game/letters/letters.hpp"
#include "game/local_player.hpp"
#include "game/puppet/puppet.hpp"
#include "game/schema.hpp"
#include "mod/module.hpp"
#include "mod/session.hpp"
#include "rep/replicator.hpp"

namespace coop::combat::glue {

namespace {

/// The game cuts off longer names, too. Not in the middle of a letter.
void write(::game::FixedString128Bytes& out, std::string_view text) {
    size_t n = std::min<size_t>(text.size(), ::game::FixedString128Bytes::utf8MaxLengthInBytes);
    while (n < text.size() && n > 0 && (u8(text[n]) & 0xC0) == 0x80) n--;
    out = {};
    out.utf8LengthInBytes = u16(n);
    std::memcpy(&out.bytes, text.data(), n);
}

}  // namespace

std::string weapon_name(Item item) {
    static std::unordered_map<Item, std::string> known;
    if (item == kNoItem) return {};
    if (const auto k = known.find(item); k != known.end()) return k->second;
    ::game::ItemDef* definition = content::item(item);
    if (!definition) return {};
    return known[item] = il2::to_utf8(::game::DamageSourceUtility::GetWeaponName(definition));
}

bool is_nobody(const ::game::DamageSource& source) { return source.entity.Index == 0 && source.entity.Version == 0; }

::game::DamageSource source_of(const Culprit& who) {
    if (who.bare) return bare_hand(who.player);
    if (who.player != rep::kNoPeer) return attacker(who.player, weapon_name(who.weapon));
    ::game::DamageSource source{};
    if (who.enemy != rep::kNoEntity) {
        // The words of Sosig.GetDamageSource and Weenie.Destruct. A picture has no entity in the AI world.
        ::game::SosigProfile* profile = enemies::profile_of(who.enemy);
        write(source.name, profile ? il2::to_utf8(profile->get_DisplayName()) : "Weenie Explosion");
        if (profile) write(source.weaponName, weapon_name(who.weapon));
        if (::game::Sosig* real = enemies::sosig_of(who.enemy)) source.entity = real->get_AIEntity();
    }
    return source;
}

Item item_of(const il2::Object* part) {
    if (!part) return kNoItem;
    auto* root = il2::get_component_in_parent<::game::SerializableObjectRoot>(part, true);
    return root ? content::index_of(il2::to_utf8(root->_itemDef()._refId)) : kNoItem;
}

::game::ItemDef* definition_of(const il2::Object* part) {
    auto* root = part ? il2::get_component_in_parent<::game::SerializableObjectRoot>(part, true) : nullptr;
    return root ? content::asset<::game::ItemDef>(il2::to_utf8(root->_itemDef()._refId)) : nullptr;
}

Item weapon_of(const il2::Object* part) {
    const Item item = item_of(part);
    return item != kNoItem || !part || !content::more_than_the_game() ? item : told_weapon(definition_of(part));
}

/// His links stand at the top of the scene as soon as he lives, and hats, glasses and bags hang beside the link that carries them.
::game::Sosig* body_of(const il2::Object* part) {
    ::game::SosigBody* body = nullptr;
    if (auto* link = il2::get_component_in_parent<::game::SosigLink>(part, true)) body = link->body();
    else if (auto* sosig = il2::get_component_in_parent<::game::Sosig>(part, true)) return sosig;
    else if (auto* clothes = il2::get_component_in_parent<::game::SosigWearable>(part, true)) body = clothes->WornBy_backing();
    ::game::Sosig* sosig = il2::alive(body) ? body->sosig().get() : nullptr;
    return il2::alive(sosig) ? sosig : nullptr;
}

bool is_person(::game::Component* part) {
    if (!il2::alive(part) || puppet::Puppet::of(part)) return false;
    ::game::Sosig* sosig = body_of(part);
    return sosig && enemy_of(sosig) == rep::kNoEntity;
}

rep::EntityId enemy_of(::game::Sosig* sosig) {
    if (mod::app::role() == mod::app::Role::None || !il2::alive(sosig)) return rep::kNoEntity;
    ::game::SosigBody* body = sosig->body();
    if (!il2::alive(body) || !body->links()) return rep::kNoEntity;
    for (::game::SosigLink* link : *body->links()) {
        mod::Identity who;
        if (il2::alive(link) && il2::alive(link->collider().get()) && mod::app::identify(link->collider(), who) && who.entity && who.entity->kind == game::kEnemy)
            return who.entity->id;
    }
    return rep::kNoEntity;
}

rep::EntityId drone_of(const il2::Object* part) {
    if (mod::app::role() == mod::app::Role::None || !part) return rep::kNoEntity;
    auto* collider = il2::get_component_in_children<::game::Collider>(part, true);
    mod::Identity who;
    if (!collider || !mod::app::identify(collider, who) || !who.entity || who.entity->kind != game::kDrone) return rep::kNoEntity;
    return who.entity->id;
}

rep::PeerId culprit_of(const ::game::DamageSource& source) {
    const rep::PeerId player = who_did(source);
    return player == mod::app::self() ? rep::kNoPeer : player;
}

}  // namespace coop::combat::glue

namespace coop::combat {

namespace {
constexpr std::string_view kBareHand = "the bare hand of player ";
}

rep::PeerId who_did(const ::game::DamageSource& source) {
    if (!glue::is_nobody(source)) return enemies::player_of(source.entity);
    const std::string_view words(reinterpret_cast<const char*>(&source.name.bytes), std::min<size_t>(source.name.utf8LengthInBytes, ::game::FixedString128Bytes::utf8MaxLengthInBytes));
    int player = -1;
    if (!words.starts_with(kBareHand) || COOP_MUT("a_fist_is_forgotten_at_once")) return rep::kNoPeer;
    std::from_chars(words.data() + kBareHand.size(), words.data() + words.size(), player);
    return player >= 0 && player < rep::kNoPeer ? rep::PeerId(player) : rep::kNoPeer;
}

::game::DamageSource bare_hand(rep::PeerId player) {
    ::game::DamageSource source{};
    if (player != rep::kNoPeer && player != mod::app::self()) glue::write(source.name, std::string(kBareHand) + std::to_string(int(player)));
    return source;
}

::game::DamageSource attacker(rep::PeerId player, std::string_view weapon) {
    ::game::DamageSource source{};
    if (player == mod::app::self()) {
        if (::game::Player* me = local::rig()) source = me->GetDamageSource();
    } else {
        source.entity = enemies::ai_entity(player);
        const net::Peer* he = mod::session::player(player);
        std::string name = he ? he->name : "Another player";
        // He calls himself what he likes, and that is no command to the text of the scoreboard.
        for (size_t at; (at = name.find('<')) != name.npos;) name.replace(at, 1, "‹");
        // The scoreboard calls everybody with the name of the local player "Yourself".
        if (name == "Handy") name += ' ';
        glue::write(source.name, letters::ready(letters::alone(name, he ? he->shapes : letters::Shapes::Unsaid), ::game::FixedString128Bytes::utf8MaxLengthInBytes));  // the game puts it into its text
    }
    glue::write(source.weaponName, weapon);
    return source;
}

}  // namespace coop::combat
