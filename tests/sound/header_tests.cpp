// The public header stands alone, and what it promises without a session.
#include "game/sound/sound.hpp"

#include "testing.hpp"

using namespace coop;

TEST(Header_AnEventIsNoneUntilItIsNamed) {
    const sound::Event none, one{{0, 0, 0, 1}}, same{{0, 0, 0, 1}};
    CHECK(!none);
    CHECK(bool(one));
    CHECK(one == same);
}

TEST(Header_QuietScopesNest) {
    CHECK(!sound::Quiet::active());
    {
        const sound::Quiet outer;
        { const sound::Quiet inner; }
        CHECK(sound::Quiet::active());
    }
    CHECK(!sound::Quiet::active());
}
