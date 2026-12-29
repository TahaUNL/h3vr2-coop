// What a guest of the tests sees of an enemy.
#pragma once

#include "game.hpp"

namespace enemies_test {

struct Machine;

/// Client: a picture that checks that everything done to it makes sense.
struct Shown : EnemyPicture {
    Machine* machine = nullptr;
    EntityId id = kNoEntity;
    EnemyInfo info;
    double ready_at = 0;
    bool visible = false;
    bool taken = false;  // by the feature that makes the bodies
    bool dead_loud = false;
    u32 worn = 0;
    u64 growing = 0;
    std::vector<Mark> paint_on;
    puppet::Links links;
    bool posed = false;
    int jumps = 0;
    u8 burst_links = 0, cut_joints = 0;
    int bursts[kLinks] = {}, loud_bursts = 0, bleeds = 0, wipes = 0;
    Body state = Body::InControl;
    Mood symbol = Mood::None;
    Wound wound;
    double wound_at = -1;

    ~Shown() override;
    bool complete() override;
    bool taken_away() override { return taken; }
    void show() override;
    void pose(const puppet::Links&, bool jumped) override;
    void take_off(int piece) override;
    Shows shows() override;
    void lose_growth(int point, bool loud) override;
    void wipe() override;
    void paint(const Mark&, bool fresh) override;
    void bleed(const Wound&) override;
    void burst(int link, float force, bool loud) override;
    void cut(int link, bool loud) override;
    void body(Body, bool loud) override;
    void mood(Mood) override;
};

}  // namespace enemies_test
