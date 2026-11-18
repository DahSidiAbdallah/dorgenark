#pragma once

class PS2Runtime;

// The port's own pages in the game's Help menu (src/help_sheets.cpp).
namespace rg::helpsheets
{
// After loadELF().
void install(PS2Runtime &runtime);
} // namespace rg::helpsheets
