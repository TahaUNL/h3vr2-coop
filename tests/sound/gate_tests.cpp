// The table of the gate: whatever happens is heard once on every machine, although each of them asks its own gate only.
#include "game/sound/gate.hpp"

#include <array>
#include <functional>
#include <string>

#include "made_up_table.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::sound;

namespace {

using Is = Source::Is;

constexpr int kMachines = 4;

Source from(Is is, bool mine = false, rep::EntityId entity = 5) {
    Source s;
    s.is = is;
    s.mine = mine;
    s.entity = entity;
    return s;
}
Source item(bool mine, bool carried = false) {
    Source s = from(Is::Item, mine);
    s.carried = carried;
    return s;
}
/// One of the people one can talk to: every machine has him, and the host's is the real one.
Source person(bool mine, bool cry = false) {
    Source s = from(Is::Enemy, mine);
    s.person = true;
    s.cry = cry;
    return s;
}
Source put_away(bool carried) {
    Source s = item(true, carried);
    s.entity = rep::kNoEntity;
    return s;
}

/// What the game of one machine makes of the deed.
struct Native {
    bool is = false;
    Source source;
    Because because = Because::OfPlay;
};

/// `machine`: on which; `doer`: who has done it; `owner`: whose thing it is.
struct Deed {
    const char* what;
    int sound;
    std::function<Native(int machine, int doer, int owner)> on;
    enum class For : u8 { Everybody, TheDoer, Nobody } heard_by = For::Everybody;
};

Native nothing() { return {}; }
Native here(const Source& s, Because b = Because::OfPlay) { return {true, s, b}; }
/// What he has done himself, or what comes of it elsewhere.
Because because(int machine, int doer) { return machine == doer ? Because::OfPlay : Because::OfRegistry; }

const Deed kDeeds[] = {
    {"a hand takes something", kGrip, [](int m, int d, int) { return m == d ? here(from(Is::Me)) : nothing(); }},
    {"his hand gets what a friend has given him: the mod puts it there", kGrip,
     [](int m, int d, int) { return m == d ? here(from(Is::Me), Because::OfRegistry) : nothing(); }},
    {"a bolt goes back in his hand", kBolt, [](int m, int d, int) { return m == d ? here(item(true, true)) : nothing(); }},
    {"a thing that lies around talks: its script runs everywhere", kBolt, [](int m, int, int o) { return here(item(m == o)); }},
    {"he has just taken it, and it is not his yet", kBolt, [](int m, int d, int o) { return m == d ? here(item(d == o, true)) : nothing(); }},
    {"a thing from his bag, that the others do not see", kBolt, [](int m, int d, int) { return m == d ? here(put_away(true)) : nothing(); }},
    {"the mod builds it: its parts find their places", kBolt,
     [](int m, int, int o) {
         Source s = item(m == o);
         s.settling = true;
         return here(s);
     },
     Deed::For::Nobody},
    {"the mod puts a magazine into it", kBolt, [](int m, int, int o) { return m == o ? nothing() : here(item(false), Because::OfRegistry); }, Deed::For::Nobody},
    {"his blade in an enemy", kStab, [](int m, int d, int) { return m == d ? here(from(Is::Enemy, m == 0)) : nothing(); }},
    {"his blade in another player", kStab, [](int m, int d, int) { return m == d ? here(from(Is::Player)) : nothing(); }},
    {"his blade in a merchant whom only he has found", kStab, [](int m, int d, int) { return m == d ? here(from(Is::Own)) : nothing(); }, Deed::For::TheDoer},
    {"an enemy's blade in him", kStab, [](int m, int d, int) { return m == d ? here(item(m == 0)) : nothing(); }},
    {"an enemy speaks", kVoice, [](int m, int, int) { return m == 0 ? here(from(Is::Enemy, true)) : nothing(); }},
    {"an enemy cries out, hit by a guest", kVoice, [](int m, int, int) { return m == 0 ? here(from(Is::Enemy, true), Because::OfRegistry) : nothing(); }},
    {"an enemy speaks, and his pictures want to speak too", kVoice, [](int m, int, int) { return here(from(Is::Enemy, m == 0)); }},
    {"an enemy reloads", kReload, [](int m, int, int) { return m == 0 ? here(from(Is::Enemy, true)) : nothing(); }},
    {"a drone hoots", kHorn, [](int m, int, int) { return m == 0 ? here(from(Is::Enemy, true)) : nothing(); }},
    {"a merchant greets whoever comes to him", kVoice, [](int m, int d, int) { return m == d ? here(person(m == 0)) : nothing(); }, Deed::For::TheDoer},
    {"a merchant takes something out of his hand", kReload, [](int m, int d, int) { return m == d ? here(person(m == 0)) : nothing(); }, Deed::For::TheDoer},
    {"a merchant cries out, hit by a guest", kVoice, [](int m, int, int) { return m == 0 ? here(person(true, true), Because::OfRegistry) : nothing(); }},
    {"a merchant cries out, and the others want to cry too", kVoice, [](int m, int, int) { return here(person(m == 0, true)); }},
    {"his blade in a merchant", kStab, [](int m, int d, int) { return m == d ? here(person(m == 0)) : nothing(); }},
    {"a merchant whom only he has found speaks", kVoice, [](int m, int d, int) { return m == d ? here(from(Is::Own)) : nothing(); }, Deed::For::TheDoer},
    {"he pays at that one's scanner", kButton, [](int m, int d, int) { return m == d ? here(from(Is::Own)) : nothing(); }, Deed::For::TheDoer},
    {"an enemy comes out of a tube", kVoice, [](int m, int, int) { return m == 0 ? here(from(Is::Level, true)) : nothing(); }},
    {"his own merchant comes out of a tube", kVoice, [](int m, int d, int) { return m == d ? here(from(Is::Level)) : nothing(); }, Deed::For::TheDoer},
    {"an enemy goes into a grinder", kGrinding, [](int m, int, int) { return m == 0 ? here(from(Is::Level, true)) : nothing(); }},
    {"his own merchant goes into a grinder", kGrinding, [](int m, int d, int) { return m == d ? here(from(Is::Level)) : nothing(); }, Deed::For::TheDoer},
    {"he leaves through a grinder, and everybody is shown that", kGrinding, [](int, int, int) { return here(from(Is::Nowhere)); }},
    {"an enemy walks", kStepping, [](int m, int, int) { return here(from(Is::Enemy, m == 0)); }},
    {"an enemy falls apart", kStepping, [](int m, int, int) { return here(from(Is::Enemy, m == 0), because(m, 0)); }},
    {"he shoots", kGunshot, [](int m, int d, int) { return m == d ? here(item(true, true)) : here(from(Is::Unknown), Because::OfRegistry); }},
    {"he shoots, and his gun is a picture that is known", kGunshot, [](int m, int d, int) { return here(item(m == d), because(m, d)); }},
    {"a bullet hits a wall", kRicochet, [](int, int, int) { return here(from(Is::Nowhere)); }},
    {"a bullet hits metal", kArmour, [](int, int, int) { return here(from(Is::Nowhere)); }},
    {"a bullet hits his armour", kArmour, [](int m, int d, int) { return m == d ? here(from(Is::Me)) : nothing(); }},
    {"an explosion", kBoom, [](int, int, int) { return here(from(Is::Unknown)); }},
    {"an explosion that sounds like a capsule", kCapsule, [](int, int, int) { return here(from(Is::Unknown)); }},
    {"he crushes a capsule", kCapsule, [](int m, int d, int) { return m == d ? here(item(true, true)) : nothing(); }},
    {"he crushes a capsule, and combat shows that with its sound", kCapsule,
     [](int m, int d, int) { return m == d ? here(item(true, true)) : here(from(Is::Nowhere), Because::OfRegistry); }},
    {"he pulls a lever", kLever, [](int m, int d, int) { return here(from(Is::Level), because(m, d)); }},
    {"a door opens", kSliding, [](int m, int d, int) { return here(from(Is::Level), because(m, d)); }},
    {"the shelf of his vending machine comes out", kSliding, [](int m, int d, int) { return m == d ? here(from(Is::Machine)) : nothing(); }},
    {"he takes something out of a crate", kGrip, [](int m, int d, int) { return m == d ? here(from(Is::Level)) : nothing(); }},
    {"he takes something out of his stash", kGrip, [](int m, int d, int) { return m == d ? here(from(Is::Machine)) : nothing(); }},
    {"he presses a button", kButton, [](int m, int d, int) { return m == d ? here(from(Is::Machine)) : nothing(); }},
    {"he pulls the lever of his own tube", kSliding, [](int m, int d, int) { return m == d ? here(from(Is::Machine)) : nothing(); }},
    {"he presses a button that nobody has recognised", kButton, [](int m, int d, int) { return m == d ? here(from(Is::Level)) : nothing(); }},
    {"he presses a button, and the others press it too", kButton, [](int m, int d, int) { return here(from(Is::Level), because(m, d)); }},
    {"he throws a coin into the machine", kCoin, [](int m, int d, int) { return m == d ? here(from(Is::Nowhere)) : nothing(); }},
    {"he works the screen of a machine", kTick, [](int m, int d, int) { return m == d ? here(from(Is::Machine)) : nothing(); }},
    {"he works a cash machine", kSelect, [](int m, int d, int) { return m == d ? here(from(Is::Machine)) : nothing(); }},
    {"he locks his bag", kSelect, [](int m, int d, int) { return m == d ? here(item(true, true)) : nothing(); }},
    {"he looks through his menu", kTick, [](int m, int d, int) { return m == d ? here(from(Is::Nowhere)) : nothing(); }, Deed::For::TheDoer},
    {"he looks through his menu, at his arm", kSelect, [](int m, int d, int) { return m == d ? here(from(Is::Me)) : nothing(); }, Deed::For::TheDoer},
    {"his lesson", kSelect, [](int m, int d, int) { return m == d ? here(from(Is::Level)) : nothing(); }, Deed::For::TheDoer},
    {"his toast", kMenu, [](int m, int d, int) { return m == d ? here(from(Is::Nowhere)) : nothing(); }, Deed::For::TheDoer},
    {"his music", kSong, [](int m, int d, int) { return m == d ? here(from(Is::Unknown)) : nothing(); }, Deed::For::TheDoer},
    {"something new in his hand", kStrange, [](int m, int d, int) { return m == d ? here(item(true, true)) : nothing(); }},
    {"something new that lies around", kStrange, [](int m, int, int o) { return here(item(m == o)); }},
    {"something new in the level", kStrange, [](int, int, int) { return here(from(Is::Level)); }},
};

u16 roles_of(int sound) { return sound == kStrange ? u16(0) : kMadeUp[sound].roles; }

}  // namespace

