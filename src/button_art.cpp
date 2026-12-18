#include "button_art.h"
#include "button_glyphs_logic.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <map>
#include <utility>

namespace rg::buttons::art
{
namespace
{

// Letters two pixels thick: the face buttons' 8 rows high, the plates' 10.
const char *const kFaceA[] = {"..XXXX..", ".XXXXXX.", "XXX..XXX", "XX....XX",
                              "XXXXXXXX", "XXXXXXXX", "XX....XX", "XX....XX"};
const char *const kFaceB[] = {"XXXXXX.", "XX...XX", "XX...XX", "XXXXXX.",
                              "XXXXXXX", "XX...XX", "XX...XX", "XXXXXX."};
const char *const kFaceX[] = {"XX....XX", "XXX..XXX", ".XXXXXX.", "..XXXX..",
                              "..XXXX..", ".XXXXXX.", "XXX..XXX", "XX....XX"};
const char *const kFaceY[] = {"XX....XX", "XXX..XXX", ".XXXXXX.", "..XXXX..",
                              "...XX...", "...XX...", "...XX...", "...XX..."};
// An Xbox pad's Menu button: three bars.
const char *const kFaceMenu[] = {"XXXXXXXX", "XXXXXXXX", "........", "XXXXXXXX",
                                 "XXXXXXXX", "........", "XXXXXXXX", "XXXXXXXX"};
constexpr int kFaceRows = 8;
const char *const kTallL[] = {"XX....", "XX....", "XX....", "XX....", "XX....",
                              "XX....", "XX....", "XX....", "XXXXXX", "XXXXXX"};
const char *const kTallR[] = {"XXXXXX.", "XXXXXXX", "XX...XX", "XX...XX", "XXXXXXX",
                              "XXXXXX.", "XX.XX..", "XX..XX.", "XX...XX", "XX...XX"};
const char *const kTallB[] = {"XXXXXX.", "XXXXXXX", "XX...XX", "XX...XX", "XXXXXX.",
                              "XXXXXXX", "XX...XX", "XX...XX", "XXXXXXX", "XXXXXX."};
const char *const kTallT[] = {"XXXXXXXX", "XXXXXXXX", "...XX...", "...XX...", "...XX...",
                              "...XX...", "...XX...", "...XX...", "...XX...", "...XX..."};
constexpr int kTallRows = 10;
constexpr int kPlateGap = 3;

// The keys' letters, 5x7 and 3x5, A to Z, 0 to 9 and ?.
constexpr char kKeyChars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789?";
const char *const kLarge[][7] = {
    {".XXX.", "X...X", "X...X", "XXXXX", "X...X", "X...X", "X...X"}, // A
    {"XXXX.", "X...X", "X...X", "XXXX.", "X...X", "X...X", "XXXX."}, // B
    {".XXX.", "X...X", "X....", "X....", "X....", "X...X", ".XXX."}, // C
    {"XXXX.", "X...X", "X...X", "X...X", "X...X", "X...X", "XXXX."}, // D
    {"XXXXX", "X....", "X....", "XXXX.", "X....", "X....", "XXXXX"}, // E
    {"XXXXX", "X....", "X....", "XXXX.", "X....", "X....", "X...."}, // F
    {".XXX.", "X...X", "X....", "X.XXX", "X...X", "X...X", ".XXXX"}, // G
    {"X...X", "X...X", "X...X", "XXXXX", "X...X", "X...X", "X...X"}, // H
    {".XXX.", "..X..", "..X..", "..X..", "..X..", "..X..", ".XXX."}, // I
    {"..XXX", "...X.", "...X.", "...X.", "...X.", "X..X.", ".XX.."}, // J
    {"X...X", "X..X.", "X.X..", "XX...", "X.X..", "X..X.", "X...X"}, // K
    {"X....", "X....", "X....", "X....", "X....", "X....", "XXXXX"}, // L
    {"X...X", "XX.XX", "X.X.X", "X.X.X", "X...X", "X...X", "X...X"}, // M
    {"X...X", "X...X", "XX..X", "X.X.X", "X..XX", "X...X", "X...X"}, // N
    {".XXX.", "X...X", "X...X", "X...X", "X...X", "X...X", ".XXX."}, // O
    {"XXXX.", "X...X", "X...X", "XXXX.", "X....", "X....", "X...."}, // P
    {".XXX.", "X...X", "X...X", "X...X", "X.X.X", "X..X.", ".XX.X"}, // Q
    {"XXXX.", "X...X", "X...X", "XXXX.", "X.X..", "X..X.", "X...X"}, // R
    {".XXXX", "X....", "X....", ".XXX.", "....X", "....X", "XXXX."}, // S
    {"XXXXX", "..X..", "..X..", "..X..", "..X..", "..X..", "..X.."}, // T
    {"X...X", "X...X", "X...X", "X...X", "X...X", "X...X", ".XXX."}, // U
    {"X...X", "X...X", "X...X", "X...X", "X...X", ".X.X.", "..X.."}, // V
    {"X...X", "X...X", "X...X", "X.X.X", "X.X.X", "X.X.X", ".X.X."}, // W
    {"X...X", "X...X", ".X.X.", "..X..", ".X.X.", "X...X", "X...X"}, // X
    {"X...X", "X...X", ".X.X.", "..X..", "..X..", "..X..", "..X.."}, // Y
    {"XXXXX", "....X", "...X.", "..X..", ".X...", "X....", "XXXXX"}, // Z
    {".XXX.", "X...X", "X..XX", "X.X.X", "XX..X", "X...X", ".XXX."}, // 0
    {"..X..", ".XX..", "..X..", "..X..", "..X..", "..X..", ".XXX."}, // 1
    {".XXX.", "X...X", "....X", "...X.", "..X..", ".X...", "XXXXX"}, // 2
    {"XXXXX", "...X.", "..X..", "...X.", "....X", "X...X", ".XXX."}, // 3
    {"...X.", "..XX.", ".X.X.", "X..X.", "XXXXX", "...X.", "...X."}, // 4
    {"XXXXX", "X....", "XXXX.", "....X", "....X", "X...X", ".XXX."}, // 5
    {"..XX.", ".X...", "X....", "XXXX.", "X...X", "X...X", ".XXX."}, // 6
    {"XXXXX", "....X", "...X.", "..X..", ".X...", ".X...", ".X..."}, // 7
    {".XXX.", "X...X", "X...X", ".XXX.", "X...X", "X...X", ".XXX."}, // 8
    {".XXX.", "X...X", "X...X", ".XXXX", "....X", "...X.", ".XX.."}, // 9
    {".XXX.", "X...X", "....X", "...X.", "..X..", ".....", "..X.."}, // ?
};
const char *const kSmall[][5] = {
    {".X.", "X.X", "XXX", "X.X", "X.X"}, // A
    {"XX.", "X.X", "XX.", "X.X", "XX."}, // B
    {".XX", "X..", "X..", "X..", ".XX"}, // C
    {"XX.", "X.X", "X.X", "X.X", "XX."}, // D
    {"XXX", "X..", "XX.", "X..", "XXX"}, // E
    {"XXX", "X..", "XX.", "X..", "X.."}, // F
    {".XX", "X..", "X.X", "X.X", ".XX"}, // G
    {"X.X", "X.X", "XXX", "X.X", "X.X"}, // H
    {"XXX", ".X.", ".X.", ".X.", "XXX"}, // I
    {"..X", "..X", "..X", "X.X", ".X."}, // J
    {"X.X", "X.X", "XX.", "X.X", "X.X"}, // K
    {"X..", "X..", "X..", "X..", "XXX"}, // L
    {"X.X", "XXX", "XXX", "X.X", "X.X"}, // M
    {"XX.", "X.X", "X.X", "X.X", "X.X"}, // N
    {".X.", "X.X", "X.X", "X.X", ".X."}, // O
    {"XX.", "X.X", "XX.", "X..", "X.."}, // P
    {".X.", "X.X", "X.X", "XX.", ".XX"}, // Q
    {"XX.", "X.X", "XX.", "X.X", "X.X"}, // R
    {".XX", "X..", ".X.", "..X", "XX."}, // S
    {"XXX", ".X.", ".X.", ".X.", ".X."}, // T
    {"X.X", "X.X", "X.X", "X.X", "XXX"}, // U
    {"X.X", "X.X", "X.X", "X.X", ".X."}, // V
    {"X.X", "X.X", "XXX", "XXX", "X.X"}, // W
    {"X.X", "X.X", ".X.", "X.X", "X.X"}, // X
    {"X.X", "X.X", ".X.", ".X.", ".X."}, // Y
    {"XXX", "..X", ".X.", "X..", "XXX"}, // Z
    {"XXX", "X.X", "X.X", "X.X", "XXX"}, // 0
    {".X.", "XX.", ".X.", ".X.", "XXX"}, // 1
    {"XX.", "..X", ".X.", "X..", "XXX"}, // 2
    {"XX.", "..X", ".X.", "..X", "XX."}, // 3
    {"X.X", "X.X", "XXX", "..X", "..X"}, // 4
    {"XXX", "X..", "XX.", "..X", "XX."}, // 5
    {".XX", "X..", "XXX", "X.X", "XXX"}, // 6
    {"XXX", "..X", ".X.", ".X.", ".X."}, // 7
    {"XXX", "X.X", "XXX", "X.X", "XXX"}, // 8
    {"XXX", "X.X", "XXX", "..X", "XX."}, // 9
    {"XX.", "..X", ".X.", "...", ".X."}, // ?
};

// The keys' pictures on a keycap: the space bar, the arrows (the mouse is
// drawn whole, src/button_glyphs.cpp).
const char *const kSpace[] = {"X.........X", "X.........X", "X.........X", "XXXXXXXXXXX"};
const char *const kUp[] = {"...X...", "..XXX..", ".XXXXX.", "XXXXXXX", "..XXX..", "..XXX..", "..XXX.."};
const char *const kDown[] = {"..XXX..", "..XXX..", "..XXX..", "XXXXXXX", ".XXXXX.", "..XXX..", "...X..."};
const char *const kLeft[] = {"...X...", "..XX...", ".XXXXXX", "XXXXXXX", ".XXXXXX", "..XX...", "...X..."};
const char *const kRight[] = {"...X...", "...XX..", "XXXXXX.", "XXXXXXX", "XXXXXX.", "...XX..", "...X..."};

constexpr Rgb kGreen{110, 204, 104};
constexpr Rgb kRed{232, 92, 80};
constexpr Rgb kBlue{84, 148, 244};
constexpr Rgb kYellow{244, 204, 76};

bool on(const Bitmap &letter, int x, int y)
{
    return letter.rows && x >= 0 && y >= 0 && x < letter.width() && y < letter.count && letter.rows[y][x] == 'X';
}

// The first letter of a plate's two, and the second.
char plateChar(Glyph glyph, bool second)
{
    if (!second)
    {
        return glyph == Glyph::LB || glyph == Glyph::LT ? 'L' : 'R';
    }
    return glyph == Glyph::LB || glyph == Glyph::RB ? 'B' : 'T';
}

char faceChar(Glyph glyph)
{
    switch (glyph)
    {
    case Glyph::A:
        return 'A';
    case Glyph::B:
        return 'B';
    case Glyph::X:
        return 'X';
    case Glyph::Y:
        return 'Y';
    case Glyph::Menu:
        return '=';
    default:
        return 0;
    }
}

// The region as handed over, read in its cell's texels.
struct View
{
    const uint8_t *rgba;
    int width, height;
    // The cell's corner in the region's texels.
    int offsetX, offsetY;

