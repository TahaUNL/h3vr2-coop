// What this feature puts into the registry and into events, and how it is written.
//
// kProp    info   key, class. Key 0 is the level itself: its state is the list of survey.hpp, cut into pieces.
//          state  kValue + n: value n of the class, see table.hpp. Lever: Hand. Airlock, vending machine: some bits per player.
//          stream kMoving: where a lever is
// kCrate   info   CrateInfo;  state kPlace: Hand;  stream kLid: where the lid is
// kRun     state  kAlarm: AlarmState. kStock: StockState; none: the host does not look after it. kUploads: the groups
// kPropose client → host: a number that rises, then wishes. Number 0: what he found out about his level.
//          host → client: that number; everything up to it is done, and the registry says what came of it.
// kAlarmAsk client → host: whether there is a position, and the position
// kStockUse client → host: StockUse
// kUploaded client → host: the items
#pragma once

#include <vector>

#include "base/bytes.hpp"
#include "game/schema.hpp"
#include "game/world/port.hpp"

namespace coop::world {

struct PropInfo {
    Key key = 0;
    Class cls = Class::None;
};
void write(Writer&, const PropInfo&);
bool read(Bytes, PropInfo&);

void write(Writer&, const CrateInfo&);
bool read(Bytes, CrateInfo&);

/// "This has this value now, by my doing."
struct Wish {
    Key key = 0;
    u8 which = 0;
    u64 value = 0;
};
void write(Writer&, const Wish&);
Wish read_wish(Reader&);

/// A lever or a crate as it is when nobody holds it, or who holds it.
struct Hand {
    bool held = false;
    u8 latches = 0;       // crates: open ones
    bool opened = false;  // crates: the lid has been up
    u16 where = 0;        // place()
    friend bool operator==(const Hand&, const Hand&) = default;
};
void write(Writer&, const Hand&);
bool read(Bytes, Hand&);

/// Where a lever or lid is, in steps that nobody can see.
inline u16 place(float where) { return u16(quantize(where, 0, 1, 16)); }
inline float where(u16 place) { return dequantize(place, 0, 1, 16); }

struct AlarmState {
    bool active = false;
    bool has_position = false;
    Vec3 position;
    u32 number = 0;    // counts the alerts of this world
    double ends = 0;   // host time
    rep::PeerId by = rep::kHost;  // whose doing: it counts in his statistics
    friend bool operator==(const AlarmState&, const AlarmState&) = default;
};
void write(Writer&, const AlarmState&);
bool read(Bytes, AlarmState&);

struct AlarmAsk {
    bool has_position = false;
    Vec3 position;
};
void write(Writer&, const AlarmAsk&);
bool read(Bytes, AlarmAsk&);

/// What is in a common stock, and which of everybody's acts are in this number.
struct StockState {
    Units units;
    std::array<u32, size_t(rep::kMaxPeers)> counted{};  // the last act of each player
    friend bool operator==(const StockState&, const StockState&) = default;
};
void write(Writer&, const StockState&);
bool read(Bytes, StockState&);

/// "So much has come in by my doing", or gone out.
struct StockUse {
    Key key = 0;     // 0: the vending machines
    u32 number = 0;  // rises with every act of this player, whatever it is about
    Units by;
};
void write(Writer&, const StockUse&);
bool read(Bytes, StockUse&);

/// What somebody has uploaded in this game (uploads.hpp). kNoPeer: whoever has left.
struct UploadGroup {
    rep::PeerId by = rep::kNoPeer;
    std::vector<u16> items;
    friend bool operator==(const UploadGroup&, const UploadGroup&) = default;
};
void write_uploads(std::span<const UploadGroup>, std::vector<u8>& out);
bool read_uploads(Bytes, std::vector<UploadGroup>&);
void write_uploaded(std::span<const u16> items, std::vector<u8>& out);
bool read_uploaded(Bytes, std::vector<u16>&);

inline void write(Writer& w, u64 v) { w.varint(v); }

/// Pieces of the list, so that each fits into a state field.
inline constexpr size_t kListPiece = 60000;

/// One small message or value at a time, without allocation.
class Small {
public:
    template <class T>
    explicit Small(const T& v) : writer_(memory_) {
        write(writer_, v);
    }
    Small(const Small&) = delete;
    Small& operator=(const Small&) = delete;
    operator Bytes() const { return writer_.bytes(); }  // NOLINT: made to be passed on

private:
    std::array<u8, 64> memory_;
    Writer writer_;
};

inline constexpr rep::FieldId value_field(int which) { return rep::FieldId(game::prop_state::kValue + which); }

/// The registry's rules for the entities of this feature.
inline constexpr rep::KindRules kPropRules{.kind = game::kProp, .name = "prop", .claimable = true};
inline constexpr rep::KindRules kCrateRules{.kind = game::kCrate, .name = "crate", .claimable = true, .max_info = 64, .max_state = 16};

}  // namespace coop::world
