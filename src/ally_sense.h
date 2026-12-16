#pragma once

class PS2Runtime;

// Allies that learn what an enemy needs (src/ally_sense.cpp).
namespace rg::allysense
{
// After loadELF().
void install(PS2Runtime &runtime);
void setEnabled(bool on);
} // namespace rg::allysense
