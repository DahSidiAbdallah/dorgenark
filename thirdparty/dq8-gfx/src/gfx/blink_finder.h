#pragma once
// Flicker found in the pictures themselves (Rogue Galaxy: added, for a report
// of flickering textures no run here shows): a spot that changes for one
// frame and is back in the next. It needs no cause, so it also finds what
// only one maker's graphics card does.
//
// It looks at tiny copies of the pictures shown, 64 x 36, each cell the
// average of what it covers. One blink may be the game's (a flash, a lamp); a
// place that blinks several times within two seconds is told.

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <algorithm>
#include <vector>

namespace dq8::gfx {

class BlinkFinder {
public:
    static constexpr int kWide = 64, kHigh = 36;
    static constexpr int kPlace = 8;                          // cells a side of a place: 8 x 5 of them
    static constexpr int kAcross = kWide / kPlace, kDown = (kHigh + kPlace - 1) / kPlace;
    static constexpr int kChange = 50;                        // of 255, there and back: under it, a map mark or an effect
    static constexpr int kBack = 6;                           // how near it must come back
    static constexpr int kCells = 3;                          // of a place's 64, or more
    static constexpr int kStill = 70;                         // percent of the picture as it was: the camera rests
    static constexpr int kShown = 2;                          // presents one picture may stay
    static constexpr int kApart = 60;                         // ms from one present to the next, at most
    static constexpr int kTimes = 4;                          // blinks ...
    static constexpr uint64_t kWithin = 120, kQuiet = 1800;   // ... within so many pictures; then not told again for so many

    struct Found {
        bool found = false;
        int across = 0, down = 0;  // the place, from the top left
        int times = 0, change = 0; // how often, and the largest change of 255
        bool whole = false;        // most of the picture at once
    };

    // `rgba`: kWide * kHigh * 4 bytes. `apart`: ms since the present before. Under some 16 a
    // second whatever moves is there and gone from one picture to the next, as a flicker is.
    Found push(const uint8_t *rgba, int apart = 16) {
        std::vector<uint8_t> now(rgba, rgba + size_t(kWide * kHigh * 4));
        Found told;
        ++m_count;
        m_slow = apart > kApart ? 2 : std::max(m_slow - 1, 0); // both steps, there and back
        // The same picture shown again (a game at 30 on a screen at 60): one frame of the game.
        if (now == m_last) {
            ++m_shown;
            return told;
        }
        const bool brief = m_shown <= kShown && m_slow == 0;
        m_shown = 1;
        if (brief && m_before.size() == now.size() && m_last.size() == now.size()) {
            // A turning camera takes pillars past a spot, there and gone: only a picture that is
            // otherwise as it was two frames ago tells a flicker from that.
            int same = 0;
            for (size_t at = 0; at < now.size(); at += 4u)
                same += std::abs(int(now[at]) - m_before[at]) <= kBack && std::abs(int(now[at + 1u]) - m_before[at + 1u]) <= kBack &&
                        std::abs(int(now[at + 2u]) - m_before[at + 2u]) <= kBack;
            const bool still = same * 100 >= kStill * kWide * kHigh;
            int places = 0;
            std::array<bool, kAcross * kDown> blinked{};
            std::array<int, kAcross * kDown> most{};
            for (int down = 0; down < kDown; ++down)
                for (int across = 0; across < kAcross; ++across) {
                    int cells = 0, largest = 0;
                    for (int y = down * kPlace; y < std::min((down + 1) * kPlace, kHigh); ++y)
                        for (int x = across * kPlace; x < (across + 1) * kPlace; ++x) {
                            const size_t at = size_t(y * kWide + x) * 4u;
                            int out = 0, back = 0;
                            for (size_t c = 0; c < 3u; ++c) {
                                const int a = m_before[at + c], b = m_last[at + c], d = now[at + c];
                                // There and back the same way.
                                out = std::max(out, std::min(std::abs(b - a), std::abs(b - d)));
                                back = std::max(back, std::abs(d - a));
                            }
                            if (out >= kChange && back <= kBack) {
                                ++cells;
                                largest = std::max(largest, out);
                            }
                        }
                    const size_t place = size_t(down * kAcross + across);
                    blinked[place] = still && cells >= kCells;
                    most[place] = largest;
                    places += blinked[place] ? 1 : 0;
                }
            // Most of the picture at once is a flash, told apart from its places: counted to each
            // of them, one would add up with whatever moves there.
            const bool whole = places * 2 > kAcross * kDown;
            const auto count = [&](Seen &seen) {
                std::erase_if(seen.at, [&](uint64_t at) { return at + kWithin < m_count; });
                seen.at.push_back(m_count);
                return int(seen.at.size());
            };
            const auto tell = [&](int across, int down, int times, int change) {
                if (times < kTimes || told.found || m_count < m_quietUntil)
                    return;
                told = {true, across, down, times, change, whole};
                m_quietUntil = m_count + kQuiet;
            };
            if (whole)
                tell(0, 0, count(m_wholeSeen), *std::max_element(most.begin(), most.end()));
            for (size_t place = 0; place < blinked.size() && !whole; ++place)
                if (blinked[place])
                    tell(int(place) % kAcross, int(place) / kAcross, count(m_seen[place]), most[place]);
        }
        m_before = std::move(m_last);
        m_last = std::move(now);
        return told;
    }

private:
    struct Seen {
        std::vector<uint64_t> at;
    };
    std::vector<uint8_t> m_before, m_last;
    std::array<Seen, kAcross * kDown> m_seen;
    Seen m_wholeSeen;
    uint64_t m_count = 0, m_quietUntil = 0;
    int m_shown = 0, m_slow = 0;
};

} // namespace dq8::gfx
