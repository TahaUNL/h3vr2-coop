// Wounds: their list, what a machine paints from it, and how they bleed.
#include <map>
#include <memory>

#include "game/puppet/bleeding.hpp"
#include "game/puppet/marks.hpp"
#include "helpers.hpp"

namespace coop::puppet {

namespace {

using Buffer = std::vector<u8>;

Mark ball(int link, Vec3 at, float radius = 0.05f, float damage = 1) {
    Mark m;
    m.link = u8(link);
    m.at = at;
    m.radius = radius;
    m.damage = m.deform = damage;
    return m;
}

Mark any_mark(Random& r) {
    Mark m = ball(r.below(4), any_point(r, 0.35f), between(r, 0.03f, 0.3f), between(r, 0, 4));
    m.deform = between(r, 0, 4);
    if (r.chance(0.3)) {
        m.line = true;
        m.to = any_point(r, 0.35f);
        m.to_radius = between(r, 0.03f, 0.1f);
    }
    if (r.chance(0.3)) m.bleeding = between(r, 0.2f, 20);
    return m;
}

Buffer field_of(MarkList& list) {
    Buffer b;
    Writer w{b};
    list.write(w);
    CHECK(w.ok());
    return b;
}

/// A body on some machine: what is painted on it, as the game would add it up.
struct Body {
    MarkView view;
    std::map<int, float> paint;  // damage per link
    int painted = 0, wiped = 0, bled = 0, splashed = 0;

