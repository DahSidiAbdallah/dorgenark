#pragma once
// The stutter catcher: each frame well past the usual goes to the log as a
// [stutter] line with what held it, what ran in the background and the beat
// they come at; the counts go into the watchdog report's summary. On always.

#include <string>

namespace rg::stutter
{

// Once a present, on the presenting thread, with the seconds since the last one.
void frame(double seconds);

// The report's lines, one a cause, the worst first; empty when none was seen.
std::string summary();

} // namespace rg::stutter