    const uint8_t *at(int cellX, int cellY) const
    {
        const int x = cellX + offsetX, y = cellY + offsetY;
        if (x < 0 || y < 0 || x >= width || y >= height)
        {
            return nullptr;
        }
        const uint8_t *texel = rgba + (size_t(y) * width + x) * 4u;
        return texel[3] != 0u ? texel : nullptr;
    }
};

bool same(const uint8_t *a, const uint8_t *b)
{
    return a && b && a[0] == b[0] && a[1] == b[1] && a[2] == b[2];
}

long distance2(const uint8_t *texel, Rgb rgb)
{
    const long dr = texel[0] - rgb.r, dg = texel[1] - rgb.g, db = texel[2] - rgb.b;
    return dr * dr + dg * dg + db * db;
}

// Whether the texels in the cell that `letterAt` says are a letter's are
// all one colour, near `colour`, and no other texel of the cell inside
// [x0, x1) by [y0, y1) is: as button_glyphs.cpp stamps them, one palette
// index for all.
template <typename LetterAt>
bool letterShown(const View &view, int cellWidth, int cellHeight, LetterAt letterAt, Rgb colour, int x0, int y0,
                 int x1, int y1)
{
    const uint8_t *seen = nullptr;
    for (int y = 0; y < cellHeight; ++y)
    {
        for (int x = 0; x < cellWidth; ++x)
        {
            if (!letterAt(x, y))
            {
                continue;
            }
            const uint8_t *texel = view.at(x, y);
            if (!texel || (seen && !same(texel, seen)))
            {
                return false;
            }
            seen = texel;
        }
    }
    constexpr long kNear = 60L * 60L;
    if (!seen || distance2(seen, colour) > kNear)
    {
        return false;
    }
    for (int y = y0; y < y1; ++y)
    {
        for (int x = x0; x < x1; ++x)
        {
            if (!letterAt(x, y) && same(view.at(x, y), seen))
            {
                return false;
            }
        }
    }
    return true;
}

struct Vec
{
    float x, y;
};

// A letter's strokes: the lines a round pen of its weight runs along.
using Strokes = std::vector<std::pair<Vec, Vec>>;

void arc(Strokes &strokes, Vec centre, float radius, float from, float to)
{
    constexpr int kSteps = 12;
    Vec previous{centre.x + radius * std::cos(from), centre.y + radius * std::sin(from)};
    for (int i = 1; i <= kSteps; ++i)
    {
        const float angle = from + (to - from) * float(i) / float(kSteps);
        const Vec next{centre.x + radius * std::cos(angle), centre.y + radius * std::sin(angle)};
        strokes.push_back({previous, next});
        previous = next;
    }
}

// A bowl off the stem at `stem`: along `top` to `reach`, round to
// `bottom` (y grows down) and back.
void bowl(Strokes &strokes, float stem, float top, float bottom, float reach)
{
    constexpr float kHalfTurn = 3.14159265f / 2.0f;
    const float radius = (bottom - top) / 2.0f;
    strokes.push_back({{stem, top}, {reach, top}});
    arc(strokes, {reach, top + radius}, radius, -kHalfTurn, kHalfTurn);
    strokes.push_back({{reach, bottom}, {stem, bottom}});
}

// The strokes of `letter` in a box `width` by `height` texels at (x0, y0),
// for a pen `pen` texels wide: the letters the PS2-sized picture has, as
// lines.
Strokes letterStrokes(char letter, float x0, float y0, float width, float height, float pen)
{
    Strokes strokes;
    const float e = pen / 2.0f;
    const auto at = [&](float x, float y) { return Vec{x0 + x, y0 + y}; };
    const float right = width - e, bottom = height - e, middle = width / 2.0f;
    const auto line = [&](Vec a, Vec b) { strokes.push_back({a, b}); };
    switch (letter)
    {
    case 'A': {
        const Vec apex = at(middle, e);
        line(apex, at(e, bottom));
        line(apex, at(right, bottom));
        const float barY = e + (bottom - e) * 0.68f;
        const float along = (barY - e) / (bottom - e);
        line(at(middle - (middle - e) * along, barY), at(middle + (right - middle) * along, barY));
        break;
    }
    case 'B': {
        line(at(e, e), at(e, bottom));
        const float waist = height / 2.0f;
        const float upper = (waist - e) / 2.0f, lower = (bottom - waist) / 2.0f;
        bowl(strokes, x0 + e, y0 + e, y0 + waist, x0 + width - 0.9f - upper - e);
        bowl(strokes, x0 + e, y0 + waist, y0 + bottom, x0 + width - 0.45f - lower - e);
        break;
    }
    case 'R': {
        line(at(e, e), at(e, bottom));
        const float waist = height * 0.52f;
        const float radius = (waist - e) / 2.0f;
        bowl(strokes, x0 + e, y0 + e, y0 + waist, x0 + width - 0.45f - radius - e);
        line(at(width * 0.43f, waist), at(right, bottom));
        break;
    }
    case 'X':
        line(at(e, e), at(right, bottom));
        line(at(right, e), at(e, bottom));
        break;
    case '=':
        // Menu's three bars.
        for (const float y : {e, height / 2.0f, bottom})
        {
            line(at(e, y), at(right, y));
        }
        break;
    case 'Y': {
        const Vec fork = at(middle, height * 0.54f);
        line(at(e, e), fork);
        line(at(right, e), fork);
        line(fork, at(middle, bottom));
        break;
    }
    case 'L':
        line(at(e, e), at(e, bottom));
        line(at(e, bottom), at(right, bottom));
        break;
    case 'T':
        line(at(e, e), at(right, e));
        line(at(middle, e), at(middle, bottom));
        break;
    default:
        break;
    }
    return strokes;
}

// Every letter and digit as lines in a box of 0-8 by 0-8: pairs of digits, x then y,
// each group a line from point to point.
const char *keyLines(char letter)
{
    switch (letter)
    {
    case 'A': return "084088 2565";
    case 'B': return "0008 006071736404 6485877808";
    case 'C': return "8170100107187887";
    case 'D': return "0008 006082866808";
    case 'E': return "80000888 0464";
    case 'F': return "800008 0464";
    case 'G': return "81701001071878878454";
    case 'H': return "0008 8088 0484";
    case 'I': return "2060 4048 2868";
    case 'J': return "7076582806";
    case 'K': return "0008 800488";
    case 'L': return "000888";
    case 'M': return "0800448088";
    case 'N': return "08008880";
    case 'O': case '0': return "107081877818070110";
    case 'P': return "0008 007081837404";
    case 'Q': return "107081877818070110 5688";
    case 'R': return "0008 007081837404 3488";
    case 'S': return "817010010314748587781807";
    case 'T': return "0080 4048";
    case 'U': return "000718788780";
    case 'V': return "004880";
    case 'W': return "0028436880";
    case 'X': return "0088 8008";
    case '=': return "0181 0484 0787";
    case 'Y': return "0044 8044 4448";
    case 'Z': return "00800888";
    case '1': return "214048 2868";
    case '2': return "01107081830888";
    case '3': return "01107081837434 748587781807";
    case '4': return "68600585";
    case '5': return "800004748587781807";
    case '6': return "70100107187887857404";
    case '7': return "008038";
    case '8': return "107081877818070110 0484";
    case '9': return "84140301107081877818";
    default: return "";
    }
}

void keyLetterStrokes(Strokes &strokes, char letter, float x0, float y0, float width, float height, float pen)
{
    const float e = pen / 2.0f;
    const auto point = [&](char x, char y) {
        return Vec{x0 + e + (width - pen) * float(x - '0') / 8.0f, y0 + e + (height - pen) * float(y - '0') / 8.0f};
    };
    const char *at = keyLines(letter);
    while (*at)
    {
        Vec previous = point(at[0], at[1]);
        at += 2;
        while (*at && *at != ' ')
        {
            const Vec next = point(at[0], at[1]);
            strokes.push_back({previous, next});
            previous = next;
            at += 2;
        }
        if (*at == ' ')
        {
            ++at;
        }
    }
}

float distanceTo(const Strokes &strokes, Vec p)
{
    float best = 1e9f;
    for (const auto &[a, b] : strokes)
    {
        const float dx = b.x - a.x, dy = b.y - a.y;
        const float length2 = dx * dx + dy * dy;
        float t = length2 > 0.0f ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / length2 : 0.0f;
        t = std::clamp(t, 0.0f, 1.0f);
        const float ex = a.x + t * dx - p.x, ey = a.y + t * dy - p.y;
        best = std::min(best, ex * ex + ey * ey);
    }
    return std::sqrt(best);
}

struct Colour
{
    float r = 0.0f, g = 0.0f, b = 0.0f;
};

Colour colourOf(const uint8_t *texel)
{
    return {float(texel[0]), float(texel[1]), float(texel[2])};
}

Colour colourOf(Rgb rgb)
{
    return {float(rgb.r), float(rgb.g), float(rgb.b)};
}

Colour mix(Colour a, Colour b, float t)
{
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

// How much of an output pixel a shape covers that reaches `inside` texels
// past it: a pixel's width of ramp.
float cover(float inside, uint32_t scale)
{
    return std::clamp(inside * float(scale) + 0.5f, 0.0f, 1.0f);
}

// A letter (its strokes) over the button: its edge a texel past its pen,
// then the letter.
Colour letterOver(Colour base, const Strokes &strokes, Vec p, float pen, Rgb colour, Rgb edge, uint32_t scale)
{
    const float d = distanceTo(strokes, p);
    base = mix(base, colourOf(edge), cover(pen / 2.0f + 1.0f - d, scale));
    return mix(base, colourOf(colour), cover(pen / 2.0f - d, scale));
}

// The key's label, centred in its cell, and the pen it is drawn with.
struct KeyText
{
    Strokes strokes;
    float pen = 2.0f;
};

KeyText keyText(const char *label, int cellWidth, int cellHeight)
{
    KeyText text;
    const int count = int(std::strlen(label));
    if (count == 0)
    {
        return text;
    }
    const bool plate = cellWidth > cellHeight;
    const float letterWidth = count == 1 ? 8.0f : count == 2 ? (plate ? 7.0f : 6.0f) : (plate ? 6.0f : 4.6f);
    const float letterHeight = count == 1 ? 10.0f : plate ? 10.0f : 8.0f;
    const float gap = count == 1 ? 0.0f : 1.4f;
    text.pen = count == 1 ? 2.0f : plate ? 1.7f : 1.3f;
    const float whole = letterWidth * float(count) + gap * float(count - 1);
    float x = (float(cellWidth) - whole) / 2.0f;
    const float y = (float(cellHeight) - letterHeight) / 2.0f;
    for (int i = 0; i < count; ++i)
    {
        keyLetterStrokes(text.strokes, label[i], x, y, letterWidth, letterHeight, text.pen);
        x += letterWidth + gap;
    }
    return text;
}

constexpr float kKeyMargin = 1.0f;
constexpr float kKeyRound = 3.0f;

// How far inside the key's cap a point is (negative outside).
float insideKey(Vec p, int width, int height)
{
    const float cx = float(width) / 2.0f, cy = float(height) / 2.0f;
    const float qx = std::abs(p.x - cx) - (cx - kKeyMargin - kKeyRound);
    const float qy = std::abs(p.y - cy) - (cy - kKeyMargin - kKeyRound);
    const float outside = std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f);
    return kKeyRound - outside;
}

bool drawKey(const View &view, int cellWidth, int cellHeight, const char *label, uint32_t scale, uint8_t opaque,
             std::vector<uint8_t> &out)
{
    const KeyText text = keyText(label, cellWidth, cellHeight);
    const int outWidth = view.width * int(scale), outHeight = view.height * int(scale);
    for (int j = 0; j < outHeight; ++j)
    {
        for (int i = 0; i < outWidth; ++i)
        {
            const Vec p{(float(i) + 0.5f) / float(scale) - float(view.offsetX),
                        (float(j) + 0.5f) / float(scale) - float(view.offsetY)};
            const float inside = insideKey(p, cellWidth, cellHeight);
            const float alpha = cover(inside, scale);
            if (alpha <= 0.0f)
            {
                continue;
            }
            Colour colour = mix(colourOf(kKeyOutline), colourOf(kKeyBevel), cover(inside - 1.0f, scale));
            colour = mix(colour, colourOf(kKeyFace), cover(inside - 2.0f, scale));
            colour = letterOver(colour, text.strokes, p, text.pen, kPlateWhite, kPlateEdge, scale);
            uint8_t *pixel = &out[(size_t(j) * outWidth + i) * 4u];
            pixel[0] = uint8_t(colour.r + 0.5f);
            pixel[1] = uint8_t(colour.g + 0.5f);
            pixel[2] = uint8_t(colour.b + 0.5f);
            pixel[3] = uint8_t(float(opaque) * alpha + 0.5f);
        }
    }
    return true;
}

std::atomic<uint32_t> g_keyLabels[kButtons];
// A prompt was drawn into a region, or asked about (takePromptDrawn).
std::atomic<bool> g_promptDrawn{false};

// The most common colour of the cell's texels that `keep` accepts.
template <typename Keep>
const uint8_t *commonest(const View &view, int cellWidth, int cellHeight, Keep keep)
{
    std::map<uint32_t, std::pair<int, const uint8_t *>> counts;
    for (int y = 0; y < cellHeight; ++y)
    {
        for (int x = 0; x < cellWidth; ++x)
        {
            const uint8_t *texel = view.at(x, y);
            if (texel && keep(x, y))
            {
                auto &count = counts[uint32_t(texel[0]) << 16 | uint32_t(texel[1]) << 8 | texel[2]];
                ++count.first;
                count.second = texel;
            }
        }
    }
    const uint8_t *best = nullptr;
    int bestCount = 0;
    for (const auto &[rgb, count] : counts)
    {
        if (count.first > bestCount)
        {
            bestCount = count.first;
            best = count.second;
        }
    }
    return best;
}

// The face buttons' circle, about the cell's middle: its black outline a
// texel wide out to 9.9 texels (the area of the PS2's), a bevel lit from
// above inside it, and the button's face inside 7.6, where
// button_glyphs.cpp clears the PlayStation's symbol.
constexpr float kFaceCentre = 11.0f;
constexpr float kFaceOuter = 9.9f;
constexpr float kFaceOutline = 8.95f;
constexpr float kFaceInner = 7.6f;
constexpr int kBevelSteps = 32;
constexpr float kFacePen = 1.8f;

bool drawFace(const View &view, uint32_t scale, uint8_t opaque, std::vector<uint8_t> &out)
{
    Glyph shown = Glyph::PlayStation;
    for (const Glyph glyph : {Glyph::A, Glyph::B, Glyph::X, Glyph::Y, Glyph::Menu})
    {
        const Bitmap letter = faceLetter(glyph);
        const int lx = faceLetterX(letter);
        if (letterShown(
                view, kFaceSize, kFaceSize, [&](int x, int y) { return on(letter, x - lx, y - kFaceLetterY); },
                faceColour(glyph), 0, 0, kFaceSize, kFaceSize))
        {
            shown = glyph;
            break;
        }
    }
    if (shown == Glyph::PlayStation)
    {
        return false;
    }
    const auto radius = [](float x, float y) { return std::hypot(x - kFaceCentre, y - kFaceCentre); };
    const auto texelRadius = [&](int x, int y) { return radius(float(x) + 0.5f, float(y) + 0.5f); };
    const uint8_t *fill = commonest(view, kFaceSize, kFaceSize, [&](int x, int y) {
        const float r = texelRadius(x, y);
        return r > 5.5f && r <= kFaceInner;
    });
    const uint8_t *outline = commonest(view, kFaceSize, kFaceSize, [&](int x, int y) {
        const float r = texelRadius(x, y);
        return r > 9.0f && r < kFaceOuter;
    });
    if (!fill || !outline)
    {
        return false;
    }
    // The bevel's colour about the circle, from its texels, a step at a
    // time; a step with none takes its neighbours'.
    Colour bevel[kBevelSteps];
    int counts[kBevelSteps] = {};
    constexpr float kTurn = 6.2831853f;
    const auto step = [&](float x, float y) {
        const float angle = std::atan2(y - kFaceCentre, x - kFaceCentre);
        return (angle < 0.0f ? angle + kTurn : angle) / kTurn * float(kBevelSteps);
    };
    for (int y = 0; y < kFaceSize; ++y)
    {
        for (int x = 0; x < kFaceSize; ++x)
        {
            const float r = texelRadius(x, y);
            const uint8_t *texel = view.at(x, y);
            if (!texel || r <= kFaceInner + 0.1f || r >= kFaceOutline)
            {
                continue;
            }
            const int i = std::min(int(step(float(x) + 0.5f, float(y) + 0.5f)), kBevelSteps - 1);
            bevel[i].r += texel[0];
            bevel[i].g += texel[1];
            bevel[i].b += texel[2];
            ++counts[i];
        }
    }
    bool any = false;
    for (int i = 0; i < kBevelSteps; ++i)
    {
        if (counts[i] != 0)
        {
            bevel[i] = {bevel[i].r / counts[i], bevel[i].g / counts[i], bevel[i].b / counts[i]};
            any = true;
        }
    }
    if (!any)
    {
        return false;
    }
    for (int pass = 0; pass < kBevelSteps; ++pass)
    {
        bool filled = true;
        for (int i = 0; i < kBevelSteps; ++i)
        {
            if (counts[i] != 0)
            {
                continue;
            }
            const int before = (i + kBevelSteps - 1) % kBevelSteps, after = (i + 1) % kBevelSteps;
            if (counts[before] > 0 || counts[after] > 0)
            {
                const int from = counts[before] > 0 ? before : after;
                const int to = counts[after] > 0 ? after : before;
                bevel[i] = mix(bevel[from], bevel[to], 0.5f);
                counts[i] = -1;
            }
            else
            {
                filled = false;
            }
        }
        for (int &count : counts)
        {
            count = count < 0 ? 1 : count;
        }
        if (filled)
        {
            break;
        }
    }
    const Bitmap letter = faceLetter(shown);
    const float width = float(letter.width());
    const Strokes strokes = letterStrokes(faceChar(shown), (float(kFaceSize) - width) / 2.0f, float(kFaceLetterY),
                                          width, float(kFaceRows), kFacePen);
    const int outWidth = view.width * int(scale), outHeight = view.height * int(scale);
    for (int j = 0; j < outHeight; ++j)
    {
        for (int i = 0; i < outWidth; ++i)
        {
            const Vec p{(float(i) + 0.5f) / float(scale) - float(view.offsetX),
                        (float(j) + 0.5f) / float(scale) - float(view.offsetY)};
            const float r = radius(p.x, p.y);
            const float alpha = cover(kFaceOuter - r, scale);
            if (alpha <= 0.0f)
            {
                continue;
            }
            const float at = step(p.x, p.y) - 0.5f;
            const int below = (int(std::floor(at)) + kBevelSteps) % kBevelSteps;
            const Colour ring = mix(bevel[below], bevel[(below + 1) % kBevelSteps], at - std::floor(at));
            Colour colour = mix(colourOf(fill), ring, cover(r - kFaceInner, scale));
            colour = mix(colour, colourOf(outline), cover(r - kFaceOutline, scale));
            colour = letterOver(colour, strokes, p, kFacePen, faceColour(shown), kLetterEdge, scale);
            uint8_t *pixel = &out[(size_t(j) * outWidth + i) * 4u];
            pixel[0] = uint8_t(colour.r + 0.5f);
            pixel[1] = uint8_t(colour.g + 0.5f);
            pixel[2] = uint8_t(colour.b + 0.5f);
            pixel[3] = uint8_t(float(opaque) * alpha + 0.5f);
        }
    }
    return true;
}

// The plates: a rounded box over x 1-31, y 1-19 of the cell, its black
// outline a texel wide, then the PS2's own bevel and face texel by texel
// (straight edges, sharp as they are at any scale).
constexpr float kPlateLeft = 1.0f, kPlateTop = 1.0f, kPlateRight = 31.0f, kPlateBottom = 19.0f;
constexpr float kPlateRound = 2.5f;
constexpr float kPlatePen = 2.0f;

// How far inside the plate's box a point is (negative outside).
float insidePlate(Vec p)
{
    const float cx = (kPlateLeft + kPlateRight) / 2.0f, cy = (kPlateTop + kPlateBottom) / 2.0f;
    const float qx = std::abs(p.x - cx) - ((kPlateRight - kPlateLeft) / 2.0f - kPlateRound);
    const float qy = std::abs(p.y - cy) - ((kPlateBottom - kPlateTop) / 2.0f - kPlateRound);
    const float outside = std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f);
    return kPlateRound - outside;
}

bool drawPlate(const View &view, uint32_t scale, uint8_t opaque, std::vector<uint8_t> &out)
{
    Glyph shown = Glyph::PlayStation;
    for (const Glyph glyph : {Glyph::LB, Glyph::RB, Glyph::LT, Glyph::RT})
    {
        const Bitmap first = plateLetter(glyph, false), second = plateLetter(glyph, true);
        const int x1 = plateLetterX(glyph, false), x2 = plateLetterX(glyph, true);
        const auto letterAt = [&](int x, int y) {
            return on(first, x - x1, y - kPlateLetterY) || on(second, x - x2, y - kPlateLetterY);
        };
        if (letterShown(view, kPlateWidth, kPlateHeight, letterAt, kPlateWhite, kPlateFaceLeft, kPlateFaceTop,
                        kPlateFaceRight + 1, kPlateFaceBottom + 1))
        {
            shown = glyph;
            break;
        }
    }
    const uint8_t *outline = view.at(16, 1);
    const uint8_t *face = view.at(kPlateFaceLeft, kPlateFaceTop);
    if (shown == Glyph::PlayStation || !outline || !face)
    {
        return false;
    }
    const auto outlineLike = [&](const uint8_t *texel) { return !texel || same(texel, outline); };
    Strokes strokes;
    for (const bool second : {false, true})
    {
        const Bitmap letter = plateLetter(shown, second);
        const Strokes more = letterStrokes(plateChar(shown, second), float(plateLetterX(shown, second)),
                                           float(kPlateLetterY), float(letter.width()), float(kTallRows), kPlatePen);
        strokes.insert(strokes.end(), more.begin(), more.end());
    }
    const int outWidth = view.width * int(scale), outHeight = view.height * int(scale);
    for (int j = 0; j < outHeight; ++j)
    {
        for (int i = 0; i < outWidth; ++i)
        {
            const Vec p{(float(i) + 0.5f) / float(scale) - float(view.offsetX),
                        (float(j) + 0.5f) / float(scale) - float(view.offsetY)};
            const float inside = insidePlate(p);
            const float alpha = cover(inside, scale);
            if (alpha <= 0.0f)
            {
                continue;
            }
            // The texel under it, kept inside the outline: the PS2's
            // corners are cut in steps, the box's round.
            int tx = std::clamp(int(std::floor(p.x)), 2, kPlateWidth - 3);
            int ty = std::clamp(int(std::floor(p.y)), 2, kPlateHeight - 3);
            const uint8_t *texel = view.at(tx, ty);
            for (int tries = 0; tries < 3 && outlineLike(texel); ++tries)
            {
                tx += tx < kPlateWidth / 2 ? 1 : -1;
                ty += ty < kPlateHeight / 2 ? 1 : -1;
                texel = view.at(tx, ty);
            }
            if (tx >= kPlateFaceLeft && tx <= kPlateFaceRight && ty >= kPlateFaceTop && ty <= kPlateFaceBottom)
            {
                texel = face;
            }
            Colour colour = colourOf(outline);
            if (texel && !outlineLike(texel))
            {
                colour = mix(colourOf(outline), colourOf(texel), cover(inside - 1.0f, scale));
            }
            colour = letterOver(colour, strokes, p, kPlatePen, kPlateWhite, kPlateEdge, scale);
            uint8_t *pixel = &out[(size_t(j) * outWidth + i) * 4u];
            pixel[0] = uint8_t(colour.r + 0.5f);
            pixel[1] = uint8_t(colour.g + 0.5f);
            pixel[2] = uint8_t(colour.b + 0.5f);
            pixel[3] = uint8_t(float(opaque) * alpha + 0.5f);
        }
    }
    return true;
}

// The registered mark: a dark oval (its edge the picture's soft one), a
// light ring a texel and a half inside it, and an R, its strokes about a
// texel wide. Placed and sized by the oval the texels show; the R's
// strokes as the smaller mark's are, in the ring's radii (5.5 by 6.5).
constexpr float kMarkPen = 1.15f;

bool drawMark(const uint8_t *rgba, int width, int height, uint32_t scale, uint8_t opaque, std::vector<uint8_t> &out)
{
    int x0 = width, y0 = height, x1 = -1, y1 = -1;
    const uint8_t *light = nullptr, *dark = nullptr;
    for (int y = 0; y < height; ++y)
    {
        for (int x = 0; x < width; ++x)
        {
            const uint8_t *texel = rgba + (size_t(y) * width + x) * 4u;
            if (texel[3] < 0x40u)
            {
                continue;
            }
            x0 = std::min(x0, x);
            y0 = std::min(y0, y);
            x1 = std::max(x1, x);
            y1 = std::max(y1, y);
            if (!light || texel[0] + texel[1] + texel[2] > light[0] + light[1] + light[2])
            {
                light = texel;
            }
            if (texel[3] >= opaque && (!dark || texel[0] + texel[1] + texel[2] < dark[0] + dark[1] + dark[2]))
            {
                dark = texel;
            }
        }
    }
    if (!light || !dark || x1 - x0 < 8 || y1 - y0 < 8)
    {
        return false;
    }
    const float cx = (float(x0) + float(x1) + 1.0f) / 2.0f, cy = (float(y0) + float(y1) + 1.0f) / 2.0f;
    const float boxX = (float(x1 - x0) + 1.0f) / 2.0f, boxY = (float(y1 - y0) + 1.0f) / 2.0f;
    const float ringX = boxX - 1.5f, ringY = boxY - 1.5f;
    // The box's outer texels are half transparent: the oval inside them.
    const float outerX = boxX - 0.35f, outerY = boxY - 0.35f;
    // Distance to an oval's edge, near it (positive outside).
    const auto toOval = [](float dx, float dy, float rx, float ry) {
        const float f = std::sqrt((dx * dx) / (rx * rx) + (dy * dy) / (ry * ry));
        const float gx = dx / (rx * rx), gy = dy / (ry * ry);
        const float gradient = std::sqrt(gx * gx + gy * gy) / std::max(f, 1e-4f);
        return gradient > 0.0f ? (f - 1.0f) / gradient : -std::min(rx, ry);
    };
    const float sx = ringX / 5.5f, sy = ringY / 6.5f;
    const auto at = [&](float x, float y) { return Vec{cx + x * sx, cy + y * sy}; };
    Strokes strokes;
    const float stem = -2.2f, top = -3.5f, waist = 0.5f, foot = 3.6f, reach = 0.5f;
    strokes.push_back({at(stem, top), at(stem, foot)});
    bowl(strokes, cx + stem * sx, cy + top * sy, cy + waist * sy, cx + reach * sx);
    strokes.push_back({at(0.6f, waist), at(2.4f, foot)});
    const int outWidth = width * int(scale), outHeight = height * int(scale);
    for (int j = 0; j < outHeight; ++j)
    {
        for (int i = 0; i < outWidth; ++i)
        {
            const Vec p{(float(i) + 0.5f) / float(scale), (float(j) + 0.5f) / float(scale)};
            const float dx = p.x - cx, dy = p.y - cy;
            const float alpha = cover(-toOval(dx, dy, outerX, outerY), scale);
            if (alpha <= 0.0f)
            {
                continue;
            }
            const float ring = std::abs(toOval(dx, dy, ringX, ringY));
            Colour colour = mix(colourOf(dark), colourOf(light), cover(kMarkPen / 2.0f - ring, scale));
            colour = mix(colour, colourOf(light), cover(kMarkPen / 2.0f - distanceTo(strokes, p), scale));
            uint8_t *pixel = &out[(size_t(j) * outWidth + i) * 4u];
            pixel[0] = uint8_t(colour.r + 0.5f);
            pixel[1] = uint8_t(colour.g + 0.5f);
            pixel[2] = uint8_t(colour.b + 0.5f);
            pixel[3] = uint8_t(float(opaque) * alpha + 0.5f);
        }
    }
    return true;
}

} // namespace

