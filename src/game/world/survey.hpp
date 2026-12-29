// What stands in the level: found once when the scene is complete, named, and on a client compared with what
// the host has found in his. The host's list is the truth: it says which things there are, how they are
// named and what each of them said in the beginning. A thing of ours takes over the name of the one of his
// that it is.
#pragma once

#include <array>
#include <string>
#include <vector>

#include "base/math.hpp"
#include "game/world/table.hpp"

namespace coop::world {

using Values = std::array<u64, size_t(kMostValues)>;

/// Something that things belong to: a room, a door between two rooms, a vending machine, a lamp in a corridor.
struct Root {
    enum class Kind : u8 {
        Scene,  // the whole of a scene that is not generated
        Room,   // number `room` of the layout
        Door,   // in `entrance` of `room`; of a door between two rooms the smaller pair
        Loose,  // anything else that was put somewhere: found again by its place
        Halls,  // storey `room` of the halls of a generated level. Has no things: it is only compared
    };
    Kind kind = Kind::Loose;
    u16 room = 0;
    u16 entrance = 0;
    u32 name = 0;  // hash of the name of its prefab; of a room also how it is turned, of halls all their cells
    Vec3 at;
};

struct Found {
    Class cls = Class::None;
    u32 root = 0;  // index in Survey::roots
    u32 path = 0;  // hash of the names of the objects from below the root down to this one
    Vec3 at;
    Values values{};
    u8 private_values = 0;  // bit n: value n is this machine's own business (the lock of a one-way door)
};

/// Filled by the port. Things below one root in the order of the hierarchy, inactive ones too.
struct Survey {
    std::vector<Root> roots;  // all rooms and halls, also those without things
    std::vector<Found> things;
};

/// For Root::name and Found::path: add the names one after the other.
u32 name_hash(const char* text, u32 before = 0);

// ---- the list that the host sends

/// `order`: which thing of `survey` became number i of the list.
void write_list(const Survey& survey, std::vector<u8>& out, std::vector<int>& order);
/// False: not a list.
bool read_list(Bytes, Survey& out);
/// The names of the things of a list, each once. Every machine finds the same ones.
std::vector<Key> keys_of(const Survey& list);

// ---- comparison

struct Comparison {
    Level verdict = Level::Unknown;
    std::vector<int> mine;    // for each thing of the host's list: which one of ours, or -1
    std::vector<int> theirs;  // for each of ours: number in the host's list, or -1: he does not have it
    int differences = 0;      // things that only one of us has
    int other_places = 0;     // rooms and halls that are not the same
    std::vector<std::string> report;  // for the log; the first line is a summary
};

/// `generated`: the level was built by the generator, so it can be another one. That is decided by its rooms and
/// halls alone. Things that differ are no reason to go home, however many they are.
Comparison compare(const Survey& mine, const Survey& list, bool generated);

}  // namespace coop::world
