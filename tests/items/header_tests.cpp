#include "game/items/items.hpp"
#include "testing.hpp"

TEST(Header_ScopesNest) {
    using namespace coop::items;
    CHECK(MadeBy::current() == Origin::Play);
    {
        MadeBy level(Origin::World);
        {
            MadeBy shop(Origin::Private);
            CHECK(MadeBy::current() == Origin::Private);
        }
        CHECK(MadeBy::current() == Origin::World);
    }
    CHECK(MadeBy::current() == Origin::Play);
}
