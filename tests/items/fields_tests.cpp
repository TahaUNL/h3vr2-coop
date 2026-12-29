// What the fields of an item say comes out as it went in, within the error that the header promises, and nothing that
// is damaged is taken for something else.
#include <cmath>
#include <functional>

#include "game/items/fields.hpp"
#include "net/random.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::items;
using net::Random;

namespace {

EntityId some_id(Random& r) { return rep::make_entity_id(PeerId(r.below(rep::kMaxPeers)), 1 + u32(r.below(1 << 20))); }
Pose some_pose(Random& r, double range) {
    const auto n = [&] { return float(r.between(-range, range)); };
    Quat q{float(r.between(-1, 1)), float(r.between(-1, 1)), float(r.between(-1, 1)), float(r.between(-1, 1))};
    return {{n(), n(), n()}, r.chance(0.2) ? Quat{} : normalized(q)};
}
/// The angle comes from the difference of the numbers: from their product it is only exact to 0.04 degrees.
bool close(const Pose& a, const Pose& b, float metres, float degrees) {
    const float s = dot(a.q, b.q) < 0 ? -1.0f : 1.0f;
    const Quat d{a.q.x - s * b.q.x, a.q.y - s * b.q.y, a.q.z - s * b.q.z, a.q.w - s * b.q.w};
    return distance(a.p, b.p) <= metres && 2 * std::sqrt(dot(d, d)) <= degrees * kDegToRad;
}

/// Every beginning of a value, and the value with something behind it, is refused.
void only_whole(const std::vector<u8>& bytes, const std::function<bool(Bytes)>& reads, const char* what, size_t except = size_t(-1)) {
    CHECK_MSG(reads(bytes), "%s cannot be read", what);
    for (size_t n = 0; n < bytes.size(); n++)
        if (n != except) CHECK_MSG(!reads(Bytes(bytes).first(n)), "%s is read from %zu of %zu bytes", what, n, bytes.size());
    std::vector<u8> more = bytes;
    more.push_back(1);
    CHECK_MSG(!reads(more), "%s is read with a byte too much", what);
}

template <class T>
std::function<bool(Bytes)> reader() {
    return [](Bytes b) {
        T v;
        return read(b, v);
    };
}

Place some_place(Random& r) {
    Place p;
    p.kind = Place::Kind(1 + r.below(7));
    switch (p.kind) {
        case Place::Kind::Hand: {
            Place held = Place::hand(PeerId(r.below(rep::kMaxPeers)), u8(r.below(4)));
            held.open = r.chance(0.3);
            held.fixed = held.open && r.chance(0.5);
            return held;
        }
        case Place::Kind::Slot:
            p.who = PeerId(r.below(rep::kMaxPeers));
            p.at = u8(r.below(10));
            p.pocket = u8(r.below(256));
            p.copies = r.chance(0.5);
            p.pose = some_pose(r, 1);
            p.scale = float(r.between(0.05, 2));
            break;
        case Place::Kind::EnemyHand: p.of = some_id(r), p.at = u8(r.below(2)); break;
        case Place::Kind::EnemyBody: p.of = some_id(r), p.at = u8(r.below(4)), p.pose = some_pose(r, 1); break;
        case Place::Kind::Part: return Place::part(some_id(r));
        case Place::Kind::Kept: return Place::kept(PeerId(r.below(rep::kMaxPeers)));
        default: break;
    }
    return p;
}
/// Some of them are locked to somebody's holster, and some are goods of a store.
Place some_tied_place(Random& r) {
    Place p = some_place(r);
    if (p.can_be_unpaid() && r.chance(0.5)) p.unpaid = u8(1 + r.below(stores::kMost));
    if (p.can_be_tied() && r.chance(0.5)) p.tied = {PeerId(r.below(rep::kMaxPeers)), u8(r.below(10)), u8(r.below(256))};
    return p;
}

}  // namespace