int Bitmap::width() const
{
    return rows && count > 0 ? static_cast<int>(std::strlen(rows[0])) : 0;
}

KeyLabel keyLabel(size_t button)
{
    const uint32_t packed = g_keyLabels[button].load(std::memory_order_relaxed);
    KeyLabel label{};
    std::memcpy(label.data(), &packed, sizeof(packed));
    return label;
}

void setKeyLabel(size_t button, const KeyLabel &label)
{
    uint32_t packed = 0u;
    std::memcpy(&packed, label.data(), sizeof(packed));
    g_keyLabels[button].store(packed, std::memory_order_relaxed);
}

KeyPart keyPart(const char *label, int width, int height, float x, float y)
{
    const Vec p{x, y};
    const float inside = insideKey(p, width, height);
    if (inside <= 0.0f)
    {
        return KeyPart::Outside;
    }
    const KeyText text = keyText(label, width, height);
    const float d = distanceTo(text.strokes, p);
    if (d <= text.pen / 2.0f)
    {
        return KeyPart::Letter;
    }
    if (d <= text.pen / 2.0f + 1.0f)
    {
        return KeyPart::Edge;
    }
    return inside <= 1.0f ? KeyPart::Outline : inside <= 2.0f ? KeyPart::Bevel : KeyPart::Face;
}

