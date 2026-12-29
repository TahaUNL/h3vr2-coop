// What goes over comes back bit by bit, and nothing that is damaged does harm.
#include "game/combat/limits.hpp"
#include "random_messages.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::combat;

namespace {

template <class M>
std::vector<u8> bytes_of(const M& m) {
    std::vector<u8> out;
    encode(m, out);
    return out;
}

/// There and back; every shortened form fails; with a byte too many it fails; damaged bytes never do more than fail.
template <class M, class Make>
size_t round_trips(Make&& make, int count) {
    size_t total = 0;
    net::Random r(99);
    for (int i = 0; i < count; i++) {
        const M m = make();
        std::vector<u8> b = bytes_of(m);
        total += b.size();
        M back;
        if (!decode(b, back)) {
            CHECK_MSG(false, "message %d cannot be read", i);
            return total;
        }
        CHECK_MSG(equal(m, back), "message %d is different", i);
        CHECK(bytes_of(back) == b);
        for (size_t n = 0; n < b.size(); n += 1 + size_t(r.below(4))) CHECK_MSG(!decode(Bytes(b).first(n), back), "%d of %d bytes are enough", int(n), int(b.size()));
        b.push_back(0);
        CHECK(!decode(b, back));
        b.pop_back();
        for (int k = 0; k < 8; k++) {
            std::vector<u8> damaged = b;
            damaged[size_t(r.below(int(b.size())))] ^= u8(1 + r.below(255));
            decode(damaged, back);
        }
    }
    return total / size_t(count);
}

}  // namespace

TEST(Messages_EverythingComesBackBitByBit) {
    Maker m(1);
    std::printf("    bytes: shot %d", int(round_trips<Shot>([&] { return m.shot(); }, 400)));
    std::printf(", player %d", int(round_trips<PlayerHit>([&] { return m.player_hit(); }, 400)));
    std::printf(", enemy %d", int(round_trips<EnemyHit>([&] { return m.enemy_hit(); }, 400)));
    std::printf(", drone %d", int(round_trips<DroneHit>([&] { return m.drone_hit(); }, 400)));
    std::printf(", result %d", int(round_trips<HitResult>([&] { return m.result(); }, 400)));
    std::printf(", blast %d", int(round_trips<Blast>([&] { return m.blast(); }, 400)));
    std::printf(", swing %d", int(round_trips<Swing>([&] { return m.swing(); }, 400)));
    std::printf(", capsule %d\n", int(round_trips<Capsule>([&] { return m.capsule(); }, 400)));
}

TEST(Messages_ZerosKeepTheirSign) {
    PlayerHit h;
    h.attacker = 1;
    h.victim = 2;
    Contact c;
    c.velocity = {-0.0f, 5, 0.0f};
    c.after_shell = {0.0f, 5, 0.0f};  // equal, but not the same bits
    c.after = {-0.0f, 0, 0};
    c.mass = 1;
    h.bullets.push_back({Part::Head, 1, 2, 3, {c}});
    PlayerHit back;
    CHECK(decode(bytes_of(h), back));
    CHECK(equal(h, back));
}

TEST(Messages_NumbersThatAreNoneAreRefused) {
    const float inf = std::numeric_limits<float>::infinity(), nan = std::numeric_limits<float>::quiet_NaN();
    Maker m(2);
    for (float bad : {inf, -inf, nan}) {
        for (int i = 0; i < 20; i++) {
            PlayerHit h = m.player_hit();
            if (h.bullets.empty()) continue;
            Contact& c = h.bullets[0].contacts[0];
            float* const places[] = {&c.velocity.x, &c.after.z, &c.mass, &c.mass_after, &c.at.y, &c.normal.z, &h.bullets[0].speed};
            *places[i % 7] = bad;
            PlayerHit back;
            CHECK(!decode(bytes_of(h), back));
        }
        EnemyHit e = m.enemy_hit();
        e.calls[0].amount = bad;
        CHECK(!decode(bytes_of(e), e));
        Shot s = m.shot();
        s.launched = false;
        s.count = 1;
        s.velocity[0].x = bad;
        CHECK(!decode(bytes_of(s), s));
        Blast b = m.blast();
        b.pose.p.y = bad;
        CHECK(!decode(bytes_of(b), b));
        b = m.blast();
        b.by = rep::PeerId(rep::kMaxPeers);  // nobody has this number
        CHECK(!decode(bytes_of(b), b));
        Swing w = m.swing();
        w.to = bad;
        CHECK(!decode(bytes_of(w), w));
    }
}