TEST(Gate_WhateverHappensIsHeardOnceEverywhere) {
    int combinations = 0;
    for (const Deed& deed : kDeeds)
        for (int doer = 0; doer < kMachines; doer++)
            for (int owner = 0; owner < kMachines; owner++) {
                std::array<int, kMachines> heard{};
                for (int m = 0; m < kMachines; m++) {
                    const Native n = deed.on(m, doer, owner);
                    if (!n.is) continue;
                    const Verdict v = decide(roles_of(deed.sound), n.source, n.because);
                    CHECK_MSG(v != Verdict::Ask, "%s: what is near does not matter here", deed.what);
                    if (v != Verdict::Swallow) heard[size_t(m)]++;
                    if (v == Verdict::Tell)
                        for (int other = 0; other < kMachines; other++) heard[size_t(other)] += other != m;
                }
                combinations++;
                for (int m = 0; m < kMachines; m++) {
                    const int right = deed.heard_by == Deed::For::Everybody ? 1 : deed.heard_by == Deed::For::TheDoer ? m == doer : 0;
                    CHECK_MSG(heard[size_t(m)] == right, "%s (by %d, thing of %d): heard %d times on machine %d instead of %d", deed.what, doer, owner,
                              heard[size_t(m)], m, right);
                }
            }
    std::printf("    %d deeds, %d combinations\n", int(std::size(kDeeds)), combinations);
}

