#pragma once
#include "menu/gauge_art.h"

// The rest of the race's display that is made of lines and circles: the small map's ring and what cuts the map round,
// and the bars of the nitro and of the special moves. On the console they are parts of two pictures of 256 by 256, whose
// other parts, small signs, are not drawn here.
namespace sheet_art {

// top row first, laid out as the console's
gauge_art::Picture DrawMap(int finer);
gauge_art::Picture DrawBars(int finer);

// A piece of the bar of damage around the speedometer. There are 11, one for each part of the whole damage, turned
// around the dial's middle. The game keeps how it cuts one out and where it puts it, as whole numbers; with these ours,
// larger than the console's, is an eleventh of a smooth band. The console's was one end short and stood off the ring
struct DamagePiece {
    int wide = 24, high = 8, left = 0, top = 0;  // of the picture. It lies along the band, its top towards the middle
    int middle_x = -45, middle_y = 12;           // from the dial's middle to the piece's corner
};
constexpr float kDamagePieceAngle = 22.5f;
gauge_art::Picture DrawDamage(int finer);

// whether a part of the console's picture, by its middle across it from 0 to 1, is drawn here
bool HasMap(float u);
bool HasBars(float u);
bool IsHole(float v);  // of the map's: what cuts it round, not its ring, by the middle up and down

}  // namespace sheet_art
