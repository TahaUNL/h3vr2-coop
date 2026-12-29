#include "game/bodies/target.hpp"

#include "base/mutation.hpp"

namespace coop::bodies {

void Target::late(const local::Player& me, const puppet::Links& drawn, rep::EntityId entity, bool seen) {
    stands_ = me.there && seen && (me.alive || COOP_MUT("a_watcher_stops_bullets")) && !COOP_MUT("only_the_others_have_a_body");
    if (stands_) {
        shapes_.links = drawn;
        for (int h = 0; h < local::kHands; h++) shapes_.hand[h] = me.hand[h].palm;
    }
    attempt(stage_, "what bullets meet of my player", [&] { stage_.my_shapes(entity, stands_ ? &shapes_ : nullptr); });
}

}  // namespace coop::bodies
