// One alarm for all.
#include "party.hpp"

using namespace world_test;

namespace {
bool everywhere(Played& l, bool active) {
    bool all = true;
    l.each([&](Machine& m) { all &= m.level.siren.active == active; });
    return all;
}
}  // namespace

TEST(World_GuestTripsTheAlarm_ItRunsForAll) {
    Played l;
    l.at(1).level.trip_alarm(true, {1, 2, 3});
    CHECK(!l.at(1).level.siren.active);
    CHECK(l.until([&] { return everywhere(l, true); }, 1));
    CHECK_EQ(l.host().level.reinforcements, 1);
    CHECK_EQ(l.at(1).level.reinforcements + l.at(2).level.reinforcements, 0);
    CHECK(l.at(2).level.siren.has_position);
    CHECK(l.at(2).level.siren.position == Vec3(1, 2, 3));
    // It ends when the host's clock says so, and for everybody.
    l.run(19);
    CHECK(everywhere(l, true));
    CHECK(l.until([&] { return everywhere(l, false); }, 2));
    CHECK_EQ(l.at(1).level.alarm_shown, 1);
    CHECK_EQ(l.at(2).level.alarm_shown, 1);
    l.still_as_the_host("after the alarm");
}

TEST(World_StandingInABeam_AsksOnceInASecond) {
    Played l(1);
    int events = 0;
    l.at(1).on_late = [&] { l.at(1).level.trip_alarm(true, {}); };
    l.run(6);
    events = int(l.host().level.siren.count);
    CHECK_IN_RANGE(events, 1, 2);  // the game's own rule: at most one in five seconds
    CHECK(l.at(1).registry->stats().ordered_bytes < 1500);
    l.at(1).on_late = nullptr;
    // A new alert while one is running moves it and starts the time again.
    CHECK(everywhere(l, true));
    CHECK(l.at(1).level.siren.left > 15);
}

TEST(World_HostTripsTheAlarm) {
    Played l;
    l.host().level.trip_alarm(false, {});
    CHECK(l.until([&] { return everywhere(l, true); }, 1));
    CHECK(!l.at(1).level.siren.has_position);
    CHECK_EQ(l.host().level.alarm_shown, 0);
}

TEST(World_JoinWhileTheAlarmRuns) {
    Played l(1);
    l.host().level.trip_alarm(true, {4, 5, 6});
    l.run(12);
    l.join(2);
    REQUIRE(l.everybody_plays());
    l.run(0.2);
    CHECK(everywhere(l, true));
    CHECK_EQ(l.at(2).level.alarm_shown, 1);
    CHECK(l.until([&] { return !l.host().level.siren.active; }, 12));
    l.run(0.3);
    CHECK(everywhere(l, false));
}

/// As alone: whoever has tripped it, the level has had one. Also for who comes when it is long over, and for who was away.
TEST(World_AnAlarmIsOfTheLevel) {
    Played l;
    l.run(1);
    l.each([&](Machine& m) { CHECK(!m.level.had_alarm); });
    l.at(1).level.score_comes_at = 1e9;
    l.at(1).level.trip_alarm(true, {1, 2, 3});
    REQUIRE(l.until([&] { return everywhere(l, true); }, 1));
    CHECK(l.host().level.had_alarm && !l.at(1).level.had_alarm && l.at(2).level.had_alarm);
    l.at(1).level.score_comes_at = 0;
    l.run(0.2);
    CHECK(l.at(1).level.had_alarm);
    CHECK(l.until([&] { return everywhere(l, false); }, 25));
    l.run(5);
    l.join(3);
    REQUIRE(l.everybody_plays());
    l.run(0.2);
    CHECK(l.at(3).level.had_alarm && l.at(3).level.alarm_shown == 0);
    l.each([&](Machine& m) { CHECK_EQ(m.level.alarms_noted, 1); });
    // It is one more deed of the one who has tripped it, and of nobody else.
    CHECK_EQ(l.at(1).level.blamed, 1);
    CHECK_EQ(l.host().level.blamed + l.at(2).level.blamed + l.at(3).level.blamed, 0);
    l.still_as_the_host("after the alarm");
}

TEST(World_AlarmInSlowMotion_LastsLongerEverywhere) {
    Played l;
    l.host().level.speed = l.at(1).level.speed = l.at(2).level.speed = 0.25;
    l.host().level.trip_alarm(true, {});
    l.run(60);
    CHECK(everywhere(l, true));
    CHECK(l.until([&] { return everywhere(l, false); }, 25));
    CHECK_EQ(l.at(1).level.alarm_shown, 1);
}

TEST(World_AlarmOfAHostWhoIsAway_EndsSomeTime) {
    Played l(1);
    l.host().level.trip_alarm(true, {});
    l.run(1);
    REQUIRE(everywhere(l, true));
    l.net.outage(1, 60);
    l.run(35);
    CHECK(!l.at(1).level.siren.active);
    l.run(30);
    l.still_as_the_host("after the silence");
}

TEST(World_SessionEndsDuringTheAlarm_TheGameEndsIt) {
    Played l(1);
    l.host().level.trip_alarm(true, {});
    l.run(5);
    Machine& guest = l.at(1);
    REQUIRE(guest.level.siren.active);
    guest.world.session_ended();
    CHECK_IN_RANGE(guest.level.siren.left, 14.0f, 16.5f);
    // And from now on his own game may start one.
    guest.level.siren.last = -100;
    const u32 before = guest.level.siren.count;
    guest.level.trip_alarm(false, {});
    CHECK_EQ(guest.level.siren.count, before + 1);
}

TEST(World_ScansCountForEverybodyElse) {
    Played l;
    l.at(1).world.scanned("extref://footlong.base/Scan_OldMeat");
    l.run(0.3);
    CHECK(l.at(1).level.scans.empty());
    CHECK_EQ(l.host().level.scans.size(), size_t(1));
    CHECK_EQ(l.at(2).level.scans.size(), size_t(1));
    CHECK(l.at(2).level.scans[0] == "extref://footlong.base/Scan_OldMeat");
}
