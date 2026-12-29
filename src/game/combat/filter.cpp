#include "game/combat/filter.hpp"

#include <algorithm>
#include <iterator>

#include "base/hash.hpp"
#include "base/mutation.hpp"

namespace coop::combat {

// ---- Projectiles

namespace {
const Projectile kMine;
}

Projectiles::Projectiles() : slots_(4096) {}

/// Where it is, or the free place where it would be.
size_t Projectiles::place(u64 id) const {
    const size_t mask = slots_.size() - 1;
    size_t at = size_t(mix64(id)) & mask;
    while (slots_[at].id != 0 && slots_[at].id != id) at = (at + 1) & mask;
    return at;
}

void Projectiles::add(u64 id, const Projectile& what, double now) {
    if (id == 0) return;
    if ((used_ + 1) * 2 > slots_.size()) grow();
    Slot& slot = slots_[place(id)];
    if (slot.id == 0) used_++;
    slot = {id, now, what};
}

const Projectile& Projectiles::find(u64 id) const {
    if (id == 0) return kMine;
    const Slot& slot = slots_[place(id)];
    return slot.id == id ? slot.what : kMine;
}

void Projectiles::remove(size_t at) {
    const size_t mask = slots_.size() - 1;
    slots_[at] = {};
    used_--;
    if (COOP_MUT("leaves_holes")) return;
    // Those behind it may have moved on because this place was taken.
    for (size_t i = (at + 1) & mask; slots_[i].id != 0; i = (i + 1) & mask) {
        const Slot moved = slots_[i];
        slots_[i] = {};
        slots_[place(moved.id)] = moved;
    }
}

void Projectiles::grow() {
    std::vector<Slot> old(slots_.size() * 2);
    old.swap(slots_);
    next_ = 0;
    for (const Slot& slot : old)
        if (slot.id != 0) slots_[place(slot.id)] = slot;
}

void Projectiles::clear() {
    std::fill(slots_.begin(), slots_.end(), Slot{});
    used_ = 0;
}

void Projectiles::tidy(double now) {
    for (int i = 0; i < 64 && used_ > 0; i++) {
        next_ = (next_ + 1) & (slots_.size() - 1);
        // After a removal another one may have come to this place.
        while (slots_[next_].id != 0 && now - slots_[next_].since > (COOP_MUT("forgets_too_soon") ? 1.0 : kLongestLife)) remove(next_);
    }
}

// ---- the table

namespace {

struct Row {
    Thing thing;
    bool here;
    u8 own, shared, ghost;
};

// Every hit counts exactly once: where the thing is decided about. An own shot is found on the machine of the
// shooter only; a shared one on every machine, so there each looks after its own things.
constexpr Row kTable[] = {
    //                          my player's     enemies, turrets,  another
    //                                          fragments          player's
    {Thing::Scenery, true,      kKeep,          kKeep,             kKeep},
    {Thing::Scenery, false,     kKeep,          kKeep,             kKeep},
    {Thing::Level,   true,      kKeep,          kKeep,             kShow},
    {Thing::Level,   false,     kKeep,          kShow,             kShow},
    {Thing::Loose,   true,      kKeep,          kKeep,             kShow},
    {Thing::Loose,   false,     kTake | kKeep,  kShow,             kShow},
    {Thing::Player,  true,      kKeep,          kKeep,             kNothing},  // his machine tells me when it was a hit
    {Thing::Player,  false,     kTell | kShow,  kShow,             kShow},
    {Thing::Friend,  true,      kNothing,       kNothing,          kNothing},
    {Thing::Friend,  false,     kShow,          kShow,             kShow},     // one sees that it does nothing
    {Thing::Enemy,   true,      kKeep,          kKeep,             kShow},
    {Thing::Enemy,   false,     kKeep,          kShow,             kShow},     // guards on his picture write down what
    {Thing::Drone,   true,      kKeep,          kKeep,             kShow},     // it would do and stop it there
    {Thing::Drone,   false,     kTell | kShow,  kShow,             kShow},     // its picture must not go off here
};

constexpr bool complete() {
    if (std::size(kTable) != size_t(kThings) * 2) return false;
    for (size_t i = 0; i < std::size(kTable); i++)
        if (kTable[i].thing != Thing(i / 2) || kTable[i].here != (i % 2 == 0)) return false;
    return true;
}
static_assert(complete(), "decide() finds a row by its place");

}  // namespace

u8 decide(Thing thing, bool here, Tag tag) {
    const Row& row = kTable[size_t(thing) * 2 + (here ? 0 : 1)];
    if (COOP_MUT("ghosts_hurt_me") && thing == Thing::Player && here) return kKeep;
    if (COOP_MUT("shared_shots_hurt_all") && thing == Thing::Player && tag == Tag::Shared) return here ? kKeep : kTell | kShow;
    if (COOP_MUT("pictures_cannot_be_shot") && thing == Thing::Enemy && !here) return kShow;
    if (COOP_MUT("ghosts_open_doors") && thing == Thing::Level && tag == Tag::Ghost) return kKeep;
    switch (tag) {
        case Tag::Own: return row.own;
        case Tag::Shared: return row.shared;
        case Tag::Ghost: return row.ghost;
    }
    return kNothing;
}

}  // namespace coop::combat
