// Everybody else on this machine: from what the registry says about them to what stands in the scene. Looks at
// every player once per frame and does the smallest step from what is there to what should be there; so it does
// not matter in which order things were heard.
#pragma once

#include <array>
#include <memory>
#include <vector>

#include "game/bodies/life.hpp"
#include "game/bodies/places.hpp"
#include "game/bodies/playback.hpp"
#include "game/puppet/bleeding.hpp"
#include "game/sound/sound.hpp"
#include "rep/replicator.hpp"

namespace coop::bodies {

/// A body that nobody is in any more. It falls, lies there and bursts, on each machine for itself.
class Corpse {
public:
    /// `figure` shows the body as it died, with all its wounds, its joints as puppet::joined() leaves them.
    Corpse(std::unique_ptr<Figure> figure, const LifeState&, const puppet::Motions&, float tall, double now, u64 seed);
    /// Once per frame, before the game's scripts. False: there is nothing left of it.
    bool update(double now);
    /// Once per frame, after them: my player shoots it to pieces.
    void struck();
    /// It goes now and not when its time has come.
    void end(double now) { clock_.end(now); }

private:
    void burst(int link, float force);

    std::unique_ptr<Figure> figure_;
    CorpseClock clock_;
    Limbs limbs_;
    u8 there_ = 0b1111, cut_ = 0;
};

class Cast {
public:
    explicit Cast(Stage& stage) : stage_(stage) {}

    // ---- from the registry. Entities of kind kPlayer that are not mine. Nothing in the scene changes before the next
    // update(), but others() does at once
    void spawned(const rep::Entity&);
    void despawned(const rep::Entity&);
    void state_changed(const rep::Entity&, rep::FieldId);
    void streamed(const rep::Entity&, rep::FieldId);
    /// Everything can be different: compares with the registry.
    void resynced(rep::Replicator&, rep::PeerId self);
    /// The world or the session is over: nobody is here. Corpses stay as long as the scene.
    void nobody();

    // ---- the scene
    void scene_ready() { scene_ = true; }
    void scene_leaving();

    /// Once per frame, before the game's scripts. `me`: as of the last frame.
    void update(double now, float dt, rep::Replicator*, const local::Player& me);
    /// Once per frame, after them.
    void late(double now);

    /// Also one of my own that I leave behind.
    void add_corpse(Corpse corpse, double now);
    void painted_here(rep::PeerId, const puppet::Mark&, double now);

    std::span<const RemotePlayer> others() const { return {listed_.data(), listed_count_}; }
    const RemotePlayer* find(rep::PeerId) const;
    bool part_pose(rep::PeerId, int part, Pose& out) const;
    InTube in_tube(rep::PeerId, int hand, Vec3& moved) const;
    local::ItemIndex worn(rep::PeerId, int slot) const;
    size_t corpses() const { return corpses_.size(); }

    /// A figure and the wounds that it is to show.
    struct Body {
        explicit Body(Stage& stage) : place(stage) {}
        FigurePlace place;
        puppet::MarkView marks;
        puppet::Bleeding bleeding;
    };
    /// What of the wounds is not on its skin yet, when there is a figure. `all`: and not only as much as is good for one frame.
    static void paint(Body&, double now, bool all, Figure::As as);
    /// The same for any skin. True: nothing is left to do.
    static bool paint(Skin&, puppet::MarkView&, puppet::Bleeding&, double now, bool all, Figure::As as);

private:
    struct Other {
        Other(Stage& stage, rep::PeerId peer, rep::EntityId entity) : peer(peer), entity(entity), body(stage), image(stage) {}

        rep::PeerId peer;
        rep::EntityId entity;
        LifeState life;
        float health = 1;
        Outfit outfit = local::Player::no_clothes();
        Condition condition;
        float tall = puppet::kStandingEyes;  // as he says; as he is shown: `growing`
        bool silent = false;

        Playback playback;
        Picture picture;
        bool pictured = false;      // `picture` is he in this life
        bool comes = false;         // a tube is letting him out
        float opening = 0;          // the height of that tube's
        double lands_at = 0;        // after that he is on his feet
        float limp[local::kHands]{};  // 1: this hand hangs, wherever it says that it is; 0: it is there
        Vec3 moved[local::kHands];    // how far from where they are his wrists are seen
        bool seen = false;          // there was a picture of him at all
        puppet::Growing growing;
        puppet::Links links{};      // as drawn
        puppet::Swing swing;
        sound::PlayerSteps steps;
        HitShapes shapes;
        GameBoxes boxes;

        Body body;
        Body image;                 // in the mirror
        bool shown = false;         // the body is to be seen …
        u8 shown_life = 0;          // … in this life
        bool mirrored = false;
        double alone_until = 0;     // something has gone wrong with him
        int troubles = 0;
    };

    void look(const rep::Entity&, bool first);
    void show(Other&, double now, float dt, rep::Replicator*, const local::Player& me);
    void let_out(Other&, const scene::Birth&);
    static void pull_out(Other&, float lowest);
    static void keep_his_hands(Other&, float dt);
    void draw(Other&, double now, float dt, const local::Player& me);
    void walk(Other&, double now, float dt, const local::Player& me);
    void draw_image(Other&, double now, float dt, const local::Player& me);
    void die(Other&, double now);
    void ends(std::unique_ptr<Other>&);
    void put_away(Other&);
    void put_away_who_ended();
    void list();

    Stage& stage_;
    std::array<std::unique_ptr<Other>, rep::kMaxPeers> others_;
    std::vector<std::unique_ptr<Other>> ended_;  // not in the registry any more, but still in the scene
    std::vector<Corpse> corpses_;
    std::array<RemotePlayer, rep::kMaxPeers> listed_;
    size_t listed_count_ = 0;
    bool scene_ = false;
};

/// What of an outfit is seen on a figure: not the belt. On my own body, which I see from inside its head, only clothes: of a rig the game
/// draws nothing for its wearer but the pockets.
Outfit seen_on(Figure::As, const Outfit&);

}  // namespace coop::bodies
