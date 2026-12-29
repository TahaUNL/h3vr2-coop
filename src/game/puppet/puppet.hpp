// A figure of the game without a will: it looks like a sosig, can be dressed, wounded and taken apart, and does
// only what its owner says. Remote players, enemies on a client, corpses of players, my own body and the
// figures in the mirror are puppets. The game never thinks for it, never counts it and never lets it die.
//
//     auto body = puppet::Puppet::make({.role = Role::Enemy, .entity = id, .profile = "extref://..."});
//     body->dress(items);
//     work::add(feature, "body of an enemy", urgency, [&] { return body->step(); });
//     every frame:  if (body->complete()) { body->set_links(links); body->show(true); }
#pragma once

#include <functional>
#include <memory>
#include <span>
#include <string>

#include "base/math.hpp"
#include "base/types.hpp"
#include "game/puppet/figure.hpp"
#include "game/puppet/marks.hpp"
#include "rep/types.hpp"

namespace coop::mod {
class Module;
}

namespace game {
struct Collider;
struct Component;
struct GameObject;
struct InteractionHand;
struct Sosig;
struct SosigBody;
struct SosigLink;
struct SosigWearable;
struct Transform;
}  // namespace game

namespace coop::puppet {

/// What can touch it.
enum class Role : u8 {
    Player,   // hands, blades and blows; not bullets and blasts, for these a player has shapes of his own
    Enemy,    // everything
    Corpse,   // everything, and it can be carried: it falls and lies by itself
    Picture,  // nothing: my own body, figures in the mirror
};

/// The layer of the bodies of players. Blades and fists reach a living player, bullets and blasts do not: his hit shapes are made
/// for these (maps/07, 4.6). Nothing of the game is on it.
inline constexpr int kLayerOfPlayers = 4;

/// The pictures of other players are solid and led by hand, so the physics pushes before them what they meet. In the game nobody moves anything by walking
/// over it. So they go through a shape as long as anybody has a reason for that.
enum class Passes : u8 {
    Limp,  // who is dead or knocked down, with what hangs on him (glue/limp)
    Lies,  // a thing in no hand (ITEMS.md)
};
void let_players_pass(::game::Collider*, Passes why, bool);

struct Spec {
    Role role = Role::Enemy;
    /// Whose body it is; whoever reads the hits asks for this. kNoEntity: nobody's.
    rep::EntityId entity = rep::kNoEntity;
    /// Reference id of the SosigProfile that says which prefab, stats and effects it has. Empty: a player.
    std::string profile;
    /// What the profile leaves to chance (random parts, growths of an infected one) comes out of this number, so that he
    /// looks the same on every machine.
    i32 seed = 0;
    /// My own body, seen from inside its head: not drawn by scopes, and nothing that it wears is around my eyes.
    bool own = false;
};

struct Motion {
    Vec3 velocity;  // m/s
    Vec3 spin;      // rad/s
};

/// What the game is told when it asks how he is. Shots at somebody dead are no hits in the statistics; who is down or dead
/// has no round shadow under his feet; the dead cannot be scanned.
enum class State : u8 { InControl, Down, Dead };
using Motions = std::array<Motion, kLinks>;

class Hits;

class Puppet {
public:
    /// Nothing exists yet: step() builds it. Null: there are no puppets, because the feature is switched off.
    static std::unique_ptr<Puppet> make(const Spec&);
    /// Somebody whom this machine's own game has made and goes on with, as the picture of `spec.entity`: one of the people whom one can talk to. There is nothing
    /// to build, to dress or to show, and he outlives it. Nothing can harm him meanwhile, what my player does to him is among the hits, and everything below
    /// works on him, but for what says otherwise. `ended`: this feature has been switched off; from inside of it give_back() has to be called.
    /// Null: there are no puppets.
    static std::unique_ptr<Puppet> lend(const Spec&, ::game::Sosig*, std::function<void()> ended);
    /// Takes everything that belongs to it out of the scene. Also right when the scene has ended before.
    ~Puppet();
    Puppet(const Puppet&) = delete;
    Puppet& operator=(const Puppet&) = delete;

