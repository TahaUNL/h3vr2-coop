// Damaged messages. The network layer lets none through; this is for the day when one side has a mistake
// or is not what it says it is. Whatever peer 1 sends or gets: nothing crashes, nothing grows without
// bounds, and the others do not notice.
#include <cstdlib>

#include "rep/wire.hpp"
#include "table.hpp"

using namespace coop;
using namespace coop::rep;

namespace {

void damage(std::vector<u8>& b, net::Random& random) {
    const auto somewhere = [&] { return b.empty() ? size_t(0) : size_t(random.below(int(b.size()))); };
    switch (random.below(6)) {
        case 0:
            for (int n = 1 + random.below(3); n > 0 && !b.empty(); n--) b[somewhere()] ^= u8(1 << random.below(8));
            break;
        case 1:
            for (int n = 1 + random.below(6); n > 0 && !b.empty(); n--) b[somewhere()] = u8(random.chance(0.5) ? 0xFF : random.below(256));
            break;
        case 2: b.resize(somewhere()); break;
        case 3: b.insert(b.end(), size_t(random.below(40)), u8(random.below(256))); break;
        case 4: {  // a piece of it again
            const size_t from = somewhere(), size = std::min(b.size() - from, size_t(random.below(60)));
            const std::vector<u8> piece(b.begin() + std::ptrdiff_t(from), b.begin() + std::ptrdiff_t(from + size));
            b.insert(b.begin() + std::ptrdiff_t(somewhere()), piece.begin(), piece.end());
            break;
        }
        case 5: {  // a piece is missing
            const size_t from = somewhere(), size = std::min(b.size() - from, size_t(1 + random.below(8)));
            b.erase(b.begin() + std::ptrdiff_t(from), b.begin() + std::ptrdiff_t(from + size));
            break;
        }
    }
}

/// Something that a feature could do.
void act(Table& t, int p, net::Random& random) {
    Machine& m = t[p];
    const std::string value(size_t(random.below(60)), char('a' + random.below(26)));
    std::vector<EntityId> all, some;
    for (const KindRules& k : kRules) m->each(k.kind, [&](Entity& e) { all.push_back(e.id); });
    if (all.empty() || random.chance(0.1)) {
        const FieldValue f{FieldId(random.below(4)), bytes(value)};
        m->spawn(Kind(1 + random.below(4)), bytes(value.substr(0, 8)), {&f, 1}, {&f, 1});
        return;
    }
    const auto any = [&] { return all[size_t(random.below(int(all.size())))]; };
    const EntityId id = any();
    for (int n = 1 + random.below(3); n > 0; n--) some.push_back(any());
    switch (random.below(9)) {
        case 0: m->despawn(id); break;
        case 1: case 2: m->set_state(id, FieldId(random.below(5)), bytes(value)); break;
        case 3: case 4: case 5: m->set_stream(id, FieldId(random.below(5)), bytes(value), m->host_time()); break;
        case 6: m->claim(some, bytes(value)); break;
        case 7: m->give(some, PeerId(random.below(4)), bytes(value)); break;
        case 8: m->send_event(id, 1, bytes(value), Audience::others(), random.chance(0.5) ? Delivery::Ordered : Delivery::Loose); break;
    }
}

}  // namespace

