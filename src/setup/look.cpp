#include "look.h"

#include <cmath>
#include <cstdint>

namespace rg::setup
{
using namespace Gdiplus;
namespace
{

// ---- The stand-ins ------------------------------------------------------------------------------

float dice(int x, int y, int seed)
{
    uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u + static_cast<uint32_t>(seed) * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16)) & 0xFFFFu) / 65535.0f;
}
float smooth(float x, float y, int seed)
{
    const float fx = std::floor(x), fy = std::floor(y);
    const int ix = static_cast<int>(fx), iy = static_cast<int>(fy);
    float tx = x - fx, ty = y - fy;
    tx = tx * tx * (3.0f - 2.0f * tx);
    ty = ty * ty * (3.0f - 2.0f * ty);
    const float top = dice(ix, iy, seed) * (1.0f - tx) + dice(ix + 1, iy, seed) * tx;
    const float foot = dice(ix, iy + 1, seed) * (1.0f - tx) + dice(ix + 1, iy + 1, seed) * tx;
    return top * (1.0f - ty) + foot * ty;
}
// -1 to 1, rough at every size.
float cloud(float x, float y, int seed)
{
    float sum = 0.0f, part = 0.5f;
    for (int i = 0; i < 5; ++i, x *= 2.03f, y *= 2.03f, part *= 0.5f)
        sum += (smooth(x, y, seed + i * 17) * 2.0f - 1.0f) * part;
    return sum;
}

Color shade(float r, float g, float b)
{
    const auto byte = [](float v) { return static_cast<BYTE>(std::clamp(v, 0.0f, 255.0f)); };
    return Color(byte(r), byte(g), byte(b));
}

std::unique_ptr<Bitmap> surface(int w, int h, const std::function<Color(float, float)> &color, float texel)
{
    auto out = std::make_unique<Bitmap>(w, h, PixelFormat32bppPARGB);
    BitmapData data{};
    const Rect all(0, 0, w, h);
    out->LockBits(&all, ImageLockModeWrite, PixelFormat32bppPARGB, &data);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            reinterpret_cast<ARGB *>(static_cast<BYTE *>(data.Scan0) + y * data.Stride)[x] =
                color(static_cast<float>(x) / texel, static_cast<float>(y) / texel).GetValue();
    out->UnlockBits(&data);
    return out;
}

Color wood(float x, float y)
{
    const float grain = cloud(x * 0.035f + 0.6f * cloud(x * 0.02f, y * 0.05f, 5), y * 0.42f, 11), wide = cloud(x * 0.012f, y * 0.05f, 23);
    const float light = 1.0f + grain * 0.42f + wide * 0.22f;
    return shade(101.0f * light, 45.0f * light, 23.0f * light);
}
Color slate(float x, float y)
{
    const float light = 1.0f + cloud(x * 0.09f, y * 0.09f, 41) * 0.20f + cloud(x * 0.5f, y * 0.5f, 43) * 0.10f;
    return shade(61.0f * light, 73.0f * light, 85.0f * light);
}
Color parchment(float x, float y)
{
    const float worn = cloud(x * 0.018f, y * 0.018f, 61), fine = cloud(x * 0.14f, y * 0.14f, 67), fibre = cloud(x * 0.05f, y * 0.6f, 71);
    const float stain = std::max(0.0f, cloud(x * 0.03f + 9.0f, y * 0.03f, 73) - 0.18f);
    const float light = 1.0f + worn * 0.16f + fine * 0.13f + fibre * 0.05f - stain * 0.75f;
    return shade(157.0f * light, 131.0f * light, 101.0f * light);
}

// A gold edge: dark outside, lit along its upper side.
void gold(Graphics &g, const GraphicsPath &path, float width, bool soft = false)
{
    Pen dark(Color(soft ? 110 : 255, 44, 30, 20), width + 2.0f), low(Color(150, 124, 82), width), mid(Color(192, 168, 124), width * 0.78f),
        high(Color(218, 198, 156), width * 0.3f);
    for (Pen *pen : {&dark, &low, &mid, &high})
        pen->SetLineJoin(LineJoinRound);
    g.DrawPath(&dark, &path);
    g.DrawPath(&low, &path);
    g.DrawPath(&mid, &path);
    g.DrawPath(&high, &path);
}
void gold(Graphics &g, float x1, float y1, float x2, float y2, float width)
{
    GraphicsPath path;
    path.AddLine(x1, y1, x2, y2);
    gold(g, path, width);
}

void round(GraphicsPath &path, const RectF &r, float radius)
{
    const float d = std::min(radius * 2.0f, std::min(r.Width, r.Height));
    if (d <= 0.1f)
    {
        path.AddRectangle(r);
        return;
    }
    path.AddArc(r.X, r.Y, d, d, 180, 90);
    path.AddArc(r.GetRight() - d, r.Y, d, d, 270, 90);
    path.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0, 90);
    path.AddArc(r.X, r.GetBottom() - d, d, d, 90, 90);
    path.CloseFigure();
}
void fill(Graphics &g, const Brush &brush, const RectF &r, float radius)
{
    GraphicsPath path;
    round(path, r, radius);
    g.FillPath(&brush, &path);
}

constexpr float kFine = 4.0f; // the stand-ins' pixels a texel

Sheet sheet(int w, int h, const std::function<void(Graphics &)> &draw, float scale = kFine)
{
    Sheet out{std::make_unique<Bitmap>(static_cast<INT>(static_cast<float>(w) * scale), static_cast<INT>(static_cast<float>(h) * scale), PixelFormat32bppPARGB), scale};
    Graphics g(out.picture.get());
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.ScaleTransform(scale, scale);
    draw(g);
    return out;
}

struct Painted
{
    std::unique_ptr<Bitmap> picture;
    std::unique_ptr<TextureBrush> brush;
    explicit Painted(Color (*color)(float, float), int size = 256)
        : picture(surface(size * 4, size * 4, color, kFine)), brush(std::make_unique<TextureBrush>(picture.get(), WrapModeTileFlipXY))
    {
        brush->ScaleTransform(1.0f / kFine, 1.0f / kFine);
    }
};

