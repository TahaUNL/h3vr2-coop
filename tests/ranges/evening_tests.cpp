// Whole evenings: up to four players who do at random what players do, over bad lines, with people coming and going.
// Whenever nobody has done anything for a while everybody has to see the same.
#include <cstdlib>

#include "party.hpp"

using namespace range_test;

namespace {

struct Evening : Party {
    int hits = 0, rounds = 0, off = 0, courses = 0;
    std::array<bool, 4> spoiled{};  // the game had him for itself meanwhile, with its own faults

    Evening(u64 seed, rep::Way way) : Party(4, seed, way) {}

    void act(int who) {
        Range& r = at(who);
        const auto some = [&](int n) { return random.below(n); };
        switch (r.scene()) {
            case Scene::Sniper:
                if (random.chance(0.7)) {
                    const int i = some(3) * some(4);  // often the same ones
                    if (r.stands(i)) r.hit_steel(i);
                } else {
                    at_the_sheet(r, 12);
                }
                break;
            case Scene::Indoor: at_the_sheet(r, 0); break;
            case Scene::Practical:
                if (random.chance(0.3)) r.hit_zones(some(9), {1 + some(3)});
                else in_the_course(who, r);
                break;
            case Scene::Challenges:
                if (who == 0 && random.chance(r.challenge_runs ? 0.03 : 0.2)) {
                    if (r.challenge_runs) r.retry();
                    else r.start(random.chance(0.5) ? "many" : "easy");
                } else if (!r.bulls.empty() && (who == 0 || !r.challenge_runs)) {
                    int i = some(int(r.bulls.size()));
                    if (r.bulls[size_t(i)].no_shoot && random.chance(0.9)) i = 0;
                    r.hit_bull(i, {float(random.between(-0.2, 0.2)), 0, 0});
                }
                break;
            case Scene::Lessons: r.lesson = !r.lesson; break;
            case Scene::None: break;
        }
        hits++;
    }
    void in_the_course(int who, Range& r) {
        const auto some = [&](int n) { return random.below(n); };
        Range::Stood& s = r.stood;
        if (who == 0 && (r.card || !s.on)) {
            if (r.card && random.chance(0.5) && r.state == Body::Free) r.put_card_away();
            else if (random.chance(0.5)) r.feet_at = Range::kUp.p, r.choose(Range::kPlans[some(3)].id, some(2)), courses++;  // the panel is in the lobby
        } else if (who == 0 && s.barrier) {
            if (random.chance(0.4)) r.start_course();
        } else if (who == 0 && random.chance(0.03)) {
            r.choose_again();
        } else if (s.on && !s.barrier) {
            const double what = random.unit();
            if (what < 0.03) r.press_end();
            else if (what < 0.05) r.return_to_menu();
            else if (what < 0.2 && s.plan->posts) r.hand(some(2), random.chance(0.5));
            else if (what < 0.25) r.hand_forced_open(some(2));
            else r.fire(some(int(s.marks.size()) + 1) - 1, 1 + some(3), random.chance(0.1));
        }
    }
    void at_the_sheet(Range& r, int i) {
        const double what = random.unit();
        if (what < 0.75) r.shoot_paper(i, float(random.between(-0.5, 0.5)), float(random.between(-0.5, 0.5)), 0, 1 + random.below(9));
        else if (what < 0.8) r.wipe(i);
        else r.rail(i, random.chance(0.5) ? 1 : -1);
    }

    void busy_time(double seconds) {
        for (const double end = net.now + seconds; net.now < end; frame()) {
            for (int i = 0; i < count(); i++)
                if (random.chance(kFrame * 4) && machines[size_t(i)]->playing() && !machines[size_t(i)]->frozen) act(i);
            for (int i = 0; i < count(); i++) {
                Range& r = at(i);
                if (r.scene() != Scene::Practical) {
                    spoiled[size_t(i)] = false;
                    continue;
                }
                // The host is alone now and then: then the game's own way is taken, in which a knife is there twice.
                if (r.things.empty() && !r.stood.on) dress(r, true, i != 0), spoiled[size_t(i)] = false;
                spoiled[size_t(i)] |= machines[size_t(i)]->asleep || !machines[size_t(i)]->registry;
            }
            // This feature alone is switched off for a while, the host's as well.
            for (auto& m : machines) {
                if (!m->registry || !random.chance(m->asleep ? kFrame / 3 : kFrame / 25)) continue;
                if (m->asleep) m->switch_on();
                else if (m->playing()) {
                    // Whoever lies dead in a course then does not get back what he had: what is put on a dead one is lost (CourseGuest::stop).
                    if (m->range.scene() == Scene::Practical && m->range.stood.on && m->range.state == Body::Dead) spoiled[size_t(m->number)] = true;
                    m->switch_off(), off++;
                }
            }
            for (int i = 1; i < count(); i++) {
                Machine& m = *machines[size_t(i)];
                if (!m.registry) {
                    if (random.chance(kFrame / 3)) m.join();
                } else if (random.chance(kFrame / 25)) {
                    m.leave();
                } else if (random.chance(kFrame / 15)) {
                    net.outage(rep::PeerId(i), random.between(0.5, 7));
                }
                if (m.range.state == Body::Free ? random.chance(kFrame / 20) : random.chance(kFrame / 2)) {
                    m.range.state = m.range.state == Body::Free ? (random.chance(0.5) ? Body::Dead : Body::Busy) : Body::Free;
                    if (m.range.state == Body::Dead) m.range.feet_at = Range::kUp.p;
                }
            }
            // The host dies: the game fails what runs. Or he takes his headset off for a moment.
            Range& host = at(0);
            bool& away = machines[0]->frozen;
            if (random.chance(away ? kFrame / 2 : kFrame / 40)) away = !away;
            if (!away && host.stood.judged && random.chance(kFrame / 30)) host.fail_course();
        }
    }

