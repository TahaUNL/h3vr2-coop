#include "game/items/payload.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "base/bytes.hpp"
#include "base/hash.hpp"
#include "base/math.hpp"
#include "base/mutation.hpp"

namespace coop::items {

namespace {

constexpr u8 kPlain = 1, kSaved = 2;  // the first byte; other numbers are for other formats
constexpr size_t kLongestText = 4 << 20;
constexpr size_t kMostExtras = 4096;

/// What a save text looks like. Both sides must have the same: whoever changes this changes the number of the format.
constexpr std::string_view kDictionary =
    R"({"MagazineObjectIndex":-1,"CompoundGroupIndex":-1,"CompoundMagazineIndex":-1,"Version":0}},{"Id":"")"
    R"("StoredItems":[],"StoredApps":[],"StripperClipObjectIndex":-1,"collapsingPosition":1.0,"FlagDef":"extref://footlong.base/")"
    R"("contents":null,"contentsQuantity":0,"purchased":false,"Position":0,"Index":0,"FoldedPos":0.0,"Locked":true,"Angle":0.0,)"
    R"("ReticleIndex":0,"ReticleColorIndex":0,"ReticleIntensityIndex":0,"ColorIndex":0,"BrightnessIndex":0,"Windage":0.0,"Elevation":0.0,)"
    R"("BaseZeroState":{"BaseZeroRange":100.0,"BaseZeroFirearmObjectIndex":0,"BaseZeroFirearmComponentIndex":0,"BaseZeroRound":"extref://footlong.base/","Version":0},)"
    R"("CylinderPos":0.0,"CylinderDisconnected":false,"CranePos":0.0,"CraneVel":0.0,"HammerPos":0.0,"TriggerPos":0.0,"TriggerDisconnected":false,"Chambers":[)"
    R"("Hinge":{"Locked":true,"Angle":0.0},"Hammers":[{"PosNrm":1.0}],"Selector":{"State":"Safe"},"Barrels":[{"Chamber":{"LoadedRound":"extref://footlong.base/","Fired":false}},)"
    R"("BoltAction":{"UnlockPosNrm":0.0,"PullPosNrm":0.0,"HammerPosNrm":1.0,"LoadedRounds":[""],"LoadedRoundsFired":[false],"LoadedRoundsControlled":[false]},)"
    R"("AnimPosNrm":0.0,"RearForwardT":0.0,"RoundCarriers":[{"RoundItemDef":"","RoundFired":false}],)"
    R"("rectMin":[0,0],"rectSize":[1,1],"position":[0.0,0.0,0.0],"rotation":[0.0,0.0,0.0,1.0]},{"contents":{"Objects":[)"
    R"("targetAlignPos":[0.0,0.0,0.0],"targetAlignRot":[0.0,0.0,0.0,1.0],"targetAlignScl":1.0,"spawnLock":false,"harness":false,"Version":0}},)"
    R"({"Id":"","State":{"AttachedObjects":[{"ObjectIndex":1,"MountIndex":0,"AttachPointIndex":0,"RailPosition":0.0,"RailReversed":false,"ThreadedTurns":0.0}],"Version":0}},)"
    R"({"Id":"","State":{"AttachedObjects":[],"Version":0}},{"Id":"","State":{"PosNrm":0.0,"VelNrm":0.0,"Version":0}},)"
    R"({"Objects":[{"ItemDef":"extref://footlong.base/Items/Firearms/","Transform":{"Position":[0.0,0.0,0.0],"Rotation":[0.0,0.0,0.0,1.0]},"InstanceSeed":)"
    R"(,"Components":[{"Id":"Main","State":{"Barrels":[{"Chamber":{"LoadedRound":"","Fired":false}}],"Bolts":[{"PosNrm":0.0,"VelNrm":0.0,"AccelNrm":0.0,)"
    R"("RoundsOnBreeches":["extref://footlong.base/"],"RoundsOnBreechesFired":[false]}],"FCG":{"SelectorPosNrm":[0.0],"TriggerPosNrm":0.0,"HammerPosNrm":0.0,)"
    R"("DisconnectorPosNrm":0.0,"AutoSearPosNrm":0.0,"OpenBoltSearPosNrm":0.0,"SearPosNrm":0.0,"SearDisconnectorPosNrm":0.0,"StrikerDisconnected":false,)"
    R"("DoubleActionHammerDisconnected":false,"HammerCanFire":false,"MaxReachedHammerPos":0.0},"Version":0}},{"Id":"","State":{"MagazineObjectIndex":1,"CompoundGroupIndex":0,"CompoundMagazineIndex":0,"Version":0}}]},)"
    R"({"ItemDef":"extref://footlong.base/Items/Magazines/","Transform":{"Position":[0.0,-0.1,0.0],"Rotation":[0.0,0.0,0.0,1.0]},"InstanceSeed":)"
    R"(,"Components":[{"Id":"Main","State":{"LoadedRounds":[{"ItemDef":"extref://footlong.base/Items/Rounds/","Fired":false},{"ItemDef":"extref://footlong.base/","Fired":false}],"ConnectedCompoundMagazineIndices":null,"Version":0}}]}],)"
    R"("Affixments":[{"ObjectIndices":[0,1],"IsMultiGrab":false}],"GridSize":[2,2],"Version":0})"
    R"("Affixments":[],"GridSize":[1,1],"Version":0})";

Bytes dictionary() { return {reinterpret_cast<const u8*>(kDictionary.data()), kDictionary.size()}; }

void write_extras(Writer& w, const std::vector<Extra>& extras) {
    w.varint(extras.size());
    for (const Extra& e : extras) {
        w.u8(e.part);
        w.u8(u8(e.what));
        w.u8(e.index);
        w.f32(e.value);
    }
}

void read_extras(Reader& r, std::vector<Extra>& extras) {
    extras.resize(r.count(kMostExtras));
    for (Extra& e : extras) {
        e.part = r.u8();
        e.what = r.enumeration(What::Last);
        e.index = r.u8();
        e.value = r.f32();
        if (!std::isfinite(e.value)) r.fail();
    }
}

bool part_of_number(char c) { return (c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' || c == 'E'; }

/// A number at `at`, which goes behind it. `whole`: it is written as one.
double number(std::string_view s, size_t& at, bool& whole) {
    double v = 0;
    int exponent = 0;
    bool negative = false, fraction = false;
    whole = true;
    if (s[at] == '-') negative = true, at++;
    for (; at < s.size() && part_of_number(s[at]); at++) {
        const char c = s[at];
        if (c == '.') {
            whole = false;
            fraction = true;
        } else if (c == 'e' || c == 'E') {
            whole = false;
            int e = 0;
            bool minus = false;
            for (at++; at < s.size() && part_of_number(s[at]); at++) {
                if (s[at] == '-') minus = true;
                else if (s[at] != '+') e = std::min(e * 10 + (s[at] - '0'), 400);
            }
            exponent += minus ? -e : e;
            break;
        } else {
            v = v * 10 + (c - '0');
            if (fraction) exponent--;
        }
    }
    v *= std::pow(10.0, exponent);
    return negative ? -v : v;
}

/// The noise of a position or an angle that has gone through a few matrices, or of a spring that has come to rest.
bool close(double a, double b) { return std::fabs(a - b) <= 5e-4 + 1e-3 * std::max(std::fabs(a), std::fabs(b)); }

/// Numbers that are none are written as words.
bool has_nonsense(std::string_view text) { return text.find("\"NaN\"") != text.npos || text.find("Infinity\"") != text.npos; }

}  // namespace

const char* name_of(What w) {
    static const char* const names[] = {
        "bolt catch",       "round in the extractor", "charging handle", "handle locked back", "spent case on the lifter", "block position", "block open",
        "ejector reset",    "trapdoor",               "trapdoor open",   "barrel open",        "ejector spent",            "next barrel",    "round height",
        "crane unlocked",   "cylinder ejector",       "magazine depth",  "magazine comes out at", "clip depth",            "laser",          "magnification wheel",
        "prism lever",      "sight range",            "bag open",        "bag hangs",          "stuck",                    "pin pulled",     "cap turns",
        "cap off",
        "lever angle",      "lever off",              "ribbon off",      "fuse burns",         "goes off at",              "armed at",       "thrown by",      "rounds left",
        "never stored",     "for sale",               "home",
    };
    static_assert(std::size(names) == size_t(What::Last) + 1);
    return size_t(w) < std::size(names) ? names[size_t(w)] : "?";
}

PayloadCoder::PayloadCoder() : packer_(dictionary()) {}

bool PayloadCoder::write(const Payload& p, std::vector<u8>& out) {
    if (p.extras.size() > kMostExtras || p.text.size() > kLongestText || (!p.plain && has_nonsense(p.text))) return false;
    for (const Extra& e : p.extras)
        if (!std::isfinite(e.value) && !COOP_MUT("sends_not_finite")) return false;
    if (p.plain) {
        Writer w(out);
        w.u8(kPlain);
        w.zigzag(p.seed);
        w.u8(p.spent);
        write_extras(w, p.extras);
        return true;
    }
    raw_.clear();
    Writer w(raw_);
    write_extras(w, p.extras);
    w.raw({reinterpret_cast<const u8*>(p.text.data()), p.text.size()});
    out.push_back(kSaved);
    packer_.pack(raw_, out);
    return true;
}

bool PayloadCoder::read(Bytes bytes, Payload& out) {
    out.plain = false;
    out.seed = 0;
    out.spent = false;
    out.text.clear();
    out.extras.clear();
    Reader r(bytes);
    const u8 form = r.u8();
    if (form == kPlain) {
        const i64 seed = r.zigzag();
        const u8 spent = r.u8();
        if (seed != i32(seed) || spent > 1) r.fail();
        read_extras(r, out.extras);
        out.plain = true;
        out.seed = i32(seed);
        out.spent = spent != 0;
        return r.done();
    }
    if (form != kSaved || !r.ok()) return false;
    raw_.clear();
    if (!unpack(r.rest(), dictionary(), kLongestText + 7 * kMostExtras + 16, raw_)) return false;
    Reader all(raw_);
    read_extras(all, out.extras);
    if (!all.ok()) return false;
    const Bytes text = all.rest();
    out.text.assign(reinterpret_cast<const char*>(text.data()), text.size());
    return true;
}

/// To what a sight is zeroed the game finds out in its first frame, also when it was told by a save. What has not been seen on a machine, because it lies in a bag there, does not know that yet. Goes behind it
/// on both sides; false: both say something.
bool one_is_not_zeroed(std::string_view a, size_t& i, std::string_view b, size_t& j) {
    constexpr std::string_view kState = "\"BaseZeroState\":{", kUnknown = "\"BaseZeroFirearmObjectIndex\":-1";
    if (a.compare(i, kState.size(), kState) != 0 || b.compare(j, kState.size(), kState) != 0 || COOP_MUT("sights_that_were_never_seen_are_others")) return false;
    const size_t a_end = a.find('}', i), b_end = b.find('}', j);
    if (a_end == a.npos || b_end == b.npos) return false;
    if (a.substr(i, a_end - i).find(kUnknown) == a.npos && b.substr(j, b_end - j).find(kUnknown) == b.npos) return false;
    i = a_end, j = b_end;
    return true;
}

/// Which things are one body is a set: in which order the game has joined them is nobody's business. Goes behind it on both sides; false: they are not the same, or it is something else.
bool joins_the_same(std::string_view a, size_t& i, std::string_view b, size_t& j) {
    constexpr std::string_view kIndices = "\"ObjectIndices\":[";
    if (a.compare(i, kIndices.size(), kIndices) != 0 || b.compare(j, kIndices.size(), kIndices) != 0 || COOP_MUT("the_order_of_joining_counts")) return false;
    const size_t a_end = a.find(']', i), b_end = b.find(']', j);
    if (a_end - i != b_end - j || a_end == a.npos) return false;
    const auto numbers = [](std::string_view list) {
        std::vector<std::string_view> all;
        for (size_t at = 0; at < list.size();) {
            const size_t end = std::min(list.find(',', at), list.size());
            all.push_back(list.substr(at, end - at));
            at = end + 1;
        }
        std::sort(all.begin(), all.end());
        return all;
    };
    if (numbers(a.substr(i + kIndices.size(), a_end - i - kIndices.size())) != numbers(b.substr(j + kIndices.size(), b_end - j - kIndices.size()))) return false;
    i = a_end, j = b_end;
    return true;
}

namespace {

/// So far they are the same letter by letter.
size_t alike(std::string_view a, std::string_view b) {
    const size_t most = std::min(a.size(), b.size());
    size_t n = 0;
    for (; n + 64 <= most && std::memcmp(a.data() + n, b.data() + n, 64) == 0; n += 64) {}
    while (n < most && a[n] == b[n]) n++;
    return n;
}

/// Up to there two texts are the same: from here on they have to be looked at, for it can be in the middle of a number, of words, or of something of which more is said than its letters. That is the beginning of some words.
size_t look_from(std::string_view text, size_t end) {
    constexpr size_t kLongest = 1024;  // of what one_is_not_zeroed() and joins_the_same() take as one
    size_t from = 0;
    for (size_t at = 0; (at = text.find('"', at)) != text.npos && at < end;) {
        from = at;
        for (at++; at < text.size() && text[at] != '"';) at += text[at] == '\\' ? 2 : 1;
        at++;
    }
    const size_t least = from > kLongest ? from - kLongest : 0;
    for (const std::string_view name : {std::string_view("\"BaseZeroState\":{"), std::string_view("\"ObjectIndices\":[")})
        if (const size_t at = text.substr(least, from - least).rfind(name); at != text.npos && text.find(name.back() == '{' ? '}' : ']', least + at) >= from) from = least + at;
    return from;
}

}  // namespace

bool same_text(std::string_view a, std::string_view b) {
    // Mostly nothing has changed, or one thing in a bag of many.
    const size_t same = alike(a, b);
    if (same == a.size() && same == b.size()) return true;
    size_t i = look_from(a, same), j = i;
    bool quoted = false;
    while (i < a.size() && j < b.size()) {
        if (!quoted && a[i] == '"' && (one_is_not_zeroed(a, i, b, j) || joins_the_same(a, i, b, j))) continue;
        if (!quoted && part_of_number(a[i]) && part_of_number(b[j]) && (a[i] == '-' || (a[i] >= '0' && a[i] <= '9'))) {
            bool a_whole, b_whole;
            const double x = number(a, i, a_whole), y = number(b, j, b_whole);
            if (a_whole != b_whole || (a_whole || COOP_MUT("noise_counts") ? x != y : !close(x, y))) return false;
            continue;
        }
        if (a[i] != b[j]) return false;
        if (a[i] == '\\' && i + 1 < a.size() && j + 1 < b.size()) {
            if (a[++i] != b[++j]) return false;
        } else if (a[i] == '"') {
            quoted = !quoted;
        }
        i++, j++;
    }
    return i == a.size() && j == b.size();
}

bool same_extras(std::span<const Extra> a, std::span<const Extra> b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const Extra& x, const Extra& y) {
        return x.part == y.part && x.what == y.what && x.index == y.index && (close(x.value, y.value) || COOP_MUT("extras_do_not_count"));
    });
}

bool same_state(const Payload& a, const Payload& b) {
    if (a.plain != b.plain || a.extras.size() != b.extras.size()) return false;
    if (a.plain ? a.seed != b.seed || a.spent != b.spent : !same_text(a.text, b.text)) return false;
    return same_extras(a.extras, b.extras);
}

u64 identity_of(const Payload& p) {
    Digest d;
    d.add(p.plain ? mix64(u64(u32(p.seed)) << 1 | u64(p.spent)) : hash64({reinterpret_cast<const u8*>(p.text.data()), p.text.size()}));
    for (const Extra& e : p.extras) d.add(u64(e.part) << 48 | u64(e.what) << 40 | u64(e.index) << 32 | std::bit_cast<u32>(e.value));
    return d.value() | 1;
}

}  // namespace coop::items
