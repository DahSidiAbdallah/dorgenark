// The flicker catcher's eye (gfx/blink_finder.h), on made-up pictures.

#include "check.h"
#include "gfx/blink_finder.h"

using dq8::gfx::BlinkFinder;

namespace
{
std::vector<uint8_t> picture(int shade)
{
    return std::vector<uint8_t>(size_t(BlinkFinder::kWide * BlinkFinder::kHigh * 4), static_cast<uint8_t>(shade));
}
void box(std::vector<uint8_t> &to, int left, int top, int side, int shade)
{
    for (int y = top; y < top + side; ++y)
        for (int x = left; x < left + side; ++x)
            for (int c = 0; c < 3; ++c)
                to[size_t((y * BlinkFinder::kWide + x) * 4 + c)] = static_cast<uint8_t>(shade);
}
} // namespace

TEST(blink_tells_a_spot_that_keeps_blinking)
{
    BlinkFinder finder;
    int told = 0;
    BlinkFinder::Found last;
    for (int i = 0; i < 200; ++i)
    {
        std::vector<uint8_t> now = picture(100);
        if (i % 20 == 10)
            box(now, 18, 10, 4, 20);
        if (const auto found = finder.push(now.data()); found.found)
        {
            ++told;
            last = found;
        }
    }
    CHECK_EQ(told, 1); // then quiet for a while
    CHECK_EQ(last.across, 2);
    CHECK_EQ(last.down, 1);
    CHECK(!last.whole);
}

TEST(blink_leaves_what_moves_fades_or_flashes_once)
{
    BlinkFinder finder;
    for (int i = 0; i < 300; ++i)
    {
        std::vector<uint8_t> now = picture(60 + i % 100); // a fade, starting over
        box(now, i % 58, 12, 5, 250);                     // something bright crossing
        if (i == 150)
            now = picture(255); // one flash of the whole picture
        CHECK(!finder.push(now.data()).found);
    }
}

TEST(blink_leaves_a_lamp_that_stays_on_for_some_frames)
{
    BlinkFinder finder;
    for (int i = 0; i < 300; ++i)
    {
        std::vector<uint8_t> now = picture(60);
        if (i % 12 < 6)
            box(now, 30, 20, 4, 220);
        CHECK(!finder.push(now.data()).found);
    }
}

TEST(blink_is_found_when_each_picture_is_shown_twice)
{
    BlinkFinder finder;
    int told = 0;
    for (int i = 0; i < 200; ++i)
    {
        std::vector<uint8_t> now = picture(100);
        if (i % 20 == 10 || i % 20 == 11)
            box(now, 18, 10, 4, 20);
        told += finder.push(now.data()).found ? 1 : 0;
    }
    CHECK_EQ(told, 1);
}

TEST(blink_tells_a_picture_that_keeps_flashing)
{
    BlinkFinder finder;
    int told = 0;
    bool whole = false;
    for (int i = 0; i < 200; ++i)
    {
        const std::vector<uint8_t> now = picture(i % 20 == 10 ? 10 : 120);
        if (const auto found = finder.push(now.data()); found.found)
        {
            ++told;
            whole = found.whole;
        }
    }
    CHECK_EQ(told, 1);
    CHECK(whole);
}

TEST(blink_leaves_pillars_a_turning_camera_passes)
{
    BlinkFinder finder;
    for (int i = 0; i < 300; ++i)
    {
        // Pillars of unequal width and light, four cells a frame.
        std::vector<uint8_t> now = picture(90);
        for (int y = 0; y < BlinkFinder::kHigh; ++y)
            for (int x = 0; x < BlinkFinder::kWide; ++x)
            {
                const int place = x + i * 4, pillar = place / 6;
                const int shade = place % 6 < 2 + pillar % 3 ? 60 + (pillar * 37) % 120 : 90;
                for (int c = 0; c < 3; ++c)
                    now[size_t((y * BlinkFinder::kWide + x) * 4 + c)] = static_cast<uint8_t>(shade);
            }
        CHECK(!finder.push(now.data()).found);
    }
}

// The same blinks, by how far apart the pictures come: at 30 a second told, at 10 a second not
// (whatever moves is there and gone then); one long frame among them hides nothing.
TEST(blink_leaves_pictures_far_apart_in_time)
{
    const auto told = [](int apart, int longOnes) {
        BlinkFinder finder;
        int times = 0;
        for (int i = 0; i < 200; ++i)
        {
            std::vector<uint8_t> now = picture(100);
            if (i % 20 == 10)
                box(now, 18, 10, 4, 20);
            times += finder.push(now.data(), longOnes != 0 && i % longOnes == 0 ? 200 : apart).found ? 1 : 0;
        }
        return times;
    };
    CHECK_EQ(told(33, 0), 1);
    CHECK_EQ(told(100, 0), 0);
    CHECK_EQ(told(16, 60), 1);
}
