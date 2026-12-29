// The colour in which a player is seen on every map, and that of his name above his head when there are more than two of us. It goes by his number in the
// session: everybody sees him in the same one, and he keeps it when others come and go. 0 is the host.
//
// As light: the map adds it to what is behind it. They were chosen by the distance from each other, from the light blue of my own mark, and from
// every shade of the green of the rooms and of the orange where the explored ends, for eyes that see all colours and for those that do not
// (tests/map, Marks_Colours). Yellow is a shade of the map itself, and only its form tells it: so it comes last.
#pragma once

#include "base/math.hpp"
#include "base/mutation.hpp"
#include "rep/types.hpp"

namespace coop::map {

struct Tone {
    const char* name;
    Color light;  // of his mark. More than 1 is brighter than the display can show: only the rim of it is seen in full
    Color ink;    // of his name
};

inline constexpr Tone kTones[] = {
    {"violet", {0.35f, 0.10f, 2.60f}, {0.784f, 0.675f, 1.000f}},
    {"rose", {1.72f, 0.10f, 0.70f}, {1.000f, 0.655f, 0.808f}},
    {"ivory", {1.30f, 1.10f, 0.60f}, {1.000f, 1.000f, 0.875f}},
    {"yellow", {1.72f, 0.85f, 0.02f}, {1.000f, 0.957f, 0.635f}},
};
static_assert(sizeof kTones / sizeof kTones[0] == size_t(rep::kMaxPeers));

/// `peer`: less than rep::kMaxPeers.
inline const Tone& tone_of(rep::PeerId peer) { return kTones[COOP_MUT("one_colour_for_all") ? 0 : peer]; }

}  // namespace coop::map
