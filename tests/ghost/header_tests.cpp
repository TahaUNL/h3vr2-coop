#include "game/content.hpp"
#include "game/ghost/ghost.hpp"
#include "testing.hpp"

TEST(Headers_Compile) { CHECK(coop::content::kNone == 0xFFFF); }
