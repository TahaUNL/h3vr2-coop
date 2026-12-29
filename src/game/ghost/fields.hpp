// The fields of an item that say how it looks. What is in them: codec.hpp.
#pragma once

#include "game/schema.hpp"

namespace coop::ghost {

inline constexpr int kMostParts = game::item_stream::kMostParts;
inline constexpr int kMostRounds = game::item_stream::kMostRounds;

// streams
inline constexpr rep::FieldId kMeta = game::item_stream::kMeta;    // which of the others there are
inline constexpr rep::FieldId kRound = game::item_stream::kRound;  // + place: a round that moves
inline constexpr rep::FieldId kPart = game::item_stream::kPart;    // + part: what is not as in the prefab

// state
inline constexpr rep::FieldId kLook = game::item_state::kLook;    // what changes in steps: rounds in magazines, sight, texts
inline constexpr rep::FieldId kSeats = game::item_state::kSeats;  // where the rounds of its magazines sit

}  // namespace coop::ghost
