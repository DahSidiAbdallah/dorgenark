#pragma once
// The water's mirror (Rogue Galaxy: added; native_meshes.cpp drawMirror): the scene as a level of
// water throws it back, drawn once more upside down under that level. No GPU here: the rules only,
// for the unit tests (tests/test_mirror.cpp).

#include <algorithm>
#include <cmath>

namespace dq8::gfx::native::logic
{
// How the picture is seen: the view's right, down and ahead in the world, where it looks from, the
// focal lengths and the middle in game pixels, and the picture's size.
struct MirrorEye
{
    float axes[9] = {};
    float at[3] = {};
    float focal[2] = {}, centre[2] = {}, size[2] = {};
};

// Where a level rectangle of water (x0, z0, x1, z1 at height y) lies in the picture: its share of
// it, 0 for none, and the box about it in game pixels. Cut to the picture's sides and to what is
// in front of the eye, so a sea that reaches behind the camera is measured as it shows.
inline float waterSeen(const MirrorEye &eye, const float rect[4], float y, float box[4])
{
    if (eye.at[1] < y + 1.0f || eye.size[0] <= 0.0f || eye.size[1] <= 0.0f)
        return 0.0f;
    float shape[16][3], cut[16][3];
    int count = 4;
    for (int i = 0; i < 4; ++i)
    {
        const float from[3] = {rect[i == 1 || i == 2 ? 2 : 0] - eye.at[0], y - eye.at[1], rect[i >= 2 ? 3 : 1] - eye.at[2]};
        for (int a = 0; a < 3; ++a)
            shape[i][a] = from[0] * eye.axes[a * 3] + from[1] * eye.axes[a * 3 + 1] + from[2] * eye.axes[a * 3 + 2];
    }
    const float planes[5][4] = {{0.0f, 0.0f, 1.0f, -5.0f},
                                {eye.focal[0], 0.0f, eye.centre[0], 0.0f},
                                {-eye.focal[0], 0.0f, eye.size[0] - eye.centre[0], 0.0f},
                                {0.0f, eye.focal[1], eye.centre[1], 0.0f},
                                {0.0f, -eye.focal[1], eye.size[1] - eye.centre[1], 0.0f}};
    for (const float *p : planes)
    {
        int kept = 0;
        for (int i = 0; i < count; ++i)
        {
            const float *a = shape[i], *b = shape[(i + 1) % count];
            const float da = p[0] * a[0] + p[1] * a[1] + p[2] * a[2] + p[3], db = p[0] * b[0] + p[1] * b[1] + p[2] * b[2] + p[3];
            if (da >= 0.0f)
                std::copy_n(a, 3, cut[kept++]);
            if ((da >= 0.0f) != (db >= 0.0f))
            {
                const float s = da / (da - db);
                for (int k = 0; k < 3; ++k)
                    cut[kept][k] = a[k] + (b[k] - a[k]) * s;
                ++kept;
            }
        }
        count = kept;
        if (count < 3)
            return 0.0f;
        std::copy_n(&cut[0][0], size_t(count) * 3u, &shape[0][0]);
    }
    box[0] = box[1] = 1.0e9f;
    box[2] = box[3] = -1.0e9f;
    float on[16][2], area = 0.0f;
    for (int i = 0; i < count; ++i)
        for (int k = 0; k < 2; ++k)
        {
            on[i][k] = eye.centre[k] + eye.focal[k] * shape[i][k] / shape[i][2];
            box[k] = std::min(box[k], on[i][k]);
            box[2 + k] = std::max(box[2 + k], on[i][k]);
        }
    for (int i = 0; i < count; ++i)
    {
        const float *a = on[i], *b = on[(i + 1) % count];
        area += a[0] * b[1] - b[0] * a[1];
    }
    return std::fabs(area) * 0.5f / (eye.size[0] * eye.size[1]);
}

// Whether what is seen at a height is the water of a level, for the waves laid over what it mirrors
// (scene_finish.frag showsWater does the same sum): not who stands before it, nor the pier.
// `distance`: how far it is seen from; the depth is coarser there.
inline bool isWater(float height, float level, float distance)
{
    const float above = height - level;
    return above < 2.0f + distance * 0.004f && above > -120.0f;
}

// A model's place (row vectors) upside down under a level: every point's height y becomes
// 2 * level - y, whatever the model turns or scales by.
inline void mirrored(const float model[16], float level, float out[16])
{
    std::copy_n(model, 16, out);
    for (int row = 0; row < 4; ++row)
        out[row * 4 + 1] = 2.0f * level * model[row * 4 + 3] - model[row * 4 + 1];
}

// Whether a ball meets a part of the camera's view (standing_logic.h's sphereInView asks for its
// centre or for all of it), and is big enough there to be seen in moving water: `least` of the
// picture's half width. `part`: left, bottom, right, top of it, -1 to 1 across the picture.
inline bool ballMeets(const float view[16], const float projection[16], const float middle[3], float radius, float least,
                      const float part[4])
{
    float at[4], on[4];
    for (int j = 0; j < 4; ++j)
        at[j] = middle[0] * view[j] + middle[1] * view[4 + j] + middle[2] * view[8 + j] + view[12 + j];
    for (int j = 0; j < 4; ++j)
        on[j] = at[0] * projection[j] + at[1] * projection[4 + j] + at[2] * projection[8 + j] + at[3] * projection[12 + j];
    if (on[3] < -radius)
        return false;
    const float x = radius * (std::fabs(projection[0]) + 1.0f), y = radius * (std::fabs(projection[5]) + 1.0f);
    if (x < least * on[3])
        return false;
    // About the eye, no side of the picture is on one side of it.
    if (on[3] < radius)
        return true;
    return on[0] + x > part[0] * on[3] - radius && on[0] - x < part[2] * on[3] + radius && on[1] + y > part[1] * on[3] - radius &&
           on[1] - y < part[3] * on[3] + radius;
}
} // namespace dq8::gfx::native::logic
