// One ghost: decides what is drawn, and has it drawn in small steps. It knows the prefab, the first picture, the fields
// of the owner and what the canvas shows already, and does only what is missing.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "game/ghost/cases.hpp"
#include "game/ghost/prefab_store.hpp"
#include "game/ghost/reader.hpp"
#include "game/ghost/state.hpp"

namespace coop::ghost {

/// The ray of a laser. Poses and lengths in the world.
struct Beam {
    float length = 0;
    float end_width = 0;
    bool hits = false;  // then there is a dot
    Vec3 dot;
    float dot_size = 0;
};

/// The objects of one ghost: Unity's in the mod, a list in the tests. Everything is relative to the ghost's own object,
/// which place() moves. A call can throw. Then it is not repeated: what could not be made is left out, and later calls
/// about it are to be ignored.
class Canvas {
public:
    // Parts have the numbers of the template.
    /// Makes its object: as it is in the prefab, but switched off. Not more than once for each part.
    virtual void make(int part) = 0;
    virtual void show_part(int part, bool on) = 0;
    virtual void put_part(int part, const Pose& pose, Vec3 scale) = 0;
    virtual void set_mesh(int part, u16 candidate) = 0;
    virtual void set_material(int part, u16 candidate) = 0;
    virtual void set_blend(int part, float weight) = 0;
    virtual void set_text(int part, const std::string& text) = 0;

    // Rounds, by spot. Spots below kMostRounds are those of GhostState::rounds.
    /// Makes the objects of a round, or turns them into those of another round; switched off if they are new.
    virtual void make_round(int spot, const Template& round, bool fired) = 0;
    virtual void show_round(int spot, bool on) = 0;
    virtual void put_round(int spot, const Pose& pose) = 0;

    // For parts with a material of their own; they have been made.
    virtual void set_sight(const Sight& sight) = 0;
    virtual void set_flag(const std::string& ref_id) = 0;
    virtual void set_decal(const Decal& decal) = 0;
    /// A grenade counts down, or has stopped.
    virtual void set_activated(bool) = 0;

    /// Null: off. The parts of the laser have been made.
    virtual void set_beam(const Beam* beam) = 0;
    /// How far light gets from here along +z; below 0: further than `range`.
    virtual float reach(const Pose& from, float range) = 0;

    virtual void show(bool on) = 0;
    virtual void place(const Pose& world, float scale) = 0;

protected:
    ~Canvas() = default;
};

class Picture {
public:
    /// The store and the canvas must outlive it.
    Picture(PrefabStore& store, Item item, Canvas& canvas);

    // ---- what is known
    /// Null until the prefab was read.
    const Template* model() const { return prefab_.model(); }
    const PrefabRef& prefab() const { return prefab_; }
    /// The first picture. Has no effect once the owner's fields are complete. Only with a model.
    void fill(const GhostState& state);
    /// The fields begin anew. What was shown stays until they are complete.
    void forget_fields();
    bool take_stream(rep::FieldId field, Bytes value, double time) { return reader_.take_stream(field, value, time, model()); }
    bool take_state(rep::FieldId field, Bytes value) { return reader_.take_state(field, value); }

    bool ready() const { return prefab_.ready(); }
    bool failed() const { return prefab_.failed(); }
    bool complete() const { return built_; }

    // ---- drawing
    /// There is something to do for work().
    bool has_work() const;
    /// One small step of reading the prefab and making the objects that are needed at this moment of the owner. True:
    /// nothing is left to do.
    bool work(const rep::Playback& now);
    /// Shows this moment of the owner. In every frame while it is shown.
    void update(const rep::Playback& now);
    void place(const Pose& world, float scale);
    /// From so many metres away: of the rounds in a magazine only those are drawn that somebody can tell apart from
    /// there. A belt of full magazines is hundreds of them. Until it is told: from far away.
    void look_from(float away);
    void show(bool on);
    bool shown() const { return shown_; }
    /// A text can say something else to my player than to the owner. Asked for each one before it is drawn.
    void reword(std::function<void(std::string&)> f) { reword_ = std::move(f); }

    // ---- for others
    const GhostState& state() const { return wanted_; }
    const Pose& pose() const { return pose_; }
    /// Cases that have left the gun since the last call; the newest ones if there are too many.
    void take_cases(std::vector<SpentCase>& out) {
        out.clear();
        std::swap(out, cases_);
    }
    int unreadable() const { return reader_.unreadable; }
    /// What is shown comes from the owner's fields and not from a first picture or the past.
    bool streamed() const { return streamed_; }

private:
    struct DrawnPart {
        bool made = false, visible = false;
        PartState state;
    };
    struct Spot {
        RoundState wanted;
        Item type = kNoItem;  // what is drawn there
        bool fired = false, visible = false;
        Pose pose;
    };
    struct Round {
        Item type;
        PrefabRef prefab;
    };
    /// Rounds move up when the first one has gone.
    struct Slide {
        std::vector<Pose> from;
        double start = 0;
    };

    enum class Depth : u8 { All, Some, Few };

    void begin();
    void read_fields(const rep::Playback& now);
    void take_changes(const Changes& changes, double time);
    void place_stack(size_t s, double time);
    /// Draws what is missing, at most `budget` new objects. True: everything is there, except what is still loading.
    bool draw(int& budget);
    bool draw_part(size_t i, int& budget);
    bool draw_spot(size_t i, int& budget);
    bool left_out(size_t spot) const;
    void draw_look();
    const Template* round_model(Item type);
    size_t spot_of(size_t stack, size_t shell) const { return size_t(kMostRounds) + stack * kMostShells + shell; }

    PrefabStore& store_;
    Canvas& canvas_;
    PrefabRef prefab_;
    FieldReader reader_;

    GhostState wanted_;
    bool begun_ = false;    // wanted_ and drawn_ fit the model
    bool known_ = false;    // wanted_ is how the item looks
    bool streamed_ = false; // and it comes from the owner's fields
    bool built_ = false;
    bool shown_ = false;
    int patience_ = 30;     // steps to wait for rounds that are still loading, the first time

    std::vector<DrawnPart> drawn_;
    std::vector<bool> todo_parts_;
    std::vector<Spot> spots_;
    std::vector<size_t> todo_spots_, later_spots_;
    std::vector<Round> rounds_;
    bool rounds_loading_ = false;
    std::vector<Slide> slides_;  // by stack
    std::vector<size_t> stack_sizes_;
    Depth depth_ = Depth::Few;

    bool todo_look_ = false;
    LookState drawn_look_;
    std::vector<Label> texts_;
    std::function<void(std::string&)> reword_;
    bool beam_drawn_ = false;

    CaseWatch watch_;
    std::vector<SpentCase> cases_;

    Pose pose_;
    float scale_ = 0;  // 0: not placed yet
};

}  // namespace coop::ghost
