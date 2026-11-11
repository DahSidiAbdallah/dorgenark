#pragma once

class PS2Runtime;

// The field's corner map as a panel (the menu's "Modern minimap"), after Ocarina of Time's
// remake: north up as the game has it, zoomed out so more of the corridors fit, on a
// solid ground with a darker border instead of fading into the scene.
//
// MinimapDrawEntry (0x325720; RGDecomp's src/main/map/MinimapDrawEntry_325720.cpp) clears
// a picture of its own (the RGBAQ set from 0x32599C, 0,0,0,0), draws the explored
// corridors and the icons into it about the leader, then puts it on the screen (0x327FD4 to
// 0x3285EC) as four triangle strips: the window's rectangle, its outer edge at alpha 0 and
// an inset one at the window's alpha, so it fades out at its edges. Here the clear is the
// panel's colour, the strips' texture coordinates reach further about their middle (the
// zoom), and their outer edge is dark and opaque instead of clear: the border.
namespace rg::squareminimap
{

// After loadELF().
void install(PS2Runtime &runtime);

void setEnabled(bool on);

// "Reveal Maps": the maps show whole, walked or not (MinimapIsCellExplored answers yes).
void setReveal(bool on);

} // namespace rg::squareminimap
