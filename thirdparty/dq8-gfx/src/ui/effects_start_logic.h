#pragma once

#include <sstream>
#include <string>

// Native Renderer is on by default from 0.8.1 (Rogue Galaxy: added), and the effects that need it
// start off until the player turns them on. Every settings file before that names a level for each
// effect, chosen or not, and without Native Renderer nobody saw them: a player who never had it on
// starts with them off too, once. One who had it on keeps every effect as it was.
namespace dq8::ui::logic {

// In [display]: this file's effects are the player's own.
constexpr const char *kEffectsOwnKey = "effects_own";

// The effects that need Native Renderer, by the settings file's keys.
constexpr const char *kNativeEffects[] = {
    "reflections", "close_shadows", "soft_light", "light_shafts", "surface_detail", "grass", "water_detail",
    "metal_shine", "fire_light", "sky_life", "rounder_shapes", "living_world", "motion_blur",
};

inline bool nativeEffect(const std::string &key) {
    for (const char *one : kNativeEffects)
        if (key == one)
            return true;
    return false;
}

// `marked`: the file has kEffectsOwnKey; `nativeWasOn`: its own native_renderer line says on.
constexpr bool keepsEffects(bool marked, bool nativeWasOn) { return marked || nativeWasOn; }

// Play Style's kept Modern settings ("key = value" a line) without those effects, so that going back
// to Modern does not bring in what was never seen.
inline std::string withoutEffects(const std::string &text) {
    std::istringstream in(text);
    std::string out;
    for (std::string line; std::getline(in, line);) {
        std::istringstream words(line);
        std::string key;
        words >> key;
        if (!nativeEffect(key))
            out += line + '\n';
    }
    return out;
}

} // namespace dq8::ui::logic
