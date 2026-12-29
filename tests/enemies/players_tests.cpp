// The players in the AI world: who can be seen, who is dropped as a target, and that nobody looks at an object
// that is gone.
#include <map>

#include "air.hpp"
#include "game/enemies/people.hpp"
#include "game/enemies/players.hpp"
#include "game/enemies/turrets.hpp"
#include "testing.hpp"

using namespace enemies_test;
using namespace coop::enemies;
using rep::kMaxPeers;
using rep::PeerId;

namespace {

struct AiGame final : AiWorld {
    struct Body;
    bool ready = true;
    int frame = 0, made = 0, told = 0;
    bool own_neutral = false;
    std::vector<Body*> bodies;

    struct Body final : AiBody {
        AiGame* game;
        PeerId who;
        Pose at;
        bool visible = true, neutral = false, there = true;  // the game makes them visible
        Armed armed;
        int retired_in = 0;
        Body(AiGame* g, PeerId p, const Pose& eyes) : game(g), who(p), at(eyes) { g->bodies.push_back(this); }
        ~Body() override {
            // Threat.GetPosition of somebody who had him as a target, in every frame until he thinks of something else.
            CHECK_MSG(!there || game->scene_gone, "the object of player %d goes before its entity", who);
            CHECK_MSG(game->scene_gone || game->frame - retired_in > 360, "the object of player %d goes %d frames after its entity", who,
                      game->frame - retired_in);
            std::erase(game->bodies, this);
        }
        void move(const Pose& eyes, bool told) override {
            CHECK(there);
            at = eyes;
            game->told += told;
        }
        void set_visible(bool v) override { visible = v; }
        void set_neutral(bool n) override { neutral = n; }
        void arm(const Armed& a) override { armed = a; }
        void retire() override {
            CHECK(there);
            there = false;
            retired_in = game->frame;
        }
    };
    bool scene_gone = false;

    std::unique_ptr<AiBody> make(PeerId p, const Pose& eyes) override {
        if (!ready) return nullptr;
        made++;
        return std::make_unique<Body>(this, p, eyes);
    }
    std::unique_ptr<AiBody> make_aim_point(const Pose& at) override { return make(rep::kNoPeer, at); }
    void set_own_neutral(bool n) override { own_neutral = n; }
    Body* of(PeerId p) {
        for (Body* b : bodies)
            if (b->who == p && b->there) return b;
        return nullptr;
    }
};

using Now = std::array<PlayerNow, kMaxPeers>;

PlayerNow living(Vec3 at = {}) {
    PlayerNow p;
    p.here = p.alive = true;
    p.eyes.p = at;
    return p;
}

}  // namespace

TEST(Players_WhoCanBeSeenAndShot) {
    for (int bits = 0; bits < 32; bits++) {
        const bool host = bits & 1, shared = bits & 2, alive = bits & 4, ghost = bits & 8, silent = bits & 16;
        AiGame game;
        Players players(game);
        Now now{};
        now[0] = living();
        now[1] = living();
        now[1].alive = alive, now[1].ghost = ghost, now[1].silent = silent;
        const PeerId self = host ? 0 : 2, other = 1;
        if (!host) now[2] = living();
        game.frame++;
        players.update(self, now, {host, shared}, 1);
        const AiGame::Body* b = game.of(other);
        REQUIRE(b);
        CHECK_EQ(b->visible, host && shared && alive && !ghost && !silent);
        CHECK_EQ(players.seen(), int(b->visible));
        // On a client he is what turrets shoot at: never neutral there, or they would hold their fire.
        CHECK_EQ(b->neutral, host && !(alive && !silent));
        CHECK(!game.of(self));
        game.scene_gone = true;
        players.scene_leaving();
    }
}