TEST(Gate_APlaceWithoutAnObjectAsksWhatIsNear) {
    // Parts of grenades, stocks that fold, a box that has just fallen apart.
    CHECK(decide(kHandling, from(Is::Nowhere), Because::OfPlay) == Verdict::Ask);
    CHECK(decide(kHandling, from(Is::Unknown), Because::OfPlay) == Verdict::Ask);
    // In my stash, or on its way out of my bag into my hand.
    CHECK(decide(kHandling, put_away(false), Because::OfPlay) == Verdict::Ask);
    // What the registry has brought about here was told by who has done it.
    CHECK(decide(kHandling, from(Is::Nowhere), Because::OfRegistry) == Verdict::Swallow);
    // What can come from somewhere else does not depend on my hand being near.
    for (u16 other : {kShot, kImpact, kBlast, kPrivate, kFigure, kLevel})
        for (Is is : {Is::Nowhere, Is::Unknown}) {
            const Verdict v = decide(u16(kHandling | other), from(is), Because::OfPlay);
            // An explosion always gives its object.
            CHECK(v == (other == kBlast && is == Is::Nowhere ? Verdict::Ask : Verdict::Play));
        }
}

TEST(Gate_NothingIsHeldBackInQuiet) {
    for (u16 role = 1; role <= kPrivate; role = u16(role << 1))
        for (int is = 0; is < Source::kIs; is++)
            for (bool mine : {false, true}) {
                Source s = from(Is(is), mine);
                CHECK(decide(role, s, Because::OfUs) == Verdict::Play);
                s.settling = true;
                CHECK(decide(role, s, Because::OfUs) == Verdict::Play);
            }
}

