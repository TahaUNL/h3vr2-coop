// The five who can be locked up in a level and are found by freeing them: who they are, what everybody's save says of them, for whom the
// levels of a game hold them, and whom a run has freed (docs/SCENES.md, 3). Without the game.
#pragma once

#include <array>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "base/bytes.hpp"
#include "game/run/few.hpp"

namespace coop::run {

struct Person {
    std::string_view flag;  // FacilityFlagDef: what the save says of him
    std::string_view name;
};
/// By the flag: the place in it is his number on the way to others. It is the table of the game's content (lab/scenes holds it against that).
inline constexpr std::array<Person, 5> kPeople{{
    {"extref://footlong.base/FacilityFlag/CannedMeat", "Canned Meat"},
    {"extref://footlong.base/FacilityFlag/FoundMerchant_0_StarterMeat", "Starter Meat"},
    {"extref://footlong.base/FacilityFlag/FoundMerchant_1_PocketMeat", "Pocket Meat"},
    {"extref://footlong.base/FacilityFlag/FoundMerchant_2_FashionMeat", "Fashion Meat"},
    {"extref://footlong.base/FacilityFlag/FoundMerchant_3_HoardingMeat", "Hoarding Meat"},
}};
/// -1: nobody of them.
int person_of(std::string_view flag);

/// Of a save, the game's own numbers.
enum : u8 {
    kNeverHeardOf = 0,
    kLockedUp = 1,  // somewhere: the generator of a level asks for this one
    kFound = 2,
};
using Values = std::array<u8, kPeople.size()>;

/// Whom a run has freed: one bit for each of kPeople. The word belongs to the run and to everybody who has been in it.
struct Freed {
    u32 run = 0;  // Been::Run::number. 0: none
    u8 who = 0;
    friend bool operator==(const Freed&, const Freed&) = default;
};
constexpr u8 bit_of(int who) { return u8(1u << who); }
/// Of the last runs that somebody was in, the last one first: whoever was away in one of them can come back when it is long over.
inline constexpr size_t kMostRuns = 5;
using FreedRuns = Few<Freed, kMostRuns>;

/// What a guest says about himself to his host (net::Identity::about).
struct About {
    bool said = false;  // that he has found: he has been asked, and could answer
    Values values{};
    FreedRuns freed;  // as far as he knows
    friend bool operator==(const About&, const About&) = default;
};

/// One byte, and five for each of them.
void write(Writer&, const FreedRuns&);
FreedRuns read_freed(Reader&);
/// Appends to `out`.
void encode(const About&, std::vector<u8>& out);
/// Bytes that make no sense say nothing.
About decode_about(Bytes);

/// The value of him that all generators are told for a level: he can be locked up there as long as one of those who are there has not found him, and
/// the game of one of them knows of him. Else `hosts`, the value of the host's own save. Whoever has said nothing is left out.
i32 for_all(int who, i32 hosts, std::span<const About> guests);

}  // namespace coop::run