    explicit Body(Bytes first = {}) { CHECK(view.read(first)); }
    void work(double now) {
        for (;;) {
            const MarkView::Work w = view.next(now);
            if (w.what == MarkView::Work::Nothing) return;
            if (w.what == MarkView::Work::Wipe) {
                paint.clear();
                wiped++;
                continue;
            }
            if (w.what == MarkView::Work::Paint) {
                paint[w.mark->link] += w.mark->damage;
                painted++;
                splashed += w.fresh;
            }
            if (w.fresh && w.mark->bleeding > 0) bled++;
        }
    }
    float total() const {
        float sum = 0;
        for (const auto& [link, damage] : paint) sum += damage;
        return sum;
    }
};

}  // namespace

TEST(Mark_KeepsWhatCanBeSeen) {
    Random random{1};
    size_t longest_ball = 0, longest_line = 0;
    for (int i = 0; i < 3000; i++) {
        const Mark m = any_mark(random);
        Buffer b;
        Writer w{b};
        write_mark(w, m);
        Reader r{b};
        const Mark back = read_mark(r);
        CHECK(r.done());
        CHECK_EQ(int(back.link), int(m.link));
        CHECK_EQ(back.line, m.line);
        CHECK(near(back.at, m.at, 0.003f));
        CHECK(std::fabs(back.radius - m.radius) < 0.005f);
        CHECK(std::fabs(back.damage - m.damage) < 0.13f && std::fabs(back.deform - m.deform) < 0.13f);
        CHECK(std::fabs(back.bleeding - m.bleeding) < 0.08f + 0.1f * m.bleeding);
        if (m.line) CHECK(near(back.to, m.to, 0.003f) && std::fabs(back.to_radius - m.to_radius) < 0.005f);
        (m.line ? longest_line : longest_ball) = std::max(m.line ? longest_line : longest_ball, b.size());
    }
    CHECK_IN_RANGE(longest_ball, 1, 7);
    CHECK_IN_RANGE(longest_line, 1, 11);
}

TEST(Mark_LongBladeStaysOnItsLine) {
    // A sword of 1.2 m through the chest: base and tip are far outside of what a mark can say.
    Random random{2};
    for (int i = 0; i < 500; i++) {
        Mark m = ball(kTorso, {});
        const Vec3 through = any_point(random, 0.1f), way = normalized(any_point(random, 1), kX);
        m.line = true;
        m.at = through - way * between(random, 0.3f, 0.9f);
        m.to = through + way * between(random, 0.1f, 0.9f);
        m.to_radius = m.radius;
        Buffer b;
        Writer w{b};
        write_mark(w, m);
        Reader r{b};
        const Mark back = read_mark(r);
        CHECK(back.line);
        CHECK(length(back.at) < 0.61f && length(back.to) < 0.61f);
        const Vec3 kept = normalized(back.to - back.at);
        CHECK_MSG(length(cross(through - back.at, kept)) < 0.004f, "%.4f m beside the blade", length(cross(through - back.at, kept)));
    }
    Mark beside = ball(kTorso, {2, 0, 0});
    beside.line = true;
    beside.to = {2, 1, 0};
    Buffer b;
    Writer w{b};
    write_mark(w, beside);
    Reader r{b};
    CHECK_EQ(read_mark(r).damage, 0.0f);  // it does not touch him
}

TEST(Mark_OfAnAmountIsTheGamesRule) {  // PlayerMirrorBody.PlayerTakeDamage
    const Mark scratch = wound_of(kHead, {}, 1), shot = wound_of(kHead, {}, 5), heavy = wound_of(kHead, {}, 100), more = wound_of(kHead, {}, 400);
    CHECK(std::fabs(scratch.radius - 0.01f) < 1e-6f && std::fabs(scratch.damage - 0.2f) < 1e-6f);
    CHECK(std::fabs(shot.radius - (0.01f + 0.39f * 4 / 99)) < 1e-6f && std::fabs(shot.damage - 1) < 1e-6f && shot.deform == shot.damage);
    CHECK(std::fabs(heavy.radius - 0.4f) < 1e-6f && heavy.damage == 2);
    CHECK(more.radius == heavy.radius && more.damage == 2);
    CHECK_EQ(wound_of(kHead, {}, -3).damage, 0.0f);
}

TEST(Batch_ABladeInTheBodyIsOneLine) {
    MarkBatch batch;
    Mark cut = ball(kTorso, {-0.2f, 0, 0}, 0.06f, 0.2f);
    cut.line = true;
    cut.to = {0.2f, 0, 0};
    cut.deform = 0.1f;
    for (int i = 0; i < 20; i++) batch.add(cut);  // a quarter of a second
    CHECK_EQ(batch.marks().size(), size_t(1));
    CHECK(std::fabs(batch.marks()[0].damage - 4) < 1e-3f);
    for (int i = 0; i < 1000; i++) batch.add(cut);
    CHECK_EQ(batch.marks()[0].damage, 15.0f);
    batch.clear();
    for (int i = 0; i < 20; i++) {  // pulled through him: 20 cm
        cut.at.y = cut.to.y = 0.01f * float(i);
        batch.add(cut);
    }
    CHECK_IN_RANGE(batch.marks().size(), 5, 14);
    batch.add(ball(kTorso, cut.at));  // a stab at the same place is something else
    CHECK(!batch.marks().back().line);
}

/// The muzzle strikes him and the shot goes off, or a claw that has struck him is out again at once: a small hole in a wide dent, in one message. Joined it was open flesh as wide as the dent.
TEST(Batch_AHoleInADentStaysSmall) {
    Mark dent = ball(kTorso, {0, 0.05f, 0.14f}, 0.1f, 0);
    dent.deform = 0.3f;
    const Mark hole = ball(kTorso, {0.004f, 0.052f, 0.14f}, 0.03f, 2);
    for (const bool dent_first : {true, false}) {
        MarkBatch batch;
        for (int i = 0; i < 2; i++) batch.add(dent_first ? dent : hole), batch.add(dent_first ? hole : dent);
        REQUIRE(batch.marks().size() == 2);  // two of a kind are one all the same
        for (const Mark& m : batch.marks()) {
            CHECK_MSG(is_hole(m) ? m.radius < 0.031f && m.damage == 4 && m.deform == 4 : std::fabs(m.deform - 0.6f) < 1e-4f && m.radius == 0.1f, "%s", in_words(m).c_str());
        }
    }
}

TEST(List_EverybodyPaintsEveryWoundOnce) {
    MarkList list;
    Body early;
    Random random{3};
    float all = 0;
    double now = 0;
    for (int i = 0; i < 40; i++, now += 0.2) {
        const int hits = random.below(4);
        for (int k = 0; k < hits; k++) list.add(any_mark(random));
        if (list.changed()) CHECK(early.view.read(field_of(list)));
        CHECK(!list.changed());
        early.work(now);
    }
    for (size_t i = 0; i < list.size(); i++) all += list[i].damage;
    CHECK(list.size() > 20);
    CHECK_EQ(early.painted, int(list.size()));
    CHECK_EQ(early.splashed, early.painted);
    CHECK_EQ(early.wiped, 0);
    CHECK_MSG(std::fabs(early.total() - all) < 0.01f, "%.2f painted, %.2f in the list", early.total(), all);

    Body late{field_of(list)};  // joins now: the same wounds, but nothing splashes
    late.work(now);
    CHECK_EQ(late.painted, early.painted);
    CHECK_EQ(late.splashed + late.bled, 0);
    CHECK(std::fabs(late.total() - early.total()) < 0.01f);
    CHECK(early.view.read(field_of(list)));  // the same again
    early.work(now);
    CHECK_EQ(early.painted, late.painted);
}

TEST(List_StaysSmallAndKeepsTheLook) {
    for (int most : {MarkList::kPlayers, MarkList::kEnemies}) {
        MarkList list{most};
        Body body;
        Random random{4};
        for (int i = 0; i < 1000; i++) {
            Mark m = any_mark(random);
            m.line = false;
            list.add(m);
            CHECK(int(list.size()) <= most);
            const Mark& newest = list[list.size() - 1];
            CHECK(near(newest.at, m.at, 0.003f) && std::fabs(newest.damage - m.damage) < 0.13f);
            if (i % 3 == 0) CHECK(body.view.read(field_of(list)));
            body.work(i);
        }
        CHECK(body.view.read(field_of(list)));
        body.work(1000);
        // Merging must not paint anything twice: every wound was new once.
        CHECK_EQ(body.painted, 1000);
        CHECK_EQ(body.wiped, 0);
        CHECK_IN_RANGE(int(field_of(list).size()), most * 5, most * 8);
        for (int link = 0; link < 4; link++) {
            int there = 0;
            for (size_t i = 0; i < list.size(); i++) there += list[i].link == link;
            CHECK_MSG(there > most / 12, "%d wounds on link %d", there, link);
        }
    }
}

TEST(List_TwoWoundsAtOnePlaceBecomeOne) {
    MarkList list{4};
    list.add(ball(kTorso, {0, 0.1f, 0.15f}, 0.05f, 1));
    list.add(ball(kHead, {0, 0, 0.15f}, 0.05f, 1));
    list.add(ball(kTorso, {0, 0.1f, 0.15f}, 0.05f, 1.5f));
    list.add(ball(kLowerLegs, {0, 0, 0.15f}, 0.05f, 1));
    field_of(list);
    list.add(ball(kUpperLegs, {0, 0, 0.15f}, 0.05f, 1));
    CHECK_EQ(list.size(), size_t(4));
    CHECK_EQ(int(list[0].link), int(kHead));  // the first one is part of the third now
    CHECK_EQ(int(list[1].link), int(kTorso));
    CHECK_MSG(std::fabs(list[1].damage - 2.5f) < 0.2f && std::fabs(list[1].radius - 0.05f) < 0.01f, "%.2f %.3f", list[1].damage, list[1].radius);
    field_of(list);
    list.add(ball(kUpperLegs, {0, 0, -0.15f}, 0.05f, 1));  // nothing lies together: the oldest goes
    CHECK_EQ(list.size(), size_t(4));
    CHECK_EQ(int(list[0].link), int(kTorso));
}

/// He was shot and is beaten then until the list is full. Whoever paints him anew sees no hole that is as wide as a dent.
TEST(List_ADentMakesNoOldHoleWider) {
    MarkList list{8};
    Mark cut = ball(kHead, {0, 0, 0.15f});
    cut.line = true, cut.to = {0.1f, 0, 0.1f};
    Mark dent = ball(kTorso, {0, 0.05f, 0.14f}, 0.1f, 0);
    dent.deform = 0.5f;
    list.add(cut), list.add(cut);
    list.add(ball(kTorso, {0, 0.05f, 0.14f}, 0.03f, 2));
    list.add(dent);
    while (list.size() < 8) list.add(cut);
    field_of(list);
    list.add(ball(kLowerLegs, {0, 0, 0.15f}));
    CHECK_EQ(list.size(), size_t(8));
    int holes = 0, dents = 0;
    for (size_t i = 0; i < list.size(); i++) {
        const Mark& m = list[i];
        if (m.link != kTorso) continue;
        (is_hole(m) ? holes : dents)++;
        CHECK_MSG(!is_hole(m) || m.radius < 0.04f, "%s", in_words(m).c_str());
    }
    CHECK(holes == 1 && dents == 1);
    // Two dents that lie together are still one.
    dent.at.x += 0.02f;
    list.add(dent), field_of(list);
    list.add(ball(kUpperLegs, {0, 0, 0.15f}));
    dents = 0;
    for (size_t i = 0; i < list.size(); i++) dents += list[i].link == kTorso && !is_hole(list[i]);
    CHECK(list.size() == 8 && dents == 1);
}

TEST(List_NewWoundsAreNeverPartOfOldOnes) {
    // 70 hits between two messages, all at one place: no viewer may miss the paint of any of them for good.
    MarkList list;
    for (int i = 0; i < 60; i++) list.add(ball(i % 4, any_point(*std::make_unique<Random>(u64(i + 1)), 0.3f)));
    Body body;
    CHECK(body.view.read(field_of(list)));
    body.work(0);
    const int before = body.painted;
    for (int i = 0; i < 30; i++) list.add(ball(kTorso, {0, 0, 0.15f}, 0.05f, 0.5f));
    int new_ones = 0;
    for (size_t i = 0; i < list.size(); i++) new_ones += list[i].link == kTorso && near(list[i].at, {0, 0, 0.15f}, 0.003f) && list[i].damage < 0.7f;
    CHECK_EQ(new_ones, 30);
    CHECK(body.view.read(field_of(list)));
    body.work(1);
    CHECK_EQ(body.painted - before, 30);
}

/// Of a fall nothing is to be seen on a body, but the game paints it on the figures that it draws of its player. The others hear nothing of it, and it takes no room from what they see.
TEST(List_WhatOnlyISeeIsNotTold) {
    MarkList list;
    Body others, mine;
    const auto look = [&](double now) {
        if (list.changed()) CHECK(others.view.read(field_of(list)));
        Buffer all;
        Writer w{all};
        list.describe(w, true);
        CHECK(mine.view.read(all));
        others.work(now), mine.work(now);
    };
    list.add(ball(kHead, {0, 0, 0.15f}));
    look(0);
    list.add(ball(kLowerLegs, {0, 0, 0.15f}), MarkList::For::Me);
    CHECK(!list.changed());
    look(1);
    CHECK(others.painted == 1 && mine.painted == 2);
    list.add(ball(kTorso, {0, 0, 0.15f}));
    look(2);
    CHECK(others.painted == 2 && others.splashed == 2 && mine.painted == 3 && mine.paint.contains(kLowerLegs) && !others.paint.contains(kLowerLegs));
    // Somebody who comes now hears of the two that he can see.
    Body late{field_of(list)};
    late.work(3);
    CHECK_EQ(late.painted, 2);

    // A laser burns him twenty times a second: all of it is painted, and the wounds of others stay in the list.
    Random random{9};
    for (int i = 0; i < 100; i++) list.add(ball(kUpperLegs, {0.001f * float(i % 7), 0, 0.15f}, 0.02f, 0.5f), MarkList::For::Me), look(4 + 0.05 * i);
    CHECK(list.count(MarkList::For::Me) == size_t(MarkList::kForMe) && list.count(MarkList::For::Everybody) == 2);
    CHECK(mine.painted == 103 && mine.wiped == 0 && others.painted == 2);
    for (int i = 0; i < 200; i++) list.add(any_mark(random)), look(20 + 0.05 * i);
    CHECK(list.count(MarkList::For::Me) == size_t(MarkList::kForMe) && list.count(MarkList::For::Everybody) == size_t(MarkList::kPlayers));
    CHECK(mine.painted == 303 && others.painted == 202 && mine.wiped + others.wiped == 0);
    CHECK_IN_RANGE(mine.total() - others.total(), 51, 56);  // what is told is a little rounder

    list.clear();
    look(50);
    CHECK(mine.total() == 0 && others.total() == 0 && list.size() == 0);
}

TEST(View_OwnBlowsAreNotPaintedTwice) {
    MarkList victim;
    Body attacker, other;
    // My knife: the game has painted it here already. The victim's machine takes over my numbers.
    Mark stab = ball(kTorso, {0.05f, 0.1f, 0.14f}, 0.04f, 0.8f);
    stab.bleeding = 6;
    attacker.paint[kTorso] += stab.damage;
    attacker.view.painted_here(stab, 10);
    attacker.work(10);
    victim.add(stab);
    victim.add(ball(kHead, {0, 0, 0.15f}));  // somebody else at the same moment
    const Buffer field = field_of(victim);
    CHECK(attacker.view.read(field) && other.view.read(field));
    attacker.work(10.1);
    other.work(10.1);
    CHECK_EQ(attacker.painted, 1);
    CHECK_EQ(other.painted, 2);
    CHECK_EQ(attacker.bled, 1);  // the paint was there, the mustard was not
    CHECK_EQ(other.bled, 1);
    CHECK_MSG(std::fabs(attacker.total() - other.total()) < 0.1f, "%.2f %.2f", attacker.total(), other.total());
    // Twice at the same place are two.
    attacker.view.painted_here(stab, 11);
    victim.add(stab);
    victim.add(stab);
    CHECK(attacker.view.read(field_of(victim)));
    attacker.work(11);
    CHECK_EQ(attacker.painted, 2);
    attacker.work(20);
    CHECK_EQ(attacker.wiped, 0);
}

/// I have struck him and drawn my blade out at the same place. The dent is painted here, the hole is not: the game leaves that to me.
TEST(View_MyDentIsNotTheHoleBesideIt) {
    Mark dent = ball(kTorso, {0, 0.05f, 0.14f}, 0.1f, 0);
    dent.deform = 0.5f;
    Mark hole = ball(kTorso, {0.004f, 0.052f, 0.14f}, 0.04f, 0.5f);
    hole.bleeding = 9;
    for (const bool dent_first : {true, false}) {
        MarkList victim;
        Body attacker;
        attacker.view.painted_here(dent, 10);
        victim.add(dent_first ? dent : hole), victim.add(dent_first ? hole : dent);
        CHECK(attacker.view.read(field_of(victim)));
        attacker.work(10.1);
        CHECK_MSG(attacker.painted == 1 && std::fabs(attacker.total() - 0.5f) < 0.1f && attacker.bled == 1, "%d painted, %.2f open", attacker.painted, double(attacker.total()));
        attacker.work(20);
        CHECK_EQ(attacker.wiped, 0);
    }
}

/// SosigLink.BluntHit: a blow of 5 costs a guard 1 mustard, and only from there on flesh flies. By a mere touch nothing does, on nobody's picture of him.
TEST(Flesh_FliesAtBlowsAndNotAtTouches) {
    MarkList his;
    MarkView view;
    CHECK(view.read(field_of(his)));
    const auto flies = [&](Mark m) {
        his.add(m);
        CHECK(view.read(field_of(his)));
        const MarkView::Work w = view.next(0);
        REQUIRE(w.what == MarkView::Work::Paint && w.fresh);
        return flying_from(*w.mark);  // as it comes over the wire
    };
    const auto blow = [&](float strength) {
        Mark m = ball(kTorso, {0, 0.05f, 0.14f}, 0.1f, 0);
        m.deform = strength / 30;
        return flies(m);
    };
    for (const float touch : {0.3f, 1.0f, 2.0f, 3.0f, 4.0f, 4.7f}) CHECK_MSG(!blow(touch), "%.1f", double(touch));
    for (const float strong : {5.1f, 7.0f, 15.0f, 30.0f}) CHECK_MSG(blow(strong) == 0.0f, "%.1f", double(strong));
    // What opens him does it as before: by its size.
    for (const float amount : {1.0f, 5.0f, 50.0f, 100.0f}) {
        const auto strong = flies(wound_of(kTorso, {0, 0.05f, 0.14f}, amount));
        CHECK_MSG(strong && std::fabs(*strong - (amount - 1) / 99) < 0.02f, "%.0f", double(amount));
    }
}

TEST(View_ABlowThatDidNotCountGoes) {
    MarkList victim;
    Body body;
    victim.add(ball(kHead, {0, 0, 0.15f}, 0.05f, 1));
    CHECK(body.view.read(field_of(victim)));
    body.work(0);
    body.paint[kTorso] += 3;
    body.view.painted_here(ball(kTorso, {0, 0, 0.15f}, 0.05f, 3), 1);
    body.work(3.5);
    CHECK_EQ(body.wiped, 0);  // the answer may still come
    body.work(4.5);
    CHECK_EQ(body.wiped, 1);
    CHECK_EQ(body.paint[kTorso], 0.0f);
    CHECK_MSG(std::fabs(body.paint[kHead] - 1) < 0.1f, "%.2f", body.paint[kHead]);
    CHECK_EQ(body.splashed, 1);  // painted again, but it did not happen again
    // The answer comes after all.
    victim.add(ball(kTorso, {0, 0, 0.15f}, 0.05f, 3));
    CHECK(body.view.read(field_of(victim)));
    body.work(5);
    CHECK_MSG(std::fabs(body.paint[kTorso] - 3) < 0.15f, "%.2f", body.paint[kTorso]);
}

TEST(View_HealingCleansTheBody) {
    MarkList list;
    Body body;
    Random random{5};
    for (int i = 0; i < 10; i++) list.add(any_mark(random));
    CHECK(body.view.read(field_of(list)));
    body.work(0);
    body.view.painted_here(any_mark(random), 0.5);  // my knife, at the moment when he heals
    list.clear();
    CHECK(list.changed());
    CHECK(body.view.read(field_of(list)));
    body.work(1);
    CHECK_EQ(body.wiped, 1);
    CHECK_EQ(body.total(), 0.0f);
    list.clear();
    CHECK(!list.changed());  // nothing to say
    // Healed and hit again before the others heard anything: the new wound splashes, the old ones are gone.
    list.add(any_mark(random));
    list.clear();
    list.add(ball(kHead, {0, 0, 0.15f}));
    CHECK(body.view.read(field_of(list)));
    body.work(2);
    CHECK_EQ(int(body.paint.size()), 1);
    CHECK_MSG(std::fabs(body.paint[kHead] - 1) < 0.1f, "%.2f", body.paint[kHead]);
    CHECK_EQ(body.splashed, 11);
    // No field any more: another life of the entity.
    CHECK(body.view.read({}));
    body.work(3);
    CHECK_EQ(body.total(), 0.0f);
}

TEST(View_NewBodyGetsItsOldWounds) {
    MarkList list;
    Body body;
    for (int i = 0; i < 5; i++) list.add(ball(i % 4, {0, 0, 0.15f}));
    CHECK(body.view.read(field_of(list)));
    body.work(0);
    body.paint.clear();  // the body was built again
    body.view.repaint();
    body.work(1);
    CHECK_EQ(body.painted, 10);
    CHECK_EQ(body.splashed, 5);
    CHECK_EQ(body.wiped, 0);
}

TEST(View_RefusesNonsense) {
    MarkList list;
    Random random{6};
    for (int i = 0; i < 12; i++) list.add(any_mark(random));
    const Buffer good = field_of(list);
    Body body{good};
    body.work(0);
    for (size_t cut = 1; cut < good.size(); cut++) CHECK(!body.view.read(Bytes{good.data(), cut}));
    for (int i = 0; i < 20000; i++) {
        Buffer bad = good;
        if (i % 2) bad.resize(size_t(random.below(40)));
        for (int k = random.below(4); k >= 0 && !bad.empty(); k--) bad[size_t(random.below(int(bad.size())))] = u8(random.next());
        MarkView view;
        view.read({});
        view.read(bad);
        for (int k = 0; k < 300 && view.next(0).what != MarkView::Work::Nothing; k++) {}
        CHECK(view.size() <= size_t(MarkList::kEnemies));
    }
    body.work(1);
    CHECK_EQ(body.painted, 12);
    CHECK_EQ(body.wiped, 0);
}

// Three attackers, the victim and a late joiner with any order of blows, healing and messages. Whenever it is
// quiet every body looks the same.
TEST(View_EverybodyEndsWithTheSamePaint) {
    for (u64 seed = 1; seed <= 60; seed++) {
        Random random{seed};
        MarkList victim;
        std::vector<std::unique_ptr<Body>> bodies;
        for (int i = 0; i < 3; i++) bodies.push_back(std::make_unique<Body>());
        struct Blow {
            double at;
            Mark mark;
            bool counts;
        };
        std::vector<Blow> to_victim;
        std::vector<std::vector<std::pair<double, Buffer>>> to_body(3);
        double now = 0;
        const auto settle = [&](double until, bool quiet) {
            for (; now < until; now += 0.05) {
                if (!quiet && random.chance(0.2)) {
                    const int who = random.below(3);
                    Mark m = any_mark(random);
                    m.line = false;
                    bodies[size_t(who)]->paint[m.link] += m.damage;
                    bodies[size_t(who)]->view.painted_here(m, now);
                    to_victim.push_back({now + random.between(0.02, 0.4), m, random.chance(0.8)});
                }
                if (!quiet && random.chance(0.01)) victim.clear();
                for (size_t i = 0; i < to_victim.size();)
                    if (to_victim[i].at <= now) {
                        if (to_victim[i].counts) victim.add(to_victim[i].mark);
                        to_victim.erase(to_victim.begin() + std::ptrdiff_t(i));
                    } else i++;
                if (victim.changed()) {
                    const Buffer field = field_of(victim);
                    for (auto& queue : to_body) queue.push_back({std::max(queue.empty() ? 0 : queue.back().first, now + random.between(0.02, 0.4)), field});
                }
                for (size_t i = 0; i < bodies.size(); i++) {
                    while (!to_body[i].empty() && to_body[i].front().first <= now) {
                        CHECK(bodies[i]->view.read(to_body[i].front().second));
                        to_body[i].erase(to_body[i].begin());
                    }
                    bodies[i]->work(now);
                }
            }
        };
        for (int round = 0; round < 3; round++) {
            settle(now + 6, false);
            settle(now + 5, true);
            Body late{field_of(victim)};
            late.work(now);
            for (size_t i = 0; i < bodies.size(); i++)
                for (int link = 0; link < 4; link++)
                    CHECK_MSG(std::fabs(bodies[i]->paint[link] - bodies[0]->paint[link]) < 0.3f, "seed %d, round %d, body %d, link %d: %.2f and %.2f",
                              int(seed), round, int(i), link, bodies[i]->paint[link], bodies[0]->paint[link]);
        }
    }
}

// ---- bleeding

TEST(Bleeding_IsTheLawOfTheGame) {
    const float dt = 1.0f / 72;
    Bleeding b;
    CHECK(!b.runs() && b.emission() == 0);
    b.add(10);
    b.advance(dt);
    CHECK(std::fabs(b.rate() - (10 - dt * (0.5f * 10 + 0.2f))) < 1e-5f);
    const float k = 0.25f + 0.75f * b.rate() / 20;
    CHECK(std::fabs(b.emission() - 12 * k) < 1e-4f && std::fabs(b.speed() - 2 * k) < 1e-4f);
    float seconds = 0;
    while (b.runs() && seconds < 60) b.advance(dt), seconds += dt;
    CHECK_IN_RANGE(seconds, 3, 20);
    CHECK(b.emission() == 0 && b.speed() == 0);
    b.add(3);  // what is left of the old one does not count twice
    CHECK_IN_RANGE(b.rate(), 3, 3.1f);
    b.add(std::nanf(""));
    b.add(-5);
    b.advance(-1);
    CHECK_IN_RANGE(b.rate(), 3, 3.1f);
    b.add(100);
    CHECK_EQ(b.emission(), 12.0f);
    CHECK_EQ(b.speed(), 2.0f);
    b.stop();
    CHECK(!b.runs());
}

TEST(Bleeding_OldWoundsStopSooner) {
    const float dt = 1.0f / 72;
    Bleeding b;
    b.add(40);
    for (int i = 0; i < 72 * 6; i++) b.advance(dt);
    const float before = b.rate();
    CHECK(before > 0.5f);
    b.advance(dt);
    CHECK_MSG(std::fabs(before - b.rate() - dt * (0.5f * before + 0.3f)) < 1e-5f, "%.6f", before - b.rate());
}

}  // namespace coop::puppet