    /// One piece of the work that waits: a step of the building, one piece of clothing. True: nothing waits.
    /// Throws when the game cannot do it; what is there then stays and can be thrown away.
    bool step();
    /// It is built and wears everything that it was told to wear before. Until then it is not seen. Stays true.
    bool complete() const;
    /// The game has destroyed it (end of the scene), or it is taken_away(). Every other call does nothing then.
    bool gone() const;
    /// This feature has taken it out of the scene, because it was switched off or the scene goes. Nothing is wrong with it.
    bool taken_away() const;
    const Spec& spec() const;

    // ---- somebody lent
    bool lent() const;
    /// His own game does nothing with him any more, and set_links() puts him where he is to be; let_go(): it goes on with him, from there.
    void take_over();
    void let_go();
    /// Taken over.
    bool led() const;
    /// My player has struck him since he was lent.
    bool struck() const;
    /// He loses this piece of his clothes, and it is gone.
    void undress(::game::SosigWearable*);
    /// While his own game moves him: he feels a hit. `amount` as for SosigBody.PainShudder.
    void flinch(float amount, int link);
    /// He is let go and belongs to nobody any more: gone() from now on.
    void give_back();

    // ---- look
    void show(bool);
    /// What it wears, by index of the item table, in the order of putting on. Another list later: only the
    /// difference is changed, by step().
    void dress(std::span<const u16> items);
    /// The piece as it hangs on the body; null while it is not there.
    ::game::GameObject* piece(size_t index_in_list);
    void paint(const Mark&);
    void wipe();
    /// Mustard runs from this place (link space), at first that much per second, less and less by itself (Bleeding, the
    /// law of the game). 0: it stops. There is one such place, the newest: this replaces the last one and its rate.
    void bleed(int link, Vec3 at, Vec3 direction, float rate);
    /// The link bursts, with everything on it. `force`: 0 to 1, how it sounds: a tenth of the damage that did it; 0 when
    /// a corpse goes by itself. `silent`: it has been like that for a while. The wound around the stump is not painted:
    /// it is a mark like any other (stump_of()), and has to be painted before, because nothing can be painted on what is
    /// not there.
    void explode_link(int link, float force, bool silent = false);
    /// Cuts the joint between this link (not the lowest) and the one below it.
    void sever(int link, bool silent = false);
    bool exploded(int link) const;
    bool severed(int link) const;
    /// An infected enemy: one bit for each point of his body where something grows, as built from the seed and without
    /// what he has lost since.
    u64 growths() const;
    void lose_growth(int point, bool silent = false);
    /// The point at which this NaniteCube grows; -1: it is none of his.
    int growth_at(const ::game::Component* cube) const;

    /// As often as you like. Somebody lent falls by himself, and gets up by himself after let_go(); InControl is for one who is led on his feet.
    void set_state(State);

    // ---- pose
    /// Once per frame, world. Not while it is limp. `late`: after the game's scripts, which have made the skin of this frame
    /// already; it is made again. A link with a blade in it gets there with the physics step of this frame.
    void set_links(const Links&, bool late = false);
    /// From now on it falls and lies by itself, starting with these motions. It becomes a corpse, and a corpse is
    /// nobody's: its hits are no longer those of `spec().entity`, which is kNoEntity from here on. `open`: of a player who is not as tall as
    /// the figure of the prefab; it stands like that already.
    void limp(const Motions&, const Joints& open = {});
    /// Where the links are now, also those that fell off.
    Links links() const;

    // ---- the game's objects; null when there is none (any more)
    ::game::GameObject* object() const;
    ::game::SosigBody* body() const;
    ::game::SosigLink* link(int) const;
    ::game::Transform* link_transform(int) const;

    /// Whether anything of the game can touch it while it is shown. It can, as long as nobody says otherwise.
    void let_touch(bool);

