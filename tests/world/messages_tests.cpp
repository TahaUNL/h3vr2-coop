// What goes over the wire.
#include "game/world/messages.hpp"

#include <random>

#include "game/world/table.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::world;

namespace {

template <class T>
void round_trip(const T& value) {
    const Small bytes(value);
    const Bytes b = bytes;
    T back{};
    CHECK(read(b, back));
    const Small again(back);
    CHECK(std::ranges::equal(b, Bytes(again)));
    // Nothing that is cut off or longer is taken for one.
    for (size_t n = 0; n < b.size(); n++) CHECK(!read(b.first(n), back));
    std::vector<u8> longer(b.begin(), b.end());
    longer.push_back(0);
    CHECK(!read(longer, back));
}

}  // namespace

TEST(World_Messages_ComeBack) {
    std::mt19937 r(3);
    const auto real = [&] { return float(int(r() % 200000) - 100000) * 0.01f; };
    for (int i = 0; i < 2000; i++) {
        round_trip(PropInfo{u64(r()) << 32 | r(), Class(r() % u32(kClasses))});
        round_trip(CrateInfo{u16(r()), {{real(), real(), real()}, normalized(Quat{real(), real(), real(), real()})}});
        round_trip(Hand{(r() & 1) != 0, u8(r() & 63), (r() & 1) != 0, u16(r())});
        round_trip(AlarmState{(r() & 1) != 0, (r() & 1) != 0, {real(), real(), real()}, r(), double(r()) * 0.001, rep::PeerId(r() & 3)});
        round_trip(AlarmAsk{(r() & 1) != 0, {real(), real(), real()}});
        const auto units = [&] { return i32(r() % 5001); };
        round_trip(StockState{{units(), units(), units()}, {0, r(), u32(r() % 300), 0}});
        round_trip(StockUse{r() & 1 ? 0 : u64(r()) << 32 | r(), r(), {units() - 2500, -units(), units()}});
    }
    AlarmState s{.active = true, .has_position = true, .position = {1, 2, 3}, .number = 9, .ends = 1234.5, .by = 2};
    AlarmState back;
    CHECK(read(Small(s), back));
    CHECK(back == s);
    s.position.x = std::numeric_limits<float>::quiet_NaN();
    CHECK(!read(Small(s), back));
    CHECK(!read(Small(CrateInfo{1, {{0, 0, std::numeric_limits<float>::infinity()}, {}}}), *std::make_unique<CrateInfo>()));
}

TEST(World_Messages_AreSmall) {
    CHECK_EQ(Bytes(Small(Hand{})).size(), size_t(3));
    CHECK_EQ(Bytes(Small(PropInfo{1, Class::Door})).size(), size_t(9));
    CHECK_EQ(Bytes(Small(u64(1))).size(), size_t(1));
    CHECK(Bytes(Small(AlarmState{.has_position = true, .number = 100000})).size() <= 24);
    CHECK_EQ(Bytes(Small(StockState{{5000, 5000, 5000}, {0, 100, 100, 100}})).size(), size_t(9));
    CHECK(Bytes(Small(StockUse{0, 100, {-200, 0, 0}})).size() <= 6);
}

TEST(World_PlacesAreExactAtBothEnds) {
    CHECK_EQ(where(place(0)), 0.0f);
    CHECK_EQ(where(place(1)), 1.0f);
    for (int i = 0; i <= 1000; i++) CHECK(std::fabs(where(place(float(i) / 1000)) - float(i) / 1000) < 0.00002f);
    CHECK_EQ(where(place(-3)), 0.0f);
    CHECK_EQ(where(place(7)), 1.0f);
}
