// What the host lets through, and what not.
#include "game/combat/claims.hpp"
#include "game/combat/limits.hpp"
#include "random_messages.hpp"
#include "testing.hpp"

using namespace coop;
using namespace coop::combat;

namespace {

/// A round that stops inside: the most it can do.
Contact stopped(float grams, float speed) {
    Contact c;
    c.velocity = c.after_shell = {0, 0, speed};
    c.mass = c.mass_after_shell = c.mass_after = grams / 1000;
    c.normal = {0, 0, -1};
    return c;
}

PlayerHit bullets(Part part, std::vector<Contact> contacts) {
    PlayerHit h;
    h.attacker = 1;
    h.victim = 2;
    h.bullets.push_back({part, 1, 2, 800, std::move(contacts)});
    return h;
}

}  // namespace

TEST(Limits_TheGamesOwnRoundsPass) {
    // Grams, metres per second and pellets of the strongest and the weakest rounds of the content, and their damage as
    // the game's formula gives it.
    struct Round {
        float grams, speed;
        int pellets;
        float damage;
    };
    for (const Round& r : {Round{42.77f, 877, 1, 277.6f}, Round{16.2f, 857, 1, 136.1f}, Round{3.56f, 349, 18, 114.3f}, Round{0.2f, 390, 202, 97.0f}, Round{8.42f, 130, 1, 11.8f}}) {
        const std::vector<Contact> contacts(size_t(r.pellets), stopped(r.grams, r.speed));
        CHECK_MSG(std::fabs(bullet_damage(contacts) - r.damage) < 0.02f * r.damage, "%f instead of %f", bullet_damage(contacts), r.damage);
        for (int p = 0; p < kParts; p++) {
            const PlayerHit h = bullets(Part(p), contacts);
            CHECK(check(h) == Refusal::None);
        }
    }
    // Both barrels of the strongest gun in the same frame.
    CHECK(check(bullets(Part::Head, {stopped(42.77f, 1026), stopped(42.77f, 1026)})) == Refusal::None);
}

TEST(Limits_RandomPossibleOnesPass) {
    Maker m(5);
    for (int i = 0; i < 3000; i++) {
        const PlayerHit h = m.player_hit(true);
        if (!h.empty()) CHECK_MSG(check(h) == Refusal::None, "player %d: %s", i, name_of(check(h)));
        const EnemyHit e = m.enemy_hit(true);
        CHECK_MSG(check(e) == Refusal::None, "enemy %d: %s", i, name_of(check(e)));
        const DroneHit d = m.drone_hit(true);
        CHECK_MSG(check(d) == Refusal::None, "drone %d: %s", i, name_of(check(d)));
    }
}

