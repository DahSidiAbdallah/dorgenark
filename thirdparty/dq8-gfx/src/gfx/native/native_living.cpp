// The living world (Rogue Galaxy: added): where the lamps and the grates of a place are, by the
// pictures on its walls, and what each region has in its air (living_logic.h), for native_life.cpp
// to draw.

#include "gfx/native/living_logic.h"
#include "gfx/native/native_pipeline.h"
#include "gfx/backends/sdlgpu/sdlgpu_window.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace dq8::gfx::native
{

// A piece whose texture has a lamp or a grate on it (texture_glows.inc) is looked at once, when it
// has stood still for a while, as gatherGrass does.
void Renderer::gatherGlows(size_t last, Id depthTarget, const float eye[3])
{
    const uint64_t now = m_meshCounts.frames;
    if (now % 4u != 1u)
        return;
    if (now % 256u == 1u)
        m_glowSeen.sweep(now / 4u);
    static const float kAt[13][3] = {{0.334f, 0.333f, 0.333f}, {0.80f, 0.10f, 0.10f}, {0.10f, 0.80f, 0.10f}, {0.10f, 0.10f, 0.80f}, {0.45f, 0.45f, 0.10f},
                                     {0.10f, 0.45f, 0.45f},    {0.45f, 0.10f, 0.45f}, {0.60f, 0.20f, 0.20f}, {0.20f, 0.60f, 0.20f}, {0.20f, 0.20f, 0.60f},
                                     {0.62f, 0.33f, 0.05f},    {0.05f, 0.62f, 0.33f}, {0.33f, 0.05f, 0.62f}};
    static const bool log = std::getenv("RG_LIVING_LOG") != nullptr;
    const size_t before = m_lamps.size() + m_grates.size();
    for (size_t n = 0; n < last; ++n)
    {
        const MeshDraw &d = m_frameMeshes[n];
        const Material &m = d.material;
        if (!d.scenery || !d.hasModel || d.palette || d.depthTarget != depthTarget || m.texture == 0u || d.ownCount() < 3u)
            continue;
        const auto image = m_images.find(m.texture);
        if (image == m_images.end() || image->second.glow == 0u || !image->second.texels)
            continue;
        const Image &img = image->second;
        const uint32_t whole = d.whole ? d.whole : uint32_t(d.vertices.size());
        const Vertex *const own = d.own();
        uint64_t key = 0xcbf29ce484222325ull ^ whole ^ uint64_t(m.texture) << 32;
        const auto mix = [&](const float *data, size_t count) {
            for (size_t i = 0; i < count; ++i)
            {
                uint32_t word;
                std::memcpy(&word, data + i, 4);
                key = (key ^ word) * 0x100000001b3ull;
                key ^= key >> 29;
            }
        };
        for (size_t k = 0; k < 3u; ++k)
            mix(own[k].position, 3u);
        mix(d.model, 16u);
        if (!m_glowSeen.wants(key, now / 4u))
            continue;
        logic::GroundPicture picture;
        if (!groundPicture(img, m, picture))
            continue;
        const float width = m.textureWidth ? float(m.textureWidth) : float(img.width);
        const float height = m.textureHeight ? float(m.textureHeight) : float(img.height);
        const auto take = [&](const std::vector<uint32_t> &indices, size_t first) {
            for (size_t t = first; t + 3u <= indices.size(); t += 3u)
            {
                float at[3][3];
                const Vertex *v[3];
                bool good = true;
                for (size_t k = 0; k < 3u && good; ++k)
                {
                    const uint32_t index = indices[t + k] - d.ownFirst;
                    good = index < whole;
                    if (!good)
                        break;
                    v[k] = own + index;
                    for (int i = 0; i < 3; ++i)
                        at[k][i] = v[k]->position[0] * d.model[i] + v[k]->position[1] * d.model[4 + i] + v[k]->position[2] * d.model[8 + i] + d.model[12 + i];
                }
                if (!good)
                    continue;
                float e[2][3], normal[3];
                for (int k = 0; k < 2; ++k)
                    for (int i = 0; i < 3; ++i)
                        e[k][i] = at[k + 1][i] - at[0][i];
                for (int i = 0; i < 3; ++i)
                    normal[i] = e[0][(i + 1) % 3] * e[1][(i + 2) % 3] - e[0][(i + 2) % 3] * e[1][(i + 1) % 3];
                const float twice = std::hypot(normal[0], normal[1], normal[2]);
                if (!(twice > 1.0f))
                    continue;
                float out = 0.0f; // which side of it is seen
                for (int i = 0; i < 3; ++i)
                    out += (eye[i] - at[0][i]) * normal[i];
                const float side = (out < 0.0f ? -1.0f : 1.0f) / twice;
                if (img.glow == logic::kGlowGrate)
                {
                    const float middle[3] = {(at[0][0] + at[1][0] + at[2][0]) / 3.0f, (at[0][1] + at[1][1] + at[2][1]) / 3.0f, (at[0][2] + at[1][2] + at[2][2]) / 3.0f};
                    if (std::fabs(normal[1]) > 0.7f * twice)
                        logic::addSpot(m_grates, middle, 0.5f * twice, nullptr, 110.0f, 600u);
                    continue;
                }
                float sum[3] = {}, colour[3] = {};
                int lit = 0;
                for (const float *w : kAt)
                {
                    float uv[2] = {}, painted[3] = {};
                    for (int k = 0; k < 3; ++k)
                    {
                        for (int i = 0; i < 2; ++i)
                            uv[i] += w[k] * v[k]->uv[i];
                        for (int i = 0; i < 3; ++i)
                            painted[i] += w[k] * std::min(v[k]->color[i], 255.0f) / 128.0f;
                    }
                    const auto texel = picture.about(uv[0] * width, uv[1] * height);
                    if (!logic::glows(texel[0], texel[1], texel[2], painted[0], painted[1], painted[2]))
                        continue;
                    ++lit;
                    for (int i = 0; i < 3; ++i)
                    {
                        sum[i] += w[0] * at[0][i] + w[1] * at[1][i] + w[2] * at[2][i];
                        colour[i] += texel[size_t(i)];
                    }
                }
                if (lit == 0)
                    continue;
                for (int i = 0; i < 3; ++i)
                {
                    sum[i] = sum[i] / float(lit) + normal[i] * side * 5.0f; // before the wall it is on
                    colour[i] /= float(lit);
                }
                logic::addSpot(m_lamps, sum, 0.5f * twice * float(lit) / 13.0f, colour, 45.0f, 1200u);
            }
        };
        take(d.indices, d.whole ? d.cutIndices : 0u);
        take(d.away, 0u);
    }
    if (log && before != m_lamps.size() + m_grates.size())
        std::fprintf(stderr, "[living] block %d: %zu lamps, %zu grates\n", m_look.block, m_lamps.size(), m_grates.size());
    // The nearest, for who stands by them (the game's scene_fires.cpp).
    if (now % 8u != 1u)
        return;
    static std::vector<const logic::Spot *> near;
    near.clear();
    for (const logic::Spot &s : m_lamps)
        if (s.size > 12.0f && std::hypot(s.at[0] - eye[0], s.at[1] - eye[1], s.at[2] - eye[2]) < 1100.0f)
            near.push_back(&s);
    const auto far = [&](const logic::Spot *s) { return std::hypot(s->at[0] - eye[0], s->at[1] - eye[1], s->at[2] - eye[2]); };
    std::sort(near.begin(), near.end(), [&](const logic::Spot *a, const logic::Spot *b) { return far(a) < far(b); });
    const std::lock_guard<std::mutex> hold(g_lampsLock);
    g_lampsSeen.clear();
    for (size_t i = 0; i < near.size() && i < 24u; ++i)
        g_lampsSeen.push_back({{near[i]->at[0], near[i]->at[1], near[i]->at[2]}, near[i]->size, {near[i]->colour[0], near[i]->colour[1], near[i]->colour[2]}});
}

void Renderer::forgetGlows()
{
    m_lamps.clear();
    m_grates.clear();
    m_glowSeen.clear();
    std::fill(std::begin(m_touchShare), std::end(m_touchShare), 0.0f);
    m_airLightKnown = false;
    const std::lock_guard<std::mutex> hold(g_lampsLock);
    g_lampsSeen.clear();
}

// The light painted on the place, about: what gives none of its own is as bright.
void Renderer::placeLight(size_t last, Id depthTarget)
{
    if (m_airLightKnown && m_meshCounts.frames % 16u != 0u)
        return;
    double sum[3] = {};
    size_t count = 0u;
    for (size_t n = 0; n < last; n += 3u)
        if (const MeshDraw &d = m_frameMeshes[n]; d.scenery && d.hasModel && !d.palette && d.depthTarget == depthTarget && d.ownCount() > 8u)
            for (size_t k = 0; k < 8u; k += 4u)
            {
                const Vertex &v = d.own()[k];
                for (int i = 0; i < 3; ++i)
                    sum[i] += std::clamp(double(v.color[i]) / 128.0, 0.0, 1.6);
                ++count;
            }
    if (count == 0u)
        return;
    for (int i = 0; i < 3; ++i)
    {
        const float light = std::clamp(float(sum[i] / double(count)), 0.12f, 1.15f);
        m_airLight[i] = m_airLightKnown ? m_airLight[i] + (light - m_airLight[i]) * 0.2f : light;
        g_airLight[i].store(m_airLight[i], std::memory_order_relaxed);
    }
    m_airLightKnown = true;
}

void Renderer::livingFlyers(const float eye[3], double seconds, std::vector<logic::Flyer> &all)
{
    using namespace logic;
    const int level = m_look.living;
    const Mood &mood = moodOf(m_look.block);
    const uint32_t wanted = touchesNow(mood, level, m_look.hour);
    // From one place to the next the one's things go as the other's come.
    for (int i = 0; i < 32; ++i)
        m_touchShare[i] = std::clamp(m_touchShare[i] + (wanted >> i & 1u ? 1.0f : -1.0f) / 90.0f, 0.0f, 1.0f);
    const float most = livingMany(level) * std::clamp(lookTune(LookTune::Living), 0.0f, 2.0f);
    const auto share = [&](Touch t) {
        int bit = 0;
        while (!(uint32_t(t) >> bit & 1u))
            ++bit;
        return m_touchShare[bit] * most;
    };
    const float *const light = m_airLight, *const feet = m_look.feet;
    const bool open = m_look.hour.open;
    const auto ground = [&](float x, float z, float near, float &y) { return m_grassGround.standsAt(x, z, near, y); };
    const float wind = open ? 1.0f : 0.15f;
    static constexpr uint8_t kCrow[3] = {34, 32, 40}, kPigeon[3] = {138, 142, 158}, kDove[3] = {236, 234, 228}, kLizard[3] = {150, 118, 72}, kRat[3] = {82, 74, 70},
                             kSand[3] = {226, 192, 134};

    if (const float s = share(kGulls); s > 0.05f)
        birds(eye, m_lifeBase, seconds, 1.5f * s, all, {0.42f, 1.15f, {232, 234, 238}});
    if (const float s = share(kCrows); s > 0.05f)
    {
        birds(eye, m_lifeBase, seconds, 1.4f * s, all, {0.35f, 0.9f, {30, 28, 34}});
        flocks(eye, feet, seconds, 0.5f * s, kCrow, light, ground, all);
    }
    if (const float s = share(kPigeons); s > 0.05f)
        flocks(eye, feet, seconds, s, kPigeon, light, ground, all);
    if (const float s = share(kDoves); s > 0.05f)
        flocks(eye, feet, seconds, 0.9f * s, kDove, light, ground, all);
    if (const float s = share(kFish); s > 0.05f)
        fish(m_look.pools, eye, seconds, s, light, ground, all);
    if (const float s = share(kDragonflies); s > 0.05f)
        dragonflies(m_look.pools, eye, seconds, s, light, all);
    if (const float s = share(kLizards); s > 0.05f)
        scurriers(eye, feet, seconds, s, kLizard, 4.4f, light, ground, all);
    if (const float s = share(kRats); s > 0.05f)
        scurriers(eye, feet, seconds, 0.7f * s, kRat, 4.6f, light, ground, all);
    if (const float s = share(kBats); s > 0.05f)
        bats(feet, seconds, s, light, all);
    if (const float s = share(kDustDevils); s > 0.05f)
        dustDevils(eye, feet, seconds, s, kSand, light, ground, all);
    if (const float s = share(kSandfall); s > 0.05f)
        sandfalls(eye, feet, seconds, s, kSand, light, ground, all);
    if (const float s = share(kDrips); s > 0.05f)
        drips(eye, feet, seconds, s, light, ground, all);
    if (const float s = share(kWorkSparks); s > 0.05f)
        workSparks(eye, feet, seconds, s, all);
    // (No more of it where there is more of all else: a vent at every wall is a fog.)
    if (const float s = std::min(share(kSteam), 1.0f); s > 0.05f)
    {
        for (const Spot &g : m_grates)
            if (std::hypot(g.at[0] - eye[0], g.at[1] - eye[1], g.at[2] - eye[2]) < 1000.0f)
                if (const uint32_t which = spotHash(int32_t(std::lround(g.at[0])), int32_t(std::lround(g.at[2])), 5u); part(which, 0u) < 0.55f * s)
                    steam(g.at, which & 0xFFFFu, eye, seconds, s, open, light, m_look.glows, all);
        drains(feet, s, ground, [&](const float at[3], uint32_t which) { steam(at, which, eye, seconds, s, open, light, m_look.glows, all); });
    }
    if (const float s = share(kMoths); s > 0.05f)
        for (const Glow &g : m_look.glows)
            if (g.lamp && std::hypot(g.at[0] - eye[0], g.at[1] - eye[1], g.at[2] - eye[2]) < 420.0f)
            {
                float lit[3];
                lightAt(g.at, light, m_look.glows, lit);
                moths(g.at, uint32_t(int32_t(g.at[0]) * 31 + int32_t(g.at[2])) & 0xFFFFu, seconds, s, lit, all);
            }

    // What drifts all through the air. Dim, small and few: seen, not looked at.
    // (Dust half in the place's own light: all in its own it hung in the shade like little lamps.)
    const float dusty[3] = {0.35f + 0.55f * std::min(light[0], 1.0f), 0.35f + 0.55f * std::min(light[1], 1.0f), 0.35f + 0.55f * std::min(light[2], 1.0f)};
    if (const float s = share(kDust); s > 0.05f)
        adrift({40.0f, 4, 2, 0.50f, {1.5f, -1.2f, 1.0f}, 7.0f, 0.25f, 0.62f, 75.0f, 220.0f, {mood.dust[0], mood.dust[1], mood.dust[2]}, kMote, 1000u}, eye, feet[1], seconds, s, dusty, all);
    if (const float s = share(kPollen); s > 0.05f)
        adrift({45.0f, 4, 2, 0.50f, {4.0f * wind, 0.8f, 3.0f * wind}, 9.0f, 0.38f, 0.75f, 45.0f, 210.0f, {236, 240, 160}, kMote, 1010u}, eye, feet[1], seconds, s, light, all);
    if (const float s = share(kFluff); s > 0.05f)
        adrift({85.0f, 5, 2, 0.32f, {15.0f, 0.9f, 11.0f}, 14.0f, 1.30f, 0.85f, 60.0f, 420.0f, {250, 250, 244}, kMote, 1020u}, eye, feet[1], seconds, s, light, all);
    if (const float s = share(kSpray); s > 0.05f)
    {
        adrift({45.0f, 5, 2, 0.60f, {7.0f, -9.0f, 5.0f}, 8.0f, 0.34f, 0.75f, 40.0f, 230.0f, {232, 242, 248}, kMote, 1030u}, eye, feet[1], seconds, s, light, all);
        adrift({240.0f, 2, 1, 0.22f, {9.0f, -2.0f, 6.0f}, 20.0f, 40.0f, 0.13f, 110.0f, 470.0f, {214, 226, 232}, kPuff, 1035u}, eye, feet[1], seconds, s, light, all);
    }
    if (const float s = share(kEmbers); s > 0.05f)
        adrift({60.0f, 5, 2, 0.32f, {3.0f, 9.0f, 2.0f}, 12.0f, 0.42f, 0.95f, 95.0f, 300.0f, {255, 140, 52}, kSpark, 1040u, 0.7f}, eye, feet[1], seconds, s, kOwnLight, all);
    if (const float s = share(kSpores); s > 0.05f)
        adrift({56.0f, 5, 2, 0.32f, {4.0f * wind, 2.6f, 3.0f * wind}, 13.0f, 0.40f, 0.80f, 50.0f, 280.0f, {255, 92, 84}, kGlowing, 1050u, 0.5f}, eye, feet[1], seconds, s, kOwnLight, all);
    if (const float s = share(kGlowSpecks); s > 0.05f)
        adrift({66.0f, 5, 2, 0.32f, {0.7f, 0.5f, 0.4f}, 6.0f, 0.38f, 0.85f, 50.0f, 330.0f, {uint8_t(mood.dust[0]), uint8_t(mood.dust[1]), uint8_t(mood.dust[2])}, kGlowing, 1060u, 0.8f}, eye, feet[1], seconds, s, kOwnLight, all);
    if (const float s = share(kFireflies); s > 0.05f)
        adrift({75.0f, 6, 2, 0.45f, {0.0f, 0.0f, 0.0f}, 26.0f, 0.42f, 0.9f, 45.0f, 430.0f, {206, 255, 112}, kGlowing, 1070u, 1.0f, 4.0f, 60.0f}, eye, feet[1], seconds, s, kOwnLight, all);
    if (const float s = share(kPetals); s > 0.05f)
        adrift({72.0f, 5, 2, 0.36f, {13.0f, -11.0f, 10.0f}, 12.0f, 3.0f, 0.95f, 60.0f, 380.0f, {246, 190, 204}, kFallingLeaf, 1080u}, eye, feet[1], seconds, s, light, all);
    if (const float s = share(kPaper); s > 0.05f)
        adrift({190.0f, 3, 1, 0.34f, {34.0f, 0.0f, 25.0f}, 16.0f, 4.2f, 0.95f, 80.0f, 560.0f, {222, 216, 196}, kFallingLeaf, 1090u, 0.0f, 1.0f, 34.0f}, eye, feet[1], seconds, s, light, all);
    for (const Wisp &w : m_look.wisps)
        if (all.size() < kMostFlyers)
        {
            Flyer f{};
            std::copy_n(w.at, 3, f.at);
            f.size = 2.6f;
            f.strength = w.bright;
            for (int i = 0; i < 3; ++i)
                f.colour[i] = uint8_t(255.0f * kWispColour[i]);
            f.colour[3] = kGlowing;
            all.push_back(f);
        }
}

} // namespace dq8::gfx::native