// The rail, its corner with the round frame, the title's plate and a quarter of the round window.
void drawFrames(Graphics &g, const Painted &boards)
{
    // The corner's gold edge; then the rail's side, a scale about each hole, in dark wood.
    GraphicsPath shape, border, side;
    border.AddLine(180.0f, 15.0f, 108.0f, 15.0f);
    border.AddBezier(108.0f, 15.0f, 100.0f, 15.0f, 98.6f, 18.0f, 98.6f, 25.0f);
    border.AddLine(98.6f, 30.0f, 98.6f, 38.0f);
    border.AddBezier(98.6f, 38.0f, 98.6f, 54.0f, 90.0f, 63.0f, 76.0f, 64.0f);
    border.AddLine(76.0f, 64.0f, 53.0f, 64.0f);
    border.AddLine(53.0f, 64.0f, 47.6f, 68.6f);
    side.AddLine(50.2f, 64.0f, 50.2f, 75.0f);
    side.AddBezier(50.2f, 75.0f, 54.6f, 83.0f, 54.6f, 103.0f, 50.2f, 111.0f);
    side.AddLine(50.2f, 111.0f, 50.2f, 184.0f);
    shape.AddPath(&border, FALSE);
    shape.AddPath(&side, TRUE);
    shape.AddLine(50.2f, 184.0f, 0.0f, 184.0f);
    shape.AddLine(0.0f, 184.0f, 0.0f, 0.0f);
    shape.AddLine(0.0f, 0.0f, 180.0f, 0.0f);
    shape.CloseFigure();
    g.SetClip(RectF(0.0f, 0.0f, 171.5f, 182.0f));
    {
        const Pen soft(Color(56, 20, 12, 8), 9.0f), edge(Color(48, 24, 14), 2.6f);
        g.DrawPath(&soft, &border);
        g.DrawPath(&soft, &side);
        g.DrawPath(&edge, &side);
    }
    g.FillPath(boards.brush.get(), &shape);
    // The strip along the top is this piece again and again, so its grain runs straight.
    for (float y = 0.0f; y < 14.0f; y += 0.25f)
    {
        const float light = 1.0f + cloud(3.0f, y * 0.55f, 11) * 0.42f;
        const Color plank = shade(101.0f * light, 45.0f * light, 23.0f * light);
        const SolidBrush grain(plank);
        const LinearGradientBrush into(PointF(84.0f, 0.0f), PointF(106.6f, 0.0f), Color(0, plank.GetR(), plank.GetG(), plank.GetB()), plank);
        g.FillRectangle(&grain, RectF(106.5f, y, 66.0f, 0.3f));
        g.FillRectangle(&into, RectF(85.0f, y, 21.5f, 0.3f));
    }
    const Pen inner(Color(90, 24, 12, 6), 8.0f);
    g.DrawPath(&inner, &border);
    {
        GraphicsPath thin;
        thin.AddLine(47.6f, 66.0f, 47.6f, 184.0f);
        thin.StartFigure();
        thin.AddLine(47.0f, 65.6f, 37.4f, 73.0f);
        thin.AddBezier(37.4f, 73.0f, 55.6f, 79.0f, 55.6f, 107.0f, 37.4f, 113.0f);
        thin.AddLine(37.4f, 113.0f, 47.4f, 122.0f);
        const Pen dark(Color(56, 28, 16), 2.6f), line(Color(172, 146, 102), 1.2f);
        g.DrawPath(&dark, &thin);
        g.DrawPath(&line, &thin);
    }
    gold(g, border, 3.8f);

    // The round frame, tied to the edge by two bars.
    gold(g, 89.0f, 33.0f, 98.0f, 31.0f, 2.2f);
    gold(g, 69.0f, 56.0f, 69.0f, 63.0f, 2.2f);
    gold(g, 85.0f, 49.0f, 91.0f, 55.0f, 2.2f);
    GraphicsPath frame;
    frame.AddEllipse(48.0f, 14.0f, 42.0f, 42.0f);
    gold(g, frame, 5.0f);
    g.ResetClip();

    // Cut through: the frame's middle, the holes, and the channel between them.
    g.SetCompositingMode(CompositingModeSourceCopy);
    const SolidBrush nothing(Color(0, 0, 0, 0));
    const Pen channelEdge(Color(255, 46, 24, 14), 7.0f), channel(Color(0, 0, 0, 0), 5.2f);
    GraphicsPath way;
    way.AddBezier(49.0f, 38.0f, 36.0f, 41.0f, 26.5f, 54.0f, 26.0f, 80.0f);
    way.AddLine(26.0f, 80.0f, 26.0f, 184.0f);
    g.DrawPath(&channelEdge, &way);
    const SolidBrush holeEdge(Color(255, 46, 24, 14));
    g.FillEllipse(&holeEdge, 9.0f, 76.0f, 34.0f, 34.0f);
    g.DrawPath(&channel, &way);
    g.FillEllipse(&nothing, 10.0f, 77.0f, 32.0f, 32.0f);
    g.FillEllipse(&nothing, 51.0f, 17.0f, 36.0f, 36.0f);
    g.SetCompositingMode(CompositingModeSourceOver);
    {
        // The channel stops at the frame.
        GraphicsPath again;
        again.AddEllipse(48.0f, 14.0f, 42.0f, 42.0f);
        gold(g, again, 5.0f);
    }

    // The plate: its middle, then its end's double bar.
    g.SetClip(RectF(74.0f, 119.0f, 26.0f, 33.0f));
    GraphicsPath plate, second;
    plate.AddLine(60.0f, 122.0f, 91.0f, 122.0f);
    plate.AddBezier(91.0f, 122.0f, 97.0f, 126.0f, 97.0f, 144.0f, 91.0f, 148.5f);
    plate.AddLine(91.0f, 148.5f, 60.0f, 148.5f);
    second.AddBezier(86.0f, 123.0f, 91.0f, 128.0f, 91.0f, 142.0f, 86.0f, 147.5f);
    gold(g, plate, 2.4f);
    gold(g, second, 2.0f);
    g.ResetClip();

    // The round window's quarter: gold, wood, gold, with bars across the wood.
    g.SetClip(RectF(104.0f, 24.0f, 152.0f, 161.0f));
    const auto oval = [](GraphicsPath &path, float r) {
        path.AddEllipse(104.0f - r, 24.0f - r * 1.06f, r * 2.0f, r * 2.12f);
    };
    const auto band = [&](float r, const Color &color, float width) {
        GraphicsPath path;
        oval(path, r);
        const Pen pen(color, width);
        g.DrawPath(&pen, &path);
    };
    {
        GraphicsPath path;
        oval(path, 137.0f);
        const Pen pen(boards.brush.get(), 14.0f);
        g.DrawPath(&pen, &path);
    }
    band(131.5f, Color(90, 20, 10, 4), 4.0f);
    band(141.0f, Color(110, 20, 10, 4), 3.0f);
    {
        GraphicsPath path;
        oval(path, 128.6f);
        gold(g, path, 3.6f);
    }
    {
        GraphicsPath path;
        oval(path, 145.6f);
        gold(g, path, 6.4f);
    }
    g.ResetClip();
}