TEST(Players_OurOwnIsLeftAloneWhileHeIsDead) {
    AiGame game;
    Players players(game);
    Now now{};
    now[0] = living();
    players.update(0, now, {true, true}, 1);
    CHECK(!game.own_neutral);
    now[0].alive = false;
    players.update(0, now, {true, true}, 2);
    CHECK(game.own_neutral);
    now[0].alive = true;
    players.update(0, now, {true, true}, 3);
    CHECK(!game.own_neutral);
    // The session ends while he is dead: the game gets its player back as he was.
    now[0].alive = false;
    players.update(0, now, {true, true}, 4);
    CHECK(game.own_neutral && players.busy());
    players.update(rep::kHost, Now{}, {}, 5);
    CHECK(!game.own_neutral && !players.busy());
    // On a client enemies do not think: nothing to do.
    now[1] = living();
    now[1].alive = false;
    players.update(1, now, {false, true}, 6);
    CHECK(!game.own_neutral);
    game.scene_gone = true;
    players.scene_leaving();
}

TEST(Players_ComeAndGoInAnyOrder) {
    for (u32 seed = 1; seed <= 200; seed++) {
        Random r(seed);
        AiGame game;
        Players players(game);
        Now now{};
        now[0] = living();
        double time = 10;
        int made_before = 0;
        for (int i = 0; i < 2000; i++) {
            time += 1.0 / 72;
            game.frame++;
            game.ready = !r.chance(0.02);
            for (PeerId p = 1; p < kMaxPeers; p++) {
                PlayerNow& player = now[p];
                if (r.chance(0.01)) {
                    player = player.here ? PlayerNow{} : living({r.f(-9, 9), 1, 0});
                    player.alive = r.chance(0.5);  // comes out of his tube first
                }
                if (r.chance(0.02)) player.alive = !player.alive;
                if (r.chance(0.01)) player.ghost = !player.ghost;
                if (r.chance(0.01)) player.silent = !player.silent;
                if (r.chance(0.05)) player.armed.firearm = !player.armed.firearm;
                player.eyes.p.x += r.f(-0.02f, 0.02f);
            }
            players.update(0, now, {true, true}, time);
            for (PeerId p = 1; p < kMaxPeers; p++) {
                const AiGame::Body* b = game.of(p);
                if (!now[p].here) {
                    CHECK_MSG(!b, "seed %u: player %d is gone, his entity is not", seed, p);
                    continue;
                }
                if (!b) continue;  // the AI world was not ready
                const bool there = now[p].alive && !now[p].silent;
                CHECK_EQ(b->visible, there && !now[p].ghost);
                CHECK_EQ(b->neutral, !there);
                CHECK(b->armed == now[p].armed);
                CHECK(b->at.p == now[p].eyes.p);
            }
            made_before = game.made;
        }
        CHECK(made_before > 0);
        // The session is over.
        for (int i = 0; players.busy(); i++) {
            REQUIRE(i < 1000);
            game.frame++;
            players.update(0, Now{}, {}, time += 1.0 / 72);
        }
        CHECK(game.bodies.empty());
    }
}

TEST(Players_WhenTheSessionOfAGuestEndsNobodyStays) {
    AiGame game;
    Players players(game);
    Now now{};
    for (PeerId p = 0; p < 3; p++) now[p] = living({float(p), 0, 0});
    game.frame++;
    players.update(2, now, {false, true}, 1);
    CHECK(game.of(0) && game.of(1) && !game.of(2));
    // From now on he is number 0 himself.
    for (int i = 0; players.busy(); i++) {
        REQUIRE(i < 1000);
        game.frame++;
        players.update(rep::kHost, Now{}, {}, 2 + i / 72.0);
        CHECK(!game.of(0) && !game.of(1));
    }
    CHECK(game.bodies.empty());
}

TEST(Players_HeadsFollowAtOnceAndTheAiWorldIsToldTwentyTimesASecond) {
    AiGame game;
    Players players(game);
    Now now{};
    now[1] = living();
    for (int i = 0; i < 720; i++) {
        now[1].eyes.p.x += 0.02f;
        players.update(0, now, {true, true}, 5 + i / 72.0);
        CHECK(game.of(1)->at.p == now[1].eyes.p);  // an enemy who shoots at him looks there in every frame
    }
    CHECK_IN_RANGE(game.told, 150, 230);
    game.scene_gone = true;
    players.scene_leaving();
}