Bitmap faceLetter(Glyph glyph)
{
    switch (glyph)
    {
    case Glyph::Key: {
        // Cross's key, its first letter, for the loading screen's small picture.
        static char rows[kFaceRows][9];
        static const char *pointers[kFaceRows];
        const KeyLabel label = keyLabel(0);
        Strokes strokes;
        keyLetterStrokes(strokes, label[0], 0.0f, 0.0f, 8.0f, float(kFaceRows), 2.0f);
        for (int y = 0; y < kFaceRows; ++y)
        {
            for (int x = 0; x < 8; ++x)
            {
                rows[y][x] = distanceTo(strokes, {float(x) + 0.5f, float(y) + 0.5f}) <= 1.0f ? 'X' : '.';
            }
            rows[y][8] = 0;
            pointers[y] = rows[y];
        }
        return {pointers, kFaceRows};
    }
    case Glyph::A:
        return {kFaceA, kFaceRows};
    case Glyph::B:
        return {kFaceB, kFaceRows};
    case Glyph::X:
        return {kFaceX, kFaceRows};
    case Glyph::Y:
        return {kFaceY, kFaceRows};
    case Glyph::Menu:
        return {kFaceMenu, kFaceRows};
    default:
        return {nullptr, 0};
    }
}

int faceLetterX(const Bitmap &letter)
{
    return (kFaceSize - letter.width()) / 2;
}

