#include "game/world/table.hpp"

#include <array>

#include "base/hash.hpp"

namespace coop::world {

namespace {

constexpr u64 kAnyItem = 0xFFFFFFFF;  // entity ids are 32 bits

constexpr ValueRules kDoor[] = {
    {.name = "open", .in_hub = true, .blocked_by = door::kLocked},
    {.name = "locked"},
};
constexpr ValueRules kCardSlot[] = {{.name = "accepted", .one_way = true}};
constexpr ValueRules kLaserFrame[] = {{.name = "type", .most = 4}};
constexpr ValueRules kFuseBox[] = {{.name = "pulled", .one_way = true}};
constexpr ValueRules kBreakable[] = {{.name = "broken", .one_way = true}};
constexpr ValueRules kVanishing[] = {{.name = "destroyed", .one_way = true, .gone = true}};
constexpr ValueRules kCoilPort[] = {{.name = "open", .in_hub = true}};
constexpr ValueRules kPlugSocket[] = {{.name = "plug", .most = kAnyItem, .item = true, .in_hub = true}};
constexpr ValueRules kChipSocket[] = {
    {.name = "chip", .most = kAnyItem, .item = true, .in_hub = true},
    {.name = "locked", .in_hub = true},
};
constexpr ValueRules kPopTarget[] = {{.name = "fallen", .in_hub = true}};
constexpr ValueRules kMerchant[] = {{.name = "free", .one_way = true, .for_each = true}};
constexpr u64 of_all(int bits) { return (u64(1) << (bits * rep::kMaxPeers)) - 1; }
constexpr ValueRules kAirlock[] = {{.name = "players", .most = of_all(airlock::kBits), .own_part = airlock::kBits}};
constexpr ValueRules kVendingMachine[] = {
    {.name = "app", .most = vending_machine::kMostApp, .in_hub = true, .leads = true},
    {.name = "needs", .most = of_all(vending_machine::kBits), .own_part = vending_machine::kBits, .stays = vending_machine::kHere, .in_hub = true},
};

constexpr std::array<ClassRules, size_t(kClasses)> kTable = [] {
    std::array<ClassRules, size_t(kClasses)> t{};
    const auto set = [&t](Class c, ClassRules rules) { t[size_t(c)] = rules; };
    set(Class::None, {.name = "nothing"});
    set(Class::Door, {.name = "door", .values = kDoor, .acts_alone = true});
    set(Class::CardSlot, {.name = "card slot", .values = kCardSlot});
    set(Class::LaserFrame, {.name = "laser frame", .values = kLaserFrame});
    set(Class::FuseBox, {.name = "fuse box", .values = kFuseBox});
    set(Class::Breakable, {.name = "breakable", .values = kBreakable});
    set(Class::NaniteCube, {.name = "nanite cube", .values = kVanishing, .acts_alone = true});
    set(Class::Bar, {.name = "bar", .values = kVanishing});
    set(Class::SoundSensor, {.name = "sound sensor", .values = kVanishing});
    set(Class::CoilPort, {.name = "coil port", .values = kCoilPort});
    set(Class::PlugSocket, {.name = "plug socket", .values = kPlugSocket});
    set(Class::ChipSocket, {.name = "chip socket", .values = kChipSocket});
    set(Class::PopTarget, {.name = "pop target", .values = kPopTarget});
    set(Class::Merchant, {.name = "merchant", .values = kMerchant});
    set(Class::Lever, {.name = "lever", .by_hand = true});
    set(Class::Airlock, {.name = "airlock", .values = kAirlock});
    set(Class::Turret, {.name = "turret"});
    set(Class::AmmoTerminal, {.name = "ammunition terminal"});
    set(Class::VendingMachine, {.name = "vending machine", .values = kVendingMachine});
    set(Class::Crate, {.name = "crate", .by_hand = true});
    return t;
}();

static_assert([] {
    for (const ClassRules& c : kTable) {
        if (!c.name || c.values.size() > size_t(kMostValues)) return false;
        for (const ValueRules& v : c.values)
            if (v.blocked_by >= int(c.values.size()) || (v.gone && !v.one_way)) return false;
    }
    return true;
}());

}  // namespace

const ClassRules& rules_of(Class c) { return kTable[size_t(c) < kTable.size() ? size_t(c) : 0]; }

Key part_key(Key whole, u32 part) { return Digest().add(whole).add(part + 1).value(); }

Key item_part_key(rep::EntityId item, u32 path) { return Digest().add(0x6974656D).add(item).add(path).value(); }

}  // namespace coop::world
