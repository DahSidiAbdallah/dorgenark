// The scene recording's small pieces (thirdparty/dq8-gfx/src/gfx/native/scene_record_logic.h).

#include "check.h"

#include "../thirdparty/dq8-gfx/src/gfx/native/scene_record_logic.h"

#include <cstring>
#include <string>
#include <vector>

using namespace dq8::gfx::record::logic;

TEST(record_pictures_every_fifteenth_frame)
{
    CHECK(pictureDue(0u));
    CHECK(!pictureDue(1u));
    CHECK(!pictureDue(14u));
    CHECK(pictureDue(15u));
    CHECK(pictureDue(900u));
}

TEST(record_hash_is_fnv1a_and_tells_bytes_apart)
{
    // FNV-1a 64 of "a" (replay.py's made-up recording hashes the same way).
    CHECK(hashBytes("a", 1) == 0xaf63dc4c8601ec8cull);
    const uint8_t one[4] = {1, 2, 3, 4}, other[4] = {1, 2, 3, 5};
    CHECK(hashBytes(one, 4) != hashBytes(other, 4));
    CHECK(hashBytes(one, 4) == hashBytes(one, 4));
}

TEST(record_shrink_step_keeps_pictures_at_most_640_wide)
{
    CHECK(shrinkStep(640u) == 1u);
    CHECK(shrinkStep(641u) == 2u);
    CHECK(shrinkStep(1280u) == 2u);
    CHECK(shrinkStep(3200u) == 5u);
    CHECK(3200u / shrinkStep(3200u) <= kPictureWidest);
}

TEST(record_shrink_averages_each_square)
{
    // 3x2 RGBA shrunk by 2: a 2x1 picture, the left square of four pixels, the right of two.
    const uint8_t in[3 * 2 * 4] = {0, 0, 0, 255, 100, 100, 100, 255, 10, 20, 30, 40,
                                   0, 0, 0, 255, 100, 100, 100, 255, 30, 40, 50, 60};
    uint32_t w = 0, h = 0;
    const std::vector<uint8_t> out = shrink(in, 3u, 2u, 2u, w, h);
    CHECK(w == 2u && h == 1u);
    CHECK(out[0] == 50u && out[3] == 255u);
    CHECK(out[4] == 20u && out[5] == 30u && out[6] == 40u && out[7] == 50u);
}

TEST(record_bmp_is_top_down_bgra)
{
    const uint8_t in[2 * 1 * 4] = {1, 2, 3, 4, 5, 6, 7, 8};
    const std::vector<uint8_t> file = bmp(in, 2u, 1u);
    CHECK(file.size() == 54u + 8u);
    CHECK(file[0] == 'B' && file[1] == 'M');
    int32_t height = 0;
    std::memcpy(&height, file.data() + 22, 4);
    CHECK(height == -1);
    CHECK(file[54] == 3u && file[55] == 2u && file[56] == 1u && file[57] == 4u);
}

TEST(record_numbers_are_json)
{
    std::string out;
    const float values[3] = {1.5f, 0.0f / 0.0f, 1.0f / 0.0f};
    numbers(out, values, 3);
    CHECK(out == "[1.5,0,0]");
    std::string h;
    hex(h, 0xabcull);
    CHECK(h == "\"0000000000000abc\"");
}