Bitmap plateLetter(Glyph glyph, bool second)
{
    switch (plateChar(glyph, second))
    {
    case 'L':
        return {kTallL, kTallRows};
    case 'R':
        return {kTallR, kTallRows};
    case 'B':
        return {kTallB, kTallRows};
    default:
        return {kTallT, kTallRows};
    }
}

int plateLetterX(Glyph glyph, bool second)
{
    const int first = plateLetter(glyph, false).width();
    const int left = (kPlateWidth - (first + kPlateGap + plateLetter(glyph, true).width())) / 2;
    return second ? left + first + kPlateGap : left;
}

Bitmap keyChar(char c, bool small)
{
    const char *found = c != 0 ? std::strchr(kKeyChars, c) : nullptr;
    if (found == nullptr)
    {
        return {nullptr, 0};
    }
    const size_t index = static_cast<size_t>(found - kKeyChars);
    return small ? Bitmap{kSmall[index], 5} : Bitmap{kLarge[index], 7};
}

Bitmap keyIcon(KeyIcon icon)
{
    switch (icon)
    {
    case KeyIcon::Space:
        return {kSpace, 4};
    case KeyIcon::Up:
        return {kUp, 7};
    case KeyIcon::Down:
        return {kDown, 7};
    case KeyIcon::Left:
        return {kLeft, 7};
    case KeyIcon::Right:
        return {kRight, 7};
    case KeyIcon::None:
    case KeyIcon::MouseLeft:
    case KeyIcon::MouseRight:
    case KeyIcon::MouseMiddle:
        break;
    }
    return {nullptr, 0};
}

