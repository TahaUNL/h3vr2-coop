// What the machines tell each other about sounds, and how it looks as bytes (docs/SOUND.md, section 3). All sounds of
// one frame of one machine go over in one event, so that they share its head.
#pragma once

#include <array>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "game/sound/table.hpp"

namespace coop::sound {

/// The values that the game gives its sounds, by the names that FMOD knows. It uses no others.
enum class Dial : u8 { Intensity, Pitch, DoorState, OutIn, ValidInvalid, OnOff, FadeOut };
inline constexpr int kDials = 7;
const char* name_of(Dial);
/// -1: a new one.
int dial_named(std::string_view);

/// Those that are set, already rounded to what goes over the wire: 1/128 for the intensity, 1/64 for the pitch, whole
/// numbers for the rest.
class Dials {
public:
    bool has(Dial d) const { return (set_ >> int(d) & 1) != 0; }
    float operator[](Dial d) const;
    void set(Dial d, float value);
    void add(const Dials& newer);
    bool any() const { return set_ != 0; }
    void clear() { *this = {}; }
    friend bool operator==(const Dials&, const Dials&) = default;

private:
    friend struct DialsOnTheWire;
    u8 set_ = 0;
    std::array<u8, size_t(kDials)> steps_{};
};

/// What a collision sounds like (SoundParamsObjectImpact).
struct Impact {
    float intensity = 0;  // 0 to 1
    u8 strength = 0;      // AudioStrength: light, medium, hard
    i8 surface = 0;       // of what was hit; -1: none
    /// The other thing, if it has an entity: its owner may have heard the same collision.
    rep::EntityId with = rep::kNoEntity;
    friend bool operator==(const Impact&, const Impact&) = default;
};

struct Sound {
    Event event;
    /// It comes from here as long as this is shown; `part` as for app::pose_of(). kNoEntity: from the place.
    rep::EntityId from = rep::kNoEntity;
    int part = 0;
    /// Always there: the thing can be gone before its sound is heard.
    Vec3 at;
    u8 store = 0;          // it is the scanner of this one, which has no entity: whoever has not found its merchant does not hear it. 0: of none
    bool muffled = false;  // the game dampens it behind walls (SoundParams.OccludeFromPlayer)
    Dials dials;
    std::string line;      // a voice: the key of what is said (SoundParams.UserData)
    bool urgent = false;   // of a voice: it ends what the same mouth is just saying (SosigVoiceLine.highPriority)
    bool clash = false;    // two things collide:
    Impact impact;
    friend bool operator==(const Sound&, const Sound&) = default;
};

/// News about a sound that goes on for a while.
struct News {
    enum class What : u8 {
        Goes,    // it has begun, or it still goes on: said again now and then
        Turned,  // `sound.dials` has what is different
        Over,    // it has come to its own end
        Cut,     // somebody has ended it
    };
    u32 number = 0;  // counted by the sender; the same for everything about one sound
    What what = What::Goes;
    Sound sound;     // Goes: all of it
};

inline constexpr size_t kMostSounds = 64;   // in one event
inline constexpr size_t kLongestLine = 200; // bytes; a shortened key would be a voice without a sound. Usual are 40
inline constexpr int kMostParts = 64;
inline constexpr int kMostStores = 15;

/// Appends to `out`. More than kMostSounds are cut off.
void encode(const Table&, std::span<const Sound>, std::vector<u8>& out);
void encode(const Table&, std::span<const News>, std::vector<u8>& out);

/// False: the bytes are damaged, nothing of `out` may be used. A sound that is not in the table of this machine
/// although it is in that of the sender comes out without an event.
bool decode(const Table&, Bytes, std::vector<Sound>& out);
bool decode(const Table&, Bytes, std::vector<News>& out);

/// The place as it goes over the wire: whole centimetres.
Vec3 rounded(Vec3 at);

}  // namespace coop::sound