TEST(Fuzz_DamagedMessagesHarmNobodyElse) {
    const u64 games = std::strtoull(testing::option("seeds", "1500"), nullptr, 10);
    const u64 first = std::strtoull(testing::option("first", "1"), nullptr, 10);
    int thrown_out = 0, went_on = 0;
    for (u64 seed = first; seed < first + games && testing::failures() < 5; seed++) {
        net::Random random(seed);
        Table t(4, seed);
        const bool from_him = random.chance(0.5);
        const double share = random.chance(0.5) ? 0.01 : 0.2;
        u64 damaged = 0;
        t.net.tap = [&](PeerId from, PeerId to, Channel, std::vector<u8>& b) {
            if ((from_him ? from : to) == 1 && random.chance(share)) damage(b, random), damaged++;
            return b.size() < t.net.max_reliable;
        };
        for (int i = 0; i < 250; i++) {
            for (int p = 0; p < 4; p++)
                if (random.chance(0.3)) act(t, p, random);
            if (random.chance(0.004)) t[0]->open_world(bytes("two"));
            t.tick();
        }
        t.net.tap = nullptr;
        t.run(0.5);
        (t.net.connected(1) ? went_on : thrown_out)++;
        const Picture truth = t.picture(0);
        for (int p : {2, 3}) {
            CHECK_MSG(t[p]->in_world() && t[p]->stats().resyncs == 0 && t[p].link->drops == 0, "seed %llu, machine %d", seed, p);
            CHECK_MSG(t.picture(p) == truth, "seed %llu, machine %d, %llu damaged messages %s 1", seed, p, damaged, from_him ? "from" : "to");
        }
        if (from_him) CHECK_MSG(t[0].link->drops <= 1, "seed %llu", seed);
    }
    std::printf("    %llu games: in %d of them he was thrown out or gave up, in %d he went on\n", games, thrown_out, went_on);
    CHECK(games < 100 || (thrown_out > 0 && went_on > 0));
}

TEST(Fuzz_AWildIdIsNotBelieved) {
    for (EntityId wild : {make_entity_id(1, 3), make_entity_id(1, 0), make_entity_id(2, 1), make_entity_id(1, kMaxEntityCounter + 1), ~EntityId(2)}) {
        for (bool to_host : {true, false}) {
            Table t(3);
            t.net.tap = [&](PeerId from, PeerId to, Channel c, std::vector<u8>& b) {
                if (c != Channel::Ordered || (to_host ? from : to) != 1) return true;
                // Number of the request or operation, what it is (from whom), id, kind, nothing.
                const u8 what = to_host ? u8(wire::Ask::Spawn) : u8(u8(wire::Op::Spawn) | 2 << 4);
                b.resize(4);
                Writer w(b);
                w.u8(what);
                w.varint(wild);
                for (u8 x : {u8(kThing), u8(0), u8(0), u8(0)}) w.u8(x);
                return true;
            };
            CHECK(t[to_host ? 1 : 0]->spawn(kThing, {}) != kNoEntity);
            t.run(0.1);
            t.net.tap = nullptr;
            const bool possible = !to_host && counter_of(wild) > 0 && counter_of(wild) <= kMaxEntityCounter;
            CHECK_MSG(t.net.connected(1) == possible, "%u %s", wild, to_host ? "at the host" : "at a client");
            CHECK_EQ(t[0]->stats().entities, size_t(to_host ? 0 : 1));
        }
    }
}

TEST(Fuzz_NothingButNoise) {
    net::Random random(11);
    for (int game = 0; game < 3000; game++) {
        Table t(3);
        const EntityId id = thing(t, 2);
        const bool to_host = random.chance(0.5);
        const Channel channel = Channel(random.below(3));
        t.net.tap = [&](PeerId from, PeerId to, Channel c, std::vector<u8>& b) {
            if (c != channel || (to_host ? from : to) != 1) return true;
            b.resize(size_t(random.below(80)));
            for (u8& x : b) x = u8(random.chance(0.4) ? random.below(16) : random.below(256));
            return true;
        };
        for (int i = 0; i < 8; i++) {
            t[1]->send_event(kNoEntity, 1, bytes("x"), Audience::others(), Delivery(i % 2));
            t[0]->send_event(kNoEntity, 1, bytes("x"), Audience::others(), Delivery(i % 2));
            stream(t[1], t[1]->spawn(kThing, {}), "x");
            stream(t[0], t[0]->spawn(kThing, {}), "x");
            t.tick();
        }
        t.net.tap = nullptr;
        t.run(0.2);
        CHECK(pose(t[2], id) == "p0" && t.picture(2) == t.picture(0));
        if (testing::failures() > 5) return;
    }
}
