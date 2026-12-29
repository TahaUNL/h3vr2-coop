// The picture of a person: the one whom this machine's own game has made. Nothing can hurt him here, and what the host's has suffered is done to him step by step.
// While that one lies or staggers he is where that one is; otherwise his own game moves him, and he walks home by himself.
#pragma once

#include "il2/il2.hpp"

#include <vector>

#include "game/enemies/glue/own_people.hpp"
#include "game/enemies/glue/shown_body.hpp"
#include "game/sound/sound.hpp"

namespace game {
struct InteractionHand;
struct SosigWearable;
}  // namespace game

namespace coop::enemies::glue {

class ShownPerson : public ShownBody {
public:
    /// `he`: OwnPeople::stands_there() of `one`, and nobody's picture yet.
    ShownPerson(OwnPeople&, std::shared_ptr<OwnPeople::One> one, ::game::Sosig* he, rep::EntityId, const EnemyInfo&);
    ~ShownPerson() override;
    /// False: there are no pictures of bodies, because that feature is switched off.
    bool has_him() const { return puppet_ != nullptr; }

    bool complete() override;
    bool taken_away() override { return ended_; }
    bool lost() override;
    void show() override;
    void pose(const puppet::Links&, bool jumped) override;
    void take_off(int piece) override;
    Shows shows() override;
    void lose_growth(int, bool) override {}
    void wipe() override;
    void paint(const puppet::Mark&, bool fresh) override;
    void bleed(const Wound&) override;
    void burst(int link, float force, bool loud) override;
    void cut(int link, bool loud) override;
    void body(Body, bool loud) override;
    void mood(Mood) override;
    void own_feet() override;
    void stands() override;
    bool link(int, Pose&) override;
    bool renew() override;

    int held_by(items::Hand) const override;
    void open_hand(items::Hand) override;
    void step(float dt) override;
    void give_up() override { broken_ = true; }

    /// He is a picture no more. `over`: afterwards().
    void ends(bool over);

private:
    /// Something is done to him. False: nothing is left of him.
    bool touch();
    void note();
    void place();
    void open_hands();
    ::game::SosigWearable* worn(size_t piece) const;

    OwnPeople& people_;
    std::shared_ptr<OwnPeople::One> one_;
    il2::Handle<::game::Sosig> he_;
    std::vector<il2::Handle<::game::SosigWearable>> clothes_;  // as the host names them; null: he does not have it
    std::vector<il2::Handle<::game::SosigWearable>> besides_;  // what the host's had lost before anybody was told of him

    bool ended_ = false;   // he is not lent any more
    bool gone_ = false;    // nothing is left of him, as at the host's
    bool broken_ = false, lost_ = false;
    bool touched_ = false;
    Body told_ = Body::InControl;
    Mood mood_ = Mood::None;
    puppet::Links from_{}, to_{};  // from where he was taken over to where he is to be
    double taken_at_ = 0;
    bool on_the_way_ = false, placed_ = false;
    u64 flinched_in_ = 0;  // frame
    sound::Steps steps_;
};

}  // namespace coop::enemies::glue