TEST(Players_AnAiWorldThatFailsIsNotAskedInEveryFrame) {
    struct Never final : AiWorld {
        int asked = 0;
        std::unique_ptr<AiBody> make(PeerId, const Pose&) override {
            asked++;
            return nullptr;
        }
        std::unique_ptr<AiBody> make_aim_point(const Pose&) override { return nullptr; }
        void set_own_neutral(bool) override {}
    } game;
    Players players(game);
    Now now{};
    now[1] = living();
    for (int i = 0; i < 72 * 60; i++) players.update(0, now, {true, true}, i / 72.0);
    CHECK_IN_RANGE(game.asked, 4, 9);
}

TEST(Players_NearOnesKeepTheWorldAwake) {
    AiGame game;
    Players players(game);
    Now now{};
    now[0] = living({0, 1.6f, 0});
    now[1] = living({100, 1.6f, 0});
    now[2] = living({200, 1.6f, 0});
    now[2].silent = true;
    players.update(0, now, {true, true}, 1);
    CHECK(players.anybody_near({3, 0, 0}, 5));
    CHECK(!players.anybody_near({3, 0, 0}, 5, true));
    CHECK(players.anybody_near({97, 0, 0}, 5, true));
    CHECK(!players.anybody_near({200, 0, 0}, 5));
    // What our own player cannot see may freeze, unless a friend can see it; nobody who lies there ever.
    CHECK(players.may_freeze({0, 0, 0}, false));
    CHECK(!players.may_freeze({70, 0, 0}, false));
    CHECK(!players.may_freeze({0, 0, 0}, true));
    game.scene_gone = true;
    players.scene_leaving();
}

TEST(AimPoints_AreThereAsLongAsSomebodyAims) {
    AiGame game;
    AimPoints points(game);
    double now = 1;
    const auto frame = [&](bool aims) {
        game.frame++;
        now += 1.0 / 72;
        AiBody* body = aims ? points.at(77, {{float(now), 0, 0}, {}}, now) : nullptr;
        points.update(now);
        return body;
    };
    game.ready = false;
    CHECK(!frame(true));
    game.ready = true;
    AiBody* first = frame(true);
    REQUIRE(first);
    for (int i = 0; i < 100; i++) CHECK(frame(true) == first);
    CHECK_EQ(game.made, 1);
    CHECK(distance(game.bodies[0]->at.p, {float(now), 0, 0}) < 0.001f);
    for (int i = 0; i < 40; i++) frame(false);  // he looks away for a moment
    CHECK(frame(true) == first);
    for (int i = 0; i < 1000; i++) frame(false);
    CHECK(game.bodies.empty() && !points.busy());
    CHECK(frame(true) && game.made == 2);
    game.scene_gone = true;
    points.scene_leaving();
}

TEST(People_LookTheSameEverywhereAndStrangersGo) {
    CHECK_EQ(seed_of_person("extref://footlong.base/NPCIdentity/StarterMeat"), seed_of_person("extref://footlong.base/NPCIdentity/StarterMeat"));
    CHECK(seed_of_person("extref://footlong.base/NPCIdentity/StarterMeat") != seed_of_person("extref://footlong.base/NPCIdentity/PocketMeat"));

    struct Made {
        bool exists = true, person = false;
        int removed = 0;
    } things[4];
    Strays strays;
    const auto judge = [&] {
        const auto of = [](const void* t) { return const_cast<Made*>(static_cast<const Made*>(t)); };
        strays.judge([&](const void* t) { return of(t)->exists; }, [&](const void* t) { return of(t)->person; },
                     [&](const void* t) { of(t)->removed++; });
    };
    for (Made& m : things) strays.made(&m);
    strays.made(&things[3]);  // when it was made, and when all who are there were looked at
    judge();  // still the frame in which they were made
    for (Made& m : things) CHECK(!m.removed);
    things[1].person = true;   // SosigNPCSpawner has said who he is
    things[2].exists = false;  // gone again
    judge();
    CHECK(things[0].removed == 1 && !things[1].removed && !things[2].removed && things[3].removed == 1);
    things[0].removed = 0;
    judge();
    CHECK(!things[0].removed);
}