TEST(Fields_InfoComesBack) {
    Random r(1);
    for (int i = 0; i < 2000; i++) {
        Info in{u16(r.below(65536)), r.chance(0.5) ? r.next() | 1 : 0, 0}, out;
        if (in.key) in.original = r.next();
        std::vector<u8> bytes;
        write(bytes, in);
        CHECK(read(bytes, out) && out == in);
        CHECK_EQ(bytes.size(), size_t(in.key ? 18 : 2));
        only_whole(bytes, reader<Info>(), "an info", 2);  // that is one without a key
    }
}

TEST(Fields_PlaceComesBack) {
    Random r(2);
    for (int i = 0; i < 5000; i++) {
        const Place in = some_tied_place(r);
        Place out;
        std::vector<u8> bytes;
        write(bytes, in);
        REQUIRE(read(bytes, out));
        CHECK(out.tied == in.tied && out.locked() == in.locked());
        CHECK(out.kind == in.kind && out.who == in.who && out.hands == in.hands && out.of == in.of && out.at == in.at && out.pocket == in.pocket && out.copies == in.copies);
        CHECK(close(in.pose, out.pose, 0.001f, 0.02f));
        CHECK(std::fabs(in.scale - out.scale) < 0.002f);
        CHECK(in.same_as(out));
        only_whole(bytes, reader<Place>(), "a place");
    }
}

TEST(Fields_PlaceIsAlwaysReadable) {
    // A pocket can say anything about the pose and the size of what is in it.
    const float bad[] = {NAN, INFINITY, -INFINITY, 0, -1, 1e30f, 1e-20f};
    for (const float f : bad)
        for (const Place::Kind kind : {Place::Kind::Slot, Place::Kind::EnemyBody}) {
            Place in, out;
            in.kind = kind;
            in.who = kind == Place::Kind::Slot ? 1 : rep::kNoPeer;
            in.of = kind == Place::Kind::EnemyBody ? rep::make_entity_id(0, 5) : rep::kNoEntity;
            in.scale = f;
            in.pose = {{f, 0, 0}, {0, f, 0, 1}};
            std::vector<u8> bytes;
            write(bytes, in);
            CHECK_MSG(read(bytes, out), "%g makes it unreadable", double(f));
            CHECK(finite(out.pose) && out.scale > 0);
        }
}

TEST(Fields_PlaceNoticesChanges) {
    Random r(3);
    for (int i = 0; i < 2000; i++) {
        const Place a = some_tied_place(r);
        Place b = a;
        CHECK(a.same_as(b));
        // What nobody can see is no change.
        b.pose.p.x += 0.0003f;
        CHECK(a.same_as(b));
        b.pose.p.x += 0.01f;
        const bool hangs = a.kind == Place::Kind::Slot || a.kind == Place::Kind::EnemyBody;
        CHECK_EQ(a.same_as(b), !hangs);
        b = a;
        b.hands ^= 1;
        CHECK(!a.same_as(b));
        b = a;
        b.pocket ^= 1;
        CHECK(!a.same_as(b));
        b = a;
        b.tied.who = b.tied ? rep::kNoPeer : 1;
        CHECK(!a.same_as(b));
    }
}

TEST(Fields_OnlySomePlacesAreUnpaid) {
    const auto written = [&](Place p, Tie tie = {}) {
        p.unpaid = 3, p.tied = tie;
        std::vector<u8> bytes;
        write(bytes, p);
        Place out;
        CHECK(read(bytes, out));
        CHECK(out.tied == tie);
        only_whole(bytes, reader<Place>(), "goods");
        return out.unpaid;
    };
    for (const Tie& tie : {Tie{}, Tie{1, 5, 2}}) CHECK(written(Place::free(), tie) == 3 && written(Place::hand(2, 1), tie) == 3);
    // Goods that nobody has paid for go into no holster, and a bag or an enemy has none: that is not said, and refused when somebody says it.
    Place slot, held, body;
    slot.kind = Place::Kind::Slot, slot.who = 1;
    held.kind = Place::Kind::EnemyHand, held.of = rep::make_entity_id(0, 5);
    body.kind = Place::Kind::EnemyBody, body.of = held.of;
    for (const Place& p : {slot, held, body, Place::part(held.of), Place::kept(1)}) {
        CHECK_EQ(int(written(p)), 0);
        std::vector<u8> bytes;
        write(bytes, p);
        bytes[0] |= 0x40;
        bytes.push_back(3);
        Place out;
        CHECK(!read(bytes, out));
    }
    // Nor is there a store of every number.
    for (const u8 n : {u8(0), u8(stores::kMost + 1), u8(255)}) {
        Place p = Place::free();
        p.unpaid = 3;
        std::vector<u8> bytes;
        write(bytes, p);
        bytes.back() = n;
        CHECK(!read(bytes, p));
    }
    Place a = Place::free(), b = a;
    b.unpaid = 1;
    CHECK(!a.same_as(b));
}

