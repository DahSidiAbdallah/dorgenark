#pragma once

class PS2Runtime;

// Roaming encounters in place of random battles (src/roaming.cpp).
namespace rg::roaming
{
// After loadELF(), after the landing marker's install (it hooks the same task).
void install(PS2Runtime &runtime);
// Off by default until its markers draw right everywhere (work in progress).
void setEnabled(bool on);
} // namespace rg::roaming