TEST(Messages_TheDamageIsTheSameOnBothSides) {
    Maker m(3);
    for (int i = 0; i < 300; i++) {
        const PlayerHit h = m.player_hit(true);
        PlayerHit back;
        CHECK(decode(bytes_of(h), back));
        for (size_t k = 0; k < h.bullets.size(); k++) CHECK(bits(bullet_damage(h.bullets[k].contacts), bullet_damage(back.bullets[k].contacts)));
    }
}

TEST(Messages_TooManyPiecesAreCutOffNotLost) {
    Maker m(4);
    PlayerHit h;
    h.attacker = 0;
    h.victim = 1;
    for (int p = 0; p < 4; p++) {
        h.bullets.push_back({Part(p), 1, 2, 3, {}});
        for (int i = 0; i < 100; i++) h.bullets.back().contacts.push_back(m.contact());
    }
    PlayerHit back;
    CHECK(decode(bytes_of(h), back));
    size_t all = 0;
    for (const auto& b : back.bullets) all += b.contacts.size();
    CHECK_EQ(all, kMostContacts);

    EnemyHit e;
    for (u32 i = 0; i < 700; i++) e.calls.push_back(m.call(i));
    for (int i = 0; i < 100; i++) e.marks.push_back(m.mark());
    EnemyHit there;
    CHECK(decode(bytes_of(e), there));
    CHECK_EQ(there.calls.size(), kMostCalls);
    CHECK_EQ(there.marks.size(), kMostMarks);
    CHECK(bytes_of(e).size() < rep::kMaxEventBytes);
    CHECK(bytes_of(h).size() < rep::kMaxEventBytes);
}

TEST(Messages_TypicalOnesAreSmall) {
    // With every number different from the one before, as after a round that goes through a hand.
    Maker m(8);
    Shot rifle = m.shot();
    rifle.enemy = rep::kNoEntity;
    rifle.launched = false;
    rifle.count = 1;
    rifle.velocity[1] = {};
    Shot buckshot = rifle;
    buckshot.count = 9;
    Shot birdshot = rifle;
    birdshot.count = 202;

    const auto contact = [&] {
        Contact c = m.contact(true);
        c.after_shell = c.velocity * 0.9f;
        c.after = c.velocity * 0.5f;
        return c;
    };
    PlayerHit player;
    player.attacker = 1;
    player.victim = 2;
    player.bullets.push_back({Part::LeftHand, 1, 2, 800, {contact()}});
    player.bullets.push_back({Part::Torso, 1, 2, 800, {contact()}});
    EnemyHit enemy;
    for (puppet::Leaf leaf : {puppet::Leaf::DamageIntegrity, puppet::Leaf::DepleteMustard, puppet::Leaf::AddBleeding, puppet::Leaf::TookDamage}) {
        puppet::Hit c = m.call(0, true);
        c.blow = puppet::Blow::Bullet;
        c.leaf = leaf;
        if (!enemy.calls.empty()) c.at = enemy.calls[0].at, c.normal = enemy.calls[0].normal, c.direction = enemy.calls[0].direction;
        enemy.calls.push_back(c);
    }
    enemy.marks.push_back(m.mark());

    const auto size = [](const auto& message) { return int(bytes_of(message).size()); };
    std::printf("    bytes: rifle %d, nine pellets %d, birdshot %d; through a hand into the chest %d; into an enemy %d\n", size(rifle), size(buckshot), size(birdshot),
                size(player), size(enemy));
    CHECK(size(rifle) < 60 && size(buckshot) < 160 && size(birdshot) < 70);
    CHECK(size(player) < 200 && size(enemy) < 150);
}

TEST(Messages_NoiseHurtsNobody) {
    // Random bytes: mostly unreadable, and the few that can be read by chance do not pass the limits as a damage.
    net::Random r(7);
    int readable = 0, hurt = 0;
    for (int i = 0; i < 200000; i++) {
        std::vector<u8> b(size_t(r.below(120)));
        for (u8& x : b) x = u8(r.next());
        PlayerHit p;
        EnemyHit e;
        DroneHit d;
        if (decode(b, p)) readable++, hurt += check(p) == Refusal::None && !(p.bullets.empty() && p.blows.empty());
        if (decode(b, e)) readable++, hurt += check(e) == Refusal::None && !e.calls.empty();
        if (decode(b, d)) readable++, hurt += check(d) == Refusal::None && !d.contacts.empty();
    }
    CHECK_EQ(hurt, 0);
    std::printf("    %d of 600000 could be read\n", readable);
}
