// My own player, as far as others see him: his life and his wounds, what of it goes into the registry and when,
// my body below my eyes, and the one that I leave behind when I die.
#pragma once

#include <array>
#include <memory>
#include <vector>

#include "game/bodies/cast.hpp"
#include "game/bodies/life.hpp"
#include "game/bodies/sampler.hpp"
#include "game/sound/sound.hpp"
#include "rep/replicator.hpp"

namespace coop::bodies {

class Me {
public:
    Me(Stage& stage, Cast& cast) : stage_(stage), cast_(cast), own_(stage) {}

    // ---- what happens to me
    /// `deaths`: LifeState::deaths.
    void set_life(Life, int deaths = 0);
    void lie_down(int deaths);
    Life life() const { return life_.state().life; }
    /// I have lost health, just now. Wounds::current() says whether the wound is known already.
    void hurt(const Hurt&, double now);
    void add_wounds(std::span<const puppet::Mark>, const char* by = "what a player has painted");
    void strain(int link, float integrity, float severed) { life_.strain(link, integrity, severed); }
    void show_own_body(bool on) { own_wanted_ = on; }

    // ---- around me
    /// A session begins, or it is over (null).
    void session(rep::Replicator* registry);
    /// Another world: my entity of the last one is gone.
    void world_opened() { entity_ = rep::kNoEntity; }
    void scene_leaving();

    /// Once per frame, after the game's scripts and after the items.
    void late(double now, float dt, const local::Player&);

    rep::EntityId entity() const { return entity_; }
    bool here() const { return entity_ != rep::kNoEntity; }
    /// Where the others see it, and where bullets and blows meet it.
    bool part_pose(int part, Pose& out) const;
    /// Where I see it myself, for what sticks in it. That is put there before my turn in the frame: `read` is my player as he was read just
    /// now, `dt` the length of this frame, and the answer is where my links will be.
    bool seen_pose(int part, Pose& out, const local::Player& read, float dt) const;
    /// As the others are told of him, without the swaying.
    const puppet::Links& links() const { return links_; }
    /// As they see him. Valid after late().
    const puppet::Links& drawn() const { return drawn_; }
    /// As I see him myself: the same body, brought under my eyes.
    puppet::Links seen() const;
    /// `mine`: also those that only I see, on the game's own figures of me.
    size_t wounds(bool mine = false) const { return mine ? marks_.size() : marks_.count(puppet::MarkList::For::Everybody); }
    /// The game does not paint on its own figures of me what hurts me: they get what I have in my list. As long as somebody else is there.
    bool paints_my_images() const { return images_are_ours_; }

private:
    /// My body where I died, until it is built and can fall.
    struct Fallen {
        Fallen(Stage& stage, double now) : place(stage), since(now) {}
        FigurePlace place;
        double since;
        puppet::Links links{};
        float tall = puppet::kStandingEyes;
        puppet::Motions motions{};
        LifeState death;
        Outfit outfit;
        puppet::MarkView marks;
        u64 seed = 0;
    };
    /// A state field, and what of it the others know.
    struct Field {
        std::vector<u8> bytes, sent;
        double at = -1e9;
        bool changed() const { return bytes != sent; }
    };
    enum { kLife, kHealth, kOutfit, kMarks, kPowers, kTall, kFields };

    void heal();
    void cry(bool dies);
    void leave_body(const local::Player&);
    void encode(const local::Player&);
    void write(double now, const local::Player&);
    void write_streams(double now, const local::Player&);
    void show_own(double now, float dt, const local::Player&);
    void show_fallen(double now, const local::Player&);
    bool with_others() const;
    void take_images(bool ours);
    void show_images(double now, bool last = false);
    void tell_him_his_height(float dt, const local::Player&);

    Stage& stage_;
    Cast& cast_;
    rep::Replicator* registry_ = nullptr;
    rep::EntityId entity_ = rep::kNoEntity;

    OwnLife life_;
    /// What the fragments of the last grenade have taken: the shapes of my head and of my body meet them one after the other,
    /// and both reach up to the same link.
    struct Grenade {
        Vec3 at;
        double when = -1e9;
        std::array<float, puppet::kLinks> lost{};
    } grenade_;
    Life last_life_ = Life::Waiting;
    u8 lived_ = 0;               // number of the life that everything here belongs to
    double now_ = 0, hurt_at_ = -1e9;
    double lay_at_ = 0;          // when the game had him dead, or nobody dead, for the last time
    double again_at_ = 0;        // the registry did not want my entity
    bool enters_ = false;        // everything has to be written
    puppet::MarkList marks_;
    float health_ = 0;           // in the last frame
    sound::Cries cries_;
    Sampler sampler_;
    Field fields_[kFields];
    std::vector<u8> buffer_;

    bool there_ = false, alive_ = false;
    bool resetting_ = false;      // in the last frame: he was on his way back to where he starts
    u32 rig_ = 0;
    puppet::Stance stance_;
    puppet::Growing growing_;
    float too_high_for_ = 0;     // seconds for which my feet have hung in the air although I stand
    bool told_my_height_ = false;
    puppet::Links links_{};      // as the others see me, but not swinging
    puppet::Links drawn_{};      // and swinging
    puppet::Swing swing_;
    puppet::Motions motions_{};
    Pose wrists_[local::kHands];

    /// My wounds for whoever paints them. `edition`: the one of marks_ that he knows. `mine`: also those that only I see.
    void tell(puppet::MarkView&, u32& edition, bool mine);

    Cast::Body own_;
    u32 own_wounds_ = ~0u;       // the edition of marks_ that it knows
    /// One of the game's own figures of me, by their order in Stage::my_images().
    struct Image {
        puppet::MarkView marks;
        puppet::Bleeding bleeding;
        u32 wounds = ~0u;        // the edition of marks_ that it knows
        bool done = false;       // all of that is on it
        Image() { marks.start_over(); }  // until now the game has painted on it by itself
    };
    std::vector<Image> images_;
    bool images_are_ours_ = false;
    bool own_wanted_ = false;
    std::unique_ptr<Fallen> fallen_;
};

}  // namespace coop::bodies
