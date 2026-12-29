// The owner's side: compares how an item looks now with what the others have been told, and tells them the difference.
#pragma once

#include <span>
#include <vector>

#include "game/ghost/codec.hpp"
#include "game/ghost/state.hpp"
#include "rep/types.hpp"

namespace coop::ghost {

/// The fields of one entity in the registry.
class FieldPort {
public:
    /// What the registry has now; empty: nothing.
    virtual Bytes state(rep::FieldId) = 0;
    virtual Bytes stream(rep::FieldId) = 0;
    /// False: it could not be written, and nothing has changed.
    virtual bool set_state(std::span<const rep::FieldValue>) = 0;
    virtual bool set_stream(rep::FieldId, Bytes, double time) = 0;

protected:
    ~FieldPort() = default;
};

/// What is no change: compared with the value that was sent last, so that small steps do not add up.
struct DeadZone {
    float metres, radians;
    float ratio;  // of the scale in the prefab
    float blend;
};
inline constexpr DeadZone kStill{0.0001f, 0.1f * kDegToRad, 0.002f, 1};
inline constexpr DeadZone kSwinging{0.0005f, 0.5f * kDegToRad, 0.002f, 1};
/// Time between two values of a part that dangles.
inline constexpr double kSwingInterval = 4 * rep::kNetworkTick;
/// Values of kLook: so many per second on and on, and so many at once. A gun on full automatic changes its magazine 15
/// times a second.
inline constexpr double kLooksPerSecond = 15;
inline constexpr double kLooksAtOnce = 4;

bool differs(const PartState& a, const PartState& b, Vec3 prefab_scale, const DeadZone& zone);
bool differs(const Pose& a, const Pose& b, const DeadZone& zone);

class FieldWriter {
public:
    /// The template must outlive it.
    explicit FieldWriter(const Template& t);

    /// Once per network tick. `time`: when `now` was read. Returns how many fields were written; what could not be
    /// written is tried again the next time.
    int write(const GhostState& now, double time, FieldPort& port);
    /// The item is not watched any more.
    void stop(double time, FieldPort& port);
    /// The registry may have other values than those written here: the next write() begins by looking.
    void restart() { begun_ = false; }

private:
    struct Sent {
        bool there = false;    // the field exists
        bool unclear = false;  // it exists, but nobody can read it
        bool ours = false;     // we have written it, so nobody else's value can come any more
        u64 value = 0;         // hash of what the registry has, while it is not ours
        double time = 0;
    };
    struct SentPart : Sent {
        PartState state;   // what the others show
        bool rest = true;  // and it is exactly the prefab's
    };
    struct SentRound : Sent {
        RoundState state;
        u8 counted = 0;  // Thrown::count of the item when this was written. The others go on counting from the last owner's
    };

    void begin(double time, FieldPort& port);
    void take_over(FieldPort& port, bool all);
    void begin_look(FieldPort& port);
    int write_part(size_t i, PartState now, double time, FieldPort& port);
    int write_round(size_t i, const RoundState& now, double time, FieldPort& port);
    int write_look(const GhostState& now, double time, FieldPort& port);
    int write_meta(double time, FieldPort& port);
    void choose_tables(const std::vector<Seats>& seats);

    const Template& template_;
    bool begun_ = false;
    double began_ = 0;
    int calls_ = 0;

    std::vector<SentPart> parts_;
    std::array<SentRound, size_t(kMostRounds)> rounds_;

    Look look_;                  // the one in the registry
    std::vector<u8> look_bytes_, seat_bytes_;  // what the registry should have
    bool has_look_ = false;
    bool own_number_ = false;    // its number was given by us, since begin()
    double looks_left_ = 0, counted_at_ = 0;
    SeatPlan plan_;
    bool plan_changed_ = false;  // and that is not written yet
    std::vector<Seats> seats_;   // what the tables were chosen for
    std::vector<u8> tables_;     // per stack

    // Work memory.
    std::vector<u8> bytes_, more_bytes_;
    Look next_;
};

}  // namespace coop::ghost