// The panel's frame in its nine pieces, the grooves, and the slate.
void drawBoard(Graphics &g, const Painted &boards, const Painted &stone)
{
    const auto frame = [&](const RectF &r) {
        const auto ringOf = [&](float in, float radius, const Brush &brush) {
            fill(g, brush, RectF(r.X + in, r.Y + in, r.Width - in * 2.0f, r.Height - in * 2.0f), radius);
        };
        const SolidBrush dark(Color(40, 26, 17)), low(Color(152, 126, 84)), mid(Color(190, 166, 122)), high(Color(214, 194, 150)),
            shadow(Color(66, 28, 14));
        ringOf(4.0f, 25.0f, dark);
        ringOf(5.2f, 24.0f, low);
        ringOf(6.0f, 23.2f, mid);
        ringOf(8.2f, 21.2f, high);
        ringOf(9.6f, 19.8f, mid);
        ringOf(11.8f, 17.8f, low);
        ringOf(12.8f, 16.8f, dark);
        ringOf(14.0f, 15.6f, shadow);
        ringOf(14.8f, 14.8f, *boards.brush);
        ringOf(19.0f, 10.6f, dark);
        ringOf(20.0f, 9.8f, low);
        ringOf(20.6f, 9.2f, high);
        ringOf(21.8f, 8.2f, mid);
        ringOf(23.2f, 7.0f, dark);
        g.SetCompositingMode(CompositingModeSourceCopy);
        const SolidBrush nothing(Color(0, 0, 0, 0));
        ringOf(24.6f, 6.0f, nothing);
        g.SetCompositingMode(CompositingModeSourceOver);
    };
    frame(RectF(0.0f, 0.0f, 90.0f, 90.0f));
    // The same again lower on the sheet for the pieces with a gold bar across the wood.
    g.SetClip(RectF(30.0f, 90.0f, 60.0f, 30.0f));
    frame(RectF(0.0f, 30.0f, 90.0f, 90.0f));
    gold(g, 45.0f, 98.8f, 45.0f, 106.6f, 2.0f);
    gold(g, 66.4f, 96.4f, 71.5f, 101.5f, 2.0f);
    g.ResetClip();
    g.SetClip(RectF(60.0f, 60.0f, 30.0f, 30.0f)); // a side, not the corner drawn there
    g.SetCompositingMode(CompositingModeSourceCopy);
    const SolidBrush nothing(Color(0, 0, 0, 0));
    g.FillRectangle(&nothing, RectF(60.0f, 60.0f, 30.0f, 30.0f));
    g.SetCompositingMode(CompositingModeSourceOver);
    frame(RectF(0.0f, 0.0f, 90.0f, 200.0f));
    gold(g, 68.8f, 75.0f, 76.4f, 75.0f, 2.0f);
    g.ResetClip();
    // A groove between rows.
    const SolidBrush cut(Color(235, 24, 30, 40)), lit(Color(120, 128, 144, 158));
    fill(g, cut, RectF(30.6f, 31.6f, 27.0f, 1.8f), 0.9f);
    fill(g, lit, RectF(31.2f, 33.4f, 26.0f, 0.9f), 0.4f);
    g.FillRectangle(stone.brush.get(), RectF(192.0f, 0.0f, 64.0f, 64.0f));
}

// The sunken edge, and the scroll bar.
void drawEdges(Graphics &g)
{
    for (int i = 0; i < 10; ++i)
    {
        const float in = static_cast<float>(i) * 0.6f;
        GraphicsPath path;
        round(path, RectF(in, in, 48.0f - in * 2.0f, 48.0f - in * 2.0f), 5.0f);
        const Pen pen(Color(static_cast<BYTE>(130 - i * 13), 12, 16, 26), 0.9f);
        g.DrawPath(&pen, &path);
    }
    const SolidBrush track(Color(200, 20, 26, 38));
    fill(g, track, RectF(84.6f, 0.4f, 8.8f, 23.2f), 4.0f);
    const LinearGradientBrush thumb(PointF(93.9f, 0.0f), PointF(102.1f, 0.0f), Color(124, 172, 208), Color(48, 86, 136));
    const SolidBrush edge(Color(18, 26, 42));
    fill(g, edge, RectF(94.0f, 0.0f, 8.0f, 20.0f), 3.6f);
    fill(g, thumb, RectF(94.8f, 0.8f, 6.4f, 18.4f), 3.0f);
}

void drawButtons(Graphics &g, const Painted &stone)
{
    const RectF lit(1.6f, 1.2f, 76.8f, 21.6f), dark(1.6f, 27.2f, 76.8f, 21.6f);
    const SolidBrush edge(Color(24, 34, 52)), rim(Color(88, 104, 122));
    fill(g, rim, RectF(0.8f, 0.6f, 78.4f, 22.8f), 7.4f);
    fill(g, edge, lit, 6.8f);
    const LinearGradientBrush blue(PointF(0.0f, 2.0f), PointF(0.0f, 22.2f), Color(74, 132, 190), Color(38, 84, 146));
    fill(g, blue, RectF(2.8f, 2.4f, 74.4f, 19.2f), 5.8f);
    const LinearGradientBrush face(PointF(0.0f, 4.0f), PointF(0.0f, 20.0f), Color(62, 118, 178), Color(44, 96, 160));
    fill(g, face, RectF(5.2f, 4.8f, 69.6f, 13.8f), 4.2f);
    const LinearGradientBrush shine(PointF(0.0f, 2.2f), PointF(0.0f, 6.2f), Color(150, 170, 212, 240), Color(0, 170, 212, 240));
    fill(g, shine, RectF(4.2f, 2.6f, 71.6f, 3.4f), 1.7f);

    fill(g, rim, RectF(0.8f, 26.6f, 78.4f, 22.8f), 7.4f);
    fill(g, edge, dark, 6.8f);
    const SolidBrush well(Color(27, 33, 43));
    fill(g, well, RectF(3.0f, 28.4f, 74.0f, 19.2f), 5.8f);
    const SolidBrush dim(Color(120, 30, 38, 50));
    fill(g, *stone.brush, RectF(6.0f, 31.6f, 69.2f, 14.6f), 4.0f);
    fill(g, dim, RectF(6.0f, 31.6f, 69.2f, 14.6f), 4.0f);
}

