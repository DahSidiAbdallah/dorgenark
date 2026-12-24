// The surface pass's sums (thirdparty/dq8-gfx/src/gfx/native/surface_logic.h), which the
// shaders native_mesh.frag (DQ8_SURFACE), scene_ao.frag, scene_light.frag and
// scene_finish.frag repeat.

#include "check.h"

#include "../thirdparty/dq8-gfx/src/gfx/native/surface_logic.h"

#include <cmath>

using namespace dq8::gfx::native::logic;

namespace
{
SurfaceDraw solidWall()
{
    SurfaceDraw d;
    d.hasModel = d.camera = d.depthWrite = d.depthAttached = d.sameDepth = d.sameSize = true;
    return d;
}

// As the shaders store it: each of the two numbers in 8 bits.
void through8Bits(const float n[3], float out[3])
{
    float packed[2];
    octEncode(n, packed);
    for (float &p : packed)
        p = std::round(p * 255.0f) / 255.0f;
    octDecode(packed, out);
}

void unit(float x, float y, float z, float n[3])
{
    const float length = std::sqrt(x * x + y * y + z * z);
    n[0] = x / length;
    n[1] = y / length;
    n[2] = z / length;
}
} // namespace

TEST(surface_replays_only_solid_world_draws)
{
    CHECK(replays(solidWall()));
    SurfaceDraw d = solidWall();
    d.hasModel = false; // window space: the menus, a layer laid over the frame
    CHECK(!replays(d));
    d = solidWall();
    d.camera = false;
    CHECK(!replays(d));
    d = solidWall();
    d.depthWrite = false; // a glow or glass: no depth of its own to meet
    CHECK(!replays(d));
    d = solidWall();
    d.depthAttached = false;
    CHECK(!replays(d));
    d = solidWall();
    d.sameDepth = false;
    CHECK(!replays(d));
    d = solidWall();
    d.sameSize = false;
    CHECK(!replays(d));
    d = solidWall();
    d.map = true;
    CHECK(!replays(d));
    // A copy of its own target may have changed since: only if it discards nothing.
    d = solidWall();
    d.readsCopy = true;
    CHECK(!replays(d));
    d.solid = true;
    CHECK(replays(d));
}

