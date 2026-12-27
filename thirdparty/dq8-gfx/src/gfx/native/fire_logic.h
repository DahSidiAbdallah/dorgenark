#pragma once

// Which of a place's fires give light (Rogue Galaxy: added; the "fire_light" setting): the few
// nearest the party, those side by side as one, each coming in and going out over half a second,
// so none jumps as another comes nearer. The game paints a fire's glow on the walls and the
// floor about it, and never on who stands there: the light goes on people alone, and on the rest
// only the shadow they throw in that glow (scene_finish.frag).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace dq8::gfx::native::logic
{

// What burns: a fire flickers and throws sparks, a lamp does neither, a wisp wanders (living_logic.h).
enum LightKind : int { kLightFire = 0, kLightLamp = 1, kLightWisp = 2 };
struct Fire
{
    float at[3];
    float size; // the game's own scale of it, 1 a torch
    int what = kLightFire;
    float colour[3] = {1.0f, 0.60f, 0.26f};
};
// The colour of a lamp's light from that of its picture: its brightest part full, and a little
// richer, for the painted glass is nearly white.
inline void lampColour(const float seen[3], float out[3])
{
    const float most = std::max({seen[0], seen[1], seen[2], 1.0e-3f});
    for (int i = 0; i < 3; ++i)
        out[i] = std::pow(std::clamp(seen[i] / most, 0.0f, 1.0f), 1.6f);
}

constexpr int kMostFires = 4;
constexpr float kFireReach = 900.0f;  // 45 m from the party: beyond, none
constexpr float kOneFire = 120.0f;    // 6 m: nearer each other they are one light

// How far a fire's light goes.
inline float fireRadius(float size) { return 200.0f * std::clamp(size, 0.6f, 1.8f); }

// Never still, never a jump: slow waves that do not line up. About 0.85 to 1.
inline float fireFlicker(double seconds, uint32_t which)
{
    const double t = seconds + double(which) * 7.31;
    return float(0.925 + 0.035 * std::sin(t * 5.1) + 0.025 * std::sin(t * 8.3 + 1.0) + 0.015 * std::sin(t * 13.7 + 2.0));
}

// Whether someone at `x`, `z`, `wide` across, may throw a shadow on `place` by the light of `fire`
// (scene_finish.frag someoneBetween): near the way from the one to the other, as far as shadows go.
constexpr float kFireShadow = 110.0f;
inline bool mayShade(const float place[3], const float fire[3], float x, float z, float wide)
{
    const float to[3] = {fire[0] - place[0], fire[1] - place[1], fire[2] - place[2]};
    const float far = std::hypot(to[0], to[1], to[2]), level = std::hypot(to[0], to[2]);
    const float reach = std::clamp(far - 8.0f, 0.0f, kFireShadow) * level / std::max(far, 1.0f);
    const float way[2] = {to[0] / std::max(level, 1.0e-3f), to[2] / std::max(level, 1.0e-3f)};
    const float off[2] = {x - place[0], z - place[2]};
    const float along = std::clamp(off[0] * way[0] + off[1] * way[1], 0.0f, reach);
    return std::hypot(off[0] - way[0] * along, off[1] - way[1] * along) < wide + 14.0f;
}

// Those side by side as one, in the middle of them.
inline std::vector<Fire> gathered(const std::vector<Fire> &all)
{
    struct Group
    {
        float first[3];
        float sum[4];
        int count;
        Fire like;
    };
    std::vector<Group> groups;
    for (const Fire &f : all)
    {
        if (!std::isfinite(f.at[0] + f.at[1] + f.at[2] + f.size))
            continue;
        Group *to = nullptr;
        for (Group &g : groups)
            if (std::hypot(g.first[0] - f.at[0], g.first[1] - f.at[1], g.first[2] - f.at[2]) < kOneFire)
            {
                to = &g;
                break;
            }
        if (!to)
        {
            groups.push_back({{f.at[0], f.at[1], f.at[2]}, {}, 0, f});
            to = &groups.back();
        }
        for (int i = 0; i < 3; ++i)
            to->sum[i] += f.at[i];
        to->sum[3] = std::max(to->sum[3], f.size);
        ++to->count;
        if (f.what == kLightFire && to->like.what != kLightFire) // a fire by a lamp is a fire
            to->like = f;
    }
    std::vector<Fire> out;
    for (const Group &g : groups)
    {
        Fire f = g.like;
        for (int i = 0; i < 3; ++i)
            f.at[i] = g.sum[i] / float(g.count);
        f.size = g.sum[3];
        out.push_back(f);
    }
    return out;
}

class FireLights
{
public:
    struct Lit
    {
        Fire fire{};
        float share = 0.0f; // 0 none, 1 all of it
        uint32_t number = 0u;
    };

    void clear() { *this = FireLights(); }
    const Lit *lights() const { return m_lit; }

    // A frame on: `all` as the game has them now, `about` where the party is.
    void step(const std::vector<Fire> &all, const float about[3], float by)
    {
        std::vector<Fire> near = gathered(all);
        const auto far = [&](const Fire &f) { return std::hypot(f.at[0] - about[0], f.at[1] - about[1], f.at[2] - about[2]); };
        // One that already burns counts as a little nearer: two as far off do not take turns.
        const auto rank = [&](const Fire &f) { return far(f) - (slotOf(f) >= 0 ? 60.0f : 0.0f); };
        std::erase_if(near, [&](const Fire &f) { return far(f) > kFireReach; });
        std::stable_sort(near.begin(), near.end(), [&](const Fire &a, const Fire &b) { return rank(a) < rank(b); });
        if (near.size() > size_t(kMostFires))
            near.resize(size_t(kMostFires));
        bool kept[kMostFires] = {};
        std::vector<Fire> fresh;
        for (const Fire &f : near)
        {
            const int at = slotOf(f);
            if (at < 0 || kept[at])
            {
                fresh.push_back(f);
                continue;
            }
            kept[at] = true;
            for (int i = 0; i < 3; ++i) // a fire carried about, or a group that grew
                m_lit[at].fire.at[i] += (f.at[i] - m_lit[at].fire.at[i]) * 0.2f;
            m_lit[at].fire.size = f.size;
            m_lit[at].fire.what = f.what;
            for (int i = 0; i < 3; ++i)
                m_lit[at].fire.colour[i] += (f.colour[i] - m_lit[at].fire.colour[i]) * 0.1f;
        }
        for (int i = 0; i < kMostFires; ++i)
            m_lit[i].share = std::clamp(m_lit[i].share + (kept[i] ? by : -by), 0.0f, 1.0f);
        for (const Fire &f : fresh)
            for (Lit &l : m_lit)
                if (l.share <= 0.0f)
                {
                    l = {f, by * 0.5f, ++m_number};
                    break;
                }
    }

private:
    int slotOf(const Fire &f) const
    {
        for (int i = 0; i < kMostFires; ++i)
            if (m_lit[i].share > 0.0f && std::hypot(m_lit[i].fire.at[0] - f.at[0], m_lit[i].fire.at[1] - f.at[1], m_lit[i].fire.at[2] - f.at[2]) < kOneFire * 0.75f)
                return i;
        return -1;
    }
    Lit m_lit[kMostFires];
    uint32_t m_number = 0u;
};

} // namespace dq8::gfx::native::logic