Rgb faceColour(Glyph glyph)
{
    switch (glyph)
    {
    case Glyph::Key:
    case Glyph::Menu:
        return kPlateWhite;
    case Glyph::B:
        return kRed;
    case Glyph::X:
        return kBlue;
    case Glyph::Y:
        return kYellow;
    default:
        return kGreen;
    }
}

bool drawLarger(uint32_t x, uint32_t y, uint32_t width, uint32_t height, const uint8_t *rgba, uint32_t scale,
                std::vector<uint8_t> &out)
{
    if (width > 40u || height > 40u || scale < 2u)
    {
        return false;
    }
    uint8_t opaque = 0u;
    for (size_t i = 0; i < size_t(width) * height; ++i)
    {
        opaque = std::max(opaque, rgba[i * 4u + 3u]);
    }
    // The special characters added for Select, R3 and the right stick.
    for (const ExtraCell &extra : kExtraCells)
    {
        const int middleX = int(x + width / 2u), middleY = int(y + height / 2u);
        if (middleX >= extra.x && middleX < extra.x + kFaceSize && middleY >= extra.y &&
            middleY < extra.y + kFaceSize)
        {
            // Asked about, drawn or not: a later change of look must let the answer go.
            g_promptDrawn.store(true, std::memory_order_relaxed);
            return drawPrompt(extra.prompt, width, height, float(extra.x) - float(x), float(extra.y) - float(y),
                              float(kFaceSize), float(kFaceSize), scale, out);
        }
    }
    // The registered mark: two sizes at the picture's bottom left.
    if (y >= 232u && x + width <= 34u && y + height <= 256u)
    {
        out.assign(size_t(width) * scale * height * scale * 4u, 0u);
        return drawMark(rgba, int(width), int(height), scale, opaque, out);
    }
    // The cell its middle is in.
    const int middleX = int(x + width / 2u), middleY = int(y + height / 2u);
    const Cell *cell = nullptr;
    for (const Cell &candidate : kCells)
    {
        const int w = candidate.face ? kFaceSize : kPlateWidth, h = candidate.face ? kFaceSize : kPlateHeight;
        if (middleX >= candidate.x && middleX < candidate.x + w && middleY >= candidate.y &&
            middleY < candidate.y + h)
        {
            cell = &candidate;
        }
    }
    if (!cell)
    {
        return false;
    }
    const View view{rgba, int(width), int(height), cell->x - int(x), cell->y - int(y)};
    out.assign(size_t(width) * scale * height * scale * 4u, 0u);
    // A key, or a button of the other shape by its name (LB in a circle), as
    // button_glyphs.cpp draws the picture itself.
    KeyLabel label = keyLabel(size_t(cell - kCells));
    if (const Glyph glyph = promptGlyph(int(cell - kCells));
        label[0] == 0 && logic::cellLook(glyph, cell->face) == logic::CellLook::Key)
    {
        label = logic::glyphName(glyph);
    }
    if (label[0] != 0)
    {
        return drawKey(view, cell->face ? kFaceSize : kPlateWidth, cell->face ? kFaceSize : kPlateHeight, label.data(),
                       scale, opaque, out);
    }
    return cell->face ? drawFace(view, scale, opaque, out) : drawPlate(view, scale, opaque, out);
}

