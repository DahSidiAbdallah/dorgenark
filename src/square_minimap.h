#pragma once

class PS2Runtime;

// The field's corner map as a panel, after Ocarina of Time's
// remake: north up as the game has it, zoomed out so more of the corridors fit, on a
// solid ground with a darker border instead of fading into the scene.
//
// MinimapDrawEntry (0x325720; RGDecomp's src/main/map/MinimapDrawEntry_325720.cpp) clears
// a picture of its own (the RGBAQ set from 0x32599C, 0,0,0,0), draws the explored
// corridors and the icons into it about the leader, then puts it on the screen (0x327FD4 to
// 0x3285EC) as four triangle strips: the window's rectangle, its outer edge at alpha 0 and
// an inset one at the window's alpha, so it fades out at its edges. Here the clear is the
// panel's colour, the game's window is made larger than the square and the strips are
// brought down to it on the frame (the zoom: the game fills and clips to its window), and
// their outer edge is dark and opaque instead of clear: the border. On a frame shown wider
// than 4:3 the square narrows by as much, and the icons the game draws straight onto the
// frame move with it. The chests and the people are drawn larger (their icons' art is
// prompt_regions.cpp's).
namespace rg::squareminimap
{

// After loadELF().
void install(PS2Runtime &runtime);

void setEnabled(bool on);

// A save in this folder of the card was written, or read (the game's thread): what the maps
// remember of other districts is kept with it.
void gameSaved(int folder);
void gameLoaded(int folder);

// "Reveal Maps": the maps show whole, walked or not (MinimapIsCellExplored answers yes).
void setReveal(bool on);

// "3D maps": every map's picture drawn in relief (the renderer's kFragFlagMapRelief).
void setRelief(bool on);

// The floor you are on, from the place name's end: n for nF, -n for BnF, 0 not known.
int currentFloor();

// Stairs, found in the map block's collision, drawn on the maps.
void setStairs(bool on);

// Where the corner map's floor badge sits in the map's picture (its texels), and its size.
void badgeSpot(float &x, float &y, float &radius);

// Where the objective is, as the corner map's star last showed it (yellow on this floor,
// blue off it): 1 a floor above, -1 below, 0 on this floor or no star shown lately.
int objectiveFloor(bool *known = nullptr);
// A height against the floor the corner map shows: 1 above it, -1 below, 0 on it; known is
// false while no map was drawn in the last half second.
int floorOf(float height, float leaderHeight, bool &known);
void floorRange(float &low, float &high);

} // namespace rg::squareminimap