void drawHand(Graphics &g)
{
    const PointF arrow[] = {{1.6f, 1.6f}, {21.0f, 9.6f}, {12.6f, 11.4f}, {20.4f, 20.4f}, {16.2f, 24.2f}, {8.8f, 14.6f}, {5.2f, 22.6f}};
    PointF shade[7];
    for (int i = 0; i < 7; ++i)
        shade[i] = PointF(arrow[i].X + 2.0f, arrow[i].Y + 2.4f);
    const SolidBrush under(Color(90, 20, 14, 10));
    g.FillPolygon(&under, shade, 7);
    Pen outline(Color(28, 26, 20), 2.6f);
    outline.SetLineJoin(LineJoinRound);
    g.DrawPolygon(&outline, arrow, 7);
    const LinearGradientBrush ivory(PointF(1.0f, 12.0f), PointF(18.0f, 5.0f), Color(168, 138, 88), Color(250, 246, 226));
    g.FillPolygon(&ivory, arrow, 7);
    Pen fold(Color(150, 136, 104, 60), 1.0f), light(Color(255, 252, 238), 1.3f);
    g.DrawLine(&fold, 2.4f, 2.6f, 17.6f, 21.6f);
    g.DrawLine(&light, 3.4f, 2.8f, 18.4f, 9.0f);
    g.DrawLine(&light, 3.6f, 3.4f, 18.4f, 20.4f);
}

// The old chart: a compass's rays, ruled courses, circles, and brass arcs laid over it. Two
// sheets side by side; `left` is where this one begins.
void drawChart(Graphics &g, const Painted &paper, float left, float width)
{
    g.TranslateTransform(-left, 0.0f);
    g.FillRectangle(paper.brush.get(), RectF(left, 0.0f, width, 256.0f));
    const Pen line(Color(118, 70, 52, 38), 0.8f), faint(Color(76, 70, 52, 38), 0.8f);
    for (int i = 0; i < 48; ++i)
    {
        const float a = static_cast<float>(i) * 0.1309f + 0.04f, reach = i % 4 == 0 ? 210.0f : 96.0f + 46.0f * dice(i, 3, 9);
        g.DrawLine(i % 2 ? &faint : &line, 66.0f + std::cos(a) * 5.0f, 84.0f + std::sin(a) * 5.0f, 66.0f + std::cos(a) * reach, 84.0f + std::sin(a) * reach);
    }
    for (const float r : {4.0f, 32.0f, 36.0f})
        g.DrawEllipse(&line, 66.0f - r, 84.0f - r, r * 2.0f, r * 2.0f);
    for (int i = 0; i < 15; ++i)
    {
        const float y = dice(i, 1, 5) * 256.0f, slope = (dice(i, 2, 5) - 0.5f) * 190.0f;
        g.DrawLine(&faint, 150.0f, y, 544.0f, y + slope);
    }
    const float circles[][3] = {{236.0f, 82.0f, 11.0f}, {92.0f, 262.0f, 30.0f}, {402.0f, 20.0f, 32.0f}, {392.0f, 236.0f, 48.0f}, {488.0f, 96.0f, 20.0f}};
    for (const auto &c : circles)
        g.DrawEllipse(&line, c[0] - c[2], c[1] - c[2], c[2] * 2.0f, c[2] * 2.0f);
    const auto brass = [&](float x1, float y1, float cx1, float cy1, float cx2, float cy2, float x2, float y2, float w) {
        GraphicsPath path, under;
        path.AddBezier(x1, y1, cx1, cy1, cx2, cy2, x2, y2);
        under.AddBezier(x1 + 1.5f, y1 + 2.2f, cx1 + 1.5f, cy1 + 2.2f, cx2 + 1.5f, cy2 + 2.2f, x2 + 1.5f, y2 + 2.2f);
        const Pen soft(Color(56, 24, 16, 10), w + 2.0f);
        g.DrawPath(&soft, &under);
        gold(g, path, w, true);
    };
    brass(196.0f, -8.0f, 196.0f, 60.0f, 176.0f, 170.0f, 126.0f, 268.0f, 7.0f);
    brass(150.0f, 268.0f, 190.0f, 160.0f, 260.0f, 104.0f, 372.0f, 88.0f, 6.0f);
    brass(372.0f, 88.0f, 430.0f, 78.0f, 500.0f, 78.0f, 552.0f, 86.0f, 6.0f);
    brass(300.0f, 98.0f, 420.0f, 96.0f, 490.0f, 150.0f, 520.0f, 268.0f, 6.0f);
    brass(276.0f, 122.0f, 390.0f, 110.0f, 462.0f, 170.0f, 494.0f, 268.0f, 2.6f);
    brass(302.0f, 46.0f, 380.0f, 30.0f, 460.0f, 28.0f, 552.0f, 40.0f, 3.0f);
    brass(470.0f, -8.0f, 474.0f, 60.0f, 500.0f, 118.0f, 552.0f, 158.0f, 3.0f);
    GraphicsPath eye, knob;
    eye.AddEllipse(463.0f, 188.0f, 34.0f, 34.0f);
    gold(g, eye, 2.6f, true);
    knob.AddEllipse(298.5f, 43.5f, 6.0f, 6.0f);
    gold(g, knob, 4.0f, true);
    g.ResetTransform();
}

// ---- The letters --------------------------------------------------------------------------------