bool drawLoadingLarger(uint32_t x, uint32_t y, uint32_t width, uint32_t height, const uint8_t *rgba,
                       uint32_t scale, int crossX, int crossY, bool panel, const std::vector<uint8_t> &crossCell,
                       std::vector<uint8_t> &out)
{
    const int cellX = crossX - int(x), cellY = crossY - int(y);
    const int w = int(width), h = int(height), s = int(scale);
    std::vector<uint8_t> face;
    if (scale < 2u || cellX < 0 || cellY < 0 || cellX + kLoadingCross > w || cellY + kLoadingCross > h ||
        crossCell.size() != size_t(kFaceSize) * kFaceSize * 4u ||
        !drawLarger(uint32_t(kCells[0].x), uint32_t(kCells[0].y), kFaceSize, kFaceSize, crossCell.data(), scale,
                    face))
    {
        return false;
    }
    const int outWidth = w * s, outHeight = h * s;
    out.assign(size_t(outWidth) * outHeight * 4u, 0u);
    const auto texel = [&](int tx, int ty) {
        return &rgba[(size_t(std::clamp(ty, 0, h - 1)) * w + std::clamp(tx, 0, w - 1)) * 4u];
    };
    // The face's circle is the cross's, a texel nearer its cell's corner
    // (its centre at 11 of 22, the cross's at 10 of 20).
    const float centreX = float(cellX) + 10.0f, centreY = float(cellY) + 10.0f;
    const int faceX = (cellX - 1) * s, faceY = (cellY - 1) * s, faceSize = kFaceSize * s;
    for (int j = 0; j < outHeight; ++j)
    {
        for (int i = 0; i < outWidth; ++i)
        {
            uint8_t *pixel = &out[(size_t(j) * outWidth + i) * 4u];
            const float px = (float(i) + 0.5f) / float(s), py = (float(j) + 0.5f) / float(s);
            if (std::hypot(px - centreX, py - centreY) > 10.5f)
            {
                const float u = px - 0.5f, v = py - 0.5f;
                const int u0 = int(std::floor(u)), v0 = int(std::floor(v));
                const float fu = u - float(u0), fv = v - float(v0);
                const uint8_t *a = texel(u0, v0), *b = texel(u0 + 1, v0), *c = texel(u0, v0 + 1),
                              *d = texel(u0 + 1, v0 + 1);
                for (int k = 0; k < 4; ++k)
                {
                    const float top = float(a[k]) + (float(b[k]) - float(a[k])) * fu;
                    const float bottom = float(c[k]) + (float(d[k]) - float(c[k])) * fu;
                    pixel[k] = uint8_t(top + (bottom - top) * fv + 0.5f);
                }
            }
            else if (panel)
            {
                // The panel behind the circle, from the texels beside it on this row.
                const int row = int(py);
                const uint8_t *left = texel(cellX - 1, row), *right = texel(cellX + kLoadingCross, row);
                const float across = std::clamp((px - float(cellX)) / float(kLoadingCross), 0.0f, 1.0f);
                for (int k = 0; k < 4; ++k)
                {
                    pixel[k] = uint8_t(float(left[k]) + (float(right[k]) - float(left[k])) * across + 0.5f);
                }
            }
            const int fi = i - faceX, fj = j - faceY;
            if (fi < 0 || fj < 0 || fi >= faceSize || fj >= faceSize)
            {
                continue;
            }
            // The face over the picture, both with straight alpha.
            const uint8_t *over = &face[(size_t(fj) * faceSize + fi) * 4u];
            const float top = std::min(float(over[3]) / 128.0f, 1.0f);
            const float below = std::min(float(pixel[3]) / 128.0f, 1.0f) * (1.0f - top);
            const float alpha = top + below;
            if (alpha <= 0.0f)
            {
                continue;
            }
            for (int k = 0; k < 3; ++k)
            {
                pixel[k] = uint8_t((float(over[k]) * top + float(pixel[k]) * below) / alpha + 0.5f);
            }
            pixel[3] = uint8_t(alpha * 128.0f + 0.5f);
        }
    }
    return true;
}


namespace
{

std::atomic<uint32_t> g_promptGlyphs[kPrompts];
std::atomic<uint32_t> g_promptLabels[kPrompts];
std::atomic<uint32_t> g_promptVersion{0u};

// The dark cap a controller's button is drawn as, its rim, and the bevel between.
constexpr Rgb kCapFill{38, 38, 42};
constexpr Rgb kCapRim{200, 200, 206};

// How far inside a box's rounded rectangle (corner `round`) a point is.
float insideBox(Vec p, float width, float height, float round)
{
    const float cx = width / 2.0f, cy = height / 2.0f;
    const float qx = std::abs(p.x - cx) - (cx - kKeyMargin - round);
    const float qy = std::abs(p.y - cy) - (cy - kKeyMargin - round);
    const float outside = std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f);
    return round - outside;
}

} // namespace

void setPromptLook(int prompt, Glyph glyph, const KeyLabel &label)
{
    if (prompt < 0 || prompt >= kPrompts)
    {
        return;
    }
    uint32_t packed = 0u;
    std::memcpy(&packed, label.data(), sizeof(packed));
    const uint32_t before = g_promptGlyphs[prompt].exchange(uint32_t(glyph), std::memory_order_relaxed);
    const uint32_t labelBefore = g_promptLabels[prompt].exchange(packed, std::memory_order_relaxed);
    if (before != uint32_t(glyph) || labelBefore != packed)
    {
        g_promptVersion.fetch_add(1u, std::memory_order_relaxed);
    }
}

uint32_t promptLooksVersion()
{
    return g_promptVersion.load(std::memory_order_relaxed);
}

Glyph promptGlyph(int prompt)
{
    return prompt >= 0 && prompt < kPrompts ? Glyph(g_promptGlyphs[prompt].load(std::memory_order_relaxed))
                                            : Glyph::PlayStation;
}

bool promptDrawn(int prompt)
{
    return prompt >= 0 && prompt < kPrompts &&
           Glyph(g_promptGlyphs[prompt].load(std::memory_order_relaxed)) != Glyph::PlayStation;
}

float promptWidth(int prompt, float height)
{
    if (!promptDrawn(prompt))
    {
        return 0.0f;
    }
    if (Glyph(g_promptGlyphs[prompt].load(std::memory_order_relaxed)) == Glyph::Key)
    {
        uint32_t packed = g_promptLabels[prompt].load(std::memory_order_relaxed);
        char label[5] = {};
        std::memcpy(label, &packed, sizeof(packed));
        const size_t count = std::strlen(label);
        return std::max(height, count <= 1 ? height : float(count) * 7.0f + 6.0f);
    }
    const Glyph glyph = Glyph(g_promptGlyphs[prompt].load(std::memory_order_relaxed));
    const bool plate = glyph == Glyph::LB || glyph == Glyph::RB || glyph == Glyph::LT || glyph == Glyph::RT;
    return plate ? height * 1.6f : height;
}

namespace
{

// A quarter of the lock-on ring: an arc about the cell's inner corner, with a small wedge
// pointing in at the enemy from its middle, a warm red in a dark edge
// (the text's own colour does not reach special characters).
void drawLockQuarter(int quarter, int outWidth, int outHeight, float boxX, float boxY, float box, uint32_t scale,
                     std::vector<uint8_t> &out)
{
    const bool right = (quarter & 1) != 0, low = (quarter & 2) != 0;
    const float radius = box * 0.8f, half = box * 0.055f, edge = box * 0.05f;
    const float wedgeTip = box * 0.46f, wedgeBase = radius, wedgeHalf = box * 0.13f;
    constexpr float kSpan = 0.56f; // radians each side of the diagonal
    out.assign(size_t(outWidth) * outHeight * 4u, 0u);
    for (int j = 0; j < outHeight; ++j)
    {
        for (int i = 0; i < outWidth; ++i)
        {
            const float px = (float(i) + 0.5f) / float(scale) - boxX, py = (float(j) + 0.5f) / float(scale) - boxY;
            if (px < 0.0f || py < 0.0f || px > box || py > box)
                continue;
            // From the ring's centre, outward along the diagonal and across it.
            const float x = right ? px : box - px, y = low ? py : box - py;
            const float along = (x + y) * 0.70710678f, across = (x - y) * 0.70710678f;
            const float angle = std::clamp(std::atan2(across, along), -kSpan, kSpan);
            const float arc = half - std::hypot(along - radius * std::cos(angle), across - radius * std::sin(angle));
            const float share = (along - wedgeTip) / (wedgeBase - wedgeTip);
            const float wedge = std::min({(share * wedgeHalf - std::fabs(across)) * 0.85f, wedgeBase - along});
            const float inside = std::max(arc, wedge);
            const float alpha = cover(inside + edge, scale);
            if (alpha <= 0.0f)
                continue;
            const Colour colour = mix(colourOf(kKeyOutline), Colour{255.0f, 92.0f, 56.0f}, cover(inside, scale));
            uint8_t *pixel = &out[(size_t(j) * outWidth + i) * 4u];
            pixel[0] = uint8_t(colour.r + 0.5f);
            pixel[1] = uint8_t(colour.g + 0.5f);
            pixel[2] = uint8_t(colour.b + 0.5f);
            pixel[3] = uint8_t(128.0f * alpha + 0.5f);
        }
    }
}

} // namespace

