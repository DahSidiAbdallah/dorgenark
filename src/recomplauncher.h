#pragma once

// Whether RecompLauncher started the game. It sets RECOMPLAUNCHER=1 for the
// game it starts and for its setup step (recomplauncher.json), and it
// installs and updates the game itself: the game then never looks for new
// versions on its own, since an update from outside would replace files the
// launcher keeps track of. Without the launcher nothing changes.

#include <cstdlib>
#include <cstring>

namespace rg::recomplauncher
{

// The variable's value as the launcher sets it: exactly "1".
inline bool isSet(const char *value)
{
    return value != nullptr && std::strcmp(value, "1") == 0;
}

inline bool started()
{
    return isSet(std::getenv("RECOMPLAUNCHER"));
}

} // namespace rg::recomplauncher