const FontFamily &letters()
{
    // Never freed: GDI+ is shut down before a static would be.
    static const FontFamily *const found = [] {
        auto *own = new PrivateFontCollection();
        if (HRSRC file = FindResourceW(nullptr, MAKEINTRESOURCEW(4), RT_RCDATA))
            own->AddMemoryFont(LockResource(LoadResource(nullptr, file)), static_cast<INT>(SizeofResource(nullptr, file)));
        auto *family = new FontFamily[1];
        INT count = 0;
        own->GetFamilies(1, family, &count);
        return count == 1 ? family : new FontFamily(L"Trebuchet MS");
    }();
    return *found;
}
// A letter the table has not got: the free typeface's, at the size and width of the game's.
const Letter &letterOf(const Sheets &sheets, wchar_t code)
{
    if (const auto found = sheets.letters.find(code); found != sheets.letters.end())
        return found->second;
    constexpr float kEm = 100.0f, kTall = 0.0088f, kAcross = 0.0072f, kBase = 0.80f;
    const FontFamily &family = letters();
    static StringFormat *const format = [] {
        auto *made = new StringFormat(StringFormat::GenericTypographic());
        made->SetFormatFlags(StringFormatFlagsMeasureTrailingSpaces | StringFormatFlagsNoWrap | StringFormatFlagsNoClip);
        return made;
    }();
    static Bitmap *const page = new Bitmap(1, 1, PixelFormat32bppARGB);
    Graphics g(page);
    g.SetTextRenderingHint(TextRenderingHintAntiAlias);
    const Font font(&family, kEm, FontStyleRegular, UnitPixel);
    RectF box;
    g.MeasureString(&code, 1, &font, PointF(0, 0), format, &box);
    Letter letter;
    letter.advance = box.Width * kAcross;
    letter.path = std::make_unique<GraphicsPath>(FillModeWinding);
    letter.path->AddString(&code, 1, &family, FontStyleRegular, kEm, PointF(0, 0), format);
    const float up = kEm * static_cast<float>(family.GetCellAscent(FontStyleRegular)) / static_cast<float>(family.GetEmHeight(FontStyleRegular));
    const Matrix fit(kAcross, 0.0f, 0.0f, kTall, 0.0f, kBase - up * kTall);
    letter.path->Transform(&fit);
    return sheets.letters[code] = std::move(letter);
}

} // namespace

Sheets ownSheets()
{
    const Painted boards(&wood), stone(&slate, 128), paper(&parchment);
    Sheets out;
    out["topmenu_01"] = sheet(256, 256, [&](Graphics &g) { drawFrames(g, boards); });
    out["Itm_01"] = sheet(256, 128, [&](Graphics &g) { drawBoard(g, boards, stone); });
    out["Itm_04a"] = sheet(128, 64, &drawEdges);
    out["Sys_01a"] = sheet(128, 128, [&](Graphics &g) { drawButtons(g, stone); });
    out["topmenu_07a"] = sheet(32, 32, &drawHand);
    out["topmenu_05a"] = sheet(128, 64, [](Graphics &g) {
        const LinearGradientBrush light(PointF(50.0f, 28.0f), PointF(128.0f, 66.0f), Color(116, 172, 208), Color(34, 66, 120));
        g.FillRectangle(&light, RectF(52.0f, 30.0f, 76.0f, 24.0f));
    });
    out["back_01"] = sheet(288, 256, [&](Graphics &g) {
        drawChart(g, paper, 0.0f, 288.0f);
    }, 3.0f);
    out["back_02"] = sheet(256, 256, [&](Graphics &g) { drawChart(g, paper, 288.0f, 256.0f); }, 3.0f);
    return out;
}

// ---- The canvas ---------------------------------------------------------------------------------

void Canvas::piece(const char *name, float x, float y, float w, float h, float u, float v, float uw, float vh, float alpha) const
{
    const auto found = sheets.find(name);
    if (found == sheets.end() || !found->second.picture || w <= 0.0f || h <= 0.0f)
        return;
    // Whole pixels, so neighbours meet without a seam.
    float left = std::round(x * sx), top = std::round(y * sy), right = std::round((x + w) * sx), foot = std::round((y + h) * sy);
    if (right <= left || foot <= top)
        return;
    // A large piece keeps a texel off its neighbours on the sheet, which would show as a seam.
    const float least = std::min(std::fabs(uw), std::fabs(vh)), in = std::min(least >= 8.0f && u >= 190.0f && u < 257.0f && name[0] == 'I' ? 1.5f : 0.5f, least * 0.1f), s = found->second.scale;
    if (uw < 0.0f)
    {
        std::swap(left, right);
        u += uw;
        uw = -uw;
    }
    if (vh < 0.0f)
    {
        std::swap(top, foot);
        v += vh;
        vh = -vh;
    }
    const float x0 = std::min(left, right), y0 = std::min(top, foot);
    const int w0 = static_cast<int>(std::fabs(right - left)), h0 = static_cast<int>(std::fabs(foot - top));
    const PointF corners[] = {{left - x0, top - y0}, {right - x0, top - y0}, {left - x0, foot - y0}};
    ImageAttributes how;
    how.SetWrapMode(WrapModeTileFlipXY);
    if (alpha < 1.0f)
    {
        ColorMatrix matrix = {{{1, 0, 0, 0, 0}, {0, 1, 0, 0, 0}, {0, 0, 1, 0, 0}, {0, 0, 0, alpha, 0}, {0, 0, 0, 0, 1}}};
        how.SetColorMatrix(&matrix);
    }
    const float parts[] = {u, v, uw, vh, alpha, left < right ? 1.0f : 0.0f, top < foot ? 1.0f : 0.0f};
    std::string key(name);
    key.append(1, '\0').append(reinterpret_cast<const char *>(parts), sizeof parts);
    kept(key, static_cast<int>(x0), static_cast<int>(y0), w0, h0, [&](Graphics &on) {
        on.DrawImage(found->second.picture.get(), corners, 3, (u + in) * s, (v + in) * s, (uw - in * 2.0f) * s, (vh - in * 2.0f) * s, UnitPixel, &how);
    });
}

void Canvas::kept(const std::string &key, int x, int y, int w, int h, const std::function<void(Graphics &)> &draw) const
{
    const int size[] = {w, h};
    std::string full(reinterpret_cast<const char *>(size), sizeof size);
    full += key;
    auto found = sheets.drawn.find(full);
    if (found == sheets.drawn.end())
    {
        if (sheets.drawn.size() > 600u) // the counting numbers of an hour's work
            sheets.drawn.clear();
        auto picture = std::make_unique<Bitmap>(w, h, PixelFormat32bppPARGB);
        Graphics on(picture.get());
        on.SetSmoothingMode(SmoothingModeAntiAlias);
        on.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        on.SetPixelOffsetMode(PixelOffsetModeHalf);
        draw(on);
        found = sheets.drawn.emplace(std::move(full), std::move(picture)).first;
    }
    const InterpolationMode before = g.GetInterpolationMode();
    g.SetInterpolationMode(InterpolationModeNearestNeighbor);
    g.DrawImage(found->second.get(), x, y, w, h);
    g.SetInterpolationMode(before);
}

