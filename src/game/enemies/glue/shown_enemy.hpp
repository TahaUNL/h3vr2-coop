// The picture of an enemy on a client: a puppet, the clothes that can be taken off it, the symbol above its head and its
// steps.
#pragma once

#include "il2/il2.hpp"

#include <memory>
#include <optional>
#include <vector>

#include "game/enemies/glue/shown_body.hpp"
#include "game/sound/sound.hpp"
#include "mod/work.hpp"

namespace coop::enemies::glue {

class ShownEnemy : public ShownBody {
public:
    /// `singles`: the guard around one of them; `feature`: whose work it is to build it.
    ShownEnemy(Feature& feature, Feature& singles, std::unique_ptr<puppet::Puppet>, const EnemyInfo&, u32 worn);
    ~ShownEnemy() override;

    bool complete() override;
    bool taken_away() override { return puppet_->taken_away(); }
    void hurry(float urgency) override { mod::work::set_urgency(job_, urgency); }
    void show() override;
    void pose(const puppet::Links&, bool jumped) override;
    void take_off(int piece) override;
    Shows shows() override { return {.worn = worn_, .growths = puppet_->growths()}; }
    void lose_growth(int point, bool loud) override { puppet_->lose_growth(point, !loud); }
    void wipe() override { puppet_->wipe(); }
    void paint(const puppet::Mark& mark, bool) override { puppet_->paint(mark); }
    void bleed(const Wound& w) override { puppet_->bleed(w.link, w.at, w.direction, w.rate); }
    void burst(int link, float force, bool loud) override { puppet_->explode_link(link, force, !loud); }
    void cut(int link, bool loud) override { puppet_->sever(link, !loud); }
    void body(Body, bool loud) override;
    void mood(Mood now) override { show_symbol(now); }

    void step(float dt) override;
    void give_up() override { broken_ = true, visible_ = false; }
    int held_by(items::Hand) const override;
    void open_hand(items::Hand) override;

private:
    void dress();
    bool build();
    void finish();

    Feature &feature_, &singles_;
    std::vector<u16> clothes_;
    u32 worn_;
    mod::JobId job_ = 0;
    bool ready_ = false, broken_ = false, visible_ = false;

    struct Loose {
        int piece = 0, link = 0;
        items::Handle handle;
    };
    std::vector<Loose> loose_;  // what can be taken off him

    bool on_his_feet_ = true;
    std::optional<Vec3> legs_;
    sound::Steps steps_;
};

}  // namespace coop::enemies::glue
