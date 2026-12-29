// The real enemies and drones of the host, behind the ports of host.hpp.
#pragma once

#include "il2/il2.hpp"  // before our own headers: it does not get along with the namespace coop::game

#include <array>
#include <vector>

#include "game/enemies/eyes.hpp"
#include "game/enemies/host.hpp"
#include "gen/Unity.Entities/Entity.layout.hpp"

namespace game {
struct GameObject;
struct NaniteCube;
struct PulseMine;
struct SimpleFlyingRobit;
struct Sosig;
struct SosigBody;
struct SosigHands_Hand;
struct SosigHoldable;
struct SosigLink;
struct SosigWearable;
struct Throwable;
struct Transform;
struct Weenie;
struct WeenieModuleBuffing;
struct WeenieModuleSec;
}  // namespace game

namespace coop::enemies::glue {

/// As the core knows them: enemies by their Sosig, drones and items by their GameObject.
template <class T>
T* as(Thing t) {
    return static_cast<T*>(const_cast<void*>(t));
}

class Real final : public RealEnemy {
public:
    /// `seed`: his growths came out of it; 0 when nobody has noted it. As long as this lives his eyes have no hole (eyes.hpp).
    Real(::game::Sosig*, i32 seed);
    ~Real() override;

    /// Null when he is gone.
    ::game::Sosig* sosig() const;
    /// Null when it has burst.
    ::game::SosigLink* link(int) const;

    bool exists() override;
    Who who() override;
    EnemyInfo info() override;
    bool comes_back() override { return comes_back_; }
    void read(Reading&) override;
    void pose(puppet::Links&) override;
    void belongings(std::vector<Belonging>&) override;
    Thing piece(int) override;
    Thing take_off(int piece, rep::PeerId who) override;
    bool hand_over(Thing item, rep::PeerId who) override;
    void break_growth(int point) override;
    bool gripped(int link, bool strong) override;
    void pull(int link, const puppet::Hold&, bool strong) override;
    void let_go(int link, float arm) override;
    bool tear(int low, int high, rep::PeerId who) override;

    /// enemies.hpp
    void hangs_on_a_hand(int link, bool is, bool strong);
    /// Of a person: seed_of_person().
    i32 seed() const { return seed_; }
    /// Somebody has struck or gripped him, and that has brought him to where he is: a guest, or not. Until he stands by himself again.
    void handled(bool by_a_guest) { by_a_guest_ = by_a_guest; }
    bool by_a_guest() const { return by_a_guest_; }
    /// What would have been taken from him, and is not, because a guest has done it. True: all that a guest has done to him since the last time would have been his death by now.
    struct Spared {
        int link = 0;
        float mustard = 0, integrity = 0, severed = 0;
    };
    bool bears(const Spared&);
    /// He falls down where his place is. False: he has none, or is dead.
    bool goes_home();
    /// He opens this hand, if that is what he has in it.
    void drop(int hand, Thing item);

private:
    bool in_the_hosts_hand() const;
    void note_held(int link, bool, bool strong = false);
    void weigh(::game::Throwable*, float times);
    ::game::SosigHands_Hand* hand(int);
    ::game::GameObject* held(int hand);

    i32 seed_;
    bool comes_back_ = false, by_a_guest_ = false;
    float mustard_ = 0;  // spared
    std::array<Spared, puppet::kLinks> spared_{};
    il2::Handle<::game::Sosig> sosig_;
    il2::Handle<::game::SosigBody> body_;
    struct Link {
        il2::Handle<::game::SosigLink> link;
        il2::Handle<::game::Transform> transform;
    };
    std::array<Link, puppet::kLinks> links_;
    std::vector<il2::Handle<::game::SosigWearable>> clothes_;
    std::vector<il2::Handle<::game::NaniteCube>> growths_;  // by point
    struct Held {
        il2::Handle<::game::SosigHoldable> what;
        il2::Handle<::game::GameObject> object;
        il2::Handle<::game::GameObject> before;  // the core still names it once, when he has it no more
    };
    std::array<Held, 2> held_;
    std::vector<std::pair<il2::Handle<::game::Throwable>, float>> weighed_;  // with what each of them weighs in a hand otherwise
    ::game::Entity eyes_{};  // null: he has none, or they are left alone
    Fall his_own_;           // to be given back to them
};

/// The object that carries the shapes of a drone. A hauler lets go of its body in its first frame and pulls it along.
::game::GameObject* body_of_drone(::game::GameObject* root);
/// By what makes it fly. False: it is none.
bool kind_of_drone(::game::GameObject* root, DroneKind&);

class RealBot final : public RealDrone {
public:
    /// `host`: knows the enemies whom it helps.
    RealBot(::game::GameObject* root, u16 item, DroneKind kind, const Host& host);

    ::game::GameObject* body() const { return body_.live(); }

    bool exists() override;
    DroneInfo info() override { return {item_, kind_}; }
    void read(DroneLife&) override;
    Pose pose() override;

private:
    u16 item_;
    DroneKind kind_;
    const Host& host_;
    il2::Handle<::game::GameObject> root_, body_;
    il2::Handle<::game::Transform> transform_;
    il2::Handle<::game::Weenie> weenie_;
    il2::Handle<::game::WeenieModuleBuffing> helper_;
    il2::Handle<::game::WeenieModuleSec> warden_;
    il2::Handle<::game::SimpleFlyingRobit> hauler_;
    il2::Handle<::game::PulseMine> mine_;
};

}  // namespace coop::enemies::glue