void Canvas::tile(const char *name, float x, float y, float w, float h, float u, float v, float uw, float vh, float times) const
{
    uw *= times;
    vh *= times;
    for (float dy = 0.0f; dy < h - 0.01f; dy += vh)
        for (float dx = 0.0f; dx < w - 0.01f; dx += uw)
        {
            const float pw = std::min(uw, w - dx), ph = std::min(vh, h - dy);
            const bool mx = static_cast<int>(dx / uw + 0.5f) % 2 != 0, my = static_cast<int>(dy / vh + 0.5f) % 2 != 0;
            piece(name, x + dx, y + dy, pw, ph, mx ? u + uw / times : u, my ? v + vh / times : v, (mx ? -pw : pw) / times, (my ? -ph : ph) / times);
        }
}

void Canvas::bar(const char *name, float x, float y, float w, float h, float u, float v, float uw, float vh, float end, float alpha) const
{
    const float cap = std::min(end, w * 0.5f);
    piece(name, x, y, cap, h, u, v, end, vh, alpha);
    piece(name, x + cap, y, w - cap * 2.0f, h, u + end, v, uw - end * 2.0f, vh, alpha);
    piece(name, x + w - cap, y, cap, h, u + uw - end, v, end, vh, alpha);
}

void Canvas::box(float x, float y, float w, float h, const Color &color, float radius) const
{
    const SolidBrush brush(color);
    fill(g, brush, at(x, y, w, h), radius * sy);
}

float Canvas::textWidth(const std::wstring &text, float size) const
{
    float wide = 0.0f;
    for (const wchar_t code : text)
        wide += letterOf(sheets, code).advance;
    return wide * size / kShape;
}

void Canvas::text(float x, float middle, const std::wstring &text, const Color &color, float size) const
{
    if (text.empty())
        return;
    const float edge = std::max(1.0f, sy * 0.75f), high = size * sy, room = 4.0f + std::ceil(edge) + std::ceil(high * 0.2f);
    const float px = std::floor(x * sx) - room, py = std::floor((middle - size * 0.5f) * sy) - room;
    const float parts[] = {size, static_cast<float>(color.GetValue() & 0xFFFFu), static_cast<float>(color.GetValue() >> 16)};
    std::string key("text");
    key.append(reinterpret_cast<const char *>(parts), sizeof parts).append(reinterpret_cast<const char *>(text.data()), text.size() * sizeof(wchar_t));
    kept(key, static_cast<int>(px), static_cast<int>(py), static_cast<int>(std::ceil(textWidth(text, size) * sx + room * 2.0f)),
         static_cast<int>(std::ceil(high * 1.1f + room * 2.0f)), [&](Graphics &on) {
             GraphicsPath words(FillModeWinding);
             float at = 0.0f;
             for (const wchar_t code : text)
             {
                 const Letter &letter = letterOf(sheets, code);
                 if (letter.path->GetPointCount() > 0)
                 {
                     const std::unique_ptr<GraphicsPath> own(letter.path->Clone());
                     const Matrix place(high, 0.0f, 0.0f, high, room + at * high, room);
                     own->Transform(&place);
                     words.AddPath(own.get(), FALSE);
                 }
                 at += letter.advance;
             }
             const SolidBrush dark(Color(static_cast<BYTE>(150 * color.GetA() / 255), 12, 16, 26)), brush(color);
             const PointF off[] = {{edge, edge}, {-edge * 0.6f, 0.0f}, {0.0f, -edge * 0.6f}, {edge, 0.0f}, {0.0f, edge}};
             for (const PointF &by : off)
             {
                 on.TranslateTransform(by.X, by.Y);
                 on.FillPath(&dark, &words);
                 on.ResetTransform();
             }
             on.FillPath(&brush, &words);
         });
}

void Canvas::fitted(float x, float middle, float room, std::wstring words, const Color &color, float size, int align) const
{
    float wide = textWidth(words, size);
    if (wide > room)
    {
        const float least = size * 0.72f;
        if (size * room / wide < least)
        {
            // Cut in the middle: a path's end says more than its middle.
            const std::wstring all = words;
            for (size_t keep = all.size(); keep > 8u; --keep)
            {
                const size_t head = keep * 2u / 5u;
                words = all.substr(0, head) + L"..." + all.substr(all.size() - (keep - head));
                if (textWidth(words, least) <= room)
                    break;
            }
            size = least;
        }
        else
            size *= room / wide;
        wide = textWidth(words, size);
    }
    text(align == 1 ? x + (room - wide) * 0.5f : align == 2 ? x + room - wide : x, middle, words, color, size);
}

float Canvas::wrapped(float x, float y, float room, const std::wstring &words, const Color &color, float size, bool draw, int align) const
{
    const float line = size * 0.86f;
    float height = 0.0f;
    std::wstring now;
    const auto flush = [&] {
        if (draw && !now.empty())
            text(align == 1 ? x + (room - textWidth(now, size)) * 0.5f : x, y + height + line * 0.5f, now, color, size);
        height += line;
        now.clear();
    };
    for (size_t at = 0; at <= words.size();)
    {
        const size_t end = std::min(words.find_first_of(L" \n", at), words.size());
        std::wstring word = words.substr(at, end - at);
        // A path longer than a line is broken where the line ends.
        while (textWidth(word, size) > room && word.size() > 1u)
        {
            size_t fits = word.size() - 1u;
            while (fits > 1u && textWidth(word.substr(0, fits), size) > room)
                --fits;
            if (!now.empty())
                flush();
            now = word.substr(0, fits);
            flush();
            word.erase(0, fits);
        }
        const std::wstring longer = now.empty() ? word : now + L" " + word;
        if (!now.empty() && textWidth(longer, size) > room)
        {
            flush();
            now = word;
        }
        else
            now = longer;
        if (end == words.size() || words[end] == L'\n')
            flush();
        at = end + 1u;
    }
    return height;
}

void Canvas::map() const
{
    const float left = -44.0f, top = -40.0f;
    piece("back_01", left, top, 576.0f, 512.0f, 0.0f, 0.0f, 288.0f, 256.0f);
    piece("back_02", left + 576.0f, top, 512.0f, 512.0f, 0.0f, 0.0f, 256.0f, 256.0f);
    // Its dark corners, as the launcher shades them: from nothing at the top left.
    const float w = kWide * sx, h = kHigh * sy;
    const int steps = 48;
    for (int y = 0; y < steps; ++y)
        for (int x = 0; x < steps; ++x)
        {
            const float fx = (static_cast<float>(x) + 0.5f) / steps, fy = (static_cast<float>(y) + 0.5f) / steps;
            float alpha = 64.0f * fx * (1.0f - fy) + 64.0f * (1.0f - fx) * fy + 170.0f * fx * fy;
            alpha += 64.0f * std::max(0.0f, 1.0f - fy * kHigh / 110.0f) * (1.0f - alpha / 255.0f);
            const SolidBrush dark(Color(static_cast<BYTE>(alpha), 23, 17, 38));
            const float x0 = std::round(w * static_cast<float>(x) / steps), y0 = std::round(h * static_cast<float>(y) / steps);
            const SmoothingMode before = g.GetSmoothingMode();
            g.SetSmoothingMode(SmoothingModeNone);
            g.FillRectangle(&dark, RectF(x0, y0, std::round(w * static_cast<float>(x + 1) / steps) - x0, std::round(h * static_cast<float>(y + 1) / steps) - y0));
            g.SetSmoothingMode(before);
        }
}

