// What the feature asks of the game (port.hpp), put together from the parts in this folder.
#pragma once

#include <array>

#include "game/bodies/glue/barrier.hpp"
#include "game/bodies/glue/hit_boxes.hpp"
#include "game/bodies/glue/images.hpp"
#include "game/bodies/glue/name_tag.hpp"
#include "game/bodies/glue/safe.hpp"
#include "game/bodies/glue/workshop.hpp"
#include "game/bodies/port.hpp"
#include "il2/guard.hpp"
#include "mod/module.hpp"

namespace coop::bodies::glue {

class GameStage final : public Stage {
public:
    /// `feature`: whose work it is.
    explicit GameStage(Feature& feature) : feature_(feature) {}

    void frame(double now) { now_ = now, may_build_ = true; }
    /// After everybody has been taken out of the scene.
    void scene_leaving();
    /// Is this a part of a player? Only while there is a session.
    bool identify(::game::Collider*, mod::Identity&) const;
    /// What bullets meet of my own player stands there.
    bool my_shapes_stand() const { return my_shapes_.made && my_shapes_.made->stand(); }
    /// kHitLinks …; -1: it is none of mine.
    int part_of_me(const ::game::Collider* c) const { return my_shapes_.made ? my_shapes_.made->part_of(c) : -1; }

    /// The body of which my image in the mirror is the reflection. False: it is not seen.
    bool my_reflected(int link, Pose& out) { return images_.reflected(link, out); }
    /// After the game's scripts: my hands in the mirror go where mine are now.
    void late(const local::Player&);

    // ---- Stage
    std::unique_ptr<Figure> figure(Figure::As, rep::PeerId, rep::EntityId) override;
    u32 work(const char* what, float urgency, std::function<bool()> step) override;
    void hurry(u32 job, float urgency) override;
    void cancel(u32 job) override;
    bool working(u32 job) override;
    void shapes(rep::PeerId, rep::EntityId, const HitShapes*) override;
    void boxes(rep::PeerId, const GameBoxes*) override;
    void block(rep::PeerId, const Blocker&) override;
    void tag(rep::PeerId, const Tag*) override;
    void forget(rep::PeerId) override;
    void step(Vec3 at, float intensity, float pitch) override;
    void cry(rep::EntityId me, Vec3 head, bool dying) override;
    bool hides(rep::PeerId) override;
    std::optional<scene::Birth> birth(rep::PeerId) override;
    const Mirror* mirror() override;
    bool ground_below(Vec3 feet) override;
    void my_shapes(rep::EntityId, const HitShapes*) override;
    Held in_hand(int hand) override;
    std::span<Likeness* const> my_images() override { return images_.of_me(); }
    void say(const char* title, const char* text) override;
    void failed(const char* what) override;
    bool shown_at(rep::EntityId item, rep::PeerId owner, Pose& out) override;

private:
    /// Something that belongs to a player besides his figure. It fails and is tried again by itself: without a tag he is
    /// still there.
    template <class T>
    struct Extra {
        std::unique_ptr<T> made;
        Pause pause;
    };
    struct Beside {
        rep::EntityId entity = rep::kNoEntity;
        Extra<HitBoxes> shapes;
        Extra<BeamBoxes> boxes;
        Extra<Barrier> barrier;
        Extra<NameTag> tag;
    };
    template <class T, class Make, class Use>
    void keep(Extra<T>&, const char* what, bool needed, Make&& make, Use&& use);

    Feature& feature_;
    /// Where everything is booked that goes wrong with one player or one part of him. It never switches the feature off.
    Feature parts_{.name = "bodies", .trip_seconds = -1};
    Workshop workshop_;
    Images images_;
    std::array<Beside, rep::kMaxPeers> beside_;
    Extra<HitBoxes> my_shapes_;
    rep::EntityId me_ = rep::kNoEntity;
    double now_ = 0;
    bool may_build_ = true;  // one such thing per frame
};

}  // namespace coop::bodies::glue