TEST(Fields_OnlySomePlacesAreTied) {
    const Tie tie{1, 5, 2};
    const auto written = [&](Place p) {
        p.tied = tie;
        std::vector<u8> bytes;
        write(bytes, p);
        Place out;
        CHECK(read(bytes, out));
        return out.tied;
    };
    CHECK(written(Place::free()) == tie);
    CHECK(written(Place::hand(2, 1)) == tie);
    // Whoever is joined to something, or in somebody's bag, belongs to no holster: that is not said, and refused when somebody says it.
    const Place part = Place::part(rep::make_entity_id(0, 5)), kept = Place::kept(1);
    for (const Place& p : {part, kept}) {
        CHECK(!written(p));
        std::vector<u8> bytes;
        write(bytes, p);
        bytes[0] |= 0x80;
        for (u8 b : {u8(1), u8(5), u8(2)}) bytes.push_back(b);
        Place out;
        CHECK(!read(bytes, out));
    }
    std::vector<u8> of_nobody;
    Place p = Place::free();
    p.tied = {rep::kMaxPeers, 5, 2};
    write(of_nobody, p);
    CHECK(!read(of_nobody, p));
    // Locked is what hangs in the very holster to which its wearer has locked it.
    Place slot;
    slot.kind = Place::Kind::Slot, slot.who = 1, slot.at = 5, slot.pocket = 2;
    CHECK(!slot.locked());
    slot.tied = tie;
    CHECK(slot.locked());
    for (const Tie& other : {Tie{2, 5, 2}, Tie{1, 4, 2}, Tie{1, 5, 1}}) {
        slot.tied = other;
        CHECK(!slot.locked());
    }
}

TEST(Fields_ContentComesBack) {
    Random r(4);
    for (int i = 0; i < 3000; i++) {
        const EntityId self = some_id(r);
        Content in, out;
        in.identity = r.next() | 1;
        const int n = r.below(10);
        const int me = r.below(n + 1);
        for (int k = 0; k <= n; k++) {
            if (k == me) in.members.push_back(r.chance(0.5) ? self : Content::kSelf);
            else if (r.chance(0.2)) in.members.push_back(Content::kUnknown);
            else in.members.push_back(rep::make_entity_id(3, 1u << 20 | u32(k + 1)));
        }
        std::vector<u8> payload(size_t(r.below(300)));
        for (u8& b : payload) b = u8(r.next());
        in.payload = payload;
        std::vector<u8> bytes;
        write(bytes, in);
        REQUIRE(read(bytes, self, out));
        CHECK_EQ(out.identity, in.identity);
        CHECK(std::equal(out.payload.begin(), out.payload.end(), payload.begin(), payload.end()));
        REQUIRE(out.members.size() == in.members.size());
        for (size_t k = 0; k < in.members.size(); k++) CHECK_EQ(out.members[k], in.members[k] == Content::kSelf ? self : in.members[k]);
        // Without the payload every beginning of it is refused.
        for (size_t cut = 0; cut < bytes.size() - payload.size(); cut++) CHECK(!read(Bytes(bytes).first(cut), self, out));
    }
}