    void look(const char* scene) {
        for (auto& m : machines) {
            m->range.state = Body::Free;
            m->frozen = false;
            if (m->asleep) m->switch_on();
        }
        run(std::max(net.restored() - net.now, 0.0) + 1);
        REQUIRE(everybody_plays());
        const std::string when = testing::format("round %d, %s", ++rounds, scene);
        same_as_the_host(when.c_str());
        for (auto& m : machines) {
            if (m->host() || !m->registry) continue;
            const Range &a = at(0), &b = m->range;
            CHECK_MSG(!b.challenge_runs && b.results.empty(), "%s: machine %d has a challenge of its own", when.c_str(), m->number);
            CHECK_MSG(!b.dark, "%s: machine %d is in the dark", when.c_str(), m->number);
            const size_t there = a.challenge_runs ? a.bulls.size() : 0;
            CHECK_MSG(b.bulls.size() == there, "%s: machine %d has %d targets, the host %d", when.c_str(), m->number, int(b.bulls.size()), int(there));
            for (size_t i = 0; i < there && b.bulls.size() == there; i++)
                CHECK_MSG(a.bulls[i].completed == b.bulls[i].completed, "%s: machine %d: target %d differs", when.c_str(), m->number, int(i));
            const bool waits = a.stood.on && ((!a.stood.barrier && !a.stood.judged) || b.up);  // for the next one: he has come to the result, has gone up, or it was called off
            CHECK_MSG(b.stood.on == a.stood.on || (waits && !b.stood.on), "%s: machine %d has %s", when.c_str(), m->number, b.stood.on ? "a course and the host none" : "no course and the host one");
            if (a.stood.on && b.stood.on) same_course(a, b, when.c_str(), m->number);
            // Behind the end everybody's shutters are his own.
            if (a.stood.running && a.stood.judged && b.stood.on) for (int post = 0; post < a.stood.plan->posts; post++) CHECK_MSG(a.stood.open[post] == b.stood.open[post], "%s: machine %d: a shutter differs: %d at the host's, whose hand is on it: %d; here %d and %d; everybody has heard of %d", when.c_str(), m->number, a.stood.open[post], a.stood.my_hand[post], b.stood.open[post], b.stood.my_hand[post], int(machines[0]->core.course().posts));
            CHECK_MSG(b.course_results.empty(), "%s: machine %d has a result of its own", when.c_str(), m->number);
            if (m->range.scene() == Scene::Practical && !b.stood.on && !spoiled[size_t(m->number)] && !b.things.empty())
                CHECK_MSG((on_him(b) == std::multiset<std::string>{"own gun", "bandage", "knife (hand)"}), "%s: player %d has not what he had before", when.c_str(), m->number);
        }
    }
};

void evening(u64 seed, rep::Way way) {
    Evening p(seed, way);
    p[0].open_session();
    for (int i = 1; i < 4; i++) p[i].join();
    const std::pair<Scene, const char*> scenes[] = {
        {Scene::Sniper, "sniper range"}, {Scene::Challenges, "challenges"}, {Scene::Indoor, "indoor range"},
        {Scene::Practical, "practical range"}, {Scene::Challenges, "challenges again"}, {Scene::Practical, "practical range again"}, {Scene::Lessons, "lessons"}, {Scene::Sniper, "sniper range again"},
    };
    for (const auto& [scene, name] : scenes) {
        p[0].go_to(scene);
        p.busy_time(p.random.between(2, 8));
        p.look(name);
        p.busy_time(p.random.between(2, 12));
        p.look(name);
    }
    CHECK(p.hits > 200);
    // It was worth looking at.
    static int strikes = 0, completed = 0, failed = 0, shows = 0, off = 0, courses = 0, judged = 0;
    courses += p.courses;
    judged += int(p.at(0).course_results.size());
    strikes += p.at(0).strikes;
    off += p.off;
    for (const Result& r : p.at(0).results) (r.completed ? completed : failed)++;
    for (auto& m : p.machines) shows += m->range.shows;
    if (testing::option("log")) std::printf("      so far: %d hits of guests, %d completed, %d failed, %d changes shown, %d times switched off; %d courses, %d judged\n", strikes, completed, failed, shows, off, courses, judged);
}

}  // namespace

TEST(Evening_GoodLine) {
    for (u64 seed = 1; seed <= 6; seed++) evening(seed, {.latency = 0.005, .jitter = 0.002});
}

TEST(Evening_BadLine) {
    for (u64 seed = 1; seed <= 6; seed++) evening(100 + seed, {.latency = 0.07, .jitter = 0.04, .loss = 0.08, .repeat = 0.03});
}

TEST(Evening_ManySeeds) {
    const int first = std::atoi(testing::option("first", "0")), seeds = std::atoi(testing::option("seeds", "15"));
    for (int s = first; s < first + seeds; s++) {
        net::Random r(u64(s) + 900);
        const int before = testing::failures();
        evening(1000 + u64(s), {.latency = r.between(0.001, 0.15), .jitter = r.between(0, 0.05), .loss = r.between(0, 0.15), .late = r.between(0, 0.02)});
        if (testing::failures() == before) continue;
        std::printf("    seed %d\n", s);
        break;
    }
}