TEST(Limits_WhatIsRefusedAndWhy) {
    const PlayerHit good = bullets(Part::Torso, {stopped(4, 800)});
    CHECK(check(good) == Refusal::None);
    const auto with = [&](auto&& change) {
        PlayerHit h = good;
        change(h);
        return check(h);
    };
    Contact& (*first)(PlayerHit&) = [](PlayerHit& h) -> Contact& { return h.bullets[0].contacts[0]; };
    CHECK(with([&](PlayerHit& h) { h.victim = 1; }) == Refusal::Nonsense);  // himself
    CHECK(with([&](PlayerHit& h) { h.victim = 4; }) == Refusal::Nonsense);
    CHECK(with([&](PlayerHit& h) { h.bullets.clear(); }) == Refusal::Nonsense);
    CHECK(with([&](PlayerHit& h) { h.bullets[0].contacts.clear(); }) == Refusal::Nonsense);
    CHECK(with([&](PlayerHit& h) { first(h).type = Contact::Type::Exit; }) == Refusal::Nonsense);
    CHECK(with([&](PlayerHit& h) { first(h).velocity.x = 2500; }) == Refusal::TooMuch);
    CHECK(with([&](PlayerHit& h) { first(h).mass = 1; }) == Refusal::TooMuch);
    CHECK(with([&](PlayerHit& h) { first(h).mass = 0; }) == Refusal::TooMuch);
    CHECK(with([&](PlayerHit& h) { first(h) = stopped(190, 1900); }) == Refusal::TooMuch);  // each number is possible, the damage is not
    // Half a metre from the skin of the link, or of the hand.
    CHECK(with([&](PlayerHit& h) { first(h).at = {0, 0.1f, 0.64f}; }) == Refusal::None);
    CHECK(with([&](PlayerHit& h) { first(h).at = {0, 0.1f, 0.66f}; }) == Refusal::TooFar);
    CHECK(with([&](PlayerHit& h) { first(h).at = {0, 0.79f, 0}; }) == Refusal::None);
    CHECK(with([&](PlayerHit& h) { first(h).at = {0, 0.81f, 0}; }) == Refusal::TooFar);
    CHECK(with([&](PlayerHit& h) { h.bullets[0].part = Part::LeftHand; first(h).at = {0, 0.61f, 0}; }) == Refusal::TooFar);
    CHECK(with([&](PlayerHit& h) { h.blows.push_back({Part::Head, 1, 76, {}, {}}); }) == Refusal::TooMuch);
    CHECK(with([&](PlayerHit& h) { h.blows.push_back({Part::Head, 1, -1, {}, {}}); }) == Refusal::TooMuch);
    CHECK(with([&](PlayerHit& h) { h.blows.push_back({Part::Head, 1, 20, {}, {1, 0, 0}}); }) == Refusal::None);
    CHECK(with([&](PlayerHit& h) { h.strain[1].integrity = -5; }) == Refusal::TooMuch);
    // Not one number that is none slips through, wherever it stands.
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK(with([&](PlayerHit& h) { first(h).velocity.y = nan; }) != Refusal::None);
    CHECK(with([&](PlayerHit& h) { first(h).after.y = nan; }) != Refusal::None);
    CHECK(with([&](PlayerHit& h) { first(h).at.z = nan; }) != Refusal::None);
    CHECK(with([&](PlayerHit& h) { first(h).normal.z = nan; }) != Refusal::None);
    CHECK(with([&](PlayerHit& h) { first(h).mass_after = nan; }) != Refusal::None);
    CHECK(with([&](PlayerHit& h) { h.blows.push_back({Part::Head, 1, nan, {}, {}}); }) != Refusal::None);

    Maker m(6);
    EnemyHit e = m.enemy_hit(true);
    e.calls[0].amount = -1;
    CHECK(check(e) == Refusal::TooMuch);  // nobody is healed by a bullet
    e.calls[0].amount = 60000;
    CHECK(check(e) == Refusal::TooMuch);
    e.calls[0].amount = 13000;  // a head shot with .50 BMG and quad damage
    CHECK(check(e) == Refusal::None);
    e.calls[0].at = {0, 3, 0};
    CHECK(check(e) == Refusal::TooFar);
    CHECK(check(EnemyHit{}) == Refusal::Nonsense);
    e = {};
    e.on_weapon[1] = 18000;  // .50 BMG on the gun in his hand
    CHECK(check(e) == Refusal::None);
    e.on_weapon[0] = -1;
    CHECK(check(e) == Refusal::TooMuch);
    e = {};
    e.pushes[2].push = {0, 0, 160};  // four loads of the heaviest round that stay in him
    CHECK(check(e) == Refusal::None);
    e.pushes[2].push.x = 700;
    CHECK(check(e) == Refusal::TooMuch);
    e.pushes[2] = {{}, {0, nan, 0}};
    CHECK(check(e) == Refusal::TooMuch);
}

TEST(Limits_TooManyInASecond) {
    Rate r(60);
    int passed = 0;
    for (int i = 0; i < 1000; i++) passed += r.take(5 + i * 0.001);
    CHECK_IN_RANGE(passed, 118, 121);  // the burst and one second's worth
    while (r.take(6)) {}
    CHECK(!r.take(6.01));
    CHECK(r.take(6.02));
    // Two guns of 900 rounds a minute, each bullet through a hand into the chest, for a minute, unevenly on their way.
    Rates two;
    net::Random random(3);
    double sent = 0;
    for (double arrived = 0; sent < 60;) {
        sent += 1.0 / 30;
        arrived = std::max(arrived, sent + random.between(0, 0.4));
        CHECK(two.hits.take(arrived));
    }
}
