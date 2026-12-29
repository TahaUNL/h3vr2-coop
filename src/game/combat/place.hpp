// Where my player is hit, in the words of the game. Everybody sees him as a body of four links that folds and sways, and that is what
// bullets and blows meet. The game knows him as a box that stands upright from the floor to his neck, and a ball around his eyes. So
// it is told of a hit on that box, at the place that corresponds: whoever is hit in the folded leg while he crouches is hit there as
// if he stood. Armour, what the legs take, difficulty and all that follows are the game's.
#pragma once

#include "game/combat/messages.hpp"
#include "game/combat/touch.hpp"

namespace coop::combat {

// Radii of the game's boxes (maps/07, 4.1). Those of the links are in puppet/figure.hpp.
inline constexpr float kHeadBox = 0.15f, kTorsoBox = 0.2f, kHandBox = 0.1f;

/// One of the game's own boxes of my player.
struct Shape {
    Pose frame;        // world; of the torso: its foot
    float height = 0;  // of the torso
};

/// The box that stands for a place of him (world). The three lower links are the torso of the game. The upper one reaches from the top of his
/// head to his chest, and the head of the game ends 15 cm below his eyes: what is lower is the torso, with the vest that he wears.
Box box_for(Part, Vec3 at, const puppet::Links&);

/// What the game is told of a hit.
struct Told {
    Box box = Box::Torso;
    Vec3 at;  // world
};
/// `at`: where this part of him was hit, world. `links`: his body. `tall`: puppet::how_tall(). `box`: that of box_for(), as it is now.
Told tell(Part, Vec3 at, const puppet::Links& links, float tall, const Shape& box);

/// How high above the ground a place of a link is when he stands upright. `y`: in the space of the link.
float height_upright(const puppet::Links&, float tall, int link, float y);

/// What can be hit of a part. `frame`: of the link, or of the hand.
Stick stick_of(Part, const Pose& frame);
/// The same of a box of the game.
Stick stick_of(Box, const Shape&);

}  // namespace coop::combat