TEST(surface_octahedral_round_trip_within_a_degree_and_a_half)
{
    float worst = 0.0f;
    for (int i = -12; i <= 12; ++i)
        for (int j = -12; j <= 12; ++j)
            for (int k = -12; k <= 12; ++k)
            {
                if (i == 0 && j == 0 && k == 0)
                    continue;
                float n[3], back[3];
                unit(float(i), float(j), float(k), n);
                through8Bits(n, back);
                worst = std::fmax(worst, degreesApart(n, back));
            }
    CHECK(worst < 1.5f);
    // The axes, both ways: 8 bits have no exact middle (0.5 is stored as 128 / 255), so even
    // straight up comes back a fraction of a degree off.
    const float axes[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    for (const auto &a : axes)
    {
        float back[3];
        through8Bits(a, back);
        CHECK(degreesApart(a, back) < 0.5f);
    }
}

TEST(surface_normal_is_the_triangles_own_and_faces_the_eye)
{
    // Flat ground 160 under the eye, 900 ahead: the place, and its steps across one pixel.
    const float place[3] = {0.0f, -160.0f, 900.0f};
    const float dx[3] = {1.4f, 0.0f, 0.0f}, dy[3] = {0.0f, 0.0f, -7.9f};
    float n[3];
    CHECK(facingNormal(dx, dy, place, n));
    const float up[3] = {0.0f, 1.0f, 0.0f};
    CHECK(degreesApart(n, up) < 0.01f);
    // The steps the other way round: still turned toward the eye.
    CHECK(facingNormal(dy, dx, place, n));
    CHECK(degreesApart(n, up) < 0.01f);
    // A wall seen edge on: no lean to tell, so the depth's normal is used.
    const float along[3] = {0.0f, 0.0f, 5.0f}, same[3] = {0.0f, 0.0f, 10.0f};
    CHECK(!facingNormal(along, same, place, n));
    // Stored and read back, the ground is still within 1.5 degrees of up (the 5 degree
    // check in the game is against the depth's normal, which is the rougher of the two).
    float back[3];
    CHECK(facingNormal(dx, dy, place, n));
    through8Bits(n, back);
    CHECK(degreesApart(back, up) < 1.5f);
}

TEST(surface_fog_factor_as_the_scene_applies_it)
{
    CHECK(fogFactor(false, 3.0f) == 1.0f); // no fog on the material
    CHECK(fogFactor(true, 255.0f) == 1.0f);
    CHECK(fogFactor(true, 0.0f) == 0.0f);
    CHECK(std::fabs(fogFactor(true, 128.7f) - 128.0f / 255.0f) < 1.0e-6f); // truncated, as the GS
    CHECK(fogFactor(true, -4.0f) == 0.0f);
    CHECK(fogFactor(true, 300.0f) == 1.0f);
}

TEST(surface_normal_in_the_view)
{
    // A camera looking north (+z) and level: right is +x, down is -y, ahead is +z.
    const float axes[9] = {1, 0, 0, 0, -1, 0, 0, 0, 1};
    const float up[3] = {0.0f, 1.0f, 0.0f}, east[3] = {1.0f, 0.0f, 0.0f};
    float v[3];
    inView(up, axes, v);
    CHECK(v[0] == 0.0f && v[1] == -1.0f && v[2] == 0.0f);
    inView(east, axes, v);
    CHECK(v[0] == 1.0f && v[1] == 0.0f && v[2] == 0.0f);
    // Turned a quarter to the east: what was ahead is now to the left.
    const float turned[9] = {0, 0, -1, 0, -1, 0, 1, 0, 0};
    const float north[3] = {0.0f, 0.0f, 1.0f};
    inView(north, turned, v);
    CHECK(v[0] == -1.0f && v[1] == 0.0f && v[2] == 0.0f);
}

TEST(surface_fog_comes_off_and_goes_back)
{
    // What the game drew: c = f * surface + (1 - f) * fog.
    const float fog = 0.7f, surface = 0.3f;
    for (float f : {1.0f, 0.75f, 0.4f, 0.1f})
    {
        const float c = f * surface + (1.0f - f) * fog;
        CHECK(std::fabs(unfogged(c, fog, f) - surface) < 1.0e-5f);
        // No effect: the same picture.
        CHECK(std::fabs(refogged(c, surface, surface, f) - c) < 1.0e-6f);
        // A shade of half on the surface: under the fog again, as the game would have drawn it.
        const float shaded = refogged(c, surface, surface * 0.5f, f);
        CHECK(std::fabs(shaded - (f * surface * 0.5f + (1.0f - f) * fog)) < 1.0e-5f);
        // The occlusion the same way.
        CHECK(std::fabs(darkenedUnderFog(c, fog, f, 0.5f) - shaded) < 1.0e-5f);
    }
}

TEST(surface_fog_undo_stays_in_range)
{
    // Thick fog: the surface is clamped, and the effect is all but gone under the fog.
    CHECK(unfogged(1.0f, 0.0f, 0.001f) == 1.0f);
    CHECK(unfogged(0.0f, 1.0f, 0.5f) == 0.0f);
    const float f = 1.0f / 255.0f, c = 0.7f;
    CHECK(std::fabs(refogged(c, unfogged(c, 0.7f, f), 0.0f, f) - c) < 0.01f);
}

TEST(surface_fog_colour_is_known_only_when_draws_agree)
{
    FogColour none;
    CHECK(!none.usable());
    FogColour one;
    const float grey[3] = {0.5f, 0.5f, 0.5f}, nearly[3] = {0.5f + 1.0f / 255.0f, 0.5f, 0.5f}, red[3] = {0.8f, 0.2f, 0.2f};
    one.see(grey);
    one.see(nearly);
    CHECK(one.usable());
    one.see(red);
    CHECK(!one.usable());
}

// A leaf the game has faded out before the camera takes no shade; a wall and a light do as before.
TEST(surface_faded_out_is_seen_through)
{
    CHECK(faint(true, 0u));
    CHECK(faint(true, 63u));
    CHECK(!faint(true, 64u));
    CHECK(!faint(false, 0u)); // solid whatever its alpha says
}

// Someone fading in, in a picture of their own: as faint as the picture is laid (scene 13046).
TEST(surface_faded_layer_is_seen_through)
{
    LaidOver laid; // last to first; 1 the scene, 11 the picture
    CHECK_EQ(laid.before(23u, 1u, 128u), 128u); // the scene copied whole
    CHECK_EQ(laid.before(1u, 11u, 128u), 128u); // the second one, whole
    CHECK_EQ(laid.before(11u, 0u, 128u), 128u);
    CHECK_EQ(laid.before(1u, 11u, 11u), 128u); // the first one, hardly
    CHECK_EQ(laid.before(1u, 11u, 5u), 128u);  // twice: the most counts
    CHECK_EQ(laid.before(11u, 0u, 128u), 11u);
    CHECK_EQ(laid.before(11u, 0u, 128u), 11u);
    CHECK_EQ(laid.before(1u, 0u, 128u), 128u); // the scene's own
    CHECK_EQ(laid.before(5u, 0u, 128u), 128u); // never laid: as before
}

// A transporter's beam goes out: a small copy of the scene is laid back over it, hardly to be seen.
// The whole scene was taken for someone fading, and lost its shadows for a moment.
TEST(surface_scene_with_its_own_glow_is_not_faded)
{
    LaidOver laid; // last to first; 1 the scene, 7 and 8 the glow's pictures, 11 a person's
    CHECK_EQ(laid.before(23u, 1u, 128u), 128u);
    CHECK_EQ(laid.before(1u, 8u, 6u), 128u); // the glow, over the scene
    CHECK_EQ(laid.before(8u, 7u, 128u), 6u);
    CHECK_EQ(laid.before(7u, 1u, 128u), 6u); // from the scene
    CHECK_EQ(laid.before(1u, 0u, 128u), 128u);
    CHECK_EQ(laid.before(1u, 11u, 9u), 128u); // someone fading under it still is
    CHECK_EQ(laid.before(11u, 0u, 128u), 9u);
    LaidOver shown; // the scene shown as it is, never read whole
    CHECK_EQ(shown.before(1u, 7u, 6u), 128u);
    CHECK_EQ(shown.before(7u, 1u, 128u), 6u);
    CHECK_EQ(shown.before(1u, 0u, 128u), 128u);
}
