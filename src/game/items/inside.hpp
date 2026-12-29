// What the content of a bag says about what is in it: where in its pockets something lies, for its picture, and what that is, so that a bag which
// stands here can be changed into what its owner has now. Knows nothing of the game.
#pragma once

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "base/math.hpp"
#include "game/ghost/frames.hpp"
#include "game/items/payload.hpp"

namespace coop::items {

/// Of the thing itself, not of what is joined to it or lies in it. Empty when the text is damaged.
std::vector<ghost::Lies> what_lies_in(const Payload&);
/// Its owner has fixed it in the air.
bool hangs(const Payload&);

/// One thing in a pocket of a bag, with all that is joined to it and stored in it, or a stack. It points into the text of the bag.
struct Lying {
    std::string_view pocket;  // the name that the text has for it …
    int number = 0;           // … and which of the pockets that is
    ghost::Lies at;           // without its name
    Pose pose;                // in the space of the pocket
    std::string_view text;    // as the game writes it down for itself
    int first = 0, count = 0; // Extra::part of the first object in there, and how many there are
};
/// The text of a bag that is joined to nothing, taken to pieces.
struct BagText {
    std::string rest;  // the bag with nothing in it
    std::vector<Lying> things;
};
/// False: it is damaged, or it is no bag.
bool take_to_pieces(std::string_view text, BagText& out);
/// At the same place, turned the same way: the game turns everything straight that it stores.
bool same_place(const Lying&, const Lying&);
/// Nobody could tell the one from the other. `a_extras`, `b_extras`: of the whole bags.
bool same_thing(const Lying& a, std::span<const Extra> a_extras, const Lying& b, std::span<const Extra> b_extras);
/// What the save format forgets of the things in there, as if they had been written down for themselves.
std::vector<Extra> extras_of(const Lying&, std::span<const Extra>);
/// In a text of several things that are one, a stack of magazines, this one is the same as that which stands for itself in the other, or as one of a stack in there. Where they are does not count.
bool same_object(std::string_view stack, int number, std::string_view other, int which = 0);
/// A group that was written down as it lay in a bag, and the same one after it has come out: the same things, joined in the same way, each at the same place beside the first one. How large the game would make it in a grid,
/// and where in its group the first one is, does not count: a gun that breaks open says that otherwise as long as it is switched off.
bool same_group(std::string_view a, std::string_view b);
/// Of these objects in the save text of the game, all that are in it, also in others.
int objects_in(std::string_view text);

}  // namespace coop::items
