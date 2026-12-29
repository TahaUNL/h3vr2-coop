#include "game/ranges/rules.hpp"

#include <iterator>
#include <utility>

#include "base/mutation.hpp"

namespace coop::ranges {

namespace {

constexpr Answer kYes{};
constexpr Answer kSilentNo{false, nullptr};
constexpr Answer kHostStarts{false, "The host starts the challenges."};
constexpr Answer kHostLoads{false, "Only the host can load a scene."};

struct Row {
    Wish wish;
    Answer host, guest;  // alone: always yes
};
constexpr Row kTable[] = {
    {Wish::Timed, kYes, kHostStarts},
    {Wish::Course, kYes, kHostStarts},
    {Wish::SavedScene, kYes, kHostLoads},
    {Wish::Scenario, kYes, kSilentNo},
    {Wish::Dispense, kYes, kSilentNo},
};
static_assert(std::size(kTable) == size_t(kWishes) && [] {
    for (size_t i = 0; i < std::size(kTable); i++)
        if (kTable[i].wish != Wish(i)) return false;
    return true;
}(), "answer() finds a row by its place");

}  // namespace

Answer answer(Wish wish, Who who) {
    if (who == Who::Alone) return kYes;
    if (COOP_MUT("guests_fill_dispensers") && wish == Wish::Dispense) return kYes;
    if (COOP_MUT("a_guest_starts_the_course") && wish == Wish::Course) return kYes;
    const Row& row = kTable[size_t(wish)];
    return who == Who::Host ? row.host : row.guest;
}

End on_death(const Chosen& c) {
    if (COOP_MUT("death_ends_what_does_not_run") && c.any) return c.course ? End::FailCourse : End::FailTimed;
    if (!c.any || !c.running) return End::Nothing;
    return c.course ? End::FailCourse : End::FailTimed;
}

End on_reset(const Chosen& c) {
    if (!c.any) return End::Nothing;
    if (c.running) return c.course ? End::AbandonCourse : End::AbandonTimed;
    return c.card && !COOP_MUT("card_stays_behind") ? End::PutCardAway : End::Nothing;
}

Kit::Sweep Kit::sweep(Who who, const std::vector<ThingId>& carried) {
    Sweep s;
    s.things = std::exchange(given_, {});
    if (who == Who::Alone || COOP_MUT("sweeps_the_range")) return {true, {}};
    if (sets_up_ && !COOP_MUT("own_guns_twice")) s.things.insert(s.things.end(), carried.begin(), carried.end());
    return s;
}

void Kit::goes(const std::vector<ThingId>& carried) {
    if (!COOP_MUT("the_kit_stays_in_his_hand")) given_.insert(given_.end(), carried.begin(), carried.end());
}

}  // namespace coop::ranges
