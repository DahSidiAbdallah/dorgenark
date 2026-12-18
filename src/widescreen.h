#pragma once

class PS2Runtime;

// The game drawn for a wide screen, of the window's shape.
//
// The game keeps a wide mode of its own that nothing in this release turns
// on: an aspect mode at 0x481638, set to 1 by the system config's "TVMODE
// WIDE". In it the scene camera takes 9/16 for 3/4 (SceneCameraApplyAspect)
// and the HUD drawn over the scene (gauges, target slots, minimap entries,
// the attack chain, the sprite helpers) narrows its sprites by 3/4, so they
// keep their shape once the picture is widened. Its two readers,
// GetAspectMode and IsWidescreen, answer 1 here while the option is on.
//
// The rest is nemesis2000's PCSX2 patch for SCUS-97490: the compass and the
// insect menus' model previews, which set 3/4 themselves, take 9/16 too; a movie
// made for 16:9, drawn between bars on 4:3, fills the frame from top to
// bottom. Its letterbox fix is taken only in part: an event's bars are not
// drawn (RG_EVENT_BARS=1 keeps them), but their fade, by which the game places
// the event's text, runs as before. Beyond the patch, a 4:3 movie (512x448)
// narrows to keep its shape, with bars at its sides.
//
// The presenter shows the window's shape (4:3 to 32:9) when the menu's
// aspect ratio is Auto (the backend's game wide-screen query), and the
// camera, the compass and the movies take the shape shown (setAspect) for
// the 9/16 of the mode and the patch, so the picture fills the window. The
// HUD's 3/4 is the mode's own, right at 16:9. 2D menus and text are drawn
// for 4:3 and come out stretched; the screens before the game, which have
// nothing else (the title overlay's: opening, title, load menu, and the
// loading screen's recap), stay 4:3, and the game draws for 4:3 there.
//
// The menu's game option `widescreen`, or RG_WIDESCREEN=1.
namespace rg::widescreen
{

// After loadELF().
void install(PS2Runtime &runtime);

void setEnabled(bool enable);

// Full-screen menus (the main menu) shown at 4:3 while the option is on, as
// the game draws them: wide() answers false there.
void setMenusStandard(bool standard);
// The option is on and such a menu is up now.
bool menuStandardNow();
// Such a menu shown wide (menus not standard): what its 2D is narrowed by about the
// middle so it keeps its shape, 4:3 over the shown shape; 0 when none is up.
float menuSqueeze();
// The frame shown wide: wide(), or a screen before the game shown wide and narrowed.
bool frameWide();

// The option is on and the game is past the screens before it: the frame
// is drawn wide.
bool wide();

// The shape the picture is shown at with the option on, width over height
// (16:9 until told); clamped to 4:3..32:9.
void setAspect(float aspect);

// The shape the frame is shown at now: the window's when wide(), 4:3 otherwise.
float shownAspect();
// That shape is wider than 4:3. Not with Display > Aspect ratio on 4:3 or
// Native, nor in a window no wider than 4:3 under Auto or Stretch: there the
// option does nothing (the battle bench's frames came out the same with it
// on and off, 2026-11-07), and the menu greys it out. wide() does not ask:
// it would change with the window's shape in the middle of a frame (the
// presenting thread sets it), and the wide frame at 4:3 is the game's own.
bool shownWide();

} // namespace rg::widescreen
