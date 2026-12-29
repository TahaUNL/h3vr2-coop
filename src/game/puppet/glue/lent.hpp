// The body of somebody whom this machine's own game has made, and who goes on being the game's: one of the people whom one can talk to. The guards keep him
// from harm like every picture, and otherwise his own game moves him; only while the host's lies or staggers he is put where that one is.
#pragma once

#include "il2/runtime.hpp"

#include <array>

#include "game/puppet/glue/blood.hpp"
#include "game/puppet/moved.hpp"

namespace game {
struct Rigidbody;
struct Sosig;
struct SosigDamageRenderer;
struct SosigWearable;
}  // namespace game

namespace coop::puppet::glue {

class Lent {
public:
    /// His Start has run.
    explicit Lent(::game::Sosig*);

    /// The game has not taken him away.
    bool alive() const;
    /// Whatever of him somebody can meet belongs to this puppet. Again after something has come off him: the game makes his bodies anew then.
    void introduce(u32 number) const;

    // Null: not any more.
    ::game::SosigBody* body() const;
    ::game::GameObject* root() const;
    ::game::SosigDamageRenderer* paint() const;
    ::game::SosigLink* link(int) const;
    ::game::Transform* transform(int link) const;

    bool has_burst(int link) const;
    bool is_cut(int link) const;
    /// Of links that have burst: where they were last.
    Links links() const;
    Motion motion_of(int link) const;

    // ---- who moves him
    bool led() const { return led_; }
    void take_over();
    void place(const Links&);
    /// His own game goes on with him from where he is, as fast as he was shown.
    void let_go();

    /// He falls down, or is dead. That he stands up again is for his own game, but for one who is led: he staggers about, and counts as somebody who stands.
    void set_state(State);
    /// Everything on it goes with it.
    void burst(int link, float force, bool silent);
    void cut(int link, bool silent);
    void undress(::game::SosigWearable*);
    void bleed(int link, Vec3 at, Vec3 direction, float rate);
    /// As far as he moves by himself: the game's own answer to a hit.
    void flinch(float amount, int link) const;

    int link_in_hand(::game::InteractionHand*, Hold&) const;
    /// Once per frame.
    void tick(float dt);

private:
    struct Part {
        il2::Handle<::game::SosigLink> link;
        il2::Handle<::game::Transform> transform;
    };
    /// f(int link, SosigLink&) for every one that is still there.
    template <class F>
    void each(F&& f) const;
    void hold_still(::game::SosigLink&) const;
    void stand_up_here();
    void meshes() const;

    il2::Handle<::game::Sosig> sosig_;
    il2::Handle<::game::SosigBody> body_;
    std::array<Part, kLinks> part_;
    bool led_ = false;
    Moved moved_;

    Blood blood_;
    struct {
        int link = -1;
        Vec3 at, direction{0, 0, 1};
    } wound_;
};

}  // namespace coop::puppet::glue
