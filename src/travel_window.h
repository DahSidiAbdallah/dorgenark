#pragma once

#include <cstdint>
#include <string>

class PS2Runtime;
struct R5900Context;

namespace rg::fasttravel
{
struct List;
}

// The fast travel's picker drawn in the game's own field window: the one L3 opens
// to choose whom to control (LeaderSwitchMenuInit 0x39D210 builds its widgets in
// the list at 0x4E9610 from the menu's resident layout, LeaderSwitchOpenState
// 0x39CA50 lays it out). While the full map's picker is open it is built the same
// way, its title given the area's name and its one row the chosen transporter,
// and it is drawn each frame with the game's own UiUpdateWidgets/UiDrawWidgets;
// the leader switch's own task stays off (its flags are cleared), so it takes no
// input. The two never show together: L3 does nothing while the map is open.
namespace rg::travelwindow
{

// From a draw task, the game thread, each frame the picker is open; returns the
// window's bottom in the frame's lines (for what is written under it), or -1.
int draw(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, const rg::fasttravel::List &list);

// The quarries' line in the space under the full map: under the picker when it
// shows. From the same draw task, each frame the map is open.
void drawBounties(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, const std::string &bounties,
                  bool picker);

// The picker closed.
void close(uint8_t *rdram);

// The full map's window height (MinimapSetFullView gives 384): with fast travel
// on, or where the area has quarries for the line under the map, shorter, so the
// map ends above the window (the map goes onto the frame after everything else
// and would cover it).
int fullMapHeight(int gameHeight);

void install(PS2Runtime &runtime);

} // namespace rg::travelwindow
