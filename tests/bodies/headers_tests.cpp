// The public headers compile on their own and mean the same as their neighbours.
#include "game/bodies/bodies.hpp"
#include "game/local_player.hpp"
#include "game/puppet/puppet.hpp"

#include "game/enemies/enemies.hpp"
#include "testing.hpp"

namespace coop {

TEST(Headers_LinksHaveOneOrder) {
    CHECK_EQ(int(puppet::kLowerLegs), int(enemies::kLowerLegs));
    CHECK_EQ(int(puppet::kHead), int(enemies::kHead));
    CHECK_EQ(int(puppet::kLinks), int(enemies::kLinks));
    CHECK_EQ(int(puppet::kUpperLegs), int(bodies::kUpperLegs));
    CHECK_EQ(int(puppet::kTorso), int(bodies::kTorso));
}

}  // namespace coop
