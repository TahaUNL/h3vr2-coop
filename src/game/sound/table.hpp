// What kind of sound each event of the game is: the decisions of docs/SOUND.md as data. The real table comes from
// tools/sounds, which makes it from the owner's own copy of the game; it is not in the repository. The tests have a
// small one of their own.
#pragma once

#include <span>
#include <string>
#include <string_view>

#include "game/sound/sound.hpp"

namespace coop::sound {

/// What a sound can be. The game uses some events for several things, these have several roles; what it is then depends
/// on where it comes from (gate.hpp). The letters are those of docs/SOUND.md and tools/sounds/roles.txt.
enum Role : u16 {
    kHandling = 1 << 0,  // R  a player or a thing of his does something
    kBlow = 1 << 1,      // B  a weapon meets a body
    kClash = 1 << 2,     // C  two things collide
    kMind = 1 << 3,      // H  an enemy: his voice, his decisions. Only the host has them
    kWorked = 1 << 4,    // M  something of the level that the game makes only where somebody works it
    kLevel = 1 << 5,     // W  something of the level, on every machine
    kFigure = 1 << 6,    // E  the body of an enemy, on every machine
    kShot = 1 << 7,      // S  belongs to the shot,
    kImpact = 1 << 8,    // I  the bullet
    kBlast = 1 << 9,     // X  and the explosion
    kPrivate = 1 << 10,  // L  menus, music, lessons
};

/// In place of the row of another sound, Row::others.
inline constexpr i16 kItself = -1, kNothing = -2;

struct Row {
    Event event;
    u16 roles = 0;
    /// The game keeps hold of it after it has begun, to stop it or to change it.
    bool held = false;
    const char* name = "";
    /// What the others hear when a player makes it (others.hpp): the row of what stands in for it, kNothing, or itself; and the intensity that this
    /// gets, below 0: none.
    i16 others = kItself;
    float intensity = -1;
};

/// Rows in the order of their events. A place in it means the same on every machine.
class Table {
public:
    Table() = default;
    explicit Table(std::span<const Row> rows) : rows_(rows) {}

    int size() const { return int(rows_.size()); }
    const Row& operator[](int at) const { return rows_[size_t(at)]; }
    /// -1: the content of the game does not use it.
    int find(const Event&) const;
    int find(std::string_view name) const;
    /// For the log: the last part of its name, "pc_Damage". When the table does not have it, its identifier: "event 0008342b-4336c168-8e6656b2-cd89521d".
    std::string short_name(const Event&) const;

private:
    std::span<const Row> rows_;
};

}  // namespace coop::sound
