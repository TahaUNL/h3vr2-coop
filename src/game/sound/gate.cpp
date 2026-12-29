#include "game/sound/gate.hpp"

#include <span>

#include "base/mutation.hpp"

namespace coop::sound {

namespace {

using Is = Source::Is;

struct Rule {
    u16 roles;
    Verdict verdict;
};

// For each source: the first rule that names a role of the event decides. No rule: Play, because every machine makes
// it by itself or it is nobody else's business.
constexpr Rule kNowhere[] = {
    {kShot | kImpact | kPrivate | kFigure, Verdict::Play},
    {kBlow | kWorked, Verdict::Tell},
    {kLevel, Verdict::Play},
    // Parts of grenades, folding stocks, a hand on a wall. Before the explosions: these always give their object, so what
    // sounds like one here is a capsule that somebody else has crushed.
    {kHandling, Verdict::Ask},
};
constexpr Rule kUnknown[] = {
    {kShot | kImpact | kBlast | kPrivate | kFigure | kLevel, Verdict::Play},
    {kBlow | kWorked, Verdict::Tell},
    {kHandling, Verdict::Ask},  // a box that falls apart is gone before it is heard
};
constexpr Rule kMe[] = {
    {kPrivate, Verdict::Play},  // his menus
    {kHandling | kBlow, Verdict::Tell},
};
constexpr Rule kMyItem[] = {
    {kShot, Verdict::Play},
    {kHandling | kBlow | kMind, Verdict::Tell},  // on the host also what enemies have in their hands
};
constexpr Rule kSettling[] = {
    {kShot, Verdict::Play},
    {kBlow, Verdict::Tell},
    {kHandling | kMind, Verdict::Swallow},
};
/// In my stash, on a shelf of my shop, behind glass: the others do not see it. Or it comes out of my bag right now.
constexpr Rule kPutAway[] = {
    {kBlow, Verdict::Tell},
    {kHandling, Verdict::Ask},
};
constexpr Rule kOthersItem[] = {
    {kShot, Verdict::Play},                      // its owner has fired, and combat shows it
    {kBlow, Verdict::Tell},                      // an enemy's blade has hit my player
    {kHandling | kMind, Verdict::Swallow},       // its script runs here too
};
constexpr Rule kMyEnemy[] = {{kBlow | kMind, Verdict::Tell}};
constexpr Rule kHisPicture[] = {
    {kBlow, Verdict::Tell},
    {kMind | kHandling, Verdict::Swallow},
};
constexpr Rule kPlayer[] = {
    {kBlow, Verdict::Tell},
    {kHandling | kMind, Verdict::Swallow},
};
constexpr Rule kMachine[] = {{kWorked | kHandling, Verdict::Tell}};
constexpr Rule kLevelThing[] = {
    {kLevel | kPrivate, Verdict::Play},
    {kWorked | kHandling | kBlow, Verdict::Tell},  // also what my hand takes out of a crate or a shelf
};
constexpr Rule kMadeHere[] = {
    {kMind, Verdict::Tell},
    {kLevel | kPrivate, Verdict::Play},
    {kWorked | kHandling | kBlow, Verdict::Tell},
};

std::span<const Rule> rules_for(const Source& s) {
    switch (s.is) {
        case Is::Nowhere: return kNowhere;
        case Is::Unknown: return kUnknown;
        case Is::Own: return COOP_MUT("everybody_hears_his_own_people") ? std::span<const Rule>(kUnknown) : std::span<const Rule>();
        case Is::Me: return kMe;
        case Is::Item:
            if (s.settling && !COOP_MUT("new_things_rattle")) return kSettling;
            if (s.carried) return kMyItem;
            if (s.entity == rep::kNoEntity) return kPutAway;
            return s.mine || COOP_MUT("others_things_are_told") ? std::span<const Rule>(kMyItem) : kOthersItem;
        case Is::Enemy: return s.mine ? std::span<const Rule>(kMyEnemy) : kHisPicture;
        case Is::Player: return kPlayer;
        case Is::Machine: return kMachine;
        case Is::Level: return s.mine ? std::span<const Rule>(kMadeHere) : kLevelThing;
    }
    return {};
}

}  // namespace

Verdict decide(u16 roles, const Source& s, Because because) {
    if (because == Because::OfUs) return Verdict::Play;
    // A sound that nobody has seen in the content: what my hands and my things do is told all the same.
    if (roles == 0) roles = s.is == Is::Me || s.is == Is::Item ? u16(kHandling) : u16(0);
    if (COOP_MUT("level_is_told") && s.is == Is::Level && (roles & kLevel)) return Verdict::Tell;
    if (COOP_MUT("menus_are_told") && s.is == Is::Me) roles &= u16(~kPrivate);

    if (s.is == Is::Enemy && s.person && !s.cry && (roles & (kMind | kHandling)) && !(roles & kBlow) && !COOP_MUT("he_talks_for_all")) return Verdict::Play;
    for (const Rule& rule : rules_for(s)) {
        if (!(rule.roles & roles)) continue;
        if (because != Because::OfRegistry || rule.verdict == Verdict::Play || rule.verdict == Verdict::Swallow) return rule.verdict;
        // Somebody has done this elsewhere, and he tells how it sounded. What comes from here: what an enemy says to it, and
        // what my own hands do, which get something or have to let go.
        const bool from_here = (s.is == Is::Enemy && s.mine && (roles & kMind) && !COOP_MUT("enemies_suffer_in_silence")) ||
                               (s.is == Is::Me && !COOP_MUT("my_hands_are_somebody_elses"));
        return from_here ? Verdict::Tell : Verdict::Swallow;
    }
    return Verdict::Play;
}

Verdict decide_clash(const Source& s) {
    if (s.is != Is::Item && s.is != Is::Enemy) return Verdict::Play;  // every machine has its own splinters
    if (s.is == Is::Item) {
        if (s.settling) return Verdict::Swallow;
        if (s.carried) return Verdict::Tell;
        if (s.entity == rep::kNoEntity) return Verdict::Play;
    }
    return s.mine ? Verdict::Tell : Verdict::Swallow;
}

}  // namespace coop::sound
