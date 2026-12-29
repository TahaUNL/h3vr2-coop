// The figure itself: a copy of the sosig that the game spawns enemies from, without a will (docs/BODIES.md, 1).
//
// Its scripts are switched off before the first of them can run, and none is ever started: no Sosig.Start, so the game
// neither counts it nor thinks for it. What draws it is left on: the skinner, the round shadow, the culling by rooms.
// Its links stand at the top of the scene like those of every sosig, and the game's hit code finds in them all it wants.
#pragma once

#include "il2/runtime.hpp"

#include <array>
#include <vector>

#include "game/puppet/moved.hpp"
#include "game/puppet/puppet.hpp"

namespace game {
struct CapsuleCollider;
struct Renderer;
struct Rigidbody;
struct Sosig;
struct SosigDamageRenderer;
struct SosigNaniteGrowths;
struct SosigSkinner;
struct SosigWearable;
}  // namespace game

namespace coop::puppet::glue {

/// He is about to be destroyed: the blades in this link come out, and no wound opens. By itself the game ends such a cut only later, by telling the
/// link, which is gone by then; and the weapon would go on counting it, and be as slow in every hand as one that is stuck.
void let_go_of_blades(::game::SosigLink* link);
/// The same out of something that he wears.
void let_go_of_blades(::game::SosigWearable*);

class Clone {
public:
    explicit Clone(const Spec& spec) : spec_(spec) {}
    ~Clone() { remove(); }
    Clone(const Clone&) = delete;
    Clone& operator=(const Clone&) = delete;

    /// One piece of the building. True: it is all there. It is hidden then, and nothing can touch it. Throws when it
    /// cannot be built.
    bool step();
    bool built() const { return next_ == Step::Done; }
    /// The game has destroyed it, or remove() has.
    bool gone() const;
    /// Out of the scene. Does not throw.
    void remove() noexcept;

    /// Something of it: what is drawn of this, and what can be touched, is so exactly when it is shown.
    void add(::game::GameObject* object);
    /// Some of that is gone.
    void refresh();

    void show(bool);
    bool shown() const { return shown_; }
    void let_touch(bool);
    /// How much of wounds and blood the player wants to see. The last piece of the building, and again when he changes
    /// his mind.
    void effects();
    /// World. `late`: the skin of this frame is made already, and has to be made again.
    void place(const Links&, bool late);
    Links links() const;
    /// How this link moved from the last place to this one.
    Motion motion_of(int link) const { return moved_.motions()[size_t(link)]; }

    void set_state(State);
    /// From now on the physics moves it.
    void fall(const Motions&, const Joints& open);
    bool fallen() const { return fallen_; }
    void let_hands_grip(bool);
    int link_in_hand(::game::InteractionHand*, Hold&);
    /// Once per frame.
    void tick();

    void burst(int link, float force, bool silent);
    void cut(int link, bool silent);
    bool has_burst(int link) const { return part_[size_t(link)].burst; }
    bool is_cut(int link) const { return part_[size_t(link)].cut; }

    // Null: not there yet, or not any more.
    ::game::GameObject* root() const;
    ::game::SosigBody* body() const;
    ::game::SosigDamageRenderer* paint() const;
    ::game::SosigLink* link(int) const;
    ::game::Transform* transform(int link) const;
    ::game::SosigNaniteGrowths* growths() const;
    const Spec& spec() const { return spec_; }
    /// Of everything that belongs to it.
    int layer() const;

private:
    enum class Step : u8 { Copy, Quiet, Wake, Furnish, Effects, Done };
    struct Part {
        il2::Handle<::game::SosigLink> link;
        il2::Handle<::game::Transform> transform;
        il2::Handle<::game::GameObject> object;
        il2::Handle<::game::Rigidbody> body;
        bool burst = false, cut = false;
        u8 behind = 0;  // frames for which the physics has not taken it where it should be
    };

    /// False: its prefab is still on the way.
    bool copy();
    void quiet();
    void wake_up();
    void furnish();

    /// Nobody can touch it.
    bool picture() const { return spec_.role == Role::Picture; }
    void touchable(bool);
    static void pass_players(::game::Collider*);
    /// This link and the one below it still belong together.
    bool holds(int link) const;
    /// The joint between this link and the one below it is no more.
    void open_joint(int link);
    /// The joint at rest in the pose of this moment, and as loose as that of a dead sosig. `open`: so far it is open for good.
    void loosen_joint(int link, float open);
    void meshes();
    void splash_joint(int link, const Vec3& at);
    void splash_link(int link, float force);

    Spec spec_;
    Step next_ = Step::Copy;
    bool shown_ = false, fallen_ = false, lets_touch_ = true;
    bool torn_ = false;
    State state_ = State::InControl;

    il2::Handle<::game::SosigProfile> profile_;
    il2::Handle<::game::GameObject> root_;
    il2::Handle<::game::Transform> root_transform_;
    il2::Handle<::game::Sosig> sosig_;
    il2::Handle<::game::SosigBody> body_;
    il2::Handle<::game::SosigDamageRenderer> paint_;
    std::array<Part, kLinks> part_;

    std::vector<il2::Handle<::game::Renderer>> drawn_;
    std::vector<il2::Handle<::game::Collider>> solid_;
    std::vector<il2::Handle<::game::SosigSkinner>> skins_;

    Moved moved_;
};

}  // namespace coop::puppet::glue
