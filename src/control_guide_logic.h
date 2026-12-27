#pragma once

// The control guide's two switches, on plain values so tests/ runs them. The guide is the
// list of what the buttons do in the top right corner ("(X): Talk", "(O): Jump", ...), one
// list while exploring and one in battle; landing_marker.cpp draws it. Each list has a
// switch of its own on the Remaster page (settings_list.cpp), saved in settings.ini's [game]
// under these keys (graphics.cpp gives their defaults). Only the guide goes: the minimap,
// the compass and the rest of the HUD stay.

namespace rg::controlguide::logic
{

constexpr const char *kFieldKey = "control_guide_field";
constexpr const char *kBattleKey = "control_guide_battle";
// Both on, as the guide was before it had switches.
constexpr bool kDefaultOn = true;

enum class Mode
{
    Field,
    Battle,
    // Menus, scenes, loading: the guide never shows there.
    Other,
};

struct Switches
{
    bool field = kDefaultOn;
    bool battle = kDefaultOn;
};

// Whether the guide shows. In the field, not over the full map either: none of the
// field's buttons act there.
constexpr bool shown(const Switches &on, Mode mode, bool mapOpen)
{
    switch (mode)
    {
    case Mode::Field:
        return on.field && !mapOpen;
    case Mode::Battle:
        return on.battle;
    case Mode::Other:
        break;
    }
    return false;
}

// The "Saving" note sits under the field's guide when that shows, and higher up when it
// is hidden. Battle's guide has nothing to do with it.
constexpr bool noteUnderGuide(const Switches &on, Mode mode)
{
    return mode == Mode::Field && on.field;
}

// Whether an action, by its name in act.cfg (Shift-JIS), carries something lifted: "#" and the
// word for holding. The buttons throw it or put it down then.
constexpr bool carrying(const char *action)
{
    return action[0] == '#' && action[1] == '\x8E' && action[2] == '\x9D';
}

} // namespace rg::controlguide::logic