TEST(Gate_WhatEveryMachineMakesIsNeitherToldNorSwallowed) {
    for (u16 role : {kShot, kImpact, kBlast, kLevel, kFigure, kPrivate})
        for (int is = 0; is < Source::kIs; is++)
            for (int bits = 0; bits < 8; bits++)
                for (Because b : {Because::OfPlay, Because::OfRegistry}) {
                    Source s = from(Is(is), bits & 1);
                    s.carried = bits & 2;
                    s.settling = bits & 4;
                    CHECK_MSG(decide(role, s, b) == Verdict::Play, "role %d from %d, bits %d", int(role), is, bits);
                }
}

TEST(Gate_AClashIsToldByTheOwnerOfTheThing) {
    CHECK(decide_clash(item(true)) == Verdict::Tell);
    CHECK(decide_clash(item(false)) == Verdict::Swallow);
    CHECK(decide_clash(item(false, true)) == Verdict::Tell);  // just taken
    CHECK(decide_clash(from(Is::Enemy, true)) == Verdict::Tell);
    CHECK(decide_clash(from(Is::Enemy, false)) == Verdict::Swallow);
    CHECK(decide_clash(put_away(true)) == Verdict::Tell);
    CHECK(decide_clash(put_away(false)) == Verdict::Play);  // falls from the shelf of my own shop
    // Every machine has its own splinters and spent cases.
    for (Is is : {Is::Unknown, Is::Own, Is::Level, Is::Machine, Is::Nowhere}) CHECK(decide_clash(from(is, true)) == Verdict::Play);
    Source new_one = item(true);
    new_one.settling = true;
    CHECK(decide_clash(new_one) == Verdict::Swallow);
}