constexpr float kSlotTop = 74.0f, kSlotHeight = 39.0f;

void Canvas::rail(int slots) const
{
    box(4.0f, 0.0f, 44.0f, kHigh, Color(14, 18, 32));
    for (float x = 105.0f; x < kWide; x += 64.0f)
        piece("topmenu_01", x, -1.0f, std::min(64.0f, kWide - x), 20.0f, 107.0f, 0.0f, 64.0f, 20.0f);
    piece("topmenu_01", 0.0f, -1.0f, 106.0f, 75.0f, 1.0f, 0.0f, 106.0f, 75.0f);
    for (int slot = 0; slot < slots; ++slot)
        piece("topmenu_01", 0.0f, kSlotTop + kSlotHeight * static_cast<float>(slot), 56.0f, kSlotHeight, 1.0f, 74.0f, 56.0f, 38.0f);
    const float foot = kSlotTop + kSlotHeight * static_cast<float>(slots);
    piece("topmenu_01", 0.0f, foot, 56.0f, kHigh - foot + 1.0f, 1.0f, 112.0f, 56.0f, 62.0f);
    box(51.0f, 16.0f, 36.0f, 36.0f, kNavy, 18.0f);
}

void Canvas::plate(const std::wstring &title) const
{
    const float wide = std::max(textWidth(title) + 34.0f, 106.0f);
    box(103.0f, 15.0f, wide - 10.0f, 25.0f, kNavy, 4.0f);
    piece("topmenu_01", 103.0f, 12.0f, wide - 14.0f, 31.0f, 76.0f, 119.0f, 8.0f, 32.0f);
    piece("topmenu_01", 89.0f + wide, 12.0f, 14.0f, 31.0f, 84.0f, 119.0f, 15.0f, 32.0f);
    text(110.0f, 27.0f, title, kLetter);
}

void Canvas::panel(float x, float y, float w, float h) const
{
    for (int ring = 4; ring > 0; --ring)
        box(x + 4.0f, y + 5.0f, w + static_cast<float>(ring) * 1.2f, h + static_cast<float>(ring) * 1.2f, Color(34, 20, 14, 10), 24.0f);
    const char *sheet = "Itm_01";
    tile(sheet, x + 19.0f, y + 20.0f, w - 38.0f, h - 40.0f, 192.0f, 0.0f, 64.0f, 64.0f, 1.8f);
    const float right = x + w - 30.0f, bottom = y + h - 30.0f;
    piece(sheet, x, y, 30.0f, 30.0f, 0.0f, 0.0f, 30.0f, 30.0f);
    piece(sheet, x, y + 30.0f, 30.0f, h - 60.0f, 0.0f, 40.0f, 30.0f, 8.0f);
    piece(sheet, x, bottom, 30.0f, 30.0f, 0.0f, 60.0f, 30.0f, 30.0f);
    piece(sheet, x + 30.0f, y, w - 60.0f, 30.0f, 40.0f, 0.0f, 8.0f, 30.0f);
    piece(sheet, right, y, 30.0f, 30.0f, 60.0f, 0.0f, 30.0f, 30.0f);
    piece(sheet, x + 30.0f, bottom, w - 120.0f, 30.0f, 40.0f, 60.0f, 8.0f, 30.0f);
    piece(sheet, right - 30.0f, bottom, 30.0f, 30.0f, 30.0f, 90.0f, 30.0f, 30.0f);
    piece(sheet, right - 60.0f, bottom, 30.0f, 30.0f, 30.0f, 90.0f, 30.0f, 30.0f);
    piece(sheet, right, y + 30.0f, 30.0f, h - 120.0f, 60.0f, 40.0f, 30.0f, 8.0f);
    piece(sheet, right, bottom - 60.0f, 30.0f, 30.0f, 60.0f, 60.0f, 30.0f, 30.0f);
    piece(sheet, right, bottom - 30.0f, 30.0f, 30.0f, 60.0f, 60.0f, 30.0f, 30.0f);
    piece(sheet, right, bottom, 30.0f, 30.0f, 60.0f, 90.0f, 30.0f, 30.0f);
    const char *sunk = "Itm_04a";
    const float ix = x + 25.0f, iy = y + 26.0f, iw = w - 50.0f, ih = h - 52.0f;
    piece(sunk, ix, iy, 16.0f, 16.0f, 0.0f, 0.0f, 16.0f, 16.0f);
    piece(sunk, ix, iy + 16.0f, 16.0f, ih - 32.0f, 0.0f, 16.0f, 16.0f, 16.0f);
    piece(sunk, ix, iy + ih - 16.0f, 16.0f, 16.0f, 0.0f, 32.0f, 16.0f, 16.0f);
    piece(sunk, ix + 16.0f, iy, iw - 32.0f, 16.0f, 16.0f, 0.0f, 16.0f, 16.0f);
    piece(sunk, ix + 16.0f, iy + ih - 16.0f, iw - 32.0f, 16.0f, 16.0f, 32.0f, 16.0f, 16.0f);
    piece(sunk, ix + iw - 16.0f, iy, 16.0f, 16.0f, 32.0f, 0.0f, 16.0f, 16.0f);
    piece(sunk, ix + iw - 16.0f, iy + 16.0f, 16.0f, ih - 32.0f, 32.0f, 16.0f, 16.0f, 16.0f);
    piece(sunk, ix + iw - 16.0f, iy + ih - 16.0f, 16.0f, 16.0f, 32.0f, 32.0f, 16.0f, 16.0f);
}