bool drawPrompt(int prompt, uint32_t regionWidth, uint32_t regionHeight, float boxX, float boxY, float boxWidth,
                float boxHeight, uint32_t scale, std::vector<uint8_t> &out)
{
    if (prompt >= kPromptLock && prompt <= kPromptLockLast && scale >= 1u)
    {
        drawLockQuarter(prompt - kPromptLock, int(regionWidth * scale), int(regionHeight * scale), boxX, boxY, boxWidth,
                        scale, out);
        return true;
    }
    if (!promptDrawn(prompt) || scale < 1u)
    {
        return false;
    }
    const Glyph glyph = Glyph(g_promptGlyphs[prompt].load(std::memory_order_relaxed));
    uint32_t packed = g_promptLabels[prompt].load(std::memory_order_relaxed);
    char label[5] = {};
    std::memcpy(label, &packed, sizeof(packed));

    // What it says, and how: a key's label on its cap; a controller's letters.
    char text[4] = {};
    Rgb letter = kPlateWhite;
    bool round = false;
    Strokes strokes;
    float pen = 1.6f;
    if (glyph == Glyph::Key && prompt == kPromptRightStick)
    {
        // The keyboard's camera is the mouse: its body, its two buttons and its wheel.
        const float w = boxWidth, h = boxHeight;
        const auto at = [&](float x, float y) { return Vec{w * x, h * y}; };
        constexpr float kSteps = 16.0f;
        for (int i = 0; i < int(kSteps); ++i)
        {
            const float a0 = 6.2831853f * float(i) / kSteps, a1 = 6.2831853f * float(i + 1) / kSteps;
            strokes.push_back({at(0.5f + 0.2f * std::cos(a0), 0.52f + 0.3f * std::sin(a0)),
                               at(0.5f + 0.2f * std::cos(a1), 0.52f + 0.3f * std::sin(a1))});
        }
        strokes.push_back({at(0.3f, 0.47f), at(0.7f, 0.47f)});
        strokes.push_back({at(0.5f, 0.22f), at(0.5f, 0.47f)});
        pen = std::max(1.1f, boxHeight / 14.0f);
    }
    else if (glyph == Glyph::Key)
    {
        std::memcpy(text, label, 3);
    }
    else if (const char face = faceChar(glyph); face != 0 && static_cast<size_t>(prompt) < kButtons)
    {
        text[0] = face;
        letter = faceColour(glyph);
        round = true;
    }
    else if (glyph == Glyph::LB || glyph == Glyph::RB || glyph == Glyph::LT || glyph == Glyph::RT)
    {
        text[0] = plateChar(glyph, false);
        text[1] = plateChar(glyph, true);
    }
    else
    {
        // The rest of an Xbox pad: Menu, View, and the sticks pressed.
        round = true;
        const float w = boxWidth, h = boxHeight;
        const auto at = [&](float x, float y) { return Vec{w * x, h * y}; };
        // B stands for Select's View, drawn for another prompt (the pause's, while
        // exploring); any other glyph for the prompt's own button.
        switch (glyph == Glyph::B ? int(kPromptSelect) : prompt)
        {
        case kPromptStart:
            for (const float y : {0.36f, 0.5f, 0.64f})
            {
                strokes.push_back({at(0.32f, y), at(0.68f, y)});
            }
            break;
        case kPromptSelect:
            strokes.push_back({at(0.3f, 0.34f), at(0.58f, 0.34f)});
            strokes.push_back({at(0.58f, 0.34f), at(0.58f, 0.56f)});
            strokes.push_back({at(0.42f, 0.46f), at(0.7f, 0.46f)});
            strokes.push_back({at(0.7f, 0.46f), at(0.7f, 0.68f)});
            strokes.push_back({at(0.7f, 0.68f), at(0.42f, 0.68f)});
            strokes.push_back({at(0.42f, 0.68f), at(0.42f, 0.46f)});
            break;
        case kPromptL3:
            text[0] = 'L';
            text[1] = 'S';
            break;
        case kPromptR3:
            text[0] = 'R';
            text[1] = 'S';
            break;
        case kPromptRightStick:
            // The stick itself: a ring round its cap.
            text[0] = 'R';
            break;
        case kPromptTriangle:
            text[0] = 'Y';
            letter = faceColour(Glyph::Y);
            break;
        default:
            return false;
        }
        pen = std::max(1.2f, boxHeight / 12.0f);
    }
    if (text[0] != 0)
    {
        const size_t count = std::strlen(text);
        const float letterHeight = boxHeight * (count == 1 ? 0.5f : 0.46f);
        const float letterWidth = count == 1 ? letterHeight * 0.8f : letterHeight * 0.62f;
        const float gap = count == 1 ? 0.0f : letterHeight * 0.14f;
        pen = std::max(1.1f, letterHeight / (count == 1 ? 5.0f : 6.0f));
        const float whole = letterWidth * float(count) + gap * float(count - 1);
        float x = (boxWidth - whole) / 2.0f;
        const float y = (boxHeight - letterHeight) / 2.0f;
        for (size_t i = 0; i < count; ++i)
        {
            keyLetterStrokes(strokes, text[i], x, y, letterWidth, letterHeight, pen);
            x += letterWidth + gap;
        }
    }

    const bool key = glyph == Glyph::Key;
    const float corner = round ? std::min(boxWidth, boxHeight) / 2.0f - kKeyMargin : kKeyRound;
    const int outWidth = int(regionWidth * scale), outHeight = int(regionHeight * scale);
    out.assign(size_t(outWidth) * outHeight * 4u, 0u);
    for (int j = 0; j < outHeight; ++j)
    {
        for (int i = 0; i < outWidth; ++i)
        {
            const Vec p{(float(i) + 0.5f) / float(scale) - boxX, (float(j) + 0.5f) / float(scale) - boxY};
            const float inside = insideBox(p, boxWidth, boxHeight, corner);
            const float alpha = cover(inside, scale);
            if (alpha <= 0.0f)
            {
                continue;
            }
            Colour colour;
            if (key)
            {
                colour = mix(colourOf(kKeyOutline), colourOf(kKeyBevel), cover(inside - 1.0f, scale));
                colour = mix(colour, colourOf(kKeyFace), cover(inside - 2.0f, scale));
            }
            else
            {
                colour = mix(colourOf(kKeyOutline), colourOf(kCapRim), cover(inside - 0.8f, scale));
                colour = mix(colour, colourOf(kCapFill), cover(inside - 1.8f, scale));
            }
            if (!strokes.empty())
            {
                colour = letterOver(colour, strokes, p, pen, letter, kLetterEdge, scale);
            }
            uint8_t *pixel = &out[(size_t(j) * outWidth + i) * 4u];
            pixel[0] = uint8_t(colour.r + 0.5f);
            pixel[1] = uint8_t(colour.g + 0.5f);
            pixel[2] = uint8_t(colour.b + 0.5f);
            pixel[3] = uint8_t(128.0f * alpha + 0.5f);
        }
    }
    g_promptDrawn.store(true, std::memory_order_relaxed);
    return true;
}

bool takePromptDrawn()
{
    return g_promptDrawn.exchange(false, std::memory_order_relaxed);
}

} // namespace rg::buttons::art