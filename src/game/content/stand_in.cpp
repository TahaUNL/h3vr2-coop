// What the others are told instead of a thing that only this game has.
#include "gen/Footlong.Content.Definitions/ItemDef.hpp"
#include "gen/Footlong.Content.Definitions/ItemRoundDef.hpp"
#include "gen/Footlong.Content.Definitions/ItemSosigHoldableDef.hpp"
#include "gen/Footlong.Content.Definitions/RoundTypeDef.hpp"
#include "gen/Footlong.Content.Definitions/TagRoundProperty.hpp"
#include "il2/il2.hpp"

#include "game/content.hpp"

#include <bit>
#include <cmath>
#include <cstdlib>
#include <string>
#include <unordered_map>

#include "base/log.hpp"
#include "base/mutation.hpp"

namespace coop::content {

namespace {

constexpr int kNothingLikeIt = -1;
constexpr float kBlunt = 1.5f;  // times the strength of the blow: the game's clubs have 2 and 4, its blades 0.5 and 1

template <class P>
P* property(::game::ItemDef* definition) {
    P* found = nullptr;
    return il2::alive(definition) && definition->TryGetProperty(found) ? found : nullptr;
}

/// Of all that comes with the game and is something of this kind, that which is the least unlike(it).
template <class P, class F>
Index most_like(F&& unlike) {
    Index best = kNone;
    int least = 0;
    for (int i = 0; i < count(); i++) {
        P* other = property<P>(item(Index(i)));
        const int now = other ? unlike(other, Index(i)) : kNothingLikeIt;
        if (now != kNothingLikeIt && (best == kNone || now < least)) best = Index(i), least = now;
    }
    return best;
}

/// What a round does that others see or feel counts more than what else is said of it.
Index like_round(::game::ItemRoundDef* own) {
    using Kind = ::game::TagRoundProperty;
    constexpr u32 kSeen = u32(Kind::Tracer) | u32(Kind::Incendiary) | u32(Kind::HighExplosive) | u32(Kind::ShotShell) | u32(Kind::Blank) | u32(Kind::LessLethal);
    ::game::RoundTypeDef* calibre = own->get_ParentType();
    if (!il2::alive(calibre)) return kNone;
    return most_like<::game::ItemRoundDef>([&](::game::ItemRoundDef* other, Index) {
        if (other->get_ParentType() != calibre) return kNothingLikeIt;
        const u32 differs = u32(other->_properties()) ^ u32(own->_properties());
        return std::popcount(differs & kSeen) * 100 + std::popcount(differs & ~kSeen);
    });
}

/// A gun of an enemy: one that fires the same, from as far. A club or a blade: one that hurts a player as much.
Index like_weapon(::game::ItemDef* definition, ::game::ItemSosigHoldableDef* own) {
    const auto quiet = [](std::string_view name) { return name.find("Suppressed") != name.npos; };
    // The definitions do not tell guns of one kind apart, but one throws three times as much as the other. Then it is what the enemies of the levels have.
    const auto usual = [](std::string_view name) {
        for (const char* one : {"/SosigGun_M9", "/SosigGun_MP7", "/SosigGun_Mk18CQB", "/SosigGun_M1014"})
            if (name.find(one) != name.npos) return true;
        return false;
    };
    const bool is_quiet = quiet(il2::to_utf8(definition->RefId()._refId));
    return most_like<::game::ItemSosigHoldableDef>([&](::game::ItemSosigHoldableDef* other, Index i) {
        const bool gun = own->get_IsFirearm();
        if (gun ? !other->get_IsFirearm() || other->isGrenadeLauncher() != own->isGrenadeLauncher() : other->type() != own->type()) return kNothingLikeIt;
        int unlike = 2 * (quiet(ref_id(i)) != is_quiet) + !usual(ref_id(i));
        if (gun) unlike += 1000 * (other->ammoType() != own->ammoType()) + 100 * (other->type() != own->type()) + 10 * std::abs(int(other->usableRange()) - int(own->usableRange())) + 4 * std::abs(int(other->optimalRange()) - int(own->optimalRange()));
        else unlike += 1000 * ((other->meleeBluntDamageMultiplier() > kBlunt) != (own->meleeBluntDamageMultiplier() > kBlunt)) + 4 * int(std::fabs(other->playerMeleeDamage() - own->playerMeleeDamage())) +
                       4 * int(10 * std::fabs(other->meleeStandoffDist() - own->meleeStandoffDist()));
        return unlike;
    });
}

}  // namespace

Index stand_in(::game::ItemDef* definition) {
    const Index own = index_of(definition);
    if (own != kNone || !only_here(definition) || COOP_MUT("nothing_stands_for_it")) return own;
    static auto& known = *new std::unordered_map<const ::game::ItemDef*, Index>;  // looked for once
    const auto [at, fresh] = known.try_emplace(definition, kNone);
    if (!fresh) return at->second;
    if (auto* round = property<::game::ItemRoundDef>(definition)) at->second = like_round(round);
    else if (auto* weapon = property<::game::ItemSosigHoldableDef>(definition)) at->second = like_weapon(definition, weapon);
    if (at->second != kNone) COOP_INFO("content: for the others %s is %s", il2::name_of(definition).c_str(), std::string(ref_id(at->second)).c_str());
    return at->second;
}

}  // namespace coop::content