    // ---- in the hand of my player
    /// His hands find the links, as on a real one, or do not. The picture stays where it is told to be: what the hand does to him is for
    /// whoever shows him.
    void let_hands_grip(bool);
    /// The link that this hand of my player is closed around, and how. -1: none.
    int link_in_hand(::game::InteractionHand*, Hold&);

    /// The puppet that a collider or a component belongs to (a link, what it wears), and its link. Null: none.
    static Puppet* of(::game::Component*, int* link = nullptr);
    /// The one that is the picture of this entity, an enemy or another player, as long as he is no corpse. Null: he has none here.
    static Puppet* with(rep::EntityId);

    struct Impl;

private:
    friend class Hits;
    explicit Puppet(std::unique_ptr<Impl>);
    std::unique_ptr<Impl> impl_;
};

// ---- what my player does to puppets

/// The function of the game in which it happened.
enum class Blow : u8 {
    Bullet,     // SosigLink.TakeHitDamage, straight or through a piece of armour
    Blunt,      // BluntHit: club, fist, thrown thing
    BladeIn,    // StartCut
    BladeCuts,  // UpdateCut, in every physics step while a blade is inside
    BladeOut,   // EndCut
};

/// What the hit code of the game wanted to do to the puppet. None of it has happened, except that the marks are
/// painted. Everything else that the game does to a puppet (explosions and what follows from them) is stopped
/// without a word.
enum class Leaf : u8 {
    DamageIntegrity,  // amount: loss of the link, out of 100
    DepleteMustard,   // amount: loss of the body
    AddBleeding,      // amount: mustard per second more
    PartiallySever,   // amount: share of the joint below the link, 1: cut through
    TookDamage,       // amount: DamageSummary.amount, untouched by armour and difficulty; and the numbers below
    Paint,            // mark
};

struct Hit {
    Blow blow = Blow::Bullet;
    Leaf leaf = Leaf::TookDamage;
    /// The same number: the same call of the function in `blow`, on the same link. A bullet that goes through two links
    /// is two strokes, and so is every step of a cut.
    u32 stroke = 0;
    int link = kTorso;
    float amount = 0;
    // Of the DamageSummary, in the space of the link; zero for PartiallySever and Paint. A blow or a blade always has a
    // direction, of any length: where the game gives none it is the way of the weapon. In a blunt blow the game's own
    // points out of the body. A blade that comes out metres away from him, after a teleport, leaves its wound where it had gone in.
    Vec3 at, normal, direction;
    /// All leaves: how the bullet or the weapon went past the link, m/s, in the space of the link. Into the body.
    Vec3 way;
    // TookDamage only: DamageCalculator.SosigDamage.
    float integrity = 0, stagger = 0, mustard = 0, bleeding = 0, trauma = 0, impact = 0;
    bool penetrated = false, exit_wound = false;
    // Paint only.
    Mark mark;

    /// Blunt and blades, all leaves: the strength of the blow (BluntHitSummary.strength; a blade has none: the speed of
    /// its edge in m/s) and what did it: the MeleeWeapon, HandCollider or other component. Valid in this frame only.
    float strength = 0;
    ::game::Component* weapon = nullptr;
    /// Blades: which one of the weapon, and the link in which it is. It can sever the joint of the next one from there.
    ::game::Component* blade = nullptr;
    int into = -1;
};

/// All that my player has hit since the last `late`, in the order in which it happened (recorder.hpp). To be read in
/// `late`; the next one brings the next. Nobody has to ask who did it.
class Hits {
public:
    static std::span<const Hit> on(const Puppet&);
    /// f(Puppet&, std::span<const Hit>) for every puppet that was hit in this frame.
    template <class F>
    static void each(F&& f) {
        for (Puppet* p = first(); p; p = after(*p)) f(*p, on(*p));
    }

private:
    static Puppet* first();
    static Puppet* after(const Puppet&);
};

/// The guards that keep the game from doing anything to puppets, and what they do by themselves in every frame. Comes
/// before all features that read Hits. When it is switched off there are no puppets.
std::unique_ptr<mod::Module> make_module();

}  // namespace coop::puppet