TEST(Fields_ContentMustMakeSense) {
    const EntityId self = rep::make_entity_id(1, 7), other = rep::make_entity_id(2, 9);
    const auto reads = [&](u64 identity, std::vector<EntityId> members) {
        std::vector<u8> bytes;
        write(bytes, Content{identity, std::move(members), {}});
        Content out;
        return read(bytes, self, out);
    };
    CHECK(reads(5, {self}));
    CHECK(reads(5, {other, Content::kSelf, Content::kUnknown, Content::kUnknown}));
    CHECK(!reads(0, {self}));                      // there is no such identity
    CHECK(!reads(5, {}));                          // of nothing
    CHECK(!reads(5, {other}));                     // of a group that it is not in
    CHECK(!reads(5, {self, Content::kSelf}));      // twice
    CHECK(!reads(5, {self, other, other}));
    CHECK(!reads(5, {self, rep::make_entity_id(3, 0)}));  // no entity
    CHECK(!reads(5, std::vector<EntityId>(kMostMembers + 1, Content::kUnknown)));
}

TEST(Fields_MotionComesBack) {
    Random r(5);
    size_t longest = 0;
    for (int i = 0; i < 5000; i++) {
        Motion in, out;
        in.space = Motion::Space(r.below(4));
        const bool person = in.space == Motion::Space::Person, alone = person && r.chance(0.3);
        in.cut = u8(r.below(kCuts));
        const double range = r.chance(0.5) ? 2 : 500;
        if (in.space == Motion::Space::Thing || (person && !alone)) in.of = some_id(r), in.part = u8(r.below(40));
        if (in.space != Motion::Space::None && !alone) in.pose = some_pose(r, range);
        if (person) in.at = some_pose(r, range);
        std::vector<u8> bytes;
        REQUIRE(write(bytes, in));
        REQUIRE(read(bytes, out));
        CHECK(out.space == in.space && out.cut == in.cut && out.of == in.of && out.part == in.part);
        CHECK(close(in.pose, out.pose, 0.00025f + float(range) * 2e-7f, 0.02f) && close(in.at, out.at, 0.00025f + float(range) * 2e-7f, 0.02f));
        if (in.space == Motion::Space::World) longest = std::max(longest, bytes.size());
        only_whole(bytes, reader<Motion>(), "a motion");
    }
    CHECK_MSG(longest <= 16, "%zu bytes for a pose", longest);
}

TEST(Fields_MotionIsNeverNonsense) {
    for (const float f : {NAN, INFINITY, -INFINITY})
        for (int where = 0; where < 7; where++) {
            Motion m;
            m.space = Motion::Space::World;
            float* const all[] = {&m.pose.p.x, &m.pose.p.y, &m.pose.p.z, &m.pose.q.x, &m.pose.q.y, &m.pose.q.z, &m.pose.q.w};
            *all[where] = f;
            std::vector<u8> bytes = {9};
            CHECK(!write(bytes, m));
            CHECK_EQ(bytes.size(), size_t(1));
        }
}

TEST(Fields_ArgumentsAreOneByte) {
    for (int b = 0; b < 256; b++) {
        const u8 byte = u8(b);
        ClaimArgs claim;
        HandArgs hand;
        ClearArgs clear;
        CHECK_EQ(read(Bytes(&byte, 1), claim), b <= int(Why::UseUp));
        // Above the hand stands the number of the wish that it answers. A place in a bag has more to say.
        CHECK_EQ(read(Bytes(&byte, 1), hand), (b & 3) <= 2);
        if ((b & 3) <= 2) CHECK(hand.hand == (b & 3) && hand.number == b >> 2);
        CHECK_EQ(read(Bytes(&byte, 1), clear), b <= int(Clear::Everything));
    }
    HandArgs hand;
    CHECK(!read(Bytes(), hand));  // no argument is no gift: its owner has left
    std::vector<u8> bytes;
    write(bytes, HandArgs{1});
    only_whole(bytes, reader<HandArgs>(), "a hand");
}