void Canvas::ring(float x, float y, float k) const
{
    const auto quarter = [&](float px, float py, float pw, float ph, float u, float v, float uw, float vh) {
        piece("topmenu_01", x + px * k, y + py * k, pw * k, ph * k, u, v, uw, vh);
    };
    quarter(0, 0, 76, 160, 256, 184, -76, -160);
    quarter(76, 0, 75, 80, 179, 184, -75, -80);
    quarter(226, 0, 76, 160, 180, 184, 76, -160);
    quarter(151, 0, 75, 80, 105, 184, 75, -80);
    quarter(226, 160, 76, 160, 180, 24, 76, 160);
    quarter(151, 240, 75, 80, 105, 104, 75, 80);
    quarter(0, 160, 76, 160, 256, 24, -76, 160);
    quarter(76, 240, 75, 80, 179, 104, -75, 80);
}

void Canvas::icon(Icon kind, float x, float y, float size, bool lit) const
{
    const RectF room = at(x, y, size, size);
    const float cx = room.X + room.Width * 0.5f, cy = room.Y + room.Height * 0.5f, rx = room.Width * 0.47f, ry = room.Height * 0.47f;
    const auto ball = [&](float by, float w, float h, const Color &top, const Color &foot) {
        const LinearGradientBrush brush(PointF(0.0f, by - h - 1.0f), PointF(0.0f, by + h + 1.0f), top, foot);
        g.FillEllipse(&brush, cx - w, by - h, w * 2.0f, h * 2.0f);
    };
    ball(cy, rx + sx * 0.9f, ry + sy * 0.9f, Color(8, 14, 34), Color(8, 14, 34));
    ball(cy, rx, ry, lit ? Color(40, 112, 196) : Color(22, 58, 112), lit ? Color(96, 188, 232) : Color(62, 132, 188));
    ball(cy - ry * 0.34f, rx * 0.78f, ry * 0.58f, lit ? Color(176, 222, 240) : Color(112, 172, 208), lit ? Color(70, 154, 218) : Color(44, 102, 160));
    const auto draw = [&](float ox, float oy, const Color &tint) {
        const float s = ry * 1.36f, line = std::max(1.6f, s * 0.1f);
        const auto to = [&](float px, float py) { return PointF(ox + px * s, oy + py * s); };
        const SolidBrush brush(tint);
        Pen pen(tint, line);
        pen.SetLineJoin(LineJoinRound);
        switch (kind)
        {
        case Icon::Play:
        {
            const PointF at3[] = {to(-0.24f, -0.34f), to(0.36f, 0.0f), to(-0.24f, 0.34f)};
            g.FillPolygon(&brush, at3, 3);
            break;
        }
        case Icon::Update:
        {
            const PointF head[] = {to(-0.27f, -0.02f), to(0.27f, -0.02f), to(0.0f, 0.25f)};
            g.FillPolygon(&brush, head, 3);
            g.FillRectangle(&brush, RectF(ox - 0.09f * s, oy - 0.4f * s, 0.18f * s, 0.4f * s));
            const PointF tray[] = {to(-0.38f, 0.2f), to(-0.38f, 0.38f), to(0.38f, 0.38f), to(0.38f, 0.2f)};
            g.DrawLines(&pen, tray, 4);
            break;
        }
        case Icon::Crown:
        {
            const PointF crown[] = {to(-0.42f, 0.3f), to(-0.42f, -0.26f), to(-0.17f, 0.0f), to(0.0f, -0.36f), to(0.17f, 0.0f), to(0.42f, -0.26f), to(0.42f, 0.3f)};
            g.FillPolygon(&brush, crown, 7);
            for (const float px : {-0.42f, 0.0f, 0.42f})
                g.FillEllipse(&brush, ox + (px - 0.065f) * s, oy + ((px == 0.0f ? -0.38f : -0.28f) - 0.065f) * s, 0.13f * s, 0.13f * s);
            break;
        }
        case Icon::Info:
            g.DrawEllipse(&pen, ox - 0.4f * s, oy - 0.4f * s, 0.8f * s, 0.8f * s);
            g.FillEllipse(&brush, ox - 0.06f * s, oy - 0.24f * s, 0.12f * s, 0.12f * s);
            g.FillRectangle(&brush, RectF(ox - 0.055f * s, oy - 0.06f * s, 0.11f * s, 0.3f * s));
            break;
        }
    };
    draw(cx + sy * 0.7f, cy + sy * 0.7f, lit ? Color(150, 20, 66, 124) : Color(70, 150, 206, 232));
    draw(cx, cy, lit ? Color(246, 250, 252) : Color(12, 30, 68));
}

void Canvas::goldBox(float x, float y, float w, float h, bool lit) const
{
    box(x + 1.0f, y + 2.0f, w, h, Color(80, 20, 14, 10), 4.0f);
    box(x, y, w, h, lit ? Color(52, 92, 150) : kNavy, 4.0f);
    GraphicsPath path;
    round(path, at(x, y, w, h), 4.0f * sy);
    const Pen dark(Color(60, 40, 24), 3.4f * sy), edge(kGoldEdge, 1.8f * sy);
    g.DrawPath(&dark, &path);
    g.DrawPath(&edge, &path);
}

float Canvas::chip(float x, float middle, const std::wstring &word, float height, bool draw, const Color &color, bool ringed) const
{
    const Font font(L"Segoe UI", height * 0.6f * sy, FontStyleBold, UnitPixel);
    StringFormat centre(StringFormat::GenericTypographic());
    centre.SetAlignment(StringAlignmentCenter);
    centre.SetLineAlignment(StringAlignmentCenter);
    RectF box;
    g.MeasureString(word.c_str(), -1, &font, PointF(0, 0), StringFormat::GenericTypographic(), &box);
    const float high = height * sy, wide = std::max(high, box.Width + (ringed ? 0.0f : high * 0.72f));
    if (draw)
    {
        const RectF r(std::floor(x * sx), std::floor(middle * sy - high * 0.5f), std::floor(ringed ? high : wide), std::floor(high));
        const float radius = ringed ? high * 0.5f : high * 0.24f;
        const SolidBrush under(Color(235, 22, 26, 40)), face(Color(36, 255, 255, 255)), letter(color);
        fill(g, under, RectF(r.X - 1.0f, r.Y - 1.0f, r.Width + 2.0f, r.Height + 3.0f), radius);
        fill(g, face, r, radius);
        GraphicsPath path;
        round(path, r, radius);
        const Pen edge(ringed ? Color(178, color.GetR(), color.GetG(), color.GetB()) : Color(84, 255, 255, 255), ringed ? 1.5f : 1.0f);
        g.DrawPath(&edge, &path);
        g.DrawString(word.c_str(), -1, &font, r, &centre, &letter);
    }
    return (ringed ? high : wide) / sx;
}

} // namespace rg::setup