/// Two bits beside the hands that hold it, and not one byte more.
TEST(Fields_ABagOpenInAHand) {
    for (int who = 0; who < rep::kMaxPeers; who++)
        for (int hands = 0; hands < 4; hands++)
            for (const auto [open, fixed] : {std::pair{false, false}, {true, false}, {true, true}}) {
                Place p = Place::hand(PeerId(who), u8(hands)), q;
                p.open = open, p.fixed = fixed;
                std::vector<u8> bytes;
                write(bytes, p);
                CHECK_EQ(bytes.size(), size_t(2));
                CHECK(read(bytes, q) && q.open == open && q.fixed == fixed && q.who == who && q.hands == hands && q.same_as(p));
                Place other = p;
                other.open = !open;
                CHECK(!other.same_as(p));
                other = p;
                other.fixed = !fixed;
                CHECK(!other.same_as(p));
                p.tied = {PeerId(who), 5, 1};
                bytes.clear();
                write(bytes, p);
                CHECK(read(bytes, q) && q.open == open && q.same_as(p));
            }
    // Fixed and shut nothing is, and the bits above are nobody's.
    Place q;
    for (const u8 b : {u8(0x20), u8(0x40), u8(0x80), u8(0x90)}) CHECK(!read(std::vector<u8>{u8(Place::Kind::Hand), b}, q));
}

TEST(Fields_OutOfABagAndIntoIt) {
    Random r(4);
    for (int i = 0; i < 2000; i++) {
        OutArgs out, again;
        out.number = u8(1 + r.below(kMostWishes));
        out.hand = u8(r.below(2));
        out.what = {u8(r.below(6)), u8(r.below(11)), u8(r.below(8)), u16(r.below(0x10000)), u8(1 + r.below(200)), false};
        if (r.chance(0.3)) out.what.one = true, out.what.many = 1;
        std::vector<u8> bytes;
        write(bytes, out);
        CHECK_EQ(bytes.size(), size_t(8));
        CHECK(read(bytes, again) && again.number == out.number && again.hand == out.hand && again.what == out.what);
        only_whole(bytes, reader<OutArgs>(), "out of a bag");
        NoArgs no;
        CHECK(!read(bytes, no));
        bytes.clear();
        write(bytes, NoArgs{out.number});
        CHECK(read(bytes, no) && no.number == out.number && !read(bytes, again));

        HandArgs into, same;
        into.hand = HandArgs::kInto;
        into.into = {rep::make_entity_id(PeerId(r.below(4)), u32(1 + r.below(9000))), u8(r.below(6)), u8(r.below(11)), u8(r.below(8)), u8(1 + r.below(5)), u8(1 + r.below(5)), axis_angle(normalized(Vec3{1, float(r.between(-1, 1)), 0.3f}), float(r.between(-3, 3))), r.chance(0.5)};
        bytes.clear();
        write(bytes, into);
        CHECK(bytes.size() <= 16);
        CHECK(read(bytes, same) && same.hand == HandArgs::kInto && same.into.bag == into.into.bag && same.into.pocket == into.into.pocket && same.into.x == into.into.x && same.into.y == into.into.y &&
              same.into.across == into.into.across && same.into.up == into.into.up && angle_between(same.into.turned, into.into.turned) < 4e-3f && same.into.sure == into.into.sure && same.number == 0);
        bytes[0] |= 2 << 2;
        CHECK(!read(bytes, same));  // it answers no question
        bytes[0] &= u8(~(2 << 2));
        only_whole(bytes, reader<HandArgs>(), "into a bag");
    }
    NoArgs no;
    for (int b = 0; b < 256; b++) CHECK_EQ(read(std::vector<u8>{u8(b)}, no), b >= 1 && b <= kMostWishes);
}

TEST(Fields_NoiseIsHarmless) {
    // Whatever arrives: it is refused, or it is something that would be written like that.
    Random r(6);
    int places = 0, motions = 0;
    for (int i = 0; i < 200000; i++) {
        std::vector<u8> noise(size_t(r.below(24))), again;
        for (u8& b : noise) b = u8(r.chance(0.3) ? r.below(8) : r.below(256));
        Info info;
        Content content;
        read(noise, info);
        read(noise, rep::make_entity_id(1, 7), content);
        if (Place p; read(noise, p)) {
            places++;
            write(again, p);
            Place q;
            CHECK(read(again, q) && p.same_as(q));
        }
        again.clear();
        if (Motion m; read(noise, m)) {
            motions++;
            CHECK(write(again, m));
        }
    }
    CHECK_MSG(places > 100 && motions > 100, "only %d places and %d motions were readable", places, motions);
}
